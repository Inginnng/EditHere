#pragma once
#include "feedbackexport.h"
#include <QList>
#include <QUrl>

namespace h2d {
// Publish a complete bundle before transferring its URLs to the clipboard.
enum class ClipboardNaming { FirstComment, Fixed };
QList<QUrl> writeClipboardFeedback(const FeedbackBundle &bundle, const QString &configuredDir,
                                  ClipboardNaming naming = ClipboardNaming::FirstComment);
} // namespace h2d
