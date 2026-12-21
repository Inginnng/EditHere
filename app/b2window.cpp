#include "b2window.h"
#include "agentprotocol.h"
#include "aifeedbacksnapshot.h"
#include "autostart.h"
#include "detector.h"
#include "diagnostics.h"
#include "feedbackclipboard.h"
#include "i18n.h"
#include "projectfiles.h"
#include "skillsync.h"
#include "ui.h"
#include "webview2host.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QKeyEvent>
#include <QShortcut>
#include "videoproject.h"
#include "videoplayback.h"
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QtConcurrent/QtConcurrentRun>
#include <QJsonDocument>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QScopedValueRollback>
#include <QShowEvent>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dwmapi.h>
#endif

#include <algorithm>
#include <utility>

namespace h2d {

namespace {

// Manual workbench exports and AI analysis do not request OCR. Agent requests
// carry their own options, also constrained by the user's export preferences.
FeedbackExportOptions manualExportOptions(ImageExportMode mode) {
    FeedbackExportOptions options;
    options.mode = mode;
    options.includeRecognizedText = false;
    return options;
}

struct BooleanPreference {
    const char *name;
    bool AppSettings::*member;
};

constexpr BooleanPreference booleanPreferences[] = {
    {"captureOnStartup", &AppSettings::captureOnStartup},
    {"launchAtLogin", &AppSettings::launchAtLogin},
    {"fitImageOnOpen", &AppSettings::fitImageOnOpen},
    {"confirmBeforeDiscard", &AppSettings::confirmBeforeDiscard},
    {"aiAnalysisEnabled", &AppSettings::aiAnalysisEnabled},
    {"includeOcr", &AppSettings::regionOcrEnabled},
    {"includeRecognizedText", &AppSettings::includeRecognizedText},
    {"includeWindowTitle", &AppSettings::includeWindowTitle},
    {"copyJsonTextWithImage", &AppSettings::copyJsonTextWithImage},
    {"scrollAutoCrop", &AppSettings::scrollAutoCrop},
    {"scrollUltraLong", &AppSettings::scrollUltraLong},
    {"checkUpdatesOnStartup", &AppSettings::checkUpdatesOnStartup},
    {"autoSyncSkills", &AppSettings::autoSyncSkills},
    {"showInstalledSkillsOnly", &AppSettings::showInstalledSkillsOnly},
};

QString themeModeToString(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Light: return "light";
    case ThemeMode::Dark: return "dark";
    case ThemeMode::System: return "system";
    }
    return "light";
}

QString languageModeToString(LanguageMode lang) {
    switch (lang) {
    case LanguageMode::English: return "en";
    case LanguageMode::TraditionalChinese: return "zh_TW";
    case LanguageMode::SimplifiedChinese: return "zh_CN";
    case LanguageMode::System:
    default: return "system";
    }
}

std::optional<LanguageMode> stringToLanguageMode(const QString &value) {
    if (value == "en" || value == "English") return LanguageMode::English;
    if (value == "zh_TW" || value == QString::fromUtf8("繁體中文")) return LanguageMode::TraditionalChinese;
    if (value == "zh_CN" || value == QString::fromUtf8("简体中文")) return LanguageMode::SimplifiedChinese;
    if (value == "system" || value == QString::fromUtf8("跟随系统")) return LanguageMode::System;
    return std::nullopt;
}

QString ocrLanguageModeToString(OcrLanguageMode mode) {
    switch (mode) {
    case OcrLanguageMode::SimplifiedChinese: return "zh_CN";
    case OcrLanguageMode::English: return "en";
    case OcrLanguageMode::System:
    default: return "system";
    }
}

QString exportModeToString(ImageExportMode mode) {
    switch (mode) {
    case ImageExportMode::Embedded: return "embedded";
    case ImageExportMode::None: return "none";
    case ImageExportMode::File:
    default: return "file";
    }
}

QString normalizeAiProtocol(const QString &value) {
    if (value == "responses") return "responses";
    if (value == "anthropic" || value == "anthropic-messages") return "anthropic-messages";
    return "chat-completions";
}

QString maskSecretKey(const QString &key) {
    const QString trimmed = key.trimmed();
    if (trimmed.isEmpty()) return {};
    if (trimmed.size() <= 8) return QStringLiteral("••••••••");
    return trimmed.left(3) + QStringLiteral("••••••••") + trimmed.right(4);
}

QString sanitizeProviderId(const QString &raw) {
    QString id = raw.trimmed().toLower();
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9][a-z0-9-]{0,63}$"));
    if (valid.match(id).hasMatch()) return id;
    id.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
    id.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    if (id.isEmpty()) id = QStringLiteral("custom");
    return id.left(64);
}

AiConnectionSettings connectionFromJson(const QJsonObject &obj, const QString &providerId) {
    AiConnectionSettings conn = defaultAiConnection(providerId);
    conn.providerId = providerId;
    if (obj.contains("endpoint") || obj.contains("baseUrl")) {
        const QString ep = obj.contains("endpoint") ? obj.value("endpoint").toString()
                                                    : obj.value("baseUrl").toString();
        conn.baseUrl = ep.trimmed();
    }
    if (obj.contains("model")) {
        conn.model = obj.value("model").toString().trimmed();
    }
    if (obj.contains("protocol")) {
        conn.protocol = normalizeAiProtocol(obj.value("protocol").toString());
    }
    if (obj.contains("note") || obj.contains("extraInstructions")) {
        conn.extraInstructions = obj.contains("note") ? obj.value("note").toString()
                                                      : obj.value("extraInstructions").toString();
    }
    const int to = obj.value("timeout").toVariant().toInt();
    if (to >= 10 && to <= 600) {
        conn.timeoutSeconds = to;
    }
    return conn;
}

} // namespace

B2Window::B2Window(const AppSettings &settings, const QString &settingsFile, QWidget *parent)
    : QMainWindow(parent),
      server_(this),
      webview_(new WebView2Host(this)),
      ocr_(new OcrEngine(this)),
      aiClient_(new AiFeedbackClient(this)),
      settings_(settings),
      settingsFile_(settingsFile) {
    setWindowTitle(tr("EditHere"));
    setWindowIcon(QGuiApplication::windowIcon());
    resize(1360, 860);
    setMinimumSize(820, 580);

    setCentralWidget(webview_);
    auto *fullscreen = new QShortcut(QKeySequence(Qt::Key_F11), this);
    connect(fullscreen, &QShortcut::activated, this, &B2Window::toggleFullscreen);

    connect(webview_, &WebView2Host::messageReceived, this, &B2Window::handleWebMessage, Qt::QueuedConnection);
    connect(webview_, &WebView2Host::filePathsReceived, this, &B2Window::handleDropFilePaths, Qt::QueuedConnection);
    connect(webview_, &WebView2Host::failed, this, [this](const QString &reason) {
        diagnostics::write(diagnostics::Level::Warning, "b2.window_webview_failed", reason);
        emit webviewFailed(reason);
    });

    connect(aiClient_, &AiFeedbackClient::usageAvailable, this, [this](qint64 input, qint64 output) {
        if (!pendingAi_) return;
        pendingAi_->inputTokens = input;
        pendingAi_->outputTokens = output;
    });
    connect(aiClient_, &AiFeedbackClient::completed, this, [this](const QString &text) {
        const auto request = std::exchange(pendingAi_, std::nullopt);
        if (!request) return;
        if (request->kind == AiRequest::ConnectionTest)
            return sendRpcResult(request->id, true, QJsonObject{{"ok", true}, {"reply", text}});
        sendRpcResult(request->id, true, QJsonObject{{"ok", true}, {"text", text},
            {"inputTokens", double(request->inputTokens)}, {"outputTokens", double(request->outputTokens)}});
    });
    const auto failAi = [this](const QString &message) {
        if (const auto request = std::exchange(pendingAi_, std::nullopt))
            sendRpcResult(request->id, false, {}, message);
    };
    connect(aiClient_, &AiFeedbackClient::failed, this, failAi);
    connect(aiClient_, &AiFeedbackClient::cancelled, this, [this, failAi] {
        if (pendingAi_) failAi(pendingAi_->kind == AiRequest::ConnectionTest
            ? tr("已取消测试连接。") : tr("已取消 AI 解析。"));
    });

    updater_ = new UpdateChecker(this);
    connect(updater_, &UpdateChecker::finished, this, [this] {
        const auto id = std::exchange(pendingUpdateCheckId_, QJsonValue());
        if (id.isNull() || id.isUndefined()) return;
        updateResult_ = updater_->lastResult();
        sendRpcResult(id, true, updateResultJson());
    });
    connect(updater_, &UpdateChecker::downloadProgress, this, [this](qint64 received, qint64 total) {
        pushEvent("updates.progress", {{"phase", "downloading"}, {"received", received}, {"total", total}});
    });
    connect(updater_, &UpdateChecker::installerPreparing, this, [this] {
        pushEvent("updates.progress", {{"phase", "preparing"}});
    });
    connect(updater_, &UpdateChecker::installFailed, this, [this](const QString &message) {
        pushEvent("updates.progress", {{"phase", "idle"}, {"message", message}});
    });
    connect(updater_, &UpdateChecker::installStarted, this, &B2Window::updateInstallStarted);

    QString serverError;
    if (!server_.start(&serverError)) {
        QTimer::singleShot(0, this, [this, serverError]() { emit webviewFailed(serverError); });
        return;
    }

    webview_->initialize();
    webview_->navigate(server_.indexUrl());
}

B2Window::~B2Window() {
    stopVideo();
    // Close WebView2 before QWidget tears down its parent HWND.
    delete webview_;
}

bool B2Window::isEffectiveDark() const {
    if (hasDarkOverride_) return uiDarkOverride_;
    if (settings_.theme == ThemeMode::Dark) return true;
    if (settings_.theme == ThemeMode::Light) return false;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

void B2Window::syncDwmTitleBar(bool dark) {
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (hwnd) {
        BOOL val = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &val, sizeof(val));
    }
#else
    Q_UNUSED(dark);
#endif
}

void B2Window::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
#ifdef Q_OS_WIN
    const BOOL disabled = TRUE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()), DWMWA_TRANSITIONS_FORCEDISABLED,
                          &disabled, sizeof(disabled));
#endif
    syncDwmTitleBar(isEffectiveDark());
}

void B2Window::toggleFullscreen() {
    if (isFullScreen()) {
        if (maximizedBeforeFullscreen_) showMaximized();
        else showNormal();
        return;
    }
    maximizedBeforeFullscreen_ = isMaximized();
    if (maximizedBeforeFullscreen_) {
        showNormal();
        QTimer::singleShot(0, this, &QWidget::showFullScreen);
    } else {
        showFullScreen();
    }
}

void B2Window::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && isFullScreen()) {
        toggleFullscreen();
        event->accept();
    } else {
        QMainWindow::keyPressEvent(event);
    }
}

