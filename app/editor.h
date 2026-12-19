#pragma once
#include "canvas.h"
#include "settings.h"
#include "videoproject.h"
#include "imageset.h"
#include "editorhistory.h"
#include <QKeySequence>
#include <QMap>
#include <QPointer>
#include <QWidget>
class QLabel;
class QScrollArea;
class QVBoxLayout;
class QHBoxLayout;
class QPushButton;
class QStackedWidget;
class QShortcut;
class QPlainTextEdit;
class QTabBar;
class QTimer;
namespace h2d {
class LayoutCanvas;
class ImageArea;
class LayoutInspector;
class ExplosionWave;
class GuideOverlay;
class VideoPlayback;
class OcrEngine;
class Editor final : public QWidget {
    Q_OBJECT
  public:
    explicit Editor(QWidget *parent = nullptr);
    void setDocument(Document document, const QString &projectPath = {});
    void setAgentSession(bool active, const QString &output = {}, const FeedbackExportOptions &options = {});
    bool hasUnsavedChanges();
    QByteArray agentFeedback(bool embed);
    FeedbackBundle agentFeedbackBundle(FeedbackExportOptions options);
    void setPageContext(const QString &page);
    void setPreferences(const AppSettings &settings);
    void setShortcuts(const QMap<QString, QKeySequence> &bindings);
    const Document &document() const {
        return doc_;
    }
    Canvas *canvas() const {
        return canvas_;
    }
    bool hasDocument() const {
        return !doc_.image.isNull();
    }
    bool allowReplace();
    // Closing is not the same question as replacing: the user is walking away, not
    // choosing something else, and being stopped every single time about a screenshot
    // that was only ever going to be thrown away is what "don't ask again" is for.
    bool confirmDiscardOnClose();
    bool saveProject();
    void openFile(const QString &path = {});
    // Throws on invalid input; used by CLI requests without swallowing errors in a dialog.
    void loadMedia(const QString &path);
    void setVideoProject(VideoProject project, const QString &projectPath = {});
    void setImageSet(ImageSet project, const QString &projectPath = {});
    bool hasImageSet() const { return imageSet_.has_value(); }
    void markFeedbackSubmitted();
    bool hasVideo() const { return video_.has_value(); }
    int totalAnnotationCount();
    QByteArray projectBytes();
    VideoProject videoProject();
    // Opens the annotation window with nothing in it, so a picture can be brought in
    // by dropping it on the window: annotating a picture that is already on disk is a
    // different job from taking a new screenshot, and it should not have to start
    // with one.
    void openEmpty();
    void pasteImage();
    bool openFiles(const QStringList &paths, std::exception_ptr *failure = nullptr);
    void exportJson();
    void generateInstructions();
    void fit();
    void showGuide();
    void dismissGuide();
    bool guideActive() const;
    void explode();
    bool explosionActive() const {
        return explosionActive_;
    }
    LayoutCanvas *layoutCanvas() const {
        return layoutCanvas_;
    }
  signals:
    void captureRequested();
    void pinImageRequested(const QImage &image);
    void agentFinishRequested();
    void agentCancelRequested();
    void projectEdited();
    void guideDismissed();
    void hiddenToTray();
    void toolbarSettingsRequested();
    void settingsRequested();
    void aiSettingsRequested();
    void aiPreferencesChanged(const QString &providerId, const QString &systemPrompt);
    // The editor changed a preference itself — the "don't ask again" box does — and the
    // owner has to write it down, or the answer would only last until the next start.
    void preferencesChanged();
    void exportPreferencesChanged(h2d::ImageExportMode imageMode, bool copyTextWithImage);
    void regionOcrPreferenceChanged(bool enabled);

