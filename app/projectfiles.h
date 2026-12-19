#pragma once
#include "feedbackexport.h"
#include <QStringList>

namespace h2d {
// Prevent manual saves from occupying a pending Agent bundle's destinations.
void requireUnreservedSavePath(const QString &dest, const QString &output, const FeedbackExportOptions &options,
                               const QStringList &pageIds = {}, const QStringList &frameIds = {});
// Register only EditHere's own handler. Existing default applications are preserved.
bool registerProjectFileAssociation(QString *error = nullptr);
} // namespace h2d