void B2Window::closeEvent(QCloseEvent *event) {
    event->ignore();
    if (checkingReplacement_ || savingProject_)
        return;

    if (agentSession_) {
        const QScopedValueRollback guard(checkingReplacement_, true);
        const auto generation = workspaceGeneration_;
        const auto agent = agentGeneration_;
        const auto choice = QMessageBox::question(
            this, tr("结束标注会话"),
            tr("当前正在等待提交批注返回给 AI。\n确定要取消本次会话并返回吗？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (choice != QMessageBox::Yes || generation != workspaceGeneration_ || agent != agentGeneration_)
            return;
        if (agentSession_) {
            setAgentSession(false, {}, {}, "cancelled");
            emit agentSessionCancelled();
        }
    }
    if (!allowReplace())
        return;
    if (hasDocument() || dirty_ || openingVideo_) {
        resetWorkspace();
        pushWorkspaceState();
    }
    // Hide cleanly to system tray so global shortcuts and agent server stay active.
    hide();
}

void B2Window::resetWorkspace() {
    stopVideo();
    pendingVideoError_.clear();
    workspace_ = {};
    server_.clearImages();
    dirty_ = false;
    workspaceSnapshot_ = {};
    ++workspaceGeneration_;
}

void B2Window::markWorkspaceDirty() {
    dirty_ = true;
    workspaceSnapshot_ = {};
    if (savingProject_)
        changedWhileSaving_ = true;
    emit workspaceChanged();
}

void B2Window::trackWorkspaceChanges() {
    if (jsReady_)
        pushEvent("workspace.trackChanges", {{"generation", workspaceGeneration_}});
}

QJsonObject B2Window::requestWorkspaceSnapshot() {
    if (!jsReady_ || workspace_.pages.isEmpty())
        return {{"pages", workspace_.pagesJson()}, {"groupNotes", workspace_.groupNotes},
                {"generation", workspaceGeneration_}};

    if (!workspaceSnapshot_.isEmpty())
        return std::exchange(workspaceSnapshot_, {});

    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &B2Window::workspaceSnapshotReceived, &loop, &QEventLoop::quit);
    snapshotRequest_ = uniqueId();
    pushEvent("workspace.requestSnapshot", {{"request", snapshotRequest_}});
    deadline.start(5000);
    loop.exec();
    snapshotRequest_.clear();
    return std::exchange(workspaceSnapshot_, {});
}

bool B2Window::allowReplace() {
    if (checkingReplacement_ || savingProject_)
        return false;
    if (!settings_.confirmBeforeDiscard)
        return true;
    if (!dirty_)
        return true;

    const QScopedValueRollback guard(checkingReplacement_, true);
    const auto generation = workspaceGeneration_;
    const auto agent = agentGeneration_;
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
    const auto choice = QMessageBox::question(
        this, tr("保留当前修改？"), tr("当前工作台有未保存的截图或批注。是否先保存项目？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (generation != workspaceGeneration_ || agent != agentGeneration_) return false;
    if (choice == QMessageBox::Discard)
        return true;
    if (choice != QMessageBox::Save)
        return false;

    const auto snapshot = requestWorkspaceSnapshot();
    if (generation != workspaceGeneration_ || agent != agentGeneration_) return false;
    if (snapshot.isEmpty()) {
        QMessageBox::warning(this, tr("保存项目失败"), tr("无法取得当前批注，请重试保存。"));
        return false;
    }
    try {
        return !saveProject(snapshot, QStringLiteral("edithere-project.edithere")).isEmpty() &&
               !dirty_ && generation == workspaceGeneration_ && agent == agentGeneration_;
    } catch (const std::exception &e) {
        QMessageBox::warning(this, tr("保存项目失败"), QString::fromUtf8(e.what()));
        return false;
    }
}

void B2Window::openEmpty() {
    if (agentSession_ || !allowReplace())
        return;
    resetWorkspace();
    pushWorkspaceState();
    navigateToView("workspace");
}

static B2Page capturedPage(Document doc) {
    B2Page page;
    page.name = doc.title;
    if (page.name.trimmed().isEmpty()) {
        if (doc.source == "scroll") page.name = QStringLiteral("Scroll Capture");
        else if (doc.source == "clipboard") page.name = QStringLiteral("Clipboard");
        else if (doc.source == "demo") page.name = QStringLiteral("Demo Page");
        else page.name = QStringLiteral("Screenshot");
    }
    page.routeHint = doc.capture.value("windowTitle").toString();
    if (page.routeHint.isEmpty()) page.routeHint = QStringLiteral("Desktop Capture");
    page.document = std::move(doc);
    return page;
}

static B2Page filePage(Document doc, const QFileInfo &file) {
    B2Page page;
    const bool isImage = doc.source == "file" && doc.title == file.fileName();
    page.name = isImage || doc.title.trimmed().isEmpty() ? file.completeBaseName() : doc.title;
    page.routeHint = file.fileName();
    page.document = std::move(doc);
    return page;
}

void B2Window::openCapturedDocument(Document doc, bool replaceExisting) {
    if (doc.image.isNull()) return;
    if (doc.png.isEmpty()) doc.png = encodePng(doc.image);

    try {
        appendPages({capturedPage(std::move(doc))}, false, replaceExisting);
    } catch (const std::runtime_error &error) {
        if (replaceExisting) throw;
        // The capture overlay has already closed. Bring the unchanged workspace back.
        if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
        show();
        raise();
        activateWindow();
        QMessageBox::warning(this, tr("EditHere"), QString::fromUtf8(error.what()));
    }
}

QString B2Window::uniquePageName(const QString &baseName) const {
    QString name = baseName.left(200);
    for (int number = 2; std::any_of(workspace_.pages.cbegin(), workspace_.pages.cend(), [&name](const B2Page &page) {
             return page.name.compare(name, Qt::CaseInsensitive) == 0;
         }); ++number) {
        const QString suffix = QStringLiteral(" %1").arg(number);
        name = baseName.left(200 - suffix.size()) + suffix;
    }
    return name;
}

ImageSetSize B2Window::imageSetSize() const {
    ImageSetSize size;
    for (const auto &page : workspace_.pages) size.add(page.document);
    return size;
}

void B2Window::appendPages(QVector<B2Page> additions, bool fromFileDialog, bool replaceExisting) {
    if (additions.isEmpty()) return;
    if (workspace_.video && !replaceExisting) {
        if (agentSession_ || !allowReplace()) return;
        replaceExisting = true;
    }
    // Reject the entire batch before registering any media or replacing the current project.
    auto size = replaceExisting ? ImageSetSize{} : imageSetSize();
    for (const auto &page : std::as_const(additions)) size.add(page.document);
    if (replaceExisting) resetWorkspace();
    const bool hadPages = !workspace_.pages.isEmpty();
    QSet<QString> ids;
    for (const auto &page : std::as_const(workspace_.pages)) ids.insert(page.id);
    for (auto &page : additions) {
        auto &doc = page.document;
        if (doc.id.isEmpty() || ids.contains(doc.id)) doc.id = uniqueId();
        ids.insert(doc.id);
        page.id = doc.id;
        page.name = uniquePageName(page.name);
        doc.title = page.name;
        page.mediaUrl = server_.registerImage(page.id, doc.image, doc.png);
        workspace_.pages.append(std::move(page));
    }
    workspace_.activePageId = workspace_.pages.constLast().id;
    if (fromFileDialog && workspace_.pages.size() > 1) workspace_.imageSetProject = true;
    if (!hadPages) {
        dirty_ = false;
        workspaceSnapshot_ = {};
        ++workspaceGeneration_;
    }
    if (hadPages || (!fromFileDialog && additions.size() > 1)) markWorkspaceDirty();

    // Publish one coherent gallery and prioritize its visible page, even on multi-file paste.
    pushWorkspaceState();
    detectNextPage();
    if (!fromFileDialog) {
        if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
        show();
        raise();
        activateWindow();
        navigateToView("workspace");
    }
}

bool B2Window::openMediaPath(const QString &path) {
    if (isVideoFile(path) || isVideoProjectFile(path)) return openVideoByPath(path);
    if (agentSession_ || !allowReplace())
        return false;
    const QFileInfo fi(path);
    if (isImageSetFile(path)) {
        ImageSet set = loadImageSet(path);
        resetWorkspace();
        workspace_.imageSetProject = true;
        workspace_.setTitle = set.name;

        for (int i = 0; i < set.pages.size(); ++i) {
            auto setPage = set.pages[i];
            if (setPage.document.image.isNull()) continue;
            B2Page page;
            page.id = setPage.id.isEmpty() ? QString("page-%1").arg(i + 1) : setPage.id;
            page.name = uniquePageName(setPage.name.isEmpty() ? page.id : setPage.name);
            setPage.document.title = page.name;
            page.routeHint = QFileInfo(setPage.document.imageFile).fileName();
            if (page.routeHint.isEmpty()) page.routeHint = page.id;
            page.document = std::move(setPage.document);
            page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
            workspace_.pages.append(std::move(page));
        }

        workspace_.groupNotes = editableGroupNotes(set.groupNotes);
        workspace_.activePageId = set.activeId;
    } else {
        Document doc = loadDocument(path);
        if (doc.image.isNull()) throw std::runtime_error(tr("无法读取图片或项目文件").toStdString());
        if (doc.png.isEmpty()) doc.png = encodePng(doc.image);

        resetWorkspace();

        auto page = filePage(std::move(doc), fi);
        page.id = page.document.id.isEmpty() ? uniqueId() : page.document.id;
        page.document.title = page.name;
        page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
        workspace_.pages.append(std::move(page));
        workspace_.activePageId = workspace_.pages.first().id;
    }

    dirty_ = false;
    pushWorkspaceState();
    show();
    raise();
    activateWindow();

    detectNextPage();
    navigateToView("workspace");
    return true;
}

void B2Window::setPageContext(const QString &pageContext) {
    const auto text = pageContext.trimmed();
    validatePageContext(text);
    for (auto &page : workspace_.pages) {
        if (page.id != workspace_.activePageId) continue;
        auto &doc = page.document;
        auto capture = doc.capture;
        if (capture.isEmpty()) capture = {{"source", doc.source}, {"capturedAt", doc.createdAt}};
        capture["page"] = text;
        capture["pageSource"] = "agent";
        validateCaptureContext(capture);
        if (capture == doc.capture) return;
        doc.capture = std::move(capture);
        markWorkspaceDirty();
        pushWorkspaceState();
        return;
    }
}

void B2Window::setAgentSession(bool active, const QString &outputPath,
                                const FeedbackExportOptions &options, const QString &reason,
                                const QString &sessionId) {
    if (active)
        agentDiagnosticSession_ = sessionId.isEmpty() ? uniqueId() : sessionId;
    ++agentGeneration_;
    agentSession_ = active;
    agentOutput_ = outputPath;
    agentExportOptions_ = options;
    pushAgentSessionState(reason);
}

void B2Window::applyPreferences(const AppSettings &settings) {
    QJsonValue canceledCheck;
    if (settings_.updateSource != settings.updateSource) {
        updater_->cancelCheck();
        updateResult_.reset();
        canceledCheck = std::exchange(pendingUpdateCheckId_, QJsonValue());
    }
    if (settings_.aiAnalysisEnabled && !settings.aiAnalysisEnabled) {
        aiClient_->cancel();
        apiKeys_.clear();
        delete aiCredentialReader_;
        aiCredentialReader_ = nullptr;
    }
    settings_ = settings;
    hasDarkOverride_ = false;
    syncDwmTitleBar(isEffectiveDark());
    if (!canceledCheck.isNull() && !canceledCheck.isUndefined())
        sendRpcResult(canceledCheck, false, {}, tr("更新源已更改，请重新检查。"));
}

void B2Window::setPreferences(const AppSettings &settings) {
    const bool languageChanged = settings_.language != settings.language;
    applyPreferences(settings);
    if (!jsReady_) return;
    QJsonObject state{{"preferences", buildPreferencesJson()}, {"ai", buildAiStateJson()}};
    if (languageChanged) state.insert("doctor", buildDoctorSnapshotJson());
    pushEvent("session.state", state);
}

void B2Window::navigateToView(const QString &viewId) {
    if (jsReady_)
        pushEvent("view.navigate", {{"view", viewId}});
    else
        pendingView_ = viewId;
}

QJsonObject B2Window::updateResultJson() const {
    if (!updateResult_)
        return {};
    const auto &result = *updateResult_;
    QString status = "failed";
    if (result.status == UpdateChecker::Available) status = "available";
    else if (result.status != UpdateChecker::Failed) status = "upToDate";
    // Switching sources always cancels pending checks and drops their cached results.
    return {{"updateSource", settings_.updateSource}, {"status", status},
            {"rateLimited", result.rateLimited},
            {"tagName", result.tagName}, {"currentVersion", EDITHERE_VERSION},
            {"url", result.url.toString()}, {"message", result.message},
            {"canInstall", UpdateChecker::canAutoInstall(result, UpdateChecker::installedCopy(), true)}};
}

void B2Window::offerUpdate(const UpdateChecker::Result &result) {
    if (updater_->busy() || updater_->downloading())
        return;
    updateResult_ = result;
    navigateToView("diagnostics");
    if (jsReady_)
        pushEvent("updates.result", updateResultJson());
}

void B2Window::triggerOpenDialog() {
    handleOpenFilesDialog(QJsonValue());
}

QJsonObject B2Window::buildRpcResult(const QJsonValue &id, bool ok, const QJsonValue &data,
                                    const QString &error, const QString &errorCode, const QJsonObject &errorDetails) {
    QJsonObject msg{{"type", "rpcResult"}, {"id", id}, {"ok", ok}};
    if (ok) {
        msg["data"] = data;
    } else {
        msg["error"] = error;
        if (!errorCode.isEmpty()) msg["errorCode"] = errorCode;
        if (!errorDetails.isEmpty()) msg["errorDetails"] = errorDetails;
    }
    return msg;
}

void B2Window::sendRpcResult(const QJsonValue &id, bool ok, const QJsonValue &data,
                             const QString &error, const QString &errorCode, const QJsonObject &errorDetails) {
    if (id.isUndefined() || id.isNull()) return;
    const auto response = buildRpcResult(id, ok, data, error, errorCode, errorDetails);
    if (rpcResultObserver_) rpcResultObserver_(response);
    webview_->postJsonMessage(response);
}

void B2Window::sendRpcFailure(const QJsonValue &id, const std::exception &error, bool agentComplete) {
    const auto *validation = dynamic_cast<const DocumentValidationError *>(&error);
    const QString message = QString::fromUtf8(error.what());
    QJsonArray issues;
    if (validation) {
        for (auto issue : validation->issues) {
            if (issue.scope == "page_note" && issue.pageIndex == 0 && workspace_.pages.size() == 1) {
                issue.pageIndex = 1;
                issue.pageId = workspace_.pages.first().id;
            }
            issues.append(issue.json());
        }
    }
    if (agentComplete) {
        QJsonObject fields{{"code", validation ? "validation_failed" : "error"},
                           {"isImageSet", hasImageSet()}, {"pageCount", int(workspace_.pages.size())},
                           {"session", agentDiagnosticSession_}};
        if (validation) {
            const auto first = issues.first().toObject();
            for (const auto *key : {"reason", "scope", "field", "expected", "actual", "pageIndex",
                                    "noteIndex", "noteNumber", "noteKind", "hasMovement", "groupNoteIndex"}) {
                if (first.contains(key)) fields[key] = first.value(key);
            }
            fields["issueCount"] = int(issues.size());
        } else {
            fields["reason"] = "feedback_commit_failed";
        }
        diagnostics::write(diagnostics::Level::Error, "b2.agent_complete_failed",
                           validation ? "Feedback validation failed" : "Feedback commit failed", fields);
    }
    if (validation)
        sendRpcResult(id, false, {}, message, "validation_failed", {{"issues", issues}});
    else
        sendRpcResult(id, false, {}, message);
}

void B2Window::pushEvent(const QString &eventName, const QJsonObject &data) {
    webview_->postJsonMessage(QJsonObject{{"type", "event"}, {"event", eventName}, {"data", data}});
}

void B2Window::pushWorkspaceState() {
    if (!jsReady_) return;
    pushEvent("session.state", buildWorkspaceStateJson());
}

void B2Window::pushAgentSessionState(const QString &reason) {
    if (!jsReady_) return;
    pushEvent("agent.state", {{"active", agentSession_}, {"agentMode", agentSession_},
                              {"agentGeneration", agentGeneration_}, {"reason", reason}});
}

void B2Window::detectNextPage() {
    // At most 64 pages. The gallery itself is the queue, so deleting,
    // replacing or selecting a page cannot leave a second queue out of sync.
    if (detectRunning_) return;
    const B2Page *next = nullptr;
    for (const auto &page : std::as_const(workspace_.pages)) {
        if (page.document.blocksDetected || page.document.image.isNull()) continue;
        if (!next) next = &page;
        if (page.id == workspace_.activePageId) {
            next = &page;
            break;
        }
    }
    if (!next) return;

    detectRunning_ = true;
    const QImage image = next->document.image;
    auto *watcher = new QFutureWatcher<QVector<Candidate>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this,
            [this, watcher, generation = workspaceGeneration_, id = next->id, key = image.cacheKey()] {
        watcher->deleteLater();
        detectRunning_ = false;
        if (generation == workspaceGeneration_) {
            for (auto &page : workspace_.pages) {
                auto &doc = page.document;
                if (page.id != id || doc.image.cacheKey() != key || doc.blocksDetected) continue;
                mergeDetectedBlocks(doc.candidates, watcher->result());
                doc.blocksDetected = true;
                if (jsReady_)
                    pushEvent("page.blocksUpdated", {{"generation", generation}, {"pageId", id},
                                                     {"imageUrl", page.mediaUrl}, {"blocks", page.blocks()}});
                break;
            }
        }
        detectNextPage();
    });
    watcher->setFuture(QtConcurrent::run([image] { return detectBlocks(image); }));
}

QJsonObject B2Window::buildDiagnosticsJson() const {
    const QString dir = diagnostics::directory();
    return QJsonObject{
        {"directory", dir.isEmpty() ? QString() : QDir::toNativeSeparators(dir)},
        {"fileCount", int(diagnostics::logFiles().size())},
        {"lastError", diagnostics::lastError()},
    };
}

QJsonObject B2Window::buildPreferencesJson() const {
    QString startupError;
    const bool registeredLaunch = launchAtLoginEnabled(&startupError);
    const bool effectiveLaunch = startupError.isEmpty() ? registeredLaunch : settings_.launchAtLogin;
    const QString loginNotice = startupError.isEmpty() ? launchAtLoginNotice() : startupError;

    QJsonObject shortcutsObj;
    QJsonArray shortcutDefsArr;
    for (const auto &def : shortcutDefinitions()) {
        shortcutsObj.insert(def.id, settings_.shortcuts.value(def.id).toString(QKeySequence::PortableText));
        shortcutDefsArr.append(QJsonObject{
            {"id", def.id},
            {"label", def.label},
            {"global", def.global},
            {"scope", def.scope},
            {"defaultKey", def.defaultKey.toString(QKeySequence::PortableText)},
        });
    }

    QJsonArray trayActionsArr;
    for (const auto &def : trayActionDefinitions()) {
        trayActionsArr.append(QJsonObject{
            {"id", def.id},
            {"label", def.label},
        });
    }

    QJsonObject result{
        {"theme", themeModeToString(settings_.theme)},
        {"language", languageModeToString(settings_.language)},
        {"effectiveLanguage", resolveLanguage(settings_.language)},
        {"ocrLanguage", ocrLanguageModeToString(settings_.ocrLanguage)},
        {"launchAtLoginNotice", loginNotice},
        {"defaultTool", settings_.defaultTool},
        {"traySingleClick", settings_.traySingleClick},
        {"trayDoubleClick", settings_.trayDoubleClick},
        {"trayActions", trayActionsArr},
        {"includeCoordinates", true},
        {"exportMode", exportModeToString(settings_.imageExportMode)},
        {"workspaceExportAction", settings_.workspaceExportAction},
        {"captureShadow", settings_.captureStyle.shadow},
        {"captureCornerRadius", settings_.captureStyle.cornerRadius},
        {"feedbackDir", settings_.feedbackDir},
        {"scrollAxis", settings_.scrollAxis == Qt::Horizontal ? "horizontal" : "vertical"},
        {"updateSource", settings_.updateSource},
        {"shortcuts", shortcutsObj},
        {"shortcutDefinitions", shortcutDefsArr},
    };
    for (const auto &field : booleanPreferences)
        result.insert(field.name, settings_.*field.member);
    result.insert("launchAtLogin", effectiveLaunch);
    return result;
}

QJsonObject B2Window::buildDoctorSnapshotJson() const {
    const QString wvVer = webview_->runtimeVersion().isEmpty() ? tr("内置运行") : webview_->runtimeVersion();

    return QJsonObject{
        {"activeRoute", "desktop"},
        {"desktopVersion", QString("%1 (Qt6 + WebView2 %2)").arg(EDITHERE_VERSION, wvVer)},
        {"nodeVersion", "Desktop Native"},
        {"unifiedMcpSnippet", unifiedMcpSnippet(resolveBundledMcpPath())},
        {"checks", QJsonArray{
            QJsonObject{
                {"id", "core"},
                {"label", tr("原生截图 / HDR / 长截图核心")},
                {"detail", tr("C++20 + Qt6 已就绪（Windows DXGI HDR 与零延迟遮罩已激活）")},
                {"status", "ok"},
            },
            QJsonObject{
                {"id", "bridge"},
                {"label", tr("WebView2 系统容器桥接")},
                {"detail", tr("Microsoft Edge WebView2 %1 已连接（%2）").arg(wvVer, QCoreApplication::applicationFilePath())},
                {"status", "ok"},
            },
            QJsonObject{
                {"id", "ocr"},
                {"label", tr("Windows 本机离线 OCR")},
                {"detail", OcrEngine::supported() ? tr("Windows WinRT OCR 可用") : tr("未检测到系统语言 OCR 引擎")},
                {"status", OcrEngine::supported() ? "ok" : "warn"},
            },
            QJsonObject{
                {"id", "loopback"},
                {"label", tr("本地回环资产与媒体服务")},
                {"detail", tr("127.0.0.1:%1 · 零磁盘复制直传无损 PNG").arg(server_.port())},
                {"status", server_.isRunning() ? "ok" : "warn"},
            },
        }},
    };
}

QJsonObject B2Window::buildSkillsStateJson() const {
    return skillSyncSnapshotToJson(inspectHostSkills());
}

void B2Window::runStartupSkillCheckIfNeeded() {
    if (startupSkillSyncChecked_) return;
    startupSkillSyncChecked_ = true;
    if (!settings_.autoSyncSkills) return;
    const QString appDir = QCoreApplication::applicationDirPath();
    struct StartupSkillOutcome {
        QVector<SkillSyncActionResult> results;
        SkillSyncSnapshot snapshot;
    };
    auto *watcher = new QFutureWatcher<StartupSkillOutcome>(this);
    connect(watcher, &QFutureWatcher<StartupSkillOutcome>::finished, this, [this, watcher]() {
        const StartupSkillOutcome out = watcher->result();
        watcher->deleteLater();
        if (!jsReady_) return;
        const QJsonObject snapshotJson = skillSyncSnapshotToJson(out.snapshot);
        pushEvent("skills.state", snapshotJson);
        QJsonArray updatedNames;
        for (const auto &r : out.results) {
            if (r.state == "updated" || r.state == "installed") {
                updatedNames.append(r.name);
            }
        }
        if (!updatedNames.isEmpty()) {
            pushEvent("skills.autoSynced", QJsonObject{
                {"updatedHosts", updatedNames},
                {"skillVersion", out.snapshot.bundledSkillVersion},
            });
        }
    });
    watcher->setFuture(QtConcurrent::run([appDir]() {
        StartupSkillOutcome out;
        out.results = syncHostSkills({}, true, false, {}, {}, appDir);
        out.snapshot = inspectHostSkills({}, {}, appDir);
        return out;
    }));
}

QJsonObject B2Window::buildWorkspaceStateJson() const {
    return {{"hasDesktopPages", !workspace_.pages.isEmpty()}, {"workspaceGeneration", workspaceGeneration_},
            {"video", videoState()},
            {"activePageId", workspace_.activePageId}, {"pages", workspace_.pagesJson()}, {"groupNotes", workspace_.groupNotes}};
}

QJsonObject B2Window::buildSessionStateJson() const {
    // Only the initial handshake needs host inspection and configuration.
    // Page edits must not rediscover skills or overwrite a settings draft.
    auto state = buildWorkspaceStateJson();
    state.insert("mode", "desktop-webview");
    state.insert("version", EDITHERE_VERSION);
    state.insert("skillVersion", EDITHERE_SKILL_VERSION);
    state.insert("runtimeVersion", webview_->runtimeVersion());
    state.insert("agentMode", agentSession_);
    state.insert("agentSessionActive", agentSession_);
    state.insert("agentGeneration", agentGeneration_);
    state.insert("update", updateResultJson());
    state.insert("view", pendingView_);
    state.insert("preferences", buildPreferencesJson());
    state.insert("diagnostics", buildDiagnosticsJson());
    state.insert("doctor", buildDoctorSnapshotJson());
    state.insert("skills", buildSkillsStateJson());
    state.insert("ai", buildAiStateJson());
    return state;
}

void B2Window::preloadAiCredentials() {
    if (aiCredentialReader_) return;
    aiCredentialReader_ = new AiCredentials(this);
    connect(aiCredentialReader_, &AiCredentials::loaded, this, [this](const QString &id, const QString &key) {
        // A newer save (including an explicit removal) wins over a late read.
        if (apiKeys_.contains(id) || key.isEmpty()) return;
        apiKeys_.insert(id, key);
        if (jsReady_) pushEvent("ai.state", buildAiStateJson());
    });
    QSet<QString> ids;
    for (const auto &preset : aiProviderPresets()) {
        ids.insert(preset.id);
    }
    for (auto it = settings_.aiProviders.cbegin(); it != settings_.aiProviders.cend(); ++it) {
        ids.insert(it.key());
    }
    for (const QString &id : ids) {
        aiCredentialReader_->load(id);
    }
}

QJsonObject B2Window::buildAiStateJson() const {
    if (!settings_.aiAnalysisEnabled) return {};
    QJsonArray providersArr;
    QSet<QString> seen;

    const auto toJsonEntry = [&](const QString &id, const QString &presetId, const QString &name,
                                 const AiConnectionSettings &conn) {
        const QString key = apiKeys_.value(id);
        return QJsonObject{
            {"id", id},
            {"presetId", presetId},
            {"name", name},
            {"model", conn.model},
            {"endpoint", conn.baseUrl},
            {"protocol", conn.protocol},
            {"key", ""},
            {"keyPreview", maskSecretKey(key)},
            {"region", "cn"},
            {"timeout", QString::number(conn.timeoutSeconds)},
            {"note", conn.extraInstructions},
            {"saved", !key.isEmpty()},
        };
    };

    for (const auto &preset : aiProviderPresets()) {
        if (preset.id == "custom") continue;
        seen.insert(preset.id);
        AiConnectionSettings conn = settings_.aiProviders.value(preset.id, defaultAiConnection(preset.id));
        if (conn.baseUrl.isEmpty()) conn.baseUrl = preset.baseUrl;
        if (conn.model.isEmpty()) conn.model = preset.model;
        if (conn.protocol.isEmpty()) conn.protocol = preset.protocol;
        providersArr.append(toJsonEntry(preset.id, preset.id, preset.name, conn));
    }

    for (auto it = settings_.aiProviders.cbegin(); it != settings_.aiProviders.cend(); ++it) {
        if (seen.contains(it.key())) continue;
        providersArr.append(toJsonEntry(it.key(), "custom", it.key(), it.value()));
    }

    return QJsonObject{
        {"defaultProviderId", settings_.aiProviderId},
        {"systemPrompt", settings_.aiSystemPrompt},
        {"defaultSystemPrompt", aiSystemPrompt()},
        {"providers", providersArr},
    };
}

void B2Window::handleWebMessage(const QJsonObject &message) {
    if (message.value("type").toString() != "rpc") return;
    const QJsonValue id = message.value("id");
    const QString method = message.value("method").toString();
    try {
        dispatchRpc(id, method, message.value("params"));
    } catch (const ImageReadError &error) {
        sendRpcResult(id, false, {}, QString::fromUtf8(error.what()), error.code());
    } catch (const std::exception &error) {
        sendRpcFailure(id, error, method == "agent.complete");
    }
}

void B2Window::dispatchRpc(const QJsonValue &id, const QString &method, const QJsonValue &arguments) {
    const QJsonObject params = arguments.toObject();

    if (method == "bridge.handshake") {
        jsReady_ = true;
        diagnostics::write(diagnostics::Level::Info, "b2.bridge_handshake",
                           "WebView2 JS bridge connected",
                           {{"pages", workspace_.pages.size()}, {"agentMode", agentSession_}});
        sendRpcResult(id, true, buildSessionStateJson());
        if (!pendingVideoError_.isEmpty())
            videoError(std::exchange(pendingVideoError_, {}));
        pendingView_.clear();
        runStartupSkillCheckIfNeeded();
        return;
    }

    if (method == "workspace.changed") {
        if (!workspace_.pages.isEmpty() && params.value("generation").toInt(-1) == workspaceGeneration_)
            markWorkspaceDirty();
        sendRpcResult(id, true);
        return;
    }

    if (method == "workspace.snapshot") {
        if (!snapshotRequest_.isEmpty() && params.value("request").toString() == snapshotRequest_) {
            workspaceSnapshot_ = params.value("payload").toObject();
            emit workspaceSnapshotReceived();
        }
        sendRpcResult(id, true);
        return;
    }

    if (method == "capture.start") {
        requireCurrentSnapshot(params);
        const bool append = params.value("append").toBool();
        QTimer::singleShot(0, this, [this, append, generation = workspaceGeneration_] {
            if (generation == workspaceGeneration_) emit captureRequested(append);
        });
        sendRpcResult(id, true, QJsonObject{{"started", true}});
        return;
    }

    if (method == "file.openDialog") {
        requireCurrentSnapshot(params);
        return handleOpenFilesDialog(id);
    }

    if (method == "image.import") {
        requireCurrentSnapshot(params);
        auto bytes = decodeImageBytes(params.value("base64").toString());
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        const QFileInfo file(params.value("name").toString());
        const auto image = readImage(buffer, file.suffix().toLatin1());
        appendPages({capturedPage(fromImage(image, "file", file.completeBaseName().trimmed().left(200)))});
        return sendRpcResult(id, true, QJsonObject{{"generation", workspaceGeneration_}});
    }
    if (method == "clipboard.pasteImage") {
        requireCurrentSnapshot(params);
        return sendRpcResult(id, true, pasteImages(params.value("embed").toBool()));
    }

    if (method == "clipboard.readFilePaths") {
        QStringList paths;
        const auto *mime = QGuiApplication::clipboard()->mimeData();
        if (mime) {
            for (const auto &url : mime->urls()) {
                if (!url.isLocalFile()) continue;
                const QFileInfo file(url.toLocalFile());
                if (file.isFile()) paths.append(file.absoluteFilePath());
            }
        }
        QJsonArray pathArr;
        for (const auto &path : paths) pathArr.append(QDir::toNativeSeparators(path));
        sendRpcResult(id, true, QJsonObject{{"paths", pathArr}});
        return;
    }

    if (method == "video.openPath") {
        requireCurrentSnapshot(params);
        const QString path = params.value("path").toString();
        const bool opened = openVideoByPath(path);
        sendRpcResult(id, true, QJsonObject{{"opened", opened}});
        return;
    }

    if (method == "video.transport") return handleVideoTransport(id, params);
    if (method == "video.previewFeedback" && workspace_.video) {
        const auto result = buildBundleFromPayload(params.value("payload").toObject(),
                                                   manualExportOptions(ImageExportMode::None));
        return sendRpcResult(id, true, QJsonObject{{"json", QString::fromUtf8(result.bundle.json)}});
    }

    if (method == "window.fullscreen") {
        toggleFullscreen();
        sendRpcResult(id, true);
        return;
    }

    if (method == "window.close") {
        requireCurrentSnapshot(params);
        if (params.contains("agentGeneration") && params.value("agentGeneration").toInt(-1) != agentGeneration_)
            return sendRpcResult(id, false, {}, tr("当前没有等待返回的 AI 会话。"));
        if (isFullScreen()) toggleFullscreen();
        else QTimer::singleShot(0, this, [this, generation = workspaceGeneration_, agent = agentGeneration_] {
            if (generation == workspaceGeneration_ && agent == agentGeneration_) close();
        });
        sendRpcResult(id, true);
        return;
    }

    if (method == "page.select" || method == "page.remove" || method == "page.rename" ||
        method == "page.move" || method == "page.favorite" || method == "page.reorder")
        return handlePageCommand(id, method, params);

    if (method == "ocr.recognizeRect") {
        requireCurrentSnapshot(params);
        return handleOcrRect(id, params);
    }

    if (method == "pin.page") {
        requireCurrentSnapshot(params);
        // Pin only the composited pixels the user saw, never the unedited page.
        const auto rendered = renderedPng(params.value("pngBase64")).image;
        if (rendered.isNull()) {
            sendRpcResult(id, false, {}, tr("图像编码失败。"));
            return;
        }
        emit pinImageRequested(rendered);
        sendRpcResult(id, true, QJsonObject{{"pinned", true}});
        return;
    }

    if (method == "image.updatePage") return handleUpdatePageImage(id, params);
    if (method == "clipboard.copyImage") return handleCopyImage(id, params);
    if (method == "file.saveImage") return handleSaveImageDialog(id, params);
    if (method == "file.saveProject") return handleSaveProjectDialog(id, params);
    if (method == "clipboard.copyFeedbackBundle") return handleCopyFeedbackBundle(id, params);

    if (method == "clipboard.copyJsonText") {
        const auto options = manualExportOptions(settings_.copyJsonTextWithImage
            ? ImageExportMode::Embedded : ImageExportMode::None);
        const auto result = buildBundleFromPayload(params.value("payload").toObject(), options);
        QGuiApplication::clipboard()->setText(QString::fromUtf8(result.bundle.json));
        return sendRpcResult(id, true, QJsonObject{{"copied", true}, {"annotations", result.bundle.annotationCount}});
    }

    if (method == "clipboard.copyText") {
        const QString text = params.value("text").toString();
        QGuiApplication::clipboard()->setText(text);
        sendRpcResult(id, true, QJsonObject{{"copied", true}});
        return;
    }

    if (method == "file.saveText") return handleSaveTextDialog(id, params);

    if (method == "theme.sync") {
        uiDarkOverride_ = params.value("isDark").toBool();
        hasDarkOverride_ = true;
        syncDwmTitleBar(uiDarkOverride_);
        sendRpcResult(id, true, QJsonObject{{"dark", uiDarkOverride_}});
        return;
    }

    if (method == "settings.save") return handleSaveSettings(id, arguments);

    if (method == "settings.resetShortcuts") {
        AppSettings next = settings_;
        next.shortcuts = defaultSettings().shortcuts;
        commitSettings(id, next);
        return;
    }

    if (method == "settings.resetDefaults") {
        AppSettings next = defaultSettings();
        next.aiProviderId = settings_.aiProviderId;
        next.aiProviders = settings_.aiProviders;
        next.aiSystemPrompt = settings_.aiSystemPrompt;
        commitSettings(id, next);
        return;
    }

    if (method == "settings.chooseFeedbackDir") {
        const QString picked = QFileDialog::getExistingDirectory(
            this, tr("选择反馈临时目录"),
            settings_.feedbackDir.isEmpty() ? QString() : settings_.feedbackDir);
        if (picked.isEmpty()) {
            sendRpcResult(id, true, QJsonObject{{"cancelled", true}});
            return;
        }
        sendRpcResult(id, true, QJsonObject{{"cancelled", false}, {"path", QDir::toNativeSeparators(picked)}});
        return;
    }

    if (method == "diagnostics.getInfo") {
        sendRpcResult(id, true, buildDiagnosticsJson());
        return;
    }

    if (method == "diagnostics.export") return handleDiagnosticsExport(id);
    if (method == "diagnostics.openFolder") return handleDiagnosticsOpenFolder(id);
    if (method == "updates.check") return handleUpdatesCheck(id, params.value("autoOnce").toBool());

    if (method == "updates.downloadAndInstall") {
        if (updater_->busy() || updater_->downloading() || agentSession_ || !updateResult_ ||
            !UpdateChecker::canAutoInstall(*updateResult_, UpdateChecker::installedCopy(), true)) {
            sendRpcResult(id, false, {}, tr("当前无法自动安装更新，请检查更新或打开发布页。"));
            return;
        }
        const auto &result = *updateResult_;
        pushEvent("updates.progress", {{"phase", "downloading"}});
        updater_->downloadAndInstall(result.installer, result.installerHash, UpdateChecker::installedCopy(),
                                     result.tagName, result.installerSignature);
        sendRpcResult(id, true);
        return;
    }

    if (method == "updates.cancel") {
        updater_->cancelDownload();
        sendRpcResult(id, true);
        return;
    }

    if (method == "skills.getStatus") {
        sendRpcResult(id, true, buildSkillsStateJson());
        return;
    }

    if (method == "skills.sync") return handleSkillsSync(id, params);

    if (method == "updates.openReleases" || method == "shell.openExternal") {
        QUrl url(params.value("url").toString().trimmed());
        if (!url.isValid() || url.scheme().compare("https", Qt::CaseInsensitive) != 0 || url.host().isEmpty()) {
            if (method == "shell.openExternal")
                return sendRpcResult(id, false, {}, tr("仅允许打开 HTTPS 链接。"));
            url = UpdateChecker::releasesUrl(UpdateChecker::preferredSource(settings_.updateSource));
        }
        const bool opened = QDesktopServices::openUrl(url);
        return sendRpcResult(id, opened, QJsonObject{{"opened", opened}},
                             opened ? QString() : tr("无法打开浏览器，请访问：%1").arg(url.toString()));
    }

    // A new client can reuse the same workspace with a different output path.
    if ((method == "agent.complete" || method == "agent.cancel") && params.contains("agentGeneration") &&
        params.value("agentGeneration").toInt(-1) != agentGeneration_)
        return sendRpcResult(id, false, {}, tr("当前没有等待返回的 AI 会话。"));

    if (method == "agent.complete") return handleAgentComplete(id, params);

    if (method == "agent.cancel") {
        const bool wasActive = agentSession_;
        setAgentSession(false, {}, {}, "cancelled");
        if (wasActive)
            emit agentSessionCancelled();
        sendRpcResult(id, true, QJsonObject{{"cancelled", true}});
        return;
    }

    if (!settings_.aiAnalysisEnabled && method.startsWith("ai.") && method != "ai.cancel") {
        sendRpcResult(id, false, {}, tr("请先在设置的实验室中开启 AI 解析。"));
        return;
    }

    if (method == "ai.getState") {
        sendRpcResult(id, true, buildAiStateJson());
        preloadAiCredentials();
        return;
    }

    if (method == "ai.saveProviders") return handleAiSaveProviders(id, params);
    if (method == "ai.testConnection") return handleAiTestConnection(id, params);
    if (method == "ai.analyze") return handleAiAnalyze(id, params);

    if (method == "ai.cancel") {
        const bool matches = pendingAi_ && (!params.contains("runId") ||
            (pendingAi_->kind == AiRequest::Analysis && pendingAi_->runId == params.value("runId")));
        if (matches) aiClient_->cancel();
        sendRpcResult(id, true, QJsonObject{{"cancelled", matches}});
        return;
    }

    sendRpcResult(id, false, {}, QString("Unsupported RPC method: %1").arg(method));
}

QJsonObject B2Window::pasteImages(bool embed) {
    const auto *mime = QGuiApplication::clipboard()->mimeData();
    QVector<B2Page> additions;
    QJsonArray images;
    auto size = (embed || workspace_.video) ? ImageSetSize{} : imageSetSize();
    qint64 encodedBytes = 0;
    const auto append = [&](Document doc) {
        size.add(doc);
        if (!embed) {
            additions.append(capturedPage(std::move(doc)));
            return;
        }
        if (images.size() >= MaxEmbeddedImages)
            throw std::runtime_error(QCoreApplication::translate("h2d", "嵌入图片的格式、位置或大小无效。").toStdString());
        // Reject an oversized batch before materializing all its base64 strings.
        const auto prefix = QStringLiteral("data:image/png;base64,");
        encodedBytes += prefix.size() + ((doc.png.size() + 2) / 3) * 4;
        validateProjectStorageSize(encodedBytes);
        images.append(QJsonObject{{"name", doc.capture.value("fileName").toString("Clipboard.png")},
                                  {"dataUrl", prefix + QString::fromLatin1(doc.png.toBase64())}});
    };
    std::exception_ptr failure;
    if (mime) {
        const auto image = readMimeImage(*mime, failure);
        if (!image.isNull()) {
            append(fromImage(image, "clipboard", QStringLiteral("Clipboard")));
        } else {
            for (const auto &path : mimeImagePaths(*mime)) {
                Document doc;
                try {
                    doc = loadDocument(path);
                } catch (const std::exception &) {
                    retainImageFailure(failure, std::current_exception());
                    continue;
                }
                doc.title = QFileInfo(doc.title).completeBaseName();
                append(std::move(doc));
            }
        }
    }
    const bool pasted = !additions.isEmpty() || !images.isEmpty();
    if (!pasted && failure) std::rethrow_exception(failure);
    QJsonObject result{{"pasted", pasted}};
    if (embed) result.insert("images", images);
    else appendPages(std::move(additions));
    return result;
}

void B2Window::handlePageCommand(const QJsonValue &id, const QString &method, const QJsonObject &params) {
    requireCurrentSnapshot(params);
    const QString pageId = params.value("pageId").toString();
    auto &pages = workspace_.pages;
    const auto page = std::find_if(pages.cbegin(), pages.cend(),
                                   [&pageId](const B2Page &p) { return p.id == pageId; });
    if (page == pages.cend())
        return sendRpcResult(id, false, {}, QStringLiteral("Page not found"));
    const auto index = page - pages.cbegin();
    if (method == "page.select") {
        const auto previous = workspace_.activePageId;
        workspace_.activePageId = pageId;
        if (workspace_.video) {
            if (videoPlayer_) videoPlayer_->reviewAt(page->timestampUs);
            ++videoEpoch_;
            workspace_.video->positionMs = page->timestampUs / 1000;
            transientFrame_.clear();
            if (previous != pageId && params.value("discardPreviewId").toString() == previous) {
                pages.removeIf([&](const B2Page &frame) { return frame.id == previous; });
                server_.removeImage(previous);
                workspaceSnapshot_ = {};
                pushWorkspaceState();
            } else pushTransportState();
        }
        return sendRpcResult(id, true);
    }
    if (workspace_.video)
        return sendRpcResult(id, false, {}, tr("视频画面由时间轴管理。"));
    if (method == "page.favorite") {
        const auto favorite = params.value("favorite");
        if (!favorite.isBool())
            return sendRpcResult(id, false, {}, QStringLiteral("Favorite must be a boolean"));
        const bool changed = page->document.favorite != favorite.toBool();
        if (changed) {
            pages[index].document.favorite = favorite.toBool();
            markWorkspaceDirty();
            pushEvent("page.favoriteUpdated", {{"generation", workspaceGeneration_},
                                               {"pageId", pageId}, {"favorite", favorite}});
        }
        return sendRpcResult(id, true, QJsonObject{{"pageId", pageId}, {"favorite", favorite}, {"changed", changed}});
    }

    QJsonValue result;
    if (method == "page.reorder" || method == "page.move") {
        int target = params.value("targetIndex").toInt(-1);
        if (method == "page.move") {
            const int offset = params.value("offset").toInt();
            if (offset != -1 && offset != 1) return sendRpcResult(id, true);
            target = int(index) + offset;
        } else if (target < 0) {
            return sendRpcResult(id, false, {}, QStringLiteral("targetIndex is required"));
        }
        target = std::clamp(target, 0, int(pages.size()) - 1);
        if (method == "page.reorder") result = QJsonObject{{"pageId", pageId}, {"targetIndex", target}};
        if (target == index) return sendRpcResult(id, true, result);
        pages.move(index, target);
    } else if (method == "page.rename") {
        const auto name = params.value("name").toString().trimmed();
        if (name.isEmpty() || name.size() > 200 || name == page->name)
            return sendRpcResult(id, true);
        pages[index].name = name;
        pages[index].document.title = name;
    } else if (method == "page.remove") {
        pages.removeAt(index);
        server_.removeImage(pageId);
        if (pages.isEmpty()) {
            resetWorkspace();
            emit workspaceChanged();
            pushWorkspaceState();
            return sendRpcResult(id, true);
        }
        if (workspace_.activePageId == pageId)
            workspace_.activePageId = pages.at(std::min(index, pages.size() - 1)).id;
    }
    markWorkspaceDirty();
    pushWorkspaceState();
    sendRpcResult(id, true, result);
}

void B2Window::handleDropFilePaths(const QJsonObject &message, const QStringList &paths) {
    if (message.value("method") == "image.resolveDropPaths") {
        QJsonArray result;
        for (const auto &path : paths) result.append(path.size() <= 4096 ? path : QString{});
        sendRpcResult(message.value("id"), true, QJsonObject{{"paths", result}});
        return;
    }
    if (message.contains("generation") && message.value("generation").toInt(-1) != workspaceGeneration_) return;
    for (const auto &path : paths) {
        try {
            if (openVideoByPath(path)) return;
        } catch (const std::exception &error) {
            return videoError(QString::fromUtf8(error.what()));
        }
    }
    if (paths.size() == 1) {
        const auto &path = paths.first();
        if (path.endsWith(".edithere", Qt::CaseInsensitive) || path.endsWith(".json", Qt::CaseInsensitive)) {
            try { openMediaPath(path); }
            catch (const std::exception &error) {
                QMessageBox::warning(this, tr("无法读取图片或项目文件"), QString::fromUtf8(error.what()));
            }
        }
    }
}

void B2Window::handleOpenFilesDialog(const QJsonValue &rpcId) {
    const int generation = workspaceGeneration_;
    const QStringList files = QFileDialog::getOpenFileNames(
        this, QCoreApplication::translate("h2d::Editor", "打开图片、视频或项目"), QString(),
        QCoreApplication::translate("h2d::Editor", "图片、视频或项目 (*.png *.jpg *.jpeg *.webp *.bmp *.mp4 *.mov *.mkv *.webm *.avi *.m4v *.json *.edithere);;所有文件 (*)"));
    if (files.isEmpty() || generation != workspaceGeneration_) {
        sendRpcResult(rpcId, true, QJsonObject{{"cancelled", true}});
        return;
    }

    try {
        const auto video = std::find_if(files.cbegin(), files.cend(), [](const QString &path) {
            return isVideoFile(path) || isVideoProjectFile(path);
        });
        if (video != files.cend()) {
            if (files.size() != 1) {
                sendRpcResult(rpcId, false, {}, tr("无法读取图片或项目文件"));
                return;
            }
            const bool opened = openVideoByPath(*video);
            sendRpcResult(rpcId, true, QJsonObject{{"cancelled", !opened}});
            return;
        }
        if (files.size() == 1 && (isImageSetFile(files.first()) || files.first().endsWith(".edithere", Qt::CaseInsensitive))) {
            if (!openMediaPath(files.first())) {
                sendRpcResult(rpcId, true, QJsonObject{{"cancelled", true}});
                return;
            }
        } else {
            QVector<B2Page> addedPages;
            addedPages.reserve(std::min<qsizetype>(files.size(), MaxImageSetPages));
            auto size = workspace_.video ? ImageSetSize{} : imageSetSize();
            for (const QString &file : files) {
                Document doc = loadDocument(file);
                if (doc.image.isNull()) continue;
                if (doc.png.isEmpty()) doc.png = encodePng(doc.image);
                size.add(doc);

                addedPages.append(filePage(std::move(doc), QFileInfo(file)));
            }

            appendPages(std::move(addedPages), true);
        }
        // The session event already carried the pages, including any embedded images.
        sendRpcResult(rpcId, true, QJsonObject{{"opened", workspace_.pages.size()}, {"activePageId", workspace_.activePageId}});
    } catch (const std::exception &e) {
        sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
    }
}

void B2Window::requireManualSaveTarget(const QString &dest, int generation) const {
    if (generation != workspaceGeneration_)
        throw std::runtime_error(tr("工作台已切换，请重新保存。").toStdString());
    if (!agentSession_ || agentOutput_.isEmpty()) return;
    QStringList pageIds;
    if (hasImageSet())
        for (const auto &page : workspace_.pages) pageIds.append(page.id);
    requireUnreservedSavePath(dest, agentOutput_, agentExportOptions_, pageIds);
}

void B2Window::handleSaveTextDialog(const QJsonValue &rpcId, const QJsonObject &params) {
    const int generation = workspaceGeneration_;
    try {
        requireCurrentSnapshot(params);
        const auto payload = params.value("payload");
        const bool feedback = payload.isObject();
        const QString suggested = params.value("defaultName").toString(
            feedback ? "feedback.json" : "edithere-output.txt");
        FeedbackBundle bundle;
        if (feedback) {
            auto options = manualExportOptions(settings_.imageExportMode);
            options.imageFile = "feedback-" + uniqueId() + ".png";
            bundle = buildBundleFromPayload(payload.toObject(), options).bundle;
        } else {
            bundle.json = params.value("text").toString().toUtf8();
        }

        const QString dest = QFileDialog::getSaveFileName(
            this, feedback ? tr("导出反馈 JSON") : tr("导出文本文件"), suggested,
            feedback ? tr("JSON 文件 (*.json)") :
                suggested.endsWith(".json", Qt::CaseInsensitive)
                    ? tr("JSON 文件 (*.json);;全部文件 (*.*)") : tr("全部文件 (*.*)"), nullptr,
            bundle.files.isEmpty() ? QFileDialog::Options() : QFileDialog::DontConfirmOverwrite);
        if (dest.isEmpty()) {
            sendRpcResult(rpcId, true, QJsonObject{{"saved", false}});
            return;
        }
        requireManualSaveTarget(dest, generation);
        if (bundle.files.isEmpty())
            saveBytes(dest, bundle.json);
        else
            writeNewFeedbackBundle(dest, bundle);
        sendRpcResult(rpcId, true, QJsonObject{{"saved", true}, {"path", dest}});
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e);
    }
}

void B2Window::handleOcrRect(const QJsonValue &rpcId, const QJsonObject &params) {
    if (!settings_.regionOcrEnabled || !OcrEngine::supported()) {
        sendRpcResult(rpcId, true, QJsonObject{{"ok", false}, {"text", ""}});
        return;
    }
    const QString pageId = params.value("pageId").toString();
    const QJsonObject r = params.value("rect").toObject();
    const B2Page *targetPage = nullptr;
    for (const auto &p : workspace_.pages) {
        if (p.id == pageId) {
            targetPage = &p;
            break;
        }
    }
    if (!targetPage || targetPage->document.image.isNull()) {
        sendRpcResult(rpcId, true, QJsonObject{{"ok", false}, {"text", ""}});
        return;
    }

    const QRect rect = QRect(
        QPoint(r.value("x1").toInt(), r.value("y1").toInt()),
        QPoint(r.value("x2").toInt() - 1, r.value("y2").toInt() - 1)).normalized()
        .intersected(QRect(QPoint(0, 0), targetPage->document.image.size()));
    if (rect.width() < 4 || rect.height() < 4) {
        sendRpcResult(rpcId, true, QJsonObject{{"ok", false}, {"text", ""}});
        return;
    }

    QImage crop = targetPage->document.image.copy(rect);
    const QJsonArray mosaics = params.value("mosaics").toArray();
    if (!mosaics.isEmpty()) {
        QPainter maskPainter(&crop);
        maskPainter.setPen(Qt::NoPen);
        maskPainter.setBrush(QColor(18, 20, 26));
        for (const auto &mv : mosaics) {
            const QJsonObject mo = mv.toObject();
            const QRect mr = QRect(
                QPoint(mo.value("x1").toInt(), mo.value("y1").toInt()),
                QPoint(mo.value("x2").toInt() - 1, mo.value("y2").toInt() - 1)).normalized();
            const QRect overlap = mr.intersected(rect);
            if (!overlap.isEmpty()) {
                maskPainter.drawRect(overlap.translated(-rect.topLeft()));
            }
        }
    }
    if (ocr_->busy()) ocr_->cancel();
    ocr_->recognize(crop, settings_.ocrLanguage, [this, rpcId](OcrResult result) {
        sendRpcResult(rpcId, true, QJsonObject{
            {"ok", result.ok},
            {"text", result.text().trimmed()},
            {"language", result.engineLanguage},
        });
    });
}

void B2Window::requireCurrentSnapshot(const QJsonObject &payload) const {
    if (payload.value("changedSinceSnapshot").toBool() ||
        (payload.contains("generation") && payload.value("generation").toInt(-1) != workspaceGeneration_))
        throw std::runtime_error(tr("生成反馈时工作台内容发生了变化，请重新提交。").toStdString());
}

B2Window::WorkspaceFeedback B2Window::buildBundleFromPayload(
    const QJsonObject &payload, const FeedbackExportOptions &requested) const {
    requireCurrentSnapshot(payload);
    const auto options = applyExportPreferences(requested, settings_);
    if (workspace_.pages.isEmpty())
        throw std::runtime_error(tr("当前没有可导出的桌面截图页面。").toStdString());
    const auto snapshot = workspace_.snapshot(payload, SnapshotPurpose::Feedback);
    if (const auto *doc = std::get_if<Document>(&snapshot))
        return {buildFeedbackBundle(*doc, options), FeedbackSchemaVersion};
    if (const auto *video = std::get_if<VideoProject>(&snapshot))
        return {buildVideoFeedbackBundle(*video, options), QStringLiteral("video-feedback-1")};
    const auto &set = std::get<ImageSet>(snapshot);
    return {buildImageSetFeedbackBundle(set, options), ImageSetFeedbackVersion};
}

void B2Window::handleUpdatePageImage(const QJsonValue &rpcId, const QJsonObject &params) {
    if (workspace_.video) return sendRpcResult(rpcId, false, {}, tr("视频画面必须保持原始尺寸。"));
    const QString pageId = params.value("pageId").toString();
    try {
        requireCurrentSnapshot(params);
        for (auto &page : workspace_.pages) {
            if (page.id != pageId) continue;
            const auto rendered = renderedPng(params.value("pngBase64"));
            if (rendered.image.isNull()) {
                sendRpcResult(rpcId, false, {}, tr("无效的图像数据。"));
                return;
            }
            // Crop replaces the entire surface. Undo and redo supply the
            // matching layout and layers. Validate the whole set before commit.
            auto replacement = page;
            replacement.document.image = rendered.image;
            replacement.document.png = rendered.bytes;
            replacement.document.embeddedImages.clear();
            // A crop intentionally flattens the layers. Undo supplies a complete snapshot.
            const auto edits = params.contains("layoutPage") ? params.value("layoutPage").toObject()
                : QJsonObject{{"annotations", QJsonArray{}}};
            auto doc = replacement.withEdits(edits);
            ImageSetSize size;
            for (const auto &item : std::as_const(workspace_.pages))
                size.add(item.id == pageId ? doc : item.document);
            doc.candidates = detectBlocks(doc.image);
            doc.blocksDetected = true;
            page.mediaUrl = server_.registerImage(page.id, doc.image, doc.png);
            page.document = std::move(doc);
            markWorkspaceDirty();
            sendRpcResult(rpcId, true, QJsonObject{
                {"ok", true}, {"mediaUrl", page.mediaUrl},
                {"width", rendered.image.width()}, {"height", rendered.image.height()},
                {"blocks", page.blocks()},
            });
            return;
        }
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e);
        return;
    }
    sendRpcResult(rpcId, false, {}, tr("未找到对应页面。"));
}

