#include "b2workspace.h"
#include "detector.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QSet>
#include <algorithm>
#include <set>
#include <tuple>
#include <utility>

namespace h2d {

// The browser sends files in their original format, but every composed
// surface (pin, clipboard, save, crop, redaction) must be a complete PNG.
QByteArray decodeImageBytes(const QString &encoded) {
    if (encoded.size() > ((MaxImageFileBytes + 2) / 3) * 4)
        throw ImageReadError(ImageReadError::FileTooLarge);
    auto result = QByteArray::fromBase64Encoding(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!result || result.decoded.isEmpty()) throw ImageReadError(ImageReadError::Unreadable);
    return std::move(result.decoded);
}

RenderedPng renderedPng(const QJsonValue &value) {
    try {
        auto bytes = decodeImageBytes(value.toString());
        if (!bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ||
            !bytes.endsWith(QByteArray::fromHex("0000000049454e44ae426082"))) return {};
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        auto image = readImage(buffer, "PNG");
        return {std::move(image), std::move(bytes)};
    } catch (const ImageReadError &) {
        return {};
    }
}

namespace {
[[noreturn]] void outOfSync() {
    throw std::runtime_error(QCoreApplication::translate("h2d::B2Window", "工作台页面尚未同步，请重新保存。").toStdString());
}

QJsonArray populatedGroupNotes(const QJsonArray &notes) {
    QJsonArray populated;
    for (const auto &value : notes) {
        const auto text = value.toObject().value("text");
        if (!text.isString()) outOfSync();
        if (!text.toString().trimmed().isEmpty()) populated.append(value);
    }
    return populated;
}

QJsonObject rectToJson(const QRectF &r) {
    return QJsonObject{{"x1", r.left()}, {"y1", r.top()}, {"x2", r.right()}, {"y2", r.bottom()}};
}

QString savedMovementId(const B2Page &page, int index) {
    return QString("saved-move-%1-%2").arg(page.id, QString::number(index));
}

// The sidebar also shows movements imported without a stored note. Its IDs
// must be reproducible even when an imported note already uses the block ID.
QVector<QString> implicitCardIds(const B2Page &page, const QVector<MovementMarker> &markers) {
    QVector<QString> ids(markers.size());
    QSet<QString> used;
    for (const auto &note : page.document.notes) used.insert(note.id);
    for (int i = 0; i < markers.size(); ++i) {
        if (markers[i].noteIndex >= 0) continue;
        const QString base = savedMovementId(page, i);
        QString id = base;
        for (int suffix = 2; used.contains(id); ++suffix)
            id = base + "-" + QString::number(suffix);
        used.insert(id);
        ids[i] = id;
    }
    return ids;
}

void discardImplicitCards(const B2Page &page, const QVector<MovementMarker> &markers, QVector<Note> &notes) {
    // Only an unchanged suffix can be regenerated in exactly the same position.
    // Explicit cards, including empty ones, reserve their place among later notes.
    if (notes.isEmpty() || markers.isEmpty()) return;
    const auto ids = implicitCardIds(page, markers);
    auto keep = notes.size();
    QSet<QString> discarded;
    for (auto i = markers.size(); i-- > 0 && keep > 0;) {
        if (ids[i].isEmpty()) continue;
        const auto &note = notes.at(keep - 1);
        if (note.id != ids[i] || !note.comment.isEmpty() || !note.recognizedText.isEmpty() ||
            !note.embeddedImageId.isEmpty() || note.movementSource != markers[i].source ||
            note.rect != markers[i].destination.toAlignedRect()) break;
        discarded.insert(note.id);
        --keep;
    }
    if (discarded.isEmpty()) return;
    // Never hide a duplicate ID from document validation.
    for (qsizetype i = 0; i < keep; ++i)
        if (discarded.contains(notes.at(i).id)) return;
    notes.resize(keep);
}

QJsonArray blocksForPage(const B2Page &page, const QVector<MovementMarker> &markers) {
    QJsonArray out;
    const QSize imgSize = page.document.image.size();
    const auto &cands = page.document.candidates;
    QSet<QRect> seen;
    for (int index = 0; index < markers.size(); ++index) {
        const auto &marker = markers[index];
        seen.insert(marker.source.toAlignedRect());
        out.append(QJsonObject{{"id", savedMovementId(page, index)},
                              {"source", rectToJson(marker.source)}, {"dest", rectToJson(marker.destination)}});
    }
    int idx = 0;
    for (const auto &c : cands) {
        const QRect r = c.bounds.intersected(QRect(QPoint(0, 0), imgSize));
        if (r.width() < 14 || r.height() < 14) continue;
        if (isOversizedDetection(r, imgSize) || seen.contains(r)) continue;
        seen.insert(r);
        const QJsonObject rectObj = rectToJson(r);
        out.append(QJsonObject{
            {"id", QString("cand-%1-%2").arg(page.id, QString::number(++idx))},
            {"source", rectObj},
            {"dest", rectObj},
        });
    }
    return out;
}

struct PageEdits {
    QVector<LayoutSequence> sequences;
    std::set<std::tuple<double, double, double, double>> sources;
    QRectF clipping;

