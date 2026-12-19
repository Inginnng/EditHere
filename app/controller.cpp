#include "controller.h"
#include "agentprotocol.h"
#include "b2window.h"
#include "capturetoolbar.h"
#include "detector.h"
#include "diagnostics.h"
#include "i18n.h"
#include "ocrdialog.h"
#include "pinnedimagewindow.h"
#include "scrollcapture.h"
#include "scrollstitch.h"
#include "videoproject.h"
#include "webview2host.h"
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>
#include "autostart.h"
#include "settingsdialog.h"
#include "ui.h"
#include "updatechecker.h"
#ifdef Q_OS_MACOS
#include "trayeventguard_mac.h"
#endif
#include "updateauth.h"
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QJsonArray>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScopedValueRollback>
#include <QStyleHints>
#include <QTimer>
#include <algorithm>
namespace h2d {
namespace {
// How many earlier captures the menu beside a finished region offers. More than a
// handful would be a list nobody reads, and the pictures live in a cache that is
// trimmed to twenty anyway.
constexpr int kHistoryMenuEntries = 5;
constexpr double kScrollStableDifference = 0.45;
// Manual scrolling is sampled often enough that consecutive samples overlap even
// while the user keeps the wheel turning; waiting for a still page alone loses it.
constexpr int kScrollManualSampleMs = 60;
} // namespace
Controller::Controller(QObject *parent, const AppSettings &settings, const QString &settingsFile)
    : QObject(parent), settings_(settings), settingsFile_(settingsFile), editor_(),
      tray_(trayIcon(), this),
      shortcut_(this), annotateShortcut_(this), pinClipboardShortcut_(this), togglePinsShortcut_(this) {
    useB2Ui_ = QGuiApplication::platformName() == "windows" &&
               !QCoreApplication::arguments().contains("--legacy-ui") &&
               WebView2Host::runtimeAvailable();
    diagnostics::write(diagnostics::Level::Info, "startup.ui_mode",
                       useB2Ui_ ? "Using B2 WebView2 UI" : "Using legacy Qt Widgets UI",
                       {{"platform", QGuiApplication::platformName()}, {"b2", useB2Ui_}});
    shortcut_.setObjectName("captureShortcut");
    annotateShortcut_.setObjectName("annotateShortcut");
    pinClipboardShortcut_.setObjectName("pinClipboardShortcut");
    togglePinsShortcut_.setObjectName("togglePinsShortcut");
    connect(&editor_, &Editor::agentFinishRequested, this, &Controller::finishAgentSession);
    connect(&editor_, &Editor::projectEdited, this, [this] { updateExitConfirmed_ = false; });
    connect(&editor_, &Editor::agentCancelRequested, this, [this] {
        cancelAgentSession(agentSessionId_, "cancelled", "User cancelled. Edits remain in EditHere.");
    });
    editor_.setPreferences(settings_);
    editor_.setShortcuts(settings_.shortcuts);
    tray_.setObjectName("edithereTray");
    auto menu = new QMenu(&editor_);
    const auto addTrayAction = [this, menu](auto callback) {
        auto *action = menu->addAction(QString());
#ifdef Q_OS_MACOS
        // Dialogs and capture overlays must start after native menu tracking
        // returns. Running them inside an NSMenu action can trap input there.
        connect(action, &QAction::triggered, this, [this, callback] { trayClickTimer_.stop(); callback(); }, Qt::QueuedConnection);
#else
        connect(action, &QAction::triggered, this, [this, callback] { trayClickTimer_.stop(); callback(); });
#endif
        return action;
    };
    captureAction_ = addTrayAction([this] { beginCapture(true); });
    captureAction_->setObjectName("trayCapture");
    annotateAction_ = addTrayAction([this] { openAnnotation(); });
    annotateAction_->setObjectName("trayAnnotate");
    pinClipboardAction_ = addTrayAction([this] { pinClipboard(); });
    pinClipboardAction_->setObjectName("trayPinClipboard");
    togglePinsAction_ = addTrayAction([this] { togglePins(); });
    connect(menu, &QMenu::aboutToShow, this, [this] { togglePinsAction_->setEnabled(!pins_.isEmpty()); });
    openAction_ = addTrayAction([this] { openFromTray(); });
    openAction_->setObjectName("trayOpen");
#ifdef Q_OS_MAC
    accessibilityAction_ = addTrayAction([this] {
        if (requestAccessibility())
            tray_.showMessage("EditHere", tr("已启用系统元素识别"));
        else
            tray_.showMessage("EditHere", tr("请在系统设置中授予辅助功能权限，图片识别仍可直接使用。"));
    });
#endif
    menu->addSeparator();
    settingsAction_ = addTrayAction([this] { openSettings(); });
    settingsAction_->setObjectName("traySettings");
    updatesAction_ = addTrayAction([this] { openSettings(true); });
    updatesAction_->setObjectName("trayUpdates");
    menu->addSeparator();
    quitAction_ = addTrayAction([this] { quit(); });
    tray_.setContextMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this] { trayClickTimer_.stop(); });
    trayClickTimer_.setSingleShot(true);
    trayClickTimer_.setTimerType(Qt::PreciseTimer);
    connect(&trayClickTimer_, &QTimer::timeout, this, [this] { runTrayAction(settings_.traySingleClick); });
    retranslate();
    updateTrayShortcut();
#ifdef Q_OS_MACOS
    QString trayGuardError;
    if (!installCocoaTrayEventGuard(&trayGuardError))
        diagnostics::write(diagnostics::Level::Error, "startup.tray_guard", trayGuardError);
    else
#endif
        tray_.show();
#ifdef Q_OS_LINUX
    connect(&editor_, &Editor::hiddenToTray, this, [] {
        if (QGuiApplication::platformName() != "offscreen" && !QSystemTrayIcon::isSystemTrayAvailable())
            QCoreApplication::quit();
    });
#endif
#ifndef Q_OS_MACOS
    // Cocoa emits Trigger when the native menu begins tracking, before an item
    // is chosen. Capturing here covers that menu and intercepts its next click.
    // macOS uses the explicit Capture menu action instead.
    connect(&tray_, &QSystemTrayIcon::activated, this, &Controller::trayActivated);