  protected:
    bool event(QEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;
    void closeEvent(QCloseEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void changeEvent(QEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;

  private:
    void fitShell();
    void editNote(Note note, bool fresh, QPoint global);
    // A child annotation needs its component's card above it, so an unannotated
    // movement gets one before the child is inserted.
    std::optional<Note> missingMovementNote(const QRectF &source) const;
    void scheduleRegionRecognition();
    void updateRecognizedText(const QString &id, const QJsonObject &text);
    void recognizeNextRegion();
    QByteArray recognitionKey(const Note &note) const;
    void cancelRegionRecognition();
    void setRegionOcrEnabled(bool enabled);
    void updateRegionOcrButton();
    void changed(bool contentChanged = true);
    void renderNotes();
    // Rebuilds every label of the permanent chrome. Called from the constructor
    // and again whenever the interface language changes.
    void retranslate();
    // What the window says while there is no picture in it, and whether it says it.
    void updateEmptyState();
    void updateToolLabels();
    void updatePageContextLabel();
    void beginNoteEdit(const QString &id);
    void finishNoteEdit();
    void cancelNoteEdit();
    void focusNote(const QString &id);
    void revealNote(const QString &id);
    void collapseOtherNotes(const QString &id);
    void addGlobalNote();
    void editMovement(QRectF source, QRectF destination);
    void addManualRegion(QRect area);
    void toggleAnnotations();
    void updateAnnotationVisibility();
    void copyJson();
    void copyJsonText();
    QPushButton *makeCopyJsonTextOptions(QPushButton *parent, const QString &name);
    void setCopyJsonTextWithImage(bool enabled);
    void showJsonHelp();
    void updateToolbar();
    void toast(const QString &message);
    void toggleMaximized();
    void toggleFullscreen();
    void updateFullscreenButton();
    void panImage(QPoint delta);
    void stopViewportPan();
    void showContext(QPoint global);
    void copyImage();
    void saveImage(bool annotated = false);
    void removeSelected();
    void deleteNote(const QString &id, std::optional<QRectF> movementSource = {});
    void setMode(Canvas::Mode mode);
    void updateControls();
    bool projectDirty() const;
    void clearDirtyFlags();
    void resetWorkspace();
    void clearProjectMedia();
    void showDocument(Document document);
    void commitSetPage();
    void selectSetPage(int index);
    void updateSetPages();
    void editGroupNotes();

    void commitVideoFrame();
    void displayVideoFrame(const QImage &image, qint64 timestampUs);
    void showVideoPreview(const QSize &size, qint64 timestampUs);
    bool ensureVideoAnnotationFrame();
    void reviewVideoFrame(qint64 timestampUs);
    void updateVideoFrames();
    void syncVideoGeometry();
    void detectCurrentFrame(int generation);
    FeedbackExportOptions prepareFeedbackExport(FeedbackExportOptions options);
    QString copyFeedbackText();
    QString copyFeedbackFiles(const FeedbackBundle &bundle);
    void undo();
    void redo();
    void zoom(double value);
    void zoomAt(double value, QPointF viewportAnchor);
    void updateZoomLabel();
    void showError(const QString &text);
    QString coords(const Note &note) const;
    GuideOverlay *guide_ = nullptr;
    QWidget *agentBanner_ = nullptr;
    void requireManualSaveTarget(const QString &dest) const;
    bool agentSession_ = false;
    QString agentOutput_;
    FeedbackExportOptions agentExportOptions_;
    Document doc_;
    std::optional<ImageSet> imageSet_;
    int setPageIndex_ = -1;
    QWidget *setBar_ = nullptr;
    QTabBar *setTabs_ = nullptr;
    QLabel *setTitle_ = nullptr;

    std::optional<VideoProject> video_;
    qint64 videoFrameUs_ = -1;
    bool videoPreview_ = false;
    VideoPlayback *videoPlayback_ = nullptr;
    AppSettings preferences_;
    QPushButton *copyJsonTextOptions_ = nullptr;
    QPushButton *regionOcrToggle_ = nullptr;
    EditorHistory history_;
    void remember();
    void restore(EditorHistory::Snapshot snapshot);
    void updateLayoutControls();
    void updateLayoutDismissButton();
    void setExplosionActive(bool enabled);
    void commitLayoutChange();
    void setComponentEditing(bool enabled);
    void resetLayoutTools();
    void switchCanvas(QWidget *target);
    Canvas *canvas_ = nullptr;
    LayoutCanvas *layoutCanvas_ = nullptr;
    LayoutInspector *layoutInspector_ = nullptr;
    ExplosionWave *wave_ = nullptr;
    QPushButton *dismissLayout_ = nullptr;
    QScrollArea *inspectorScroll_ = nullptr;
    QStackedWidget *detailsStack_;
    bool explosionActive_ = false;
    bool componentEditing_ = false;
    QMap<QString, QPointer<QWidget>> noteCards_;
    QMap<QString, QPointer<QPlainTextEdit>> noteEditors_;
    bool renderingNotes_ = false;
    bool annotationsVisible_ = true;
    QMap<QString, QPushButton *> outputButtons_;
    ImageArea *imageScroll_;
    QScrollArea *notesScroll_;
    QWidget *notesPanel_, *noteContainer_;
    QVBoxLayout *noteLayout_;
    QHBoxLayout *dock_;
    QWidget *inspectorSeparator_ = nullptr;
    QLabel *meta_, *hint_, *noteCount_, *emptyNotes_;
    // The middle of the window while it has no picture: a line saying how a picture
    // arrives, and a button that opens one instead of waiting for a drop.
    QWidget *emptyWell_ = nullptr;
    QLabel *emptyHint_ = nullptr;
    QPushButton *emptyImport_ = nullptr;
    QPushButton *undo_, *redo_, *zoom_, *notesToggle_, *explosion_, *hideAnnotations_;
    QVector<QPushButton *> modes_;
    QMap<QString, QShortcut *> shortcuts_;
    QShortcut *fullscreenShortcut_ = nullptr;
    QPushButton *fullscreen_ = nullptr;
    // The client area's single child, placed by fitShell() rather than by a layout.
    QWidget *shell_ = nullptr;
    // The bar and the body below it, both placed by fitShell().
    QWidget *bar_ = nullptr;
    QWidget *body_ = nullptr;
#ifdef Q_OS_WIN
    QRect beforeMaximizeGeometry_;
#endif
    Qt::WindowStates beforeFullscreenState_;
    QRect beforeFullscreenGeometry_;
    QPointF beforeFullscreenOrigin_;
    int beforeFullscreenGeneration_ = -1;
    double beforeFullscreenZoom_ = 1;
    bool viewportPanning_ = false;
    QPoint viewportPanPosition_;
    bool fitted_ = true;
    double zoomDeviceRatio_ = 1;
    // Project dialogs survive page/frame changes, never a project replacement.
    int projectGeneration_ = 0;
    int generation_ = 0;
    int recognitionGeneration_ = 0;
    OcrEngine *regionOcr_ = nullptr;
    QMap<QString, QByteArray> recognizedRegions_;
    bool recognitionScheduled_ = false;
    QString projectPath_;
};
} // namespace h2d