void B2Window::handleCopyImage(const QJsonValue &rpcId, const QJsonObject &params) {
    requireCurrentSnapshot(params);
    QByteArray bytes;
    QImage img;
    if (params.value("page").isObject()) {
        const auto jsPage = params.value("page").toObject();
        const auto pageId = jsPage.value("id").toString();
        const auto page = std::find_if(workspace_.pages.cbegin(), workspace_.pages.cend(), [&pageId](const B2Page &candidate) {
            return candidate.id == pageId;
        });
        if (page == workspace_.pages.cend()) {
            sendRpcResult(rpcId, false, {}, tr("未找到对应页面。"));
            return;
        }
        try {
            img = previewImage(page->withEdits(jsPage));
            bytes = encodePng(img);
        } catch (const std::exception &e) {
            sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
            return;
        }
    } else {
        const auto rendered = renderedPng(params.value("pngBase64"));
        img = rendered.image;
        bytes = rendered.bytes;
        if (img.isNull()) {
            sendRpcResult(rpcId, false, {}, tr("图像编码失败。"));
            return;
        }
    }
    auto *mime = new QMimeData;
    mime->setImageData(img);
    mime->setData("image/png", bytes);
    QGuiApplication::clipboard()->setMimeData(mime);
    sendRpcResult(rpcId, true, QJsonObject{{"copied", true}});
}