#endif
    connect(&shortcut_, &GlobalShortcut::triggered, this, &Controller::capture);
    connect(&annotateShortcut_, &GlobalShortcut::triggered, this, &Controller::openAnnotation);
    connect(&pinClipboardShortcut_, &GlobalShortcut::triggered, this, &Controller::pinClipboard);
    connect(&togglePinsShortcut_, &GlobalShortcut::triggered, this, &Controller::togglePins);
    connect(&editor_, &Editor::pinImageRequested, this, [this](const QImage &image) { pinImage(image); });
    connect(&editor_, &Editor::captureRequested, this, &Controller::capture);
    connect(&editor_, &Editor::guideDismissed, this, [this] {
        guidePending_ = false;
        QString error;
        if (!hasSeenGuide(settingsFile_) && !markGuideSeen(&error, settingsFile_)) {
            diagnostics::write(diagnostics::Level::Error, "settings.guide", error);
            tray_.showMessage("EditHere", tr("无法记录引导状态，下次启动时可能再次显示。\n") + error);
        }
    });
    connect(&editor_, &Editor::toolbarSettingsRequested,this,[this] { openSettings(false,true); });
    connect(&editor_, &Editor::settingsRequested, this, [this] { openSettings(); });
    connect(&editor_, &Editor::aiSettingsRequested, this, [this] { openSettingsDialog(false, false, nullptr, true); });
    connect(&editor_, &Editor::aiPreferencesChanged, this, [this](const QString &providerId, const QString &systemPrompt) {
        settings_.aiProviderId = providerId;
        settings_.aiSystemPrompt = systemPrompt;
        QString error;
        if (!saveSettings(settings_, &error, settingsFile_)) {
            diagnostics::write(diagnostics::Level::Error, "settings.persist", error);
            tray_.showMessage("EditHere", tr("设置未能保存：") + error);
        }
    });
    connect(&editor_, &Editor::preferencesChanged, this, [this] {
        // The editor turned a preference off by itself — the "don't ask again" box on
        // the close question does — and an answer the user gave has to outlive the
        // window it was given in.
        settings_.confirmBeforeDiscard = false;
        QString error;
        if (!saveSettings(settings_, &error, settingsFile_)) {
            diagnostics::write(diagnostics::Level::Error, "settings.persist", error);
            tray_.showMessage("EditHere", tr("设置未能保存：") + error);
        }
    });
    connect(&editor_, &Editor::exportPreferencesChanged, this, [this](ImageExportMode mode, bool copyTextWithImage) {
        settings_.imageExportMode = mode;
        settings_.copyJsonTextWithImage = copyTextWithImage;
        QString error;
        if (!saveSettings(settings_, &error, settingsFile_)) {
            diagnostics::write(diagnostics::Level::Error, "settings.persist", error);
            tray_.showMessage("EditHere", tr("设置未能保存：") + error);
        }
    });
    connect(&editor_, &Editor::regionOcrPreferenceChanged, this, [this](bool enabled) {
        settings_.regionOcrEnabled = enabled;
        QString error;
        if (!saveSettings(settings_, &error, settingsFile_)) {
            diagnostics::write(diagnostics::Level::Error, "settings.persist", error);
            tray_.showMessage("EditHere", tr("设置未能保存：") + error);
        }
    });
    for (const auto &[id, label, shortcut, action] : globalShortcuts()) {
        if (!shortcut->start(settings_.shortcuts.value(id))) {
            diagnostics::write(diagnostics::Level::Warning, "shortcuts.register", shortcut->lastError(), {{"action", id}});
            tray_.showMessage("EditHere", tr("“%1”快捷键未能注册，请右键托盘打开设置修改。").arg(label));
        }
    }
}
Controller::~Controller() = default;
B2Window *Controller::ensureB2Window() {
    if (!b2Window_) {
        b2Window_ = std::make_unique<B2Window>(settings_, settingsFile_);
        b2Window_->setUpdatePreparationHandler([this] {
            return !QApplication::activeModalWidget() && confirmUpdateExit();
        });
        b2Window_->setUpdateExitConfirmation([this] { return canExitForUpdate(); });
        connect(b2Window_.get(), &B2Window::workspaceChanged, this, [this] { updateExitConfirmed_ = false; });
        connect(b2Window_.get(), &B2Window::updateInstallStarted, this, &Controller::exitForUpdate);
        connect(b2Window_.get(), &B2Window::captureRequested, this, [this](bool append) {
            scheduleStartupUpdate();
            beginCapture(false, append);
        });
        connect(b2Window_.get(), &B2Window::openVideoRequested, this,
                [this](const QString &path) { editor_.openFile(path); });
        connect(b2Window_.get(), &B2Window::pinImageRequested, this, [this](const QImage &img) {
            pinImage(img);
        });
        connect(b2Window_.get(), &B2Window::preferencesUpdated, this, [this](const AppSettings &next) {
            const bool langChanged = settings_.language != next.language;
            settings_ = next;
            editor_.setPreferences(settings_);
            editor_.setShortcuts(settings_.shortcuts);
            applyTheme(settings_.theme);
            if (langChanged) {
                installLanguage(settings_.language);
                retranslate();
            } else {
                updateTrayShortcut();
            }
        });
        b2Window_->setSettingsApplyHandler([this](const AppSettings &next) {
            return applySettingsTransaction(next);
        });
        connect(b2Window_.get(), &B2Window::agentSessionCompleted, this,
                [this](const QString &output, int annotationCount, const QString &schemaVersion,
                       const QString &imageFile, const QString &previewFile) {
                    if (agentSessionId_.isEmpty()) return;
                    const auto id = agentSessionId_;
                    auto receiptPath = [&](const QString &name) -> QJsonValue {
                        return name.isEmpty() ? QJsonValue(QJsonValue::Null)
                                              : QJsonValue(QFileInfo(output).dir().filePath(name));
                    };
                    const QJsonObject result{
                        {"ok", true},
                        {"command", "annotate"},
                        {"output", output},
                        {"imageFile", receiptPath(imageFile)},
                        {"previewFile", receiptPath(previewFile)},
                        {"annotations", annotationCount},
                        {"imageIncluded", agentExportOptions_.mode != ImageExportMode::None},
                        {"schemaVersion", schemaVersion},
                    };
                    agentSessionId_.clear();
                    agentOutput_.clear();
                    diagnostics::write(diagnostics::Level::Info, "agent.session_end",
                                       "B2 annotation completed; returning feedback",
                                       {{"session", id}, {"code", "success"}, {"annotationCount", annotationCount}});
                    emit agentSessionFinished(id, result);
                });
        connect(b2Window_.get(), &B2Window::agentSessionCancelled, this, [this]() {
            if (!agentSessionId_.isEmpty()) {
                cancelAgentSession(agentSessionId_, "cancelled", "User cancelled. Edits remain in EditHere.");
            }
        });
        connect(b2Window_.get(), &B2Window::webviewFailed, this, [this](const QString &reason) {
            diagnostics::write(diagnostics::Level::Warning, "b2.fallback_legacy",
                               "WebView2 host failed; falling back to Qt Widgets Editor", {{"reason", reason}});
            useB2Ui_ = false;
            if (b2Window_->isAgentSessionActive())
                cancelAgentSession(agentSessionId_, "capture_failed", "The EditHere annotation window failed to load.");
            if (b2Window_) b2Window_->hide();
            editor_.show();
            editor_.raise();
            editor_.activateWindow();
        });
    }
    return b2Window_.get();
}
void Controller::trayActivated(QSystemTrayIcon::ActivationReason reason) {
    if (reason == QSystemTrayIcon::Context) {
        trayClickTimer_.stop();
        return;
    }
    if (reason != QSystemTrayIcon::Trigger && reason != QSystemTrayIcon::DoubleClick)
        return;
    if (trayActionRunning_ || capturing_ || QApplication::activeModalWidget() ||
        (tray_.contextMenu() && tray_.contextMenu()->isVisible())) {
        trayClickTimer_.stop();
        return;
    }
    if (reason == QSystemTrayIcon::DoubleClick) {
        trayClickTimer_.stop();
        runTrayAction(settings_.trayDoubleClick);
    } else {
        // Qt 6.8.3 Windows: Trigger on first release, DoubleClick on second
        // press; Qt suppresses that second release. X11 likewise emits only
        // DoubleClick for the second press. A following Trigger is a NEW click
        // (e.g. triple-click), so do not swallow it with a time-based cooldown.
        trayClickTimer_.start(QGuiApplication::styleHints()->mouseDoubleClickInterval());
    }
}
void Controller::runTrayAction(const QString &id) {
    if (trayActionRunning_ || capturing_ || QApplication::activeModalWidget())
        return;
    QScopedValueRollback<bool> running(trayActionRunning_, true);
    if (id == "capture") beginCapture(true);
    else if (id == "annotate") openAnnotation();
    else if (id == "show") showCurrentWindow();
    else if (id == "open") openFromTray();
}
void Controller::showCurrentWindow() {
    trayClickTimer_.stop();
    if (capturing_ || QApplication::activeModalWidget()) return;
    scheduleStartupUpdate();
    if (auto menu = tray_.contextMenu()) menu->close();
    if (useB2Ui_) {
        auto *w = ensureB2Window();
        w->setWindowState(w->windowState() & ~Qt::WindowMinimized);
        w->show();
        w->raise();
        w->activateWindow();
        return;
    }
    // Showing an empty editor must not enter activate()'s capture fallback or
    // openEmpty()'s document replacement path.
    editor_.setWindowState(editor_.windowState() & ~Qt::WindowMinimized);
    editor_.show();
    editor_.raise();
    editor_.activateWindow();
}
std::array<Controller::GlobalShortcutBinding, 4> Controller::globalShortcuts() {
    return {{{"capture", tr("截图"), &shortcut_, captureAction_},
             {"annotate", tr("新建批注（空窗口）"), &annotateShortcut_, annotateAction_},
             {"pinClipboard", tr("贴图（剪贴板）"), &pinClipboardShortcut_, pinClipboardAction_},
             {"togglePins", tr("隐藏 / 显示所有贴图"), &togglePinsShortcut_, togglePinsAction_}}};
}
void Controller::retranslate() {
    for (const auto &[id, label, shortcut, action] : globalShortcuts())
        shortcut->setAction(id, label);
    if (openAction_) openAction_->setText(tr("打开图片或项目"));
    if (accessibilityAction_) accessibilityAction_->setText(tr("启用系统元素识别"));
    if (settingsAction_) settingsAction_->setText(tr("设置…"));
    if (updatesAction_) updatesAction_->setText(tr("检查更新…"));
    if (quitAction_) quitAction_->setText(tr("退出"));
    updateTrayShortcut();
}
void Controller::updateTrayShortcut() {
    const auto label = settings_.shortcuts.value("capture").toString(QKeySequence::NativeText);
    for (const auto &[id, name, shortcut, action] : globalShortcuts())
        action->setText(shortcutCaption(name, settings_.shortcuts.value(id)));
    const auto brand = tr("EditHere");
    tray_.setToolTip(label.isEmpty() ? brand : brand + " · " + label);
}
void Controller::openAnnotation() {
    trayClickTimer_.stop();
    if (capturing_ || QApplication::activeModalWidget())
        return;
    scheduleStartupUpdate();
    if (auto menu = tray_.contextMenu())
        menu->close();
    if (useB2Ui_) {
        showCurrentWindow();
        b2Window_->openEmpty();
        return;
    }
    editor_.openEmpty();
}
void Controller::openFromTray() {
    trayClickTimer_.stop();
    if (capturing_ || QApplication::activeModalWidget())
        return;
    if (auto menu = tray_.contextMenu())
        menu->close();
    // A native Cocoa menu action still runs inside AppKit's tracking loop.
    // Let it unwind before a file dialog starts another modal event loop.
    QTimer::singleShot(0, this, [this] {
        if (capturing_ || QApplication::activeModalWidget())
            return;
        scheduleStartupUpdate();
        if (useB2Ui_) {
            showCurrentWindow();
            ensureB2Window()->triggerOpenDialog();
            return;
        }
        editor_.openFile();
        if (guidePending_ && editor_.hasDocument()) showGuide();
    });
}
void Controller::openSettings(bool updates, bool toolbar) {
    if (useB2Ui_ && !toolbar) {
        showCurrentWindow();
        ensureB2Window()->navigateToView(updates ? "diagnostics" : "settings");
        return;
    }
    openSettingsDialog(updates, toolbar);
}
QString Controller::applySettingsTransaction(const AppSettings &next, bool *shortcutsUnavailableOut) {
    if (auto error = validateSettings(next); !error.isEmpty())
        return error;

    const auto previousLanguage = settings_.language;
    const auto bindings = globalShortcuts();
    QMap<GlobalShortcut *, QKeySequence> previousShortcuts;
    for (const auto &[id, label, shortcut, action] : bindings)
        if (next.shortcuts.value(id) != settings_.shortcuts.value(id))
            previousShortcuts.insert(shortcut, shortcut->sequence());
    bool shortcutsApplied = false;
    bool startupApplied = false;
    QString startupError;
    const bool wasRegistered = launchAtLoginEnabled(&startupError);
    const auto rollback = [&](QString error) {
        if (startupApplied) {
            QString restoreError;
            if (!setLaunchAtLoginEnabled(wasRegistered, &restoreError))
                error += tr("\n开机自启未能恢复：") + restoreError;
        }
        if (shortcutsApplied) {
            for (auto *shortcut : previousShortcuts.keys())
                shortcut->stop();
            for (const auto &[id, label, shortcut, action] : bindings) {
                const auto sequence = previousShortcuts.value(shortcut);
                if (!sequence.isEmpty() && !shortcut->start(sequence))
                    error += "\n" + tr("“%1”快捷键未能恢复，请在设置中更换组合键。").arg(label);
            }
        }
        if (next.language != previousLanguage) {
            installLanguage(previousLanguage);
            retranslate();
        }
        return error;
    };

    if (!startupError.isEmpty() && next.launchAtLogin != settings_.launchAtLogin)
        return rollback(startupError);
    if (!installLanguage(next.language))
        return rollback(tr("界面语言加载失败，请重新安装 EditHere。"));
    shortcutsApplied = true;
    // Unregister every changed shortcut before registering any so two actions can swap keys.
    for (auto *shortcut : previousShortcuts.keys())
        shortcut->stop();
    for (const auto &[id, label, shortcut, action] : globalShortcuts()) {
        if (previousShortcuts.contains(shortcut) &&
            !shortcut->start(next.shortcuts.value(id)) && !shortcut->unavailable()) {
            const auto details = shortcut->lastError();
            return rollback(details.isEmpty() ? tr("“%1”快捷键无法注册，请更换组合键。").arg(label)
                                               : label + " · " + details);
        }
    }

    QString error;
    if (startupError.isEmpty() && wasRegistered != next.launchAtLogin) {
        if (!setLaunchAtLoginEnabled(next.launchAtLogin, &error))
            return rollback(error);
        startupApplied = true;
    }
    if (!saveSettings(next, &error, settingsFile_))
        return rollback(error);

    if (shortcutsUnavailableOut)
        *shortcutsUnavailableOut = std::any_of(bindings.cbegin(), bindings.cend(),
            [](const auto &binding) { return binding.shortcut->unavailable(); });
    if (settings_.updateSource != next.updateSource || !next.checkUpdatesOnStartup)
        cancelStartupUpdate();
    settings_ = next;
    trayClickTimer_.stop();
    editor_.setPreferences(settings_);
    editor_.setShortcuts(settings_.shortcuts);
    for (auto *pin : pins_)
        pin->setShortcuts(settings_.shortcuts);
    applyTheme(settings_.theme);
    retranslate();
    return {};
}
void Controller::openSettingsDialog(bool updates, bool toolbar, const UpdateChecker::Result *release, bool ai) {
    trayClickTimer_.stop();
    if (capturing_ || QApplication::activeModalWidget())
        return;
    scheduleStartupUpdate();
    if (auto menu = tray_.contextMenu())
        menu->close();
    const auto bindings = globalShortcuts();
    QMap<GlobalShortcut *, QKeySequence> activeShortcuts;
    for (const auto &[id, label, shortcut, action] : bindings) {
        activeShortcuts.insert(shortcut, shortcut->sequence());
        shortcut->stop();
    }
    auto draft = settings_;
    QString startupReadError;
    const bool registered = launchAtLoginEnabled(&startupReadError);
    if (startupReadError.isEmpty())
        draft.launchAtLogin = registered;
    SettingsDialog dialog(draft, &editor_);
    dialog.setUpdateSourceHandler([this](const QString &source) {
        auto next = settings_;
        next.updateSource = source;
        QString error;
        if (!saveSettings(next, &error, settingsFile_)) return error;
        settings_.updateSource = source;
        cancelStartupUpdate();
        return QString();
    });
    const auto unavailableNotice = tr("当前桌面不支持全局快捷键。设置仍可保存；请使用托盘菜单，或在系统快捷键设置中绑定 EditHere --capture。");
    if (std::any_of(bindings.cbegin(), bindings.cend(),
                    [](const auto &binding) { return binding.shortcut->unavailable(); }))
        dialog.setGlobalShortcutNotice(unavailableNotice);
    dialog.setUpdatePreparationHandler([this] { return confirmUpdateExit(); });
    dialog.setUpdateExitConfirmation([this, &dialog] { return canExitForUpdate(&dialog); });
    bool updateStarted = false;
    connect(&dialog, &SettingsDialog::updateInstallStarted, &dialog, [&] { updateStarted = true; });
    dialog.setLaunchAtLoginNotice(startupReadError.isEmpty() ? launchAtLoginNotice() : startupReadError);
    // A language switch inside the dialog is applied live; the tray menu is not a
    // top-level widget, so it has to rebuild its own labels here.
    connect(&dialog, &SettingsDialog::languageApplied, this, &Controller::retranslate);
    bool guideRequested = false;
    connect(&dialog, &SettingsDialog::guideRequested, &dialog, [&] { guideRequested = true; });
    if (release)
        dialog.offerUpdate(*release);
    else if (updates)
        dialog.showUpdates(true);
    else if (toolbar)
        dialog.showToolbar();
    else if (ai)
        dialog.showAi();
    bool shortcutsUnavailable = false;
    dialog.setApplyHandler([this, &dialog, &shortcutsUnavailable, unavailableNotice](const AppSettings &next) {
        const auto error = applySettingsTransaction(next, &shortcutsUnavailable);
        if (error.isEmpty())
            dialog.setGlobalShortcutNotice(shortcutsUnavailable ? unavailableNotice : QString());
        return error;
    });
    const bool accepted = dialog.exec() == QDialog::Accepted;
    if (updateStarted) {
        exitForUpdate();
        return;
    }
    for (const auto &[id, label, shortcut, action] : globalShortcuts()) {
        const auto sequence = activeShortcuts.value(shortcut);
        if (!sequence.isEmpty() && shortcut->sequence().isEmpty() && settings_.shortcuts.value(id) == sequence &&
            !shortcut->start(sequence))
            tray_.showMessage("EditHere", tr("“%1”快捷键未能恢复，请在设置中更换组合键。").arg(label));
    }
    if (accepted) {
        if (shortcutsUnavailable) {
            diagnostics::write(diagnostics::Level::Warning, "settings.shortcuts", unavailableNotice);
            tray_.showMessage("EditHere", unavailableNotice);
        }
        const auto notice = launchAtLoginNotice();
        if (!notice.isEmpty()) tray_.showMessage(tr("EditHere 开机自启"), notice);
    }
    if (guideRequested)
        showGuide();
}
void Controller::showGuide() {
    trayClickTimer_.stop();
    if (capturing_ || QApplication::activeModalWidget())
        return;
    if (auto menu = tray_.contextMenu())
        menu->close();
    guidePending_ = false;
    if (useB2Ui_) {
        QString err;
        if (!hasSeenGuide(settingsFile_)) markGuideSeen(&err, settingsFile_);
        showCurrentWindow();
        return;
    }
    editor_.showGuide();
}
void Controller::start(bool demo, const QString &path, bool background, bool firstUse, bool openWindow) {
    if (openWindow && path.isEmpty()) {
        showCurrentWindow();
        return;
    }
    scheduleStartupUpdate();
#ifdef Q_OS_MACOS
    if (!tray_.isVisible())
        editor_.show();
#endif
#ifdef Q_OS_LINUX
    // GNOME may have no tray host. Keep a visible entry point in that case.
    if (QGuiApplication::platformName() != "offscreen" && !QSystemTrayIcon::isSystemTrayAvailable() && !background)
        editor_.show();
#endif
    guidePending_ = !useB2Ui_ && (guidePending_ || firstUse);
    if (useB2Ui_ && firstUse && !hasSeenGuide(settingsFile_)) {
        QString err;
        markGuideSeen(&err, settingsFile_);
    }
    if (!agentSessionId_.isEmpty()) {
        activate();
        return;
    }
    if (useB2Ui_) {
        if (!path.isEmpty()) {
            if (isVideoFile(path) || isVideoProjectFile(path)) {
                editor_.openFile(path);
            } else {
                try {
                    ensureB2Window()->openMediaPath(path);
                } catch (const std::exception &e) {
                    QMessageBox::warning(ensureB2Window(), tr("无法打开文件"), QString::fromUtf8(e.what()));
                }
            }
        } else if (!background) {
            if (demo) {
                ensureB2Window()->openCapturedDocument(fromImage(exampleImage(), "demo", QStringLiteral("Demo Page")));
            } else if (settings_.captureOnStartup && screenCaptureAllowed()) {
                capture();
            } else {
                showCurrentWindow();
            }
        }
        return;
    }
    if (!path.isEmpty())
        editor_.openFile(path);
    else if (demo)
        editor_.setDocument(fromImage(exampleImage(), "demo", tr("示例产品页面")));
    // A login launch stays in the tray, including before the first manual use.
    if (!background) {
        if (guidePending_)
            showGuide();
        else if (path.isEmpty() && !demo && settings_.captureOnStartup) {
            // A launch that cannot read the screen yet should not open with an error to
            // dismiss: the tray is enough, and the first capture asked for by hand says
            // what is missing. macOS grants screen recording per build and only to a
            // newly started process, so this is the ordinary state after an update.
            QString reason;
            if (screenCaptureAllowed(&reason))
                capture();
            else
                diagnostics::write(diagnostics::Level::Info, "startup.capture_skipped",
                                   "Screen capture is not available yet", {{"reason", reason}});
        }
    }
}
void Controller::cancelStartupUpdate() {
    pendingStartupUpdate_.reset();
    if (auto checker = findChild<UpdateChecker *>("startupUpdateChecker")) {
        checker->disconnect(this);
        checker->cancelCheck();
        checker->deleteLater();
    }
}
void Controller::scheduleStartupUpdate() {
    if (!agentSessionId_.isEmpty())
        return;
    if (!installationReceiptChecked_) {
        installationReceiptChecked_ = true;
        QTimer::singleShot(3000, this, [this] { readInstallationReceipt(); });
    }
    if (startupUpdateChecked_ || !settings_.checkUpdatesOnStartup)
        return;
    startupUpdateChecked_ = true;
    auto checker = new UpdateChecker(this);
    checker->setObjectName("startupUpdateChecker");
    checker->setSourcePreference(settings_.updateSource);
    connect(checker, &UpdateChecker::finished, this, [this, checker] {
        startupUpdateFinished(checker->lastResult());
        checker->deleteLater();
    });
    QTimer::singleShot(3000, checker, &UpdateChecker::check);
}
void Controller::startupUpdateFinished(const UpdateChecker::Result &result) {
    if (result.status != UpdateChecker::Available || !settings_.checkUpdatesOnStartup)
        return;
    pendingStartupUpdate_ = result;
    presentStartupUpdate();
}
void Controller::presentStartupUpdate() {
    if (!pendingStartupUpdate_)
        return;
    if (!settings_.checkUpdatesOnStartup) {
        pendingStartupUpdate_.reset();
        return;
    }
    auto version = pendingStartupUpdate_->tagName.trimmed();
    if (version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) version.remove(0, 1);
    const auto settingsPath = settingsFile_.isEmpty()
                                  ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                                        .filePath("settings.ini") : settingsFile_;
    QSettings persisted(settingsPath, QSettings::IniFormat);
    const auto skipKey = QStringLiteral("updates/skippedVersion");
    if (!version.isEmpty() && persisted.value(skipKey).toString() == version) {
        pendingStartupUpdate_.reset();
        return;
    }

    if (capturing_ || !agentSessionId_.isEmpty() || QApplication::activeModalWidget() || editor_.guideActive()) {
        QTimer::singleShot(500, this, &Controller::presentStartupUpdate);
        return;
    }
    const auto releaseSource = settings_.updateSource;
    const auto release = std::move(*pendingStartupUpdate_);
    pendingStartupUpdate_.reset();
    QWidget *parent = b2Window_ && b2Window_->isVisible() ? static_cast<QWidget *>(b2Window_.get()) : &editor_;
    QMessageBox prompt(QMessageBox::Information, tr("EditHere 更新"),
                       tr("发现新版本 %1。").arg(release.tagName), QMessageBox::NoButton, parent);
    prompt.setObjectName("startupUpdatePrompt");
    auto update = prompt.addButton(tr("查看更新"), QMessageBox::AcceptRole);
    auto skip = prompt.addButton(tr("跳过此版本"), QMessageBox::ActionRole);
    skip->setObjectName("skipStartupUpdateVersion");
    auto later = prompt.addButton(tr("稍后提醒"), QMessageBox::RejectRole);
    prompt.setDefaultButton(update);
    prompt.setEscapeButton(later);
    prompt.exec();
    if (!settings_.checkUpdatesOnStartup || releaseSource != settings_.updateSource)
        return;
    if (prompt.clickedButton() == skip && !version.isEmpty()) {
        persisted.setValue(skipKey, version);
        persisted.sync();
        if (persisted.status() != QSettings::NoError)
            diagnostics::write(diagnostics::Level::Warning, "updates.skip.persist", "Could not save the skipped update version");
    } else if (prompt.clickedButton() == update) {
        if (useB2Ui_) {
            showCurrentWindow();
            b2Window_->offerUpdate(release);
        } else {
            openSettingsDialog(true, false, &release);
        }
    }
}
void Controller::readInstallationReceipt(int retries) {
    // An explicit settings file keeps test/development instances isolated from
    // the normal application's persistent installer result.
    const auto isolatedRoot = settingsFile_.isEmpty()
                                  ? QString()
                                  : QDir(QFileInfo(settingsFile_).absolutePath()).filePath("installer-results");
    const auto target = QCoreApplication::applicationDirPath();
    if (UpdateChecker::installationInProgress(target, isolatedRoot)) {
        if (retries < 60)
            QTimer::singleShot(2000, this, [this, retries] { readInstallationReceipt(retries + 1); });
        return;
    }
    const auto path = isolatedRoot.isEmpty() ? UpdateChecker::installationResultPath()
                                            : QDir(isolatedRoot).filePath("last.json");
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 65536)
        return;
    const auto document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject())
        return;
    const auto receipt = document.object();
    if (UpdateChecker::installationResultMessage(receipt, target, QCoreApplication::applicationVersion()).isEmpty())
        return;
    const auto settingsPath = settingsFile_.isEmpty()
                                  ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                                        .filePath("settings.ini") : settingsFile_;
    QSettings persisted(settingsPath, QSettings::IniFormat);
    if (persisted.value("updates/seenInstallerResult").toString() == receipt.value("id").toString())
        return;
    pendingInstallationReceipt_ = receipt;
    presentInstallationReceipt();
}
void Controller::presentInstallationReceipt() {
    if (pendingInstallationReceipt_.isEmpty())
        return;
    if (capturing_ || !agentSessionId_.isEmpty() || QApplication::activeModalWidget() || editor_.guideActive()) {
        QTimer::singleShot(500, this, &Controller::presentInstallationReceipt);
        return;
    }
    const auto receipt = std::move(pendingInstallationReceipt_);
    pendingInstallationReceipt_ = {};
    const auto message = UpdateChecker::installationResultMessage(receipt, QCoreApplication::applicationDirPath(),
                                                                  QCoreApplication::applicationVersion());
    QMessageBox prompt(QMessageBox::Warning, tr("EditHere 安装结果"), message, QMessageBox::Ok, &editor_);
    prompt.setObjectName("installationResultPrompt");
    QStringList details;
    if (const auto value = receipt.value("log").toString(); !value.isEmpty())
        details.append(tr("安装日志：%1").arg(value));
    if (const auto value = receipt.value("journal").toString(); !value.isEmpty())
        details.append(tr("事务记录：%1").arg(value));
    if (const auto value = receipt.value("recovery").toString(); !value.isEmpty())
        details.append(tr("恢复目录：%1").arg(value));
    if (const auto value = receipt.value("stage").toString(); !value.isEmpty())
        details.append(tr("暂存目录：%1").arg(value));
    if (!details.isEmpty()) prompt.setDetailedText(details.join('\n'));
    prompt.exec();
    const auto settingsPath = settingsFile_.isEmpty()
                                  ? QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                                        .filePath("settings.ini") : settingsFile_;
    QSettings persisted(settingsPath, QSettings::IniFormat);
    persisted.setValue("updates/seenInstallerResult", receipt.value("id").toString());
    persisted.sync();
    if (persisted.status() != QSettings::NoError)
        diagnostics::write(diagnostics::Level::Warning, "updates.receipt", "Could not persist installer result acknowledgement.");
}
void Controller::raiseEditor() {
    if (useB2Ui_) {
        showCurrentWindow();
        return;
    }
    if (!editor_.hasDocument())
        return;
    if (editor_.isMinimized())
        editor_.setWindowState(editor_.windowState() & ~Qt::WindowMinimized);
    editor_.show();
    editor_.raise();
    editor_.activateWindow();
}
void Controller::activate() {
    trayClickTimer_.stop();
    scheduleStartupUpdate();
    if (useB2Ui_) {
        if (!agentSessionId_.isEmpty() || (b2Window_ && b2Window_->hasDocument()))
            showCurrentWindow();
        else
            capture();
        return;
    }
    if (guidePending_) {
        showGuide();
        return;
    }
    if (editor_.hasDocument())
        raiseEditor();
    else
        capture();
}
void Controller::capture() {
    scheduleStartupUpdate();
    beginCapture(false);
}
void Controller::beginCapture(bool fromTray, bool append, bool forAgent) {
    trayClickTimer_.stop();
    if (fromTray)
        scheduleStartupUpdate();
    if (agentCapturePending_ && !forAgent) return;
    if (!append && !agentSessionId_.isEmpty() && !forAgent) { activate(); return; }
    if (capturing_ || QApplication::activeModalWidget()) {
        if (agentCapturePending_ && !agentSessionId_.isEmpty()) {
            cancelAgentSession(agentSessionId_, "busy", "EditHere is busy with another request, capture or dialog.");
        }
        return;
    }
    if (guidePending_) {
        showGuide();
        return;
    }
    const auto foreground = captureForegroundWindow();
    editor_.dismissGuide();
    if (auto menu = tray_.contextMenu())
        menu->close();
    if ((!useB2Ui_ && !editor_.allowReplace()) ||
        (useB2Ui_ && !append && b2Window_ && b2Window_->startsNewWorkspaceOnCapture() && !b2Window_->allowReplace())) {
        if (agentCapturePending_ && !agentSessionId_.isEmpty()) {
            cancelAgentSession(agentSessionId_, "busy", "The current document has unsaved changes. Save or close it in EditHere, then retry.");
        }
        return;
    }
    capturing_ = true;
    appendCapture_ = append;
    captureForeground_ = fromTray ? 0 : foreground;
    // A new capture always starts on the screen, not on whatever was being browsed
    // before it.
    historyIndex_ = -1;
    editorWasVisible_ = editor_.isVisible();
    b2WasVisible_ = useB2Ui_ && b2Window_ && b2Window_->isVisible();
    if (b2Window_) b2Window_->hide();
    editor_.hide();
    const quint64 generation = ++captureGeneration_;
    QPointer<Controller> self(this);
    captureIo_.prepare(this, [self, generation, cursor = QCursor::pos()] {
        if (!self || !self->capturing_ || generation != self->captureGeneration_)
            return;
        self->captureIo_.grab([self, generation, cursor](QVector<ScreenFrame> frames, QString error) {
            if (!self || !self->capturing_ || generation != self->captureGeneration_)
                return;
            auto owner = self.data();
            if (frames.isEmpty()) {
                diagnostics::write(diagnostics::Level::Error, "capture.screens", error);
                owner->capturing_ = false;
                owner->restoreAfterCapture();
                if (owner->agentCapturePending_ && !owner->agentSessionId_.isEmpty()) {
                    owner->cancelAgentSession(owner->agentSessionId_, "capture_failed",
                                              error.isEmpty() ? QStringLiteral("Screen capture failed.") : error);
                    return;
                }
                QMessageBox::warning(&owner->editor_, tr("截图未完成"), error);
                return;
            }
            // An untargeted AI request opens the display under the pointer directly.
            // A portal may have already returned an authorized image without an origin.
            const bool portalSelection = frames.size() == 1 && frames.first().selectionComplete;
            if (owner->agentCapturePending_ || portalSelection) {
                const auto target = std::find_if(frames.cbegin(), frames.cend(), [cursor](const ScreenFrame &frame) {
                    return frame.logicalGeometry.contains(cursor);
                });
                if (!portalSelection && target == frames.cend() && !error.isEmpty()) {
                    // Never silently substitute another display when the requested one failed.
                    owner->cancelAgentSession(owner->agentSessionId_, "capture_failed", error);
                    return;
                }
                const auto &frame = target == frames.cend() ? frames.constFirst() : *target;
                owner->completeCapture(frame, frame.image.rect(), {}, frame.image);
                return;
            }
            if (!error.isEmpty()) {
                diagnostics::write(diagnostics::Level::Warning, "capture.screens", error);
                owner->tray_.showMessage(tr("部分屏幕无法截图"), error);
            }
            for (auto &frame : frames) {
                auto overlay = new Overlay(std::move(frame));
                overlay->setShortcuts(owner->settings_.shortcuts);
                owner->overlays_.append(overlay);
                connect(overlay, &Overlay::cancelled, owner, &Controller::cancelCapture);
                connect(overlay, &Overlay::selectionBegan, owner, [owner, overlay] {
                    for (auto other : owner->overlays_)
                        if (other != overlay)
                            other->resetSelection();
                });
                connect(overlay, &Overlay::accepted, owner,
                        [owner, overlay](QRect area, QVector<Candidate> candidates) {
                            owner->completeCapture(overlay, area, std::move(candidates));
                        });
                connect(overlay, &Overlay::copyRequested, owner,
                        [owner, overlay](QRect) { owner->copyRegion(overlay); });
                connect(overlay, &Overlay::pinRequested, owner,
                        [owner, overlay](QRect) { owner->pinRegion(overlay); });
                connect(overlay, &Overlay::saveRequested, owner,
                        [owner, overlay](QRect) { owner->saveRegion(overlay); });
                connect(overlay, &Overlay::ocrRequested, owner,
                        [owner, overlay](QRect, OcrLanguageMode language) {
                            owner->recognizeRegion(overlay, language);
                        });
                connect(overlay, &Overlay::scrollRequested, owner,
                        [owner, overlay](QRect) { owner->startScrollCapture(overlay); });
                connect(overlay, &Overlay::historyRequested, owner,
                        [owner](int index) { owner->openHistory(index); });
                connect(overlay, &Overlay::historyStepRequested, owner,
                        [owner](int delta) { owner->stepHistory(delta); });
                connect(overlay, &Overlay::styleRememberRequested, owner,
                        [owner](const CaptureStyle &style) { owner->rememberCaptureStyle(style); });
                owner->applyCaptureHistory(overlay);
                // The style and the recogniser language the user settled on last time
                // are what this capture starts from; that is what remembering them is
                // for.
                overlay->setStyle(owner->settings_.captureStyle);
                overlay->setOcrLanguage(owner->settings_.ocrLanguage);
                overlay->show();
                configureNativeWindow(overlay, true, false);
            }
            for (auto overlay : owner->overlays_)
                if (overlay->frame().logicalGeometry.contains(QCursor::pos())) {
                    overlay->raise();
                    overlay->activateWindow();
                    overlay->setFocus();
                    break;
                }
        });
    }, fromTray);
}
void Controller::restoreAfterCapture() {
    appendCapture_ = false;
    if (editorWasVisible_) {
        if (captureForeground_ || b2WasVisible_) {
            editor_.setAttribute(Qt::WA_ShowWithoutActivating, true);
            editor_.show();
            editor_.setAttribute(Qt::WA_ShowWithoutActivating, false);
        } else {
            // A visible empty editor is also a valid entry point after a
            // cancelled/failed capture. raiseEditor only handles documents.
            if (!editor_.hasDocument())
                editor_.show();
            raiseEditor();
        }
    }
    if (b2WasVisible_ && useB2Ui_)
        showCurrentWindow();
    restoreCaptureForegroundWindow(captureForeground_);
    captureForeground_ = 0;
}
void Controller::clearOverlays() {
    ++captureGeneration_;
    capturing_ = false;
    appendCapture_ = false;
    discardScrollRun();
    for (auto overlay : overlays_) {
        overlay->hide();
        overlay->deleteLater();
    }
    overlays_.clear();
}

