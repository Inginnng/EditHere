#pragma once
#include "model.h"
#include <QCache>
#include <QCryptographicHash>
#include <memory>
#include <utility>

namespace h2d {
// Keep editable data together. Qt shares unchanged sticker vectors and pixel
// buffers between snapshots. The base screenshot never enters the undo stack.
class EditorHistory {
  public:
    struct Snapshot {
        QVector<Note> notes;
        std::optional<LayoutState> layout;
        QVector<EmbeddedImage> embeddedImages;

        static Snapshot capture(const Document &doc) {
            return {doc.notes, doc.layout, doc.embeddedImages};
        }
    };

    void clear() {
        edit_ = {};
        current_ = {};
        pageId_.clear();
        inactive_.clear();
    }

    // Image-set page IDs and video timestamps are unique within their project.
    // An empty ID leaves all histories parked during video playback.
    void activate(const QString &id) {
        Q_ASSERT(!editing());
        if (pageId_ == id) return;
        std::unique_ptr<Timeline> next(inactive_.take(id));
        const auto cost = current_.undo.size() + current_.redo.size();
        if (!pageId_.isEmpty() && cost)
            inactive_.insert(pageId_, new Timeline(std::move(current_)), cost);
        current_ = next ? std::move(*next) : Timeline{};
        pageId_ = id;
    }

    // A frame with no annotations is omitted from the project. Preserve its
    // identity only for this bounded timeline, without retaining frame pixels.
    void retireFrame(Document doc) {
        if (!canUndo() && !canRedo()) return;
        const auto size = doc.image.size();
        const auto digest = frameDigest(doc.image);
        doc.image = {};
        doc.png.clear();
        doc.dirty = false; // The enclosing video owns dirty state while this frame is absent.
        current_.retired = RetiredFrame{std::move(doc), size, digest};
    }

    void activateFrame(qint64 timestampUs, Document &doc) {
        activate(QString::number(timestampUs));
        const auto &frame = current_.retired;
        if (!frame || doc.id == frame->metadata.id) return;
        // Relinking a source can put different pixels at the same timestamp.
        if (doc.image.size() != frame->size || frameDigest(doc.image) != frame->digest) {
            current_ = {};
            return;
        }
        auto restored = frame->metadata;
        restored.image = std::move(doc.image);
        restored.png = std::move(doc.png);
        doc = std::move(restored);
    }

    void rememberLayout(const LayoutState &layout) {
        if (!current_.initialLayout) current_.initialLayout = layout;
    }

    void remember(const Document &doc) {
        Q_ASSERT(!editing());
        push(Snapshot::capture(doc));
    }

    bool canUndo() const { return !current_.undo.isEmpty(); }
    bool canRedo() const { return !current_.redo.isEmpty(); }
    std::optional<Snapshot> undo(const Document &doc) { return step(doc, current_.undo, current_.redo); }
    std::optional<Snapshot> redo(const Document &doc) { return step(doc, current_.redo, current_.undo); }

    void begin(const Document &doc, const QString &id, bool draft = false) {
        Q_ASSERT(!editing());
        edit_ = {id, Snapshot::capture(doc), draft, doc.dirty};
    }
    bool editing() const { return !edit_.id.isEmpty(); }
    const QString &editingId() const { return edit_.id; }
    const Note *originalNote() const { return find(edit_.before.notes); }

    // A single OCR edit can update several cards sharing a movement. When
    // the user restores the original text, recover each card's own metadata.
    void restoreRecognition(Document &doc, const Note &original) const {
        QHash<QString, QJsonObject> saved;
        for (const auto &note : edit_.before.notes)
            if (note.id == original.id || (original.movementSource && note.movementSource == original.movementSource))
                saved.insert(note.id, note.recognizedText);
        for (auto &note : doc.notes) {
            const auto it = saved.constFind(note.id);
            if (it != saved.cend()) note.recognizedText = it.value();
        }
    }

