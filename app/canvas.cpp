#include "canvas.h"
#include "detector.h"
#include "i18n.h"
#include "ui.h"
#include "fonts.h"
#include <QScrollArea>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
namespace h2d {
QVector<QPointF> controlPoints(QRectF r) {
    return {r.topLeft(),     {r.center().x(), r.top()},    r.topRight(),   {r.right(), r.center().y()},
            r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
}
namespace {
const EmbeddedImage *linkedLayer(const Document &doc, const Note &note) {
    if (note.embeddedImageId.isEmpty()) return nullptr;
    const auto it = std::find_if(doc.embeddedImages.cbegin(), doc.embeddedImages.cend(),
        [&](const EmbeddedImage &layer) { return layer.id == note.embeddedImageId; });
    return it == doc.embeddedImages.cend() ? nullptr : &*it;
}

QVector<QPointF> annotationHandles(const Document &doc, const Note &note, QRectF preview = {}) {
    const auto *layer = linkedLayer(doc, note);
    if (!layer) return controlPoints(note.rect);
    auto image = *layer;
    if (!preview.isEmpty()) image.rect = preview;
    const auto transform = embeddedImageTransform(image);
    auto points = controlPoints(image.rect);
    for (auto &point : points) point = transform.map(point);
    return points;
}

// Resize in the image's own axes. Its unrotated extent may overhang the
// screenshot, so only the layer size limit applies in this coordinate space.
QRectF resizedLayer(const EmbeddedImage &layer, QPoint delta, int handle) {
    const auto transform = embeddedImageTransform(layer);
    const auto localDelta = QTransform().rotate(-layer.rotation).map(QPointF(delta));
    QRectF local(QPointF(), layer.rect.size());
    if (handle == 0 || handle == 6 || handle == 7) local.moveRight(MaxImageSide);
    if (handle == 0 || handle == 1 || handle == 2) local.moveBottom(MaxImageSide);
    auto result = resizeLayoutRect(local, localDelta, handle, {MaxImageSide, MaxImageSide});
    result.moveCenter(transform.map(layer.rect.center() + (result.center() - local.center())));
    return result;
}

constexpr QSize magnifierSize(210, 162);

QRectF magnifierPlacement(const QRectF &viewport, const QRectF &image, QPointF cursor) {
    constexpr double gap = 24;
    if (viewport.width() < magnifierSize.width() || viewport.height() < magnifierSize.height())
        return {};
    const double x = std::clamp(cursor.x() + gap, viewport.left(), viewport.right() - magnifierSize.width());
    const double y = std::clamp(cursor.y() + gap, viewport.top(), viewport.bottom() - magnifierSize.height());
    const QRectF pointerArea(cursor - QPointF(gap, gap), QSizeF(2 * gap, 2 * gap));
    const QRectF point(cursor, QSizeF(0, 0));
    for (const QRectF &anchor : {image.intersected(viewport), point}) {
        const double spacing = anchor.isNull() ? gap : 6;
        const QPointF positions[] = {
            {anchor.right() + spacing, y}, {anchor.left() - spacing - magnifierSize.width(), y},
            {x, anchor.bottom() + spacing}, {x, anchor.top() - spacing - magnifierSize.height()},
        };
        for (const auto &position : positions) {
            const QRectF panel(position, magnifierSize);
            if (viewport.contains(panel) && !panel.intersects(pointerArea)) return panel;
        }
    }
    return {};
}

} // namespace
double boundedCanvasZoom(double value, QSize size) {
    // At 3% a supported 32,767-pixel screenshot is still 983 pixels tall.
    // Allow long images to fit while keeping the usual zoom range for small ones.
    const double minimum = std::min(.03, 80.0 / std::max({1, size.width(), size.height()}));
    return std::clamp(value, minimum, 10.0);
}
bool backgroundBounds(QRectF bounds, QSize canvas) {
    const double fraction = bounds.width() * bounds.height() /
                            std::max(1.0, double(canvas.width()) * canvas.height());
    return fraction >= .94 || (fraction >= .65 &&
           (bounds.width() >= canvas.width() * .95 || bounds.height() >= canvas.height() * .95));
}
static double segmentDistance(QPointF point, QPointF start, QPointF finish) {
    const auto vector = finish - start;
    const double lengthSquared = QPointF::dotProduct(vector, vector);
    const double t = lengthSquared > .0001
        ? std::clamp(QPointF::dotProduct(point - start, vector) / lengthSquared, 0.0, 1.0) : 0;
    return QLineF(point, start + vector * t).length();
}
void paintMovement(QPainter &p, const MovementMarker &movement,
                   double zoom, bool hovered, double phase) {
    const auto trajectory = movementMarkerLine(movement);
    const auto start = trajectory.p1() * zoom;
    const auto finish = trajectory.p2() * zoom;
    const auto line = QLineF(start, finish);
    if (line.length() < .5)
        return;
    const auto unit = (finish - start) / line.length();
    const QPointF normal(-unit.y(), unit.x());
    const double pulse = .5 + .5 * std::sin(phase);
    if (hovered) {
        p.setPen(QPen(QColor(0, 122, 255, 18 + qRound(pulse * 16)), 3,
                      Qt::SolidLine, Qt::RoundCap));
        p.drawLine(line);
        p.setPen(QPen(QColor(0, 122, 255, 65 + qRound(pulse * 20)), .8, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        for (const auto &r : {movement.source, movement.destination})
            p.drawRect(QRectF(r.topLeft() * zoom, r.size() * zoom));
    }
    p.setPen(QPen(QColor(255, 255, 255, hovered ? 155 : 65), hovered ? 2.7 : 2.2,
                  Qt::SolidLine, Qt::RoundCap));
    p.drawLine(line);
    auto color = accent();
    color.setAlpha(hovered ? 220 : 95);
    p.setPen(QPen(color, hovered ? 1.35 : 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(line);
    const double head = std::min(7.5, std::max(3.5, line.length() * .35));
    p.drawPolyline(QPolygonF{finish - unit * head + normal * head * .5,
                            finish, finish - unit * head - normal * head * .5});
    p.setBrush(QColor(255, 255, 255, hovered ? 220 : 95));
    p.drawEllipse(start, hovered ? 2.5 : 2.2, hovered ? 2.5 : 2.2);
}
int movementAt(const QVector<MovementMarker> &movements, QPointF screen, double zoom, QSize viewport) {
    for (int i = movements.size() - 1; i >= 0; --i) {
        const auto trajectory = movementMarkerLine(movements[i]);
        if (segmentDistance(screen, trajectory.p1() * zoom, trajectory.p2() * zoom) < 8 ||
            (movements[i].noteIndex >= 0 &&
             QLineF(screen, movementMarkerAnchor(movements[i], zoom, viewport)).length() < 17))
            return i;
    }
    return -1;
}

Canvas::Canvas(QWidget *parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    retranslate();
    hoverTimer_ = new QTimer(this);
    hoverTimer_->setInterval(32);
    connect(hoverTimer_, &QTimer::timeout, this, [this] {
        hoverPhase_ += .13;
        update();
    });
}
Canvas::~Canvas() {
    delete magnifier_.data();
}

void Canvas::setDocument(Document *doc) {
    if (magnifier_) magnifier_->hide();
    pointerInside_ = false;
    doc_ = doc;
    if (doc) previewSize_ = {};
    layoutPreview_ = false;
    displayImage_ = {};
    displaySourceKey_ = 0;
    selected_.clear();
    hoveredNote_.clear();
    hoveredMovement_ = -1;
    hoverTimer_->stop();
    picker_.reset();
    drawing_ = moving_ = panning_ = false;
    stopMiddlePan();
    rebuildDisplay();
    setZoom(zoom_);
}
void Canvas::setPreviewSize(QSize size) {
    setDocument(nullptr);
    previewSize_ = size;
    setZoom(zoom_);
}
void Canvas::setMode(Mode mode) {
    mode_ = mode;
    drawing_ = moving_ = panning_ = false;
    stopMiddlePan();
    picker_.reset();
    setCursor(mode == Adjust ? Qt::ArrowCursor : Qt::CrossCursor);
    update();
}
void Canvas::setZoom(double value) {
    const auto size = imageSize();
    zoom_ = boundedCanvasZoom(value, size);
    if (!size.isEmpty())
        setFixedSize(std::max(1, qRound(size.width() * zoom_)),
                     std::max(1, qRound(size.height() * zoom_)));
    update();
}
void Canvas::select(const QString &id) {
    selected_ = id;
    emit selectionChanged(id);
    update();
}
void Canvas::refresh() {
    rebuildDisplay();
    picker_.reset();
    update();
}
void Canvas::setLayoutPreview(bool enabled) {
    const bool preview = enabled && doc_ && doc_->layout.has_value();
    if (layoutPreview_ != preview) {
        drawing_ = moving_ = panning_ = false;
        stopMiddlePan();
        picker_.reset();
    }
    layoutPreview_ = preview;
    rebuildDisplay();
    update();
}
void Canvas::setAnnotationsVisible(bool visible) {
    annotationsVisible_ = visible;
    hoveredNote_.clear();
    hoveredMovement_ = -1;
    hoverTimer_->stop();
    update();
}
void Canvas::rebuildDisplay() {
    displayCandidates_.clear();
    manualOutlines_.clear();
    movements_.clear();
    if (!doc_ || !doc_->layout)
        layoutPreview_ = false;
    if (!layoutPreview_) {
        layoutImage_ = {};
        renderedPieces_.clear();
    }
    if (!doc_)
        return;
    if (!layoutPreview_)
        for (const auto &candidate : doc_->candidates)
            if (candidate.target["method"] == "manual-region" ||
                !isOversizedDetection(candidate.bounds, doc_->image.size()))
                displayCandidates_.append(candidate);
    if (!doc_->layout)
        return;
    const auto &layout = *doc_->layout;
    try {
        movements_ = movementMarkers(layout, doc_->notes);
    } catch (const std::exception &) {
        // Keep an invalid unsaved layout inspectable; export reports its validation error.
    }
    // Text, selection and detection metadata do not change the composited image.
    // Qt shares the piece list until the next edit, so unchanged refreshes are cheap.
    if (layoutPreview_ && (layoutImage_.size() != layout.canvas || layoutSourceKey_ != doc_->image.cacheKey() ||
                           renderedPieces_ != layout.pieces)) {
        layoutImage_ = renderLayout(doc_->image, layout);
        renderedPieces_ = layout.pieces;
        layoutSourceKey_ = doc_->image.cacheKey();
    }
    const auto bounds = layoutGroupBounds(layout);
    displayCandidates_.reserve(displayCandidates_.size() + layout.groups.size());
    for (qsizetype i = 0; i < layout.groups.size(); ++i) {
        const auto &group = layout.groups[i];
        const bool manual = group.origin == "manual";
        if (!layoutPreview_ && !manual)
            continue;
        const QRect rectangle = bounds[i].toAlignedRect().intersected(doc_->image.rect());
        if (rectangle.isEmpty())
            continue;
        if (manual)
            manualOutlines_.append(rectangle);
        auto target = manualTarget();
        if (layoutPreview_)
            target["source"] = "vision";
        target["label"] = group.label;
        target["method"] = manual ? "manual-region" : "layout-region";
        displayCandidates_.append({rectangle, target});
    }
}
QPoint Canvas::toImage(QPointF p) const {
    const auto size = imageSize();
    return {std::clamp(qRound(p.x() / zoom_), 0, std::max(0, size.width())),
            std::clamp(qRound(p.y() / zoom_), 0, std::max(0, size.height()))};
}
QPointF Canvas::noteAnchor(const Note &note) const {
    for (const auto &movement : movements_)
        if (movement.noteIndex >= 0 && movement.noteIndex < doc_->notes.size() &&
            doc_->notes[movement.noteIndex].id == note.id)
            return movementMarkerAnchor(movement, zoom_, size());
    QPointF anchor = QPointF(note.isPoint ? note.point : note.rect.topLeft()) * zoom_;
    if (!note.isPoint)
        anchor += QPointF(18, 18);
    anchor.setX(std::clamp(anchor.x(), 14.0, std::max(14.0, width() - 14.0)));
    anchor.setY(std::clamp(anchor.y(), 14.0, std::max(14.0, height() - 14.0)));
    return anchor;
}
int Canvas::hit(QPointF p, bool rectangles) const {
    if (!annotationsVisible_ || !doc_)
        return -1;
    for (int i = doc_->notes.size() - 1; i >= 0; --i) {
        const auto &note = doc_->notes[i];
        if (!note.isGlobal && QLineF(p, noteAnchor(note)).length() < 17)
            return i;
    }
    if (rectangles)
        for (int i = doc_->notes.size() - 1; i >= 0; --i) {
            const auto &note = doc_->notes[i];
            if (note.isGlobal || note.isPoint || !containsPixel(note.rect, toImage(p))) continue;
            if (const auto *layer = linkedLayer(*doc_, note))
                if (!layer->rect.contains(embeddedImageTransform(*layer).inverted().map(p / zoom_))) continue;
            return i;
        }
    return -1;
}
int Canvas::hitMovement(QPointF screen) const {
    return annotationsVisible_ ? movementAt(movements_, screen, zoom_, size()) : -1;
}
void Canvas::updateAnnotationHover(QPointF screen) {
    const int note = hit(screen, false);
    const QString nextNote = note >= 0 ? doc_->notes[note].id : QString();
    const int nextMovement = note < 0 ? hitMovement(screen) : -1;
    if (nextNote != hoveredNote_ || nextMovement != hoveredMovement_)
        hoverPhase_ = 0;
    hoveredNote_ = nextNote;
    hoveredMovement_ = nextMovement;
    if (!hoveredNote_.isEmpty() || hoveredMovement_ >= 0) {
        if (!hoverTimer_->isActive())
            hoverTimer_->start();
        setCursor(Qt::PointingHandCursor);
    } else {
        hoverTimer_->stop();
        setCursor(mode_ == Adjust ? Qt::ArrowCursor : Qt::CrossCursor);
    }
}
void Canvas::paintEvent(QPaintEvent *event) {
    const auto *scroll = parentWidget() ? qobject_cast<QScrollArea *>(parentWidget()->parentWidget()) : nullptr;
    QWidget *viewport = scroll && scroll->viewport() == parentWidget() ? parentWidget() : nullptr;
    if (magnifier_ && magnifier_->parentWidget() != viewport)
        delete magnifier_.data();

    if (!doc_) return;
    QPainter p(this);
    paintScene(p, event->rect());
    const QRect bounds = viewport ? viewport->rect() : rect();
    const QPoint offset = viewport ? pos() : QPoint();
    const QPointF cursor = pointer_ + offset;
    const QRectF panel = magnifierEnabled_ && pointerInside_ && !middlePanning_ && !panning_ &&
        mode_ != Point && QRectF(bounds).contains(cursor) && QRectF(rect()).contains(pointer_)
        ? magnifierPlacement(bounds, rect().translated(offset), cursor) : QRectF();
    if (panel.isEmpty()) {
        if (magnifier_) magnifier_->hide();
    } else if (!viewport) {
        paintMagnifier(p, panel.topLeft());
    } else {
        if (!magnifier_) {
            magnifier_ = new QLabel(viewport);
            magnifier_->setObjectName("canvasMagnifier");
            magnifier_->setAttribute(Qt::WA_TransparentForMouseEvents);
            magnifier_->setFixedSize(magnifierSize);
        }
        QPixmap pixmap(magnifierSize * devicePixelRatioF());
        pixmap.setDevicePixelRatio(devicePixelRatioF());
        pixmap.fill(Qt::transparent);
        {
            QPainter painter(&pixmap);
            paintMagnifier(painter, {});
        }
        magnifier_->setPixmap(pixmap);
        magnifier_->move(panel.topLeft().toPoint());
        magnifier_->show();
        magnifier_->raise();
    }
}
void Canvas::paintMagnifier(QPainter &p, QPointF at) {
    const QRectF panel(at, magnifierSize), area(at + QPointF(6, 6), QSizeF(198, 126));
    p.setPen(Qt::NoPen); p.setBrush(QColor(25,28,34)); p.drawRoundedRect(panel,9,9);
    p.save(); p.setClipRect(area); p.fillRect(area,QColor(45,48,55));
    const QPoint pixel=toImage(pointer_);
    const QPointF sample=(QPointF(pixel)+QPointF(.5,.5))*zoom_;
    p.translate(area.center()); p.scale(10/zoom_,10/zoom_); p.translate(-sample);
    paintScene(p,rect(),true);
    p.restore();
    p.save(); p.setClipRect(area); p.setRenderHint(QPainter::Antialiasing,false);
    p.setPen(QPen(QColor(255,255,255,70),0));
    for(int offset=-100;offset<=100;offset+=10) {
        double x=area.center().x()+offset-5,y=area.center().y()+offset-5;
        p.drawLine(QPointF(x,area.top()),QPointF(x,area.bottom()));
        p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
    }
    p.setPen(QPen(Qt::white,0)); p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(area.center()-QPointF(5,5),QSizeF(10,10))); p.restore();
    p.setPen(Qt::white); p.setFont(font());
    p.drawText(QRectF(at+QPointF(6,134),QSizeF(198,22)),Qt::AlignCenter,
               tr("像素 %1, %2 · 1格=1px").arg(pixel.x()).arg(pixel.y()));
}
void Canvas::paintScene(QPainter &p, QRect exposed, bool magnified) {
    p.setRenderHint(QPainter::Antialiasing);
    const auto &image = layoutPreview_ ? layoutImage_ : doc_->image;
    const double ratio = devicePixelRatioF();
    const double pixelScale = zoom_ * ratio;
    if (layoutPreview_)
        paintTransparency(p, exposed);
    if (!magnified && pixelScale < 1.0 - 1e-6) {
        const QSize pixels(std::max(1, qRound(image.width() * pixelScale)),
                           std::max(1, qRound(image.height() * pixelScale)));
        if (displaySourceKey_ != image.cacheKey() || displayImage_.size() != pixels) {
            // Average all contributing source pixels when reducing thin text and
            // rules. Bilinear painting alone can skip them at small zoom levels.
            displayImage_ = image.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            displaySourceKey_ = image.cacheKey();
        }
        displayImage_.setDevicePixelRatio(ratio);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(QPointF(), displayImage_);
    } else if (!magnified && std::abs(pixelScale - 1.0) <= 1e-6) {
        // Let Qt use its native-pixel blit. An explicit target rect can round a
        // fractional logical width down even when its device width is integral.
        if (displaySourceKey_ != image.cacheKey() || displayImage_.size() != image.size()) {
            displayImage_ = image;
            displaySourceKey_ = image.cacheKey();
        }
        displayImage_.setDevicePixelRatio(ratio);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(QPointF(), displayImage_);
    } else {
        p.setRenderHint(QPainter::SmoothPixmapTransform, !magnified);
        // Keep the image and annotations on the same fractional logical grid.
        // Stretching to the rounded widget rect also resamples native 1:1 views.
        p.drawImage(QRectF(QPointF(), QSizeF(image.size()) * zoom_), image);
    }
    if (!doc_->embeddedImages.isEmpty()) {
        p.save();
        p.scale(zoom_, zoom_);
        for (const auto &layer : std::as_const(doc_->embeddedImages)) {
            if (moving_ && layer.id == original_.embeddedImageId && !previewLayerRect_.isEmpty()) {
                auto preview = layer;
                preview.rect = previewLayerRect_;
                paintEmbeddedImage(p, preview);
            } else paintEmbeddedImage(p, layer);
        }
        p.restore();
    }
    auto outline = [&](QRect r, QColor color, bool fill, bool dashed) {
        QRectF scaled(r.x() * zoom_, r.y() * zoom_, r.width() * zoom_, r.height() * zoom_);
        p.setPen(QPen(color, 2, dashed ? Qt::DashLine : Qt::SolidLine));
        QColor wash = color;
        wash.setAlpha(18);
        p.setBrush(fill ? QBrush(wash) : Qt::NoBrush);
        p.drawRect(scaled);
    };
    if (mode_ == Smart || mode_ == Rectangle)
        for (const auto &rectangle : manualOutlines_)
            outline(rectangle, QColor(0, 122, 255, 75), false, true);
    if (mode_ == Smart && !drawing_ && picker_.current())
        outline(picker_.current()->bounds, accent(), true, true);
    if (annotationsVisible_)
        for (int i = 0; i < movements_.size(); ++i)
            paintMovement(p, movements_[i], zoom_, i == hoveredMovement_, hoverPhase_);
    int number = 0;
    for (const auto &stored : doc_->notes) {
        ++number;
        if (!annotationsVisible_ || stored.isGlobal)
            continue;
        Note n = moving_ && stored.id == original_.id ? preview_ : stored;
        bool chosen = n.id == selected_;
        const bool hovered = n.id == hoveredNote_;
        const double pulse = hovered ? .5 + .5 * std::sin(hoverPhase_) : 0;
        const bool unresolved = n.parent && n.parent->state == ParentState::Unknown;
        const QColor ink = unresolved ? QColor(0xE2, 0x4B, 0x4A) : accent();
        if (!n.isPoint)
            outline(n.rect, ink, chosen, unresolved);
        const QPointF anchor = noteAnchor(n);
        if (chosen || hovered) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(ink.red(), ink.green(), ink.blue(), 38 + qRound(pulse * 14)));
            p.drawEllipse(anchor, 18 + pulse * 2, 18 + pulse * 2);
        }
        if (n.parent) {
            p.setPen(QPen(ink, 1));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(anchor, 17 + pulse * 1.5, 17 + pulse * 1.5);
        }
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(ink);
        p.drawEllipse(anchor, 13 + pulse * 1.5, 13 + pulse * 1.5);
        p.setPen(Qt::white);
        p.setFont(QFont(h2d::latinFontFamily(), 10, QFont::DemiBold));
        p.drawText(QRectF(anchor.x() - 13, anchor.y() - 13, 26, 26), Qt::AlignCenter,
                   QString::number(number));
        if (mode_ == Adjust && chosen && !n.isPoint) {
            p.setPen(QPen(accent(), 1));
            p.setBrush(Qt::white);
            const auto preview = moving_ && n.id == original_.id ? previewLayerRect_ : QRectF();
            for (QPointF handle : annotationHandles(*doc_, n, preview)) {
                QPointF pos = handle * zoom_;
                p.drawRect(QRectF(pos.x() - 4, pos.y() - 4, 8, 8));
            }
        }
    }
    if (drawing_ && (mode_ == Rectangle || (end_ - start_).manhattanLength() * zoom_ > 5))
        outline(dragRect(start_, end_, doc_->image.size()), accent(), true, true);
}
void Canvas::stopMiddlePan(bool suppressMouse) {
    middlePanning_ = false;
    suppressMouse_ = suppressMouse;
    setCursor(space_ ? Qt::OpenHandCursor : mode_ == Adjust ? Qt::ArrowCursor : Qt::CrossCursor);
}
void Canvas::mousePressEvent(QMouseEvent *e) {
    pointer_=e->position(); pointerInside_=true;
    if (!doc_ && previewSize_.isEmpty())
        return;
    if ((suppressMouse_ && e->buttons() == e->button()) ||
        (middlePanning_ && e->button() == Qt::MiddleButton &&
         e->buttons() == Qt::MiddleButton))
        stopMiddlePan();
    if (middlePanning_ || suppressMouse_ ||
        (e->button() != Qt::MiddleButton && e->buttons().testFlag(Qt::MiddleButton))) {
        stopMiddlePan(e->buttons() != Qt::NoButton);
        e->accept();
        return;
    }
    if (e->button() == Qt::MiddleButton) {
        setFocus();
        drawing_ = moving_ = panning_ = false;
        pending_.reset();
        hoveredNote_.clear();
        hoveredMovement_ = -1;
        hoverTimer_->stop();
        middlePanning_ = e->buttons() == Qt::MiddleButton;
        suppressMouse_ = !middlePanning_;
        middlePanLast_ = e->globalPosition().toPoint();
        if (middlePanning_)
            setCursor(Qt::ClosedHandCursor);
        update();
        e->accept();
        return;
    }
    if (e->button() == Qt::RightButton) {
        drawing_ = moving_ = false;
        emit contextRequested(e->globalPosition().toPoint());
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    setFocus();
    if (space_ || (e->modifiers() & Qt::AltModifier)) {
        panning_ = true;
        panStart_ = e->globalPosition().toPoint();
        windowStart_ = window()->pos();
        return;
    }
    if (!doc_) {
        if (mode_ == Adjust) {
            panning_ = true;
            panStart_ = e->globalPosition().toPoint();
            windowStart_ = window()->pos();
        }
        return;
    }
    QPoint point = toImage(e->position());
    const int badge = hit(e->position(), false);
    if (badge >= 0) {
        select(doc_->notes[badge].id);
        emit editRequested(doc_->notes[badge], false, e->globalPosition().toPoint());
        return;
    }
    const int movement = hitMovement(e->position());
    if (movement >= 0) {
        const int noteIndex = movements_[movement].noteIndex;
        if (noteIndex >= 0 && noteIndex < doc_->notes.size()) {
            select(doc_->notes[noteIndex].id);
            emit editRequested(doc_->notes[noteIndex], false, e->globalPosition().toPoint());
            return;
        }
        emit movementAnnotationRequested(movements_[movement].source, movements_[movement].destination);
        return;
    }
    int index = hit(e->position(), mode_ == Adjust);
    handle_ = -1;
    if (mode_ == Adjust && annotationsVisible_)
        for (int i = 0; i < doc_->notes.size(); i++) {
            const auto &n = doc_->notes[i];
            if (n.id == selected_ && !n.isPoint && !n.isGlobal) {
                const auto hs = annotationHandles(*doc_, n);
                for (int h = 0; h < hs.size(); h++)
                    if (QLineF(e->position(), QPointF(hs[h]) * zoom_).length() < 9) {
                        index = i;
                        handle_ = h;
                    }
            }
        }
    if (index >= 0) {
        const auto &note = doc_->notes[index];
        select(note.id);
        if (mode_ != Adjust) {
            emit editRequested(note, false, e->globalPosition().toPoint());
            return;
        }
        original_ = preview_ = note;
        previewLayerRect_ = {};
        moving_ = true;
        start_ = point;
    } else if (mode_ == Adjust) {
        select({});
        panning_ = true;
        panStart_ = e->globalPosition().toPoint();
        windowStart_ = window()->pos();
    } else {
        picker_.update(displayCandidates_, point);
        pending_ = picker_.current();
        if (mode_ == Rectangle) {
            pending_.reset();
            for (const auto &candidate : displayCandidates_)
                if (candidate.target["method"] == "manual-region" && containsPixel(candidate.bounds, point) &&
                    (!pending_ || candidate.bounds.width() * candidate.bounds.height() <
                                  pending_->bounds.width() * pending_->bounds.height()))
                    pending_ = candidate;
        }
        drawing_ = true;
        start_ = end_ = point;
    }
    update();
}
void Canvas::updateMovePreview(QPoint p) {
    preview_ = original_;
    QPoint delta = p - start_;
    if (original_.isPoint)
        preview_.point = {std::clamp(original_.point.x() + delta.x(), 0, doc_->image.width() - 1),
                          std::clamp(original_.point.y() + delta.y(), 0, doc_->image.height() - 1)};
    else if (const auto *layer = linkedLayer(*doc_, original_)) {
        auto image = *layer;
        if (handle_ < 0) {
            const auto moved = moveRect(original_.rect, delta, doc_->image.size());
            image.rect.translate(moved.topLeft() - original_.rect.topLeft());
        } else if (!delta.isNull()) image.rect = resizedLayer(*layer, delta, handle_);
        const auto bounds = embeddedAnnotationRect(image, doc_->image.rect());
        if (bounds.isEmpty() || image.rect == layer->rect) previewLayerRect_ = {};
        else {
            previewLayerRect_ = image.rect;
            preview_.rect = bounds;
        }
    } else
        preview_.rect = moveRect(original_.rect, delta, doc_->image.size(), handle_);
}
void Canvas::mouseMoveEvent(QMouseEvent *e) {
    pointer_=e->position(); pointerInside_=true; update();
    if (middlePanning_ || suppressMouse_) {
        if (!middlePanning_ || e->buttons() != Qt::MiddleButton)
            stopMiddlePan(e->buttons() != Qt::NoButton);
        else {
            // Scrolling changes local coordinates, so use the pointer's screen position.
            const QPoint current = e->globalPosition().toPoint();
            const QPoint delta = current - middlePanLast_;
            middlePanLast_ = current;
            if (!delta.isNull())
                emit panRequested(delta);
        }
        e->accept();
        return;
    }
    if (panning_) {
        if (!window()->isFullScreen() && !window()->isMaximized())
            window()->move(windowStart_ + e->globalPosition().toPoint() - panStart_);
        return;
    }
    if (!doc_) return;
    QPoint p = toImage(e->position());
    if (!moving_ && !drawing_)
        updateAnnotationHover(e->position());
    if (moving_) {
        updateMovePreview(p);
        update();
    } else if (drawing_) {
        end_ = p;
        update();
    } else if (mode_ == Smart) {
        picker_.update(displayCandidates_, p);
        updateHint();
        update();
    }
}
void Canvas::mouseReleaseEvent(QMouseEvent *e) {
    if (middlePanning_ || suppressMouse_ || e->button() == Qt::MiddleButton) {
        stopMiddlePan(e->buttons() != Qt::NoButton);
        e->accept();
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    if (panning_) {
        panning_ = false;
        return;
    }
    if (!doc_) return;
    if (moving_) {
        // Fast drags may deliver a release without a final move event.
        updateMovePreview(toImage(e->position()));
        moving_ = false;
        if (original_.point != preview_.point || original_.rect != preview_.rect || !previewLayerRect_.isEmpty()) {
            preview_.updatedAt = timestamp();
            emit geometryChanged(preview_, previewLayerRect_);
        }
        update();
        return;
    }
    if (!drawing_)
        return;
    drawing_ = false;
    end_ = toImage(e->position());
    Note n;
    if (mode_ == Rectangle) {
        const auto area = dragRect(start_, end_, doc_->image.size());
        if ((end_ - start_).manhattanLength() * zoom_ <= 5 && pending_ &&
            pending_->target["method"] == "manual-region") {
            n.isPoint = false;
            n.rect = pending_->bounds;
            n.target = pending_->target;
            emit editRequested(n, true, e->globalPosition().toPoint());
        } else if (!area.isEmpty() && (end_ - start_).manhattanLength() * zoom_ > 5)
            emit regionRequested(area);
        update();
        return;
    }
    if (mode_ == Smart && (end_ - start_).manhattanLength() * zoom_ > 5) {
        n.isPoint = false;
        n.rect = dragRect(start_, end_, doc_->image.size());
        if (n.rect.isEmpty()) {
            update();
            return;
        }
    } else if (mode_ == Smart && pending_) {
        n.isPoint = false;
        n.rect = pending_->bounds;
        n.target = pending_->target;
    } else {
        n.point = {std::clamp(start_.x(), 0, doc_->image.width() - 1),
                   std::clamp(start_.y(), 0, doc_->image.height() - 1)};
    }
    update();
    emit editRequested(n, true, e->globalPosition().toPoint());
}
void Canvas::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && !middlePanning_ && !suppressMouse_ &&
        doc_ && mode_ == Adjust) {
        moving_ = drawing_ = false;
        int i = hit(e->position(), true);
        if (i >= 0)
            emit editRequested(doc_->notes[i], false, e->globalPosition().toPoint());
    }
}
void Canvas::wheelEvent(QWheelEvent *e) {
    if (imageSize().isEmpty() || drawing_ || moving_ || middlePanning_ || suppressMouse_) {
        e->accept();
        return;
    }
    const int delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->pixelDelta().y();
    if (!delta) {
        e->ignore();
        return;
    }
    const double zoomFactor = wheelZoomFactor(*e);
    if (doc_ && mode_ == Smart && !(e->modifiers() & Qt::ControlModifier) && !(e->modifiers() & Qt::MetaModifier)) {
        picker_.update(displayCandidates_, toImage(e->position()));
        const QPoint point = toImage(e->position());
        const bool specific = std::any_of(displayCandidates_.cbegin(), displayCandidates_.cend(),
            [&](const Candidate &candidate) {
                if (!containsPixel(candidate.bounds, point))
                    return false;
                const auto method = candidate.target["method"].toString();
                if (method == "manual-region" || method.startsWith("table-"))
                    return true;
                const bool entireImage = QRectF(candidate.bounds).contains(
                    QRectF(doc_->image.rect()).adjusted(1, 1, -1, -1));
                return !entireImage && !(method == "color-region" &&
                                        backgroundBounds(candidate.bounds, doc_->image.size())) &&
                       !(method == "layout-region" && candidate.target["label"] == "色块区域" &&
                         backgroundBounds(candidate.bounds, doc_->image.size()));
            });
        if (specific)
            picker_.step(delta > 0 ? 1 : -1);
        else if (zoomFactor != 1.0)
            emit zoomRequested(zoom_ * zoomFactor, e->position());
        updateHint();
        update();
    } else if (zoomFactor != 1.0)
        emit zoomRequested(zoom_ * zoomFactor, e->position());
    e->accept();
}
void Canvas::retranslate() {
    setAccessibleName(tr("图片批注画布"));
    updateHint();
}
void Canvas::updateHint() {
    auto c = picker_.current();
    emit hintChanged(c ? tr("%1 · %2 / %3 · 滚轮切换大小")
                             .arg(localizedLabel(c->target["label"].toString()))
                             .arg(picker_.level())
                             .arg(picker_.count())
                       : tr("单击批注 · 拖动框选"));
}
void Canvas::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Space) {
        space_ = true;
        if (!middlePanning_)
            setCursor(Qt::OpenHandCursor);
        e->accept();
    } else if (e->key() == Qt::Key_Escape) {
        drawing_ = moving_ = panning_ = false;
        stopMiddlePan();
        update();
        e->accept();
    } else
        QWidget::keyPressEvent(e);
}
void Canvas::keyReleaseEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Space) {
        space_ = false;
        if (!middlePanning_)
            setCursor(mode_ == Adjust ? Qt::ArrowCursor : Qt::CrossCursor);
    } else
        QWidget::keyReleaseEvent(e);
}
void Canvas::hideEvent(QHideEvent *event) {
    pointerInside_ = false;
    if (magnifier_) magnifier_->hide();
    QWidget::hideEvent(event);
}
void Canvas::leaveEvent(QEvent *) {
    if (magnifier_) magnifier_->hide();
    pointerInside_=false; update();
    hoveredNote_.clear();
    hoveredMovement_ = -1;
    hoverTimer_->stop();
    if (!drawing_ && !moving_) {
        picker_.reset();
        update();
    }
}
void Canvas::focusOutEvent(QFocusEvent *e) {
    hoveredNote_.clear();
    hoveredMovement_ = -1;
    hoverTimer_->stop();
    space_ = false;
    drawing_ = moving_ = panning_ = false;
    stopMiddlePan();
    update();
    QWidget::focusOutEvent(e);
}
} // namespace h2d