void B2Window::handleSaveImageDialog(const QJsonValue &rpcId, const QJsonObject &params) {
    requireCurrentSnapshot(params);
    const int generation = workspaceGeneration_;
    const QString suggested = params.value("defaultName").toString("edithere-annotated.png");
    const auto bytes = renderedPng(params.value("pngBase64")).bytes;
    if (bytes.isEmpty()) {
        sendRpcResult(rpcId, false, {}, tr("没有可保存的图片内容。"));
        return;
    }
    const QString dest = QFileDialog::getSaveFileName(
        this, tr("保存批注图片"), suggested, tr("PNG 图片 (*.png);;所有文件 (*.*)"));
    if (dest.isEmpty()) {
        sendRpcResult(rpcId, true, QJsonObject{{"saved", false}});
        return;
    }
    try {
        requireManualSaveTarget(dest, generation);
        saveBytes(dest, bytes);
        sendRpcResult(rpcId, true, QJsonObject{{"saved", true}, {"path", dest}});
    } catch (const std::exception &e) {
        sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
    }
}

QString B2Window::saveProject(const QJsonObject &payload, const QString &suggested) {
    if (savingProject_)
        return {};
    if (workspace_.pages.isEmpty())
        throw std::runtime_error(tr("请先截图或打开图片后再保存项目。").toStdString());
    const int generation = payload.value("generation").toInt(-1);
    if (generation != workspaceGeneration_)
        throw std::runtime_error(tr("工作台已切换，请重新保存。").toStdString());

    const auto snapshot = workspace_.snapshot(payload, SnapshotPurpose::Project);
    const auto *doc = std::get_if<Document>(&snapshot);
    const auto *video = std::get_if<VideoProject>(&snapshot);
    const auto bytes = video ? serializeVideoProject(*video) :
                       doc ? serializeDocument(*doc, true) : serializeImageSet(std::get<ImageSet>(snapshot));

    const QScopedValueRollback saving(savingProject_, true);
    changedWhileSaving_ = payload.value("changedSinceSnapshot").toBool();
    if (changedWhileSaving_)
        markWorkspaceDirty();
    const QString dest = QFileDialog::getSaveFileName(
        this, tr("保存 EditHere 项目"), suggested,
        tr("EditHere 项目 (*.edithere);;JSON 文件 (*.json);;所有文件 (*.*)"));
    if (dest.isEmpty()) {
        if (!changedWhileSaving_ && generation == workspaceGeneration_)
            workspaceSnapshot_ = payload;
        return {};
    }
    requireManualSaveTarget(dest, generation);
    saveBytes(dest, bytes);
    workspaceSnapshot_ = {};
    if (!changedWhileSaving_)
        dirty_ = false;
    return dest;
}