    PageEdits(const QJsonObject &jsPage, QSize size) : clipping(QPointF(), QSizeF(size)) {
        // The block order determines which moved slice is visible at an overlap.
        for (const auto &value : jsPage.value("blocks").toArray()) {
            const auto block = value.toObject();
            const auto source = readRect(block.value("source").toObject());
            const auto dest = readRect(block.value("dest").toObject());
            if (std::abs(dest.x() - source.x()) >= 1 || std::abs(dest.y() - source.y()) >= 1 ||
                std::abs(dest.right() - source.right()) >= 1 || std::abs(dest.bottom() - source.bottom()) >= 1 ||
                std::abs(dest.width() - source.width()) >= 1 || std::abs(dest.height() - source.height()) >= 1)
                addMovement(source, dest);
        }
    }

    QRectF readRect(const QJsonObject &r) const {
        return QRectF(QPointF(r.value("x1").toDouble(), r.value("y1").toDouble()),
                      QPointF(r.value("x2").toDouble(), r.value("y2").toDouble())).intersected(clipping);
    }

    void addMovement(const QRectF &source, const QRectF &destination) {
        if (source.width() < 1 || source.height() < 1 || destination.width() < 1 || destination.height() < 1)
            return;
        if (!sources.emplace(source.x(), source.y(), source.width(), source.height()).second) return;
        sequences.append(LayoutSequence{source, {destination}});
    }
};

void updateRecognizedText(Note &note, const QJsonObject &ann, bool composited) {
    // A flattened edit can conceal text still echoed from the original image.
    if (composited || note.isGlobal) {
        note.recognizedText = {};
        return;
    }
    if (!ann.contains("ocrtext") || ann.value("ocrtext") == note.recognizedText.value("text")) return;
    QString text = ann.value("ocrtext").toString().trimmed().left(500);
    if (!text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
    if (text.isEmpty()) {
        note.recognizedText = {};
        return;
    }
    if (note.recognizedText.value("engine").toString().trimmed().isEmpty()) {
#if defined(Q_OS_WIN)
        note.recognizedText.insert("engine", "windows-ocr");
#elif defined(Q_OS_MACOS)
        note.recognizedText.insert("engine", "apple-vision");
#else
        note.recognizedText.insert("engine", "tesseract");
#endif
    }
    note.recognizedText.insert("text", text);
}

Note readAnnotation(const QJsonObject &ann, const Note *previous, PageEdits &edits, bool composited) {
    Note note = previous ? *previous : Note{.id = ann.value("id").toString()};
    note.snapshotNumber = ann.value("number").toInt();
    note.comment = ann.value("text").toString();
    note.embeddedImageId = ann.value("embeddedImageId").toString();
    note.movementSource.reset();
    const QString kind = ann.value("kind").toString("region");
    note.isGlobal = kind == "global";
    updateRecognizedText(note, ann, composited);
    note.isPoint = kind == "point";
    if (note.isPoint) {
        const QJsonObject pt = ann.value("point").toObject();
        note.point = QPoint(pt.value("x").toInt(-1), pt.value("y").toInt(-1));
    } else if (!note.isGlobal) {
        const QJsonObject r = ann.value("rect").toObject();
        note.rect = edits.readRect(r).toAlignedRect();

        if (ann.value("movement").isObject()) {
            const QJsonObject mv = ann.value("movement").toObject();
            const auto srcRect = edits.readRect(mv.value("source").toObject());
            const auto dstRect = edits.readRect(mv.value("rect").toObject());
            note.movementSource = QRectF();
            if (srcRect.width() >= 1.0 && srcRect.height() >= 1.0 &&
                dstRect.width() >= 1.0 && dstRect.height() >= 1.0) {
                note.movementSource = srcRect;
                if (!note.rect.isEmpty()) note.rect = dstRect.toAlignedRect();
                edits.addMovement(srcRect, dstRect);
            }
        }
    }
    if (ann.contains("parent") || note.isGlobal || note.isPoint || note.movementSource) {
        note.parent.reset();
        const auto parent = ann.value("parent").toObject();
        const auto source = edits.readRect(parent.value("source").toObject());
        if (!note.isGlobal && !note.isPoint && !note.movementSource && !source.isEmpty())
            note.parent = ParentLink{source, parent.value("confirmed").toBool() ? ParentState::Child : ParentState::Unknown};
    }
    return note;
}
} // namespace

QJsonArray B2Page::blocks() const {
    return blocksForPage(*this, document.layout ? movementMarkers(*document.layout, document.notes)
                                                : QVector<MovementMarker>{});
}

QJsonObject B2Page::toJson() const {
    QJsonArray annArr;
    QVector<int> noteToMarker;
    const auto markers = document.layout ? movementMarkers(*document.layout, document.notes, &noteToMarker)
                                         : QVector<MovementMarker>{};
    const auto implicitIds = implicitCardIds(*this, markers);
    const auto writeMovement = [this, &markers](QJsonObject &annotation, int index) {
        const auto &marker = markers[index];
        annotation["kind"] = "region";
        annotation["rect"] = rectToJson(marker.destination);
        annotation["blockId"] = savedMovementId(*this, index);
        annotation["movement"] = QJsonObject{
            {"source", rectToJson(marker.source)}, {"rect", rectToJson(marker.destination)},
            {"dx", marker.destination.x() - marker.source.x()}, {"dy", marker.destination.y() - marker.source.y()},
            {"scaleX", marker.destination.width() / marker.source.width()},
            {"scaleY", marker.destination.height() / marker.source.height()},
        };
    };
    for (int noteIndex = 0; noteIndex < document.notes.size(); ++noteIndex) {
        const auto &note = document.notes[noteIndex];
        QJsonObject a;
        a["id"] = note.id;
        a["number"] = noteIndex + 1;
        a["kind"] = note.isGlobal ? "global" : (note.isPoint ? "point" : "region");
        a["text"] = note.comment;
        if (!note.embeddedImageId.isEmpty()) a["embeddedImageId"] = note.embeddedImageId;
        if (!note.isGlobal) {
            if (note.isPoint) {
                a["point"] = QJsonObject{{"x", note.point.x()}, {"y", note.point.y()}};
            } else {
                a["rect"] = rectToJson(note.rect);
            }
        }
        const QString ocrText = note.recognizedText.value("text").toString();
        if (!ocrText.isEmpty()) a["ocrtext"] = ocrText;
        if (note.parent)
            a["parent"] = QJsonObject{{"source", rectToJson(note.parent->source)},
                                      {"confirmed", note.parent->state == ParentState::Child}};
        const int marker = noteToMarker.value(noteIndex, -1);
        if (marker >= 0) writeMovement(a, marker);
        else if (note.movementSource) a["movementCard"] = true;
        annArr.append(a);
    }
    for (int index = 0; index < markers.size(); ++index) {
        if (implicitIds[index].isEmpty()) continue;
        QJsonObject a{{"id", implicitIds[index]}, {"number", annArr.size() + 1}, {"text", ""}};
        writeMovement(a, index);
        annArr.append(a);
    }

    QJsonObject item{
        {"id", id},
        {"name", name},
        {"routeHint", document.capture.value("page").toString(routeHint)},
        {"favorite", document.favorite},
        {"width", document.image.width()},
        {"height", document.image.height()},
        {"imageUrl", mediaUrl},
        {"imageBytes", double(document.png.size())},
        {"isVideo", timestampUs >= 0},
        {"blocks", blocksForPage(*this, markers)},
        {"blocksDetected", document.blocksDetected},
        {"annotations", annArr},
    };
    if (timestampUs >= 0) item.insert("timestampUs", timestampUs);
    if (!document.embeddedImages.isEmpty()) item.insert("embeddedImages", embeddedImagesForProject(document));
    return item;
}

QJsonArray B2Workspace::pagesJson() const {
    QJsonArray result;
    for (const auto &page : pages) result.append(page.toJson());
    return result;
}

Document B2Page::withEdits(const QJsonObject &jsPage) const {
    if (!jsPage.value("annotations").isArray() ||
        (jsPage.contains("blocks") && !jsPage.value("blocks").isArray()) ||
        (!document.embeddedImages.isEmpty() && !jsPage.contains("embeddedImages")))
        outOfSync();
    Document doc = document;
    // All save, copy and AI paths pass through this boundary. A failed edit must
    // never fall back to the original pixels, including a partially decoded PNG.
    const bool composited = jsPage.contains("redactedPngBase64") || !jsPage.value("mosaics").toArray().isEmpty() ||
                            !jsPage.value("brushStrokes").toArray().isEmpty();
    if (composited) {
        const auto rendered = renderedPng(jsPage.value("redactedPngBase64"));
        if (rendered.image.isNull() || rendered.image.size() != doc.image.size())
            throw std::runtime_error(QCoreApplication::translate("h2d::B2Window", "无法合成当前图片上的涂绘或马赛克，请重试。").toStdString());
        doc.image = rendered.image;
        doc.png = rendered.bytes;
    }
    const auto layers = jsPage.value("embeddedImages");
    doc.embeddedImages = layers.isArray() && layers.toArray().isEmpty()
        ? QVector<EmbeddedImage>{} : readEmbeddedImages(layers, doc.image.size());
    doc.notes.clear();
    doc.layout.reset();

    PageEdits edits(jsPage, doc.image.size());
    const QJsonArray anns = jsPage.value("annotations").toArray();
    QHash<QString, int> originalNotes;
    for (int i = 0; i < document.notes.size(); ++i)
        originalNotes.insert(document.notes[i].id, i);
    QVector<int> previousMarkers;
    const auto original = document.layout && document.layout->canvas == doc.image.size()
        ? movementMarkers(*document.layout, document.notes, &previousMarkers) : QVector<MovementMarker>{};
    doc.notes.reserve(anns.size());
    for (const auto &val : anns) {
        const auto ann = val.toObject();
        const int index = originalNotes.value(ann.value("id").toString(), -1);
        const auto *previous = index < 0 ? nullptr : &document.notes[index];
        auto note = readAnnotation(ann, previous, edits, composited);
        const int marker = previousMarkers.value(index, -1);
        if (marker >= 0 && note.movementSource == original[marker].source &&
            note.rect == original[marker].destination.toAlignedRect()) {
            // Only the owning block matters. A change to a different layer must
            // not expand a note anchored to a smaller part of this movement.
            note.movementSource = previous->movementSource;
            note.rect = previous->rect;
        } else if (ann.value("movementCard").toBool() && !note.movementSource &&
                   !note.isGlobal && !note.isPoint && !note.rect.isEmpty()) {
            // Resetting, removing or cropping a moved slice can leave its OCR
            // as a standalone region. Store the new position, not the old path.
            if (marker < 0 && previous && previous->movementSource && note.rect == previous->rect)
                note.movementSource = previous->movementSource;
            else if ((!previous || previous->movementSource) &&
                     !note.recognizedText.value("text").toString().trimmed().isEmpty())
                note.movementSource = QRectF(note.rect);
        }
        doc.notes.append(std::move(note));
    }

    const auto &sequences = edits.sequences;
    if (document.layout && document.layout->canvas == doc.image.size()) {
        const bool sameLayout = std::equal(original.cbegin(), original.cend(), sequences.cbegin(), sequences.cend(),
            [](const MovementMarker &marker, const LayoutSequence &item) {
                return item.source == marker.source && item.destinations.first() == marker.destination;
            });
        if (sameLayout) {
            doc.layout = document.layout;
            discardImplicitCards(*this, original, doc.notes);
        }
    }
    if (!doc.layout && !sequences.isEmpty())
        doc.layout = importLayoutSequences(sequences, doc.image.size());
    synchronizeEmbeddedImageNotes(doc);
    return doc;
}

WorkspaceSnapshot B2Workspace::snapshot(const QJsonObject &payload, SnapshotPurpose purpose) const {
    const bool confirmParents = purpose == SnapshotPurpose::Feedback;
    const QJsonArray jsPages = payload.value("pages").toArray();
    const QJsonArray jsGroupNotes = payload.value("groupNotes").toArray();
    if (pages.isEmpty() || jsPages.size() != pages.size() ||
        (payload.contains("groupNotes") && !payload.value("groupNotes").isArray()) ||
        (!groupNotes.isEmpty() && !payload.contains("groupNotes")))
        outOfSync();
    const auto populated = populatedGroupNotes(jsGroupNotes);
    if (video) {
        if (!populated.isEmpty()) outOfSync();
        VideoProject project = *video;
        project.frames.clear();
        for (int i = 0; i < pages.size(); ++i) {
            const auto &page = pages.at(i);
            const auto edits = jsPages.at(i).toObject();
            if (page.timestampUs < 0 || edits.value("id").toString() != page.id) outOfSync();
            auto document = page.withEdits(edits);
            if (confirmParents) requireConfirmedNoteParents(document);
            if (hasEditableVideoFrame(document))
                project.frames.append({page.timestampUs, std::move(document)});
        }
        return project;
    }
    if (!hasImageSet() && populated.isEmpty()) {
        const auto jsPage = jsPages.first().toObject();
        if (jsPage.value("id").toString() != pages.first().id) outOfSync();
        auto document = pages.first().withEdits(jsPage);
        if (confirmParents) requireConfirmedNoteParents(document);
        return document;
    }

    ImageSet set;
    set.name = setTitle.isEmpty() ? QStringLiteral("EditHere Image Set") : setTitle;
    set.activeId = activePageId;
    set.groupNotes = editableGroupNotes(populated);
    QHash<QString, int> positions;
    for (int i = 0; i < jsPages.size(); ++i)
        positions.insert(jsPages.at(i).toObject().value("id").toString(), i);
    for (const auto &page : pages) {
        const int index = positions.value(page.id, -1);
        if (index < 0) outOfSync();
        set.pages.append({page.id, page.name, page.withEdits(jsPages.at(index).toObject()), index + 1});
    }
    auto issues = collectImageSetNoteIssues(set, confirmParents);
    issues += collectGroupNoteIssues(jsGroupNotes, true);
    if (!issues.isEmpty()) throw DocumentValidationError(issues);
    return set;
}

} // namespace h2d