void Controller::startScrollCapture(Overlay *source) {
    if (!source || scrollSource_ || source->selection().isEmpty())
        return;
    QString reason;
    if (!scrollIo_.supported(&reason)) {
        diagnostics::write(diagnostics::Level::Warning, "long_capture.support", reason);
        source->setCaptureNotice(reason);
        return;
    }
    const ScreenFrame &frame = source->frame();
    const QRect area = source->selection();
    // Screen captures carry native pixels and a native origin. Scaling a logical
    // desktop coordinate by one global DPI loses the origin on mixed-DPI screens.
    if (!frame.nativePixels || frame.nativeGeometry.size() != frame.image.size() ||
        !frame.image.rect().contains(area)) {
        source->setCaptureNotice(tr("只能对当前屏幕选区进行长截图，请重新截取屏幕。"));
        return;
    }
    if (area.height() < 120 || area.width() < 64) {
        source->setCaptureNotice(tr("长截图选区过小，请选择至少 64 × 120 px 的内容区域。"));
        return;
    }
    const QRect nativeRegion = area.translated(frame.nativeGeometry.topLeft());
    if (!scrollIo_.begin(frame, nativeRegion, &reason)) {
        diagnostics::write(diagnostics::Level::Error, "long_capture.begin", reason);
        source->setCaptureNotice(reason);
        return;
    }
    scrollRun_ = {};
    scrollRun_.capture = {{"source", "scroll"}, {"capturedAt", frame.capturedAt.isEmpty() ? timestamp() : frame.capturedAt}};
    for (const auto &window : frame.captureWindows) {
        if (!window.bounds.contains(area.center())) continue;
        if (!window.windowTitle.isEmpty()) scrollRun_.capture.insert("windowTitle", window.windowTitle.left(1000));
        if (!window.appName.isEmpty()) scrollRun_.capture.insert("appName", window.appName.left(1000));
        break;
    }
    scrollRun_.axis = settings_.scrollAxis;
    scrollRun_.nativeRegion = nativeRegion;
    diagnostics::write(diagnostics::Level::Info, "long_capture.begin", "Long capture started",
        {{"width", nativeRegion.width()}, {"height", nativeRegion.height()},
         {"axis", settings_.scrollAxis == Qt::Vertical ? "vertical" : "horizontal"},
         {"ultraLong", settings_.scrollUltraLong}});
    const double sx = double(frame.logicalGeometry.width()) / frame.image.width();
    const double sy = double(frame.logicalGeometry.height()) / frame.image.height();
    scrollRun_.logicalRegion = QRect(frame.logicalGeometry.topLeft() +
                                        QPoint(qRound(area.x() * sx), qRound(area.y() * sy)),
                                    QSize(qRound(area.width() * sx), qRound(area.height() * sy)));
    scrollSource_ = source;
    if (!scroller_)
        scroller_ = new ScrollCapture(this);
    scroller_->setUltraLong(settings_.scrollUltraLong);
    scroller_->begin({}, 1, scrollRun_.axis);
    scroller_->setAutoCrop(settings_.scrollAutoCrop);
    const quint64 generation = ++scrollGeneration_;
    // A frozen full-screen image cannot remain on top of a scrolling application.
    // Replace it with a hollow live frame and a separate preview/control panel.
    for (auto *overlay : overlays_) {
        overlay->setBusy(true);
        overlay->hide();
    }
    auto *shade = new ScrollCaptureShade(&editor_);
    scrollShade_ = shade;
    shade->setSelection(scrollRun_.logicalRegion, source->frame().logicalGeometry);
    shade->show();
    configureNativeWindow(shade, true);
    auto *region = new ScrollCaptureRegion(&editor_);
    scrollRegion_ = region;
    region->setSelection(scrollRun_.logicalRegion, source->frame().logicalGeometry);
    region->setState(true, scrollRun_.axis);
    region->moveHandle()->setEnabled(false);
    region->show();
    configureNativeWindow(region, true);
    connect(region, &ScrollCaptureRegion::regionChanged, this, &Controller::changeScrollRegion);
    connect(region, &ScrollCaptureRegion::dragStarted, this, [this] {
        if (!scrollSource_ || !scroller_) return;
        ++scrollGeneration_;
        scrollRun_.dragging = true;
        scrollRun_.held = {};
        // A pending capture may have hidden these surfaces. Keep the handle
        // alive throughout its mouse grab and sample only after it is released.
        if (scrollShade_) scrollShade_->show();
        if (scrollRegion_) {
            scrollRegion_->show();
            scrollRegion_->moveHandle()->show();
        }
        if (scrollProgress_) scrollProgress_->show();
    });
    connect(region, &ScrollCaptureRegion::dragFinished, this, [this] {
        if (!scrollSource_ || !scroller_ || !scrollRun_.dragging) return;
        scrollRun_.dragging = false;
        if (scrollRun_.paused) return;
        beginScrollSettle();
        readScrollFrame();
    });
    auto *progress = new ScrollCaptureProgress(&editor_);
    scrollProgress_ = progress;
    connect(progress, &ScrollCaptureProgress::positionChanged, region,
            &ScrollCaptureRegion::setHandlePosition);
    progress->setAxis(scrollRun_.axis);
    QString automaticReason;
    progress->setAutomaticSupport(scrollIo_.automaticSupported(&automaticReason), automaticReason);
    progress->setAutoCrop(settings_.scrollAutoCrop);
    progress->placeBeside(scrollRun_.logicalRegion, source->frame().logicalGeometry);
    progress->setSelectionSize(scrollRun_.nativeRegion.size());
    connect(progress, &ScrollCaptureProgress::stopRequested, this, &Controller::stopScrollCapture);
    connect(progress, &ScrollCaptureProgress::finishRequested, this, &Controller::finishScrollCapture);
    connect(progress, &ScrollCaptureProgress::cancelRequested, this, [this] { abortScrollCapture(); });
    connect(progress, &ScrollCaptureProgress::automaticChanged, this, &Controller::setAutoScrollCapture);
    connect(progress, &ScrollCaptureProgress::autoCropChanged, this, [this](bool enabled) {
        if (scroller_) scroller_->setAutoCrop(enabled);
    });
    connect(progress, &ScrollCaptureProgress::resumeRequested, this, &Controller::resumeScrollCapture);
    connect(progress, &ScrollCaptureProgress::directionRequested, this, &Controller::changeScrollDirection);
    connect(progress, &ScrollCaptureProgress::cropRequested, this, [this](bool end) {
        if (!scroller_ || !scroller_->hasProgress()) return;
        const bool trimmed = end ? scroller_->cropAfterViewport() : scroller_->cropBeforeViewport();
        if (trimmed && scrollProgress_) {
            scrollProgress_->clearCrop();
            showScrollProgress();
        }
    });
    connect(progress, &ScrollCaptureProgress::copyRequested, this, [this] { exportScrollCapture(0); });
    connect(progress, &ScrollCaptureProgress::saveRequested, this, [this] { exportScrollCapture(1); });
    connect(progress, &ScrollCaptureProgress::pinRequested, this, [this] { exportScrollCapture(2); });
    // The user scrolls the original application in the default mode. Preview
    // updates must not take keyboard focus away from that application.
    progress->setAttribute(Qt::WA_ShowWithoutActivating);
    progress->show();
    configureNativeWindow(progress, true);
    region->setHandlePosition(progress->moveHandlePosition());
    beginScrollSettle();
    QPointer<Controller> self(this);
    scrollIo_.prepare(this, [self, generation] {
        if (!self || generation != self->scrollGeneration_ || !self->scrollSource_)
            return;
        // A full-screen selection may leave no room for the controls. Hide them
        // while resolving the original target as well as while reading pixels.
        const bool overlaps = self->scrollProgress_ && !excludedFromCapture(self->scrollProgress_) &&
                              self->scrollProgress_->geometry().intersects(self->scrollRun_.logicalRegion);
        if (overlaps)
            self->scrollProgress_->hide();
        const auto resolveTarget = [self, generation, overlaps] {
            if (!self || generation != self->scrollGeneration_ || !self->scrollSource_)
                return;
            self->scrollRun_.target = self->scrollIo_.targetAt(self->scrollRun_.nativeRegion.center());
            if (!self->scrollRun_.target.window && !self->scrollRun_.target.captureSession) {
                self->abortScrollCapture(tr("找不到选区下可滚动的窗口，请重试。"));
                return;
            }
            if (self->scrollRun_.target.window && !self->scrollRun_.target.processId && self->scrollProgress_) {
                self->scrollRun_.automatic = false;
                self->scrollProgress_->setAutomatic(false);
                self->scrollProgress_->setAutomaticSupport(false,
                    tr("无法确认滚动窗口所属进程，请使用手动滚动。"));
            }
            if (self->scrollRegion_) self->scrollRegion_->moveHandle()->setEnabled(true);
            if (overlaps && self->scrollProgress_)
                self->scrollProgress_->show();
            if (self->scrollRun_.target.window)
                self->scrollIo_.focus(self->scrollRun_.target);
            self->readScrollFrame();
        };
        if (overlaps)
            QTimer::singleShot(35, self.data(), resolveTarget);
        else
            resolveTarget();
    });
}