void B2Window::handleSaveProjectDialog(const QJsonValue &rpcId, const QJsonObject &params) {
    if (checkingReplacement_) {
        sendRpcResult(rpcId, false, {}, tr("正在处理当前项目的保存确认，请稍候。"));
        return;
    }
    try {
        const QString dest = saveProject(params.value("payload").toObject(),
                                         params.value("defaultName").toString("edithere-project.edithere"));
        sendRpcResult(rpcId, true, QJsonObject{{"saved", !dest.isEmpty()}, {"path", dest}});
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e);
    }
}

void B2Window::handleCopyFeedbackBundle(const QJsonValue &rpcId, const QJsonObject &params) {
    try {
        const QJsonObject payload = params.value("payload").toObject();
        const auto result = buildBundleFromPayload(payload, manualExportOptions(ImageExportMode::File));
        const auto &bundle = result.bundle;
        const auto urls = writeClipboardFeedback(bundle, settings_.feedbackDir, ClipboardNaming::Fixed);
        auto *mime = new QMimeData();
        mime->setUrls(urls);
        QGuiApplication::clipboard()->setMimeData(mime);
        sendRpcResult(rpcId, true, QJsonObject{{"copied", true}, {"files", int(urls.size())}, {"annotations", result.bundle.annotationCount}});
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e);
    }
}

