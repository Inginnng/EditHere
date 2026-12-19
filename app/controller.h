#pragma once
#include <array>
#include "capturesession.h"
#include "editor.h"
#include "ocr.h"
#include "overlay.h"
#include "settings.h"
#include "updatechecker.h"
#include <QPointer>
#include <QSystemTrayIcon>
#include <QElapsedTimer>
#include <QTimer>
#include <memory>
namespace h2d {
class B2Window;
class OcrDialog;
class PinnedImageWindow;
class ScrollCapture;
class ScrollCaptureProgress;
class ScrollCaptureRegion;
class ScrollCaptureShade;
class Controller final : public QObject {
    Q_OBJECT
  public:
    explicit Controller(QObject *parent = nullptr, const AppSettings &settings = loadSettings(),
                        const QString &settingsFile = {});
    ~Controller() override;
    void start(bool demo, const QString &path = {}, bool background = false, bool firstUse = false,
               bool openWindow = false);
    void showGuide();
    void capture();
    void activate();
    void quit();
    void openSettings(bool updates = false, bool toolbar = false);
    QJsonObject handleAgentRequest(const QJsonObject &request);
    void cancelAgentSession(const QString &id, const QString &code, const QString &message,
                            const QString &uiReason = {});
  signals:
    void agentSessionFinished(const QString &id, const QJsonObject &result);