void Controller::beginScrollSettle() {
    scrollRun_.held = {};
    scrollRun_.settleDeadline.start();
    const quint64 generation = scrollGeneration_;
    const quint64 round = ++scrollRun_.settleRound;
    armScrollTimeout(generation, round);
}

void Controller::armScrollTimeout(quint64 generation, quint64 round) {
    // The platform callback can fail to arrive. A separate watchdog keeps Stop
    // and Return usable and also prevents an old round from stopping a new one.
    const int remaining = qMax(1, scrollIo_.settleTimeoutMs - int(scrollRun_.settleDeadline.elapsed()));
    QTimer::singleShot(remaining, this, [this, generation, round] {
        if (generation == scrollGeneration_ && round == scrollRun_.settleRound &&
            scrollSource_ && !scrollRun_.paused) {
            if (scrollRun_.settleDeadline.elapsed() >= scrollIo_.settleTimeoutMs)
                pauseScrollCapture(scrollRun_.automatic
                                       ? tr("页面一直在变化，等待稳定画面超时。请暂停动画后重试。")
                                       : tr("画面采集超时，请返回选区重试。"));
            else
                armScrollTimeout(generation, round);
        }
    });
}

void Controller::stepScrollCapture() {
    if (!scrollSource_ || !scroller_ || !scroller_->running() || scrollRun_.paused || scrollRun_.dragging)
        return;
    beginScrollSettle();
    const quint64 generation = scrollGeneration_;
    const quint64 round = scrollRun_.settleRound;
    if (!scrollRun_.automatic) {
        // Stable, unchanged content is an idle page, not the end of a manual
        // capture. Each sampling round has its own watchdog; waiting for the
        // user to scroll has no deadline.
        QTimer::singleShot(kScrollManualSampleMs, this, [this, generation, round] {
            if (generation == scrollGeneration_ && round == scrollRun_.settleRound)
                readScrollFrame();
        });
        return;
    }
    // Chromium re-routes wheel messages through WindowFromPoint even when they
    // were addressed to its child HWND. Controls covering the region must leave
    // before input as well as before capture, or a successful send never scrolls.
    // Capture exclusion does not help here: the wheel follows window stacking.
    const bool hideProgress = scrollProgress_ && scrollProgress_->isVisible() &&
                              scrollProgress_->geometry().intersects(scrollRun_.logicalRegion);
    if (hideProgress)
        scrollProgress_->hide();
    const auto scroll = [this, generation, round, hideProgress] {
        if (generation != scrollGeneration_ || round != scrollRun_.settleRound ||
            !scrollSource_ || scrollRun_.paused || !scrollRun_.automatic)
            return;
        QString error;
        const bool sent = scrollIo_.step(scrollRun_.target, scrollRun_.nativeRegion.center(), 1, &error);
        if (hideProgress && scrollProgress_)
            scrollProgress_->show();
        if (!sent) {
            pauseScrollCapture(error.isEmpty() ? tr("目标窗口无法继续滚动。") : error);
            return;
        }
        QTimer::singleShot(160, this, [this, generation, round] {
            if (generation == scrollGeneration_ && round == scrollRun_.settleRound)
                readScrollFrame();
        });
    };
    if (hideProgress)
        QTimer::singleShot(35, this, scroll);
    else
        scroll();
}

void Controller::setAutoScrollCapture(bool automatic) {
    if (scrollRun_.axis == Qt::Horizontal) automatic = false;
    if (!scrollSource_ || scrollRun_.paused || scrollRun_.automatic == automatic)
        return;
    if (automatic) {
        QString reason;
        const bool knownOwner = !scrollRun_.target.window || scrollRun_.target.processId;
        if (!knownOwner) reason = tr("无法确认滚动窗口所属进程，请使用手动滚动。");
        if (!knownOwner || !scrollIo_.automaticSupported(&reason)) {
            if (scrollProgress_) {
                scrollProgress_->setAutomaticSupport(false, reason);
                scrollProgress_->setNotice(reason);
            }
            return;
        }
    }
    scrollRun_.automatic = automatic;
    scrollRun_.unchanged = 0;
    if (scrollProgress_) {
        scrollProgress_->setAutomatic(automatic);
        if (scroller_ && scroller_->running())
            showScrollProgress();
    }
    // During preparation the first frame still needs to be accepted. Later
    // toggles invalidate any pending frame and wheel timer before starting the
    // next round, while retaining the already stitched pixels.
    if (!scrollRun_.initial) {
        ++scrollRun_.settleRound;
        if (scrollProgress_)
            scrollProgress_->show();
        if (scrollShade_) scrollShade_->show();
        if (scrollRegion_) {
            scrollRegion_->show();
            scrollRegion_->moveHandle()->show();
        }
        if (!automatic)
            scrollIo_.focus(scrollRun_.target);
        stepScrollCapture();
    }
}

