#pragma once

#include "aiconfig.h"
#include "aicredentials.h"
#include "aifeedback.h"
#include "b2assetserver.h"
#include "b2workspace.h"
#include "ocr.h"
#include "settings.h"
#include "updatechecker.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QMainWindow>
#include <QMap>
#include <QStringList>
#include <QVector>
#include <functional>
#include <optional>

namespace h2d {

class WebView2Host;
class VideoPlayback;

// Native desktop shell window hosting the unified React/Radix B2 workbench
// inside Microsoft Edge WebView2 (Windows), backed directly by EditHere's C++20
// capture, block-detection, Windows OCR, pinned image windows, and Agent feedback core.
class B2Window final : public QMainWindow {
    Q_OBJECT
  public:
    explicit B2Window(const AppSettings &settings, const QString &settingsFile = {}, QWidget *parent = nullptr);
    ~B2Window() override;

    void openCapturedDocument(Document doc, bool replaceExisting = false);
    bool openMediaPath(const QString &path);
    bool allowReplace();
    void openEmpty();
    void setPageContext(const QString &pageContext);
    void setAgentSession(bool active, const QString &outputPath = {},
                         const FeedbackExportOptions &options = {}, const QString &reason = {},
                         const QString &sessionId = {});
    void setPreferences(const AppSettings &settings);
    using SettingsApplyHandler = std::function<QString(const AppSettings &)>;
    void setSettingsApplyHandler(SettingsApplyHandler handler) { settingsApplyHandler_ = std::move(handler); }
    void navigateToView(const QString &viewId);
    void offerUpdate(const UpdateChecker::Result &result);
    void setUpdatePreparationHandler(std::function<bool()> handler) {
        updater_->setInstallConfirmation(std::move(handler));
    }
    void setUpdateExitConfirmation(std::function<bool()> handler) {
        updater_->setExitConfirmation(std::move(handler));
    }
    void trackWorkspaceChanges();
    void triggerOpenDialog();

    bool hasDocument() const { return !workspace_.pages.isEmpty(); }
    bool hasImageSet() const { return workspace_.hasImageSet(); }
    bool hasUnsavedChanges() const { return dirty_; }
    bool startsNewWorkspaceOnCapture() const { return workspace_.imageSetProject || workspace_.video.has_value(); }
    bool isAgentSessionActive() const { return agentSession_; }

  signals:
    void captureRequested(bool append);
    void videoOpened();
    void pinImageRequested(const QImage &image);
    void preferencesUpdated(const AppSettings &settings);
    void agentSessionCompleted(const QString &outputPath, int annotationCount,
                               const QString &schemaVersion, const QString &imageFile,
                               const QString &previewFile);
    void agentSessionCancelled();
    void webviewFailed(const QString &reason);
    void workspaceSnapshotReceived();
    void workspaceChanged();
    void updateInstallStarted();

  protected:
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

  private:
    friend class StartupFlowTestAccess;
    void handleWebMessage(const QJsonObject &message);
    void dispatchRpc(const QJsonValue &id, const QString &method, const QJsonValue &arguments);
    void handlePageCommand(const QJsonValue &id, const QString &method, const QJsonObject &params);
    QJsonObject pasteImages(bool embed);
    void handleDropFilePaths(const QJsonObject &message, const QStringList &paths);
    void sendRpcResult(const QJsonValue &id, bool ok, const QJsonValue &data = {},
                       const QString &error = {}, const QString &errorCode = {}, const QJsonObject &errorDetails = {});
    void sendRpcFailure(const QJsonValue &id, const std::exception &error, bool agentComplete = false);
    std::function<void(const QJsonObject &)> rpcResultObserver_;
    static QJsonObject buildRpcResult(const QJsonValue &id, bool ok, const QJsonValue &data,
                                      const QString &error, const QString &errorCode,
                                      const QJsonObject &errorDetails = {});
    void pushEvent(const QString &eventName, const QJsonObject &data);
    void pushWorkspaceState();
    void pushAgentSessionState(const QString &reason = {});
    void resetWorkspace();
    ImageSetSize imageSetSize() const;
    void appendPages(QVector<B2Page> additions, bool fromFileDialog = false, bool replaceExisting = false);
    QString uniquePageName(const QString &baseName) const;
    void markWorkspaceDirty();
    QJsonObject requestWorkspaceSnapshot();
    QJsonObject updateResultJson() const;

    QJsonObject buildWorkspaceStateJson() const;
    QJsonObject buildSessionStateJson() const;
    QJsonObject buildDoctorSnapshotJson() const;
    QJsonObject buildDiagnosticsJson() const;
    QJsonObject buildPreferencesJson() const;
    QJsonObject buildAiStateJson() const;
    QJsonObject buildSkillsStateJson() const;
    void syncDwmTitleBar(bool dark);
    void toggleFullscreen();
    bool maximizedBeforeFullscreen_ = false;
    bool isEffectiveDark() const;
    void applyPreferences(const AppSettings &settings);
    void preloadAiCredentials();
    void saveAiCredentials(const QJsonValue &rpcId, QMap<QString, QString> changes);
    void runStartupSkillCheckIfNeeded();
    void detectNextPage();

