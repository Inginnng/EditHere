#pragma once
#include "model.h"
#include <QJsonArray>

namespace h2d {
inline constexpr auto ImageSetVersion = "edithere-image-set-1";
inline constexpr auto ImageSetFeedbackVersion = "image-set-feedback-1";
inline constexpr int MaxImageSetPages = 64;
struct ImageSetSize {
    int pages = 0;
    qint64 pixels = 0, bytes = 0;
    void add(const Document &document);
};
struct ImageSetPage {
    QString id, name;
    Document document;
    int snapshotPageIndex = 0;
};
struct ImageSet {
    QString name;
    QVector<ImageSetPage> pages;
    QJsonArray groupNotes;
    bool dirty = false;
    QString activeId;
    int activePageIndex() const;
};
bool isImageSetFile(const QString &path);
ImageSet loadImageSet(const QString &path);
QVector<ValidationIssue> collectImageSetNoteIssues(const ImageSet &set, bool confirmParents = false);
QJsonArray editableGroupNotes(const QJsonArray &notes);
QVector<ValidationIssue> collectGroupNoteIssues(const QJsonArray &notes, bool ignoreBlank = false);
void validateImageSet(const ImageSet &set);
QByteArray serializeImageSet(const ImageSet &set);
QByteArray serializeImageSetFeedback(const ImageSet &set, bool embed = true, bool compress = false, bool includeRecognizedText = true);
FeedbackBundle buildImageSetFeedbackBundle(const ImageSet &set, const FeedbackExportOptions &options = {});
int imageSetAnnotationCount(const ImageSet &set);
} // namespace h2d