void Controller::readScrollFrame() {
    if (!scrollSource_ || scrollRun_.paused || scrollRun_.dragging)
        return;
    const quint64 generation = scrollGeneration_;
    const quint64 round = scrollRun_.settleRound;
    // On Windows the shade and running frame have native holes around sampled
    // pixels. Keep them visible without display affinity: toggling a screen-sized
    // shade on every sample causes flashing. Other backends (notably Wayland)
    // may not support bounding masks, so retain their existing capture fallback.
    const bool hideProgress = scrollProgress_ && scrollProgress_->isVisible() &&
                              !excludedFromCapture(scrollProgress_) &&
                              scrollProgress_->geometry().intersects(scrollRun_.logicalRegion);
    QPointer<QWidget> preview = scrollProgress_ ? scrollProgress_->findChild<QWidget *>("scrollPreviewArea") : nullptr;
    const bool hidePreview = preview && preview->isVisible() && !excludedFromCapture(preview) &&
                             preview->geometry().intersects(scrollRun_.logicalRegion);
    QPointer<QWidget> cropMenu = scrollProgress_ ? scrollProgress_->findChild<QWidget *>("scrollCropMenu") : nullptr;
    const bool hideCropMenu = cropMenu && cropMenu->isVisible() &&
                             (hideProgress || (!excludedFromCapture(cropMenu) &&
                              cropMenu->geometry().intersects(scrollRun_.logicalRegion)));
    QPointer<QWidget> handle = scrollRegion_ ? scrollRegion_->moveHandle() : nullptr;
    const bool hideHandle = handle && handle->isVisible() && !excludedFromCapture(handle) &&
                            handle->geometry().intersects(scrollRun_.logicalRegion);
    QPointer<ScrollCaptureRegion> region = scrollRegion_;
    QPointer<ScrollCaptureShade> shade = scrollShade_;
#ifdef Q_OS_WIN
    const bool hideRegion = false, hideShade = false;
#else
    const bool hideRegion = region && region->isVisible() && !excludedFromCapture(region);
    const bool hideShade = shade && shade->isVisible() && !excludedFromCapture(shade);
#endif
    const bool restoreHandle = handle && handle->isVisible() && (hideHandle || hideRegion);
    if (hideProgress)
        scrollProgress_->hide();
    if (hidePreview) preview->hide();
    if (hideCropMenu) cropMenu->hide();
    if (hideHandle) handle->hide();
    if (hideRegion) region->hide();
    if (hideShade) shade->hide();
    const bool hideControls = hideProgress || hidePreview || hideCropMenu || hideHandle || hideRegion || hideShade;
    if (hideControls && !scrollRun_.captureFallbackLogged) {
        scrollRun_.captureFallbackLogged = true;
        diagnostics::write(diagnostics::Level::Info, "long_capture.controls_fallback",
            "Capture surfaces require temporary hiding",
            {{"toolbar", hideProgress}, {"preview", hidePreview}, {"cropMenu", hideCropMenu},
             {"handle", hideHandle}, {"frame", hideRegion}, {"shade", hideShade},
             {"automatic", scrollRun_.automatic}});
    }
    scrollIo_.prepareFrame();
    QPointer<Controller> self(this);
    const auto read = [self, generation, round, hideProgress, hidePreview, hideCropMenu, hideRegion, hideShade, restoreHandle, preview, cropMenu, handle, region, shade] {
        if (!self || generation != self->scrollGeneration_ || round != self->scrollRun_.settleRound ||
            !self->scrollSource_)
            return;
        const auto target = self->scrollIo_.targetAt(self->scrollRun_.nativeRegion.center());
        if (target.window != self->scrollRun_.target.window ||
            target.processId != self->scrollRun_.target.processId ||
            target.captureSession != self->scrollRun_.target.captureSession) {
            self->pauseScrollCapture(tr("原滚动窗口已关闭、移动或被遮挡，请返回选区重试。"));
            return;
        }
        self->scrollIo_.grab(self->scrollRun_.nativeRegion,
                            [self, generation, round, hideProgress, hidePreview, hideCropMenu, hideRegion, hideShade, restoreHandle, preview, cropMenu, handle, region, shade](QImage grabbed, QString error) {
            if (!self || generation != self->scrollGeneration_ || round != self->scrollRun_.settleRound ||
                !self->scrollSource_)
                return;
            if (hideProgress && self->scrollProgress_)
                self->scrollProgress_->show();
            if (hidePreview && preview) preview->show();
            if (hideCropMenu && cropMenu) cropMenu->show();
            if (hideShade && shade) shade->show();
            if (hideRegion && region) region->show();
            if (restoreHandle && handle) handle->show();
            if (!error.isEmpty() || grabbed.isNull() || grabbed.size() != self->scrollRun_.nativeRegion.size()) {
                self->pauseScrollCapture(error.isEmpty() ? tr("屏幕选区采集失败，请重新选择区域。") : error);
                return;
            }
            // Continuous manual scrolling can keep producing valid frames for
            // longer than the settling timeout. Every delivered frame restarts
            // the manual deadline, so only a missing capture callback can trip
            // the watchdog armed by beginScrollSettle; automatic capture keeps
            // its original still-page deadline.
            const bool automatic = self->scrollRun_.automatic;
            if (!automatic)
                self->scrollRun_.settleDeadline.restart();
            if (automatic && self->scrollRun_.settleDeadline.elapsed() >= self->scrollIo_.settleTimeoutMs) {
                self->pauseScrollCapture(tr("页面一直在变化，等待稳定画面超时。请暂停动画后重试。"));
                return;
            }
            if (!self->scrollRun_.held.isNull() &&
                frameDifference(self->scrollRun_.held, grabbed) <= kScrollStableDifference) {
                self->placeScrollFrame(grabbed);
                return;
            }
            // While the user keeps scrolling, an exact continuation is appended
            // at once so the preview follows; a still frame later confirms it.
            if (!self->scrollRun_.automatic && !self->scrollRun_.initial && !self->scrollRun_.held.isNull() &&
                self->scroller_ && self->scroller_->takeMoving(grabbed)) {
                self->scrollRun_.mismatched = false;
                self->showScrollProgress();
            }
            self->scrollRun_.held = std::move(grabbed);
            QTimer::singleShot(self->scrollRun_.automatic ? 100 : kScrollManualSampleMs, self.data(),
                               [self, generation, round] {
                if (self && generation == self->scrollGeneration_ && round == self->scrollRun_.settleRound)
                    self->readScrollFrame();
            });
        });
    };
    if (hideControls)
        QTimer::singleShot(35, this, read);
    else
        read();
}

void Controller::placeScrollFrame(const QImage &frame) {
    if (!scrollSource_ || !scroller_ || scrollRun_.paused)
        return;
    ++scrollRun_.settleRound;
    if (scrollRun_.initial) {
        scrollRun_.initial = false;
        if (!scroller_->begin(frame, 1, scrollRun_.axis)) {
            abortScrollCapture(tr("长截图选区超过图像上限，请缩小区域后重试。"));
            return;
        }
        showScrollProgress();
        stepScrollCapture();
        return;
    }
    const auto outcome = scroller_->take(frame);
    if (outcome == ScrollCapture::Outcome::Added) {
        scrollRun_.unchanged = 0;
        scrollRun_.mismatched = false;
        showScrollProgress();
        if (scroller_->atLimit()) {
            pauseScrollCapture(tr("已达长截图上限，可以完成已拼接的部分。"));
            return;
        }
    } else if (outcome == ScrollCapture::Outcome::Repeat) {
        scrollRun_.mismatched = false;
        showScrollProgress();
        if (scrollRun_.automatic && ++scrollRun_.unchanged >= 2) {
            if (scroller_->frames() > 0)
                finishScrollCapture();
            else
                abortScrollCapture(tr("内容没有产生可拼接的滚动，请选择可滚动的内容区域。"));
            return;
        }
    } else if (scroller_->atLimit() || scrollRun_.automatic) {
        pauseScrollCapture(scroller_->atLimit() ? tr("已达长截图上限，可以完成已拼接的部分。")
                                              : tr("无法匹配相邻画面，采集已停止。可完成已有部分或返回选区重试。"));
        return;
    } else {
        // A manual scroll can outrun sampling and leave no shared rows. The user
        // can scroll back a little; the stitch resumes from the last good frame.
        scrollRun_.mismatched = true;
        diagnostics::write(diagnostics::Level::Warning, "long_capture.match", "No overlap with previous frame",
            {{"frames", scroller_->frames()}, {"width", scroller_->size().width()}, {"height", scroller_->size().height()}});
        scrollRun_.notice = tr("滚动过快，新画面与已拼接部分没有重叠。\n请稍微往回滚动，对上后会继续拼接。");
        if (scrollProgress_)
            scrollProgress_->setNotice(scrollRun_.notice);
        showScrollProgress();
    }
    stepScrollCapture();
}

void Controller::showScrollProgress() {
    if (!scrollProgress_ || !scroller_)
        return;
    const QRect source = scrollProgress_->previewSourceRect(scroller_->size(), scroller_->viewportRect(),
                                                           scrollRun_.axis, scroller_->originOffset());
    scrollProgress_->setProgress(scroller_->previewRegion(source, scrollProgress_->previewWidth()), scroller_->frames(),
                                 scroller_->size(), scroller_->viewportRect(), scroller_->matched(), scrollRun_.axis, source);
    if (scrollRun_.mismatched)
        scrollProgress_->setNotice(scrollRun_.notice);
}

void Controller::pauseScrollCapture(const QString &message, bool allowEmpty) {
    if (!scrollSource_)
        return;
    diagnostics::write(diagnostics::Level::Info, "long_capture.pause", message,
        {{"frames", scroller_ ? scroller_->frames() : 0}, {"automatic", scrollRun_.automatic},
         {"width", scroller_ ? scroller_->size().width() : 0}, {"height", scroller_ ? scroller_->size().height() : 0}});
    if (!scroller_ || (scroller_->frames() == 0 && (!allowEmpty || scrollRun_.initial))) {
        abortScrollCapture(message);
        return;
    }
    ++scrollGeneration_;
    scrollRun_.paused = true;
    scroller_->pause();
    if (scrollShade_) scrollShade_->show();
    if (scrollRegion_) {
        scrollRegion_->setState(false, scrollRun_.axis);
        scrollRegion_->show();
        scrollRegion_->moveHandle()->show();
    }
    if (scrollProgress_) {
        scrollProgress_->setStopped(message);
        scrollProgress_->show();
        scrollProgress_->raise();
        scrollProgress_->activateWindow();
        scrollProgress_->setFocus();
    }
}

void Controller::stopScrollCapture() {
    if (!scrollSource_ || !scroller_) return;
    if (!scrollRun_.target.window && !scrollRun_.target.captureSession) {
        abortScrollCapture();
        return;
    }
    ++scrollGeneration_;
    scrollRun_.paused = true;
    scrollRun_.automatic = false;
    scrollRun_.initial = true;
    scrollRun_.mismatched = false;
    scrollRun_.held = {};
    scroller_->begin({}, 1, scrollRun_.axis);
    if (scrollShade_) scrollShade_->show();
    if (scrollRegion_) {
        scrollRegion_->setState(false, scrollRun_.axis);
        scrollRegion_->show();
        scrollRegion_->moveHandle()->show();
    }
    if (scrollProgress_) {
        scrollProgress_->setProgress({}, 0, {}, {}, true, scrollRun_.axis);
        scrollProgress_->setSelectionSize(scrollRun_.nativeRegion.size());
        scrollProgress_->setStopped(tr("已停止截图，可调整选区后重新开始。"));
        scrollProgress_->show();
    }
}

void Controller::resumeScrollCapture() {
    if (!scrollSource_ || !scroller_ || !scrollRun_.paused) return;
    ++scrollGeneration_;
    scrollRun_.paused = false;
    scrollRun_.automatic = false;
    scrollRun_.mismatched = false;
    scrollRun_.unchanged = 0;
    if (!scrollRun_.initial) scroller_->resume();
    if (scrollShade_) scrollShade_->show();
    if (scrollRegion_) {
        scrollRegion_->setState(true, scrollRun_.axis);
        scrollRegion_->show();
        scrollRegion_->moveHandle()->show();
    }
    if (scrollProgress_) scrollProgress_->setRunning(scrollRun_.axis);
    if (scrollProgress_) scrollProgress_->show();
    if (!scrollRun_.initial) showScrollProgress();
    if (scrollRun_.target.window) scrollIo_.focus(scrollRun_.target);
    beginScrollSettle();
    readScrollFrame();
}

void Controller::changeScrollDirection() {
    if (!scrollSource_ || !scroller_) return;
    const bool prepared = scrollRun_.target.window || scrollRun_.target.captureSession;
    // The direction control is available while native capture preparation is
    // pending. Keep that callback alive; it resolves the original window before
    // sampling the first viewport using the newly selected axis.
    if (prepared) ++scrollGeneration_;
    scrollRun_.axis = scrollRun_.axis == Qt::Vertical ? Qt::Horizontal : Qt::Vertical;
    scrollRun_.automatic = false;
    scrollRun_.paused = false;
    scrollRun_.initial = true;
    scrollRun_.mismatched = false;
    scrollRun_.unchanged = 0;
    scroller_->begin({}, 1, scrollRun_.axis);
    if (scrollShade_) scrollShade_->show();
    if (scrollRegion_) {
        scrollRegion_->setState(true, scrollRun_.axis);
        scrollRegion_->show();
        scrollRegion_->moveHandle()->show();
    }
    scrollProgress_->setRunning(scrollRun_.axis);
    scrollProgress_->show();
    scrollProgress_->setProgress({}, 0, {}, {}, true, scrollRun_.axis);
    scrollProgress_->setSelectionSize(scrollRun_.nativeRegion.size());
    scrollProgress_->setNotice(tr("已切换截图方向，从当前画面重新开始。"));
    if (!prepared) return;
    beginScrollSettle();
    readScrollFrame();
}