    bool pendingChange(const Document &doc) const {
        if (!editing()) return false;
        const auto *note = find(doc.notes);
        if (!note) return false;
        const auto comment = note->comment.trimmed();
        if (edit_.draft) return !comment.isEmpty();
        const auto *before = originalNote();
        return before && ((!comment.isEmpty() && comment != before->comment) ||
                          note->recognizedText != before->recognizedText);
    }

    // Video snapshots can be requested during an OCR callback. Do not publish
    // a blank draft or its automatically inserted parent, or erase saved text.
    QVector<Note> committedNotes(const Document &doc) const {
        if (!editing()) return doc.notes;
        const auto *note = find(doc.notes);
        if (!note) return doc.notes;
        auto comment = note->comment.trimmed();
        if (comment.isEmpty()) {
            if (edit_.draft) return edit_.before.notes;
            if (const auto *before = originalNote()) comment = before->comment;
        }
        if (comment == note->comment) return doc.notes;
        auto notes = doc.notes;
        notes[note - doc.notes.constData()].comment = comment;
        return notes;
    }

    void commit(Document &doc) {
        Q_ASSERT(editing());
        doc.notes = committedNotes(doc);
        const bool modified = doc.notes != edit_.before.notes;
        if (modified) {
            // A timestamp is a result of a real change. Merely typing and then
            // restoring the original text must not invalidate the redo branch.
            // A newly created card already has matching creation and edit times.
            // Stamp only subsequent edits, never a focus change on a draft.
            if (!edit_.draft) {
                for (auto &note : doc.notes)
                    if (note.id == edit_.id) { note.updatedAt = timestamp(); break; }
            }
            push(std::move(edit_.before));
        }
        doc.dirty = edit_.wasDirty || modified;
        edit_ = {};
    }

    void cancel(Document &doc) {
        Q_ASSERT(editing());
        doc.notes = std::move(edit_.before.notes);
        doc.dirty = edit_.wasDirty;
        edit_ = {};
    }

    // A background recognition completed independently of the current edit.
    // Cancelling the edit must preserve that result, including linked cards.
    void keepRecognition(const Note &source) {
        if (!editing()) return;
        for (auto &note : edit_.before.notes) {
            if (note.id != source.id && (!source.movementSource || note.movementSource != source.movementSource))
                continue;
            if (note.recognizedText.value("edited") == true) continue;
            note.recognizedText = source.recognizedText;
            edit_.wasDirty = true;
        }
    }

  private:
    static constexpr int limit = 60;
    static QByteArray frameDigest(const QImage &image) {
        const auto pixels = image.convertToFormat(QImage::Format_ARGB32);
        return QCryptographicHash::hash(QByteArrayView(pixels.constBits(), pixels.sizeInBytes()),
                                        QCryptographicHash::Sha256);
    }
    struct RetiredFrame {
        Document metadata;
        QSize size;
        QByteArray digest;
    };
    struct Timeline {
        QVector<Snapshot> undo, redo;
        std::optional<RetiredFrame> retired;
        std::optional<LayoutState> initialLayout;
    };
    struct Edit {
        QString id;
        Snapshot before;
        bool draft = false;
        bool wasDirty = false;
    };
    const Note *find(const QVector<Note> &notes) const {
        for (const auto &note : notes)
            if (note.id == edit_.id) return &note;
        return nullptr;
    }

    void push(Snapshot before) {
        current_.undo.append(std::move(before));
        if (current_.undo.size() > limit) current_.undo.removeFirst();
        current_.redo.clear();
    }

    std::optional<Snapshot> step(const Document &doc, QVector<Snapshot> &from, QVector<Snapshot> &to) {
        Q_ASSERT(!editing());
        if (from.isEmpty()) return {};
        to.append(Snapshot::capture(doc));
        auto state = from.takeLast();
        if (!state.layout) state.layout = current_.initialLayout;
        return state;
    }

    Edit edit_;
    Timeline current_;
    QString pageId_;
    QCache<QString, Timeline> inactive_{limit};
};
} // namespace h2d
