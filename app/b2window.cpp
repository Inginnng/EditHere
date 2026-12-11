#include "b2window.h"
#include "agentprotocol.h"
#include "aifeedbacksnapshot.h"
#include "autostart.h"
#include "detector.h"
#include "diagnostics.h"
#include "i18n.h"
#include "skillsync.h"
#include "ui.h"
#include "webview2host.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QKeyEvent>
#include <QShortcut>
#include "videoproject.h"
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

QString themeModeToString(ThemeMode mode) {
    switch (mode) {
    case ThemeMode::Light: return "light";
    case ThemeMode::Dark: return "dark";
    case ThemeMode::System: return "system";
    }
    return "light";
}

ThemeMode stringToThemeMode(const QString &value) {
    if (value == "dark") return ThemeMode::Dark;
    if (value == "light") return ThemeMode::Light;
    return ThemeMode::System;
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

LanguageMode stringToLanguageMode(const QString &value, LanguageMode fallback) {
    if (value == "en" || value == "English") return LanguageMode::English;
    if (value == "zh_TW" || value == QString::fromUtf8("繁體中文")) return LanguageMode::TraditionalChinese;
    if (value == "zh_CN" || value == QString::fromUtf8("简体中文")) return LanguageMode::SimplifiedChinese;
    if (value == "system" || value == QString::fromUtf8("跟随系统")) return LanguageMode::System;
    return fallback;
}

QString ocrLanguageModeToString(OcrLanguageMode mode) {
    switch (mode) {
    case OcrLanguageMode::SimplifiedChinese: return "zh_CN";
    case OcrLanguageMode::English: return "en";
    case OcrLanguageMode::System:
    default: return "system";
    }
}

OcrLanguageMode stringToOcrLanguageMode(const QString &value, OcrLanguageMode fallback) {
    if (value == "zh_CN" || value == QString::fromUtf8("简体中文")) return OcrLanguageMode::SimplifiedChinese;
    if (value == "en" || value == "English") return OcrLanguageMode::English;
    if (value == "system" || value == QString::fromUtf8("跟随系统")) return OcrLanguageMode::System;
    return fallback;
}

QString exportModeToString(ImageExportMode mode) {
    switch (mode) {
    case ImageExportMode::Embedded: return "embedded";
    case ImageExportMode::None: return "none";
    case ImageExportMode::File:
    default: return "file";
    }
}

QJsonObject rectToJson(const QRectF &r) {
    return QJsonObject{{"x1", r.left()}, {"y1", r.top()}, {"x2", r.right()}, {"y2", r.bottom()}};
}

QString savedMovementId(const B2Page &page, int index) {
    return QString("saved-move-%1-%2").arg(page.id).arg(index);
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
      aiCredentials_(new AiCredentials(this)),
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

    connect(aiCredentials_, &AiCredentials::loaded, this, [this](const QString &providerId, const QString &key) {
        if (!key.isEmpty()) {
            apiKeys_[providerId] = key;
        } else {
            apiKeys_.remove(providerId);
        }
        if (jsReady_) {
            pushEvent("ai.state", buildAiStateJson());
        }
    });
    connect(aiCredentials_, &AiCredentials::saved, this, [this](const QString &) {
        if (jsReady_) pushEvent("ai.state", buildAiStateJson());
    });
    connect(aiCredentials_, &AiCredentials::removed, this, [this](const QString &providerId) {
        apiKeys_.remove(providerId);
        if (jsReady_) pushEvent("ai.state", buildAiStateJson());
    });

    connect(aiClient_, &AiFeedbackClient::usageAvailable, this, [this](qint64 inTok, qint64 outTok) {
        lastInputTokens_ = inTok;
        lastOutputTokens_ = outTok;
    });
    connect(aiClient_, &AiFeedbackClient::completed, this, [this](const QString &text) {
        if (!pendingAiTestId_.isNull() && !pendingAiTestId_.isUndefined()) {
            const QJsonValue id = pendingAiTestId_;
            pendingAiTestId_ = QJsonValue();
            sendRpcResult(id, true, QJsonObject{{"ok", true}, {"reply", text}});
            return;
        }
        if (!pendingAiAnalyzeId_.isNull() && !pendingAiAnalyzeId_.isUndefined()) {
            const QJsonValue id = pendingAiAnalyzeId_;
            pendingAiAnalyzeId_ = QJsonValue();
            sendRpcResult(id, true, QJsonObject{
                {"ok", true},
                {"text", text},
                {"inputTokens", double(lastInputTokens_)},
                {"outputTokens", double(lastOutputTokens_)},
            });
        }
    });
    connect(aiClient_, &AiFeedbackClient::failed, this, [this](const QString &message) {
        if (!pendingAiTestId_.isNull() && !pendingAiTestId_.isUndefined()) {
            const QJsonValue id = pendingAiTestId_;
            pendingAiTestId_ = QJsonValue();
            sendRpcResult(id, false, {}, message);
        }
        if (!pendingAiAnalyzeId_.isNull() && !pendingAiAnalyzeId_.isUndefined()) {
            const QJsonValue id = pendingAiAnalyzeId_;
            pendingAiAnalyzeId_ = QJsonValue();
            sendRpcResult(id, false, {}, message);
        }
    });
    connect(aiClient_, &AiFeedbackClient::cancelled, this, [this]() {
        if (!pendingAiTestId_.isNull() && !pendingAiTestId_.isUndefined()) {
            const QJsonValue id = pendingAiTestId_;
            pendingAiTestId_ = QJsonValue();
            sendRpcResult(id, false, {}, tr("已取消测试连接。"));
        }
        if (!pendingAiAnalyzeId_.isNull() && !pendingAiAnalyzeId_.isUndefined()) {
            const QJsonValue id = pendingAiAnalyzeId_;
            pendingAiAnalyzeId_ = QJsonValue();
            sendRpcResult(id, false, {}, tr("已取消 AI 解析。"));
        }
    });

    updater_ = new UpdateChecker(this);
    connect(updater_, &UpdateChecker::finished, this, [this] {
        updateResult_ = updater_->lastResult();
        sendRpcResult(pendingUpdateCheckId_, true, updateResultJson());
        pendingUpdateCheckId_ = QJsonValue();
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
        const auto choice = QMessageBox::question(
            this, tr("结束标注会话"),
            tr("当前正在等待提交批注返回给 AI。\n确定要取消本次会话并返回吗？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (choice != QMessageBox::Yes)
            return;
        if (agentSession_) {
            setAgentSession(false, {}, {}, "cancelled");
            emit agentSessionCancelled();
        }
    }
    if (!allowReplace())
        return;
    if (hasDocument() || dirty_) {
        resetWorkspace();
        pushSessionState();
    }
    // Hide cleanly to system tray so global shortcuts and agent server stay active.
    hide();
}

void B2Window::resetWorkspace() {
    resetBlockDetectionQueue();
    pages_.clear();
    groupNotes_ = QJsonArray();
    server_.clearImages();
    activePageId_.clear();
    setTitle_.clear();
    pageContext_.clear();
    isImageSetProject_ = false;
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
    if (!jsReady_ || pages_.isEmpty())
        return {{"pages", buildPagesJson()}, {"groupNotes", groupNotes_},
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
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
    const auto choice = QMessageBox::question(
        this, tr("保留当前修改？"), tr("当前工作台有未保存的截图或批注。是否先保存项目？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (choice == QMessageBox::Discard)
        return true;
    if (choice != QMessageBox::Save)
        return false;

    const auto snapshot = requestWorkspaceSnapshot();
    if (snapshot.isEmpty()) {
        QMessageBox::warning(this, tr("保存项目失败"), tr("无法取得当前批注，请重试保存。"));
        return false;
    }
    try {
        return !saveProject(snapshot, QStringLiteral("edithere-project.edithere")).isEmpty() && !dirty_;
    } catch (const std::exception &e) {
        QMessageBox::warning(this, tr("保存项目失败"), QString::fromUtf8(e.what()));
        return false;
    }
}

void B2Window::openEmpty() {
    if (agentSession_ || !allowReplace())
        return;
    resetWorkspace();
    pushSessionState();
    navigateToView("workspace");
}

void B2Window::openCapturedDocument(Document doc, bool replaceExisting) {
    if (doc.image.isNull()) return;
    if (doc.png.isEmpty()) doc.png = encodePng(doc.image);

    if (replaceExisting)
        resetWorkspace();

    appendCapturedDocument(std::move(doc));
}

QString B2Window::uniquePageName(const QString &baseName) const {
    QString name = baseName;
    for (int number = 2; std::any_of(pages_.cbegin(), pages_.cend(), [&name](const B2Page &page) {
             return page.name.compare(name, Qt::CaseInsensitive) == 0;
         }); ++number) {
        const QString suffix = QStringLiteral(" %1").arg(number);
        name = baseName.left(200 - suffix.size()) + suffix;
    }
    return name;
}

void B2Window::appendCapturedDocument(Document doc) {
    const bool hadPages = !pages_.isEmpty();
    const QString pageId = doc.id.isEmpty() ? uniqueId() : doc.id;
    B2Page page;
    page.id = pageId;
    QString title = doc.title;
    if (title.trimmed().isEmpty()) {
        if (doc.source == "scroll") title = QStringLiteral("Scroll Capture");
        else if (doc.source == "clipboard") title = QStringLiteral("Clipboard");
        else if (doc.source == "demo") title = QStringLiteral("Demo Page");
        else title = QStringLiteral("Screenshot");
    }
    page.name = uniquePageName(title);
    doc.title = page.name;
    page.routeHint = doc.capture.value("windowTitle").toString();
    if (page.routeHint.isEmpty()) page.routeHint = QStringLiteral("Desktop Capture");
    page.document = std::move(doc);
    page.blocksDetected = !page.document.candidates.isEmpty();
    page.mediaUrl = server_.registerImage(pageId, page.document.image, page.document.png);
    const bool needsDetect = !page.blocksDetected;

    pages_.append(std::move(page));
    activePageId_ = pageId;
    if (hadPages) {
        markWorkspaceDirty();
    } else {
        dirty_ = false;
        workspaceSnapshot_ = {};
        ++workspaceGeneration_;
    }

    pushSessionState();
    if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();

    if (needsDetect) {
        enqueueBlockDetection({pageId}, true);
    }
    navigateToView("workspace");
}

bool B2Window::openMediaPath(const QString &path) {
    if (agentSession_ || !allowReplace())
        return false;
    const QFileInfo fi(path);
    QStringList pagesNeedingDetect;
    if (isImageSetFile(path)) {
        ImageSet set = loadImageSet(path);
        resetWorkspace();
        isImageSetProject_ = true;
        setTitle_ = set.name;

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
            page.blocksDetected = !page.document.candidates.isEmpty();
            page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
            if (!page.blocksDetected) pagesNeedingDetect.append(page.id);
            pages_.append(std::move(page));
        }

        int num = 0;
        for (const auto &v : set.groupNotes) {
            const auto obj = v.toObject();
            groupNotes_.append(QJsonObject{
                {"id", QString("g-%1").arg(++num)},
                {"number", obj.value("number").toInt(num)},
                {"text", obj.value("text").toString()},
            });
        }
        activePageId_ = pages_.isEmpty() ? QString() : pages_.first().id;
    } else {
        Document doc = loadDocument(path);
        if (doc.image.isNull()) throw std::runtime_error(tr("无法读取图片或项目文件").toStdString());
        if (doc.png.isEmpty()) doc.png = encodePng(doc.image);

        resetWorkspace();

        B2Page page;
        page.id = doc.id.isEmpty() ? uniqueId() : doc.id;
        const bool isImage = doc.source == "file" && doc.title == fi.fileName();
        page.name = isImage || doc.title.trimmed().isEmpty() ? fi.completeBaseName() : doc.title;
        doc.title = page.name;
        page.routeHint = fi.fileName();
        page.document = std::move(doc);
        page.blocksDetected = !page.document.candidates.isEmpty();
        page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
        if (!page.blocksDetected) pagesNeedingDetect.append(page.id);
        pages_.append(std::move(page));
        activePageId_ = pages_.first().id;
    }

    dirty_ = false;
    pushSessionState();
    show();
    raise();
    activateWindow();

    if (!pagesNeedingDetect.isEmpty()) {
        enqueueBlockDetection(pagesNeedingDetect, true);
    }
    navigateToView("workspace");
    return true;
}

void B2Window::setPageContext(const QString &pageContext) {
    pageContext_ = pageContext;
    if (!pages_.isEmpty() && !pageContext.isEmpty()) {
        for (auto &p : pages_) {
            if (p.routeHint.isEmpty()) p.routeHint = pageContext;
        }
    }
    pushSessionState();
}

void B2Window::setAgentSession(bool active, const QString &outputPath,
                                const FeedbackExportOptions &options, const QString &reason,
                                const QString &sessionId) {
    if (active)
        agentDiagnosticSession_ = sessionId.isEmpty() ? uniqueId() : sessionId;
    agentSession_ = active;
    agentOutput_ = outputPath;
    agentExportOptions_ = options;
    pushAgentSessionState(reason);
}

void B2Window::setPreferences(const AppSettings &settings) {
    settings_ = settings;
    hasDarkOverride_ = false;
    syncDwmTitleBar(isEffectiveDark());
    pushSessionState();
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
    return {{"status", status}, {"tagName", result.tagName}, {"currentVersion", EDITHERE_VERSION},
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
            if (issue.scope == "page_note" && issue.pageIndex == 0 && pages_.size() == 1) {
                issue.pageIndex = 1;
                issue.pageId = pages_.first().id;
            }
            issues.append(issue.json());
        }
    }
    if (agentComplete) {
        QJsonObject fields{{"code", validation ? "validation_failed" : "error"},
                           {"isImageSet", hasImageSet()}, {"pageCount", int(pages_.size())},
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

void B2Window::pushSessionState() {
    if (!jsReady_) return;
    pushEvent("session.state", buildSessionStateJson());
}

void B2Window::pushAgentSessionState(const QString &reason) {
    if (!jsReady_) return;
    pushEvent("agent.state", {{"active", agentSession_}, {"agentMode", agentSession_}, {"reason", reason}});
}

void B2Window::resetBlockDetectionQueue() {
    ++detectGeneration_;
    detectQueue_.clear();
    detectPending_.clear();
    detectRunning_ = false;
}

void B2Window::enqueueBlockDetection(const QStringList &pageIds, bool prioritizeActive) {
    for (const QString &pageId : pageIds) {
        if (pageId.isEmpty() || detectPending_.contains(pageId)) continue;
        const auto it = std::find_if(pages_.cbegin(), pages_.cend(),
                                     [&pageId](const B2Page &p) { return p.id == pageId && !p.blocksDetected; });
        if (it == pages_.cend()) continue;
        detectPending_.insert(pageId);
        if (prioritizeActive && pageId == activePageId_) {
            detectQueue_.prepend(pageId);
        } else {
            detectQueue_.append(pageId);
        }
    }
    pumpBlockDetectionQueue();
}

void B2Window::pumpBlockDetectionQueue() {
    if (detectRunning_) return;
    while (!detectQueue_.isEmpty()) {
        const QString pageId = detectQueue_.takeFirst();
        auto it = std::find_if(pages_.cbegin(), pages_.cend(),
                               [&pageId](const B2Page &p) { return p.id == pageId && !p.blocksDetected; });
        if (it == pages_.cend() || it->document.image.isNull()) {
            detectPending_.remove(pageId);
            continue;
        }
        const QImage img = it->document.image;
        const quint64 gen = detectGeneration_;
        detectRunning_ = true;
        auto *watcher = new QFutureWatcher<QVector<Candidate>>(this);
        connect(watcher, &QFutureWatcher<QVector<Candidate>>::finished, this,
                [this, watcher, pageId, gen]() {
                    const QVector<Candidate> result = watcher->result();
                    watcher->deleteLater();
                    if (gen != detectGeneration_) return;
                    detectPending_.remove(pageId);
                    detectRunning_ = false;
                    for (auto &page : pages_) {
                        if (page.id == pageId) {
                            if (!page.blocksDetected) {
                                page.document.candidates = result;
                                page.blocksDetected = true;
                                if (jsReady_) {
                                    pushEvent("page.blocksUpdated", QJsonObject{
                                        {"pageId", pageId},
                                        {"blocks", blocksForPage(page)},
                                    });
                                }
                            }
                            break;
                        }
                    }
                    pumpBlockDetectionQueue();
                });
        watcher->setFuture(QtConcurrent::run([img]() { return detectBlocks(img); }));
        return;
    }
}

QJsonArray B2Window::blocksForPage(const B2Page &page) const {
    QJsonArray out;
    const QSize imgSize = page.document.image.size();
    const qint64 fullArea = std::max<qint64>(1, qint64(imgSize.width()) * imgSize.height());

    const auto &cands = page.document.candidates;
    const auto markers = page.document.layout ? movementMarkers(*page.document.layout, page.document.notes)
                                               : QVector<MovementMarker>{};
    for (int index = 0; index < markers.size(); ++index) {
        const auto &marker = markers[index];
        out.append(QJsonObject{{"id", savedMovementId(page, index)},
                              {"source", rectToJson(marker.source)}, {"dest", rectToJson(marker.destination)}});
    }
    QSet<QRect> seen;
    int idx = 0;
    for (const auto &c : cands) {
        const QRect r = c.bounds.intersected(QRect(QPoint(0, 0), imgSize));
        if (r.width() < 14 || r.height() < 14) continue;
        if (std::any_of(markers.cbegin(), markers.cend(), [&r](const MovementMarker &marker) {
                return r == marker.source.toAlignedRect();
            })) continue;
        const qint64 a = qint64(r.width()) * r.height();
        if (a * 10 > fullArea * 9 || seen.contains(r)) continue; // skip near-full background and duplicates
        seen.insert(r);
        const QJsonObject rectObj = rectToJson(r);
        out.append(QJsonObject{
            {"id", QString("cand-%1-%2").arg(page.id).arg(++idx)},
            {"source", rectObj},
            {"dest", rectObj},
        });
    }
    return out;
}

QJsonArray B2Window::buildPagesJson() const {
    QJsonArray arr;
    for (const auto &page : pages_) {
        QJsonArray annArr;
        const auto markers = page.document.layout ? movementMarkers(*page.document.layout, page.document.notes)
                                                   : QVector<MovementMarker>{};
        const auto writeMovement = [&page, &markers](QJsonObject &annotation, int index) {
            const auto &marker = markers[index];
            annotation["kind"] = "region";
            annotation["rect"] = rectToJson(marker.destination);
            annotation["blockId"] = savedMovementId(page, index);
            annotation["movement"] = QJsonObject{
                {"source", rectToJson(marker.source)}, {"rect", rectToJson(marker.destination)},
                {"dx", marker.destination.x() - marker.source.x()}, {"dy", marker.destination.y() - marker.source.y()},
                {"scaleX", marker.destination.width() / marker.source.width()},
                {"scaleY", marker.destination.height() / marker.source.height()},
            };
        };
        for (int noteIndex = 0; noteIndex < page.document.notes.size(); ++noteIndex) {
            const auto &note = page.document.notes[noteIndex];
            QJsonObject a;
            a["id"] = note.id;
            a["number"] = noteIndex + 1;
            a["kind"] = note.isGlobal ? "global" : (note.isPoint ? "point" : "region");
            a["text"] = note.comment;
            if (!note.embeddedImageId.isEmpty()) a["embeddedImageId"] = note.embeddedImageId;
            if (!note.isGlobal) {
                if (note.isPoint) {
                    a["point"] = QJsonObject{{"x", note.point.x()}, {"y", note.point.y()}};
                } else {
                    a["rect"] = rectToJson(note.rect);
                }
            }
            const QString ocrText = note.recognizedText.value("text").toString();
            if (!ocrText.isEmpty()) a["ocrtext"] = ocrText;
            if (note.parent)
                a["parent"] = QJsonObject{{"source", rectToJson(note.parent->source)},
                                          {"confirmed", note.parent->state == ParentState::Child}};
            for (int index = 0; index < markers.size(); ++index)
                if (markers[index].noteIndex == noteIndex || note.movementSource == markers[index].source) {
                    writeMovement(a, index);
                    break;
                }
            annArr.append(a);
        }
        for (int index = 0; index < markers.size(); ++index) {
            if (markers[index].noteIndex >= 0) continue;
            QJsonObject a{{"id", savedMovementId(page, index)}, {"number", annArr.size() + 1}, {"text", ""}};
            writeMovement(a, index);
            annArr.append(a);
        }

        QJsonObject item{
            {"id", page.id},
            {"name", page.name},
            {"routeHint", page.routeHint},
            {"favorite", page.document.favorite},
            {"width", page.document.image.width()},
            {"height", page.document.image.height()},
            {"imageUrl", page.mediaUrl},
            {"imageBytes", double(page.document.png.size())},
            {"isVideo", page.document.source == "video"},
            {"blocks", blocksForPage(page)},
            {"annotations", annArr},
        };
        if (!page.document.embeddedImages.isEmpty()) item.insert("embeddedImages", embeddedImagesForProject(page.document));
        arr.append(item);
    }
    return arr;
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

    return QJsonObject{
        {"theme", themeModeToString(settings_.theme)},
        {"language", languageModeToString(settings_.language)},
        {"effectiveLanguage", resolveLanguage(settings_.language)},
        {"ocrLanguage", ocrLanguageModeToString(settings_.ocrLanguage)},
        {"captureOnStartup", settings_.captureOnStartup},
        {"launchAtLogin", effectiveLaunch},
        {"launchAtLoginNotice", loginNotice},
        {"fitImageOnOpen", settings_.fitImageOnOpen},
        {"confirmBeforeDiscard", settings_.confirmBeforeDiscard},
        {"defaultTool", settings_.defaultTool},
        {"traySingleClick", settings_.traySingleClick},
        {"trayDoubleClick", settings_.trayDoubleClick},
        {"trayActions", trayActionsArr},
        {"includeCoordinates", true},
        {"includeOcr", settings_.regionOcrEnabled},
        {"includeRecognizedText", settings_.includeRecognizedText},
        {"includeWindowTitle", settings_.includeWindowTitle},
        {"exportMode", exportModeToString(settings_.imageExportMode)},
        {"copyJsonTextWithImage", settings_.copyJsonTextWithImage},
        {"workspaceExportAction", settings_.workspaceExportAction},
        {"captureShadow", settings_.captureStyle.shadow},
        {"captureCornerRadius", settings_.captureStyle.cornerRadius},
        {"feedbackDir", settings_.feedbackDir},
        {"scrollAxis", settings_.scrollAxis == Qt::Horizontal ? "horizontal" : "vertical"},
        {"scrollAutoCrop", settings_.scrollAutoCrop},
        {"scrollUltraLong", settings_.scrollUltraLong},
        {"checkUpdatesOnStartup", settings_.checkUpdatesOnStartup},
        {"autoSyncSkills", settings_.autoSyncSkills},
        {"showInstalledSkillsOnly", settings_.showInstalledSkillsOnly},
        {"updateSource", settings_.updateSource},
        {"shortcuts", shortcutsObj},
        {"shortcutDefinitions", shortcutDefsArr},
    };
}

QJsonObject B2Window::buildDoctorSnapshotJson() const {
    const QString wvVer = webview_->runtimeVersion().isEmpty() ? tr("内置运行") : webview_->runtimeVersion();
    const QString cliPath = []() {
        const QDir appDir(QCoreApplication::applicationDirPath());
        QString resolved = QDir::cleanPath(appDir.filePath("cli/unified-mcp.mjs"));
        if (!QFileInfo::exists(resolved)) {
            const QString devPath = QDir::cleanPath(appDir.filePath("../cli/unified-mcp.mjs"));
            if (QFileInfo::exists(devPath)) {
                resolved = devPath;
            }
        }
        return QDir::fromNativeSeparators(resolved);
    }();
    const QJsonObject snippetObj{
        {"mcpServers", QJsonObject{
            {"edithere", QJsonObject{
                {"command", "node"},
                {"args", QJsonArray{cliPath}},
            }},
        }},
    };

    return QJsonObject{
        {"activeRoute", "desktop"},
        {"desktopVersion", QString("%1 (Qt6 + WebView2 %2)").arg(EDITHERE_VERSION, wvVer)},
        {"nodeVersion", "Desktop Native"},
        {"unifiedMcpSnippet", QString::fromUtf8(QJsonDocument(snippetObj).toJson(QJsonDocument::Indented))},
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

QJsonObject B2Window::buildSessionStateJson() const {
    return QJsonObject{
        {"mode", "desktop-webview"},
        {"version", EDITHERE_VERSION},
        {"skillVersion", EDITHERE_SKILL_VERSION},
        {"runtimeVersion", webview_->runtimeVersion()},
        {"agentMode", agentSession_},
        {"agentSessionActive", agentSession_},
        {"hasDesktopPages", !pages_.isEmpty()},
        {"workspaceGeneration", workspaceGeneration_},
        {"update", updateResultJson()},
        {"view", pendingView_},
        {"activePageId", activePageId_},
        {"pages", buildPagesJson()},
        {"groupNotes", groupNotes_},
        {"preferences", buildPreferencesJson()},
        {"diagnostics", buildDiagnosticsJson()},
        {"doctor", buildDoctorSnapshotJson()},
        {"skills", buildSkillsStateJson()},
        {"ai", buildAiStateJson()},
    };
}

void B2Window::preloadAiCredentials() {
    if (!aiCredentials_ || aiCredentialLoadStarted_) return;
    aiCredentialLoadStarted_ = true;
    QSet<QString> ids;
    for (const auto &preset : aiProviderPresets()) {
        ids.insert(preset.id);
    }
    for (auto it = settings_.aiProviders.cbegin(); it != settings_.aiProviders.cend(); ++it) {
        ids.insert(it.key());
    }
    for (const QString &id : ids) {
        aiCredentials_->load(id);
    }
}

QJsonObject B2Window::buildAiStateJson() const {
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
    const QJsonObject params = message.value("params").toObject();

    if (method == "bridge.handshake") {
        jsReady_ = true;
        diagnostics::write(diagnostics::Level::Info, "b2.bridge_handshake",
                           "WebView2 JS bridge connected",
                           {{"pages", pages_.size()}, {"agentMode", agentSession_}});
        sendRpcResult(id, true, buildSessionStateJson());
        preloadAiCredentials();
        pendingView_.clear();
        runStartupSkillCheckIfNeeded();
        return;
    }

    if (method == "workspace.changed") {
        if (!pages_.isEmpty() && params.value("generation").toInt(-1) == workspaceGeneration_)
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
        const bool append = params.value("append").toBool();
        QTimer::singleShot(0, this, [this, append]() { emit captureRequested(append); });
        sendRpcResult(id, true, QJsonObject{{"started", true}});
        return;
    }

    if (method == "file.openDialog") {
        handleOpenFilesDialog(id);
        return;
    }

    if (method == "image.import") {
        try {
            const QString encoded = params.value("base64").toString();
            if (encoded.size() > ((MaxImageFileBytes + 2) / 3) * 4)
                throw ImageReadError(ImageReadError::FileTooLarge);
            const auto decoded = QByteArray::fromBase64Encoding(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            if (!decoded || decoded.decoded.isEmpty())
                throw ImageReadError(ImageReadError::Unreadable);
            QBuffer buffer;
            buffer.setData(decoded.decoded);
            buffer.open(QIODevice::ReadOnly);
            const QFileInfo file(params.value("name").toString());
            const auto image = readImage(buffer, file.suffix().toLatin1());
            appendCapturedDocument(fromImage(image, "file", file.completeBaseName().trimmed().left(200)));
            sendRpcResult(id, true);
        } catch (const ImageReadError &e) {
            sendRpcResult(id, false, {}, QString::fromUtf8(e.what()), e.code());
        } catch (const std::exception &e) {
            sendRpcResult(id, false, {}, QString::fromUtf8(e.what()));
        }
        return;
    }

    if (method == "clipboard.pasteImage") {
        try {
            const auto *mime = QGuiApplication::clipboard()->mimeData();
            QList<Document> documents;
            if (mime) {
                std::exception_ptr failure;
                const auto image = readMimeImage(*mime, failure);
                if (!image.isNull()) {
                    documents.append(fromImage(image, "clipboard", QStringLiteral("Clipboard")));
                } else {
                    for (const auto &path : mimeImagePaths(*mime)) {
                        try {
                            auto doc = loadDocument(path);
                            doc.title = QFileInfo(doc.title).completeBaseName();
                            documents.append(std::move(doc));
                        } catch (const std::exception &) {
                            retainImageFailure(failure, std::current_exception());
                        }
                    }
                }
                if (documents.isEmpty() && failure) std::rethrow_exception(failure);
            }
            const bool pasted = !documents.isEmpty();
            QJsonObject result{{"pasted", pasted}};
            if (params["embed"].toBool()) {
                QJsonArray images;
                for (const auto &doc : documents)
                    images.append(QJsonObject{{"name", doc.capture.value("fileName").toString("Clipboard.png")},
                        {"dataUrl", "data:image/png;base64," + QString::fromLatin1(doc.png.toBase64())}});
                result.insert("images", images);
            } else {
                for (auto &doc : documents) appendCapturedDocument(std::move(doc));
            }
            sendRpcResult(id, true, result);
        } catch (const ImageReadError &e) {
            sendRpcResult(id, false, {}, QString::fromUtf8(e.what()), e.code());
        } catch (const std::exception &e) {
            sendRpcResult(id, false, {}, QString::fromUtf8(e.what()));
        }
        return;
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
        const QString path = params.value("path").toString();
        const bool opened = openVideoByPath(path);
        sendRpcResult(id, true, QJsonObject{{"opened", opened}});
        return;
    }

    if (method == "window.fullscreen") {
        toggleFullscreen();
        sendRpcResult(id, true);
        return;
    }

    if (method == "window.close") {
        sendRpcResult(id, true);
        if (isFullScreen()) toggleFullscreen();
        else QTimer::singleShot(0, this, [this]() { close(); });
        return;
    }

    if (method == "page.select" || method == "page.remove" || method == "page.rename" ||
        method == "page.move" || method == "page.favorite" || method == "page.reorder") {
        const QString pageId = params.value("pageId").toString();
        const auto page = std::find_if(pages_.cbegin(), pages_.cend(),
                                       [&pageId](const B2Page &p) { return p.id == pageId; });
        if (page == pages_.cend()) {
            sendRpcResult(id, false, {}, QStringLiteral("Page not found"));
            return;
        }
        if (method == "page.select") {
            activePageId_ = pageId;
            sendRpcResult(id, true);
            return;
        }

        const auto index = page - pages_.cbegin();
        if (method == "page.reorder") {
            const int targetIndex = params.value("targetIndex").toInt(-1);
            if (targetIndex < 0) {
                sendRpcResult(id, false, {}, QStringLiteral("targetIndex is required"));
                return;
            }
            const int clamped = qBound(0, targetIndex, int(pages_.size()) - 1);
            if (clamped != index) {
                pages_.move(index, clamped);
                markWorkspaceDirty();
                pushSessionState();
            }
            sendRpcResult(id, true, QJsonObject{{"pageId", pageId}, {"targetIndex", clamped}});
            return;
        }
        if (method == "page.favorite") {
            const auto favorite = params.value("favorite");
            if (!favorite.isBool()) {
                sendRpcResult(id, false, {}, QStringLiteral("Favorite must be a boolean"));
                return;
            }
            const bool changed = page->document.favorite != favorite.toBool();
            if (changed) {
                pages_[index].document.favorite = favorite.toBool();
                markWorkspaceDirty();
                pushEvent("page.favoriteUpdated", {{"generation", workspaceGeneration_},
                                                 {"pageId", pageId}, {"favorite", favorite}});
            }
            sendRpcResult(id, true, QJsonObject{{"pageId", pageId}, {"favorite", favorite}, {"changed", changed}});
            return;
        }
        if (method == "page.rename" || method == "page.move") {
            const auto name = params.value("name").toString().trimmed();
            const auto offset = params.value("offset").toInt();
            if (method == "page.rename" && !name.isEmpty() && name.size() <= 200 && name != page->name) {
                pages_[index].name = name;
                pages_[index].document.title = name;
            } else if (method == "page.move" && (offset == -1 || offset == 1) &&
                       index + offset >= 0 && index + offset < pages_.size()) {
                pages_.move(index, index + offset);
            } else {
                sendRpcResult(id, true);
                return;
            }
            markWorkspaceDirty();
            pushSessionState();
            sendRpcResult(id, true);
            return;
        }
        pages_.removeAt(index);
        server_.removeImage(pageId);
        detectPending_.remove(pageId);
        detectQueue_.removeAll(pageId);
        if (pages_.isEmpty()) {
            resetWorkspace();
            emit workspaceChanged();
        } else {
            if (activePageId_ == pageId)
                activePageId_ = pages_.at(std::min(index, pages_.size() - 1)).id;
            markWorkspaceDirty();
        }
        pushSessionState();
        sendRpcResult(id, true);
        return;
    }

    if (method == "detect.regions") {
        const QString pageId = params.value("pageId").toString();
        for (auto &page : pages_) {
            if (page.id == pageId) {
                if (page.blocksDetected || page.document.image.isNull()) {
                    sendRpcResult(id, true, QJsonObject{{"blocks", blocksForPage(page)}});
                    return;
                }
                const quint64 gen = detectGeneration_;
                const QImage img = page.document.image;
                auto *watcher = new QFutureWatcher<QVector<Candidate>>(this);
                connect(watcher, &QFutureWatcher<QVector<Candidate>>::finished, this,
                        [this, watcher, id, pageId, gen]() {
                            const QVector<Candidate> result = watcher->result();
                            watcher->deleteLater();
                            if (gen != detectGeneration_) {
                                sendRpcResult(id, true, QJsonObject{{"blocks", QJsonArray()}});
                                return;
                            }
                            detectPending_.remove(pageId);
                            detectQueue_.removeAll(pageId);
                            for (auto &p : pages_) {
                                if (p.id == pageId) {
                                    if (!p.blocksDetected) {
                                        p.document.candidates = result;
                                        p.blocksDetected = true;
                                    }
                                    sendRpcResult(id, true, QJsonObject{{"blocks", blocksForPage(p)}});
                                    return;
                                }
                            }
                            sendRpcResult(id, true, QJsonObject{{"blocks", QJsonArray()}});
                        });
                watcher->setFuture(QtConcurrent::run([img]() { return detectBlocks(img); }));
                return;
            }
        }
        sendRpcResult(id, true, QJsonObject{{"blocks", QJsonArray()}});
        return;
    }

    if (method == "ocr.recognizeRect") {
        handleOcrRect(id, params);
        return;
    }

    if (method == "pin.page") {
        const QString b64 = params.value("pngBase64").toString();
        if (!b64.isEmpty()) {
            const QByteArray bytes = QByteArray::fromBase64(b64.toLatin1());
            QImage rendered;
            if (rendered.loadFromData(bytes, "PNG") && !rendered.isNull()) {
                emit pinImageRequested(rendered);
                sendRpcResult(id, true, QJsonObject{{"pinned", true}});
                return;
            }
        }
        const QString pageId = params.value("pageId").toString();
        for (const auto &page : pages_) {
            if (page.id == pageId && !page.document.image.isNull()) {
                emit pinImageRequested(page.document.image);
                sendRpcResult(id, true, QJsonObject{{"pinned", true}});
                return;
            }
        }
        sendRpcResult(id, false, {}, tr("请先截图或导入图片后再贴图。"));
        return;
    }

    if (method == "image.updatePage") {
        handleUpdatePageImage(id, params);
        return;
    }

    if (method == "clipboard.copyImage") {
        handleCopyImage(id, params);
        return;
    }

    if (method == "file.saveImage") {
        handleSaveImageDialog(id, params);
        return;
    }

    if (method == "file.saveProject") {
        handleSaveProjectDialog(id, params);
        return;
    }

    if (method == "clipboard.copyFeedbackBundle") {
        handleCopyFeedbackBundle(id, params);
        return;
    }

    if (method == "clipboard.copyJsonText") {
        try {
            FeedbackExportOptions options;
            options.mode = settings_.copyJsonTextWithImage ? ImageExportMode::Embedded : ImageExportMode::None;
            options.includeRecognizedText = false;
            options.includeWindowTitle = settings_.includeWindowTitle;
            FeedbackBundle bundle;
            int total = 0;
            buildBundleFromPayload(params.value("payload").toObject(), options, &bundle, &total, nullptr);
            QGuiApplication::clipboard()->setText(QString::fromUtf8(bundle.json));
            sendRpcResult(id, true, QJsonObject{{"copied", true}, {"annotations", total}});
        } catch (const std::exception &e) {
            sendRpcFailure(id, e);
        }
        return;
    }

    if (method == "clipboard.copyText") {
        const QString text = params.value("text").toString();
        QGuiApplication::clipboard()->setText(text);
        sendRpcResult(id, true, QJsonObject{{"copied", true}});
        return;
    }

    if (method == "file.saveText") {
        handleSaveTextDialog(id, params);
        return;
    }

    if (method == "theme.sync") {
        uiDarkOverride_ = params.value("isDark").toBool();
        hasDarkOverride_ = true;
        syncDwmTitleBar(uiDarkOverride_);
        sendRpcResult(id, true, QJsonObject{{"dark", uiDarkOverride_}});
        return;
    }

    if (method == "settings.save") {
        handleSaveSettings(id, params);
        return;
    }

    if (method == "settings.resetShortcuts") {
        AppSettings next = settings_;
        next.shortcuts = defaultSettings().shortcuts;
        QString err = settingsApplyHandler_ ? settingsApplyHandler_(next) : validateSettings(next);
        if (err.isEmpty() && !settingsApplyHandler_) saveSettings(next, &err, settingsFile_);
        if (!err.isEmpty()) {
            sendRpcResult(id, false, {}, err);
            return;
        }
        settings_ = next;
        sendRpcResult(id, true, buildPreferencesJson());
        return;
    }

    if (method == "settings.resetDefaults") {
        const auto previousLanguage = settings_.language;
        AppSettings next = defaultSettings();
        next.aiProviderId = settings_.aiProviderId;
        next.aiProviders = settings_.aiProviders;
        next.aiSystemPrompt = settings_.aiSystemPrompt;
        QString err = settingsApplyHandler_ ? settingsApplyHandler_(next) : validateSettings(next);
        if (err.isEmpty() && !settingsApplyHandler_) saveSettings(next, &err, settingsFile_);
        if (!err.isEmpty()) {
            sendRpcResult(id, false, {}, err);
            return;
        }
        settings_ = next;
        hasDarkOverride_ = false;
        syncDwmTitleBar(isEffectiveDark());
        auto preferences = buildPreferencesJson();
        if (previousLanguage != next.language)
            preferences.insert("doctor", buildDoctorSnapshotJson());
        sendRpcResult(id, true, preferences);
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

    if (method == "diagnostics.export") {
        handleDiagnosticsExport(id);
        return;
    }

    if (method == "diagnostics.openFolder") {
        handleDiagnosticsOpenFolder(id);
        return;
    }

    if (method == "updates.check") {
        handleUpdatesCheck(id);
        return;
    }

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

    if (method == "skills.sync") {
        handleSkillsSync(id, params);
        return;
    }

    if (method == "updates.openReleases") {
        const QString requested = params.value("url").toString().trimmed();
        const QUrl url = requested.startsWith("https://", Qt::CaseInsensitive)
                             ? QUrl(requested)
                             : UpdateChecker::releasesUrl(UpdateChecker::preferredSource(settings_.updateSource));
        const bool opened = QDesktopServices::openUrl(url);
        sendRpcResult(id, opened, QJsonObject{{"opened", opened}},
                      opened ? QString() : tr("无法打开浏览器，请访问：%1").arg(url.toString()));
        return;
    }

    if (method == "shell.openExternal") {
        const QUrl url(params.value("url").toString().trimmed());
        if (!url.isValid() || url.scheme().compare("https", Qt::CaseInsensitive) != 0) {
            sendRpcResult(id, false, {}, tr("仅允许打开 HTTPS 链接。"));
            return;
        }
        const bool opened = QDesktopServices::openUrl(url);
        sendRpcResult(id, opened, QJsonObject{{"opened", opened}},
                      opened ? QString() : tr("无法打开浏览器，请访问：%1").arg(url.toString()));
        return;
    }

    if (method == "agent.complete") {
        handleAgentComplete(id, params);
        return;
    }

    if (method == "agent.cancel") {
        const bool wasActive = agentSession_;
        setAgentSession(false, {}, {}, "cancelled");
        if (wasActive)
            emit agentSessionCancelled();
        sendRpcResult(id, true, QJsonObject{{"cancelled", true}});
        return;
    }

    if (method == "ai.getState") {
        sendRpcResult(id, true, buildAiStateJson());
        preloadAiCredentials();
        return;
    }

    if (method == "ai.saveProviders") {
        handleAiSaveProviders(id, params);
        return;
    }

    if (method == "ai.testConnection") {
        handleAiTestConnection(id, params);
        return;
    }

    if (method == "ai.analyze") {
        handleAiAnalyze(id, params);
        return;
    }

    if (method == "ai.cancel") {
        if (aiClient_) aiClient_->cancel();
        sendRpcResult(id, true, QJsonObject{{"cancelled", true}});
        return;
    }

    sendRpcResult(id, false, {}, QString("Unsupported RPC method: %1").arg(method));
}

bool B2Window::openVideoByPath(const QString &path) {
    if (!isVideoFile(path) && !isVideoProjectFile(path))
        return false;
    const auto canonical = QFileInfo(path).absoluteFilePath();
    QTimer::singleShot(0, this, [this, canonical] { emit openVideoRequested(canonical); });
    return true;
}

void B2Window::handleDropFilePaths(const QJsonObject &message, const QStringList &paths) {
    if (message.value("method") == "image.resolveDropPaths") {
        QJsonArray result;
        for (const auto &path : paths) result.append(path.size() <= 4096 ? path : QString{});
        sendRpcResult(message.value("id"), true, QJsonObject{{"paths", result}});
        return;
    }
    for (const auto &path : paths) {
        if (openVideoByPath(path))
            return;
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
    const QStringList files = QFileDialog::getOpenFileNames(
        this, QCoreApplication::translate("h2d::Editor", "打开图片、视频或项目"), QString(),
        QCoreApplication::translate("h2d::Editor", "图片、视频或项目 (*.png *.jpg *.jpeg *.webp *.bmp *.mp4 *.mov *.mkv *.webm *.avi *.m4v *.json *.edithere);;所有文件 (*)"));
    if (files.isEmpty()) {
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
            const auto path = *video;
            sendRpcResult(rpcId, true, QJsonObject{{"cancelled", true}});
            QTimer::singleShot(0, this, [this, path] { emit openVideoRequested(path); });
            return;
        }
        if (files.size() == 1 && (isImageSetFile(files.first()) || files.first().endsWith(".edithere", Qt::CaseInsensitive))) {
            if (!openMediaPath(files.first())) {
                sendRpcResult(rpcId, true, QJsonObject{{"cancelled", true}});
                return;
            }
        } else {
            const bool hadPages = !pages_.isEmpty();
            QList<B2Page> addedPages;
            QSet<QString> pageIds;
            for (const auto &page : pages_) pageIds.insert(page.id);
            for (const QString &file : files) {
                Document doc = loadDocument(file);
                if (doc.image.isNull()) continue;
                if (doc.png.isEmpty()) doc.png = encodePng(doc.image);

                B2Page page;
                page.id = doc.id.isEmpty() || pageIds.contains(doc.id) ? uniqueId() : doc.id;
                pageIds.insert(page.id);
                const QFileInfo fi(file);
                const bool isImage = doc.source == "file" && doc.title == fi.fileName();
                page.name = isImage || doc.title.trimmed().isEmpty() ? fi.completeBaseName() : doc.title;
                page.routeHint = fi.fileName();
                page.document = std::move(doc);
                page.blocksDetected = !page.document.candidates.isEmpty();
                addedPages.append(std::move(page));
            }

            QStringList addedNeedingDetect;
            for (auto &page : addedPages) {
                page.name = uniquePageName(page.name);
                page.document.title = page.name;
                page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
                if (!page.blocksDetected) addedNeedingDetect.append(page.id);
                pages_.append(std::move(page));
                activePageId_ = pages_.last().id;
            }
            if (!addedPages.isEmpty()) {
                if (pages_.size() > 1) isImageSetProject_ = true;
                if (hadPages) {
                    markWorkspaceDirty();
                } else {
                    dirty_ = false;
                    workspaceSnapshot_ = {};
                    ++workspaceGeneration_;
                }
                pushSessionState();
            }
            if (!addedNeedingDetect.isEmpty()) {
                enqueueBlockDetection(addedNeedingDetect, true);
            }
        }
        sendRpcResult(rpcId, true, QJsonObject{
            {"opened", pages_.size()},
            {"pages", buildPagesJson()},
            {"activePageId", activePageId_},
        });
    } catch (const std::exception &e) {
        sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
    }
}

void B2Window::handleSaveTextDialog(const QJsonValue &rpcId, const QJsonObject &params) {
    try {
        const auto payload = params.value("payload");
        const bool feedback = payload.isObject();
        const QString suggested = params.value("defaultName").toString(
            feedback ? "feedback.json" : "edithere-output.txt");
        FeedbackBundle bundle;
        if (feedback) {
            FeedbackExportOptions options;
            options.mode = settings_.imageExportMode;
            options.includeRecognizedText = false;
            options.includeWindowTitle = settings_.includeWindowTitle;
            options.imageFile = "feedback-" + uniqueId() + ".png";
            buildBundleFromPayload(payload.toObject(), options, &bundle, nullptr, nullptr);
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
        if (!feedback && agentSession_ && !agentOutput_.isEmpty()) {
            const auto normalized = [](const QString &path) {
                const QFileInfo info(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
                const auto file = info.canonicalFilePath();
                if (!file.isEmpty()) return file;
                const auto parent = QFileInfo(info.absolutePath()).canonicalFilePath();
                return parent.isEmpty() ? info.absoluteFilePath() : QDir(parent).filePath(info.fileName());
            };
#ifdef Q_OS_WIN
            constexpr auto sensitivity = Qt::CaseInsensitive;
#else
            constexpr auto sensitivity = Qt::CaseSensitive;
#endif
            if (normalized(dest).compare(normalized(agentOutput_), sensitivity) == 0)
                throw std::runtime_error(tr("这个路径用于保存 AI 反馈，请将草稿另存为其他文件。").toStdString());
        }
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
    for (const auto &p : pages_) {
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

Document B2Window::buildDocumentFromJsPage(const B2Page &basePage, const QJsonObject &jsPage) const {
    Document doc = basePage.document;
    const QString redactedB64 = jsPage.value("redactedPngBase64").toString();
    if (!redactedB64.isEmpty()) {
        const QByteArray bytes = QByteArray::fromBase64(redactedB64.toLatin1());
        QImage redacted;
        if (!bytes.isEmpty() && redacted.loadFromData(bytes, "PNG") && !redacted.isNull()) {
            doc.image = redacted;
            doc.png = bytes;
        }
    }
    if (!jsPage.isEmpty()) {
        const auto layers = jsPage.value("embeddedImages");
        doc.embeddedImages = layers.isArray() && layers.toArray().isEmpty()
            ? QVector<EmbeddedImage>{} : readEmbeddedImages(layers, doc.image.size());
    }
    doc.notes.clear();
    doc.layout.reset();

    QVector<LayoutSequence> sequences;
    const QSizeF imgBoundsF(doc.image.size());
    const auto clipping = QRectF(QPointF(), imgBoundsF);
    const auto readRect = [&clipping](const QJsonObject &r) {
        return QRectF(QPointF(r.value("x1").toDouble(), r.value("y1").toDouble()),
                      QPointF(r.value("x2").toDouble(), r.value("y2").toDouble())).intersected(clipping);
    };
    const auto addMovement = [&sequences](const QRectF &source, const QRectF &destination) {
        if (source.width() < 1 || source.height() < 1 || destination.width() < 1 || destination.height() < 1)
            return;
        if (std::any_of(sequences.cbegin(), sequences.cend(),
                        [&source](const LayoutSequence &item) { return item.source == source; })) return;
        sequences.append(LayoutSequence{source, {destination}});
    };
    // The block order determines which moved slice is visible at an overlap.
    for (const auto &value : jsPage.value("blocks").toArray()) {
        const auto block = value.toObject();
        const auto source = readRect(block.value("source").toObject());
        const auto dest = readRect(block.value("dest").toObject());
        if (std::abs(dest.x() - source.x()) >= 1 || std::abs(dest.y() - source.y()) >= 1 ||
            std::abs(dest.right() - source.right()) >= 1 || std::abs(dest.bottom() - source.bottom()) >= 1 ||
            std::abs(dest.width() - source.width()) >= 1 || std::abs(dest.height() - source.height()) >= 1)
            addMovement(source, dest);
    }
    const QJsonArray anns = jsPage.value("annotations").toArray();
    for (const auto &val : anns) {
        const QJsonObject ann = val.toObject();
        const QString id = ann.value("id").toString();
        const auto &baseNotes = basePage.document.notes;
        const auto previous = std::find_if(baseNotes.cbegin(), baseNotes.cend(),
                                          [&id](const Note &note) { return note.id == id; });
        Note note = previous != baseNotes.cend() ? *previous : Note{.id = id};
        note.id = id;
        note.snapshotNumber = ann.value("number").toInt();
        note.comment = ann.value("text").toString();
        note.embeddedImageId = ann.value("embeddedImageId").toString();
        note.movementSource.reset();
        const QString kind = ann.value("kind").toString("region");
        note.isGlobal = kind == "global";
        if (!note.isGlobal) {
            QString ocrText = ann.value("ocrtext").toString().trimmed();
            if (ocrText.size() > 500)
                ocrText.truncate(500);
            if (!ocrText.isEmpty() && ocrText.back().isHighSurrogate())
                ocrText.chop(1);
            if (!ocrText.isEmpty()) {
                if (note.recognizedText.value("engine").toString().trimmed().isEmpty()) {
#if defined(Q_OS_WIN)
                    note.recognizedText.insert("engine", "windows-ocr");
#elif defined(Q_OS_MACOS)
                    note.recognizedText.insert("engine", "apple-vision");
#else
                    note.recognizedText.insert("engine", "tesseract");
#endif
                }
                note.recognizedText.insert("text", ocrText);
            }
        }

        if (kind == "global") {
            note.isGlobal = true;
            note.isPoint = false;
        } else if (kind == "point") {
            note.isPoint = true;
            const QJsonObject pt = ann.value("point").toObject();
            note.point = QPoint(pt.value("x").toInt(-1), pt.value("y").toInt(-1));
        } else {
            note.isPoint = false;
            const QJsonObject r = ann.value("rect").toObject();
            note.rect = readRect(r).toAlignedRect();

            if (ann.contains("movement") && ann.value("movement").isObject() && !doc.image.isNull()) {
                const QJsonObject mv = ann.value("movement").toObject();
                const auto srcRect = readRect(mv.value("source").toObject());
                const auto dstRect = readRect(mv.value("rect").toObject());
                note.movementSource = QRectF();
                if (srcRect.width() >= 1.0 && srcRect.height() >= 1.0 &&
                    dstRect.width() >= 1.0 && dstRect.height() >= 1.0) {
                    note.movementSource = srcRect;
                    if (!note.rect.isEmpty()) note.rect = dstRect.toAlignedRect();
                    addMovement(srcRect, dstRect);
                }
            }
        }
        if (ann.contains("parent")) {
            note.parent.reset();
            const auto parent = ann.value("parent").toObject();
            const auto source = readRect(parent.value("source").toObject());
            if (!note.isGlobal && !note.isPoint && !note.movementSource && !source.isEmpty())
                note.parent = ParentLink{source, parent.value("confirmed").toBool() ? ParentState::Child : ParentState::Unknown};
        }
        doc.notes.append(std::move(note));
    }

    if (basePage.document.layout && basePage.document.layout->canvas == doc.image.size()) {
        const auto original = movementMarkers(*basePage.document.layout, basePage.document.notes);
        const bool sameLayout = original.size() == sequences.size() &&
            std::all_of(original.cbegin(), original.cend(), [&sequences](const MovementMarker &marker) {
                return std::any_of(sequences.cbegin(), sequences.cend(), [&marker](const LayoutSequence &item) {
                    return item.source == marker.source && item.destinations.first() == marker.destination;
                });
            });
        if (sameLayout) {
            doc.layout = basePage.document.layout;
            for (auto &note : doc.notes) {
                const auto &originalNotes = basePage.document.notes;
                const auto previous = std::find_if(originalNotes.cbegin(), originalNotes.cend(),
                    [&note](const Note &originalNote) { return originalNote.id == note.id; });
                if (note.movementSource && !note.movementSource->isEmpty() && !note.rect.isEmpty() &&
                    previous != originalNotes.cend() && previous->movementSource) {
                    note.movementSource = previous->movementSource;
                    note.rect = previous->rect;
                }
            }
        }
    }
    if (!doc.layout && !sequences.isEmpty())
        doc.layout = importLayoutSequences(sequences, doc.image.size());
    synchronizeEmbeddedImageNotes(doc);
    return doc;
}

ImageSet B2Window::buildImageSetFromPayload(const QJsonObject &payload, bool confirmParents) const {
    const QJsonArray jsPages = payload.value("pages").toArray();
    const QJsonArray jsGroupNotes = payload.value("groupNotes").toArray();
    ImageSet set;
    set.name = setTitle_.isEmpty() ? QStringLiteral("EditHere Image Set") : setTitle_;
    for (const auto &gnVal : jsGroupNotes) {
        const auto obj = gnVal.toObject();
        const QString text = obj.value("text").toString().trimmed();
        if (!text.isEmpty()) set.groupNotes.append(QJsonObject{{"text", text}});
    }
    for (const auto &basePage : pages_) {
        QJsonObject matchedJs;
        ImageSetPage sp;
        for (int i = 0; i < jsPages.size(); ++i) {
            const auto obj = jsPages[i].toObject();
            if (obj.value("id").toString() == basePage.id) {
                matchedJs = obj;
                sp.snapshotPageIndex = i + 1;
                break;
            }
        }
        sp.id = basePage.id;
        sp.name = basePage.name;
        sp.document = buildDocumentFromJsPage(basePage, matchedJs);
        set.pages.append(std::move(sp));
    }
    auto issues = collectImageSetNoteIssues(set, confirmParents);
    issues += collectGroupNoteIssues(jsGroupNotes, true);
    if (!issues.isEmpty()) throw DocumentValidationError(issues);
    return set;
}

void B2Window::buildBundleFromPayload(const QJsonObject &payload, const FeedbackExportOptions &options,
                                      FeedbackBundle *outBundle, int *outCount, QString *outSchema) const {
    if (pages_.isEmpty()) {
        throw std::runtime_error(tr("当前没有可导出的桌面截图页面。").toStdString());
    }
    const QJsonArray groupNotes = payload.value("groupNotes").toArray();
    const bool hasGroupNotes = std::any_of(groupNotes.cbegin(), groupNotes.cend(), [](const QJsonValue &note) {
        return !note.toObject().value("text").toString().trimmed().isEmpty();
    });
    if (hasImageSet() || hasGroupNotes) {
        const ImageSet set = buildImageSetFromPayload(payload, true);
        if (set.groupNotes.isEmpty()) {
            const ImageSetPage *onlyPage = nullptr;
            for (const auto &page : set.pages) {
                if (exportFeedback(page.document)["objects"].toArray().isEmpty()) continue;
                if (onlyPage) {
                    onlyPage = nullptr;
                    break;
                }
                onlyPage = &page;
            }
            if (onlyPage) {
                if (outCount) *outCount = onlyPage->document.notes.size();
                if (outSchema) *outSchema = FeedbackSchemaVersion;
                if (outBundle) *outBundle = buildFeedbackBundle(onlyPage->document, options);
                return;
            }
        }
        if (outCount) *outCount = imageSetAnnotationCount(set);
        if (outSchema) *outSchema = ImageSetFeedbackVersion;
        if (outBundle) *outBundle = buildImageSetFeedbackBundle(set, options);
        return;
    }
    const QJsonArray jsPages = payload.value("pages").toArray();
    const QJsonObject firstJs = jsPages.isEmpty() ? QJsonObject() : jsPages.first().toObject();
    const Document doc = buildDocumentFromJsPage(pages_.first(), firstJs);
    if (outCount) *outCount = doc.notes.size();
    if (outSchema) *outSchema = FeedbackSchemaVersion;
    if (outBundle) {
        validateDocument(doc);
        *outBundle = buildFeedbackBundle(doc, options);
    }
}

void B2Window::handleUpdatePageImage(const QJsonValue &rpcId, const QJsonObject &params) {
    const QString pageId = params.value("pageId").toString();
    const QString b64 = params.value("pngBase64").toString();
    const QByteArray bytes = QByteArray::fromBase64(b64.toLatin1());
    QImage img;
    if (bytes.isEmpty() || !img.loadFromData(bytes, "PNG") || img.isNull() ||
        qint64(img.width()) * img.height() > MaxPixels) {
        sendRpcResult(rpcId, false, {}, tr("无效的图像数据。"));
        return;
    }
    for (auto &page : pages_) {
        if (page.id == pageId) {
            auto replacement = page;
            replacement.document.image = img;
            replacement.document.png = bytes;
            replacement.document.candidates = detectBlocks(img);
            try {
                replacement.document = buildDocumentFromJsPage(replacement, params.value("layoutPage").toObject());
            } catch (const std::exception &e) {
                sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
                return;
            }
            page.document = std::move(replacement.document);
            page.blocksDetected = true;
            page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
            markWorkspaceDirty();
            sendRpcResult(rpcId, true, QJsonObject{
                {"ok", true},
                {"mediaUrl", page.mediaUrl},
                {"width", img.width()},
                {"height", img.height()},
                {"blocks", blocksForPage(page)},
            });
            return;
        }
    }
    sendRpcResult(rpcId, false, {}, tr("未找到对应页面。"));
}

void B2Window::handleCopyImage(const QJsonValue &rpcId, const QJsonObject &params) {
    QByteArray bytes;
    QImage img;
    if (params.value("page").isObject()) {
        const auto jsPage = params.value("page").toObject();
        const auto pageId = jsPage.value("id").toString();
        const auto page = std::find_if(pages_.cbegin(), pages_.cend(), [&pageId](const B2Page &candidate) {
            return candidate.id == pageId;
        });
        if (page == pages_.cend()) {
            sendRpcResult(rpcId, false, {}, tr("未找到对应页面。"));
            return;
        }
        try {
            img = previewImage(buildDocumentFromJsPage(*page, jsPage));
            bytes = encodePng(img);
        } catch (const std::exception &e) {
            sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
            return;
        }
    } else {
        bytes = QByteArray::fromBase64(params.value("pngBase64").toString().toLatin1());
        if (bytes.isEmpty() || !img.loadFromData(bytes, "PNG") || img.isNull()) {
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
    const QString suggested = params.value("defaultName").toString("edithere-annotated.png");
    const QByteArray bytes = QByteArray::fromBase64(params.value("pngBase64").toString().toLatin1());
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
        saveBytes(dest, bytes);
        sendRpcResult(rpcId, true, QJsonObject{{"saved", true}, {"path", dest}});
    } catch (const std::exception &e) {
        sendRpcResult(rpcId, false, {}, QString::fromUtf8(e.what()));
    }
}

QString B2Window::saveProject(const QJsonObject &payload, const QString &suggested) {
    if (savingProject_)
        return {};
    if (pages_.isEmpty())
        throw std::runtime_error(tr("请先截图或打开图片后再保存项目。").toStdString());
    const int generation = payload.value("generation").toInt(-1);
    if (generation != workspaceGeneration_)
        throw std::runtime_error(tr("工作台已切换，请重新保存。").toStdString());

    const auto snapshotPages = payload.value("pages").toArray();
    if (snapshotPages.size() != pages_.size())
        throw std::runtime_error(tr("工作台页面尚未同步，请重新保存。").toStdString());
    QSet<QString> snapshotIds;
    for (const auto &value : snapshotPages) {
        const auto page = value.toObject();
        if ((!page.value("mosaics").toArray().isEmpty() || !page.value("brushStrokes").toArray().isEmpty()) &&
            page.value("redactedPngBase64").toString().isEmpty())
            throw std::runtime_error(tr("无法保存当前图片上的涂绘或马赛克，请重试。").toStdString());
        snapshotIds.insert(page.value("id").toString());
    }
    for (const auto &page : pages_) {
        if (!snapshotIds.contains(page.id))
            throw std::runtime_error(tr("工作台页面尚未同步，请重新保存。").toStdString());
    }

    const auto groupNotes = payload.value("groupNotes").toArray();
    const bool hasGroupNotes = std::any_of(groupNotes.cbegin(), groupNotes.cend(), [](const QJsonValue &note) {
        return !note.toObject().value("text").toString().trimmed().isEmpty();
    });
    QByteArray bytes;
    if (hasImageSet() || hasGroupNotes) {
        bytes = serializeImageSet(buildImageSetFromPayload(payload));
    } else {
        const Document doc = buildDocumentFromJsPage(pages_.first(), snapshotPages.first().toObject());
        bytes = serializeDocument(doc, true);
    }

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
    if (generation != workspaceGeneration_)
        throw std::runtime_error(tr("工作台已切换，请重新保存。").toStdString());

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
        FeedbackExportOptions options;
        options.mode = ImageExportMode::File;
        options.includeRecognizedText = false;
        options.includeWindowTitle = settings_.includeWindowTitle;
        FeedbackBundle bundle;
        int total = 0;
        QString schema;
        buildBundleFromPayload(payload, options, &bundle, &total, &schema);

        const QString cacheRoot =
            settings_.feedbackDir.isEmpty()
                ? QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath("feedback")
                : settings_.feedbackDir;
        QDir().mkpath(cacheRoot);
        const QString folderName = "edithere-b2-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") +
                                   "-" + uniqueId();
        const QDir parent(cacheRoot);
        if (!parent.mkdir(folderName)) {
            throw std::runtime_error("Unable to create temporary feedback bundle directory.");
        }
        const QDir bundleDir(parent.filePath(folderName));
        const QString jsonPath = bundleDir.filePath("feedback.json");
        writeNewFeedbackBundle(jsonPath, bundle);

        QList<QUrl> urls{QUrl::fromLocalFile(jsonPath)};
        for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) {
            urls.append(QUrl::fromLocalFile(bundleDir.filePath(it.key())));
        }
        auto *mime = new QMimeData();
        mime->setUrls(urls);
        QGuiApplication::clipboard()->setMimeData(mime);
        sendRpcResult(rpcId, true, QJsonObject{{"copied", true}, {"files", int(urls.size())}, {"annotations", total}});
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
        FeedbackBundle bundle;
        int totalAnnotations = 0;
        QString schemaVersion = FeedbackSchemaVersion;
        buildBundleFromPayload(payload, agentExportOptions_, &bundle, &totalAnnotations, &schemaVersion);

        const QString completedOutput = agentOutput_;
        writeNewFeedbackBundle(completedOutput, bundle);
        dirty_ = false;
        trackWorkspaceChanges();
        setAgentSession(false, {}, {}, "completed");

        diagnostics::write(diagnostics::Level::Info, "b2.agent_feedback_written",
                           "B2 desktop feedback committed",
                           {{"annotations", totalAnnotations}, {"schema", schemaVersion}});
        pushSessionState();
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
    if (params.contains("defaultProviderId")) {
        const QString defId = sanitizeProviderId(params.value("defaultProviderId").toString());
        if (!defId.isEmpty()) settings_.aiProviderId = defId;
    }
    if (params.contains("systemPrompt")) {
        settings_.aiSystemPrompt = params.value("systemPrompt").toString();
    }

    if (params.contains("providers") && params.value("providers").isArray()) {
        QMap<QString, AiConnectionSettings> nextMap;
        const QJsonArray arr = params.value("providers").toArray();
        for (const auto &val : arr) {
            const QJsonObject obj = val.toObject();
            const QString id = sanitizeProviderId(obj.value("id").toString());
            if (id.isEmpty()) continue;

            AiConnectionSettings conn = connectionFromJson(obj, id);
            nextMap.insert(id, conn);

            if (obj.value("keyEdited").toBool() && aiCredentials_) {
                const QString nextKey = obj.value("key").toString().trimmed();
                if (nextKey.isEmpty()) {
                    apiKeys_.remove(id);
                    aiCredentials_->remove(id);
                } else {
                    apiKeys_[id] = nextKey;
                    aiCredentials_->save(id, nextKey);
                }
            }
        }
        settings_.aiProviders = std::move(nextMap);
    }

    QString saveErr;
    if (!saveSettings(settings_, &saveErr, settingsFile_)) {
        sendRpcResult(rpcId, false, {}, saveErr);
        return;
    }
    emit preferencesUpdated(settings_);
    sendRpcResult(rpcId, true, buildAiStateJson());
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
    if (aiClient_->isRunning()) {
        sendRpcResult(rpcId, false, {}, tr("当前已有 AI 请求正在运行，请等待完成或先取消。"));
        return;
    }
    pendingAiAnalyzeId_ = QJsonValue();
    pendingAiTestId_ = rpcId;
    aiClient_->testConnection(conn, key);
}

void B2Window::handleAiAnalyze(const QJsonValue &rpcId, const QJsonObject &params) {
    if (pages_.isEmpty()) {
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
        sendRpcResult(rpcId, false, {}, tr("尚未配置「%1」的 API Key，请前往 设置 → 模型服务 填写并保存。").arg(providerId));
        return;
    }
    if (aiClient_->isRunning()) {
        sendRpcResult(rpcId, false, {}, tr("已有 AI 解析请求正在运行，请先等待或取消。"));
        return;
    }

    try {
        const QJsonObject payload = params.value("payload").toObject();
        FeedbackExportOptions options;
        options.mode = ImageExportMode::None;
        options.includeRecognizedText = false;
        options.includeWindowTitle = settings_.includeWindowTitle;

        AiFeedbackInput input;
        if (hasImageSet() || !payload.value("groupNotes").toArray().isEmpty()) {
            const ImageSet set = buildImageSetFromPayload(payload, true);
            input = aiFeedbackSnapshot(set, options);
        } else {
            const QJsonArray jsPages = payload.value("pages").toArray();
            const QJsonObject firstJs = jsPages.isEmpty() ? QJsonObject() : jsPages.first().toObject();
            const Document doc = buildDocumentFromJsPage(pages_.first(), firstJs);
            validateDocument(doc);
            requireConfirmedNoteParents(doc);
            input = aiFeedbackSnapshot(doc, options);
        }

        lastInputTokens_ = 0;
        lastOutputTokens_ = 0;
        pendingAiTestId_ = QJsonValue();
        pendingAiAnalyzeId_ = rpcId;
        aiClient_->generate(conn, key, input, settings_.aiSystemPrompt);
    } catch (const std::exception &e) {
        sendRpcFailure(rpcId, e);
    }
}

void B2Window::handleSaveSettings(const QJsonValue &rpcId, const QJsonObject &params) {
    AppSettings next = settings_;
    if (params.contains("theme"))
        next.theme = stringToThemeMode(params.value("theme").toString());
    if (params.contains("language"))
        next.language = stringToLanguageMode(params.value("language").toString(), next.language);
    if (params.contains("ocrLanguage"))
        next.ocrLanguage = stringToOcrLanguageMode(params.value("ocrLanguage").toString(), next.ocrLanguage);
    if (params.contains("captureOnStartup"))
        next.captureOnStartup = params.value("captureOnStartup").toBool();
    if (params.contains("launchAtLogin"))
        next.launchAtLogin = params.value("launchAtLogin").toBool();
    if (params.contains("fitImageOnOpen"))
        next.fitImageOnOpen = params.value("fitImageOnOpen").toBool();
    if (params.contains("confirmBeforeDiscard"))
        next.confirmBeforeDiscard = params.value("confirmBeforeDiscard").toBool();
    if (params.contains("defaultTool"))
        next.defaultTool = params.value("defaultTool").toInt(next.defaultTool);
    if (params.contains("traySingleClick"))
        next.traySingleClick = params.value("traySingleClick").toString();
    if (params.contains("trayDoubleClick"))
        next.trayDoubleClick = params.value("trayDoubleClick").toString();
    if (params.contains("includeOcr")) {
        next.regionOcrEnabled = params.value("includeOcr").toBool();
        if (!params.contains("includeRecognizedText"))
            next.includeRecognizedText = next.regionOcrEnabled;
    }
    if (params.contains("includeRecognizedText"))
        next.includeRecognizedText = params.value("includeRecognizedText").toBool();
    if (params.contains("includeWindowTitle"))
        next.includeWindowTitle = params.value("includeWindowTitle").toBool();
    if (params.contains("exportMode")) {
        const QString m = params.value("exportMode").toString();
        next.imageExportMode = m == "embedded" ? ImageExportMode::Embedded
                                               : (m == "none" ? ImageExportMode::None : ImageExportMode::File);
    }
    const auto exportAction = params.value("workspaceExportAction").toString();
    if (exportAction == "annotated" || exportAction == "original" || exportAction == "text" || exportAction == "project")
        next.workspaceExportAction = exportAction;
    if (params.contains("copyJsonTextWithImage"))
        next.copyJsonTextWithImage = params.value("copyJsonTextWithImage").toBool();
    if (params.contains("captureShadow"))
        next.captureStyle.shadow = params.value("captureShadow").toBool();
    if (params.contains("captureCornerRadius"))
        next.captureStyle.cornerRadius = std::clamp(params.value("captureCornerRadius").toInt(next.captureStyle.cornerRadius), 0, 100);
    if (params.contains("feedbackDir"))
        next.feedbackDir = params.value("feedbackDir").toString().trimmed();
    if (params.contains("scrollAxis"))
        next.scrollAxis = params.value("scrollAxis").toString() == "horizontal" ? Qt::Horizontal : Qt::Vertical;
    if (params.contains("scrollAutoCrop"))
        next.scrollAutoCrop = params.value("scrollAutoCrop").toBool();
    if (params.contains("scrollUltraLong"))
        next.scrollUltraLong = params.value("scrollUltraLong").toBool();
    if (params.contains("checkUpdatesOnStartup"))
        next.checkUpdatesOnStartup = params.value("checkUpdatesOnStartup").toBool();
    if (params.contains("autoSyncSkills"))
        next.autoSyncSkills = params.value("autoSyncSkills").toBool();
    if (params.value("showInstalledSkillsOnly").isBool())
        next.showInstalledSkillsOnly = params.value("showInstalledSkillsOnly").toBool();
    if (params.contains("updateSource"))
        next.updateSource = params.value("updateSource").toString();

    if (params.contains("shortcuts") && params.value("shortcuts").isObject()) {
        const QJsonObject map = params.value("shortcuts").toObject();
        for (const auto &def : shortcutDefinitions()) {
            if (!map.contains(def.id))
                continue;
            const QString raw = map.value(def.id).toString().trimmed();
            if (raw.isEmpty()) {
                next.shortcuts[def.id] = QKeySequence();
            } else {
                const QKeySequence seq = QKeySequence::fromString(raw, QKeySequence::PortableText);
                if (seq.isEmpty()) {
                    sendRpcResult(rpcId, false, {}, tr("快捷键格式无效：%1").arg(raw));
                    return;
                }
                next.shortcuts[def.id] = seq;
            }
        }
    }

    QString error;
    if (settingsApplyHandler_) {
        error = settingsApplyHandler_(next);
    } else {
        error = validateSettings(next);
        if (error.isEmpty())
            saveSettings(next, &error, settingsFile_);
    }
    if (!error.isEmpty()) {
        sendRpcResult(rpcId, false, {}, error);
        return;
    }

    if (settings_.updateSource != next.updateSource) {
        updater_->cancelCheck();
        sendRpcResult(pendingUpdateCheckId_, false, {}, tr("更新源已更改，请重新检查。"));
        pendingUpdateCheckId_ = QJsonValue();
        updateResult_.reset();
    }
    const bool languageChanged = settings_.language != next.language;
    settings_ = next;
    hasDarkOverride_ = false;
    syncDwmTitleBar(isEffectiveDark());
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

void B2Window::handleUpdatesCheck(const QJsonValue &rpcId) {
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
    updater_->check();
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