  private:
    friend class StartupFlowTestAccess;
    friend class ScrollControllerTests;
    // tools/readme-demo/recorder.cpp feeds synthetic screens through the same seams.
    friend class ReadmeRecorder;
    void beginCapture(bool fromTray, bool append = false, bool forAgent = false);
    void openCaptureDocument(Document doc);
    void openAnnotation();
    void openFromTray();
    void trayActivated(QSystemTrayIcon::ActivationReason reason);
    void runTrayAction(const QString &id);
    void showCurrentWindow();
    B2Window *ensureB2Window();
    bool useB2Ui_ = false;
    bool exitCheckInProgress_ = false;
    bool updateExitConfirmed_ = false;
    std::unique_ptr<B2Window> b2Window_;
    QTimer trayClickTimer_;
    bool trayActionRunning_ = false;
    void restoreAfterCapture();
    quintptr captureForeground_ = 0;
    quint64 captureGeneration_ = 0;
    struct CaptureIo {
        std::function<void(QObject *, std::function<void()>, bool)> prepare = prepareScreenCapture;
        std::function<void(CaptureCallback)> grab = captureScreens;
    } captureIo_;
    void finishAgentSession();
    // Rebuilds the tray menu and tooltip; called on startup and on a language change.
    void retranslate();
    void clearOverlays();
    void cancelCapture();
    void raiseEditor();
    bool hasAnyUnsavedChanges();
    void revealUnsavedWindow();
    bool confirmUpdateExit();
    bool canExitForUpdate(const QWidget *updateDialog = nullptr) const;
    void exitForUpdate();
    void completeCapture(Overlay *source, QRect pixels, QVector<Candidate> candidates);
    void completeCapture(const ScreenFrame &frame, QRect pixels, QVector<Candidate> candidates,
                         QImage picture = {});
    struct GlobalShortcutBinding {
        const char *id;
        QString label;
        GlobalShortcut *shortcut;
        QAction *action;
    };
    std::array<GlobalShortcutBinding, 4> globalShortcuts();
    void updateTrayShortcut();
    void pinClipboard();
    void togglePins();
    void scheduleStartupUpdate();
    void cancelStartupUpdate();
    void startupUpdateFinished(const UpdateChecker::Result &result);
    void presentStartupUpdate();
    void readInstallationReceipt(int retries = 0);
    void presentInstallationReceipt();
    void openSettingsDialog(bool updates, bool toolbar, const UpdateChecker::Result *release = nullptr, bool ai = false);
    QString applySettingsTransaction(const AppSettings &next, bool *shortcutsUnavailableOut = nullptr);
    // What the toolbar beside a finished region can do with it.
    void copyRegion(Overlay *source);
    void pinRegion(Overlay *source);
    void saveRegion(Overlay *source);
    void recognizeRegion(Overlay *source, OcrLanguageMode language);
    void startScrollCapture(Overlay *source);
    void beginScrollSettle();
    void armScrollTimeout(quint64 generation, quint64 round);
    void stepScrollCapture();
    void setAutoScrollCapture(bool automatic);
    void readScrollFrame();
    void placeScrollFrame(const QImage &frame);
    void showScrollProgress();
    void pauseScrollCapture(const QString &message, bool allowEmpty = false);
    void stopScrollCapture();
    void resumeScrollCapture();
    void changeScrollDirection();
    void changeScrollRegion(const QRect &logicalRegion);
    QImage scrollResult() const;
    void exportScrollCapture(int action);
    void finishScrollCapture();
    void abortScrollCapture(const QString &message = {});
    void discardScrollRun(bool retainScreenSession = false);
    struct ScrollRun {
        QRect nativeRegion;
        QRect logicalRegion;
        ScrollCaptureTarget target;
        QImage held;
        QElapsedTimer settleDeadline;
        quint64 settleRound = 0;
        int unchanged = 0;
        bool initial = true;
        bool paused = false;
        bool automatic = false;
        bool mismatched = false;
        bool dragging = false;
        bool captureFallbackLogged = false;
        Qt::Orientation axis = Qt::Vertical;
        QString notice;
        QJsonObject capture;
    };
    ScrollRun scrollRun_;
    quint64 scrollGeneration_ = 0;
    QPointer<Overlay> scrollSource_;
    QPointer<ScrollCaptureProgress> scrollProgress_;
    QPointer<ScrollCaptureRegion> scrollRegion_;
    QPointer<ScrollCaptureShade> scrollShade_;
    ScrollCapture *scroller_ = nullptr;
    // The same asynchronous paths are exercised with deterministic frames by the
    // lifecycle tests, including callbacks arriving after cancellation.
    struct ScrollIo {
        std::function<void(QObject *, std::function<void()>)> prepare =
            [](QObject *context, std::function<void()> ready) {
                prepareScreenCapture(context, std::move(ready));
            };
        std::function<bool(QString *)> supported = supportsScrollingCapture;
        std::function<bool(const ScreenFrame &, const QRect &, QString *)> begin = beginScrollingCapture;
        std::function<void(bool)> end = endScrollingCapture;
        std::function<void()> prepareFrame = prepareScrollFrameRead;
        std::function<bool(QString *)> automaticSupported = supportsAutomaticScrollInput;
        std::function<ScrollCaptureTarget(QPoint)> targetAt = scrollCaptureTargetAt;
        std::function<void(const ScrollCaptureTarget &)> focus = focusScrollingCaptureTarget;
        std::function<bool(const ScrollCaptureTarget &, QPoint, int, QString *)> step = scrollCaptureStep;
        std::function<void(const QRect &, std::function<void(QImage, QString)>)> grab = captureScrollRegion;
        int settleTimeoutMs = 2200;
    } scrollIo_;
    // The screen is covered while a region is being picked, so anything that opens a
    // window of its own has to take the covers off first and put them back if the user
    // changes their mind.
    void uncoverForDialog();
    void recoverAfterDialog();
    // Returns the window it made, so the caller can say how much of the picture is
    // shadow, which is the part the editor must not be handed.
    PinnedImageWindow *pinImage(const QImage &image, QRect placement = {});
    bool saveImage(const QImage &image);
    void recognize(const QImage &image, OcrLanguageMode language);
    void runRecognition(OcrLanguageMode language);
    void remember(const QImage &image, const QRect &selection);
    // Hands an overlay the list of earlier captures and selections that its menu offers,
    // and opens the one the user picks.
    void applyCaptureHistory(Overlay *overlay);
    void openHistory(int index);
    // Moves through the earlier captures while the capture window is still up. Step
    // backwards is towards older pictures, forwards is back towards the screen.
    void stepHistory(int delta);
    // The style every later capture should start from, as the user asked for it to be
    // remembered. Written out on the spot, because a preference that is lost on exit is
    // not a preference.
    void rememberCaptureStyle(const CaptureStyle &style);
    AppSettings settings_;
    QString settingsFile_;
    bool guidePending_ = false;
    QAction *captureAction_ = nullptr;
    QAction *openAction_ = nullptr;
    // Opens the annotation window with nothing in it, which is how a picture that is
    // already on disk gets annotated: drop it on the window rather than screenshot it
    // again.
    QAction *annotateAction_ = nullptr;
    QAction *pinClipboardAction_ = nullptr, *togglePinsAction_ = nullptr;
    QAction *accessibilityAction_ = nullptr;
    QAction *settingsAction_ = nullptr, *updatesAction_ = nullptr, *quitAction_ = nullptr;
    Editor editor_;
    QSystemTrayIcon tray_;
    GlobalShortcut shortcut_;
    GlobalShortcut annotateShortcut_;
    GlobalShortcut pinClipboardShortcut_;
    GlobalShortcut togglePinsShortcut_;
    QVector<Overlay *> overlays_;
    QString agentSessionId_, agentOutput_;
    FeedbackExportOptions agentExportOptions_;
    bool agentCapturePending_ = false;
    bool agentHasPageContext_ = false;
    QString agentPageContext_;
    bool startupUpdateChecked_ = false;
    std::optional<UpdateChecker::Result> pendingStartupUpdate_;
    bool installationReceiptChecked_ = false;
    QJsonObject pendingInstallationReceipt_;
    bool capturing_ = false;
    bool editorWasVisible_ = false, b2WasVisible_ = false;
    bool appendCapture_ = false;
    CaptureHistory history_;
    // Which earlier capture the capture windows are showing, or -1 for the screen.
    int historyIndex_ = -1;
    // Pinned pictures are owned by nobody but this list: a pin outlives the region it
    // came from, which is the whole point of pinning it.
    QVector<PinnedImageWindow *> pins_;
    OcrEngine *ocr_ = nullptr;
    QPointer<OcrDialog> ocrDialog_;
    QImage ocrPicture_;
};
} // namespace h2d
