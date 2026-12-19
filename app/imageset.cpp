#include "imageset.h"
#include "feedbackpaths.h"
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
int ImageSet::activePageIndex() const {
    for (int i = 0; i < pages.size(); ++i)
        if (pages[i].id == activeId) return i;
    // Old manifests have no active ID. A CLI edit may also have removed that page.
    return pages.isEmpty() ? -1 : 0;
}
void ImageSetSize::add(const Document &document) {
    if (++pages > MaxImageSetPages)
        throw std::runtime_error(QCoreApplication::translate("h2d", "组图最多允许 64 页，请减少页面数量。").toStdString());
    pixels += qint64(document.image.width()) * document.image.height();
    bytes += document.png.size();
    for (const auto &layer : document.embeddedImages) {
        pixels += qint64(layer.image.width()) * layer.image.height();
        bytes += layer.bytes.size();
    }
    if (pixels > MaxSetPixels || bytes > MaxSetBytes * 3 / 4)
        throw std::runtime_error(QCoreApplication::translate("h2d", "组图总像素超过 1.28 亿或图片总大小超过 384 MiB，请减少或缩小图片。").toStdString());
}
bool isImageSetFile(const QString &path) {
    if (!path.endsWith(".json", Qt::CaseInsensitive) && !path.endsWith(".edithere", Qt::CaseInsensitive)) return false;
    const auto json = root(path);
    return json["schemaVersion"] == ImageSetVersion || json["schemaVersion"] == ImageSetFeedbackVersion;
}
QJsonArray editableGroupNotes(const QJsonArray &notes) {
    // Legacy projects may have only text. Reserve all existing identities first,
    // so a generated ID cannot displace one authored further down the list.
    QSet<QString> ids;
    QSet<int> numbers;
    QJsonArray result;
    for (const auto &value : notes) {
        auto note = value.toObject();
        const auto id = note.value("id").toString();
        const int number = note.value("number").toInt();
        if (id.trimmed().isEmpty() || ids.contains(id)) note.remove("id");
        else ids.insert(id);
        if (number <= 0 || numbers.contains(number)) note.remove("number");
        else numbers.insert(number);
        result.append(note);
    }
    int nextId = 1, nextNumber = 1;
    for (qsizetype i = 0; i < result.size(); ++i) {
        auto note = result.at(i).toObject();
        if (!note.contains("id")) {
            QString id;
            do { id = QStringLiteral("g-%1").arg(nextId++); } while (ids.contains(id));
            note.insert("id", id);
        }
        if (!note.contains("number")) {
            while (numbers.contains(nextNumber)) ++nextNumber;
            note.insert("number", nextNumber++);
        }
        result[i] = note;
    }
    return result;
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
    if (set.name.trimmed().isEmpty() || set.name.size() > 200 || set.pages.isEmpty() || set.pages.size() > MaxImageSetPages) fail("An image set needs a name and 1–64 pages.");
    QSet<QString> ids;
    ImageSetSize size;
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
        size.add(page.document);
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
    if (!json["pages"].isArray() || json["pages"].toArray().size() > MaxImageSetPages) fail("Invalid image set pages.");
    ImageSet set;
    set.name = feedback ? json["set"].toObject()["name"].toString() : json["name"].toString();
    if (json.contains("groupNotes") && !json["groupNotes"].isArray()) fail("Invalid group notes.");
    set.groupNotes = json["groupNotes"].toArray();
    ImageSetSize size;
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
        size.add(document);
        document.title = page["name"].toString();
        set.pages.append({page["id"].toString(), page["name"].toString(), std::move(document)});
    }
    validateImageSet(set);
    if (!feedback) set.activeId = json["activeId"].toString();
    set.activeId = set.pages.at(set.activePageIndex()).id;
    return set;
}
QByteArray serializeImageSet(const ImageSet &set) {
    validateImageSet(set);
    QJsonArray pages;
    for (const auto &page : set.pages) pages.append(QJsonObject{{"id", page.id}, {"name", page.name}, {"document", embeddedProjectObject(page.document)}});
    const auto result = QJsonDocument(QJsonObject{{"schemaVersion", ImageSetVersion}, {"name", set.name},
        {"activeId", set.pages.at(set.activePageIndex()).id}, {"pages", pages},
        {"groupNotes", set.groupNotes}}).toJson(QJsonDocument::Indented);
    if (result.size() > MaxSetBytes) fail("Image set project exceeds 512 MiB.");
    return result;
}
FeedbackBundle buildImageSetFeedbackBundle(const ImageSet &set, const FeedbackExportOptions &options) {
    validateImageSet(set);
    FeedbackBundle bundle;
    QJsonArray index, pages, notes;
    for (int i = 0; i < set.pages.size(); ++i) {
        const auto &page = set.pages[i];
        const auto pageOptions = imageSetPageOptions(options, i + 1, page.id);
        const auto feedback = appendFeedbackPage(page.document, pageOptions, bundle);
        const bool included = !feedback.isEmpty();
        QJsonObject item{{"id", page.id}, {"name", page.name}, {"index", i + 1},
                         {"width", page.document.image.width()}, {"height", page.document.image.height()}};
        if (included) {
            item["imageFile"] = pageOptions.imageFile;
            auto output = item;
            output["feedback"] = feedback;
            pages.append(output);
        }
        item["annotated"] = included;
        index.append(item);
    }
    for (const auto &note : set.groupNotes) notes.append(QJsonObject{{"number", notes.size() + 1}, {"text", note.toObject()["text"]}});
    bundle.annotationCount += int(notes.size());
    auto output = metadata();
    output["set"] = QJsonObject{{"name", set.name}, {"pageCount", set.pages.size()}, {"annotatedPageCount", pages.size()}};
    output["pageIndex"] = index; output["pages"] = pages; output["groupNotes"] = notes;
    bundle.json = QJsonDocument(output).toJson(QJsonDocument::Indented);
    if (bundle.json.size() > MaxSetBytes) fail("Image set feedback exceeds 512 MiB.");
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
    for (const auto &page : set.pages)
        count += documentAnnotationCount(page.document);
    return count;
}
} // namespace h2d