void Controller::changeScrollRegion(const QRect &logicalRegion) {
    if (!scrollSource_ || !scroller_ || logicalRegion.isEmpty()) return;
    const auto &frame = scrollSource_->frame();
    const double sx = double(frame.image.width()) / frame.logicalGeometry.width();
    const double sy = double(frame.image.height()) / frame.logicalGeometry.height();
    const QPoint local = logicalRegion.topLeft() - frame.logicalGeometry.topLeft();
    const bool resized = logicalRegion.size() != scrollRun_.logicalRegion.size();
    // A logical rectangle is only a rounded display of the native selection.
    // At 150%/200%, converting its size back can add or lose one pixel. A move
    // must retain the exact original dimensions, including its unchanged axis.
    QPoint origin = frame.nativeGeometry.topLeft() + QPoint(qRound(local.x() * sx), qRound(local.y() * sy));
    QSize size = resized ? QSize(qRound(logicalRegion.width() * sx), qRound(logicalRegion.height() * sy))
                         : scrollRun_.nativeRegion.size();
    if (logicalRegion.left() == scrollRun_.logicalRegion.left()) origin.setX(scrollRun_.nativeRegion.left());
    if (logicalRegion.top() == scrollRun_.logicalRegion.top()) origin.setY(scrollRun_.nativeRegion.top());
    origin.setX(std::clamp(origin.x(), frame.nativeGeometry.left(), frame.nativeGeometry.right() + 1 - size.width()));
    origin.setY(std::clamp(origin.y(), frame.nativeGeometry.top(), frame.nativeGeometry.bottom() + 1 - size.height()));
    const QRect native(origin, size);
    ++scrollGeneration_;
    scrollRun_.logicalRegion = logicalRegion;
    scrollRun_.nativeRegion = native;
    if (scrollShade_) {
        scrollShade_->setSelection(logicalRegion, frame.logicalGeometry);
        scrollShade_->show();
    }
    if (scrollRegion_) scrollRegion_->show();
    if (scrollProgress_) {
        scrollProgress_->placeBeside(logicalRegion, frame.logicalGeometry);
        const QRect crop = scrollProgress_->croppedRect();
        const QSize resultSize = resized || scroller_->size().isEmpty() ? native.size()
                                 : crop.isEmpty() ? scroller_->size() : crop.size();
        scrollProgress_->setSelectionSize(resultSize);
        if (scrollRegion_) scrollRegion_->setHandlePosition(scrollProgress_->moveHandlePosition());
    }
    scrollRun_.mismatched = false;
    scrollRun_.unchanged = 0;
    if (resized) {
        scroller_->begin({}, 1, scrollRun_.axis);
        scrollRun_.initial = true;
        scrollProgress_->setProgress({}, 0, {}, {}, true, scrollRun_.axis);
        scrollProgress_->setNotice(tr("选区尺寸已调整，点击开始从新选区采集。"));
    }
    if (!scrollRun_.paused && !scrollRun_.dragging) {
        if (scrollRegion_) scrollRegion_->moveHandle()->show();
        scrollProgress_->show();
        beginScrollSettle();
        readScrollFrame();
    }
}

QImage Controller::scrollResult() const {
    if (!scroller_ || !scroller_->hasProgress()) return {};
    const QImage image = scroller_->picture();
    const QRect crop = scrollProgress_ ? scrollProgress_->croppedRect().intersected(image.rect()) : image.rect();
    return crop.isEmpty() || crop == image.rect() ? image : image.copy(crop);
}

void Controller::exportScrollCapture(int action) {
    if (action < 0 || action > 2 || !scroller_ || !scroller_->hasProgress() || !scrollSource_) return;
    if (!scroller_->fitsImageLimits()) {
        if (action != 1) return;
        if (!scrollRun_.paused) pauseScrollCapture(tr("采集已暂停，正在保存长截图。"));
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
        const QString filename = QStringLiteral("EditHere-%1.png")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
        QString path = QDir(folder).filePath(filename);
        if (scrollShade_) scrollShade_->hide();
        if (scrollProgress_) scrollProgress_->hide();
        if (scrollRegion_) scrollRegion_->hide();
        const auto generation = captureGeneration_;
        path = QFileDialog::getSaveFileName(&editor_, tr("保存长截图"), path, tr("PNG 图像 (*.png)"));
        if (generation != captureGeneration_) return;
        if (scrollShade_) scrollShade_->show();
        if (scrollRegion_) scrollRegion_->show();
        if (scrollProgress_) scrollProgress_->show();
        if (path.isEmpty()) return;
        if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".png");
        QString error;
        if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !scroller_->savePng(path, &error)) {
            diagnostics::write(diagnostics::Level::Error, "long_capture.save", error.isEmpty() ? "Unable to create save directory" : error);
            if (scrollProgress_) scrollProgress_->setNotice(error.isEmpty() ? tr("无法创建保存目录。") : error);
            return;
        }
        tray_.showMessage(QStringLiteral("EditHere"), tr("已保存 %1").arg(path));
        cancelCapture();
        return;
    }
    const QImage picture = scrollResult();
    if (picture.isNull() || !scrollSource_) return;
    const QRect selection = scrollRun_.nativeRegion.translated(-scrollSource_->frame().nativeGeometry.topLeft());
    if (action == 1) {
        if (!scrollRun_.paused) pauseScrollCapture(tr("采集已暂停，正在保存长截图。"));
        if (scrollProgress_) scrollProgress_->hide();
        if (scrollRegion_) scrollRegion_->hide();
        if (scrollShade_) scrollShade_->hide();
        const auto generation = captureGeneration_;
        const bool saved = saveImage(picture);
        if (generation != captureGeneration_) return;
        if (!saved) {
            if (scrollShade_) scrollShade_->show();
            if (scrollRegion_) scrollRegion_->show();
            if (scrollProgress_) scrollProgress_->show();
            return;
        }
    } else if (action == 0) {
        QApplication::clipboard()->setImage(picture);
    } else if (action == 2) {
        pinImage(picture, scrollRun_.logicalRegion);
    }
    remember(picture, selection);
    cancelCapture();
}

void Controller::finishScrollCapture() {
    if (!scrollSource_ || !scroller_ || scroller_->frames() == 0)
        return;
    const QImage picture = scrollResult();
    const QRect selection = scrollRun_.nativeRegion.translated(-scrollSource_->frame().nativeGeometry.topLeft());
    if (picture.isNull())
        return;
    try {
        const bool appendToB2 = useB2Ui_ && appendCapture_;
        auto doc = fromImage(picture, "scroll", appendToB2 ? QStringLiteral("Scroll Capture") : tr("长截图"));
        doc.capture = scrollRun_.capture; doc.createdAt = doc.capture["capturedAt"].toString();
        // Long screenshots carry the exact stitched pixels. Decorations can push
        // an image at the capture limit beyond the editor's supported dimensions.
        remember(picture, selection);
        if (appendToB2 || agentCapturePending_) {
            openCaptureDocument(std::move(doc));
        } else {
            clearOverlays();
            editor_.setDocument(std::move(doc));
            raiseEditor();
        }
        captureForeground_ = 0;
    } catch (const std::exception &error) {
        abortScrollCapture(QString::fromUtf8(error.what()));
    }
}

void Controller::discardScrollRun(bool retainScreenSession) {
    ++scrollGeneration_;
    scrollIo_.end(retainScreenSession);
    // Release accepted slices after completion or cancellation. The editor owns
    // its final image; a paused run alone keeps the extra viewport data alive.
    delete scroller_;
    scroller_ = nullptr;
    if (scrollRegion_) {
        scrollRegion_->hide();
        scrollRegion_->deleteLater();
        scrollRegion_ = nullptr;
    }
    if (scrollShade_) {
        scrollShade_->hide();
        scrollShade_->deleteLater();
        scrollShade_ = nullptr;
    }
    if (scrollProgress_) {
        scrollProgress_->hide();
        scrollProgress_->deleteLater();
        scrollProgress_ = nullptr;
    }
    scrollSource_ = nullptr;
    scrollRun_ = {};
}

void Controller::abortScrollCapture(const QString &message) {
    diagnostics::write(message.isEmpty() ? diagnostics::Level::Info : diagnostics::Level::Warning,
                       "long_capture.abort", message.isEmpty() ? "Long capture cancelled" : message);
    QPointer<Overlay> source = scrollSource_;
    discardScrollRun(true);
    if (!source)
        return;
    for (auto *overlay : overlays_) {
        overlay->setBusy(false);
        overlay->show();
        configureNativeWindow(overlay, true, false);
    }
    source->setCaptureNotice(message);
    source->raise();
    source->activateWindow();
    source->setFocus();
}
void Controller::cancelCapture() {
    clearOverlays();
    restoreAfterCapture();
    if (agentCapturePending_ && !agentSessionId_.isEmpty()) {
        cancelAgentSession(agentSessionId_, "cancelled", "Capture ended without entering the AI annotation editor.");
    }
}
void Controller::remember(const QImage &image, const QRect &selection) {
    // The recent captures and the recent selections are what the history is for, and
    // neither is worth keeping if it could not be written.
    history_.add(image);
    history_.rememberSelection(selection);
}
void Controller::applyCaptureHistory(Overlay *overlay) {
    // The labels are built when a capture starts rather than kept around, so a picture
    // that has since left the cache is shown as missing instead of being offered as if
    // it were still there.
    QStringList labels;
    const int entries = std::min(history_.count(), kHistoryMenuEntries);
    for (int index = 0; index < entries; ++index) {
        const QImage picture = history_.at(index);
        labels.append(picture.isNull()
                          ? tr("第 %1 张 · 已不在缓存里").arg(index + 1)
                          : tr("第 %1 张 · %2 × %3").arg(index + 1).arg(picture.width()).arg(
                                picture.height()));
    }
    overlay->setHistory(labels, historyIndex_);
    overlay->setSelections(history_.selections());
}

void Controller::stepHistory(int delta) {
    const int entries = std::min(history_.count(), kHistoryMenuEntries);
    if (entries == 0 || overlays_.isEmpty() || delta == 0)
        return;
    // Index -1 is the screen; the captures run backwards from it, newest first.
    int next = delta < 0 ? historyIndex_ + 1 : historyIndex_ - 1;
    if (next >= entries || (next < 0 && delta > 0 && historyIndex_ < 0))
        return;
    QImage picture;
    if (next >= 0) {
        picture = history_.at(next);
        if (picture.isNull()) {
            // A capture that has since left the cache is skipped rather than shown as
            // an empty window.
            tray_.showMessage(QStringLiteral("EditHere"), tr("这张截图已经不在缓存里了。"));
            return;
        }
    }
    historyIndex_ = next;
    for (auto overlay : overlays_) {
        overlay->showHistoryPicture(picture);
        overlay->setHistoryIndex(next);
    }
}

