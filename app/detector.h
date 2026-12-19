#pragma once
#include "model.h"
namespace h2d {
bool isOversizedDetection(QRectF bounds, QSize canvas);
QVector<Candidate> detectTableBlocks(const QImage &image);
QVector<Candidate> detectBlocks(const QImage &image);
void mergeDetectedBlocks(QVector<Candidate> &captured, QVector<Candidate> detected);
} // namespace h2d
