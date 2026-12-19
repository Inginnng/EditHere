#pragma once
#include "model.h"
#include <QWidget>
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QVariantAnimation;
class QTimer;
namespace h2d {
class LayoutCanvas final : public QWidget {
    Q_OBJECT
  public:
    LayoutCanvas(QImage original, LayoutState state, QWidget *parent = nullptr);
    void retranslate();
    const LayoutState &state() const {
        return state_;
    }
    void setState(LayoutState state);
    void setAnnotations(QVector<Note> notes, QVector<EmbeddedImage> layers = {});
    void setAnnotationsVisible(bool visible);
    bool annotationsVisible() const { return annotationsVisible_; }
    void annotateSelection();
    void cancelInteraction();
    QStringList selected() const {
        return selected_;
    }
    QRectF selectionBounds() const;
    double zoom() const {
        return zoom_;
    }
    void setZoom(double value);
    void setDrawing(bool enabled);
    bool drawingMode() const {
        return drawingMode_;
    }
    void clearSelection();
    void dismissSelection();
    void transformSelection(QRectF destination);
    void undo();
    void redo();
    bool canUndo() const {
        return !undo_.isEmpty();
    }
    bool canRedo() const {
        return !redo_.isEmpty();
    }
    void setGuides(bool visible);
  signals:
    void changed();
    void selectionChanged();
    void hintChanged(QString hint);
    void zoomRequested(double value, QPointF anchor = {});
    void panRequested(QPoint delta);
    void noteEditRequested(QString id, QPoint global);
    void annotationRequested(QRect area, QPoint global);
    void movementAnnotationRequested(QRectF source, QRectF destination);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void leaveEvent(QEvent *) override;
    void focusOutEvent(QFocusEvent *) override;

  private:
    QPointF pixel(QPointF position) const;
    QPointF noteAnchor(const Note &note) const;
    QVector<Note> displayedAnnotations() const;
    void updateHover(QPointF point);
    void updateDragPreview(QPointF end);
    void updateHint();
    void rebuildMovements();
    void stopMiddlePan(bool suppressMouse = false);
    int hitMovement(QPointF screen) const;
    void updateAnnotationHover(QPointF screen);
    void applySelectionTransform(const LayoutState &before, QRectF from, QRectF to);
    void commit(const LayoutState &before);
    void select(QStringList ids);
    void toggleSelect(QString id);
    QImage original_;
    LayoutState state_, before_, annotationState_;
    QVector<Note> annotations_;
    QVector<EmbeddedImage> embeddedImages_;
    QVector<LayoutState> undo_, redo_;
    QStringList selected_;
    QString hover_;
    QVector<LayoutChoice> choices_;
    int level_ = 0, handle_ = -1;
    double zoom_ = 1;
    bool dragging_ = false, drawingMode_ = false, drawing_ = false, guides_ = true;
    bool middlePanning_ = false, suppressMouse_ = false;
    QPoint middlePanLast_;
    QPointF press_, end_, hoverAnchor_{-1000, -1000};
    QRectF initial_;
    QVector<MovementMarker> movements_;
    bool annotationsVisible_ = true;
    QString hoveredNote_;
    int hoveredMovement_ = -1;
    QTimer *hoverTimer_;
    double hoverPhase_ = 0;
};
class LayoutInspector final : public QWidget {
    Q_OBJECT
  public:
    explicit LayoutInspector(LayoutCanvas *canvas, QWidget *parent = nullptr);
    void retranslate();

  protected:
    void keyPressEvent(QKeyEvent *) override;

  private:
    void refresh();
    void applyField(int field);
    LayoutCanvas *canvas_;
    QLabel *selection_;
    QVector<QLabel *> fieldLabels_;
    QPushButton *clear_, *annotate_, *reset_;
    QWidget *fieldsPanel_;
    QVector<QDoubleSpinBox *> fields_;
    bool updating_ = false;
    QString fieldSelection_;
    QRectF scaleBase_, resetBounds_;
};
class ExplosionWave final : public QWidget {
    Q_OBJECT
  public:
    explicit ExplosionWave(QWidget *parent = nullptr);
    void start();

  protected:
    void paintEvent(QPaintEvent *) override;
    void hideEvent(QHideEvent *) override;

  private:
    QVariantAnimation *animation_;
    qreal progress_ = 0;
    QImage glow_;
    QSize glowViewport_;
};
} // namespace h2d
