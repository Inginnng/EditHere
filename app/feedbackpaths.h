#pragma once
#include "feedbackexport.h"
#include <QCryptographicHash>
#include <QFileInfo>

namespace h2d {
inline FeedbackExportOptions imageSetPageOptions(FeedbackExportOptions options, int number, const QString &id) {
    const auto prefix = QFileInfo(options.imageFile).completeBaseName().left(60);
    options.imageFile = QString("page-%1-%2-%3.png").arg(number).arg(id.left(80), prefix);
    options.previewFile = options.imageFile.chopped(4) + ".annotated.png";
    return options;
}

inline FeedbackExportOptions videoFrameOptions(FeedbackExportOptions options, const QString &id) {
    // Keep generated IDs readable. Imported IDs can differ only in case, end
    // in ".annotated", or exceed a filesystem component limit. Reserve a
    // separate prefix for those IDs so previews and original frames never alias.
    static const QRegularExpression simpleId(QStringLiteral("\\A[a-z0-9_-]{1,200}\\z"));
    const QString stem = simpleId.match(id).hasMatch() ? "frame-" + id
        : "frame~" + QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex());
    options.imageFile = stem + ".png";
    options.previewFile = stem + ".annotated.png";
    return options;
}
} // namespace h2d