void B2Window::handleAgentComplete(const QJsonValue &rpcId, const QJsonObject &params) {
    if (!agentSession_ || agentOutput_.isEmpty()) {
        setAgentSession(false, {}, {}, "inactive");
        sendRpcResult(rpcId, false, {}, tr("当前没有等待返回的 AI 会话。"));
        return;
    }

    const QJsonObject payload = params.value("payload").toObject();

    try {
        const auto [bundle, schemaVersion] = buildBundleFromPayload(payload, agentExportOptions_);
        const int totalAnnotations = bundle.annotationCount;

        const QString completedOutput = agentOutput_;
        writeNewFeedbackBundle(completedOutput, bundle);
        dirty_ = false;
        trackWorkspaceChanges();
        setAgentSession(false, {}, {}, "completed");

        diagnostics::write(diagnostics::Level::Info, "b2.agent_feedback_written",
                           "B2 desktop feedback committed",
                           {{"annotations", totalAnnotations}, {"schema", schemaVersion}});
        emit agentSessionCompleted(completedOutput, totalAnnotations, schemaVersion,
                                   bundle.imageFile, bundle.previewFile);
        sendRpcResult(rpcId, true, QJsonObject{
            {"output", completedOutput},
            {"annotations", totalAnnotations},
            {"schemaVersion", schemaVersion},
        });
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e, true);
    }
}

