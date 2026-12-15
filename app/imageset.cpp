#include "imageset.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <stdexcept>

namespace h2d {
namespace {
constexpr qint64 MaxSetBytes = 512LL * 1024 * 1024;
constexpr qint64 MaxSetPixels = 128000000;
[[noreturn]] void fail(const char *message) { throw std::runtime_error(message); }
QJsonObject root(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxSetBytes) fail("Cannot read image set (maximum 512 MiB).");
    QJsonParseError error;
    const auto json = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !json.isObject()) fail("Invalid image set JSON.");
    return json.object();
}
QJsonObject metadata() {
    return {{"$schema", "urn:edithere:image-set-feedback:1"}, {"schemaVersion", ImageSetFeedbackVersion},
            {"tool", QJsonObject{{"name", "EditHere"}, {"version", EDITHERE_VERSION}}},
            {"exportedAt", timestamp()}, {"annotationSpace", "result"}};
}
}
bool isImageSetFile(const QString &path) {
    if (!path.endsWith(".json", Qt::CaseInsensitive) && !path.endsWith(".edithere", Qt::CaseInsensitive)) return false;
    const auto json = root(path);
    return json["schemaVersion"] == ImageSetVersion || json["schemaVersion"] == ImageSetFeedbackVersion;
}
QVector<ValidationIssue> collectGroupNoteIssues(const QJsonArray &notes, bool ignoreBlank) {
    QVector<ValidationIssue> issues;
    int count = 0;
    for (int i = 0; i < notes.size(); ++i) {
        const auto note = notes[i].toObject();
        const auto text = note["text"].toString();
        const bool blank = text.trimmed().isEmpty();
        if (ignoreBlank && blank) continue;
        ++count;
        const auto add = [&](const QString &reason, const QString &field, const QString &expected,
                             int actual, const char *message) {
            ValidationIssue issue{"group_note", reason, field, expected, actual,
                                  QCoreApplication::translate("h2d", message)};
            issue.groupNoteId = note["id"].toString();
            issue.groupNoteIndex = i + 1;
            issues.append(std::move(issue));
        };
        if (count > 1000)
            add("too_many_group_notes", "groupNotes", "<=1000", count, QT_TRANSLATE_NOOP("h2d", "图集最多允许 1000 条批注。"));
        if (text.size() > 10000)
            add("group_note_too_long", "text", "<=10000", int(text.size()), QT_TRANSLATE_NOOP("h2d", "图集批注文字超过 10000 个 UTF-16 码元。"));
        else if (blank)
            add("empty_text", "text", "non_empty", 0, QT_TRANSLATE_NOOP("h2d", "请填写图集批注文字。"));
    }
    return issues;
}

QVector<ValidationIssue> collectImageSetNoteIssues(const ImageSet &set, bool confirmParents) {
    QVector<ValidationIssue> issues;
    for (int i = 0; i < set.pages.size(); ++i) {
        const auto &page = set.pages[i];
        auto pageIssues = collectDocumentValidationIssues(page.document);
        if (confirmParents && pageIssues.isEmpty()) {
            try {
                requireConfirmedNoteParents(page.document);
            } catch (const DocumentValidationError &error) {
                pageIssues = error.issues;
            }
        }
        for (auto &issue : pageIssues) {
            issue.pageId = page.id;
            issue.pageIndex = page.snapshotPageIndex > 0 ? page.snapshotPageIndex : i + 1;
        }
        issues += pageIssues;
    }
    return issues;
}

static void validateImageSetStructure(const ImageSet &set) {
    if (set.name.trimmed().isEmpty() || set.name.size() > 200 || set.pages.isEmpty() || set.pages.size() > 64) fail("An image set needs a name and 1–64 pages.");
    QSet<QString> ids;
    qint64 pixels = 0, bytes = 0;
    for (const auto &page : set.pages) {
        if (page.id.isEmpty() || page.id.size() > 128 || ids.contains(page.id) || QRegularExpression("[^a-zA-Z0-9._-]").match(page.id).hasMatch() || page.name.trimmed().isEmpty() || page.name.size() > 200) fail("Invalid or duplicate image set page.");
        ids.insert(page.id);
        try {
            validateDocument(page.document);
        } catch (DocumentValidationError &error) {
            for (auto &issue : error.issues) {
                issue.pageId = page.id;
                issue.pageIndex = page.snapshotPageIndex > 0 ? page.snapshotPageIndex :
                    int(&page - set.pages.constData()) + 1;
            }
            throw;
        }
        pixels += qint64(page.document.image.width()) * page.document.image.height();
        bytes += page.document.png.size();
        for (const auto &layer : page.document.embeddedImages) {
            pixels += qint64(layer.image.width()) * layer.image.height();
            bytes += layer.bytes.size();
        }
        if (pixels > MaxSetPixels || bytes > MaxSetBytes * 3 / 4) fail("Image set exceeds 128 million pixels or 384 MiB of images.");
    }
}