void Controller::rememberCaptureStyle(const CaptureStyle &style) {
    settings_.captureStyle = style;
    QString error;
    if (!saveSettings(settings_, &error, settingsFile_)) {
        diagnostics::write(diagnostics::Level::Error, "settings.capture_style", error);
        tray_.showMessage(QStringLiteral("EditHere"), error);
        return;
    }
    tray_.showMessage(QStringLiteral("EditHere"), tr("已记住这个样式，以后每次截图都从这里开始。"));
}
void Controller::openHistory(int index) {
    const QImage picture = history_.at(index);
    if (picture.isNull()) {
        tray_.showMessage(QStringLiteral("EditHere"), tr("这张截图已经不在缓存里了。"));
        return;
    }
    clearOverlays();
    if (agentCapturePending_)
        cancelAgentSession(agentSessionId_, "cancelled", "User opened capture history instead of annotating the screenshot.");
    try {
        editor_.setDocument(fromImage(picture, "history", tr("历史截图")));
    } catch (const std::exception &error) {
        restoreAfterCapture();
        diagnostics::write(diagnostics::Level::Error, "capture.history", QString::fromUtf8(error.what()));
        QMessageBox::warning(&editor_, tr("无法打开历史截图"), QString::fromUtf8(error.what()));
    }
}
void Controller::uncoverForDialog() {
    // A file dialog is a window of its own, and the capture window covers every screen
    // it was taken over, so it steps aside for as long as the dialog is up.
    for (auto overlay : overlays_)
        overlay->hide();
}
void Controller::recoverAfterDialog() {
    for (auto overlay : overlays_) {
        overlay->show();
        configureNativeWindow(overlay, true, false);
    }
}
void Controller::copyRegion(Overlay *source) {
    const QImage picture = source->selectionImage();
    if (!picture.isNull()) {
        QApplication::clipboard()->setImage(picture);
        remember(picture, source->selection());
    }
    cancelCapture();
}
void Controller::pinRegion(Overlay *source) {
    const QImage bare = source->selectionContent();
    const CaptureStyle style = source->style();
    const QImage picture = composeCapture(bare, style);
    if (!picture.isNull()) {
        remember(picture, source->selection());
        // A region taken straight off the screen goes back on top of the very thing it
        // shows; that is what makes a pin read as "the same thing, held still" rather
        // than as another window that happens to be in the way.
        auto *pinned = pinImage(picture, source->placementFor(picture.size()));
        if (pinned != nullptr) {
            // The pin shows the halo; the editor gets the screenshot inside it. Without
            // this the canvas would grow by the shadow on every side the moment
            // annotating became the default thing to do with a capture.
            pinned->setDecoration(style.shadowRadius());
            // Kept as well, so the shadow can be switched off again from the pin's own
            // menu instead of being baked into the pixels for good.
            pinned->setUndecorated(bare, style);
        }
    }
    cancelCapture();
}
void Controller::saveRegion(Overlay *source) {
    const QImage picture = source->selectionImage();
    if (picture.isNull())
        return;
    const auto generation = captureGeneration_;
    const QRect selection = source->selection();
    uncoverForDialog();
    const bool saved = saveImage(picture);
    if (generation != captureGeneration_) return;
    if (saved) {
        // The region was kept, so it is worth keeping it in the history too.
        remember(picture, selection);
        cancelCapture();
        return;
    }
    // Nothing was written, which means the user changed their mind: the region comes
    // back rather than being thrown away.
    recoverAfterDialog();
}
void Controller::recognizeRegion(Overlay *source, OcrLanguageMode language) {
    // Keep edits to the pixels while leaving the border and shadow out of OCR.
    const QImage picture = source->selectionContent();
    if (picture.isNull())
        return;
    remember(picture, source->selection());
    cancelCapture();
    recognize(picture, language);
}
void Controller::pinClipboard() {
    if (capturing_ || QApplication::activeModalWidget())
        return;
    if (auto menu = tray_.contextMenu())
        menu->close();
    if (!pinImage(QApplication::clipboard()->image()))
        tray_.showMessage("EditHere", tr("剪贴板中没有图片。"));
}
void Controller::togglePins() {
    const bool show = std::none_of(pins_.cbegin(), pins_.cend(), [](auto *pin) { return pin->isVisible(); });
    for (auto *pin : pins_)
        pin->setVisible(show);
}
PinnedImageWindow *Controller::pinImage(const QImage &image, QRect placement) {
    if (image.isNull())
        return nullptr;
    auto *window = new PinnedImageWindow(image, placement);
    window->setShortcuts(settings_.shortcuts);
    pins_.append(window);
    // A pin owns itself: the window has no parent, so the only thing that ever ends it
    // is the list dropping it.
    connect(window, &PinnedImageWindow::closed, this, [this](PinnedImageWindow *which) {
        pins_.removeAll(which);
        which->deleteLater();
    });
    connect(window, &PinnedImageWindow::copyRequested, this, [this](const QImage &picture) {
        QApplication::clipboard()->setImage(picture);
    });
    connect(window, &PinnedImageWindow::saveRequested, this, [this](const QImage &picture) { saveImage(picture); });
    connect(window, &PinnedImageWindow::ocrRequested, this,
            [this](const QImage &picture) { recognize(picture, settings_.ocrLanguage); });
    connect(window, &PinnedImageWindow::annotateRequested, this, [this](const QImage &picture) {
        // Pinning a picture is a way to park it; annotating it is why it was taken. The
        // pin stays where it is, so the picture can be looked at while it is marked up.
        if (capturing_ || QApplication::activeModalWidget())
            return;
        raiseEditor();
        if (!editor_.allowReplace())
            return;
        try {
            editor_.setDocument(fromImage(picture, "pin", tr("置顶图片")));
            raiseEditor();
        } catch (const std::exception &error) {
            diagnostics::write(diagnostics::Level::Error, "capture.pin_edit", QString::fromUtf8(error.what()));
            QMessageBox::warning(&editor_, tr("无法打开这张图片"),
                                 QString::fromUtf8(error.what()));
        }
    });
    window->show();
    return window;
}
bool Controller::saveImage(const QImage &image) {
    if (image.isNull())
        return false;
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString suggested =
        QDir(folder).filePath(QStringLiteral("EditHere-%1.png")
                                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
    const QString path = QFileDialog::getSaveFileName(
        &editor_, tr("保存图片"), suggested,
        tr("PNG 图片 (*.png);;JPEG 图片 (*.jpg);;所有文件 (*)"));
    if (path.isEmpty())
        return false;
    if (image.save(path)) {
        tray_.showMessage("EditHere", tr("已保存 %1").arg(QFileInfo(path).fileName()));
        return true;
    }
    diagnostics::write(diagnostics::Level::Error, "capture.save", "Image could not be written",
                       {{"format", QFileInfo(path).suffix()}, {"width", image.width()}, {"height", image.height()}});
    QMessageBox::warning(&editor_, tr("保存失败"), tr("无法写入 %1，请检查目录是否存在以及是否可写。").arg(path));
    return false;
}
void Controller::recognize(const QImage &image, OcrLanguageMode language) {
    if (image.isNull())
        return;
    ocrPicture_ = image;
    // The choice is remembered as it is made, so the next capture starts from the
    // language that was actually wanted rather than from the default.
    if (settings_.ocrLanguage != language) {
        settings_.ocrLanguage = language;
        QString error;
        if (!saveSettings(settings_, &error, settingsFile_))
            diagnostics::write(diagnostics::Level::Error, "settings.ocr", error);
    }
    if (ocrDialog_.isNull()) {
        auto *dialog = new OcrDialog(image, language, &editor_);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        ocrDialog_ = dialog;
        connect(dialog, &QObject::destroyed, this, [this] {
            // Closing the result window gives up on a run that is still going.
            if (ocr_ != nullptr)
                ocr_->cancel();
        });
        connect(dialog, &OcrDialog::retryRequested, this, [this](OcrLanguageMode next) {
            // The choice is remembered, so the next recognition starts from it.
            settings_.ocrLanguage = next;
            QString error;
            if (!saveSettings(settings_, &error, settingsFile_))
                diagnostics::write(diagnostics::Level::Error, "settings.ocr", error);
            runRecognition(next);
        });
        dialog->show();
        dialog->raise();
        dialog->activateWindow();
    } else {
        ocrDialog_->setImage(image, language);
        ocrDialog_->show();
        ocrDialog_->raise();
        ocrDialog_->activateWindow();
    }
    runRecognition(language);
}
void Controller::runRecognition(OcrLanguageMode language) {
    if (ocr_ == nullptr)
        ocr_ = new OcrEngine(this);
    QPointer<Controller> self(this);
    // The engine answers on this thread, but not before the function returns, so the
    // window can be closed in the meantime and the guard is what notices.
    ocr_->recognize(ocrPicture_, language, [self](OcrResult result) {
        if (!self || self->ocrDialog_.isNull())
            return;
        self->ocrDialog_->setResult(result);
    });
}

void Controller::completeCapture(Overlay *source, QRect area, QVector<Candidate> candidates) {
    const ScreenFrame frame = source->frame();
    QImage picture = area == source->selection() ? source->selectionContent() : QImage();
    completeCapture(frame, area, std::move(candidates), std::move(picture));
}
void Controller::completeCapture(const ScreenFrame &frame, QRect area, QVector<Candidate> candidates,
                                 QImage picture) {
    try {
        if (picture.isNull())
            picture = frame.image.copy(area);
        auto doc = fromImage(picture, "screen", useB2Ui_ ? QStringLiteral("Screenshot") : tr("屏幕截图"));
        if (!frame.capturedAt.isEmpty()) {
            doc.createdAt = frame.capturedAt;
            doc.capture["capturedAt"] = frame.capturedAt;
        }
        for (const auto &window : frame.captureWindows) {
            if (!window.bounds.contains(area.center())) continue;
            if (!window.windowTitle.isEmpty()) doc.capture.insert("windowTitle", window.windowTitle.left(1000));
            if (!window.appName.isEmpty()) doc.capture.insert("appName", window.appName.left(1000));
            break;
        }
        if (frame.nativePixels && !frame.nativeGeometry.isEmpty())
            doc.screenBounds = area.translated(frame.nativeGeometry.topLeft());
        for (auto c : candidates) {
            QRect intersection = c.bounds.intersected(area);
            if (intersection.isEmpty() || isOversizedDetection(intersection, area.size()))
                continue;
            c.target["clipped"] = c.target["clipped"].toBool() || intersection != c.bounds;
            c.bounds = intersection.translated(-area.topLeft());
            doc.candidates.append(c);
        }
        openCaptureDocument(std::move(doc));
    } catch (const std::exception &e) {
        clearOverlays();
        restoreAfterCapture();
        diagnostics::write(diagnostics::Level::Error, "capture.complete", QString::fromUtf8(e.what()));
        if (agentCapturePending_ && !agentSessionId_.isEmpty()) {
            cancelAgentSession(agentSessionId_, "capture_failed", QString::fromUtf8(e.what()));
            return;
        }
        QMessageBox::warning(&editor_, tr("截图未完成"), QString::fromUtf8(e.what()));
    }
}

void Controller::openCaptureDocument(Document doc) {
    const bool append = appendCapture_;
    const bool attachAgentSession = !append && agentCapturePending_ && !agentSessionId_.isEmpty();
    const QString pendingContext = agentPageContext_;
    const bool hasPendingContext = agentHasPageContext_;
    if (attachAgentSession && hasPendingContext) {
        doc.capture["page"] = pendingContext;
        doc.capture["pageSource"] = "agent";
    }
    clearOverlays();
    if (useB2Ui_) {
        if (editorWasVisible_) {
            editor_.setAttribute(Qt::WA_ShowWithoutActivating, true);
            editor_.show();
            editor_.setAttribute(Qt::WA_ShowWithoutActivating, false);
        }
        auto *w = ensureB2Window();
        w->openCapturedDocument(std::move(doc), attachAgentSession || (!append && w->startsNewWorkspaceOnCapture()));
        if (attachAgentSession) {
            if (hasPendingContext) w->setPageContext(pendingContext);
            w->setAgentSession(true, agentOutput_, agentExportOptions_, {}, agentSessionId_);
        }
    } else {
        editor_.setDocument(std::move(doc));
        if (attachAgentSession) {
            if (hasPendingContext) editor_.setPageContext(pendingContext);
            editor_.setAgentSession(true, agentOutput_, agentExportOptions_);
        }
    }
    if (attachAgentSession) {
        agentCapturePending_ = false;
        agentHasPageContext_ = false;
        agentPageContext_.clear();
    }
}

bool Controller::confirmUpdateExit() {
    if (exitCheckInProgress_ || capturing_ || !agentSessionId_.isEmpty())
        return false;
    const QScopedValueRollback checking(exitCheckInProgress_, true);
    updateExitConfirmed_ = false;
    if (b2Window_ && !b2Window_->allowReplace())
        return false;
    if (editor_.hasUnsavedChanges() && !editor_.isVisible())
        editor_.show();
    if (!editor_.allowReplace())
        return false;
    if (b2Window_)
        b2Window_->trackWorkspaceChanges();
    updateExitConfirmed_ = true;
    return true;
}
bool Controller::canExitForUpdate(const QWidget *updateDialog) const {
    const auto *modal = QApplication::activeModalWidget();
    return updateExitConfirmed_ && !exitCheckInProgress_ && !capturing_ && agentSessionId_.isEmpty() &&
           (!modal || modal == updateDialog);
}
void Controller::exitForUpdate() {
    if (b2Window_) b2Window_->hide();
    tray_.hide();
    QCoreApplication::exit(0);
}
void Controller::quit() {
    if (exitCheckInProgress_ || QApplication::activeModalWidget())
        return;
    const QScopedValueRollback checking(exitCheckInProgress_, true);
    trayClickTimer_.stop();
    if (b2Window_ && !b2Window_->allowReplace())
        return;
    const bool pendingSession = !agentSessionId_.isEmpty();
    if (pendingSession)
        cancelAgentSession(agentSessionId_, "cancelled", "EditHere is exiting. No feedback was returned.");
    if (capturing_)
        cancelCapture();
    // Tray and installer quit requests must surface the save prompt.
    if ((pendingSession || editor_.hasUnsavedChanges()) && !editor_.isVisible())
        raiseEditor();
    if (!editor_.allowReplace())
        return;
    if (b2Window_) b2Window_->hide();
    tray_.hide();
    qApp->quit();
}
bool Controller::hasAnyUnsavedChanges() {
    return editor_.hasUnsavedChanges() || (b2Window_ && b2Window_->hasUnsavedChanges());
}
void Controller::revealUnsavedWindow() {
    QWidget *window = nullptr;
    if (b2Window_ && b2Window_->hasUnsavedChanges())
        window = b2Window_.get();
    else if (editor_.hasUnsavedChanges())
        window = &editor_;
    if (!window) return;
    window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
    window->show();
    window->raise();
    window->activateWindow();
}
QJsonObject Controller::handleAgentRequest(const QJsonObject &request) {
    const auto command = request["command"].toString();
    const bool annotateRequested = command == "capture" && request.value("annotate").toBool();
    if (request.contains("annotate") && (command != "capture" || !request["annotate"].isBool()))
        return agentError("invalid_arguments", "annotate must be a boolean for capture.");

    const bool hasPageContext = request.contains("pageContext");
    QString pageContext;
    if (hasPageContext) {
        if ((command != "open" && command != "annotate" && !annotateRequested) || !request["pageContext"].isString())
            return agentError("invalid_arguments", "pageContext must be a page description for open, annotate, or capture --annotate.");
        pageContext = request["pageContext"].toString().trimmed();
        try {
            validatePageContext(pageContext);
        } catch (const std::exception &error) {
            return agentError("invalid_arguments", QString::fromUtf8(error.what()));
        }
    }

    if (command == "status") {
        QString startupError;
        const bool startupRegistered = launchAtLoginEnabled(&startupError);
        const bool hasDoc = (b2Window_ && b2Window_->hasDocument()) || editor_.hasDocument();
        const bool dirty = hasAnyUnsavedChanges();
        return {{"ok", true}, {"running", true}, {"version", EDITHERE_VERSION},
                {"ui", useB2Ui_ ? "b2-webview2" : "legacy-widgets"},
                {"executable", QCoreApplication::applicationFilePath()},
                {"startupRegistered", startupRegistered}, {"startupNotice", startupError.isEmpty() ? launchAtLoginNotice() : startupError},
                {"hasDocument", hasDoc}, {"dirty", dirty},
                {"capturing", capturing_}, {"agentSession", !agentSessionId_.isEmpty()}};
    }
    if (command == "windows") {
        const auto windows = listHeadlessCaptureWindows();
        QJsonArray arr;
        for (const auto &w : windows) {
            arr.append(QJsonObject{
                {"id", QString::number(w.id)},
                {"pid", qint64(w.pid)},
                {"title", w.title},
                {"appName", w.appName},
                {"width", w.bounds.width()},
                {"height", w.bounds.height()},
                {"x", w.bounds.x()},
                {"y", w.bounds.y()},
                {"minimized", w.minimized},
                {"visible", w.visible},
            });
        }
        return {{"ok", true}, {"command", command}, {"windows", arr}};
    }
    if (command != "open" && command != "capture" && command != "annotate")
        return agentError("invalid_arguments", "Unsupported command.");

    auto windowCandidatesJson = [](const QVector<HeadlessWindowInfo> &list) -> QJsonArray {
        QJsonArray out;
        for (const auto &w : list) {
            out.append(QJsonObject{
                {"id", QString::number(w.id)},
                {"pid", qint64(w.pid)},
                {"title", w.title},
                {"appName", w.appName},
                {"width", w.bounds.width()},
                {"height", w.bounds.height()},
                {"minimized", w.minimized},
            });
        }
        return out;
    };

    if (command == "capture") {
        const bool hasOutput = request.contains("output");
        const bool screenFlag = request.value("screen").toBool();
        if (request.contains("screen") && !request["screen"].isBool())
            return agentError("invalid_arguments", "screen must be boolean.");
        const bool hasWindow = request.contains("window");
        if (hasWindow && !request["window"].isString())
            return agentError("invalid_arguments", "window must be a string title query.");
        const bool hasWindowId = request.contains("windowId");
        quint64 windowId = 0;
        if (hasWindowId) {
            bool ok = false;
            if (request["windowId"].isString()) windowId = request["windowId"].toString().toULongLong(&ok);
            else if (request["windowId"].isDouble()) {
                const qint64 v = request["windowId"].toInteger(-1);
                ok = v > 0;
                if (ok) windowId = quint64(v);
            }
            if (!ok || windowId == 0)
                return agentError("invalid_arguments", "windowId must be a positive window identifier.");
        }
        const int targetCount = (screenFlag ? 1 : 0) + (hasWindow ? 1 : 0) + (hasWindowId ? 1 : 0);
        if (targetCount > 1)
            return agentError("invalid_arguments", "screen, window, and windowId are mutually exclusive.");
        if (!hasOutput && (annotateRequested || targetCount > 0))
            return agentError("invalid_arguments", "output path is required for headless capture and capture --annotate.");
        if (!annotateRequested && (request.contains("imageMode") || request.contains("embed") || request.contains("preview") || request.contains("timeout")))
            return agentError("invalid_arguments", "imageMode, embed, preview and timeout with capture require annotate=true.");

        if (!hasOutput) {
            if (!agentSessionId_.isEmpty() || capturing_ || QApplication::activeModalWidget())
                return agentError("busy", "EditHere is busy with another request, capture or dialog.");
            if (hasAnyUnsavedChanges()) {
                revealUnsavedWindow();
                return agentError("busy", "The current document has unsaved changes. Save or close it in EditHere, then retry.");
            }
            guidePending_ = false;
            // An Agent capture is not the user's first interactive desktop launch.
            beginCapture(false);
            return {{"ok", true}, {"command", command}, {"accepted", true}};
        }

        const auto output = request["output"].toString();
        if (!annotateRequested) {
            // Headless fast path: read-only, never interrupts or modifies open editor state.
            if (const auto err = validateNewCapturePath(output); !err.isEmpty())
                return agentError("io_error", err);
            const HeadlessCaptureResult captured = (hasWindow || hasWindowId)
                ? captureHeadlessWindow(request["window"].toString(), windowId)
                : captureHeadlessScreen(-1);
            if (!captured.ok) {
                auto err = agentError(captured.errorCode.isEmpty() ? "capture_failed" : captured.errorCode,
                                      captured.message.isEmpty() ? "Capture failed." : captured.message);
                if (!captured.candidates.isEmpty())
                    err.insert("candidates", windowCandidatesJson(captured.candidates));
                return err;
            }
            QByteArray pngBytes;
            {
                QBuffer buffer(&pngBytes);
                if (!buffer.open(QIODevice::WriteOnly) || !captured.image.save(&buffer, "PNG"))
                    return agentError("io_error", "Failed to encode captured PNG image.");
            }
            try {
                writeNewCapturePng(output, pngBytes);
            } catch (const std::exception &error) {
                return agentError("io_error", QString::fromUtf8(error.what()));
            }
            return {
                {"ok", true},
                {"command", "capture"},
                {"mode", (hasWindow || hasWindowId) ? "window" : "screen"},
                {"output", output},
                {"width", captured.image.width()},
                {"height", captured.image.height()},
                {"windowTitle", captured.windowTitle},
                {"appName", captured.appName},
            };
        }

        // capture --annotate path: validate all args & busy state first.
        if (!agentSessionId_.isEmpty() || capturing_ || QApplication::activeModalWidget())
            return agentError("busy", "EditHere is busy with another request, capture or dialog.");
        if (hasAnyUnsavedChanges()) {
            revealUnsavedWindow();
            return agentError("busy", "The current document has unsaved changes. Save or close it in EditHere, then retry.");
        }
        if (const auto err = validateNewFeedbackPath(output); !err.isEmpty())
            return agentError("io_error", err);
        const int timeout = request["timeout"].toInt(1800);
        if (timeout < 1 || timeout > 86400)
            return agentError("invalid_arguments", "Timeout must be between 1 and 86400 seconds.");
        FeedbackExportOptions exportOptions;
        if (request.contains("imageMode")) {
            const auto mode = request["imageMode"].toString();
            if (mode != "file" && mode != "embedded" && mode != "none")
                return agentError("invalid_arguments", "Unsupported image mode.");
            exportOptions.mode = mode == "file" ? ImageExportMode::File : mode == "embedded" ? ImageExportMode::Embedded : ImageExportMode::None;
        } else if (request.contains("embed")) {
            if (!request["embed"].isBool()) return agentError("invalid_arguments", "embed must be boolean.");
            exportOptions.mode = request["embed"].toBool() ? ImageExportMode::Embedded : ImageExportMode::None;
        }
        if (request.contains("preview") && !request["preview"].isBool())
            return agentError("invalid_arguments", "preview must be boolean.");
        exportOptions.preview = request["preview"].toBool();
        exportOptions.imageFile = QFileInfo(output).completeBaseName() + ".png";
        exportOptions.previewFile = QFileInfo(output).completeBaseName() + ".annotated.png";

        if (targetCount > 0) {
            const HeadlessCaptureResult captured = (hasWindow || hasWindowId)
                ? captureHeadlessWindow(request["window"].toString(), windowId)
                : captureHeadlessScreen(-1);
            if (!captured.ok) {
                auto err = agentError(captured.errorCode.isEmpty() ? "capture_failed" : captured.errorCode,
                                      captured.message.isEmpty() ? "Capture failed." : captured.message);
                if (!captured.candidates.isEmpty())
                    err.insert("candidates", windowCandidatesJson(captured.candidates));
                return err;
            }
            const QString defaultTitle = captured.windowTitle.isEmpty() ? QStringLiteral("Screenshot") : captured.windowTitle;
            Document doc = fromImage(captured.image, (hasWindow || hasWindowId) ? "window" : "screen", defaultTitle);
            doc.screenBounds = captured.screenBounds;
            if (!captured.windowTitle.isEmpty()) doc.capture["windowTitle"] = captured.windowTitle.left(1000);
            if (!captured.appName.isEmpty()) doc.capture["appName"] = captured.appName.left(1000);
            if (hasPageContext) {
                doc.capture["page"] = pageContext;
                doc.capture["pageSource"] = "agent";
            }
            guidePending_ = false;
            agentCapturePending_ = false;
            agentHasPageContext_ = false;
            agentPageContext_.clear();
            agentSessionId_ = uniqueId();
            agentOutput_ = output;
            agentExportOptions_ = exportOptions;
            const auto id = agentSessionId_;
            if (useB2Ui_) {
                auto *w = ensureB2Window();
                w->openCapturedDocument(std::move(doc), true);
                if (hasPageContext) w->setPageContext(pageContext);
                w->setAgentSession(true, output, exportOptions, {}, agentSessionId_);
            } else {
                editor_.setDocument(std::move(doc));
                if (hasPageContext) editor_.setPageContext(pageContext);
                editor_.setAgentSession(true, agentOutput_, agentExportOptions_);
            }
            diagnostics::write(diagnostics::Level::Info, "agent.session_start", "Capture+annotate session started",
                               {{"session", id}, {"timeoutSeconds", timeout}, {"headless", true}, {"b2", useB2Ui_}});
            QTimer::singleShot(timeout * 1000, this, [this, id] {
                cancelAgentSession(id, "timeout", "Annotation timed out. Your edits remain in EditHere.");
            });
            return {{"ok", true}, {"pending", true}, {"session", id}};
        }

        // Hide our windows before capturing the current display for this session.
        guidePending_ = false;
        agentSessionId_ = uniqueId();
        agentOutput_ = output;
        agentExportOptions_ = exportOptions;
        agentCapturePending_ = true;
        agentHasPageContext_ = hasPageContext;
        agentPageContext_ = pageContext;
        const auto id = agentSessionId_;
        diagnostics::write(diagnostics::Level::Info, "agent.session_start", "Current display capture+annotate session started",
                           {{"session", id}, {"timeoutSeconds", timeout}, {"b2", useB2Ui_}});
        QTimer::singleShot(timeout * 1000, this, [this, id] {
            cancelAgentSession(id, "timeout", "Annotation timed out. Your edits remain in EditHere.");
        });
        QTimer::singleShot(0, this, [this, id] {
            if (agentSessionId_ == id && agentCapturePending_) beginCapture(false, false, true);
        });
        return {{"ok", true}, {"pending", true}, {"session", id}};
    }

    if (!agentSessionId_.isEmpty() || capturing_ || QApplication::activeModalWidget())
        return agentError("busy", "EditHere is busy with another request, capture or dialog.");
    if (hasAnyUnsavedChanges()) {
        revealUnsavedWindow();
        return agentError("busy", "The current document has unsaved changes. Save or close it in EditHere, then retry.");
    }
    const auto input = request["input"].toString();
    if (!QFileInfo(input).isAbsolute()) return agentError("invalid_arguments", "Input path must be absolute.");
    QString output;
    int timeout = 1800;
    if (command == "annotate") {
        output = request["output"].toString();
        const auto error = validateNewFeedbackPath(output);
        if (!error.isEmpty()) return agentError("io_error", error);
        timeout = request["timeout"].toInt(1800);
        if (timeout < 1 || timeout > 86400) return agentError("invalid_arguments", "Timeout must be between 1 and 86400 seconds.");
    }
    FeedbackExportOptions exportOptions;
    if (request.contains("imageMode")) {
        const auto mode = request["imageMode"].toString();
        if (mode != "file" && mode != "embedded" && mode != "none") return agentError("invalid_arguments", "Unsupported image mode.");
        exportOptions.mode = mode == "file" ? ImageExportMode::File : mode == "embedded" ? ImageExportMode::Embedded : ImageExportMode::None;
    } else if (request.contains("embed")) {
        if (!request["embed"].isBool()) return agentError("invalid_arguments", "embed must be boolean.");
        exportOptions.mode = request["embed"].toBool() ? ImageExportMode::Embedded : ImageExportMode::None;
    }
    if (request.contains("preview") && !request["preview"].isBool()) return agentError("invalid_arguments", "preview must be boolean.");
    exportOptions.preview = request["preview"].toBool();
    exportOptions.imageFile = QFileInfo(output).completeBaseName() + ".png";
    exportOptions.previewFile = QFileInfo(output).completeBaseName() + ".annotated.png";

    const bool routeToB2 = useB2Ui_ && !isVideoFile(input) && !isVideoProjectFile(input);
    try {
        guidePending_ = false;
        if (routeToB2) {
            auto *w = ensureB2Window();
            if (!w->openMediaPath(input))
                return agentError("busy", "The current document has unsaved changes.");
            if (request.contains("pageContext")) w->setPageContext(request["pageContext"].toString());
        } else {
            editor_.loadMedia(input);
            if (request.contains("pageContext")) editor_.setPageContext(request["pageContext"].toString());
        }
    } catch (const std::exception &error) {
        diagnostics::write(diagnostics::Level::Error, "agent.load_media", QString::fromUtf8(error.what()));
        return agentError("io_error", QString::fromUtf8(error.what()));
    }
    if (command == "open") return {{"ok", true}, {"command", command}, {"accepted", true}, {"input", input}};
    agentSessionId_ = uniqueId();
    agentOutput_ = output;
    agentExportOptions_ = exportOptions;
    if (routeToB2) ensureB2Window()->setAgentSession(true, output, exportOptions, {}, agentSessionId_);
    else editor_.setAgentSession(true, agentOutput_, agentExportOptions_);
    const auto id = agentSessionId_;
    diagnostics::write(diagnostics::Level::Info, "agent.session_start", "Annotation session started",
                       {{"session", id}, {"timeoutSeconds", timeout}, {"imageIncluded", agentExportOptions_.mode != ImageExportMode::None}, {"b2", routeToB2}});
    QTimer::singleShot(timeout * 1000, this, [this, id] {
        cancelAgentSession(id, "timeout", "Annotation timed out. Your edits remain in EditHere.");
    });
    return {{"ok", true}, {"pending", true}, {"session", id}};
}
void Controller::cancelAgentSession(const QString &id, const QString &code, const QString &message,
                                    const QString &uiReason) {
    if (id.isEmpty() || id != agentSessionId_) return;
    diagnostics::write(code == "io_error" ? diagnostics::Level::Error : diagnostics::Level::Info,
                       "agent.session_end", message, {{"session", id}, {"code", code}});
    const auto finishedId = agentSessionId_;
    agentSessionId_.clear();
    agentOutput_.clear();
    const bool clearPendingCapture = agentCapturePending_;
    agentCapturePending_ = false;
    agentHasPageContext_ = false;
    agentPageContext_.clear();
    if (clearPendingCapture && capturing_) {
        clearOverlays();
        restoreAfterCapture();
    }
    const QString reason = !uiReason.isEmpty() ? uiReason :
                           code == "timeout" ? "timeout" : code == "io_error" ? "error" : "cancelled";
    if (b2Window_) b2Window_->setAgentSession(false, {}, {}, reason);
    editor_.setAgentSession(false);
    emit agentSessionFinished(finishedId, agentError(code, message));
}
void Controller::finishAgentSession() {
    if (agentSessionId_.isEmpty()) return;
    const auto id = agentSessionId_;
    const auto output = agentOutput_;
    FeedbackBundle bundle;
    try {
        bundle = editor_.agentFeedbackBundle(agentExportOptions_);
        writeNewFeedbackBundle(output, bundle);
        diagnostics::write(diagnostics::Level::Info, "agent.feedback_written", "Feedback file committed",
                           {{"session", id}, {"bytes", QFileInfo(output).size()}});
    } catch (const std::exception &error) {
        cancelAgentSession(id, "io_error", QString::fromUtf8(error.what()));
        return;
    }
    editor_.markFeedbackSubmitted();
    auto receiptPath = [&](const QString &name) -> QJsonValue { return name.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QFileInfo(output).dir().filePath(name)); };
    const QJsonObject result{{"ok", true}, {"command", "annotate"}, {"output", output},
                            {"imageFile", receiptPath(bundle.imageFile)}, {"previewFile", receiptPath(bundle.previewFile)},
                            {"annotations", bundle.annotationCount}, {"imageIncluded", agentExportOptions_.mode != ImageExportMode::None},
                            {"schemaVersion", editor_.hasImageSet() ? ImageSetFeedbackVersion : editor_.hasVideo() ? "video-feedback-1" : FeedbackSchemaVersion}};
    agentSessionId_.clear();
    agentOutput_.clear();
    editor_.setAgentSession(false);
    diagnostics::write(diagnostics::Level::Info, "agent.session_end", "Annotation completed; returning feedback",
                       {{"session", id}, {"code", "success"}, {"annotationCount", result["annotations"]}});
    emit agentSessionFinished(id, result);
}
} // namespace h2d