void B2Window::handleAiSaveProviders(const QJsonValue &rpcId, const QJsonObject &params) {
    auto next = settings_;
    const auto defaultId = params.value("defaultProviderId").toString().trimmed();
    if (!defaultId.isEmpty()) next.aiProviderId = sanitizeProviderId(defaultId);
    if (params.contains("systemPrompt")) next.aiSystemPrompt = params.value("systemPrompt").toString();

    QMap<QString, QString> changes;
    if (params.value("providers").isArray()) {
        next.aiProviders.clear();
        for (const auto &value : params.value("providers").toArray()) {
            const auto obj = value.toObject();
            const auto rawId = obj.value("id").toString().trimmed();
            if (rawId.isEmpty()) continue;
            const auto id = sanitizeProviderId(rawId);
            next.aiProviders.insert(id, connectionFromJson(obj, id));
            if (obj.value("keyEdited").toBool()) changes.insert(id, obj.value("key").toString().trimmed());
        }
    }

    QString error;
    if (!saveSettings(next, &error, settingsFile_)) {
        sendRpcResult(rpcId, false, {}, error);
        return;
    }
    settings_ = std::move(next);
    emit preferencesUpdated(settings_);
    saveAiCredentials(rpcId, std::move(changes));
}

void B2Window::saveAiCredentials(const QJsonValue &rpcId, QMap<QString, QString> changes) {
    if (changes.isEmpty()) {
        sendRpcResult(rpcId, true, buildAiStateJson());
        return;
    }
    // Only acknowledge the save after the keyring job finishes. Keep its
    // failures separate from background reads for other providers.
    const auto id = changes.firstKey();
    const auto key = changes.take(id);
    auto *writer = new AiCredentials(this);
    const auto saved = [this, writer, rpcId, key, changes = std::move(changes)](const QString &id) {
        writer->deleteLater();
        if (settings_.aiAnalysisEnabled) apiKeys_.insert(id, key);
        saveAiCredentials(rpcId, changes);
    };
    connect(writer, &AiCredentials::saved, this, saved);
    connect(writer, &AiCredentials::removed, this, saved);
    connect(writer, &AiCredentials::failed, this, [this, writer, rpcId](const QString &message) {
        writer->deleteLater();
        sendRpcResult(rpcId, false, {}, message);
    });
    if (key.isEmpty()) writer->remove(id);
    else writer->save(id, key);
}

void B2Window::handleAiTestConnection(const QJsonValue &rpcId, const QJsonObject &params) {
    const QString providerId = sanitizeProviderId(params.value("id").toString(settings_.aiProviderId));
    AiConnectionSettings conn = connectionFromJson(params, providerId);
    const QString validation = validateAiConnection(conn, false);
    if (!validation.isEmpty()) {
        sendRpcResult(rpcId, false, {}, validation);
        return;
    }
    QString key = params.value("key").toString().trimmed();
    if (key.isEmpty() || key.contains(QStringLiteral("••••"))) {
        key = apiKeys_.value(providerId);
    }
    if (key.isEmpty()) {
        sendRpcResult(rpcId, false, {}, tr("请先填写或保存有效的 API Key。"));
        return;
    }
    if (pendingAi_ || aiClient_->isRunning()) {
        sendRpcResult(rpcId, false, {}, tr("当前已有 AI 请求正在运行，请等待完成或先取消。"));
        return;
    }
    pendingAi_ = AiRequest{rpcId, AiRequest::ConnectionTest, {}};
    aiClient_->testConnection(conn, key);
}