void validateImageSet(const ImageSet &set) {
    auto issues = collectImageSetNoteIssues(set);
    issues += collectGroupNoteIssues(set.groupNotes);
    if (!issues.isEmpty()) throw DocumentValidationError(issues);
    try {
        validateImageSetStructure(set);
    } catch (const DocumentValidationError &) {
        throw;
    } catch (const std::runtime_error &error) {
        throw DocumentValidationError({{"image_set", "image_set_invalid", "imageSet", "valid",
                                        "invalid", QString::fromUtf8(error.what())}});
    }
}
ImageSet loadImageSet(const QString &path) {
    const auto json = root(path);
    const bool feedback = json["schemaVersion"] == ImageSetFeedbackVersion;
    if (!feedback && json["schemaVersion"] != ImageSetVersion) fail("Unsupported image set version.");
    if (!json["pages"].isArray() || json["pages"].toArray().size() > 64) fail("Invalid image set pages.");
    ImageSet set;
    set.name = feedback ? json["set"].toObject()["name"].toString() : json["name"].toString();
    if (json.contains("groupNotes") && !json["groupNotes"].isArray()) fail("Invalid group notes.");
    set.groupNotes = json["groupNotes"].toArray();
    qint64 pixels = 0;
    for (const auto &value : json["pages"].toArray()) {
        const auto page = value.toObject();
        Document document;
        if (feedback) {
            if (page.contains("document") || page.contains("path")) fail("Invalid image set pages.");
            const auto data = page["feedback"].toObject();
            const auto image = data["image"].toObject();
            const auto mode = image["mode"].toString();
            if (mode == "file" || mode == "none") {
                const auto filename = page["imageFile"].toString();
                if (!safeFeedbackImageName(filename) || (mode == "file" && image["file"] != filename))
                    fail("Invalid image set pages.");
                document = loadFeedbackFile(data, path, filename);
            } else {
                document = loadFeedback(data, {});
            }
        } else if (page.contains("document")) {
            document = loadDocumentObject(page["document"].toObject(), path);
        } else {
            const QString reference = page["path"].toString();
            if (reference.isEmpty() || reference.contains(QChar::Null)) fail("A page image path is required.");
            const auto filePath = QFileInfo(path).dir().absoluteFilePath(reference);
            if (page.contains("sha256")) {
                QFile image(filePath);
                if (!image.open(QIODevice::ReadOnly) || image.size() > MaxImageFileBytes) fail("Cannot read page image.");
                const auto hash = QString::fromLatin1(QCryptographicHash::hash(image.readAll(), QCryptographicHash::Sha256).toHex());
                if (page["sha256"].toString() != hash) fail("Page image changed; update its manifest with image-set upsert.");
            }
            document = loadDocument(filePath);
        }
        if (!feedback && page.contains("favorite")) {
            if (!page["favorite"].isBool()) fail("Invalid page favorite.");
            document.favorite = page["favorite"].toBool();
        }
        pixels += qint64(document.image.width()) * document.image.height();
        for (const auto &layer : document.embeddedImages) pixels += qint64(layer.image.width()) * layer.image.height();
        if (pixels > MaxSetPixels) fail("Image set exceeds 128 million pixels.");
        document.title = page["name"].toString();
        set.pages.append({page["id"].toString(), page["name"].toString(), std::move(document)});
    }
    validateImageSet(set);
    return set;
}
QByteArray serializeImageSet(const ImageSet &set) {
    validateImageSet(set);
    QJsonArray pages;
    for (const auto &page : set.pages) pages.append(QJsonObject{{"id", page.id}, {"name", page.name}, {"document", embeddedProjectObject(page.document)}});
    const auto result = QJsonDocument(QJsonObject{{"schemaVersion", ImageSetVersion}, {"name", set.name}, {"pages", pages}, {"groupNotes", set.groupNotes}}).toJson(QJsonDocument::Indented);
    if (result.size() > MaxSetBytes) fail("Image set project exceeds 512 MiB.");
    return result;
}
FeedbackBundle buildImageSetFeedbackBundle(const ImageSet &set, const FeedbackExportOptions &options) {
    validateImageSet(set);
    FeedbackBundle bundle;
    QJsonArray index, pages, notes;
    for (int i = 0; i < set.pages.size(); ++i) {
        const auto &page = set.pages[i];
        const bool included = hasPageFeedback(page.document, options.includeRecognizedText);
        QJsonObject item{{"id", page.id}, {"name", page.name}, {"index", i + 1},
                         {"width", page.document.image.width()}, {"height", page.document.image.height()}};
        if (included) {
            auto pageOptions = options;
            const auto prefix = QFileInfo(options.imageFile).completeBaseName().left(60);
            pageOptions.imageFile = QString("page-%1-%2-%3.png").arg(i + 1).arg(page.id.left(80), prefix);
            pageOptions.previewFile = pageOptions.imageFile.chopped(4) + ".annotated.png";
            item["imageFile"] = pageOptions.imageFile;
            auto output = item;
            output["feedback"] = appendFeedbackPage(page.document, pageOptions, bundle);
            pages.append(output);
        }
        item["annotated"] = included;
        index.append(item);
    }
    for (const auto &note : set.groupNotes) notes.append(QJsonObject{{"number", notes.size() + 1}, {"text", note.toObject()["text"]}});
    auto output = metadata();
    output["set"] = QJsonObject{{"name", set.name}, {"pageCount", set.pages.size()}, {"annotatedPageCount", pages.size()}};
    output["pageIndex"] = index; output["pages"] = pages; output["groupNotes"] = notes;
    bundle.json = QJsonDocument(output).toJson(QJsonDocument::Indented);
    return bundle;
}
QByteArray serializeImageSetFeedback(const ImageSet &set, bool embed, bool compress, bool includeRecognizedText) {
    // The legacy compress flag is ignored: embedded originals stay lossless, the
    // same rule app/model.h documents for single-picture feedback.
    Q_UNUSED(compress);
    FeedbackExportOptions options; options.mode = embed ? ImageExportMode::Embedded : ImageExportMode::None;
    options.includeRecognizedText = includeRecognizedText;
    return buildImageSetFeedbackBundle(set, options).json;
}
int imageSetAnnotationCount(const ImageSet &set) {
    int count = set.groupNotes.size();
    for (const auto &page : set.pages) {
        count += page.document.notes.size();
        if (page.document.layout) for (const auto &marker : movementMarkers(*page.document.layout, page.document.notes)) if (marker.noteIndex < 0) ++count;
    }
    return count;
}
} // namespace h2d