    struct WorkspaceFeedback {
        FeedbackBundle bundle;
        QString schema;
    };
    void requireCurrentSnapshot(const QJsonObject &payload) const;
    void requireManualSaveTarget(const QString &dest, int generation) const;
    WorkspaceFeedback buildBundleFromPayload(const QJsonObject &payload, const FeedbackExportOptions &options) const;
    bool openVideoByPath(const QString &path);
    void startVideo(VideoProject project, bool relocate = false);
    void stopVideo();
    void attachVideoPlayer(VideoPlayback *player);
    void displayVideoFrame(const QImage &image, qint64 timestampUs);
    void handleVideoTransport(const QJsonValue &id, const QJsonObject &params);
    void videoError(const QString &message);
    void pushTransportState();
    QJsonObject videoState() const;
    void handleOpenFilesDialog(const QJsonValue &rpcId);
    void handleSaveTextDialog(const QJsonValue &rpcId, const QJsonObject &params);
    void handleUpdatePageImage(const QJsonValue &rpcId, const QJsonObject &params);
    void handleCopyImage(const QJsonValue &rpcId, const QJsonObject &params);
    void handleSaveImageDialog(const QJsonValue &rpcId, const QJsonObject &params);
    QString saveProject(const QJsonObject &payload, const QString &suggested);
    void handleSaveProjectDialog(const QJsonValue &rpcId, const QJsonObject &params);
    void handleCopyFeedbackBundle(const QJsonValue &rpcId, const QJsonObject &params);
    void handleSaveSettings(const QJsonValue &rpcId, const QJsonValue &patch);
    void commitSettings(const QJsonValue &rpcId, const AppSettings &next);
    void handleDiagnosticsExport(const QJsonValue &rpcId);
    void handleDiagnosticsOpenFolder(const QJsonValue &rpcId);
    void handleUpdatesCheck(const QJsonValue &rpcId, bool autoOnce);
    void handleSkillsSync(const QJsonValue &rpcId, const QJsonObject &params);
    void handleOcrRect(const QJsonValue &rpcId, const QJsonObject &params);
    void handleAgentComplete(const QJsonValue &rpcId, const QJsonObject &params);
    void handleAiSaveProviders(const QJsonValue &rpcId, const QJsonObject &params);
    void handleAiTestConnection(const QJsonValue &rpcId, const QJsonObject &params);
    void handleAiAnalyze(const QJsonValue &rpcId, const QJsonObject &params);

    B2AssetServer server_;
    WebView2Host *webview_ = nullptr;
    OcrEngine *ocr_ = nullptr;
    AiCredentials *aiCredentialReader_ = nullptr;
    AiFeedbackClient *aiClient_ = nullptr;
    UpdateChecker *updater_ = nullptr;
    SettingsApplyHandler settingsApplyHandler_;
    AppSettings settings_;
    QString settingsFile_;
    QMap<QString, QString> apiKeys_;
    // AiFeedbackClient runs one operation at a time, including all its batches.
    struct AiRequest {
        enum Kind { ConnectionTest, Analysis };
        QJsonValue id;
        Kind kind;
        QJsonValue runId;
        qint64 inputTokens = 0;
        qint64 outputTokens = 0;
    };
    std::optional<AiRequest> pendingAi_;
    QJsonValue pendingUpdateCheckId_;
    std::optional<UpdateChecker::Result> updateResult_;
    QString pendingView_;
    QString pendingVideoError_;
    QString snapshotRequest_;
    QJsonObject workspaceSnapshot_;

    B2Workspace workspace_;
    VideoPlayback *videoPlayer_ = nullptr;
    VideoPlayback *openingVideo_ = nullptr;
    QString transientFrame_;
    quint64 videoEpoch_ = 0;
    bool videoPreviewBusy_ = false;

    bool agentSession_ = false;
    int agentGeneration_ = 0;
    QString agentOutput_;
    QString agentDiagnosticSession_;
    FeedbackExportOptions agentExportOptions_;
    bool jsReady_ = false;
    bool dirty_ = false;
    bool checkingReplacement_ = false;
    int workspaceGeneration_ = 0;
    bool savingProject_ = false;
    bool changedWhileSaving_ = false;
    bool uiDarkOverride_ = false;
    bool hasDarkOverride_ = false;
    bool startupSkillSyncChecked_ = false;

    bool detectRunning_ = false;
};

} // namespace h2d
