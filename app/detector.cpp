#include "detector.h"
#include <algorithm>
#include <functional>
#include <utility>
namespace h2d {
namespace {
constexpr double duplicateOverlap = .87;
qint64 area(QRect r) {
    return qint64(r.width()) * r.height();
}
double overlap(QRect a, QRect b) {
    const auto intersection = area(a.intersected(b));
    return double(intersection) / std::max<qint64>(1, area(a) + area(b) - intersection);
}
void components(const QVector<int> &map, int w, int h, bool ignoreZero,
                const std::function<void(QRect, int)> &found) {
    QVector<quint8> seen(w * h);
    QVector<int> queue(w * h);
    for (int origin = 0; origin < map.size(); ++origin) {
        if (seen[origin] || (ignoreZero && !map[origin]))
            continue;
        int head = 0, tail = 1, left = origin % w, right = left, top = origin / w, bottom = top;
        queue[0] = origin;
        seen[origin] = 1;
        int value = map[origin];
        auto visit = [&](int i) {
            if (!seen[i] && map[i] == value) {
                seen[i] = 1;
                queue[tail++] = i;
            }
        };
        while (head < tail) {
            int i = queue[head++], x = i % w, y = i / w;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
            if (x)
                visit(i - 1);
            if (x + 1 < w)
                visit(i + 1);
            if (y)
                visit(i - w);
            if (y + 1 < h)
                visit(i + w);
        }
        found({left, top, right - left + 1, bottom - top + 1}, tail);
    }
}
} // namespace
bool isOversizedDetection(QRectF bounds, QSize canvas) {
    // Use image pixels so zoom and window size cannot change which blocks are detected.
    constexpr double maxAreaFraction = 0.60;
    return bounds.width() * bounds.height() > double(canvas.width()) * canvas.height() * maxAreaFraction;
}
QVector<Candidate> detectBlocks(const QImage &original) {
    if (original.width() < 16 || original.height() < 16)
        return {};
    constexpr int maxSide = 1100;
    const QImage sample = original.width() > maxSide || original.height() > maxSide
        ? original.scaled(maxSide, maxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation) : original;
    const QImage image = sample.convertToFormat(QImage::Format_RGB32);
    const int w = image.width(), h = image.height();
    QVector<int> colors(w * h);
    QVector<Candidate> proposals;
    const int sampleSpan = (std::max(original.width(), original.height()) + maxSide - 1) / maxSide;
    auto add = [&](QRect r, QString method, QString label) {
        int x = int(std::floor(double(r.x()) * original.width() / w)),
            y = int(std::floor(double(r.y()) * original.height() / h));
        int xx = int(std::ceil(double(r.x() + r.width()) * original.width() / w)),
            yy = int(std::ceil(double(r.y() + r.height()) * original.height() / h));
        QRect b(x, y, xx - x, yy - y);
        if (b.width() < 12 || b.height() < 10 || isOversizedDetection(b, original.size()))
            return;
        auto target = manualTarget();
        target["source"] = "vision";
        target["label"] = label;
        target["method"] = method;
        proposals.append({b, target, sampleSpan});
    };
    for (int y = 0; y < h; y++) {
        const auto row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < w; x++) {
            QRgb v = row[x];
            colors[y * w + x] = ((qRed(v) >> 4) << 8) | ((qGreen(v) >> 4) << 4) | (qBlue(v) >> 4);
        }
    }
    components(colors, w, h, false, [&](QRect r, int count) {
        if (r.width() < 24 || r.height() < 18 || count < 220)
            return;
        double fill = double(count) / area(r);
        int color = colors[r.y() * w + r.x()], matches = 0, border = 0;
        for (int x = r.x(); x < r.x() + r.width(); x++) {
            matches += colors[r.y() * w + x] == color;
            matches += colors[(r.y() + r.height() - 1) * w + x] == color;
            border += 2;
        }
        for (int y = r.y(); y < r.y() + r.height(); y++) {
            matches += colors[y * w + r.x()] == color;
            matches += colors[y * w + r.x() + r.width() - 1] == color;
            border += 2;
        }
        if (fill > .7 || (fill > .2 && double(matches) / border > .86))
            add(r, "color-region", QT_TRANSLATE_NOOP("EditHere", "色块区域"));
    });
    auto difference = [](QRgb a, QRgb b) {
        return std::max(
            {std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
    };
    // Integrate edges in one pass. No full-size edge map is needed, and
    // the completed color pass can lend its storage to the dilation mask.
    QVector<int> summed((w + 1) * (h + 1));
    for (int y = 0; y < h; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        const auto *below = y + 1 < h ? reinterpret_cast<const QRgb *>(image.constScanLine(y + 1)) : nullptr;
        int count = 0;
        for (int x = 0; x < w; ++x) {
            if (y > 0 && below && x > 0 && x + 1 < w &&
                (difference(row[x], row[x + 1]) > 36 || difference(row[x], below[x]) > 36))
                ++count;
            summed[(y + 1) * (w + 1) + x + 1] = summed[y * (w + 1) + x + 1] + count;
        }
    }
    auto dilated = std::move(colors);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int l = std::max(0, x - 3), r = std::min(w, x + 4), t = std::max(0, y - 1),
                b = std::min(h, y + 2);
            dilated[y * w + x] = summed[b * (w + 1) + r] - summed[t * (w + 1) + r] - summed[b * (w + 1) + l] +
                                     summed[t * (w + 1) + l] >
                                 0;
        }
    components(dilated, w, h, true, [&](QRect r, int count) {
        if (r.width() >= 24 && r.height() >= 14 && count >= 80) {
            r.adjust(2, 0, -2, 0);
            add(r, "edge-region", QT_TRANSLATE_NOOP("EditHere", "内容区域"));
        }
    });
    std::stable_sort(proposals.begin(), proposals.end(),
                     [](auto &a, auto &b) { return area(a.bounds) < area(b.bounds); });
    QVector<Candidate> output;
    for (const auto &p : proposals) {
        bool duplicate = false;
        for (const auto &c : output)
            if (overlap(p.bounds, c.bounds) > duplicateOverlap) {
                duplicate = true;
                break;
            }
        if (!duplicate)
            output.append(p);
    }
    constexpr int maxCandidates = 220;
    if (output.size() > maxCandidates) {
        QVector<Candidate> sampled;
        sampled.reserve(maxCandidates);
        // Sample the complete size range instead of dropping every large region.
        // Stable area ordering also spreads equal-sized cells across the image.
        for (int i = 0; i < maxCandidates; ++i) {
            const qsizetype index = qint64(i) * (output.size() - 1) / (maxCandidates - 1);
            sampled.append(output[index]);
        }
        output = std::move(sampled);
    }
    auto structured = detectTableBlocks(original);
    if (structured.isEmpty())
        return output;
    QVector<Candidate> other;
    for (const auto &candidate : output) {
        const bool duplicate = std::any_of(structured.cbegin(), structured.cend(), [&](const auto &table) {
            return overlap(candidate.bounds, table.bounds) > duplicateOverlap;
        });
        if (!duplicate)
            other.append(candidate);
    }
    const int count = std::min(int(other.size()), 480 - int(structured.size()));
    for (int i = 0; i < count; ++i)
        structured.append(other[count == 1 ? 0 : qint64(i) * (other.size() - 1) / (count - 1)]);
    return structured;
}
void mergeDetectedBlocks(QVector<Candidate> &captured, QVector<Candidate> detected) {
    if (captured.isEmpty()) {
        captured = std::move(detected);
        return;
    }
    // Keep the already published screen bounds, order and native metadata. Only
    // compare across passes: a table can legitimately contain a nearly full row.
    detected.removeIf([&](const Candidate &candidate) {
        const QRect b = candidate.bounds;
        return std::any_of(captured.cbegin(), captured.cend(), [&](const Candidate &prior) {
            const QRect a = prior.bounds;
            if (a == b)
                return true;
            // Each pass can round an edge by half a sample. Cap the combined
            // allowance so that large nested panels keep their own borders.
            const int edgeTolerance = std::clamp((prior.sampleSpan + candidate.sampleSpan + 1) / 2, 3, 5);
            return std::abs(a.left() - b.left()) <= edgeTolerance &&
                   std::abs(a.top() - b.top()) <= edgeTolerance &&
                   std::abs(a.right() - b.right()) <= edgeTolerance &&
                   std::abs(a.bottom() - b.bottom()) <= edgeTolerance &&
                   overlap(a, b) > duplicateOverlap && prior.target.value("source") != "manual";
        });
    });
    captured += std::move(detected);
}
} // namespace h2d
