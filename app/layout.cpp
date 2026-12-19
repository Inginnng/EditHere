#include "layout.h"
#include "detector.h"
#include "model.h"
#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QPainter>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>
namespace h2d {
namespace {
// Free functions have no tr(); the enclosing "h2d" context groups them so the
// translation file stays easy to review.
inline QString tr(const char *text) {
    return QCoreApplication::translate("h2d", text);
}
void require(bool condition, const QString &message) {
    if (!condition)
        throw std::runtime_error(message.toStdString());
}
constexpr double epsilon = 1e-7;
bool positive(QRectF r) {
    return r.width() > epsilon && r.height() > epsilon;
}
bool contains(QRectF r, QPointF p) {
    return p.x() >= r.left() && p.x() < r.right() && p.y() >= r.top() && p.y() < r.bottom();
}
QRectF sourcePart(const LayoutPiece &piece, QRectF destination) {
    const auto s = piece.source, d = piece.destination;
    return {s.x() + (destination.x() - d.x()) * s.width() / d.width(),
            s.y() + (destination.y() - d.y()) * s.height() / d.height(),
            destination.width() * s.width() / d.width(), destination.height() * s.height() / d.height()};
}
// Split a visible rectangle once. Groups share references, never duplicate pixels.
QStringList cut(LayoutState &state, QRectF region) {
    QVector<LayoutPiece> next;
    next.reserve(state.pieces.size());
    QHash<QString, QStringList> replacements;
    QStringList selected;
    for (const auto &piece : std::as_const(state.pieces)) {
        const QRectF d = piece.destination, intersection = d.intersected(region);
        if (!positive(intersection)) {
            next.append(piece);
            continue;
        }
        if (intersection == d) {
            next.append(piece);
            selected.append(piece.id);
            continue;
        }
        const QRectF parts[]{
            {d.left(), d.top(), d.width(), intersection.top() - d.top()},
            {d.left(), intersection.bottom(), d.width(), d.bottom() - intersection.bottom()},
            {d.left(), intersection.top(), intersection.left() - d.left(), intersection.height()},
            {intersection.right(), intersection.top(), d.right() - intersection.right(),
             intersection.height()},
            intersection};
        QStringList ids;
        for (const auto &part : parts) {
            if (!positive(part))
                continue;
            QString id = uniqueId();
            next.append({id, sourcePart(piece, part), part});
            ids.append(id);
            if (part == intersection)
                selected.append(id);
        }
        replacements.insert(piece.id, ids);
        require(next.size() <= MaxLayoutPieces, tr("区域过于复杂，请减少手动切分"));
    }
    require(next.size() <= MaxLayoutPieces, tr("区域过于复杂，请减少手动切分"));
    if (replacements.isEmpty())
        return selected;
    for (auto &group : state.groups) {
        // The state is a copy-on-write snapshot. Only rebuild memberships for
        // groups that actually referenced a split piece.
        const auto &existing = std::as_const(group.pieces);
        QStringList ids;
        for (qsizetype i = 0; i < existing.size(); ++i) {
            const auto found = replacements.constFind(existing[i]);
            if (found != replacements.cend()) {
                if (ids.isEmpty())
                    ids = existing.first(i);
                ids += found.value();
            } else if (!ids.isEmpty()) {
                ids.append(existing[i]);
            }
        }
        if (!ids.isEmpty())
            group.pieces = std::move(ids);
    }
    state.pieces = std::move(next);
    return selected;
}
bool close(double a, double b) {
    return std::abs(a - b) <= epsilon;
}
bool sameRectangle(QRectF a, QRectF b) {
    return close(a.left(), b.left()) && close(a.top(), b.top()) && close(a.right(), b.right()) &&
           close(a.bottom(), b.bottom());
}
struct ChangeRegion {
    QRectF from, to;
    int layer = 0;
    bool active = true;
};
bool sameTransform(const ChangeRegion &a, const ChangeRegion &b) {
    const double sx = a.to.width() / a.from.width(), sy = a.to.height() / a.from.height();
    QRectF mapped(a.to.x() + (b.from.x() - a.from.x()) * sx, a.to.y() + (b.from.y() - a.from.y()) * sy,
                  b.from.width() * sx, b.from.height() * sy);
    return sameRectangle(mapped, b.to);
}
bool adjacent(QRectF a, QRectF b, bool horizontal) {
    return horizontal
               ? close(a.top(), b.top()) && close(a.height(), b.height()) && close(a.right(), b.left())
               : close(a.left(), b.left()) && close(a.width(), b.width()) && close(a.bottom(), b.top());
}
bool mergeKeepsDrawingOrder(const QVector<ChangeRegion> &regions, int a, int b) {
    const auto &earlier = regions[regions[a].layer < regions[b].layer ? a : b];
    const auto &later = regions[regions[a].layer < regions[b].layer ? b : a];
    for (int i = 0; i < regions.size(); ++i) {
        const auto &other = regions[i];
        if (i != a && i != b && other.active && other.layer > earlier.layer && other.layer < later.layer &&
            positive(earlier.to.intersected(other.to)))
            return false;
    }
    return true;
}
QVector<ChangeRegion> combinedChanges(const LayoutState &state) {
    QVector<ChangeRegion> regions;
    for (int i = 0; i < state.pieces.size(); ++i) {
        const auto &piece = state.pieces[i];
        if (!sameRectangle(piece.source, piece.destination))
            regions.append({piece.source, piece.destination, i});
    }
    // Full shared edges and an identical affine transform allow a rectangular
    // component to absorb detector-only subdivisions. Never merge across a hole
    // or move an earlier layer over a different, intersecting change.
    bool merged;
    do {
        merged = false;
        for (bool horizontal : {true, false}) {
            QVector<int> order;
            for (int i = 0; i < regions.size(); ++i)
                if (regions[i].active)
                    order.append(i);
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                auto ra = regions[a].from, rb = regions[b].from;
                if (horizontal)
                    return std::make_tuple(ra.y(), ra.height(), ra.x()) <
                           std::make_tuple(rb.y(), rb.height(), rb.x());
                return std::make_tuple(ra.x(), ra.width(), ra.y()) <
                       std::make_tuple(rb.x(), rb.width(), rb.y());
            });
            int previous = -1;
            for (int current : order) {
                if (previous >= 0 && adjacent(regions[previous].from, regions[current].from, horizontal) &&
                    sameTransform(regions[previous], regions[current]) &&
                    mergeKeepsDrawingOrder(regions, previous, current)) {
                    auto &a = regions[previous];
                    auto &b = regions[current];
                    a.from = a.from.united(b.from);
                    a.to = a.to.united(b.to);
                    a.layer = std::max(a.layer, b.layer);
                    b.active = false;
                    merged = true;
                } else {
                    previous = current;
                }
            }
        }
    } while (merged);
    regions.erase(
        std::remove_if(regions.begin(), regions.end(), [](const auto &region) { return !region.active; }),
        regions.end());
    std::sort(regions.begin(), regions.end(), [](const auto &a, const auto &b) { return a.layer < b.layer; });
    return regions;
}
QJsonObject geometry(QRectF r) {
    return {{"x1", r.left()}, {"y1", r.top()}, {"x2", r.right()}, {"y2", r.bottom()}};
}
void keys(const QJsonObject &object, const QStringList &expected) {
    require(object.size() == expected.size(), tr("布局字段缺失或包含未知字段"));
    for (const auto &key : expected)
        require(object.contains(key), tr("布局字段不完整"));
}
QRectF rectangle(const QJsonValue &value) {
    require(value.isObject(), tr("布局坐标格式不正确"));
    auto o = value.toObject();
    keys(o, {"x1", "y1", "x2", "y2"});
    for (const auto &v : o)
        require(v.isDouble() && std::isfinite(v.toDouble()) && std::abs(v.toDouble()) <= 1000000,
                tr("布局坐标必须是有限数值"));
    QRectF r(QPointF(o["x1"].toDouble(), o["y1"].toDouble()),
             QPointF(o["x2"].toDouble(), o["y2"].toDouble()));
    require(positive(r), tr("布局区域尺寸必须为正"));
    return r;
}
bool fits(QRectF r, QSize size) {
    return positive(r) && std::isfinite(r.x()) && std::isfinite(r.y()) && std::isfinite(r.width()) &&
           std::isfinite(r.height()) && r.left() >= -epsilon && r.top() >= -epsilon &&
           r.right() <= size.width() + epsilon && r.bottom() <= size.height() + epsilon;
}
void appendCanvasGroup(LayoutState &state) {
    QStringList all;
    for (const auto &piece : state.pieces)
        all.append(piece.id);
    state.groups.append({uniqueId(), QT_TRANSLATE_NOOP("EditHere", "整个图片"), "canvas",
                         QRectF(QPointF(0, 0), state.canvas), all});
}
} // namespace
LayoutState createLayout(QSize size, const QVector<Candidate> &input) {
    require(size.width() > 0 && size.height() > 0 && qint64(size.width()) * size.height() <= MaxPixels,
            tr("图片尺寸不正确"));
    LayoutState state;
    state.canvas = size;
    state.movements.emplace();
    QRectF full(QPointF(0, 0), size);
    state.pieces.append({uniqueId(), full, full});
    auto candidates = input;
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        const bool tableA = a.target["method"].toString().startsWith("table-");
        const bool tableB = b.target["method"].toString().startsWith("table-");
        if (tableA != tableB)
            return tableA;
        return qint64(a.bounds.width()) * a.bounds.height() < qint64(b.bounds.width()) * b.bounds.height();
    });
    QVector<QRectF> seen;
    for (const auto &candidate : candidates) {
        QRectF bounds = QRectF(candidate.bounds).intersected(full);
        if (!positive(bounds) || isOversizedDetection(bounds, size) || seen.contains(bounds) ||
            state.groups.size() >= MaxLayoutGroups - 1)
            continue;
        LayoutState next = state;
        try {
            auto ids = cut(next, bounds);
            if (ids.isEmpty())
                continue;
            next.groups.append(
                {uniqueId(), candidate.target["label"].toString().left(1000), "detected", bounds, ids});
            state = std::move(next);
            seen.append(bounds);
        } catch (
            const std::runtime_error &) { /* Keep existing regions when the partition limit is reached. */
        }
    }
    appendCanvasGroup(state);
    return state;
}
static QString addLayoutRegionUnchecked(LayoutState &state, QRectF bounds, const QString &label,
                                       qsizetype referenceLimit = -1) {
    bounds = bounds.intersected(QRectF(QPointF(0, 0), state.canvas));
    if (!positive(bounds))
        return {};
    LayoutState next = state;
    auto members = cut(next, bounds);
    if (members.isEmpty())
        return {};
    // A cut inside a moved component can intersect both it and the hidden
    // background. Pixels with the same transform do not overlap, so their
    // summed area tells us when that foreground fully covers the cut.
    if (members.size() > 1) {
        const QSet<QString> selected(members.cbegin(), members.cend());
        QStringList foreground;
        std::optional<ChangeRegion> layer;
        double covered = 0;
        for (const auto &piece : std::as_const(next.pieces)) {
            if (!selected.contains(piece.id) || sameRectangle(piece.source, piece.destination))
                continue;
            const ChangeRegion part{piece.source, piece.destination};
            if (layer && !sameTransform(*layer, part)) {
                layer.reset();
                break;
            }
            layer = part;
            foreground.append(piece.id);
            covered += piece.destination.width() * piece.destination.height();
        }
        const double area = bounds.width() * bounds.height();
        if (layer && std::abs(covered - area) <= area * epsilon)
            members = std::move(foreground);
    }
    if (referenceLimit >= 0) {
        qsizetype references = members.size();
        for (const auto &group : next.groups) {
            references += group.pieces.size();
            require(references <= referenceLimit, tr("布局区域引用数量超出限制"));
        }
    }
    // Store original pixel-space bounds from the member pieces' sources so
    // originalGroupBounds stays stable even if pieces are later removed from
    // this group by the B1 parent-detachment logic.
    const QSet<QString> memberSet(members.begin(), members.end());
    QRectF sourceBounds;
    for (const auto &piece : next.pieces)
        if (memberSet.contains(piece.id))
            sourceBounds = sourceBounds.isEmpty() ? piece.source : sourceBounds.united(piece.source);
    QString id = uniqueId();
    next.groups.append({id, label.left(1000), "manual", sourceBounds, members});
    state = std::move(next);
    return id;
}
QString addLayoutRegion(LayoutState &state, QRectF bounds, const QString &label) {
    require(state.groups.size() < MaxLayoutGroups, tr("最多支持 512 个可选区域"));
    return addLayoutRegionUnchecked(state, bounds, label);
}
QRectF layoutResetBounds(const LayoutState &state, const LayoutGroup &group) {
    if (group.origin == "canvas")
        return {};
    for (const auto &movement : layoutMovements(state))
        if (movement.groupId == group.id && !sameRectangle(movement.source, movement.destination))
            // A detached child may have shortened the parent's bounds. Reverse
            // the original transform without stretching the remaining pixels.
            return transformedRectangle(layoutBounds(state, group.id), movement.destination, movement.source);
    return {};
}
bool dismissLayoutGroup(LayoutState &state, QString id) {
    const auto group = std::find_if(state.groups.cbegin(), state.groups.cend(), [&](const LayoutGroup &g) {
        return g.id == id;
    });
    if (group == state.groups.cend() || group->origin == "canvas")
        return false;
    auto movements = layoutMovements(state);
    const auto cut = std::find_if(movements.begin(), movements.end(), [&](const LayoutMovement &item) {
        return item.groupId == id;
    });
    if (cut != movements.end()) {
        // A moved child was detached from its ancestors. Rejoin only its
        // nearest active parent, preserving independently moved descendants.
        QSet<QString> moved;
        LayoutMovement *parent = nullptr;
        for (auto &other : movements) {
            if (other.groupId.isEmpty() || sameRectangle(other.source, other.destination))
                continue;
            moved.insert(other.groupId);
            if (!other.source.contains(cut->source) || sameRectangle(other.source, cut->source))
                continue;
            if (!parent || other.source.width() * other.source.height() <
                               parent->source.width() * parent->source.height())
                parent = &other;
        }
        // Crossed groups can share pixels. Do not reset another active move.
        QSet<QString> restore(group->pieces.cbegin(), group->pieces.cend()), layer;
        for (const auto &other : std::as_const(state.groups)) {
            if (other.id == id || !moved.contains(other.id))
                continue;
            for (const auto &piece : other.pieces)
                restore.remove(piece);
            if (parent && other.id == parent->groupId)
                layer = QSet<QString>(other.pieces.cbegin(), other.pieces.cend());
        }
        if (parent && !restore.isEmpty()) {
            // A parent first moved after a cut can have a trajectory for only the remaining frame.
            std::optional<ChangeRegion> transform;
            for (const auto &piece : std::as_const(state.pieces)) {
                if (!layer.contains(piece.id))
                    continue;
                const ChangeRegion part{piece.source, piece.destination};
                if (transform && !sameTransform(*transform, part)) {
                    transform.reset();
                    break;
                }
                transform = part;
            }
            if (transform) {
                const auto frame = transformedRectangle(parent->source, transform->from, transform->to);
                if (fits(frame, state.canvas) && !sameRectangle(frame, parent->destination))
                    parent->destination = frame;
            }
        }
        QStringList returned;
        for (auto &piece : state.pieces) {
            if (!restore.contains(piece.id))
                continue;
            piece.destination = parent ? transformedRectangle(piece.source, parent->source, parent->destination)
                                       : piece.source;
            returned.append(piece.id);
        }
        if (!layer.isEmpty() && !returned.isEmpty()) {
            // Return pixels to the parent's paint order so layers above it stay visible.
            auto &pieces = state.pieces;
            const auto returnedStart = std::stable_partition(pieces.begin(), pieces.end(),
                [&](const LayoutPiece &piece) { return !restore.contains(piece.id); });
            const auto lastParent = std::find_if(std::make_reverse_iterator(returnedStart), pieces.rend(),
                [&](const LayoutPiece &piece) { return layer.contains(piece.id); });
            std::rotate(lastParent.base(), returnedStart, pieces.end());
        }
        for (auto &other : state.groups) {
            if (other.origin == "canvas" || !other.originalBounds.contains(cut->source) ||
                sameRectangle(other.originalBounds, cut->source))
                continue;
            if (!parent || other.id != parent->groupId) {
                if (moved.contains(other.id) || (parent && !std::all_of(other.pieces.cbegin(), other.pieces.cend(),
                        [&](const QString &piece) { return layer.contains(piece); })))
                    continue;
            }
            const QSet<QString> existing(other.pieces.cbegin(), other.pieces.cend());
            for (const auto &piece : std::as_const(returned))
                if (!existing.contains(piece))
                    other.pieces.append(piece);
        }
    }
    if (movements.removeIf([&](const LayoutMovement &movement) { return movement.groupId == id; }))
        state.movements = std::move(movements);
    state.groups.removeIf([&](const LayoutGroup &g) { return g.id == id; });
    if (state.groups.isEmpty())
        appendCanvasGroup(state);
    return true;
}
QRectF layoutBounds(const LayoutState &state, const QString &groupId) {
    QStringList ids;
    for (const auto &group : state.groups)
        if (group.id == groupId) {
            ids = group.pieces;
            break;
        }
    QSet<QString> selected(ids.begin(), ids.end());
    QRectF result;
    for (const auto &piece : state.pieces)
        if (selected.contains(piece.id))
            result = result.isEmpty() ? piece.destination : result.united(piece.destination);
    return result;
}
QVector<QRectF> layoutGroupBounds(const LayoutState &state, bool includeCanvas) {
    QHash<QString, QRectF> pieces;
    pieces.reserve(state.pieces.size());
    for (const auto &piece : state.pieces)
        pieces.insert(piece.id, piece.destination);
    QVector<QRectF> result(state.groups.size());
    for (qsizetype i = 0; i < state.groups.size(); ++i) {
        const auto &group = state.groups[i];
        if (!includeCanvas && group.origin == "canvas")
            continue;
        auto &bounds = result[i];
        for (const auto &id : group.pieces)
            bounds = bounds.united(pieces.value(id));
    }
    return result;
}
QVector<LayoutChoice> layoutChoices(const LayoutState &state, QPointF point, bool includeCanvas) {
    const auto bounds = layoutGroupBounds(state, includeCanvas);
    QVector<LayoutChoice> result;
    for (qsizetype i = 0; i < state.groups.size(); ++i) {
        const auto &group = state.groups[i];
        if (contains(bounds[i], point))
            result.append({group.id, group.label, bounds[i]});
    }
    std::stable_sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
        return a.bounds.width() * a.bounds.height() < b.bounds.width() * b.bounds.height();
    });
    // Keep groups with different membership even if their current bounding boxes coincide.
    return result;
}
QRectF constrainLayoutRect(QRectF r, QSize size) {
    // A parent transform can legitimately make a child smaller than one pixel.
    // Constraining its position must not enlarge it or change its aspect ratio.
    const double minimum = std::nextafter(epsilon, 1.0);
    const double w = std::clamp(r.width(), minimum, double(size.width()));
    const double h = std::clamp(r.height(), minimum, double(size.height()));
    return {std::clamp(r.x(), 0.0, size.width() - w), std::clamp(r.y(), 0.0, size.height() - h), w, h};
}
QRectF resizeLayoutRect(QRectF r, QPointF delta, int handle, QSize canvas) {
    require(handle >= 0 && handle < 8, tr("未知缩放手柄"));
    r = constrainLayoutRect(r, canvas);
    // Corners preserve aspect ratio around the opposite corner; edges affect one dimension.
    if (handle % 2 == 0) {
        bool left = handle == 0 || handle == 6, top = handle == 0 || handle == 2;
        QPointF fixed(left ? r.right() : r.left(), top ? r.bottom() : r.top());
        const double proposedW = r.width() + (left ? -delta.x() : delta.x());
        const double proposedH = r.height() + (top ? -delta.y() : delta.y());
        double factor = (proposedW * r.width() + proposedH * r.height()) /
                        (r.width() * r.width() + r.height() * r.height());
        const double limit = std::min((left ? fixed.x() : canvas.width() - fixed.x()) / r.width(),
                                      (top ? fixed.y() : canvas.height() - fixed.y()) / r.height());
        factor = std::clamp(
            factor, std::min(limit, std::min(1.0, std::max(1.0 / r.width(), 1.0 / r.height()))), limit);
        const QSizeF size(r.width() * factor, r.height() * factor);
        return {
            QPointF(left ? fixed.x() - size.width() : fixed.x(), top ? fixed.y() - size.height() : fixed.y()),
            size};
    }
    double x = r.left(), y = r.top(), right = r.right(), bottom = r.bottom();
    // Keep existing subpixel extents as the lower bound. A fixed 1px minimum
    // would jump on mouse-down and invert clamp bounds next to the canvas edge.
    const double minWidth = std::min(1.0, r.width()), minHeight = std::min(1.0, r.height());
    if (handle == 1)
        y = std::clamp(y + delta.y(), 0.0, bottom - minHeight);
    if (handle == 3)
        right = std::clamp(right + delta.x(), x + minWidth, double(canvas.width()));
    if (handle == 5)
        bottom = std::clamp(bottom + delta.y(), y + minHeight, double(canvas.height()));
    if (handle == 7)
        x = std::clamp(x + delta.x(), 0.0, right - minWidth);
    return {QPointF(x, y), QPointF(right, bottom)};
}
QRectF scaleLayoutRect(QRectF r, double factor, QSize canvas) {
    r = constrainLayoutRect(r, canvas);
    const double limit = std::min(canvas.width() / r.width(), canvas.height() / r.height());
    factor = std::clamp(factor, std::min(limit, std::min(1.0, std::max(1.0 / r.width(), 1.0 / r.height()))),
                        limit);
    auto size = QSizeF(r.width() * factor, r.height() * factor);
    return constrainLayoutRect(QRectF(r.center() - QPointF(size.width() / 2, size.height() / 2), size),
                               canvas);
}
namespace {
QRectF originalGroupBounds(const LayoutState &state, const LayoutGroup &group) {
    if (!group.originalBounds.isNull())
        return group.originalBounds;
    const QSet<QString> members(group.pieces.begin(), group.pieces.end());
    QRectF result;
    for (const auto &piece : state.pieces)
        if (members.contains(piece.id))
            result = result.isEmpty() ? piece.source : result.united(piece.source);
    return result;
}
} // namespace
QRectF transformedRectangle(QRectF r, QRectF before, QRectF after) {
    return {after.x() + (r.x() - before.x()) * after.width() / before.width(),
            after.y() + (r.y() - before.y()) * after.height() / before.height(),
            r.width() * after.width() / before.width(), r.height() * after.height() / before.height()};
}
QVector<LayoutMovement> layoutMovements(const LayoutState &state) {
    if (state.movements)
        return *state.movements;
    QVector<LayoutMovement> result;
    // Old project / feedback files preserve pixels but cannot recover which
    // nested group the user selected. Keep their existing visible changes.
    for (const auto &region : combinedChanges(state)) {
        QString id;
        for (const auto &group : state.groups)
            if (sameRectangle(originalGroupBounds(state, group), region.from) &&
                sameRectangle(layoutBounds(state, group.id), region.to)) {
                id = group.id;
                break;
            }
        result.append({id, region.from, region.to});
    }
    return result;
}
void transformLayoutGroup(LayoutState &state, const QString &id, QRectF destination) {
    auto old = layoutBounds(state, id);
    if (old.isEmpty())
        return;
    destination = constrainLayoutRect(destination, state.canvas);
    if (sameRectangle(destination, old))
        return;
    QStringList ids;
    QRectF source;
    for (const auto &group : state.groups)
        if (group.id == id) {
            ids = group.pieces;
            source = originalGroupBounds(state, group);
            break;
        }
    QSet<QString> selected(ids.begin(), ids.end());
    if (!state.movements)
        state.movements = layoutMovements(state);
    bool tracked = false;
    for (auto &movement : *state.movements) {
        bool included = false;
        if (!movement.groupId.isEmpty()) {
            for (const auto &group : state.groups)
                if (group.id == movement.groupId) {
                    included = std::all_of(group.pieces.begin(), group.pieces.end(),
                                           [&](const auto &piece) { return selected.contains(piece); });
                    break;
                }
        } else {
            included = true;
            for (const auto &piece : state.pieces)
                if (positive(piece.source.intersected(movement.source)) && !selected.contains(piece.id)) {
                    included = false;
                    break;
                }
        }
        if (included) {
            // Keep the group's own frame: child edits may have changed its
            // current union. Existing independent child trajectories follow a
            // later parent transform without acquiring extra history entries.
            movement.destination = constrainLayoutRect(
                transformedRectangle(movement.destination, old, destination), state.canvas);
        }
        tracked |= movement.groupId == id;
    }
    if (!tracked)
        state.movements->append({id, source, destination});
    QVector<LayoutPiece> background, foreground;
    for (auto piece : state.pieces) {
        if (!selected.contains(piece.id)) {
            background.append(piece);
            continue;
        }
        piece.destination = transformedRectangle(piece.destination, old, destination);
        foreground.append(piece);
    }
    background += foreground;
    state.pieces = std::move(background);
    // Once a group is moved, its pieces are no longer part of any parent group
    // (a group that fully contains the moved group's pieces and is strictly
    // larger). This prevents moved child blocks from following parent
    // transforms. Groups that merely share pieces with the moved group —
    // e.g., a child nested inside the moved parent — keep their pieces so
    // they can still be selected and moved independently afterward.
    for (auto &group : state.groups) {
        if (group.id == id || group.pieces.size() <= selected.size())
            continue;
        const QSet<QString> groupSet(group.pieces.begin(), group.pieces.end());
        const bool isParent = std::all_of(selected.begin(), selected.end(),
                                          [&](const QString &p) { return groupSet.contains(p); });
        if (isParent)
            group.pieces.erase(
                std::remove_if(group.pieces.begin(), group.pieces.end(),
                               [&](const QString &pieceId) { return selected.contains(pieceId); }),
                group.pieces.end());
    }
}
void paintLayout(QPainter &painter, const QImage &original, const LayoutState &state) {
    painter.save();
    painter.setClipRect(QRectF(QPointF(0, 0), state.canvas));
    // Unchanged components are the original background. A component returned
    // to its source has no change record, so its draw order must match reload.
    for (bool changed : {false, true})
        for (const auto &piece : state.pieces)
            if ((!sameRectangle(piece.source, piece.destination)) == changed)
                painter.drawImage(piece.destination, original, piece.source);
    painter.restore();
}
LayoutState importLayoutSequences(const QVector<LayoutSequence> &sequences, QSize original) {
    require(sequences.size() <= MaxLayoutMovements, tr("变化数量超出限制"));
    auto state = createLayout(original, {});
    QStringList groupIds;
    qsizetype movementCount = 0;
    std::set<std::tuple<double, double, double, double>> sources;
    constexpr qsizetype maxReferences = MaxLayoutPieces * 8;
    // Build all source memberships before transforming anything, including nested
    // regions. Old pixel changes may outnumber selectable groups, so keep the
    // extra memberships only during reconstruction and retain their trajectories.
    for (const auto &sequence : sequences) {
        require(fits(sequence.source, original), tr("变化坐标超出原图"));
        require(!sequence.destinations.isEmpty(), tr("变化字段不完整"));
        require(sources.emplace(sequence.source.x(), sequence.source.y(), sequence.source.width(),
                                sequence.source.height()).second,
                tr("变化重复引用原图区域"));
        movementCount += sequence.destinations.size();
        require(movementCount <= MaxLayoutMovements, tr("布局轨迹数量超出限制"));
        for (const auto &destination : sequence.destinations)
            require(fits(destination, original), tr("变化坐标超出原图"));
        const auto id = addLayoutRegionUnchecked(state, sequence.source,
                                                tr("调整 %1").arg(groupIds.size() + 1), maxReferences);
        require(!id.isEmpty(), tr("变化坐标超出原图"));
        groupIds.append(id);
    }
    for (int i = 0; i < sequences.size(); ++i)
        for (const auto &destination : sequences[i].destinations)
            transformLayoutGroup(state, groupIds[i], destination);
    if (state.groups.size() > MaxLayoutGroups) {
        state.groups.resize(MaxLayoutGroups);
        QSet<QString> kept;
        for (const auto &group : state.groups)
            kept.insert(group.id);
        if (state.movements)
            for (auto &movement : *state.movements)
                if (!kept.contains(movement.groupId))
                    movement.groupId.clear();
    }
    validateLayout(state, original);
    return state;
}
QImage renderLayout(const QImage &original, const LayoutState &state) {
    QImage image(state.canvas, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    paintLayout(painter, original, state);
    return image;
}
void validateLayout(const LayoutState &state, QSize original) {
    require(state.canvas == original && !state.pieces.isEmpty() && state.pieces.size() <= MaxLayoutPieces &&
                !state.groups.isEmpty() && state.groups.size() <= MaxLayoutGroups,
            tr("布局大小或数量不正确"));
    QSet<QString> ids;
    double total = 0;
    QVector<QRectF> sources;
    for (const auto &piece : state.pieces) {
        require(!piece.id.isEmpty() && !ids.contains(piece.id) && fits(piece.source, original) &&
                    fits(piece.destination, state.canvas),
                tr("布局切片坐标或编号不正确"));
        ids.insert(piece.id);
        total += piece.source.width() * piece.source.height();
        sources.append(piece.source);
    }
    std::sort(sources.begin(), sources.end(), [](auto a, auto b) { return a.left() < b.left(); });
    for (int i = 0; i < sources.size(); ++i)
        for (int j = i + 1; j < sources.size() && sources[j].left() < sources[i].right() - epsilon; ++j) {
            auto overlap = sources[i].intersected(sources[j]);
            require(overlap.width() <= epsilon || overlap.height() <= epsilon, tr("布局切片重复使用原图像素"));
        }
    require(std::abs(total - double(original.width()) * original.height()) < std::max(0.001, total * 1e-8),
            tr("布局切片未完整覆盖原图"));
    QSet<QString> groupIds;
    for (const auto &group : state.groups) {
        require(!group.id.isEmpty() && !groupIds.contains(group.id) && group.label.size() <= 1000 &&
                    QStringList{"detected", "manual", "canvas"}.contains(group.origin) &&
                    !group.pieces.isEmpty() && group.pieces.size() <= MaxLayoutPieces,
                tr("布局区域格式不正确"));
        groupIds.insert(group.id);
        require(group.origin == "manual"
                        ? group.originalBounds.isNull() || fits(group.originalBounds, original)
                        : fits(group.originalBounds, original),
                tr("布局原始区域不正确"));
        QSet<QString> members;
        for (const auto &id : group.pieces) {
            require(ids.contains(id) && !members.contains(id), tr("布局区域引用无效"));
            members.insert(id);
        }
    }
    if (state.movements) {
        require(state.movements->size() <= MaxLayoutMovements, tr("布局轨迹数量超出限制"));
        QSet<QString> trackedGroups;
        for (const auto &movement : *state.movements) {
            require(fits(movement.source, original) && fits(movement.destination, state.canvas),
                    tr("布局轨迹坐标不正确"));
            if (!movement.groupId.isEmpty()) {
                require(groupIds.contains(movement.groupId) && !trackedGroups.contains(movement.groupId),
                        tr("布局轨迹区域引用无效或重复"));
                trackedGroups.insert(movement.groupId);
                for (const auto &group : state.groups)
                    if (group.id == movement.groupId)
                        require(sameRectangle(movement.source, originalGroupBounds(state, group)),
                                tr("布局轨迹原始区域不正确"));
            }
        }
    }
}
QJsonArray exportLayoutChanges(const LayoutState &state) {
    validateLayout(state, state.canvas);
    QJsonArray changes;
    for (const auto &region : combinedChanges(state))
        changes.append(QJsonObject{{"from", geometry(region.from)}, {"to", geometry(region.to)}});
    return changes;
}
LayoutState importLayoutChanges(const QJsonArray &changes, QSize original) {
    require(changes.size() <= MaxLayoutPieces, tr("变化数量超出限制"));
    QVector<ChangeRegion> regions;
    for (const auto &value : changes) {
        require(value.isObject(), tr("变化格式不正确"));
        const auto object = value.toObject();
        keys(object, {"from", "to"});
        const auto from = rectangle(object["from"]), to = rectangle(object["to"]);
        require(fits(from, original) && fits(to, original), tr("变化坐标超出原图"));
        require(!sameRectangle(from, to), tr("变化列表不能包含未变化的区域"));
        regions.append({from, to, int(regions.size())});
    }
    QVector<QRectF> sources;
    for (const auto &region : regions)
        sources.append(region.from);
    std::sort(sources.begin(), sources.end(), [](auto a, auto b) { return a.left() < b.left(); });
    for (int i = 0; i < sources.size(); ++i)
        for (int j = i + 1; j < sources.size() && sources[j].left() < sources[i].right() - epsilon; ++j)
            require(!positive(sources[i].intersected(sources[j])), tr("变化重复引用原图区域"));

    auto state = createLayout(original, {});
    state.movements.reset();
    QStringList moved;
    // Cut every region while destination coordinates are still the original
    // coordinates. Only then apply moves, so swaps and overlapping destinations
    // never accidentally cut an already moved component.
    for (const auto &region : regions) {
        const auto selected = cut(state, region.from);
        const QSet<QString> selectedSet(selected.begin(), selected.end());
        const QString id = uniqueId();
        state.pieces.erase(std::remove_if(state.pieces.begin(), state.pieces.end(),
                                          [&](const auto &piece) { return selectedSet.contains(piece.id); }),
                           state.pieces.end());
        state.pieces.append({id, region.from, region.from});
        for (auto &group : state.groups) {
            group.pieces.erase(std::remove_if(group.pieces.begin(), group.pieces.end(),
                                              [&](const auto &piece) { return selectedSet.contains(piece); }),
                               group.pieces.end());
            if (group.origin == "canvas")
                group.pieces.append(id);
        }
        if (state.groups.size() < MaxLayoutGroups)
            state.groups.append(
                {uniqueId(), tr("调整 %1").arg(moved.size() + 1), "detected", region.from, {id}});
        moved.append(id);
    }
    QSet<QString> movedSet(moved.begin(), moved.end());
    QHash<QString, LayoutPiece> movedPieces;
    QVector<LayoutPiece> background;
    for (const auto &piece : state.pieces)
        if (movedSet.contains(piece.id))
            movedPieces.insert(piece.id, piece);
        else
            background.append(piece);
    for (int i = 0; i < regions.size(); ++i) {
        auto piece = movedPieces.value(moved[i]);
        piece.destination = regions[i].to;
        background.append(piece);
    }
    state.pieces = std::move(background);
    validateLayout(state, original);
    return state;
}
QJsonObject exportLayout(const LayoutState &state) {
    validateLayout(state, state.canvas);
    QJsonArray pieces, groups;
    for (const auto &piece : state.pieces)
        pieces.append(QJsonObject{{"id", piece.id},
                                  {"source", geometry(piece.source)},
                                  {"destination", geometry(piece.destination)}});
    for (const auto &group : state.groups)
        groups.append(QJsonObject{{"id", group.id},
                                  {"label", group.label},
                                  {"origin", group.origin},
                                  {"originalRectangle", group.originalBounds.isNull()
                                                            ? QJsonValue(QJsonValue::Null)
                                                            : QJsonValue(geometry(group.originalBounds))},
                                  {"pieceIds", QJsonArray::fromStringList(group.pieces)}});
    QJsonObject result{{"coordinateSpace", "image-pixels"},
                       {"background", "transparent"},
                       {"width", state.canvas.width()},
                       {"height", state.canvas.height()},
                       {"pieces", pieces},
                       {"groups", groups}};
    if (state.movements) {
        QJsonArray movements;
        for (const auto &movement : *state.movements)
            movements.append(QJsonObject{{"groupId", movement.groupId},
                                         {"source", geometry(movement.source)},
                                         {"destination", geometry(movement.destination)}});
        result["movements"] = movements;
    }
    return result;
}
LayoutState importLayout(const QJsonObject &json, QSize original) {
    QStringList fields{"coordinateSpace", "background", "width", "height", "pieces", "groups"};
    if (json.contains("movements"))
        fields.append("movements");
    keys(json, fields);
    require(json["coordinateSpace"] == "image-pixels" && json["background"] == "transparent" &&
                json["width"].isDouble() && json["width"].toDouble() == original.width() &&
                json["height"].isDouble() && json["height"].toDouble() == original.height() &&
                json["pieces"].isArray() && json["groups"].isArray(),
            tr("布局坐标约定不正确"));
    require(json["pieces"].toArray().size() <= MaxLayoutPieces &&
                json["groups"].toArray().size() <= MaxLayoutGroups,
            tr("布局数量超出限制"));
    LayoutState state;
    state.canvas = original;
    for (const auto &value : json["pieces"].toArray()) {
        auto o = value.toObject();
        keys(o, {"id", "source", "destination"});
        require(o["id"].isString(), tr("布局编号不正确"));
        state.pieces.append({o["id"].toString(), rectangle(o["source"]), rectangle(o["destination"])});
    }
    for (const auto &value : json["groups"].toArray()) {
        auto o = value.toObject();
        keys(o, {"id", "label", "origin", "originalRectangle", "pieceIds"});
        require(o["id"].isString() && o["label"].isString() && o["origin"].isString() &&
                    o["pieceIds"].isArray() && o["pieceIds"].toArray().size() <= MaxLayoutPieces,
                tr("布局区域字段不正确"));
        LayoutGroup group{o["id"].toString(), o["label"].toString(), o["origin"].toString(), {}, {}};
        if (!o["originalRectangle"].isNull())
            group.originalBounds = rectangle(o["originalRectangle"]);
        for (const auto &id : o["pieceIds"].toArray()) {
            require(id.isString(), tr("布局引用格式不正确"));
            group.pieces.append(id.toString());
        }
        state.groups.append(group);
    }
    if (json.contains("movements")) {
        require(json["movements"].isArray() && json["movements"].toArray().size() <= MaxLayoutMovements,
                tr("布局轨迹数量或格式不正确"));
        state.movements.emplace();
        for (const auto &value : json["movements"].toArray()) {
            const auto object = value.toObject();
            keys(object, {"groupId", "source", "destination"});
            require(object["groupId"].isString(), tr("布局轨迹区域编号不正确"));
            state.movements->append({object["groupId"].toString(), rectangle(object["source"]),
                                     rectangle(object["destination"])});
        }
    }
    validateLayout(state, original);
    return state;
}
} // namespace h2d
