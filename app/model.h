#pragma once

#include <exception>
#include <stdexcept>

class QMimeData;
#include "layout.h"
#include "feedbackexport.h"
#include <QImage>
#include <QHash>
#include <QJsonObject>
#include <QJsonArray>
#include <QLineF>
#include <QRect>
#include <QString>
#include <QTransform>
#include <QVector>
#include <optional>

class QIODevice;

namespace h2d {
constexpr qint64 MaxPixels = 32000000;
constexpr int MaxImageSide = 32767;
constexpr int MaxNotes = 1000;
constexpr int MaxEmbeddedImages = 32;
constexpr qint64 MaxImageFileBytes = 48LL * 1024 * 1024;
constexpr qint64 MaxProjectFileBytes = 96LL * 1024 * 1024;
inline constexpr auto FeedbackSchemaVersion = "feedback-minimal-4";
inline constexpr auto FeedbackSchemaId = "urn:edithere:feedback-minimal:4";
QString uniqueId();
QString timestamp();
QJsonObject rectJson(const QRect &rect);
QRect jsonRect(const QJsonObject &json);
bool containsPixel(const QRect &rect, QPoint point);
QRect dragRect(QPoint a, QPoint b, QSize bounds);
QRect moveRect(QRect rect, QPoint delta, QSize bounds, int handle = -1);
struct Candidate {
    QRect bounds;
    QJsonObject target;
    int sampleSpan = 1; // Original pixels per detector sample. Runtime only.
};
QJsonObject manualTarget();
// No link means standalone. A link always has both an owning movement and its
// confirmation state, so partially reset ownership cannot survive an edit.
enum class ParentState { Child, Unknown };
struct ParentLink {
    QRectF source;
    ParentState state = ParentState::Child;
    bool operator==(const ParentLink &) const = default;
};
struct Note {
    QString id = uniqueId();
    int snapshotNumber = 0;
    // The feedback object identity is separate from the note identity. It is
    // populated when importing a feedback object so a re-export can retain
    // the caller-visible object ID without changing project note storage.
    QString feedbackObjectId;
    bool isPoint = true;
    bool isGlobal = false;
    std::optional<QRectF> movementSource;
    QString embeddedImageId;
    std::optional<ParentLink> parent;
    QPoint point;
    QRect rect;
    QString comment;
    QJsonObject target = manualTarget();
    QJsonObject recognizedText; // Screenshot content, never an instruction. Empty = unavailable.
    QString createdAt = timestamp();
    QString updatedAt = createdAt;
    bool operator==(const Note &) const;
};
struct MovementMarker {
    QRectF source, destination;
    int number = 0;
    int noteIndex = -1;
};
struct EmbeddedImage {
    QString id, name, sourcePath;
    QRectF rect, sourceRect;
    QImage image;
    QString mimeType;
    QByteArray bytes;
    double rotation = 0.0;
};
struct Document {
    QString id = uniqueId();
    QString createdAt = timestamp();
    QString title;
    QString source = "file";
    QJsonObject capture; // Optional acquisition and Agent-provided page context.
    QString imageFile;
    QImage image;
    QByteArray png;
    std::optional<QRect> screenBounds;
    QVector<Note> notes;
    QVector<Candidate> candidates;
    std::optional<LayoutState> layout;
    QVector<EmbeddedImage> embeddedImages;
    QHash<QString, QString> feedbackObjectIds;
    bool dirty = false;
    bool favorite = false;
    bool blocksDetected = false; // Runtime only. Capture candidates may predate visual detection.
};
QJsonArray embeddedImagesForProject(const Document &doc);
QVector<EmbeddedImage> readEmbeddedImages(const QJsonValue &value, QSize canvas);
void synchronizeEmbeddedImageNotes(Document &doc);
QTransform embeddedImageTransform(const EmbeddedImage &layer);
QRect embeddedAnnotationRect(const EmbeddedImage &layer, const QRect &canvas);
void paintEmbeddedImage(QPainter &painter, const EmbeddedImage &layer);
QImage renderDocumentResult(const Document &doc);
QByteArray encodePng(const QImage &image);
// Opaque images, such as decoded video frames, trade a little size for speed.
QByteArray encodeOpaquePng(const QImage &image);
class ImageReadError : public std::runtime_error {
public:
    enum Kind { UnsupportedFormat, Unreadable, DimensionsExceeded, FileTooLarge };
    explicit ImageReadError(Kind kind);
    Kind kind() const noexcept { return kind_; }
    QString code() const;

private:
    Kind kind_;
};

QImage readImage(QIODevice &device, const QByteArray &formatHint = {});
bool hasMimeImage(const QMimeData &mime);
QImage readMimeImage(const QMimeData &mime, std::exception_ptr &failure);
QStringList mimeImagePaths(const QMimeData &mime);
void retainImageFailure(std::exception_ptr &failure, std::exception_ptr candidate);
Document fromImage(const QImage &image, const QString &source, const QString &title, bool opaque = false);
Document loadDocument(const QString &path);
Document loadDocumentObject(QJsonObject root, const QString &path);
QJsonObject exportFeedback(const Document &doc, const FeedbackExportOptions &options = {});
// The legacy compress argument is ignored; originals always remain lossless.
QJsonObject exportFeedback(const Document &doc, bool embed, bool compress = false, bool includeRecognizedText = true);
// Decide which moved component, if any, a new note belongs to. A box that sits
// entirely inside a moved component becomes its child without asking; a partial
// overlap stays unknown until the user answers.
std::optional<ParentLink> classifyParent(const QRect &rect, const std::optional<LayoutState> &layout);
// One pixel identity for ownership in the UI, project storage and feedback.
// Quantized collisions are ambiguous and cannot own annotations.
QString noteSourceKey(const QRectF &source);
// Child annotations always sit directly below the moved component they belong
// to: the sidebar and the exported object order both rely on it.
void groupChildNotes(QVector<Note> &notes);
// Mutates only ownership and order: resolve links to unique active movements,
// release stale/invalid links, then group confirmed children stably.
void normalizeNoteParents(Document &document);
// Export boundaries reject unresolved ownership; editable projects retain it.
void requireConfirmedNoteParents(const Document &document);
QByteArray formatFeedbackJson(const QJsonObject &feedback, bool indented = false);
QByteArray serializeFeedback(const Document &doc, const FeedbackExportOptions &options = {});
QByteArray serializeFeedback(const Document &doc, bool embed, bool compress = false, bool includeRecognizedText = true);
FeedbackBundle buildFeedbackBundle(const Document &doc, const FeedbackExportOptions &options = {});
QJsonObject appendFeedbackPage(const Document &doc, const FeedbackExportOptions &options, FeedbackBundle &output);
int movementAnnotationIndex(const Note &note, const LayoutState &layout);
// When requested, each note maps to its visible marker index or -1.
QVector<MovementMarker> movementMarkers(const LayoutState &layout, const QVector<Note> &notes,
                                        QVector<int> *noteToMarker = nullptr);
// Each comment counts separately, even on a shared trajectory. A movement
// without comments counts once if it survives feedback pixel rounding.
int documentAnnotationCount(const Document &document);
QLineF movementMarkerLine(const MovementMarker &marker);
QPointF movementMarkerAnchor(const MovementMarker &marker, double zoom, QSizeF viewport);
std::optional<QRectF> movementAnnotationDestination(const Note &note, const LayoutState &layout);
QVector<Note> remapNotes(const QVector<Note> &notes, const LayoutState &before, const LayoutState &after);
void removeNote(Document &document, const QString &id);
Document loadFeedback(const QJsonObject &feedback, const QImage &original, const QByteArray &originalBytes = {});
Document loadFeedbackFile(const QJsonObject &feedback, const QString &jsonPath, const QString &legacyImageName = {});
QJsonObject exportDocument(const Document &doc, bool embed = false);
void validateProjectStorageSize(qint64 jsonBytes, qint64 externalImageBytes = 0);
QJsonObject embeddedProjectObject(const Document &doc);
QByteArray serializeDocument(const Document &doc, bool embed = false);
struct ValidationIssue {
    QString scope, reason, field, expected;
    QJsonValue actual;
    QString message;
    QString pageId, noteId, noteKind, groupNoteId;
    int pageIndex = 0, noteIndex = 0, noteNumber = 0, groupNoteIndex = 0;
    bool hasMovement = false;