void B2Window::handleAiAnalyze(const QJsonValue &rpcId, const QJsonObject &params) {
    if (workspace_.pages.isEmpty()) {
        sendRpcResult(rpcId, false, {}, tr("当前为示例模式，请先「屏幕截图」或导入本地图片后再执行真实 AI 解析。"));
        return;
    }
    const QString providerId = sanitizeProviderId(params.value("providerId").toString(settings_.aiProviderId));
    AiConnectionSettings conn = settings_.aiProviders.value(providerId, defaultAiConnection(providerId));
    if (params.contains("provider") && params.value("provider").isObject()) {
        conn = connectionFromJson(params.value("provider").toObject(), providerId);
    }
    if (params.value("extraInstructions").isString())
        conn.extraInstructions = params.value("extraInstructions").toString().left(10000);
    const QString validation = validateAiConnection(conn, true);
    if (!validation.isEmpty()) {
        sendRpcResult(rpcId, false, {}, validation);
        return;
    }
    const QString key = apiKeys_.value(providerId);
    if (key.isEmpty()) {
        sendRpcResult(rpcId, false, {}, tr("尚未配置「%1」的 API Key，请前往 设置 → 实验室 填写并保存。").arg(providerId));
        return;
    }
    if (pendingAi_ || aiClient_->isRunning()) {
        sendRpcResult(rpcId, false, {}, tr("已有 AI 解析请求正在运行，请先等待或取消。"));
        return;
    }

    try {
        const QJsonObject payload = params.value("payload").toObject();
        requireCurrentSnapshot(payload);
        const auto options = applyExportPreferences(manualExportOptions(ImageExportMode::None), settings_);

        const auto snapshot = workspace_.snapshot(payload, SnapshotPurpose::Feedback);
        const auto input = std::visit([&options](const auto &project) {
            return aiFeedbackSnapshot(project, options);
        }, snapshot);

        pendingAi_ = AiRequest{rpcId, AiRequest::Analysis, params.value("runId")};
        aiClient_->generate(conn, key, input, settings_.aiSystemPrompt);
    } catch (const std::exception &e) {
        pendingAi_.reset();
        sendRpcFailure(rpcId, e);
    }
}

void B2Window::handleSaveSettings(const QJsonValue &rpcId, const QJsonValue &patch) {
    const auto invalid = [&](const QString &field) {
        sendRpcResult(rpcId, false, {}, QCoreApplication::translate("h2d::Controller", "设置未能保存：") + field,
                      "invalid_settings");
    };
    if (!patch.isObject()) return invalid("params");
    const auto params = patch.toObject();
    AppSettings next = settings_;
    for (const auto &field : booleanPreferences) {
        const auto value = params.value(field.name);
        if (value.isUndefined()) continue;
        if (!value.isBool()) return invalid(field.name);
        next.*field.member = value.toBool();
    }
    if (params.contains("theme")) {
        const auto theme = params.value("theme").toString();
        if (theme == "dark") next.theme = ThemeMode::Dark;
        else if (theme == "light") next.theme = ThemeMode::Light;
        else if (theme == "system") next.theme = ThemeMode::System;
        else return invalid("theme");
    }
    if (params.contains("language")) {
        const auto language = stringToLanguageMode(params.value("language").toString());
        if (!language) return invalid("language");
        next.language = *language;
    }
    if (params.contains("ocrLanguage")) {
        const auto language = stringToLanguageMode(params.value("ocrLanguage").toString());
        if (!language || *language == LanguageMode::TraditionalChinese) return invalid("ocrLanguage");
        next.ocrLanguage = static_cast<OcrLanguageMode>(*language);
    }
    if (params.contains("defaultTool"))
        next.defaultTool = params.value("defaultTool").toInt(-1);
    if (params.contains("traySingleClick"))
        next.traySingleClick = params.value("traySingleClick").toString();
    if (params.contains("trayDoubleClick"))
        next.trayDoubleClick = params.value("trayDoubleClick").toString();
    if (params.contains("exportMode")) {
        const auto mode = params.value("exportMode").toString();
        if (mode == "embedded") next.imageExportMode = ImageExportMode::Embedded;
        else if (mode == "none") next.imageExportMode = ImageExportMode::None;
        else if (mode == "file") next.imageExportMode = ImageExportMode::File;
        else return invalid("exportMode");
    }
    if (params.contains("workspaceExportAction")) {
        const auto action = params.value("workspaceExportAction").toString();
        if (action != "annotated" && action != "original" && action != "text" && action != "project")
            return invalid("workspaceExportAction");
        next.workspaceExportAction = action;
    }
    if (params.contains("captureShadow")) {
        const auto value = params.value("captureShadow");
        if (!value.isBool()) return invalid("captureShadow");
        next.captureStyle.shadow = value.toBool();
    }
    if (params.contains("captureCornerRadius")) {
        const int radius = params.value("captureCornerRadius").toInt(-1);
        if (radius < 0 || radius > 100) return invalid("captureCornerRadius");
        next.captureStyle.cornerRadius = radius;
    }
    if (params.contains("feedbackDir")) {
        const auto value = params.value("feedbackDir");
        if (!value.isString()) return invalid("feedbackDir");
        next.feedbackDir = value.toString().trimmed();
    }
    if (params.contains("scrollAxis")) {
        const auto axis = params.value("scrollAxis").toString();
        if (axis == "horizontal") next.scrollAxis = Qt::Horizontal;
        else if (axis == "vertical") next.scrollAxis = Qt::Vertical;
        else return invalid("scrollAxis");
    }
    if (params.contains("updateSource"))
        next.updateSource = params.value("updateSource").toString();
    if (params.contains("shortcuts")) {
        if (!params.value("shortcuts").isObject()) return invalid("shortcuts");
        const auto map = params.value("shortcuts").toObject();
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            if (!next.shortcuts.contains(it.key()) || !it.value().isString()) return invalid("shortcuts");
            const auto raw = it.value().toString().trimmed();
            const auto sequence = QKeySequence::fromString(raw, QKeySequence::PortableText);
            if (!raw.isEmpty() && sequence.isEmpty()) {
                sendRpcResult(rpcId, false, {}, tr("快捷键格式无效：%1").arg(raw));
                return;
            }
            next.shortcuts[it.key()] = sequence;
        }
    }
    commitSettings(rpcId, next);
}

void B2Window::commitSettings(const QJsonValue &rpcId, const AppSettings &next) {
    const bool languageChanged = settings_.language != next.language;
    QString error;
    if (settingsApplyHandler_) {
        error = validateSettings(next);
        if (error.isEmpty()) error = settingsApplyHandler_(next);
    } else if (!saveSettings(next, &error, settingsFile_)) {
        sendRpcResult(rpcId, false, {}, error);
        return;
    }
    if (!error.isEmpty()) {
        sendRpcResult(rpcId, false, {}, error);
        return;
    }
    applyPreferences(next);
    if (!settingsApplyHandler_)
        emit preferencesUpdated(settings_);
    auto preferences = buildPreferencesJson();
    if (languageChanged)
        preferences.insert("doctor", buildDoctorSnapshotJson());
    sendRpcResult(rpcId, true, preferences);
}

void B2Window::handleDiagnosticsExport(const QJsonValue &rpcId) {
    const auto filename = QStringLiteral("EditHere-diagnostics-%1.txt")
                              .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
    QString dest = QFileDialog::getSaveFileName(
        this, tr("导出诊断日志"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(filename),
        tr("文本文件 (*.txt);;所有文件 (*.*)"));
    if (dest.isEmpty()) {
        sendRpcResult(rpcId, true, QJsonObject{{"saved", false}});
        return;
    }
    if (QFileInfo(dest).suffix().isEmpty())
        dest += QStringLiteral(".txt");
    try {
        requireManualSaveTarget(dest, workspaceGeneration_);
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e);
        return;
    }
    const QString error = diagnostics::exportReport(dest);
    if (!error.isEmpty()) {
        diagnostics::write(diagnostics::Level::Error, "diagnostics.export", error);
        sendRpcResult(rpcId, false, {}, tr("日志导出失败：%1").arg(error));
        return;
    }
    sendRpcResult(rpcId, true, QJsonObject{{"saved", true}, {"path", QDir::toNativeSeparators(dest)}});
}

void B2Window::handleDiagnosticsOpenFolder(const QJsonValue &rpcId) {
    const QString folder = diagnostics::directory();
    if (folder.isEmpty()) {
        sendRpcResult(rpcId, false, {}, tr("日志目录尚未初始化。"));
        return;
    }
    QDir().mkpath(folder);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        diagnostics::write(diagnostics::Level::Warning, "diagnostics.open_folder", "Unable to open log folder");
        sendRpcResult(rpcId, false, {}, tr("无法打开日志目录：%1").arg(QDir::toNativeSeparators(folder)));
        return;
    }
    sendRpcResult(rpcId, true, QJsonObject{{"opened", true}, {"path", QDir::toNativeSeparators(folder)}});
}

void B2Window::handleUpdatesCheck(const QJsonValue &rpcId, bool autoOnce) {
    if (!updater_) {
        sendRpcResult(rpcId, false, {}, tr("更新检查器尚未初始化。"));
        return;
    }
    if (updater_->busy() || updater_->downloading()) {
        sendRpcResult(rpcId, false, {}, tr("更新操作正在进行，请稍候…"));
        return;
    }
    pendingUpdateCheckId_ = rpcId;
    updater_->setSourcePreference(settings_.updateSource);
    if (autoOnce && updateResult_ && updateResult_->rateLimited) updater_->checkOtherSourcesOnce();
    else updater_->check();
}

void B2Window::handleSkillsSync(const QJsonValue &rpcId, const QJsonObject &params) {
    QStringList hostIds;
    for (const auto &v : params.value("hostIds").toArray()) {
        const QString id = v.toString().trimmed();
        if (!id.isEmpty()) hostIds.append(id);
    }
    const QString mode = params.value("mode").toString();
    const bool onlyUpdateInstalled = params.contains("onlyUpdateInstalled")
        ? params.value("onlyUpdateInstalled").toBool()
        : (mode != "install");
    const bool force = params.value("force").toBool(false);
    const QString appDir = QCoreApplication::applicationDirPath();

    struct SyncOutcome {
        QVector<SkillSyncActionResult> results;
        SkillSyncSnapshot snapshot;
    };
    auto *watcher = new QFutureWatcher<SyncOutcome>(this);
    connect(watcher, &QFutureWatcher<SyncOutcome>::finished, this, [this, watcher, rpcId]() {
        const SyncOutcome out = watcher->result();
        watcher->deleteLater();
        const QJsonObject snapshotJson = skillSyncSnapshotToJson(out.snapshot);
        if (jsReady_) {
            pushEvent("skills.state", snapshotJson);
        }
        sendRpcResult(rpcId, true, QJsonObject{
            {"results", skillSyncResultsToJson(out.results)},
            {"skills", snapshotJson},
        });
    });
    watcher->setFuture(QtConcurrent::run([hostIds, onlyUpdateInstalled, force, appDir]() {
        SyncOutcome out;
        out.results = syncHostSkills(hostIds, onlyUpdateInstalled, force, {}, {}, appDir);
        out.snapshot = inspectHostSkills({}, {}, appDir);
        return out;
    }));
}

} // namespace h2d