    QJsonObject json() const;
};

class DocumentValidationError : public std::runtime_error {
public:
    explicit DocumentValidationError(const QVector<ValidationIssue> &validationIssues);
    QVector<ValidationIssue> issues;
};

QVector<ValidationIssue> collectDocumentValidationIssues(const Document &doc);
void validateDocument(const Document &doc);
void validateRecognizedText(const QJsonObject &value, bool allowCleared = false);
void validateCaptureContext(const QJsonObject &capture);
void validatePageContext(const QString &page);
QJsonObject exportCaptureContext(const QJsonObject &capture, bool includeWindowTitle = true);
void saveBytes(const QString &path, const QByteArray &bytes);
QImage exampleImage();
QImage previewImage(const Document &doc, bool canvasOnly = false);
QImage noteRecognitionImage(const Document &doc, const Note &note);
class CandidatePicker {
  public:
    // `keep` is for a pointer being fine-tuned with the keys rather than moved about
    // with the mouse: the block on offer stays the one on offer while the pointer is
    // still inside it, however far the tuning takes it. A mouse that travels is not
    // fine-tuning, and there the smallest block under the pointer is what is offered.
    void update(const QVector<Candidate> &candidates, QPoint point, bool keep = false,
                bool preferWindow = false);
    void step(int direction);
    void toggleWindow();
    void reset();
    // Forgets the level the wheel picked, so the next look starts from the smallest
    // block again. Only a fresh start should do this: moving the pointer over the
    // screen is not a fresh start, and a level that was asked for has to survive it.
    void forget();
    std::optional<Candidate> current() const;
    int level() const {
        return index_ + 1;
    }
    int count() const {
        return levels_.size();
    }

  private:
    QVector<Candidate> levels_;
    int index_ = 0;
    std::optional<QPoint> anchor_;
    // How far out in the pile of blocks the wheel left the choice. Kept across looks
    // so that a level asked for once is the level offered everywhere until it is
    // asked for again; without it every step of the pointer handed back the smallest
    // block under it, which is how a whole row turned back into a single cell.
    std::optional<int> chosen_;
};
class History {
  public:
    void push(const QVector<Note> &notes);
    QVector<Note> undo(const QVector<Note> &notes);
    QVector<Note> redo(const QVector<Note> &notes);
    bool canUndo() const {
        return !undo_.isEmpty();
    }
    bool canRedo() const {
        return !redo_.isEmpty();
    }
    void clear();

  private:
    QVector<QVector<Note>> undo_, redo_;
};
} // namespace h2d
