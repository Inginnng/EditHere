#include "controller.h"
#include "agentprotocol.h"
#include "agentserver.h"
#include "autostart.h"
#include "b2window.h"
#include "diagnostics.h"
#include "detector.h"
#include "feedbackclipboard.h"
#include "projectfiles.h"
#include "overlay.h"
#include "capturetoolbar.h"
#include "pinnedimagewindow.h"
#include "guide.h"
#include "localauth.h"
#include "settingsdialog.h"
#include "ui.h"
#include "webview2host.h"
#include <QApplication>
#include <QDir>
#include <QCheckBox>
#include <QComboBox>
#include <QClipboard>
#include <QMimeData>
#include <QCryptographicHash>
#include <QDialog>
#include <QFileInfo>
#include <QFileDialog>
#include <QFile>
#include <QEventLoop>
#include <QFutureWatcherBase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QFontDatabase>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QLocalSocket>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#ifdef Q_OS_WIN
#include "webviewtestprofile.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif
using namespace h2d;
namespace h2d {
class StartupFlowTestAccess {
  public:
    static const auto &pages(const B2Window &window) { return window.workspace_.pages; }
    static QJsonArray blocks(const B2Window &, const B2Page &page) { return page.blocks(); }
    static const auto &pins(const Controller &controller) { return controller.pins_; }
    static const auto &activePage(const B2Window &window) { return window.workspace_.activePageId; }
    static void appendFiles(B2Window &window, QVector<B2Page> additions) {
        window.appendPages(std::move(additions), true);
    }
    static QByteArray imageSetProject(B2Window &window) {
        return serializeImageSet(std::get<ImageSet>(window.workspace_.snapshot(snapshot(window), SnapshotPurpose::Project)));
    }
    static AiFeedbackClient *pendingAnalysis(B2Window &window, int id, int runId) {
        window.pendingAi_ = B2Window::AiRequest{id, B2Window::AiRequest::Analysis, runId};
        return window.aiClient_;
    }
    static int agentGeneration(const B2Window &window) { return window.agentGeneration_; }
    static void drop(B2Window &window, const QJsonValue &generation, const QString &file) {
        window.handleDropFilePaths({{"type", "drop-files"}, {"generation", generation}}, {file});
    }
    static QJsonObject updateState(const B2Window &window) { return window.updateResultJson(); }
    static QJsonObject transport(const B2Window &window) { return window.videoState(); }
    static bool openingVideo(const B2Window &window) { return window.openingVideo_ != nullptr; }
    static VideoProject videoProject(B2Window &window, const QJsonObject &payload) {
        return std::get<VideoProject>(window.workspace_.snapshot(payload, SnapshotPurpose::Project));
    }
    static QByteArray videoFeedback(B2Window &window, const QJsonObject &payload) {
        return window.buildBundleFromPayload(payload, {}).bundle.json;
    }
    static QJsonObject aiState(const B2Window &window) { return window.buildAiStateJson(); }
    static bool hasCachedAiKey(const B2Window &window, const QString &id) { return window.apiKeys_.contains(id); }
    static QJsonObject snapshot(B2Window &window) {
        return {{"generation", window.workspaceGeneration_}, {"pages", window.workspace_.pagesJson()},
                {"groupNotes", window.workspace_.groupNotes}};
    }
    static void observeRpcResult(B2Window &window, QJsonObject &result) {
        window.rpcResultObserver_ = [&result](const QJsonObject &response) { result = response; };
    }
    static QJsonObject rpcResult(bool ok, const QJsonValue &data, const QString &message, const QString &code) {
        return B2Window::buildRpcResult(12, ok, data, message, code);
    }
    static void rpc(B2Window &window, QString method, QJsonObject params = {}) {
        window.handleWebMessage({{"type", "rpc"}, {"id", 1}, {"method", method}, {"params", params}});
    }
    static void deliver(Controller &controller, const UpdateChecker::Result &result) {
        controller.startupUpdateFinished(result);
    }
    static bool pending(const Controller &controller) { return controller.pendingStartupUpdate_.has_value(); }
    static void present(Controller &controller) { controller.presentStartupUpdate(); }
    static void setCapture(Controller &controller, bool value) { controller.capturing_ = value; }
    static void holdCapture(Controller &controller) {
        controller.captureIo_.prepare = [](QObject *, std::function<void()>, bool) {};
    }
    static void countCaptures(Controller &controller, int &count) {
        controller.captureIo_.prepare = [&count](QObject *, std::function<void()>, bool) { ++count; };
    }
    static void setAgentSession(Controller &controller, bool value) {
        controller.agentSessionId_ = value ? QStringLiteral("test-session") : QString();
    }
    static void receipt(Controller &controller) { controller.readInstallationReceipt(); }
    static void presentReceipt(Controller &controller) { controller.presentInstallationReceipt(); }
    static QString applySettings(Controller &controller, const AppSettings &settings) {
        return controller.applySettingsTransaction(settings);
    }
    static const QJsonObject &pendingReceipt(const Controller &controller) {
        return controller.pendingInstallationReceipt_;
    }
    static void captureFixture(Controller &controller, const QVector<ScreenFrame> &frames, int &reads, const QString &error = {}) {
        controller.captureIo_.prepare = [](QObject *, std::function<void()> ready, bool) { ready(); };
        controller.captureIo_.grab = [frames, &reads, error](CaptureCallback done) {
            ++reads;
            done(frames, error);
        };
    }
    static Overlay *overlay(const Controller &controller) { return controller.overlays_.value(0); }
#ifdef Q_OS_WIN
    static void useLegacyUi(Controller &controller) { controller.useB2Ui_ = false; }
    static void checkHiddenAtCapture(Controller &controller, bool &hidden) {
        const auto grab = controller.captureIo_.grab;
        controller.captureIo_.grab = [&controller, &hidden, grab](CaptureCallback done) {
            hidden = controller.b2Window_ && !controller.b2Window_->isVisible();
            grab(std::move(done));
        };
    }
    static B2Window *workbench(const Controller &controller) { return controller.b2Window_.get(); }
    static bool postHotkey(const GlobalShortcut &shortcut, WORD key) {
        return PostThreadMessageW(GetCurrentThreadId(), WM_HOTKEY, shortcut.shortcutId_,
                                  MAKELPARAM(MOD_CONTROL | MOD_ALT | MOD_SHIFT, key));
    }
#endif
};
}

class StartupFlowTests : public QObject {
    Q_OBJECT
    static AppSettings quietSettings() {
        auto settings = defaultSettings();
        settings.shortcuts["capture"] = {};
        settings.shortcuts["annotate"] = {};
        settings.shortcuts["pinClipboard"] = {};
        settings.captureOnStartup = false;
        settings.checkUpdatesOnStartup = false;
        return settings;
    }
    static Editor *editorOf(Controller &controller) {
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        return tray && tray->contextMenu() ? qobject_cast<Editor *>(tray->contextMenu()->parentWidget()) : nullptr;
    }
    static bool chooseWorkbenchFile(B2Window &window, const QString &path) {
        bool accepted = false;
        QTimer chooser;
        connect(&chooser, &QTimer::timeout, &window, [&] {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            chooser.stop();
            // selectFile() can leave the focused name field empty in a visible Qt dialog.
            auto *name = dialog->findChild<QLineEdit *>("fileNameEdit");
            if (name) {
                name->setText(path);
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
                accepted = dialog->result() == QDialog::Accepted;
            }
            if (!accepted) dialog->reject();
        });
        chooser.start(10);
        window.triggerOpenDialog();
        return accepted;
    }
    static bool annotation(Controller &controller, GlobalShortcut *shortcut, bool viaTray) {
        if (!viaTray) return QMetaObject::invokeMethod(shortcut, "triggered", Qt::DirectConnection);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        if (!tray) return false;
        emit tray->activated(QSystemTrayIcon::Trigger);
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        return true;
    }
    static UpdateChecker::Result offeredRelease(UpdateChecker::Status status = UpdateChecker::Available) {
        const QString name = QStringLiteral("EditHere-win-x64-setup.exe");
        const QUrl url(QStringLiteral("https://gitee.com/InnGing/EditHere/releases/download/v0.11.0/") + name);
        return {status, QStringLiteral("发现新版本 v0.11.0。"),
                QUrl("https://gitee.com/InnGing/EditHere/releases/tag/v0.11.0"), QStringLiteral("v0.11.0"),
                {name, url, 100}, {name + ".sha256", QUrl(url.toString() + ".sha256"), 64}, {}, {}, true};
    }
  private slots:
    void initTestCase() {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() == "offscreen") {
            const QString fonts = qEnvironmentVariable("WINDIR") + "/Fonts/";
            QFontDatabase::addApplicationFont(fonts + "segoeui.ttf");
            QFontDatabase::addApplicationFont(fonts + "msyh.ttc");
        }
#endif
        applyTheme(ThemeMode::Light);
    }
    void startupUpdateDefaultPreservesExplicitOptOut() {
        QTemporaryDir directory;
        const auto settingsFile = directory.filePath("settings.ini");
        QVERIFY(defaultSettings().checkUpdatesOnStartup);
        QVERIFY(loadSettings(settingsFile).checkUpdatesOnStartup);
        auto settings = quietSettings();
        QVERIFY(saveSettings(settings, nullptr, settingsFile));
        QVERIFY(!loadSettings(settingsFile).checkUpdatesOnStartup);
        Controller controller(nullptr, loadSettings(settingsFile), settingsFile);
        controller.start(false);
        QVERIFY(!controller.findChild<UpdateChecker *>("startupUpdateChecker"));
    }
    void failedInstallationReceiptIsShownOnceWithoutDiscardingWorkOrEnablingUpdates() {
        QTemporaryDir directory;
        const auto settingsFile = directory.filePath("settings.ini");
        const auto resultsPath = directory.filePath("installer-results");
        QVERIFY(QDir().mkpath(resultsPath));
        const QJsonObject receipt{{"id", "isolated-failed-installation"}, {"status", "failed"},
                                  {"version", "0.11.0"}, {"target", QCoreApplication::applicationDirPath()},
                                  {"message", "Update rolled back; recoverable files remain in the backup directory."},
                                  {"log", directory.filePath("maintenance.log")},
                                  {"journal", directory.filePath("journal.json")},
                                  {"recovery", directory.filePath("backup")}};
        QFile file(QDir(resultsPath).filePath("last.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(QJsonDocument(receipt).toJson()) > 0);
        file.close();
        auto settings = quietSettings();
        QVERIFY(saveSettings(settings, nullptr, settingsFile));
        Controller controller(nullptr, settings, settingsFile);
        auto editor = editorOf(controller);
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        auto document = fromImage(picture, "file", "安装提醒时保留的工作");
        document.dirty = true;
        editor->setDocument(document);
        controller.start(false, {}, true);
        QVERIFY(!QApplication::activeModalWidget());
        StartupFlowTestAccess::setCapture(controller, true);
        StartupFlowTestAccess::receipt(controller);
        QVERIFY(!StartupFlowTestAccess::pendingReceipt(controller).isEmpty());
        QVERIFY(!QApplication::activeModalWidget());
        StartupFlowTestAccess::setCapture(controller, false);
        bool prompted = false;
        QTimer::singleShot(0, [&] {
            auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(prompt && prompt->objectName() == "installationResultPrompt");
            QCOMPARE(prompt->text(), receipt.value("message").toString());
            QVERIFY(prompt->detailedText().contains(receipt.value("recovery").toString()));
            prompted = true;
            prompt->accept();
        });
        StartupFlowTestAccess::presentReceipt(controller);
        QVERIFY(prompted);
        QVERIFY(StartupFlowTestAccess::pendingReceipt(controller).isEmpty());
        QCOMPARE(editor->document().id, document.id);
        QVERIFY(editor->document().dirty);
        QVERIFY(!controller.findChild<UpdateChecker *>("startupUpdateChecker"));
        QVERIFY(!loadSettings(settingsFile).checkUpdatesOnStartup);
        QSettings persisted(settingsFile, QSettings::IniFormat);
        QCOMPARE(persisted.value("updates/seenInstallerResult").toString(), receipt.value("id").toString());
        StartupFlowTestAccess::receipt(controller);
        QVERIFY(StartupFlowTestAccess::pendingReceipt(controller).isEmpty());
        Controller nextLaunch(nullptr, settings, settingsFile);
        StartupFlowTestAccess::receipt(nextLaunch);
        QVERIFY(StartupFlowTestAccess::pendingReceipt(nextLaunch).isEmpty());
        QVERIFY(!QApplication::activeModalWidget());
        editor->hide();
    }
#ifdef Q_OS_WIN
    void installationReceiptWaitsForTransactionLock() {
        QTemporaryDir directory;
        const auto settingsFile = directory.filePath("settings.ini");
        const QDir installerRoot(directory.filePath("installer-results"));
        const auto target = QCoreApplication::applicationDirPath();
        const auto nativeTarget = QDir::toNativeSeparators(target);
        QString upperTarget;
        upperTarget.resize(nativeTarget.size());
        QCOMPARE(qsizetype(LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE,
                                        reinterpret_cast<LPCWSTR>(nativeTarget.utf16()), int(nativeTarget.size()),
                                        reinterpret_cast<LPWSTR>(upperTarget.data()), int(upperTarget.size()),
                                        nullptr, nullptr, 0)), upperTarget.size());
        const auto hash = QCryptographicHash::hash(upperTarget.toUtf8(), QCryptographicHash::Sha256).toHex();
        const auto transactionPath = installerRoot.filePath("Transactions/" + QString::fromLatin1(hash));
        QVERIFY(QDir().mkpath(transactionPath));
        const auto lockPath = QDir::toNativeSeparators(QDir(transactionPath).filePath("lock"));
        auto writeReceipt = [&](const QString &id, const QString &status) {
            const auto oldVersion = QCoreApplication::applicationVersion() == "0.0.0" ? "0.0.1" : "0.0.0";
            const QJsonObject receipt{{"id", id}, {"status", status}, {"version", oldVersion}, {"target", target}};
            const auto json = QJsonDocument(receipt).toJson();
            QFile file(installerRoot.filePath("last.json"));
            return file.open(QIODevice::WriteOnly) && file.write(json) == json.size();
        };
        Controller controller(nullptr, quietSettings(), settingsFile);
        StartupFlowTestAccess::setCapture(controller, true); // Keep any receipt available for inspection.
        QVERIFY(writeReceipt("previous", "committed"));
        {
            const auto lock = CreateFileW(reinterpret_cast<LPCWSTR>(lockPath.utf16()), GENERIC_READ | GENERIC_WRITE,
                                          0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            QVERIFY(lock != INVALID_HANDLE_VALUE);
            const auto release = qScopeGuard([lock] { CloseHandle(lock); });
            StartupFlowTestAccess::receipt(controller);
            QVERIFY(StartupFlowTestAccess::pendingReceipt(controller).isEmpty());
            QVERIFY(writeReceipt("current", "failed"));
        }
        QTRY_COMPARE_WITH_TIMEOUT(StartupFlowTestAccess::pendingReceipt(controller).value("id").toString(),
                                  QString("current"), 4000);
    }
#endif
    void startupUpdateSchedulesOnceEvenWhenStartingInTheTray() {
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.checkUpdatesOnStartup = true;
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        controller.start(false, {}, true);
        auto checker = controller.findChild<UpdateChecker *>("startupUpdateChecker");
        QVERIFY(checker);
        QVERIFY(!checker->busy()); // The startup delay keeps launching non-blocking.
        auto shortcut = controller.findChild<GlobalShortcut *>("annotateShortcut");
        QVERIFY(shortcut);
        QVERIFY(QMetaObject::invokeMethod(shortcut, "triggered", Qt::DirectConnection));
        QCOMPARE(controller.findChild<UpdateChecker *>("startupUpdateChecker"), checker);
        controller.activate();
        controller.start(false);
        QCOMPARE(controller.findChildren<UpdateChecker *>("startupUpdateChecker").size(), 1);
        editorOf(controller)->hide();
    }
    void startupUpdateDoesNotPromptWithoutANewerRelease_data() {
        QTest::addColumn<int>("status");
        QTest::newRow("current") << int(UpdateChecker::Current);
        QTest::newRow("failed") << int(UpdateChecker::Failed);
        QTest::newRow("newer-local") << int(UpdateChecker::NewerLocal);
    }
    void startupUpdateDoesNotPromptWithoutANewerRelease() {
        QFETCH(int, status);
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.checkUpdatesOnStartup = true;
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        StartupFlowTestAccess::deliver(controller, offeredRelease(static_cast<UpdateChecker::Status>(status)));
        QVERIFY(!StartupFlowTestAccess::pending(controller));
        QVERIFY(!QApplication::activeModalWidget());
    }
    void skippingStartupUpdatePreservesUnsavedWork_data() {
        QTest::addColumn<bool>("closeWindow");
        QTest::newRow("skip") << false;
        QTest::newRow("close") << true;
    }
    void skippingStartupUpdatePreservesUnsavedWork() {
        QFETCH(bool, closeWindow);
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.checkUpdatesOnStartup = true;
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        QVERIFY(editor);
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        auto document = fromImage(picture, "file", "尚未保存的批注");
        Note note;
        note.isGlobal = true;
        note.comment = "保留这条批注";
        document.notes.append(note);
        document.dirty = true;
        editor->setDocument(document);
        controller.start(false);
        bool prompted = false;
        QTimer::singleShot(0, [&] {
            auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(prompt && prompt->objectName() == "startupUpdatePrompt");
            prompted = true;
            const auto artifacts = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
            if (!artifacts.isEmpty() && !closeWindow) {
                QDir().mkpath(artifacts);
                QVERIFY(prompt->grab().save(QDir(artifacts).filePath("startup-update-prompt.png")));
            }
            if (closeWindow)
                prompt->close();
            else
                if (auto skip = prompt->findChild<QPushButton *>("skipStartupUpdateVersion")) skip->click();
                else prompt->reject();
        });
        StartupFlowTestAccess::deliver(controller, offeredRelease());
        QVERIFY(prompted);
        QVERIFY(!StartupFlowTestAccess::pending(controller));
        QCOMPARE(editor->document().id, document.id);
        QVERIFY(editor->document().notes == document.notes);
        QVERIFY(editor->document().dirty);
        QSettings preferences(directory.filePath("settings.ini"), QSettings::IniFormat);
        QCOMPARE(preferences.value("updates/skippedVersion").toString(), closeWindow ? QString() : QString("0.11.0"));
        controller.start(false);
        StartupFlowTestAccess::present(controller);
        QCOMPARE(controller.findChildren<UpdateChecker *>("startupUpdateChecker").size(), 1);
        QVERIFY(!QApplication::activeModalWidget());
        editor->hide();
    }
    void skippedStartupVersionStaysSkippedAcrossLaunchesAndNewVersionPrompts() {
        QTemporaryDir directory;
        const auto settingsFile = directory.filePath("settings.ini");
        auto settings = quietSettings();
        settings.checkUpdatesOnStartup = true;
        {
            Controller first(nullptr, settings, settingsFile);
            QTimer::singleShot(0, [] {
                auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                QVERIFY(prompt);
                auto skip = prompt->findChild<QPushButton *>("skipStartupUpdateVersion");
                if (!skip) prompt->reject();
                QVERIFY(skip);
                skip->click();
            });
            StartupFlowTestAccess::deliver(first, offeredRelease());
        }
        Controller restarted(nullptr, settings, settingsFile);
        StartupFlowTestAccess::setCapture(restarted, true);
        auto same = offeredRelease();
        same.tagName = "0.11.0";
        StartupFlowTestAccess::deliver(restarted, same);
        QVERIFY(!StartupFlowTestAccess::pending(restarted));
        StartupFlowTestAccess::setCapture(restarted, false);
        bool shown = false;
        QTimer::singleShot(0, [&] {
            auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(prompt);
            shown = prompt->objectName() == "startupUpdatePrompt" && prompt->text().contains("v0.11.1");
            prompt->reject();
        });
        auto next = offeredRelease();
        next.tagName = "v0.11.1";
        StartupFlowTestAccess::deliver(restarted, next);
        QVERIFY(shown);
        QSettings preferences(settingsFile, QSettings::IniFormat);
        QCOMPARE(preferences.value("updates/skippedVersion").toString(), QString("0.11.0"));
    }
    void startupUpdateDefersDuringActiveWork_data() {
        QTest::addColumn<QString>("activity");
        QTest::newRow("capture") << QStringLiteral("capture");
        QTest::newRow("agent") << QStringLiteral("agent");
        QTest::newRow("modal") << QStringLiteral("modal");
        QTest::newRow("guide") << QStringLiteral("guide");
    }
    void startupUpdateDefersDuringActiveWork() {
        QFETCH(QString, activity);
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.checkUpdatesOnStartup = true;
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        QVERIFY(editor);
        QDialog modal(editor);
        if (activity == "capture") StartupFlowTestAccess::setCapture(controller, true);
        if (activity == "agent") StartupFlowTestAccess::setAgentSession(controller, true);
        if (activity == "modal") {
            modal.setModal(true);
            modal.show();
            QTRY_COMPARE(QApplication::activeModalWidget(), &modal);
        }
        if (activity == "guide") editor->showGuide();
        StartupFlowTestAccess::deliver(controller, offeredRelease());
        QVERIFY(StartupFlowTestAccess::pending(controller));
        QVERIFY(!QApplication::activeModalWidget() || QApplication::activeModalWidget() == &modal);
        if (activity == "capture") StartupFlowTestAccess::setCapture(controller, false);
        if (activity == "agent") StartupFlowTestAccess::setAgentSession(controller, false);
        if (activity == "modal") modal.reject();
        if (activity == "guide") editor->dismissGuide();
        bool prompted = false;
        QTimer::singleShot(0, [&] {
            auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(prompt && prompt->objectName() == "startupUpdatePrompt");
            prompted = true;
            prompt->reject();
        });
        StartupFlowTestAccess::present(controller);
        QVERIFY(prompted);
        QVERIFY(!StartupFlowTestAccess::pending(controller));
        editor->hide();
    }
    void acceptingStartupUpdateUsesCheckedReleaseAndCanCancel() {
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.checkUpdatesOnStartup = true;
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        QVERIFY(editor);
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        auto document = fromImage(picture, "file", "仍需保留的工作");
        document.dirty = true;
        editor->setDocument(document);
        bool offered = false;
        QTimer::singleShot(0, [&] {
            auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(prompt);
            // Inspect and cancel before the queued download starts: no network or
            // real installer is needed to verify the startup-to-settings handoff.
            QTimer::singleShot(0, [&] {
                auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QVERIFY(dialog->findChild<QLabel *>("updateStatus")->text().startsWith(offeredRelease().message));
                QVERIFY(dialog->findChild<QPushButton *>("openReleases")->property("updateAvailable").toBool());
                auto updater = dialog->findChild<UpdateChecker *>();
                QVERIFY(updater && !updater->busy() && !updater->downloading());
                offered = true;
                dialog->findChild<QPushButton *>("settingsCancel")->click();
            });
            for (auto button : prompt->buttons())
                if (prompt->buttonRole(button) == QMessageBox::AcceptRole) button->click();
        });
        StartupFlowTestAccess::deliver(controller, offeredRelease());
        QVERIFY(offered);
        QCOMPARE(editor->document().id, document.id);
        QVERIFY(editor->document().dirty);
        editor->hide();
    }
    void choosingUpdateSourceSavesWithoutApplyingOrSavingTheSettingsDraft() {
        QTemporaryDir directory;
        const auto path = directory.filePath("settings.ini");
        const auto settings = quietSettings();
        QVERIFY(saveSettings(settings, nullptr, path));
        Controller controller(nullptr, settings, path);
        bool changed = false;
        QTimer::singleShot(0, [&] {
            auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto capture = dialog->findChild<QCheckBox *>("captureOnStartup");
            QVERIFY(capture);
            capture->setChecked(!settings.captureOnStartup);
            auto source = dialog->findChild<QComboBox *>("updateSource");
            QVERIFY(source);
            source->setCurrentIndex(source->findData("atomgit"));
            const auto saved = loadSettings(path);
            QCOMPARE(saved.updateSource, QString("atomgit"));
            QCOMPARE(saved.captureOnStartup, settings.captureOnStartup);
            changed = true;
            dialog->reject();
        });
        controller.openSettings();
        QVERIFY(changed);
        QCOMPARE(loadSettings(path).updateSource, QString("atomgit"));
        QTimer::singleShot(0, [&] {
            auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QCOMPARE(dialog->findChild<QComboBox *>("updateSource")->currentData().toString(), QString("atomgit"));
            dialog->reject();
        });
        controller.openSettings();
        editorOf(controller)->hide();
    }
    void magnifierRemainsVisibleWithoutDelay() {
        ScreenFrame frame;
        frame.image=QImage(800,600,QImage::Format_RGB32);
        frame.image.fill(QColor(220,180,140));
        frame.logicalGeometry=QRect(0,0,800,600);
        Overlay overlay(frame);
        overlay.show();
        QMouseEvent move(QEvent::MouseMove,QPointF(200,200),QPointF(200,200),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(&overlay,&move);
        const auto before=overlay.grab().toImage();
        QTest::qWait(320);
        const auto after=overlay.grab().toImage();
        const QPoint probe = (QPointF(227, 250) * after.devicePixelRatio()).toPoint();
        QVERIFY(before.pixelColor(probe).lightness() > 205);
        QVERIFY(after.pixelColor(probe).lightness() > 205);
        QTest::mousePress(&overlay,Qt::LeftButton,Qt::NoModifier,QPoint(200,200));
        QMouseEvent drag(QEvent::MouseMove,QPointF(300,300),QPointF(300,300),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(&overlay,&drag);
        const auto rendered=overlay.grab().toImage();
        QDir().mkpath("../artifacts/capture-preview");
        rendered.save("../artifacts/capture-preview/magnifier.png");
    }
    void captureShortcutsUseConfiguredKeysAndKeypadReturn() {
        ScreenFrame frame;
        frame.image = QImage(800, 600, QImage::Format_RGB32);
        frame.image.fill(Qt::white);
        frame.logicalGeometry = frame.image.rect();
        Overlay overlay(frame);
        auto shortcuts = defaultSettings().shortcuts;
        shortcuts["capturePin"] = QKeySequence("Alt+Shift+P");
        shortcuts["captureSave"] = {};
        shortcuts["captureBrush"] = QKeySequence("Ctrl+R");
        overlay.setShortcuts(shortcuts);
        overlay.show();

        const QPoint start(100, 100), end(300, 250);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, start);
        QMouseEvent drag(QEvent::MouseMove, end, overlay.mapToGlobal(end), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&overlay, &drag);
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(!overlay.selection().isEmpty());

        auto *toolbar = overlay.findChild<CaptureToolbar *>();
        QVERIFY(toolbar);
        for (const auto *button : toolbar->findChildren<QPushButton *>()) {
            const auto glyph = button->property("glyphName").toString();
            if (glyph == "pin")
                QVERIFY(button->toolTip().endsWith(shortcuts.value("capturePin").toString(QKeySequence::NativeText)));
            if (glyph == "image-save")
                QCOMPARE(button->toolTip(), button->accessibleName());
        }

        QSignalSpy pinned(&overlay, &Overlay::pinRequested);
        QSignalSpy saved(&overlay, &Overlay::saveRequested);
        QSignalSpy annotated(&overlay, &Overlay::accepted);
        QTest::keyClick(&overlay, Qt::Key_P);
        QTest::keyClick(&overlay, Qt::Key_T, Qt::ControlModifier);
        QTest::keyClick(&overlay, Qt::Key_S, Qt::ControlModifier);
        QTest::keyClick(&overlay, Qt::Key_S);
        QCOMPARE(pinned.count(), 0);
        QCOMPARE(saved.count(), 0);
        QTest::keyClick(&overlay, Qt::Key_P, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(pinned.count(), 1);
        QTest::keyClick(&overlay, Qt::Key_B);
        QCOMPARE(toolbar->markupTool(), CaptureMarkupTool::None);
        QTest::keyClick(&overlay, Qt::Key_R, Qt::ControlModifier);
        QCOMPARE(toolbar->markupTool(), CaptureMarkupTool::Brush);
        QTest::keyClick(&overlay, Qt::Key_Escape);
        QCOMPARE(toolbar->markupTool(), CaptureMarkupTool::None);
        QTest::keyClick(&overlay, Qt::Key_Enter, Qt::KeypadModifier);
        QCOMPARE(annotated.count(), 1);
    }

    void b2KeepsNestedCandidatesAfterTheFirstEighteen() {
        B2Window window(quietSettings());
        B2Page page;
        page.id = "nested";
        page.document.image = QImage(960, 720, QImage::Format_RGB32);
        for (int i = 0; i < 24; ++i)
            page.document.candidates.append({QRect(20 + i * 24, 20, 16, 16), {}});
        page.document.candidates.append({page.document.candidates.first().bounds, {}});
        page.document.candidates.append({QRect(150, 220, 30, 20), {}});
        page.document.candidates.append({QRect(125, 200, 170, 90), {}});
        page.document.candidates.append({QRect(100, 150, 440, 320), {}});
        page.document.candidates.append({page.document.image.rect(), {}});
        page.document.candidates.append({QRect(0, 0, 577, 720), {}});
        page.document.candidates.append({QRect(0, 0, 576, 720), {}});

        const auto blocks = StartupFlowTestAccess::blocks(window, page);
        QCOMPARE(blocks.size(), 28);
        const auto bounds = [&](int index) {
            const auto box = blocks[index].toObject()["source"].toObject();
            return QRect(box["x1"].toInt(), box["y1"].toInt(),
                         box["x2"].toInt() - box["x1"].toInt(), box["y2"].toInt() - box["y1"].toInt());
        };
        QCOMPARE(bounds(24), QRect(150, 220, 30, 20));
        QVERIFY(bounds(25).contains(bounds(24)));
        QVERIFY(bounds(26).contains(bounds(25)));
        QCOMPARE(bounds(27), QRect(0, 0, 576, 720)); // Exactly 60% is still selectable.
    }

    void overlappingWindowsNeverSelectBehindFront() {
        ScreenFrame frame;
        frame.image=QImage(800,600,QImage::Format_RGB32); frame.image.fill(Qt::white);
        frame.logicalGeometry=QRect(0,0,800,600); frame.windowScopeAvailable=true;
        frame.frontWindows={{QRect(100,100,200,200),manualTarget()}, {QRect(0,0,500,500),manualTarget()}};
        Overlay overlay(frame); overlay.show();
        QSignalSpy accepted(&overlay,&Overlay::accepted);
        QTest::mouseMove(&overlay,QPoint(400,400));
        QTest::mouseMove(&overlay,QPoint(150,150));
        QTest::mouseClick(&overlay,Qt::LeftButton,Qt::NoModifier,QPoint(150,150));
        // A click no longer ends the capture: it settles the region and the bar beside
        // it offers what to do next, so the picture only reaches the editor once 批注
        // is chosen.
        QCOMPARE(accepted.count(),0);
        QTest::keyClick(&overlay,Qt::Key_Return);
        QCOMPARE(accepted.count(),1);
        QCOMPARE(accepted.first().first().toRect(),QRect(100,100,200,200));
    }
    void hybridWindowCapturePrefersRealOsWindow() {
        QImage shot(800, 600, QImage::Format_RGB32);
        shot.fill(QColor(220, 224, 232));
        {
            QPainter p(&shot);
            // Draw App A window with header + inner visual panels that detectBlocks() will segment.
            p.fillRect(QRect(80, 60, 520, 420), QColor(248, 249, 251));
            p.fillRect(QRect(80, 60, 520, 44), QColor(36, 41, 52));
            p.fillRect(QRect(110, 140, 210, 120), QColor(210, 225, 248));
            p.fillRect(QRect(340, 140, 220, 260), QColor(232, 236, 242));
        }
        auto winTarget = manualTarget();
        winTarget["source"] = "window";
        winTarget["windowId"] = "42";

        ScreenFrame frame;
        frame.image = shot;
        frame.logicalGeometry = QRect(0, 0, 800, 600);
        frame.nativeGeometry = QRect(0, 0, 800, 600);
        frame.nativePixels = true;
        frame.windowScopeAvailable = true;
        frame.elementProbingAllowed = false;
        frame.frontWindows = {{QRect(80, 60, 520, 420), winTarget}};
        frame.captureWindows = {{QRect(80, 60, 520, 420), QStringLiteral("App A"), QStringLiteral("appA.exe")}};

        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);

        // Hovering App A's titlebar or flat background selects the whole App A OS window.
        QTest::mouseMove(&overlay, QPoint(200, 80));
        QTest::qWait(40);
        QVERIFY(overlay.hovered().has_value());
        QCOMPARE(overlay.hovered()->bounds, QRect(80, 60, 520, 420));

        QTest::mouseMove(&overlay, QPoint(200, 420));
        QTest::qWait(40);
        QVERIFY(overlay.hovered().has_value());
        QCOMPARE(overlay.hovered()->bounds, QRect(80, 60, 520, 420));

        // Hovering an inner pixel-bordered card inside App A detects that visual block.
        QTest::mouseMove(&overlay, QPoint(215, 200));
        QTest::qWait(40);
        QVERIFY(overlay.hovered().has_value());
        const QRect innerBounds = overlay.hovered()->bounds;
        QVERIFY(innerBounds != QRect(80, 60, 520, 420));
        QVERIFY(QRect(80, 60, 520, 420).contains(innerBounds));
        QVERIFY(innerBounds.contains(QPoint(215, 200)));

        // Pressing Tab toggles cleanly up to the whole window, and again back down to the visual block.
        QTest::keyClick(&overlay, Qt::Key_Tab);
        QTest::qWait(30);
        QVERIFY(overlay.hovered().has_value());
        QCOMPARE(overlay.hovered()->bounds, QRect(80, 60, 520, 420));
        QTest::keyClick(&overlay, Qt::Key_Tab);
        QTest::qWait(30);
        QVERIFY(overlay.hovered().has_value());
        QCOMPARE(overlay.hovered()->bounds, innerBounds);
        overlay.hide();
    }
    void magnifierToggleDefaultsOn() {
        Editor editor;
        auto button=editor.findChild<QPushButton *>("toggleMagnifier");
        auto canvas=editor.findChild<Canvas *>();
        QVERIFY(button && canvas); QVERIFY(button->isChecked()); QVERIFY(canvas->magnifierEnabled());
        button->click(); QVERIFY(!canvas->magnifierEnabled());
        button->click(); QVERIFY(canvas->magnifierEnabled());
        auto doc=fromImage(QImage(800,600,QImage::Format_RGB32),"file","预览");
        doc.image.fill(Qt::white); doc.png=encodePng(doc.image);
        canvas->setDocument(&doc); canvas->setMode(Canvas::Rectangle); canvas->setZoom(1);
        canvas->show(); editor.resize(1100,800); editor.show();
        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,QPoint(100,100));
        QMouseEvent move(QEvent::MouseMove,QPointF(300,250),QPointF(300,250),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&move);
        QDir().mkpath("../artifacts/capture-preview");
        canvas->grab().save("../artifacts/capture-preview/editor-magnifier.png");
    }
    void captureArrowAdjustmentSurvivesRelease() {
        ScreenFrame frame;
        frame.image=QImage(600,400,QImage::Format_RGB32);
        frame.image.fill(Qt::white);
        frame.logicalGeometry=QRect(0,0,300,200);
        Overlay overlay(frame);
        overlay.show();
        QSignalSpy accepted(&overlay,&Overlay::accepted);
        QTest::mousePress(&overlay,Qt::LeftButton,Qt::NoModifier,QPoint(20,20));
        QMouseEvent move(QEvent::MouseMove,QPointF(80,60),QPointF(80,60),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(&overlay,&move);
        QTest::keyClick(&overlay,Qt::Key_Right);
        QTest::keyClick(&overlay,Qt::Key_Down);
        QTest::mouseRelease(&overlay,Qt::LeftButton,Qt::NoModifier,QPoint(80,60));
        // Releasing keeps the region and the arrows that were pressed while it was
        // being drawn are still part of it; 批注 is what hands it on.
        QCOMPARE(accepted.count(),0);
        QTest::keyClick(&overlay,Qt::Key_Return);
        QCOMPARE(accepted.count(),1);
        QCOMPARE(accepted.first().first().toRect(),dragRect(QPoint(40,40),QPoint(161,121),frame.image.size()));
    }
    void firstManualStartShowsGuideInsteadOfCapture() {
        QTemporaryDir directory;
        const auto stateFile = directory.filePath("settings.ini");
        auto settings = quietSettings();
        settings.captureOnStartup = true;
        Controller controller(nullptr, settings, stateFile);
        auto editor = editorOf(controller);
        QVERIFY(editor);
        controller.start(false, {}, false, !hasSeenGuide(stateFile));
        QTRY_VERIFY(editor->isVisible() && editor->guideActive());
        QVERIFY(editor->hasDocument());
        QVERIFY(!hasSeenGuide(stateFile));
        QVERIFY(editor->document().notes.isEmpty());
        QVERIFY(!editor->document().dirty);
        editor->dismissGuide();
        QVERIFY(hasSeenGuide(stateFile));
        QVERIFY(!editor->guideActive());
        QVERIFY(editor->hasDocument());
        editor->hide();
    }
    void openWindowStartupShowsEmptyEditorWithoutCapture() {
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.captureOnStartup = true;
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
#ifdef Q_OS_WIN
        StartupFlowTestAccess::useLegacyUi(controller);
#endif
        int captures = 0;
        StartupFlowTestAccess::countCaptures(controller, captures);
        auto editor = editorOf(controller);
        QVERIFY(editor);
        controller.start(false, {}, false, true, true);
        QVERIFY(editor->isVisible());
        QVERIFY(!editor->hasDocument());
        QVERIFY(!editor->guideActive());
        QCOMPARE(captures, 0);
    }
    void loginLaunchDefersGuideUntilManualActivation() {
        QTemporaryDir directory;
        const auto stateFile = directory.filePath("settings.ini");
        auto settings = quietSettings();
        settings.captureOnStartup = true;
        Controller controller(nullptr, settings, stateFile);
        auto editor = editorOf(controller);
        QVERIFY(editor);
        controller.start(false, {}, true, true);
        QTest::qWait(400); // A capture would have created its native overlay by now.
        QVERIFY(!editor->isVisible());
        QVERIFY(!editor->hasDocument());
        QVERIFY(!editor->guideActive());
        for (auto widget : QApplication::topLevelWidgets())
            QVERIFY(qobject_cast<Overlay *>(widget) == nullptr);
        QVERIFY(!hasSeenGuide(stateFile));
        controller.activate();
        QTRY_VERIFY(editor->isVisible() && editor->guideActive());
        editor->dismissGuide();
        QVERIFY(hasSeenGuide(stateFile));
        editor->hide();
        controller.activate();
        QVERIFY(editor->isVisible());
        QVERIFY(!editor->guideActive());
        editor->hide();
    }
    void seenGuideDoesNotReappearOnLaterManualStartup() {
        QTemporaryDir directory;
        const auto stateFile = directory.filePath("settings.ini");
        QVERIFY(markGuideSeen(nullptr, stateFile));
        Controller controller(nullptr, quietSettings(), stateFile);
        auto editor = editorOf(controller);
        QVERIFY(editor);
        controller.start(false, {}, false, !hasSeenGuide(stateFile));
        QVERIFY(!editor->isVisible());
        QVERIFY(!editor->hasDocument());
        QVERIFY(!editor->guideActive());
        controller.showGuide();
        QTRY_VERIFY(editor->guideActive());
        editor->dismissGuide();
        QVERIFY(hasSeenGuide(stateFile));
        editor->hide();
    }
    void openingFirstImageKeepsItDuringGuide() {
        QTemporaryDir directory;
        const auto stateFile = directory.filePath("settings.ini");
        const auto imageFile = directory.filePath("original.png");
        QImage original(240, 160, QImage::Format_ARGB32);
        original.fill(QColor("#4081c4"));
        QVERIFY(original.save(imageFile));
        Controller controller(nullptr, quietSettings(), stateFile);
        auto editor = editorOf(controller);
        controller.start(false, imageFile, false, true);
        QTRY_VERIFY(editor->guideActive());
        QCOMPARE(editor->document().image.convertToFormat(original.format()), original);
        editor->dismissGuide();
        QCOMPARE(editor->document().image.convertToFormat(original.format()), original);
        editor->hide();
    }
    void settingsGuideEntryKeepsDocumentAndDiscardsDraft() {
        QTemporaryDir directory;
        const auto stateFile = directory.filePath("settings.ini");
        auto settings = quietSettings();
        QVERIFY(saveSettings(settings, nullptr, stateFile));
        Controller controller(nullptr, settings, stateFile);
        auto editor = editorOf(controller);
        QImage original(640, 480, QImage::Format_ARGB32);
        original.fill(Qt::white);
        auto document = fromImage(original, "test", "用户正在编辑的截图");
        Note note;
        note.isGlobal = true;
        note.comment = "界面更轻盈，色彩更克制。";
        document.notes.append(note);
        document.dirty = true;
        editor->setDocument(document);
        controller.showGuide();
        editor->findChild<QPushButton *>("guideNext")->click();
        QCOMPARE(editor->findChild<GuideOverlay *>()->currentStep(), 1);
        bool entryClicked = false;
        QTimer::singleShot(30, [&] {
            auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto draft = dialog->findChild<QCheckBox *>("captureOnStartup");
            auto guide = dialog->findChild<QPushButton *>("restartGuide");
            QVERIFY(draft && guide);
            draft->setChecked(!settings.captureOnStartup);
            connect(dialog, &SettingsDialog::guideRequested, dialog, [&] { entryClicked = true; });
            QTimer::singleShot(800, dialog, &QDialog::reject);
            QTest::mouseClick(guide, Qt::LeftButton);
        });
        controller.openSettings();
        QVERIFY(entryClicked);
        QTRY_VERIFY(editor->guideActive());
        QCOMPARE(editor->findChild<GuideOverlay *>()->currentStep(), 0);
        QCOMPARE(editor->document().id, document.id);
        QCOMPARE(editor->document().png, document.png);
        QVERIFY(editor->document().notes == document.notes);
        QVERIFY(editor->document().dirty);
        QCOMPARE(loadSettings(stateFile).captureOnStartup, settings.captureOnStartup);
        editor->dismissGuide();
        QVERIFY(hasSeenGuide(stateFile));
        editor->hide();
    }
#ifdef Q_OS_LINUX
    void missingWaylandShortcutPortalDoesNotBlockOtherSettings() {
        const auto previous = qgetenv("XDG_SESSION_TYPE");
        qputenv("XDG_SESSION_TYPE", "wayland");
        QTemporaryDir directory;
        const auto stateFile = directory.filePath("settings.ini");
        auto settings = quietSettings();
        settings.language = LanguageMode::SimplifiedChinese; // This test binary has no embedded QM resource.
        settings.shortcuts["capture"] = QKeySequence("Ctrl+Shift+F8");
        settings.shortcuts["annotate"] = QKeySequence("Ctrl+Shift+F9");
        Controller controller(nullptr, settings, stateFile);
        auto capture = controller.findChild<GlobalShortcut *>("captureShortcut");
        QVERIFY(capture && capture->unavailable());
        bool saved = false;
        QTimer::singleShot(0, &controller, [&] {
            auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto notice = dialog->findChild<QLabel *>("globalShortcutNotice");
            QVERIFY(notice && !notice->isHidden() && !notice->text().isEmpty());
            dialog->findChild<QCheckBox *>("captureOnStartup")->setChecked(true);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            dialog->findChild<QPushButton *>("settingsSave")->click();
            saved = dialog->result() == QDialog::Accepted;
        });
        controller.openSettings();
        QVERIFY(saved);
        const auto stored = loadSettings(stateFile);
        QVERIFY(stored.captureOnStartup);
        QCOMPARE(stored.shortcuts, settings.shortcuts);
        QVERIFY(capture->sequence().isEmpty());
        QVERIFY(capture->unavailable());
        qputenv("XDG_SESSION_TYPE", previous);
    }
#endif
    void annotationShortcutOpensEmptyWindow() {
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        auto shortcut = controller.findChild<GlobalShortcut *>("annotateShortcut");
        auto trayAction = editor ? editor->findChild<QAction *>("trayAnnotate") : nullptr;
        QVERIFY(editor && shortcut && trayAction);
        QVERIFY(!editor->isVisible());
        QVERIFY(QMetaObject::invokeMethod(shortcut, "triggered", Qt::DirectConnection));
        QVERIFY(editor->isVisible());
        QVERIFY(!editor->hasDocument());
        QVERIFY(editor->findChild<QWidget *>("emptyWell")->isVisible());

        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        editor->setDocument(fromImage(picture, "file", "现有图片"));
        editor->hide();
        trayAction->trigger();
        QTRY_VERIFY(editor->isVisible());
        QVERIFY(!editor->hasDocument());
        editor->hide();
    }
    void macTrayActivationOnlyOpensTheMenu() {
#ifndef Q_OS_MACOS
        QSKIP("Cocoa reports menu tracking as a tray Trigger.");
#else
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        StartupFlowTestAccess::holdCapture(controller);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        auto editor = editorOf(controller);
        QVERIFY(tray && editor);
        QVERIFY(QMetaObject::invokeMethod(tray, "activated", Qt::DirectConnection,
            Q_ARG(QSystemTrayIcon::ActivationReason, QSystemTrayIcon::Trigger)));
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QVERIFY(!controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        auto capture = editor->findChild<QAction *>("trayCapture");
        QVERIFY(capture);
        capture->trigger();
        QTRY_VERIFY(controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
#endif
    }
    void traySingleWaitsAndDoubleOpensEmptyWithoutCapture() {
#ifdef Q_OS_MACOS
        QSKIP("Cocoa keeps its native menu; configurable clicks are unavailable.");
#else
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        StartupFlowTestAccess::holdCapture(controller);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        auto editor = editorOf(controller);
        QVERIFY(tray && editor);
        emit tray->activated(QSystemTrayIcon::Trigger);
        QVERIFY(!controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QTRY_VERIFY(editor->isVisible());
        QVERIFY(!editor->hasDocument());
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        QVERIFY(!controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        editor->hide();
        emit tray->activated(QSystemTrayIcon::Trigger);
        QTRY_VERIFY_WITH_TIMEOUT(controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool(),
                                 QApplication::doubleClickInterval() + 1000);
#endif
    }
    void traySingleCoalescesAndExplicitActionsCancelWaiting() {
#ifdef Q_OS_MACOS
        QSKIP("Cocoa keeps the native menu.");
#else
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        int captures = 0;
        StartupFlowTestAccess::countCaptures(controller, captures);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        auto editor = editorOf(controller);
        for (int i = 0; i < 3; ++i) emit tray->activated(QSystemTrayIcon::Trigger);
        QCOMPARE(captures, 0);
        QTRY_COMPARE_WITH_TIMEOUT(captures, 1, QApplication::doubleClickInterval() + 1000);
        StartupFlowTestAccess::setCapture(controller, false);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QCOMPARE(captures, 1);
        emit tray->activated(QSystemTrayIcon::Trigger);
        emit tray->activated(QSystemTrayIcon::Context);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QCOMPARE(captures, 1);
        emit tray->activated(QSystemTrayIcon::Trigger);
        editor->findChild<QAction *>("trayAnnotate")->trigger();
        QTRY_VERIFY(editor->isVisible());
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QCOMPARE(captures, 1);
        emit tray->activated(QSystemTrayIcon::Trigger);
        auto shortcut = controller.findChild<GlobalShortcut *>("captureShortcut");
        QVERIFY(QMetaObject::invokeMethod(shortcut, "triggered", Qt::DirectConnection));
        QCOMPARE(captures, 2); // Explicit shortcut does not wait.
        StartupFlowTestAccess::setCapture(controller, false);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QCOMPARE(captures, 2);
        editor->hide();
#endif
    }
    void trayActionsCanBeSwappedAndDisabled() {
#ifdef Q_OS_MACOS
        QSKIP("Cocoa keeps the native menu.");
#else
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.traySingleClick = "annotate";
        settings.trayDoubleClick = "capture";
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        int captures = 0;
        StartupFlowTestAccess::countCaptures(controller, captures);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        auto editor = editorOf(controller);
        emit tray->activated(QSystemTrayIcon::Trigger);
        QTRY_VERIFY_WITH_TIMEOUT(editor->isVisible(), QApplication::doubleClickInterval() + 1000);
        QCOMPARE(captures, 0);
        editor->hide();
        emit tray->activated(QSystemTrayIcon::Trigger);
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QCOMPARE(captures, 1);
        StartupFlowTestAccess::setCapture(controller, false);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QVERIFY(!editor->isVisible());
        settings.traySingleClick = settings.trayDoubleClick = "none";
        Controller disabled(nullptr, settings, directory.filePath("disabled.ini"));
        auto disabledTray = disabled.findChild<QSystemTrayIcon *>("edithereTray");
        emit disabledTray->activated(QSystemTrayIcon::Trigger);
        emit disabledTray->activated(QSystemTrayIcon::DoubleClick);
        emit disabledTray->activated(QSystemTrayIcon::Trigger);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QVERIFY(!editorOf(disabled)->isVisible());
        QVERIFY(!disabled.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
#endif
    }
    void pendingTrayClickCannotOutliveAModalDialog() {
#ifdef Q_OS_MACOS
        QSKIP("Cocoa keeps the native menu.");
#else
        QTemporaryDir directory;
        auto settings = quietSettings(); settings.traySingleClick = "annotate";
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        auto editor = editorOf(controller);
        emit tray->activated(QSystemTrayIcon::Trigger);
        QDialog modal(editor); modal.setModal(true); modal.show();
        QTRY_COMPARE(QApplication::activeModalWidget(), &modal);
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QVERIFY(!editor->isVisible());
        modal.reject();
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QVERIFY(!editor->isVisible());
#endif
    }
    void trayShowPreservesDocumentAndShowsEmptyWithoutCapture() {
#ifdef Q_OS_MACOS
        QSKIP("Cocoa keeps the native menu.");
#else
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.trayDoubleClick = "show";
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        int captures = 0;
        StartupFlowTestAccess::countCaptures(controller, captures);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        auto editor = editorOf(controller);
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QVERIFY(editor->isVisible());
        QVERIFY(!editor->hasDocument());
        QImage picture(120, 80, QImage::Format_RGB32); picture.fill(Qt::blue);
        auto document = fromImage(picture, "file", "保留当前文档"); document.dirty = true;
        editor->setDocument(document); editor->hide();
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QVERIFY(editor->isVisible());
        QCOMPARE(editor->document().id, document.id);
        QCOMPARE(editor->document().png, document.png);
        QVERIFY(editor->document().dirty);
        QCOMPARE(captures, 0);
        editor->hide();
#endif
    }
    void windowsNativeTrayDoubleReleaseAndThirdClick() {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows") QSKIP("Requires native Windows Qt tray backend.");
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        int captures = 0;
        StartupFlowTestAccess::countCaptures(controller, captures);
        HWND window = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND candidate, LPARAM out) -> BOOL {
            wchar_t title[64]{}; GetWindowTextW(candidate, title, 64);
            if (QString::fromWCharArray(title) == "QTrayIconMessageWindow") {
                *reinterpret_cast<HWND *>(out) = candidate; return FALSE;
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&window));
        QVERIFY(window);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        QSignalSpy activations(tray, &QSystemTrayIcon::activated);
        // Deliver shell notifications through Qt's real HWND and native WndProc,
        // not synthetic activated signals. ID 0 and WM_APP+101 are Qt 6.8.3's contract.
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(NIN_SELECT, 0));
        QCOMPARE(captures, 0);
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(WM_LBUTTONDBLCLK, 0));
        QVERIFY(editorOf(controller)->isVisible());
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(NIN_SELECT, 0));
        QCOMPARE(activations.count(), 2); // Qt consumes second release.
        QTest::qWait(QApplication::doubleClickInterval() + 30);
        QCOMPARE(captures, 0);
        editorOf(controller)->hide();
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(NIN_SELECT, 0));
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(WM_LBUTTONDBLCLK, 0));
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(NIN_SELECT, 0));
        SendMessageW(window, WM_APP + 101, 0, MAKELPARAM(NIN_SELECT, 0));
        QCOMPARE(activations.count(), 5); // Third click is independent, even immediately after double.
        QTRY_COMPARE_WITH_TIMEOUT(captures, 1, QApplication::doubleClickInterval() + 1000);
#else
        QSKIP("Windows-only native shell message test.");
#endif
    }
    void trayOpenUsesTheExistingFilePicker() {
#ifdef Q_OS_MACOS
        QSKIP("Cocoa uses explicit native menu actions.");
#else
        QTemporaryDir directory;
        const auto input = directory.filePath("tray-input.png");
        QImage picture(120, 80, QImage::Format_RGB32); picture.fill(Qt::blue);
        QVERIFY(picture.save(input));
        auto settings = quietSettings(); settings.trayDoubleClick = "open";
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        int captures = 0;
        StartupFlowTestAccess::countCaptures(controller, captures);
        bool picked = false;
        QTimer chooser;
        connect(&chooser, &QTimer::timeout, &controller, [&] {
            if (auto dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                picked = true;
                dialog->selectFile(input);
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            }
        });
        chooser.start(10);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        emit tray->activated(QSystemTrayIcon::Trigger);
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QTRY_VERIFY(editorOf(controller)->hasDocument());
        QVERIFY(picked);
        QCOMPARE(captures, 0);
        QCOMPARE(editorOf(controller)->document().image.size(), picture.size());
        editorOf(controller)->hide();
#endif
    }
    void openingFromTrayDoesNotInterruptCapture() {
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        StartupFlowTestAccess::holdCapture(controller);
        auto editor = editorOf(controller);
        auto open = editor ? editor->findChild<QAction *>("trayOpen") : nullptr;
        QVERIFY(editor && open);
        controller.capture();
        QVERIFY(controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        bool dialogOpened = false;
        QTimer closeUnexpectedDialog;
        closeUnexpectedDialog.setInterval(10);
        connect(&closeUnexpectedDialog, &QTimer::timeout, [&] {
            for (auto widget : QApplication::topLevelWidgets())
                if (auto dialog = qobject_cast<QFileDialog *>(widget)) {
                    dialogOpened = true;
                    dialog->reject();
                }
        });
        closeUnexpectedDialog.start();
        open->trigger();
        QTest::qWait(50);
        QVERIFY(!dialogOpened);
        QVERIFY(controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        QVERIFY(!editor->isVisible());
    }
    void agentCaptureOpensEditor_data() {
        QTest::addColumn<QString>("action");
        for (const auto *action : {"finish", "close", "timeout", "capture-timeout", "missing-display"})
            QTest::newRow(action) << QString::fromLatin1(action);
    }
    void agentCaptureOpensEditor() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test desktop.");
        QFETCH(QString, action);
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto output = fixture.filePath("feedback.json");
        int reads = 0;
        Controller controller(nullptr, quietSettings(), fixture.filePath("settings.ini"));
        ScreenFrame frame;
        frame.image = QImage(640, 480, QImage::Format_RGB32);
        frame.image.fill(Qt::blue);
        frame.logicalGeometry = QRect(QCursor::pos() - QPoint(160, 120), QSize(320, 240));
        frame.nativeGeometry = QRect(QPoint(-640, 0), frame.image.size());
        frame.nativePixels = true;
        ScreenFrame other = frame;
        other.logicalGeometry.translate(320, 0);
        other.image.fill(Qt::red);
        if (action == "capture-timeout")
            StartupFlowTestAccess::holdCapture(controller);
        else if (action == "missing-display")
            StartupFlowTestAccess::captureFixture(controller, {other}, reads, "Display unavailable");
        else
            StartupFlowTestAccess::captureFixture(controller, {other, frame}, reads);
        auto *editor = editorOf(controller);
        QVERIFY(editor);
        QSignalSpy finished(&controller, &Controller::agentSessionFinished);
        const auto session = controller.handleAgentRequest({{"command", "capture"}, {"annotate", true},
            {"imageMode", "none"}, {"output", output}, {"pageContext", "Current display"},
            {"timeout", action.endsWith("timeout") ? 1 : 1800}});
        QVERIFY(session["pending"].toBool());
        if (action == "capture-timeout" || action == "missing-display") {
            QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2500);
            QVERIFY(!editor->hasDocument());
        } else {
            QTRY_VERIFY(editor->hasDocument());
            QVERIFY(!StartupFlowTestAccess::overlay(controller));
            QCOMPARE(reads, 1);
            QCOMPARE(finished.size(), 0);
            QVERIFY(!QFileInfo::exists(output));
            QCOMPARE(editor->document().image.convertToFormat(frame.image.format()), frame.image);
            QVERIFY(editor->document().screenBounds == frame.nativeGeometry);
            QCOMPARE(editor->document().capture["page"].toString(), QString("Current display"));
            auto *finish = editor->findChild<QPushButton *>("agentFinish");
            QVERIFY(finish && finish->isVisible());
            if (action == "finish") finish->click();
            else if (action == "close") editor->close();
            else QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2500);
        }
        QVERIFY(!StartupFlowTestAccess::overlay(controller));
        QCOMPARE(finished.size(), 1);
        QCOMPARE(finished.first()[0].toString(), session["session"].toString());
        const int expectedExit = action == "finish" ? 0 : action == "close" ? 6 : action == "missing-display" ? 3 : 7;
        QCOMPARE(agentExitCode(finished.first()[1].toJsonObject()), expectedExit);
        const auto status = controller.handleAgentRequest({{"command", "status"}});
        QVERIFY(!status["agentSession"].toBool());
        QVERIFY(!status["capturing"].toBool());
        QCOMPARE(QFileInfo::exists(output), action == "finish");
        if (action == "finish") {
            QFile feedback(output);
            QVERIFY(feedback.open(QIODevice::ReadOnly));
            const auto capture = QJsonDocument::fromJson(feedback.readAll()).object()["capture"].toObject();
            QCOMPARE(capture["page"].toString(), QString("Current display"));
            QCOMPARE(capture["pageSource"].toString(), QString("agent"));
        }
    }
    void manualCaptureActions_data() {
        QTest::addColumn<QString>("action");
        for (const auto *action : {"escape", "right-click", "copy", "pin", "save", "cancel-save"})
            QTest::newRow(action) << QString::fromLatin1(action);
    }
    void manualCaptureActions() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test desktop.");
        QFETCH(QString, action);
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto png = fixture.filePath("capture.png");
        int reads = 0;
        Controller controller(nullptr, quietSettings(), fixture.filePath("settings.ini"));
        ScreenFrame frame;
        frame.image = QImage(640, 480, QImage::Format_RGB32);
        frame.image.fill(Qt::blue);
        frame.logicalGeometry = frame.nativeGeometry = frame.image.rect();
        frame.nativePixels = true;
        StartupFlowTestAccess::captureFixture(controller, {frame}, reads);
        QSignalSpy finished(&controller, &Controller::agentSessionFinished);
        QVERIFY(controller.handleAgentRequest({{"command", "capture"}})["accepted"].toBool());
        auto *overlay = StartupFlowTestAccess::overlay(controller);
        QVERIFY(overlay);
        QCOMPARE(reads, 1);
        if (action == "right-click") {
            QTest::mouseClick(overlay, Qt::RightButton, Qt::NoModifier, QPoint(20, 20));
        } else if (action == "escape") {
            QTest::keyClick(overlay, Qt::Key_Escape);
        } else {
            const QPoint start(20, 20), end(95, 90);
            QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
            QMouseEvent drag(QEvent::MouseMove, end, overlay->mapToGlobal(end), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(overlay, &drag);
            QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, end);
            QCOMPARE(overlay->selection(), dragRect(start, end, frame.image.size()));
            if (action == "copy") {
                QTest::keyClick(overlay, Qt::Key_C, Qt::ControlModifier);
                QVERIFY(!QApplication::clipboard()->image().isNull());
            } else if (action == "pin") {
                QTest::keyClick(overlay, Qt::Key_T, Qt::ControlModifier);
            } else if (action == "save" || action == "cancel-save") {
                QTimer::singleShot(0, &controller, [&] {
                    if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                        if (action == "save") {
                            dialog->selectFile(png);
                            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
                        } else {
                            dialog->reject();
                        }
                    }
                });
                QTest::keyClick(overlay, Qt::Key_S, Qt::ControlModifier);
                QCOMPARE(QFileInfo::exists(png), action == "save");
                if (action == "cancel-save") {
                    QCOMPARE(StartupFlowTestAccess::overlay(controller), overlay);
                    QVERIFY(!controller.handleAgentRequest({{"command", "status"}})["agentSession"].toBool());
                    QCOMPARE(finished.size(), 0);
                    QTest::keyClick(overlay, Qt::Key_Escape);
                }
            }
        }
        QVERIFY(!StartupFlowTestAccess::overlay(controller));
        QCOMPARE(finished.size(), 0);
        QVERIFY(!controller.handleAgentRequest({{"command", "status"}})["agentSession"].toBool());
    }

    void windowsCaptureHandsSelectionToLiveWorkbench() {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows" || !WebView2Host::runtimeAvailable())
            QSKIP("Requires the native Windows platform and WebView2 Runtime");

        WebViewTestProfile profile;
        QVERIFY(profile.activate());
        const auto &fixture = profile.fixture;

        class HideTestWindows final : public QObject {
            bool eventFilter(QObject *object, QEvent *event) override {
                if (event->type() == QEvent::Polish || event->type() == QEvent::Show) {
                    auto *widget = qobject_cast<QWidget *>(object);
                    if (widget && widget->isWindow()) widget->setAttribute(Qt::WA_DontShowOnScreen);
                }
                return false;
            }
        } hideTestWindows;
        qApp->installEventFilter(&hideTestWindows);

        auto settings = quietSettings();
        settings.shortcuts["capture"] = QKeySequence("Ctrl+Alt+Shift+F16", QKeySequence::PortableText);
        settings.autoSyncSkills = false;
        int reads = 0;
        Controller controller(nullptr, settings, fixture.filePath("settings.ini"));
        const auto *shortcut = controller.findChild<GlobalShortcut *>("captureShortcut");
        auto *editor = editorOf(controller);
        QVERIFY(shortcut && editor);
        auto *trayCapture = editor->findChild<QAction *>("trayCapture");
        QVERIFY(trayCapture);

        ScreenFrame frame;
        frame.image = QImage(640, 480, QImage::Format_RGB32);
        frame.image.fill(QColor("#184b76"));
        frame.image.setPixelColor(47, 41, QColor("#ffc35f"));
        frame.logicalGeometry = frame.nativeGeometry = frame.image.rect();
        frame.nativePixels = true;
        StartupFlowTestAccess::captureFixture(controller, {frame}, reads);

        trayCapture->trigger();
        auto *overlay = StartupFlowTestAccess::overlay(controller);
        QVERIFY(overlay && overlay->testAttribute(Qt::WA_DontShowOnScreen));
        trayCapture->trigger();
        QCOMPARE(reads, 1);
        QTest::keyClick(overlay, Qt::Key_Escape);
        QVERIFY(!StartupFlowTestAccess::overlay(controller));
        QVERIFY(!StartupFlowTestAccess::workbench(controller));

        QVERIFY(StartupFlowTestAccess::postHotkey(*shortcut, VK_F16));
        QTRY_COMPARE_WITH_TIMEOUT(reads, 2, 2000);
        overlay = StartupFlowTestAccess::overlay(controller);
        QVERIFY(overlay);
        const QPoint start(32, 32), end(190, 146);
        QTest::mousePress(overlay, Qt::LeftButton, Qt::NoModifier, start);
        QMouseEvent drag(QEvent::MouseMove, end, overlay->mapToGlobal(end), Qt::NoButton,
                         Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(overlay, &drag);
        QTest::mouseRelease(overlay, Qt::LeftButton, Qt::NoModifier, end);
        const QRect selection = overlay->selection();
        QCOMPARE(selection, dragRect(start, end, frame.image.size()));
        QVERIFY(!StartupFlowTestAccess::workbench(controller));
        QTest::keyClick(overlay, Qt::Key_Return);

        auto *workbench = StartupFlowTestAccess::workbench(controller);
        QVERIFY(workbench && workbench->testAttribute(Qt::WA_DontShowOnScreen));
        QVERIFY(workbench->hasDocument());
        QVERIFY(!StartupFlowTestAccess::overlay(controller));
        auto *host = workbench->findChild<WebView2Host *>();
        QVERIFY(host);
        QJsonObject page;
        QEventLoop loop;
        connect(host, &WebView2Host::failed, &loop, &QEventLoop::quit);
        connect(host, &WebView2Host::messageReceived, &loop, [&](const QJsonObject &message) {
            const auto method = message.value("method").toString();
            if (method == "theme.sync") {
                host->postJsonMessage({{"type", "event"}, {"event", "workspace.requestSnapshot"},
                                       {"data", QJsonObject{{"request", "capture-flow"}}}});
            } else if (method == "workspace.snapshot") {
                const auto params = message.value("params").toObject();
                if (params.value("request").toString() == "capture-flow") {
                    const auto pages = params.value("payload").toObject().value("pages").toArray();
                    if (pages.size() == 1) page = pages.first().toObject();
                    loop.quit();
                }
            }
        });
        QTimer::singleShot(10000, &loop, &QEventLoop::quit);
        loop.exec();
        QVERIFY2(!page.isEmpty(), "The workbench did not return the captured page through its JS bridge");
        QCOMPARE(page.value("width").toInt(), selection.width());
        QCOMPARE(page.value("height").toInt(), selection.height());

        const QUrl imageUrl(page.value("imageUrl").toString());
        QCOMPARE(imageUrl.host(), QStringLiteral("127.0.0.1"));
        QNetworkAccessManager network;
        auto *reply = network.get(QNetworkRequest(imageUrl));
        QEventLoop download;
        connect(reply, &QNetworkReply::finished, &download, &QEventLoop::quit);
        QTimer::singleShot(3000, &download, &QEventLoop::quit);
        if (!reply->isFinished()) download.exec();
        QVERIFY(reply->isFinished());
        QCOMPARE(reply->error(), QNetworkReply::NoError);
        auto painted = QImage::fromData(reply->readAll(), "PNG");
        QCOMPARE(painted.size(), selection.size());
        QCOMPARE(painted.pixelColor(QPoint(47, 41) - selection.topLeft()), QColor("#ffc35f"));

        bool hiddenAtCapture = false;
        StartupFlowTestAccess::checkHiddenAtCapture(controller, hiddenAtCapture);
        trayCapture->trigger();
        QVERIFY(hiddenAtCapture);
        overlay = StartupFlowTestAccess::overlay(controller);
        QVERIFY(overlay);
        QTest::keyClick(overlay, Qt::Key_Escape);
        QCOMPARE(reads, 3);
        QVERIFY(!StartupFlowTestAccess::overlay(controller));
        QVERIFY(workbench->isVisible() && workbench->hasDocument());

        QVERIFY(!workbench->hasUnsavedChanges());
        workbench->close();
        QVERIFY(!workbench->isVisible());
        const auto closedStatus = controller.handleAgentRequest({{"command", "status"}});
        QVERIFY(!closedStatus.value("hasDocument").toBool());
        QVERIFY(!closedStatus.value("dirty").toBool());

        const auto captureOutput = fixture.filePath("screen-feedback.json");
        QSignalSpy captureFinished(&controller, &Controller::agentSessionFinished);
        const auto capture = controller.handleAgentRequest({{"command", "capture"}, {"annotate", true},
            {"output", captureOutput}, {"pageContext", "AI capture page"}});
        QVERIFY(capture["pending"].toBool());
        QTRY_VERIFY(workbench->isAgentSessionActive());
        QVERIFY(!StartupFlowTestAccess::overlay(controller));
        QCOMPARE(StartupFlowTestAccess::pages(*workbench).size(), 1);
        QCOMPARE(StartupFlowTestAccess::pages(*workbench).first().document.image.size(), frame.image.size());
        QCOMPARE(captureFinished.size(), 0);
        QVERIFY(!QFileInfo::exists(captureOutput));
        StartupFlowTestAccess::rpc(*workbench, "agent.complete",
                                   {{"payload", StartupFlowTestAccess::snapshot(*workbench)}});
        QCOMPARE(captureFinished.size(), 1);
        QCOMPARE(captureFinished.first()[0].toString(), capture["session"].toString());
        QCOMPARE(agentExitCode(captureFinished.first()[1].toJsonObject()), 0);
        QCOMPARE(loadDocument(captureOutput).capture["page"].toString(), QString("AI capture page"));
        QVERIFY(!workbench->isAgentSessionActive());

        const auto input = fixture.filePath("review.png");
        QVERIFY(painted.save(input));
        QVERIFY(controller.handleAgentRequest({{"command", "open"}, {"input", input}}).value("ok").toBool());
        QVERIFY(workbench->hasDocument() && !workbench->hasUnsavedChanges());
        QJsonObject annotate{{"protocol", 1}, {"command", "annotate"}, {"input", input},
                             {"output", fixture.filePath("feedback.json")}, {"timeout", 1}};
        QSignalSpy finished(&controller, &Controller::agentSessionFinished);
        QVERIFY(controller.handleAgentRequest(annotate).value("pending").toBool());
        QVERIFY(workbench->isAgentSessionActive());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 2500);
        QCOMPARE(agentExitCode(finished[0][1].toJsonObject()), 7);
        QVERIFY(workbench->hasDocument() && !workbench->isAgentSessionActive());

        const auto token = randomIpcToken();
        AgentServer server(controller, token);
        const auto socketName = "eh-" + uniqueId();
        QVERIFY(server.listen(socketName));
        QLocalSocket client;
        client.connectToServer(socketName);
        QVERIFY(client.waitForConnected(1000));
        annotate["token"] = QString::fromLatin1(token);
        annotate["timeout"] = 60;
        client.write(encodeAgentMessage(annotate));
        client.flush();
        QTRY_VERIFY(workbench->isAgentSessionActive());
        client.abort();
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(agentExitCode(finished[1][1].toJsonObject()), 6);
        QVERIFY(workbench->hasDocument() && !workbench->isAgentSessionActive());

        frame.selectionComplete = true;
        StartupFlowTestAccess::captureFixture(controller, {frame}, reads);
        const auto abortedOutput = fixture.filePath("aborted-feedback.json");
        const QJsonObject retry{{"command", "capture"}, {"annotate", true}, {"output", abortedOutput}};
        QVERIFY(controller.handleAgentRequest(retry)["pending"].toBool());
        QTRY_VERIFY(workbench->isAgentSessionActive());
        QTimer::singleShot(0, workbench, [] {
            if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
                dialog->button(QMessageBox::Yes)->click();
        });
        workbench->close();
        QCOMPARE(finished.size(), 3);
        QCOMPARE(agentExitCode(finished[2][1].toJsonObject()), 6);
        QVERIFY(!workbench->isAgentSessionActive());

        QVERIFY(controller.handleAgentRequest(retry)["pending"].toBool());
        QTRY_VERIFY(workbench->isAgentSessionActive());
        emit workbench->webviewFailed("Test WebView2 failure");
        QCOMPARE(finished.size(), 4);
        QCOMPARE(finished[3][1].toJsonObject()["error"].toObject()["code"].toString(), QString("capture_failed"));
        QVERIFY(!controller.handleAgentRequest({{"command", "status"}})["agentSession"].toBool());
        QVERIFY(!QFileInfo::exists(abortedOutput));
#else
        QSKIP("Requires the native Windows platform and WebView2 Runtime");
#endif
    }
    void workbenchConstructionDoesNotStartCredentialReads() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Runs against the offscreen platform.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto existingChildren = qApp->children();
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        for (auto *child : qApp->children()) {
            if (!existingChildren.contains(child))
                QVERIFY(!child->inherits("QKeychain::ReadPasswordJob"));
        }
    }

    void imageRpcResultCarriesOptionalErrorCode() {
        const QJsonObject data{{"pasted", true}};
        const auto success = StartupFlowTestAccess::rpcResult(true, data, "unused", "unused");
        QCOMPARE(success, (QJsonObject{{"type", "rpcResult"}, {"id", 12}, {"ok", true}, {"data", data}}));
        const auto failure = StartupFlowTestAccess::rpcResult(false, data, "unreadable", "image_unreadable");
        QCOMPARE(failure, (QJsonObject{{"type", "rpcResult"}, {"id", 12}, {"ok", false},
                                      {"error", "unreadable"}, {"errorCode", "image_unreadable"}}));
        QVERIFY(!StartupFlowTestAccess::rpcResult(false, {}, "other error", {}).contains("errorCode"));
    }

    void invalidAgentSubmissionKeepsSessionAndDraftCanBeSaved() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated file dialog.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        QVERIFY(diagnostics::start({fixture.filePath("logs")}));
        const auto stopLogs = qScopeGuard([] { diagnostics::stop(); });
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(160, 100, QImage::Format_RGB32);
        image.fill(Qt::blue);
        window.openCapturedDocument(fromImage(image, "file", "Private page name"));
        window.openCapturedDocument(fromImage(image, "file", "Second private page name"));
        const auto &pages = StartupFlowTestAccess::pages(window);
        const auto output = fixture.filePath("feedback.json");
        window.setAgentSession(true, output, {}, {}, "test-validation-session");
        QSignalSpy completed(&window, &B2Window::agentSessionCompleted);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);

        const QJsonObject rect{{"x1", 2}, {"y1", 2}, {"x2", 50}, {"y2", 40}};
        QJsonObject first{{"id", "private-note-id"}, {"kind", "region"}, {"number", 4},
                          {"rect", rect}, {"text", "first text"}};
        QJsonObject second{{"id", "private-note-id"}, {"kind", "region"}, {"number", 12},
                           {"rect", rect}, {"text", ""}};
        QJsonArray parsedPages{
            QJsonObject{{"id", pages[0].id}, {"annotations", QJsonArray{first}}},
            QJsonObject{{"id", pages[1].id}, {"annotations", QJsonArray{second}}},
        };
        const auto call = [&](const QString &method) {
            StartupFlowTestAccess::rpc(window, method, {{"payload", QJsonObject{{"pages", parsedPages}}}});
        };
        call("agent.complete");
        QCOMPARE(response["ok"].toBool(), false);
        QCOMPARE(response["errorCode"].toString(), "validation_failed");
        const auto issues = response["errorDetails"].toObject()["issues"].toArray();
        QCOMPARE(issues.size(), 1);
        const auto issue = issues.first().toObject();
        QCOMPARE(issue["reason"].toString(), "empty_text");
        QCOMPARE(issue["pageId"].toString(), pages[1].id);
        QCOMPARE(issue["pageIndex"].toInt(), 2);
        QCOMPARE(issue["noteNumber"].toInt(), 12);
        QCOMPARE(issue["noteIndex"].toInt(), 1);
        QCOMPARE(issue["noteId"].toString(), "private-note-id");
        QVERIFY(!QFileInfo::exists(output));
        QVERIFY(completed.isEmpty());

        QFile log(diagnostics::logFiles().last());
        QVERIFY(log.open(QIODevice::ReadOnly));
        QByteArray failure;
        while (!log.atEnd()) {
            const auto line = log.readLine();
            if (line.contains("b2.agent_complete_failed")) failure = line;
        }
        QVERIFY(!failure.isEmpty());
        QVERIFY(!failure.contains("private-note-id"));
        QVERIFY(!failure.contains("private page name"));
        QVERIFY(!failure.contains("first text"));
        QVERIFY(!failure.contains("[redacted]"));
        const auto fields = QJsonDocument::fromJson(failure).object()["fields"].toObject();
        QCOMPARE(fields["session"].toString(), "test-validation-session");
        QCOMPARE(fields["pageIndex"].toInt(), 2);
        QCOMPARE(fields["actual"].toInt(-1), 0);
        QCOMPARE(fields["expected"].toString(), "non_empty");

        QJsonObject malformed{{"id", ""}, {"kind", "region"}, {"number", 15}, {"text", "Malformed box"}};
        QJsonObject duplicate = first;
        duplicate["number"] = 16;
        QJsonArray malformedPages = parsedPages;
        malformedPages[1] = QJsonObject{{"id", pages[1].id},
            {"annotations", QJsonArray{malformed, first, duplicate}}};
        const auto originalPages = parsedPages;
        parsedPages = malformedPages;
        for (const auto &method : {"clipboard.copyJsonText", "clipboard.copyFeedbackBundle", "file.saveText"}) {
            call(QString::fromLatin1(method));
            QCOMPARE(response["errorCode"].toString(), "validation_failed");
            const auto rejected = response["errorDetails"].toObject()["issues"].toArray();
            QCOMPARE(rejected.size(), 3);
            QCOMPARE(rejected[0].toObject()["reason"].toString(), "empty_id");
            QCOMPARE(rejected[1].toObject()["reason"].toString(), "invalid_geometry");
            QCOMPARE(rejected[2].toObject()["reason"].toString(), "duplicate_id");
            QCOMPARE(rejected[2].toObject()["noteIndex"].toInt(), 3);
            QCOMPARE(rejected[2].toObject()["noteNumber"].toInt(), 16);
        }
        parsedPages = originalPages;

        const auto saveDraft = [&](const QString &selected) {
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                dialog->selectFile(selected);
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            });
            StartupFlowTestAccess::rpc(window, "file.saveText",
                {{"defaultName", "edithere-draft.json"}, {"text", "{\"schemaVersion\":\"edithere-draft-snapshot-1\"}"}});
        };
        saveDraft(output);
        QCOMPARE(response["ok"].toBool(), false);
        QVERIFY(!QFileInfo::exists(output));
        const auto draft = fixture.filePath("draft.json");
        saveDraft(draft);
        QVERIFY(response["data"].toObject()["saved"].toBool());
        QVERIFY(QFileInfo::exists(draft));
        QVERIFY(completed.isEmpty());

        second["text"] = "Corrected text";
        parsedPages[1] = QJsonObject{{"id", pages[1].id}, {"annotations", QJsonArray{second}}};
        call("agent.complete");
        QCOMPARE(response["ok"].toBool(), true);
        QCOMPARE(completed.size(), 1);
        QFile result(output);
        QVERIFY(result.open(QIODevice::ReadOnly));
        const auto feedback = QJsonDocument::fromJson(result.readAll()).object();
        QCOMPARE(feedback["schemaVersion"].toString(), QString(ImageSetFeedbackVersion));
        QCOMPARE(feedback["pages"].toArray().size(), 2);
        call("agent.complete");
        QCOMPARE(response["ok"].toBool(), false);
        QCOMPARE(completed.size(), 1);
    }

    void clipboardExpiryOnlyRemovesUnmodifiedOwnedBundles() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        FeedbackBundle bundle;
        bundle.json = "{}";
        bundle.files.insert("feedback.png", "original");
        const auto copy = [&](ClipboardNaming naming) {
            const auto urls = writeClipboardFeedback(bundle, fixture.path(), naming);
            return QFileInfo(urls.first().toLocalFile()).dir();
        };
        const auto plain = fixture.filePath("edithere-personal.json");
        saveBytes(plain, "not a cache file");
        const auto old = copy(ClipboardNaming::Fixed);
        const auto extra = copy(ClipboardNaming::FirstComment);
        const auto modified = copy(ClipboardNaming::Fixed);
        saveBytes(extra.filePath("holiday.png"), "my picture");
        saveBytes(modified.filePath("feedback.png"), "replaced"); // Same byte length.
        const auto age = [](const QFileInfo &info) {
            QFile file(info.absoluteFilePath());
            QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-9), QFileDevice::FileModificationTime));
        };
        age(QFileInfo(plain));
        for (const QDir &dir : {old, extra, modified}) {
            for (const auto &file : dir.entryInfoList(QDir::Files | QDir::Hidden)) age(file);
        }

        const auto fresh = copy(ClipboardNaming::FirstComment);
        QVERIFY(fresh.exists("feedback.json"));
        QVERIFY(!old.exists());
        QVERIFY(QFileInfo::exists(plain));
        QVERIFY(extra.exists("holiday.png"));
        QVERIFY(extra.exists("feedback.json"));
        QVERIFY(modified.exists("feedback.png"));

        const auto before = QDir(fixture.path()).entryList();
        bundle.files.insert("../invalid.png", "rejected");
        QVERIFY_EXCEPTION_THROWN(writeClipboardFeedback(bundle, fixture.path()), std::runtime_error);
        QCOMPARE(QDir(fixture.path()).entryList(), before);
    }

    void manualSaveReservesOnlyTheAgentsActualDestinations() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto output = fixture.filePath("feedback.json");
        FeedbackExportOptions options;
        const auto check = [&](QString name, QStringList pages = {}, QStringList frames = {}) {
            requireUnreservedSavePath(fixture.filePath(name), output, options, pages, frames);
        };
        QVERIFY_EXCEPTION_THROWN(check("feedback.json"), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(check("feedback.png"), std::runtime_error);
        check("feedback.annotated.png");
        options.preview = true;
        QVERIFY_EXCEPTION_THROWN(check("feedback.annotated.png"), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(check("page-2-details-feedback.png", {"home", "details"}), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(check("frame-abc.annotated.png", {}, {"abc"}), std::runtime_error);
        check("another.png");
        check("feedback.png", {"home", "details"});
        options.mode = ImageExportMode::Embedded;
        check("feedback.png");
        QVERIFY(QDir(fixture.path()).mkdir("copies"));
        check("copies/feedback.json");
    }

    void workbenchManualSavesCannotConsumePendingAgentOutput() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses isolated file dialogs.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto settings = quietSettings();
        settings.imageExportMode = ImageExportMode::Embedded;
        B2Window window(settings, fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::blue);
        window.openCapturedDocument(fromImage(image, "screen", "Capture"));
        window.setPageContext("Unsaved context");
        const auto snapshot = StartupFlowTestAccess::snapshot(window);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        const auto output = fixture.filePath("agent.json");
        window.setAgentSession(true, output);
        for (const auto method : {"file.saveText", "file.saveProject", "file.saveImage"}) {
            const auto selected = QString(method) == "file.saveImage" ? fixture.filePath("feedback.png") : output;
            QTimer::singleShot(0, &window, [selected] {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                dialog->selectFile(selected);
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            });
            response = {};
            StartupFlowTestAccess::rpc(window, method, {{"payload", snapshot}, {"defaultName", "copy.json"},
                {"pngBase64", QString::fromLatin1(encodePng(image).toBase64())}});
            QCOMPARE(response.value("ok"), QJsonValue(false));
            QVERIFY(!QFileInfo::exists(selected));
            QVERIFY(window.hasUnsavedChanges());
            QVERIFY(window.isAgentSessionActive());
        }
        StartupFlowTestAccess::rpc(window, "agent.complete", {{"payload", snapshot}});
        QCOMPARE(response.value("ok"), QJsonValue(true));
        QVERIFY(QFileInfo::exists(output));
        QVERIFY(!window.hasUnsavedChanges());
    }

    void workbenchImageUrlsNeverServeReplacementPixels() {
        B2AssetServer server;
        if (!server.start()) QSKIP("Requires built desktop frontend assets.");
        QNetworkAccessManager network;
        const auto fetch = [&](const QString &url) {
            auto *reply = network.get(QNetworkRequest(QUrl(url)));
            QSignalSpy done(reply, &QNetworkReply::finished);
            if (!reply->isFinished()) done.wait(3000);
            const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto png = reply->readAll();
            reply->deleteLater();
            return std::pair(status, png);
        };
        const QString id = QStringLiteral("相同页面 #%25");
        QImage image(40, 32, QImage::Format_RGB32);
        image.fill(Qt::red);
        const auto first = server.registerImage(id, image);
        QCOMPARE(fetch(first).second, encodePng(image));
        image.fill(Qt::blue);
        const auto second = server.registerImage(id, image);
        QVERIFY(first != second);
        QCOMPARE(fetch(first).first, 404);
        QCOMPARE(fetch(second).second, encodePng(image));
        server.removeImage(id);
        QCOMPARE(fetch(second).first, 404);
        const auto third = server.registerImage(id, image);
        QCOMPARE(fetch(second).first, 404);
        QCOMPARE(fetch(third).first, 200);
    }

    void workbenchDetectionFollowsPixelsWhenAPageIdIsReused() {
        QTemporaryDir directory;
        B2Window window(quietSettings(), directory.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(200, 100, QImage::Format_RGB32);
        image.fill(Qt::white);
        auto kept = fromImage(image, "file", "Other page");
        kept.blocksDetected = true;
        window.openCapturedDocument(kept);
        auto replacement = fromImage(image, "file", "Blank");
        QPainter painter(&image);
        painter.fillRect(20, 0, 120, 100, Qt::black);
        painter.end();
        QVERIFY(!detectBlocks(image).isEmpty());
        auto original = fromImage(image, "file", "Black box");
        replacement.id = original.id;
        // No event processing between append and replacement. The old result
        // must never be delivered to the blank page with the same ID.
        window.openCapturedDocument(original);
        StartupFlowTestAccess::rpc(window, "page.remove", {{"pageId", original.id}});
        window.openCapturedDocument(replacement);
        const auto &pages = StartupFlowTestAccess::pages(window);
        QTRY_VERIFY(pages.last().document.blocksDetected);
        QCOMPARE(pages.last().id, original.id);
        QVERIFY(pages.last().document.candidates.isEmpty());
    }

    void workbenchLateCloseCannotDiscardAReplacement() {
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.confirmBeforeDiscard = false;
        B2Window window(settings, directory.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::blue);
        auto first = fromImage(image, "screen", "First");
        first.blocksDetected = true;
        window.openCapturedDocument(first);
        const auto generation = StartupFlowTestAccess::snapshot(window).value("generation");
        StartupFlowTestAccess::rpc(window, "window.close", {{"generation", generation}});
        window.openCapturedDocument(first, true);
        QCoreApplication::processEvents();
        QVERIFY(window.hasDocument());
        QVERIFY(window.isVisible());
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        StartupFlowTestAccess::rpc(window, "window.close", {{"generation", generation}});
        QCOMPARE(response["ok"], QJsonValue(false));
        QCoreApplication::processEvents();
        QVERIFY(window.hasDocument());
    }

    void workbenchModalSaveCannotPublishFromAReplacedWorkspace() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        B2Window window(quietSettings(), directory.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::red);
        auto doc = fromImage(image, "screen", "First");
        doc.blocksDetected = true;
        window.openCapturedDocument(doc);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        for (const auto method : {"file.saveImage", "file.saveText"}) {
            const auto dest = directory.filePath(QString(method) == "file.saveImage" ? "old.png" : "old.json");
            const auto snapshot = StartupFlowTestAccess::snapshot(window);
            bool switched = false;
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                window.openCapturedDocument(doc, true);
                switched = true;
                dialog->selectFile(dest);
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            });
            StartupFlowTestAccess::rpc(window, method, {{"generation", snapshot["generation"]}, {"payload", snapshot},
                {"defaultName", QFileInfo(dest).fileName()}, {"pngBase64", QString::fromLatin1(doc.png.toBase64())}});
            QVERIFY(switched);
            QCOMPARE(response["ok"], QJsonValue(false));
            QVERIFY(!QFileInfo::exists(dest));
        }
    }

    void workbenchRejectsStaleAndInvalidPixelsBeforeChangingState() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated clipboard.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto settings = quietSettings();
        settings.feedbackDir = fixture.path();
        B2Window window(settings, fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::blue);
        auto doc = fromImage(image, "screen", "Capture");
        doc.blocksDetected = true;
        window.openCapturedDocument(doc);
        auto *clipboard = QGuiApplication::clipboard();
        clipboard->setText("untouched");
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        const auto snapshot = StartupFlowTestAccess::snapshot(window);
        auto stale = snapshot;
        stale["generation"] = snapshot["generation"].toInt() - 1;
        const auto page = snapshot["pages"].toArray().first().toObject();
        const auto png = encodePng(image.copy(0, 0, 40, 30));
        QJsonObject params{{"pageId", page["id"]}, {"generation", stale["generation"]},
                           {"page", page}, {"pngBase64", QString::fromLatin1(png.toBase64())}};
        const auto reject = [&](const QString &method, const QJsonObject &args) {
            response = {};
            StartupFlowTestAccess::rpc(window, method, args);
            QCOMPARE(response.value("ok"), QJsonValue(false));
            QCOMPARE(clipboard->text(), "untouched");
            QCOMPARE(StartupFlowTestAccess::snapshot(window), snapshot);
            QVERIFY(!window.hasUnsavedChanges());
        };
        reject("image.updatePage", params);
        reject("clipboard.copyImage", params);
        for (const auto method : {"clipboard.copyFeedbackBundle", "clipboard.copyJsonText"}) {
            reject(method, {{"payload", stale}});
            auto changed = snapshot;
            changed["changedSinceSnapshot"] = true;
            reject(method, {{"payload", changed}});
        }
        params.remove("page");
        QSignalSpy pinned(&window, &B2Window::pinImageRequested);
        reject("clipboard.copyImage", params);
        reject("pin.page", params);
        QCOMPARE(pinned.count(), 0);
        params["generation"] = snapshot["generation"];
        for (const auto &invalid : {png.toBase64() + "!", png.chopped(12).toBase64(), QByteArray("not a png").toBase64()}) {
            params["pngBase64"] = QString::fromLatin1(invalid);
            for (const auto method : {"image.updatePage", "clipboard.copyImage", "pin.page", "file.saveImage"})
                reject(method, params);
        }
        params["pngBase64"] = QString::fromLatin1(png.toBase64());
        StartupFlowTestAccess::rpc(window, "image.updatePage", params);
        QCOMPARE(response.value("ok"), QJsonValue(true));
        QCOMPARE(StartupFlowTestAccess::pages(window).first().document.image.size(), QSize(40, 30));
        QVERIFY(window.hasUnsavedChanges());
    }

    void workbenchRedactionAndExplicitClearingDiscardRecognizedText() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto settings = quietSettings();
        settings.includeRecognizedText = true;
        B2Window window(settings, fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::blue);
        auto doc = fromImage(image, "screen", "Screen");
        Note note;
        note.isPoint = false;
        note.rect = QRect(10, 10, 40, 30);
        note.comment = "Change the label";
        note.recognizedText = {{"engine", "test"}, {"text", "private OCR"}};
        doc.notes.append(note);
        window.openCapturedDocument(doc);
        auto payload = StartupFlowTestAccess::snapshot(window);
        auto page = payload["pages"].toArray().first().toObject();
        auto ann = page["annotations"].toArray().first().toObject();
        FeedbackExportOptions options;
        options.mode = ImageExportMode::Embedded;
        for (int i = 0; i < 3; ++i) {
            auto input = ann;
            if (i == 0) input.remove("ocrtext");
            if (i == 1) input["ocrtext"] = "  ";
            if (i == 2) {
                image.fill(Qt::black);
                page["redactedPngBase64"] = QString::fromLatin1(encodePng(image).toBase64());
            }
            page["annotations"] = QJsonArray{input};
            payload["pages"] = QJsonArray{page};
            const auto output = fixture.filePath(QString("feedback-%1.json").arg(i));
            window.setAgentSession(true, output, options);
            StartupFlowTestAccess::rpc(window, "agent.complete", {{"payload", payload}});
            QVERIFY(QFileInfo::exists(output));
            const auto restored = loadDocument(output);
            QCOMPARE(restored.notes.size(), 1);
            QCOMPARE(restored.notes.first().recognizedText.isEmpty(), i != 0);
            QCOMPARE(restored.notes.first().comment, note.comment);
            if (i == 2) QCOMPARE(restored.image.pixelColor(20, 20), QColor(Qt::black));
        }
        QCOMPARE(StartupFlowTestAccess::pages(window).first().document.notes.first().recognizedText, note.recognizedText);
    }

    void workbenchMergesCaptureAndImageDetections() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(800, 400, QImage::Format_RGB32);
        image.fill(Qt::white);
        const QRect field(60, 200, 480, 100), button(80, 220, 90, 56), neighbor(560, 200, 180, 100);
        QPainter painter(&image);
        painter.fillRect(field, QColor("#303030"));
        painter.fillRect(button, QColor("#808080"));
        painter.fillRect(neighbor, QColor("#303030"));
        painter.end();

        // The screen and its crop are downsampled separately. The first outline
        // has already been published by the time the second pass finishes.
        auto doc = fromImage(image, "screen", "Capture");
        const QRect captured = field.adjusted(1, 1, -2, -2);
        doc.candidates.append({captured, {{"source", "vision"}, {"method", "color-region"}}});
        window.openCapturedDocument(doc);
        const auto &pages = StartupFlowTestAccess::pages(window);
        QTRY_VERIFY(pages.first().document.blocksDetected);
        const auto blocks = pages.first().blocks();
        QVERIFY(!blocks.isEmpty());
        QCOMPARE(blocks.first().toObject()["source"].toObject(), rectJson(captured));
        QList<QRect> bounds;
        for (const auto &block : blocks)
            bounds.append(jsonRect(block.toObject()["source"].toObject()));
        QCOMPARE(bounds.count(captured), 1);
        QVERIFY(!bounds.contains(field));
        QVERIFY(bounds.contains(button));
        QVERIFY(bounds.contains(neighbor));
        QVERIFY(!window.hasUnsavedChanges());
    }

    void workbenchCaptureCandidatesDoNotSuppressVisualDetection() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(160, 100, QImage::Format_RGB32);
        image.fill(Qt::white);
        auto doc = fromImage(image, "screen", "Capture");
        doc.candidates.append({QRect(20, 20, 40, 36), {}});
        window.openCapturedDocument(doc);
        const auto &pages = StartupFlowTestAccess::pages(window);
        QTRY_VERIFY(pages.first().document.blocksDetected);
        QVERIFY(!pages.first().document.candidates.isEmpty());
        QCOMPARE(pages.first().document.candidates.first().bounds, doc.candidates.first().bounds);
        QVERIFY(!window.hasUnsavedChanges());
    }

    void workbenchKeepsAgentPageContextAndRespectsExportPreferences() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto settings = quietSettings();
        settings.includeWindowTitle = false;
        settings.includeRecognizedText = false;
        B2Window window(settings, fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(100, 160, QImage::Format_RGB32);
        image.fill(Qt::blue);
        auto doc = fromImage(image, "screen", "Screen");
        doc.capture["windowTitle"] = "Private window";
        Note note;
        note.point = QPoint(20, 30);
        note.comment = "Move the title";
        note.recognizedText = {{"text", "Private OCR"}, {"engine", "test"}};
        doc.notes.append(note);
        window.openCapturedDocument(doc);
        window.setPageContext("  Project overview  ");
        const auto payload = StartupFlowTestAccess::snapshot(window);
        QCOMPARE(payload["pages"].toArray().first().toObject()["routeHint"].toString(), "Project overview");
        const auto output = fixture.filePath("feedback.json");
        window.setAgentSession(true, output);
        StartupFlowTestAccess::rpc(window, "agent.complete", {{"payload", payload}});
        QVERIFY(QFileInfo::exists(output));
        const auto result = loadDocument(output);
        QCOMPARE(result.capture["page"].toString(), "Project overview");
        QCOMPARE(result.capture["pageSource"].toString(), "agent");
        QVERIFY(!result.capture.contains("windowTitle"));
        QCOMPARE(result.notes.size(), 1);
        QVERIFY(result.notes.first().recognizedText.isEmpty());
        const auto &original = StartupFlowTestAccess::pages(window).first().document;
        QCOMPARE(original.capture["windowTitle"].toString(), "Private window");
        QCOMPARE(original.notes.first().recognizedText["text"].toString(), "Private OCR");
    }

    void workbenchSubmitsOnlyCurrentEditsWithTheFullImageSetIndex() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(100, 160, QImage::Format_RGB32);
        image.fill(Qt::blue);
        ImageSet set;
        set.name = "Project";
        set.pages = {{"one", "Home", fromImage(image, "file", "Home")},
                     {"two", "Settings", fromImage(image, "file", "Settings")}};
        const auto input = fixture.filePath("set.edithere");
        saveBytes(input, serializeImageSet(set));
        QVERIFY(window.openMediaPath(input));
        const auto output = fixture.filePath("feedback.json");
        window.setAgentSession(true, output, {}, {}, "test-set-session");
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        auto payload = StartupFlowTestAccess::snapshot(window);
        auto pages = payload.value("pages").toArray();
        auto page = pages[1].toObject();
        page["annotations"] = QJsonArray{QJsonObject{{"id", "note"}, {"kind", "global"},
                                                    {"number", 1}, {"text", "Settings only"}}};
        pages[1] = page;
        payload["pages"] = pages;
        const auto submit = [&](const QJsonObject &snapshot) {
            response = {};
            StartupFlowTestAccess::rpc(window, "agent.complete", {{"payload", snapshot}});
        };
        auto stale = payload;
        stale["generation"] = payload["generation"].toInt() - 1;
        submit(stale);
        QCOMPARE(response.value("ok"), QJsonValue(false));
        stale = payload;
        stale["changedSinceSnapshot"] = true;
        submit(stale);
        QCOMPARE(response.value("ok"), QJsonValue(false));
        QVERIFY(window.isAgentSessionActive());
        QVERIFY(!QFileInfo::exists(output));
        submit(payload);
        QCOMPARE(response.value("ok"), QJsonValue(true));
        QFile file(output);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto feedback = QJsonDocument::fromJson(file.readAll()).object();
        QCOMPARE(feedback["schemaVersion"].toString(), QString(ImageSetFeedbackVersion));
        QCOMPARE(feedback["pageIndex"].toArray().size(), 2);
        QCOMPARE(feedback["pages"].toArray().size(), 1);
        const auto edited = feedback["pages"].toArray().first().toObject();
        QCOMPARE(edited["id"].toString(), "two");
        QCOMPARE(edited["index"].toInt(), 2);
        QCOMPARE(loadImageSet(output).pages.first().document.notes.first().comment, "Settings only");
    }

    void editedPageRequiresMatchingRenderedPixelsBeforeAgentCompletion() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage original(160, 100, QImage::Format_RGB32);
        original.fill(Qt::blue);
        window.openCapturedDocument(fromImage(original, "file", "Private page"));
        const auto output = fixture.filePath("feedback.json");
        const FeedbackExportOptions options;
        const auto sidecar = fixture.filePath(options.imageFile);
        window.setAgentSession(true, output, options, {}, "test-redaction-session");
        QSignalSpy completed(&window, &B2Window::agentSessionCompleted);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        auto payload = StartupFlowTestAccess::snapshot(window);
        auto page = payload["pages"].toArray().first().toObject();
        page["mosaics"] = QJsonArray{QJsonObject{{"x1", 0}, {"y1", 0}, {"x2", 160}, {"y2", 100}}};
        const auto submit = [&](const QJsonObject &submitted) {
            response = {};
            payload["pages"] = QJsonArray{submitted};
            StartupFlowTestAccess::rpc(window, "agent.complete", {{"payload", payload}});
        };
        const auto reject = [&](const QJsonObject &invalid) {
            submit(invalid);
            QCOMPARE(response.value("ok"), QJsonValue(false));
            QVERIFY(!response["error"].toString().isEmpty());
            QVERIFY(window.isAgentSessionActive());
            QVERIFY(completed.isEmpty());
            QVERIFY(!QFileInfo::exists(output));
            QVERIFY(!QFileInfo::exists(sidecar));
        };

        reject(page);
        page["redactedPngBase64"] = QString::fromLatin1(QByteArray("not a PNG").toBase64());
        reject(page);
        page["redactedPngBase64"] = QString::fromLatin1(encodePng(original.copy(0, 0, 80, 100)).toBase64());
        reject(page);
        QImage edited(original.size(), original.format());
        edited.fill(Qt::black);
        const auto png = encodePng(edited);
        page["redactedPngBase64"] = QString::fromLatin1(png.toBase64());
        auto stale = page;
        stale["id"] = "different-page";
        reject(stale);

        submit(page);
        QCOMPARE(response.value("ok"), QJsonValue(true));
        QCOMPARE(completed.size(), 1);
        QVERIFY(!window.isAgentSessionActive());
        QFile file(sidecar);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), png);
        QCOMPARE(loadDocument(output).image.pixelColor(80, 50), QColor(Qt::black));
    }

    void pinPageRequiresRenderedPixels() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(160, 100, QImage::Format_RGB32);
        image.fill(Qt::blue);
        window.openCapturedDocument(fromImage(image, "file", "Private page"));
        QSignalSpy pinned(&window, &B2Window::pinImageRequested);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        QJsonObject params{{"pageId", StartupFlowTestAccess::activePage(window)}};
        StartupFlowTestAccess::rpc(window, "pin.page", params);
        QCOMPARE(response.value("ok"), QJsonValue(false));
        QVERIFY(pinned.isEmpty());
        response = {};
        params["pngBase64"] = "invalid!";
        StartupFlowTestAccess::rpc(window, "pin.page", params);
        QCOMPARE(response.value("ok"), QJsonValue(false));
        QVERIFY(pinned.isEmpty());
        image.fill(Qt::black);
        params["pngBase64"] = QString::fromLatin1(encodePng(image).toBase64());
        StartupFlowTestAccess::rpc(window, "pin.page", params);
        QCOMPARE(response.value("ok"), QJsonValue(true));
        QCOMPARE(pinned.size(), 1);
        QCOMPARE(qvariant_cast<QImage>(pinned.first().first()).pixelColor(80, 50), QColor(Qt::black));
    }

    void multiFilePastePublishesOneGalleryAndKeepsEveryPageAddressable() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test clipboard.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        const auto &pages = StartupFlowTestAccess::pages(window);
        QImage image(56, 42, QImage::Format_RGB32);
        image.fill(Qt::blue);
        const auto original = fromImage(image, "screen", "First");
        window.openCapturedDocument(original);
        const auto firstId = pages.first().id;
        const auto generation = StartupFlowTestAccess::snapshot(window)["generation"].toInt();
        QSignalSpy changes(&window, &B2Window::workspaceChanged);

        const auto path = fixture.filePath("Batch.png");
        QVERIFY(image.save(path));
        const auto broken = fixture.filePath("Broken.png");
        saveBytes(broken, "not a PNG");
        auto *files = new QMimeData;
        const auto url = QUrl::fromLocalFile(path);
        files->setUrls({url, QUrl::fromLocalFile(broken), url, url});
        auto *clipboard = QGuiApplication::clipboard();
        clipboard->setMimeData(files);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        clipboard->clear();

        QCOMPARE(changes.size(), 1);
        QCOMPARE(pages.size(), 4);
        QCOMPARE(pages.first().id, firstId);
        QCOMPARE(pages[1].name, QString("Batch"));
        QCOMPARE(pages[2].name, QString("Batch 2"));
        QCOMPARE(pages[3].name, QString("Batch 3"));
        QCOMPARE(StartupFlowTestAccess::activePage(window), pages.last().id);
        QCOMPARE(StartupFlowTestAccess::snapshot(window)["generation"].toInt(), generation);
        QVERIFY(window.hasUnsavedChanges());

        // Reusing a document must not replace its earlier page in the media server.
        auto copy = original;
        copy.image.fill(Qt::red);
        copy.png = encodePng(copy.image);
        window.openCapturedDocument(std::move(copy));
        QVERIFY(pages.last().id != firstId);
        const auto copyId = pages.last().id;
        StartupFlowTestAccess::rpc(window, "page.remove", {{"pageId", copyId}});
        QCOMPARE(pages.size(), 4);
        QCOMPARE(pages.first().id, firstId);
        QCOMPARE(pages.first().document.image.pixelColor(0, 0), QColor(Qt::blue));
    }

    void workbenchImportsClipboardFormatsAndDroppedImageBytes() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test clipboard.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        const auto &pages = StartupFlowTestAccess::pages(window);
        auto *clipboard = QGuiApplication::clipboard();
        QImage image(56, 42, QImage::Format_RGB32);
        image.fill(QColor("#613847"));

        clipboard->setImage(image);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(pages.size(), 1);

        auto *png = new QMimeData;
        png->setData("image/png", encodePng(image));
        clipboard->setMimeData(png);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(pages.size(), 2);

        const auto path = fixture.filePath("微信文件.png");
        QVERIFY(image.save(path));
        auto *files = new QMimeData;
        files->setData("image/png", QByteArray("not a PNG"));
        files->setUrls({QUrl("https://example.invalid/never-fetch.png"), QUrl::fromLocalFile(path)});
        clipboard->setMimeData(files);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(pages.size(), 3);
        QCOMPARE(pages.last().name, QString("微信文件"));

        const auto pngBytes = encodePng(image);
        const auto encoded = QString::fromLatin1(pngBytes.toBase64());
        StartupFlowTestAccess::rpc(window, "clipboard.copyImage", {{"pngBase64", encoded}});
        QCOMPARE(clipboard->mimeData()->data("image/png"), pngBytes);
        QVERIFY(!clipboard->image().isNull());
        StartupFlowTestAccess::rpc(window, "image.import", {{"base64", encoded}, {"name", "拖入图片.jpg"}});
        QCOMPARE(pages.size(), 4);
        QCOMPARE(pages.last().name, QString("拖入图片"));
        for (const auto &page : pages) {
            QCOMPARE(page.document.image.size(), image.size());
            QCOMPARE(page.document.image.pixelColor(20, 20), image.pixelColor(20, 20));
        }

        clipboard->setText("just text");
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        StartupFlowTestAccess::rpc(window, "image.import", {{"base64", "invalid!"}, {"name", "bad.png"}});
        QCOMPARE(pages.size(), 4);
        QImage tall(1, 32768, QImage::Format_RGB32);
        tall.fill(Qt::blue);
        StartupFlowTestAccess::rpc(window, "image.import", {
            {"base64", QString::fromLatin1(encodePng(tall).toBase64())}, {"name", "too-tall.png"}});
        QCOMPARE(pages.size(), 4);

        const auto jpegPath = fixture.filePath("clipboard.jpg");
        QVERIFY(image.save(jpegPath, "JPEG"));
        QFile jpeg(jpegPath);
        QVERIFY(jpeg.open(QIODevice::ReadOnly));
        const auto jpegBytes = jpeg.readAll();
        for (const QString &format : QStringList{
                 "PNG", "application/x-qt-windows-mime;value=\"PNG\"",
                 "JFIF", "application/x-qt-windows-mime;value=\"JFIF\""}) {
            const auto count = pages.size();
            auto *data = new QMimeData;
            data->setData(format, format.contains("JFIF") ? jpegBytes : pngBytes);
            clipboard->setMimeData(data);
            QVERIFY(clipboard->image().isNull());
            StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
            QCOMPARE(pages.size(), count + 1);
            QCOMPARE(pages.last().document.image.size(), image.size());
        }
        auto *alternate = new QMimeData;
        alternate->setData("image/png", QByteArray("broken PNG"));
        alternate->setData("image/jpeg", jpegBytes);
        clipboard->setMimeData(alternate);
        const auto beforeAlternate = pages.size();
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(pages.size(), beforeAlternate + 1);
        QCOMPARE(pages.last().document.image.size(), image.size());
        QCOMPARE(pages.last().name, QString("Clipboard 7"));
        QCOMPARE(pages.last().document.title, pages.last().name);

        auto *remote = new QMimeData;
        remote->setUrls({QUrl("https://example.invalid/not-local.png")});
        clipboard->setMimeData(remote);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(pages.size(), beforeAlternate + 1);
        auto *broken = new QMimeData;
        broken->setData("image/png", QByteArray("broken PNG"));
        clipboard->setMimeData(broken);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(pages.size(), beforeAlternate + 1);

        class SyntheticImageMime : public QMimeData {
        public:
            explicit SyntheticImageMime(const QImage &image) { setImageData(image); }
            mutable int imageReads = 0;
        protected:
            QVariant retrieveData(const QString &format, QMetaType type) const override {
                if (format == "application/x-qt-image") ++imageReads;
                return QMimeData::retrieveData(format, type);
            }
        };

        auto *fileLimited = new SyntheticImageMime(image);
        auto padded = pngBytes;
        padded.resize(MaxImageFileBytes + 1, '\0');
        fileLimited->setData("image/png", padded);
        clipboard->setMimeData(fileLimited);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(fileLimited->imageReads, 0);
        QCOMPARE(pages.size(), beforeAlternate + 1);
        std::exception_ptr failure;
        QVERIFY(readMimeImage(*fileLimited, failure).isNull());
        QVERIFY(failure);
        try {
            std::rethrow_exception(failure);
        } catch (const ImageReadError &error) {
            QCOMPARE(error.code(), QString("image_file_too_large"));
        }

        auto *sizeLimited = new SyntheticImageMime(image);
        sizeLimited->setData("image/png", encodePng(tall));
        clipboard->setMimeData(sizeLimited);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(sizeLimited->imageReads, 0);
        QCOMPARE(pages.size(), beforeAlternate + 1);
        QVERIFY(readMimeImage(*sizeLimited, failure).isNull());
        QVERIFY(failure);
        try {
            std::rethrow_exception(failure);
        } catch (const ImageReadError &error) {
            QCOMPARE(error.code(), QString("image_dimensions_exceeded"));
        }

        sizeLimited->setData("PNG", pngBytes);
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(sizeLimited->imageReads, 0);
        QCOMPARE(pages.size(), beforeAlternate + 2);
        QCOMPARE(pages.last().document.image, image.convertToFormat(QImage::Format_ARGB32));

        sizeLimited->removeFormat("PNG");
        sizeLimited->setUrls({QUrl::fromLocalFile(path)});
        StartupFlowTestAccess::rpc(window, "clipboard.pasteImage");
        QCOMPARE(sizeLimited->imageReads, 0);
        QCOMPARE(pages.size(), beforeAlternate + 3);
        QCOMPARE(pages.last().name, QFileInfo(path).completeBaseName() + " 2");
        clipboard->clear();
    }

    void workbenchExportCopiesTheAdvertisedPayloadAndPersistsDefault() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test clipboard.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto settingsPath = fixture.filePath("settings.ini");
        auto settings = quietSettings();
        settings.feedbackDir = fixture.path();
        settings.imageExportMode = ImageExportMode::None;
        B2Window window(settings, settingsPath);
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(160, 100, QImage::Format_RGB32);
        image.fill(QColor("#764611"));
        window.openCapturedDocument(fromImage(image, "file", "Example.png"));
        const auto &pages = StartupFlowTestAccess::pages(window);
        const auto makePage = [](const QString &id) {
            const QJsonObject note{{"id", "copy-note"}, {"kind", "point"}, {"text", "Copied comment"},
                                   {"point", QJsonObject{{"x", 70}, {"y", 50}}}};
            return QJsonObject{{"id", id}, {"annotations", QJsonArray{note}}};
        };
        const QJsonObject payload{{"pages", QJsonArray{makePage(pages.first().id)}}};
        auto *clipboard = QGuiApplication::clipboard();
        auto readJson = [](const QUrl &url) {
            QFile file(url.toLocalFile());
            return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
        };
        clipboard->clear();
        StartupFlowTestAccess::rpc(window, "clipboard.copyFeedbackBundle", {{"payload", payload}});
        QVERIFY(clipboard->mimeData());
        const auto singlePageUrls = clipboard->mimeData()->urls();
        QCOMPARE(singlePageUrls.size(), 2);
        const auto json = readJson(singlePageUrls.first());
        QCOMPARE(json.value("objects").toArray().size(), 1);
        const auto descriptor = json.value("image").toObject();
        QCOMPARE(descriptor.value("mode").toString(), "file");
        QCOMPARE(QFileInfo(singlePageUrls.last().toLocalFile()).fileName(), descriptor.value("file").toString());
        QVERIFY(!descriptor.contains("preview"));
        QCOMPARE(QImage(singlePageUrls.last().toLocalFile()).pixelColor(70, 50), image.pixelColor(70, 50));
        StartupFlowTestAccess::rpc(window, "clipboard.copyJsonText", {{"payload", payload}});
        QVERIFY(clipboard->mimeData() && !clipboard->mimeData()->hasUrls());
        QCOMPARE(QJsonDocument::fromJson(clipboard->text().toUtf8()).object().value("image").toObject()
                     .value("mode").toString(), "none");

        window.openCapturedDocument(fromImage(image, "clipboard", "Second"));
        const auto secondPage = makePage(pages.last().id);
        const QJsonObject multiPage{{"pages", QJsonArray{makePage(pages.first().id), secondPage}}};
        clipboard->clear();
        StartupFlowTestAccess::rpc(window, "clipboard.copyFeedbackBundle", {{"payload", multiPage}});
        QVERIFY(clipboard->mimeData());
        const auto urls = clipboard->mimeData()->urls();
        QCOMPARE(urls.size(), 3);
        QCOMPARE(readJson(urls.first()).value("pages").toArray().size(), 2);
        for (const auto &url : urls.sliced(1)) QCOMPARE(QImage(url.toLocalFile()).size(), image.size());

        StartupFlowTestAccess::rpc(window, "clipboard.copyImage", {{"page", secondPage}});
        const auto *annotated = clipboard->mimeData();
        QVERIFY(annotated && annotated->hasImage() && !annotated->hasUrls() && !annotated->hasText());
        auto expected = pages.last().document;
        Note note;
        note.isPoint = true;
        note.point = QPoint(70, 50);
        note.comment = "Copied comment";
        expected.notes = {note};
        QCOMPARE(annotated->data("image/png"), encodePng(previewImage(expected)));

        QCOMPARE(loadSettings(settingsPath).workspaceExportAction, "annotated");
        for (const auto *action : {"project", "text", "original", "annotated"}) {
            StartupFlowTestAccess::rpc(window, "settings.save", {{"workspaceExportAction", action}});
            QCOMPARE(loadSettings(settingsPath).workspaceExportAction, action);
        }
        StartupFlowTestAccess::rpc(window, "settings.save", {{"workspaceExportAction", "original"}});
        StartupFlowTestAccess::rpc(window, "settings.save", {{"workspaceExportAction", "invalid"}});
        QCOMPARE(loadSettings(settingsPath).workspaceExportAction, "original");
    }

    void workbenchAnalysisRequiresExplicitOptIn() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto file = fixture.filePath("settings.ini");
        auto settings = quietSettings();
        settings.aiSystemPrompt = "Keep this prompt";
        QJsonObject response;
        B2Window window(settings, file);
        StartupFlowTestAccess::observeRpcResult(window, response);
        const auto save = [&](bool enabled) {
            StartupFlowTestAccess::rpc(window, "settings.save", {{"aiAnalysisEnabled", enabled}});
            QVERIFY(response["ok"].toBool());
            QCOMPARE(response["data"].toObject()["aiAnalysisEnabled"].toBool(), enabled);
            QCOMPARE(loadSettings(file).aiAnalysisEnabled, enabled);
            QCOMPARE(loadSettings(file).aiSystemPrompt, settings.aiSystemPrompt);
        };
        StartupFlowTestAccess::rpc(window, "ai.saveProviders", {{"systemPrompt", "Unexpected"}});
        QVERIFY(!response["ok"].toBool());
        save(true);
        StartupFlowTestAccess::rpc(window, "ai.saveProviders", {{"systemPrompt", settings.aiSystemPrompt}});
        QVERIFY(response["ok"].toBool());
        save(false);
        StartupFlowTestAccess::rpc(window, "ai.getState");
        QVERIFY(!response["ok"].toBool());
    }

    void failedProviderSettingsWritePreservesWorkbenchState() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        QFile blocker(fixture.filePath("not-a-directory"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        auto settings = quietSettings();
        settings.aiAnalysisEnabled = true;
        settings.aiProviderId = "openai";
        settings.aiSystemPrompt = "Original prompt";
        QJsonObject response;
        B2Window window(settings, blocker.fileName() + "/settings.ini");
        StartupFlowTestAccess::observeRpcResult(window, response);
        const auto before = StartupFlowTestAccess::aiState(window);
        QCOMPARE(before["defaultProviderId"].toString(), settings.aiProviderId);
        QCOMPARE(before["systemPrompt"].toString(), settings.aiSystemPrompt);
        const QJsonObject provider{{"id", "claude"}, {"model", "changed-model"}};
        StartupFlowTestAccess::rpc(window, "ai.saveProviders",
            {{"defaultProviderId", "claude"}, {"systemPrompt", "Changed prompt"},
             {"providers", QJsonArray{provider}}});
        QTRY_VERIFY_WITH_TIMEOUT(!response.isEmpty(), 1000);
        QCOMPARE(response.value("ok"), QJsonValue(false));
        QVERIFY(!response["error"].toString().isEmpty());
        QCOMPARE(StartupFlowTestAccess::aiState(window), before);
    }

    void failedProviderCredentialWriteDoesNotCacheKeyOrReportSuccess() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated workbench.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        const auto file = fixture.filePath("settings.ini");
        auto settings = quietSettings();
        settings.aiAnalysisEnabled = true;
        QVERIFY(saveSettings(settings, nullptr, file));
        QJsonObject response;
        B2Window window(settings, file);
        StartupFlowTestAccess::observeRpcResult(window, response);
        const QString id = "test-invalid-key";
        // An internal newline is rejected asynchronously before any OS keyring job can start.
        const QJsonObject provider{{"id", id}, {"model", "test-model"}, {"endpoint", "https://example.invalid/v1"},
                                   {"protocol", "chat-completions"}, {"keyEdited", true}, {"key", "invalid\nkey"}};
        StartupFlowTestAccess::rpc(window, "ai.saveProviders", {{"providers", QJsonArray{provider}}});
        QVERIFY(!StartupFlowTestAccess::hasCachedAiKey(window, id));
        QTRY_VERIFY_WITH_TIMEOUT(!response.isEmpty(), 1000);
        QCOMPARE(response.value("ok"), QJsonValue(false));
        QVERIFY(!response["error"].toString().isEmpty());
        QVERIFY(!StartupFlowTestAccess::hasCachedAiKey(window, id));
    }

    void workbenchPreservesLegacyLayoutAndGroupNotesWhenSaving() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(250, 180, QImage::Format_RGB32);
        image.fill(QColor("#623927"));
        Document original = fromImage(image, "file", "Legacy");
        const QRectF source(10, 20, 90, 60), destination(130, 85, 84, 55);
        original.layout = importLayoutSequences({{source, {destination}}}, image.size());
        Note child;
        child.isPoint = false;
        child.rect = QRect(131, 86, 20, 12);
        child.parent = ParentLink{source, ParentState::Child};
        child.comment = "Child from an older project";
        original.notes.append(child);
        window.openCapturedDocument(original);
        auto payload = StartupFlowTestAccess::snapshot(window);
        payload["groupNotes"] = QJsonArray{QJsonObject{{"text", "Group-level note"}}};
        const auto projectFile = fixture.filePath("group.edithere");
        QTimer::singleShot(0, &window, [&] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                dialog->selectFile(projectFile);
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            }
        });
        StartupFlowTestAccess::rpc(window, "file.saveProject", {{"payload", payload}});
        QVERIFY(QFileInfo::exists(projectFile));
        const auto saved = loadImageSet(projectFile);
        const auto &doc = saved.pages.first().document;
        QCOMPARE(saved.groupNotes.first().toObject().value("text").toString(), "Group-level note");
        QVERIFY(doc.layout == original.layout);
        const auto found = std::find_if(doc.notes.cbegin(), doc.notes.cend(),
                                        [&child](const Note &note) { return note.id == child.id; });
        QVERIFY(found != doc.notes.cend());
        QVERIFY(found->parent == child.parent);
        const auto objects = exportFeedback(doc).value("objects").toArray();
        QCOMPARE(objects.size(), 1);
        QCOMPARE(objects.first().toObject().value("children").toArray().size(), 1);
    }

    void liveWorkbenchSavesAndReopensPageFavorites() {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows" || !WebView2Host::runtimeAvailable())
            QSKIP("Requires the native Windows platform and WebView2 Runtime");

        WebViewTestProfile profile;
        QVERIFY(profile.activate());
        const auto &fixture = profile.fixture;
        auto settings = quietSettings();
        settings.autoSyncSkills = false;
        B2Window window(settings, fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        auto *host = window.findChild<WebView2Host *>();
        QVERIFY(host);
        bool jsReady = false;
        QJsonObject jsSnapshot;
        connect(host, &WebView2Host::messageReceived, &window, [&](const QJsonObject &message) {
            const auto method = message["method"].toString();
            if (method == "theme.sync") jsReady = true;
            if (method == "workspace.snapshot") {
                const auto params = message["params"].toObject();
                if (params["request"] == "favorite-test") jsSnapshot = params["payload"].toObject();
            }
        });
        const auto save = [&](const QString &file, const QJsonObject &payload) {
            QTimer::singleShot(0, &window, [&] {
                if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                    dialog->selectFile(file);
                    QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
                }
            });
            StartupFlowTestAccess::rpc(window, "file.saveProject", {{"payload", payload}});
            return QFileInfo::exists(file);
        };
        auto rpc = [&](const QString &method, const QString &id, QJsonValue favorite = {}) {
            StartupFlowTestAccess::rpc(window, method, {{"pageId", id}, {"favorite", favorite}});
        };
        QImage image(960, 480, QImage::Format_RGB32);
        image.fill(Qt::yellow);
        for (int y = 40; y < 120; ++y)
            for (int x = 20; x < 100; ++x) image.setPixelColor(x, y, QColor("#804020"));
        const auto input = fixture.filePath("source.png");
        QVERIFY(image.save(input));
        QVERIFY(window.openMediaPath(input));
        QTRY_VERIFY_WITH_TIMEOUT(jsReady, 10000);
        const auto &pages = StartupFlowTestAccess::pages(window);
        QVERIFY(!window.hasUnsavedChanges());
        const QString firstId = pages.first().id;
        auto stale = StartupFlowTestAccess::snapshot(window);
        rpc("page.favorite", firstId, QStringLiteral("true"));
        rpc("page.favorite", "missing", true);
        rpc("page.favorite", firstId, false);
        QVERIFY(!window.hasUnsavedChanges());
        rpc("page.favorite", firstId, true);
        QVERIFY(window.hasUnsavedChanges());
        host->postJsonMessage({{"type", "event"}, {"event", "workspace.requestSnapshot"},
                               {"data", QJsonObject{{"request", "favorite-test"}}}});
        QTRY_VERIFY_WITH_TIMEOUT(!jsSnapshot.isEmpty(), 5000);
        QVERIFY(jsSnapshot["pages"].toArray().first().toObject()["favorite"].toBool());

        auto projected = image;
        for (int y = 92; y < 101; ++y)
            for (int x = 58; x < 67; ++x) projected.setPixelColor(x, y, Qt::red);
        const auto rect = [](double x, double y) {
            return QJsonObject{{"x1", x}, {"y1", y}, {"x2", x + 80}, {"y2", y + 80}};
        };
        auto stalePage = stale["pages"].toArray().first().toObject();
        stalePage["redactedPngBase64"] = QString::fromLatin1(encodePng(projected).toBase64());
        stalePage["blocks"] = QJsonArray{QJsonObject{{"source", rect(20, 40)}, {"dest", rect(220.25, 40)}}};
        stale["pages"] = QJsonArray{stalePage};
        const auto single = fixture.filePath("single.edithere");
        QVERIFY(save(single, stale));
        const auto document = loadDocument(single);
        QVERIFY(document.favorite && document.layout);
        QCOMPARE(document.image.pixelColor(62, 96), QColor(Qt::red));
        QCOMPARE(document.image.pixelColor(262, 96), QColor(Qt::yellow));
        QCOMPARE(layoutMovements(*document.layout).first().destination.x(), 220.25);
        QCOMPARE(renderLayout(document.image, *document.layout).pixelColor(262, 96), QColor(Qt::red));
        QCOMPARE(previewImage(document).pixelColor(286, 120), QColor(Qt::red));
        rpc("page.favorite", firstId, true);
        QVERIFY(!window.hasUnsavedChanges());
        QVERIFY(window.openMediaPath(single));
        QVERIFY(pages.first().document.favorite);

        window.openCapturedDocument(fromImage(image, "file", "Second"));
        const auto secondId = pages.last().id;
        const auto sets = fixture.filePath("group.edithere");
        QVERIFY(save(sets, StartupFlowTestAccess::snapshot(window)));
        QVERIFY(window.openMediaPath(sets));
        QCOMPARE(StartupFlowTestAccess::activePage(window), secondId);
        QVERIFY(pages.first().document.favorite);
        rpc("page.select", secondId);
        rpc("page.favorite", pages.first().id, false);
        QCOMPARE(StartupFlowTestAccess::activePage(window), secondId);
        rpc("page.remove", secondId);
        const auto onePageSet = fixture.filePath("group-one.edithere");
        QVERIFY(save(onePageSet, StartupFlowTestAccess::snapshot(window)));
        QVERIFY(isImageSetFile(onePageSet));
        QVERIFY(window.openMediaPath(onePageSet));
        QCOMPARE(pages.size(), 1);
        QVERIFY(!pages.first().document.favorite);
#else
        QSKIP("Requires the native Windows platform and WebView2 Runtime");
#endif
    }

    void workbenchPreservesGroupNoteIdentityAndFormattingAcrossProjectRoundTrips() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage image(32, 20, QImage::Format_RGB32);
        image.fill(Qt::blue);
        const QJsonObject authored{{"id", "g-1"}, {"number", 1}, {"text", "  Heading\n    Detail  "}};
        const QJsonObject named{{"id", "saved"}, {"number", 19}, {"text", QString(10000, 'a')}};
        const QJsonArray legacy{QJsonObject{{"text", "Unnamed"}}, authored, named,
                                QJsonObject{{"id", "saved"}, {"number", 19}, {"text", "Duplicate"}},
                                QJsonObject{{"id", "  "}, {"number", -1}, {"text", "Invalid number"}}};
        ImageSet set;
        set.name = "Set";
        set.pages = {{"page", "Page", fromImage(image, "file", "Page")}};
        set.groupNotes = legacy;
        const auto input = dir.filePath("input.edithere");
        saveBytes(input, serializeImageSet(set));
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QVERIFY(window.openMediaPath(input));
        const auto notes = StartupFlowTestAccess::snapshot(window).value("groupNotes").toArray();
        QCOMPARE(notes.at(1).toObject(), authored);
        QCOMPARE(notes.at(2).toObject(), named);
        QSet<QString> ids;
        QSet<int> numbers;
        for (const auto &value : notes) {
            const auto obj = value.toObject();
            QVERIFY(!obj.value("id").toString().trimmed().isEmpty());
            QVERIFY(obj.value("number").toInt() > 0);
            ids.insert(obj.value("id").toString());
            numbers.insert(obj.value("number").toInt());
        }
        QCOMPARE(ids.size(), legacy.size());
        QCOMPARE(numbers.size(), legacy.size());
        QCOMPARE(editableGroupNotes(notes), notes);

        B2Workspace workspace;
        workspace.pages = {{"page", "Page", {}, set.pages.first().document, {}}};
        workspace.activePageId = "page";
        workspace.groupNotes = notes;
        auto edited = notes;
        edited.insert(1, QJsonObject{{"text", "  "}});
        QJsonObject payload{{"pages", workspace.pagesJson()}, {"groupNotes", edited}};
        const auto project = std::get<ImageSet>(workspace.snapshot(payload, SnapshotPurpose::Project));
        const auto output = dir.filePath("saved.edithere");
        saveBytes(output, serializeImageSet(project));
        QCOMPARE(loadImageSet(output).groupNotes, notes);
        const auto feedback = QJsonDocument::fromJson(buildImageSetFeedbackBundle(project).json).object();
        const auto exported = feedback["groupNotes"].toArray();
        QCOMPARE(exported.size(), notes.size());
        QCOMPARE(exported.at(2).toObject(), (QJsonObject{{"number", 3}, {"text", named.value("text")}}));

        payload["groupNotes"] = QJsonArray{QJsonObject{{"text", 42}}};
        QVERIFY_EXCEPTION_THROWN(workspace.snapshot(payload, SnapshotPurpose::Project), std::runtime_error);
        edited[3] = QJsonObject{{"id", "saved"}, {"number", 19}, {"text", QString(10001, 'x')}};
        payload["groupNotes"] = edited;
        try {
            workspace.snapshot(payload, SnapshotPurpose::Project);
            QFAIL("Overlong group note must retain its original validation position");
        } catch (const DocumentValidationError &error) {
            QCOMPARE(error.issues.size(), 1);
            QCOMPARE(error.issues.first().groupNoteId, QString("saved"));
            QCOMPARE(error.issues.first().groupNoteIndex, 4);
        }
    }

    void workbenchResetRetainsOcrWithoutRestoringTheMovement() {
        B2Page page;
        page.id = "reset";
        QImage image(320, 180, QImage::Format_RGB32);
        image.fill(Qt::white);
        page.document = fromImage(image, "file", "Reset");
        const QRectF source(10, 10, 80, 35), target(115, 45, 80, 35);
        page.document.layout = importLayoutSequences({{source, {target}}}, image.size());
        Note note;
        note.isPoint = false;
        note.movementSource = source;
        note.rect = target.toRect();
        note.recognizedText = {{"text", "  Title\n  Subtitle  "}, {"engine", "original"}};
        page.document.notes.append(note);
        auto snapshot = page.toJson();
        snapshot["blocks"] = QJsonArray{};
        auto annotation = snapshot["annotations"].toArray().first().toObject();
        annotation.remove("movement");
        annotation.remove("blockId");
        annotation["movementCard"] = true;
        for (const auto &rect : {source.toRect(), QRect(7, 8, 80, 35)}) {
            annotation["rect"] = rectJson(rect);
            snapshot["annotations"] = QJsonArray{annotation};
            const auto reset = page.withEdits(snapshot);
            const auto restored = loadDocumentObject(embeddedProjectObject(reset), {});
            QVERIFY(!restored.layout);
            QCOMPARE(restored.notes.size(), 1);
            QCOMPARE(restored.notes.first().rect, rect);
            QCOMPARE(restored.notes.first().recognizedText, note.recognizedText);
            const auto objects = exportFeedback(restored)["objects"].toArray();
            QCOMPARE(objects.size(), 1);
            QCOMPARE(objects.first().toObject()["source"].toObject(), rectJson(rect));
            QVERIFY(!objects.first().toObject().contains("movement"));
        }
        annotation["ocrtext"] = "";
        snapshot["annotations"] = QJsonArray{annotation};
        QVERIFY_EXCEPTION_THROWN(validateDocument(page.withEdits(snapshot)), DocumentValidationError);
    }

    void workbenchPreservesImplicitMovementCardsWithoutSpendingNoteSlots() {
        B2Page page;
        page.id = "cards";
        QImage image(320, 180, QImage::Format_RGB32);
        image.fill(Qt::white);
        page.document = fromImage(image, "file", "Movement cards");
        const QRectF source(10, 10, 200, 100), jitter(10.2, 10.2, 200.6, 99.7);
        page.document.layout = importLayoutSequences({{source, {jitter}}}, image.size());
        auto snapshot = page.toJson();
        snapshot["blocks"] = QJsonArray{}; // Browser omits subpixel-only transforms.
        const auto cards = snapshot["annotations"].toArray();
        QCOMPARE(cards.size(), 1);
        const auto unchanged = page.withEdits(snapshot);
        QVERIFY(unchanged.notes.isEmpty());
        QCOMPARE(unchanged.layout, page.document.layout);
        QCOMPARE(documentAnnotationCount(unchanged), 0);
        QVERIFY(exportFeedback(unchanged)["objects"].toArray().isEmpty());

        auto card = cards.first().toObject();
        card["text"] = "Keep this comment";
        snapshot["annotations"] = QJsonArray{card};
        const auto written = page.withEdits(snapshot);
        QCOMPARE(written.notes.size(), 1);
        QCOMPARE(written.notes.first().comment, QString("Keep this comment"));
        QCOMPARE(documentAnnotationCount(written), 1);
        card["text"] = "";
        card["ocrtext"] = "Title";
        snapshot["annotations"] = QJsonArray{card};
        const auto recognized = page.withEdits(snapshot);
        QCOMPARE(recognized.notes.size(), 1);
        const auto feedback = exportFeedback(recognized, true);
        B2Page reopened;
        reopened.id = page.id;
        reopened.document = loadFeedback(feedback, {});
        const auto restoredSnapshot = reopened.toJson();
        QVERIFY(restoredSnapshot["annotations"].toArray().first().toObject()["movementCard"].toBool());
        const auto editedAgain = reopened.withEdits(restoredSnapshot);
        QCOMPARE(editedAgain.notes.size(), 1);
        QCOMPARE(editedAgain.notes.first().recognizedText["text"].toString(), QString("Title"));
        QCOMPARE(exportFeedback(editedAgain, true)["objects"], feedback["objects"]);

        page.document.layout = importLayoutSequences({{source, {source.translated(60, 0)}}}, image.size());
        for (int i = 0; i < MaxNotes; ++i) {
            Note note;
            note.point = {10, 10};
            note.comment = QString::number(i);
            page.document.notes.append(note);
        }
        const auto full = page.withEdits(page.toJson());
        QCOMPARE(full.notes.size(), MaxNotes);
        QCOMPARE(documentAnnotationCount(full), MaxNotes + 1);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto ocrPath = dir.filePath("ocr.edithere");
        saveBytes(ocrPath, serializeDocument(editedAgain, true));
        reopened.document = loadDocument(ocrPath);
        QCOMPARE(exportFeedback(reopened.withEdits(reopened.toJson()), true)["objects"], feedback["objects"]);
        auto ordinary = restoredSnapshot;
        auto blank = ordinary["annotations"].toArray().first().toObject();
        blank["id"] = "new-blank";
        blank.remove("ocrtext");
        ordinary["annotations"] = QJsonArray{blank};
        QVERIFY_EXCEPTION_THROWN(validateDocument(reopened.withEdits(ordinary)), DocumentValidationError);

        const auto path = dir.filePath("full.edithere");
        saveBytes(path, serializeDocument(full, true));
        reopened.document = loadDocument(path);
        QCOMPARE(reopened.document.notes.size(), MaxNotes);
        QCOMPARE(reopened.toJson()["annotations"], page.toJson()["annotations"]);
    }

    void workbenchRetainsExplicitMovementOrderAndRejectsDuplicateCards() {
        B2Page page;
        page.id = "order";
        QImage image(220, 130, QImage::Format_RGB32);
        image.fill(Qt::yellow);
        page.document = fromImage(image, "file", "Order");
        const QRectF source(10, 10, 60, 40), target(130, 10, 60, 40);
        page.document.layout = importLayoutSequences({{source, {target}}}, image.size());
        Note comment;
        comment.point = {4, 5};
        comment.comment = "Written later";
        page.document.notes = {comment};
        auto snapshot = page.toJson();
        const auto cards = snapshot["annotations"].toArray();
        QCOMPARE(cards.size(), 2);
        snapshot["annotations"] = QJsonArray{cards[1], cards[0]};
        const auto ordered = page.withEdits(snapshot);
        QCOMPARE(ordered.notes.size(), 2);
        QCOMPARE(ordered.notes.first().id, cards[1].toObject()["id"].toString());
        QCOMPARE(ordered.notes.last().id, comment.id);
        const auto objects = exportFeedback(ordered)["objects"].toArray();
        QCOMPARE(objects.size(), 2);
        QVERIFY(objects.first().toObject().contains("movement"));
        QCOMPARE(objects.last().toObject()["annotations"].toArray().first().toObject()["number"].toInt(), 2);
        snapshot["annotations"] = QJsonArray{cards[1], cards[1]};
        QVERIFY_EXCEPTION_THROWN(validateDocument(page.withEdits(snapshot)), DocumentValidationError);
    }

    void workbenchExportsSharedMovementAtItsVisibleTargetWithChildren() {
        B2Page page;
        page.id = "parent";
        QImage image(220, 130, QImage::Format_RGB32);
        image.fill(Qt::yellow);
        page.document = fromImage(image, "file", "Shared parent");
        const QRectF source(10, 10, 60, 40), target(130, 10, 60, 40);
        page.document.layout = importLayoutSequences({{source, {target}}}, image.size());
        Note first;
        first.isPoint = false;
        first.movementSource = QRectF(20, 20, 10, 10);
        first.rect = {140, 20, 10, 10};
        first.comment = "Move title";
        first.recognizedText = {{"text", "Title"}, {"engine", "test"}};
        Note second = first;
        second.id = uniqueId();
        second.comment = "Align to grid";
        Note child;
        child.isPoint = false;
        child.rect = {150, 20, 15, 10};
        child.comment = "Child";
        child.parent = ParentLink{source};
        page.document.notes = {first, second, child};
        const auto saved = page.withEdits(page.toJson());
        const auto feedback = exportFeedback(saved, true);
        const auto objects = feedback["objects"].toArray();
        QCOMPARE(objects.size(), 1);
        const auto parent = objects.first().toObject();
        QCOMPARE(parent["source"].toObject(), rectJson(source.toRect()));
        QCOMPARE(parent["movement"].toObject()["rect"].toObject(), rectJson(target.toRect()));
        QCOMPARE(parent["annotations"].toArray().size(), 2);
        QCOMPARE(parent["ocrtext"].toString(), QString("Title"));
        QCOMPARE(parent["children"].toArray().size(), 1);
        QCOMPARE(saved.notes.first().movementSource, first.movementSource);
        QCOMPARE(saved.notes.first().rect, first.rect);
        const auto imported = loadFeedback(feedback, {});
        QCOMPARE(documentAnnotationCount(imported), 3);
        QCOMPARE(imported.notes.first().rect, target.toRect());
        QCOMPARE(exportFeedback(imported, true)["objects"], feedback["objects"]);

        auto snapshot = page.toJson();
        auto blocks = snapshot["blocks"].toArray();
        blocks.append(QJsonObject{{"source", rectJson({10, 70, 30, 30})}, {"dest", rectJson({140, 70, 30, 30})}});
        snapshot["blocks"] = blocks;
        const auto otherLayerChanged = page.withEdits(snapshot);
        QCOMPARE(otherLayerChanged.notes.first().movementSource, first.movementSource);
        QCOMPARE(otherLayerChanged.notes.first().rect, first.rect);
    }

    void workbenchLayerOrderDeterminesVisiblePixelsAfterSave() {
        B2Page page;
        page.id = "overlap";
        QImage image(120, 60, QImage::Format_ARGB32);
        image.fill(Qt::white);
        const QRectF left(5, 5, 20, 20), right(35, 5, 20, 20), dest(80, 20, 20, 20);
        QPainter painter(&image);
        painter.fillRect(left, Qt::red);
        painter.fillRect(right, Qt::blue);
        painter.end();
        page.document = fromImage(image, "file", "Overlap");
        page.document.layout = importLayoutSequences({{left, {dest}}, {right, {dest}}}, image.size());
        auto jsPage = page.toJson();
        const auto blocks = jsPage["blocks"].toArray();
        QCOMPARE(blocks.size(), 2);
        QCOMPARE(renderDocumentResult(page.withEdits(jsPage)).pixelColor(90, 30), QColor(Qt::blue));
        jsPage["blocks"] = QJsonArray{blocks[1], blocks[0]};
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto filename = dir.filePath("overlap.edithere");
        saveBytes(filename, serializeDocument(page.withEdits(jsPage), true));
        const auto reloaded = loadDocument(filename);
        QCOMPARE(renderDocumentResult(reloaded).pixelColor(90, 30), QColor(Qt::red));
        QCOMPARE(renderDocumentResult(page.document).pixelColor(90, 30), QColor(Qt::blue));
    }

    void workbenchMapsSharedMovementAndKeepsGeneratedIdsUnique() {
        B2Page page;
        page.id = "shared";
        QImage image(220, 130, QImage::Format_RGB32);
        image.fill(Qt::yellow);
        page.document = fromImage(image, "file", "Shared movement");
        const QRectF source(10, 10, 60, 40), dest(130, 10, 60, 40);
        page.document.layout = importLayoutSequences({{source, {dest}},
            {QRectF(10, 70, 30, 30), {QRectF(140, 70, 30, 30)}}}, image.size());
        for (const auto &id : {"saved-move-shared-1", "saved-move-shared-1-2"}) {
            Note note;
            note.id = id;
            note.comment = "Keep this";
            note.isPoint = false;
            note.movementSource = QRectF(20, 20, 10, 10);
            note.rect = QRect(140, 20, 10, 10);
            page.document.notes.append(note);
        }
        const auto snapshot = page.toJson();
        const auto annotations = snapshot["annotations"].toArray();
        QCOMPARE(annotations.size(), 3);
        const auto first = annotations[0].toObject();
        const auto second = annotations[1].toObject();
        const auto orphan = annotations[2].toObject();
        QVERIFY(first.contains("movement"));
        QCOMPARE(second["movement"], first["movement"]);
        QCOMPARE(second["blockId"], first["blockId"]);
        QVERIFY(orphan["id"] != first["id"] && orphan["id"] != second["id"]);
        QCOMPARE(orphan["blockId"], snapshot["blocks"].toArray()[1].toObject()["id"]);
        const auto restored = page.withEdits(snapshot);
        QCOMPARE(restored.notes[1].movementSource, page.document.notes[1].movementSource);
        QCOMPARE(restored.notes[1].rect, page.document.notes[1].rect);
        QCOMPARE(documentAnnotationCount(restored), 3);
        QVERIFY(!serializeDocument(restored, true).isEmpty());
        auto broken = snapshot;
        broken.remove("annotations");
        QVERIFY_EXCEPTION_THROWN(page.withEdits(broken), std::runtime_error);
        broken["annotations"] = QJsonArray{};
        QCOMPARE(page.withEdits(broken).notes.size(), 0);
    }

    void workbenchRejectsLatePageCommandsEvenWhenIdsAreReused() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        QImage image(40, 32, QImage::Format_RGB32);
        image.fill(Qt::red);
        auto doc = fromImage(image, "file", "Same page");
        doc.blocksDetected = true;
        window.openCapturedDocument(doc);
        const auto old = StartupFlowTestAccess::snapshot(window).value("generation");
        window.openCapturedDocument(doc, true);
        auto second = fromImage(image, "file", "Second page");
        second.blocksDetected = true;
        window.openCapturedDocument(second);
        const auto before = StartupFlowTestAccess::snapshot(window);
        QVERIFY(before["generation"] != old);
        const auto active = StartupFlowTestAccess::activePage(window);
        QSignalSpy changed(&window, &B2Window::workspaceChanged);
        for (const auto *method : {"page.select", "page.remove", "page.favorite", "page.rename", "page.move", "page.reorder"}) {
            response = {};
            StartupFlowTestAccess::rpc(window, method, {{"pageId", doc.id}, {"generation", old},
                {"favorite", true}, {"name", "Wrong"}, {"offset", 1}, {"targetIndex", 1}});
            QVERIFY2(!response["ok"].toBool(true), method);
            QCOMPARE(StartupFlowTestAccess::snapshot(window), before);
            QCOMPARE(StartupFlowTestAccess::activePage(window), active);
        }
        QCOMPARE(changed.size(), 0);
        StartupFlowTestAccess::rpc(window, "page.move", {{"pageId", doc.id}, {"generation", before["generation"]}, {"offset", 1}});
        QVERIFY(response["ok"].toBool());
        QCOMPARE(StartupFlowTestAccess::pages(window).last().id, doc.id);
        QCOMPARE(changed.size(), 1);
    }

    void workbenchRejectsLateImportsAndDeferredCapture() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QJsonObject result;
        StartupFlowTestAccess::observeRpcResult(window, result);
        QSignalSpy capture(&window, &B2Window::captureRequested);
        QSignalSpy video(&window, &B2Window::videoOpened);
        QImage image(40, 32, QImage::Format_RGB32);
        image.fill(Qt::red);
        const auto initial = StartupFlowTestAccess::snapshot(window).value("generation");
        const QJsonObject request{{"generation", initial}, {"name", "first.png"},
                                  {"base64", QString::fromLatin1(encodePng(image).toBase64())}};
        StartupFlowTestAccess::rpc(window, "capture.start", {{"generation", initial}});
        QVERIFY(result["ok"].toBool());
        StartupFlowTestAccess::rpc(window, "image.import", request);
        QVERIFY(result["ok"].toBool());
        const auto snapshot = StartupFlowTestAccess::snapshot(window);
        QVERIFY(snapshot["generation"] != initial);
        QCOMPARE(result["data"].toObject()["generation"], snapshot["generation"]);
        StartupFlowTestAccess::drop(window, initial, dir.filePath("unrelated.mp4"));
        for (const auto *method : {"image.import", "clipboard.pasteImage", "capture.start", "video.openPath"}) {
            result = {};
            StartupFlowTestAccess::rpc(window, method, request);
            QCOMPARE(result["ok"], QJsonValue(false));
        }
        QCoreApplication::processEvents();
        QCOMPARE(capture.count(), 0);
        QCOMPARE(video.count(), 0);
        QCOMPARE(StartupFlowTestAccess::pages(window).size(), 1);
        auto next = request;
        next["generation"] = snapshot["generation"];
        StartupFlowTestAccess::rpc(window, "image.import", next);
        QCOMPARE(result["ok"], QJsonValue(true));
        QCOMPARE(StartupFlowTestAccess::pages(window).size(), 2);
    }

    void workbenchAiRepliesOnceAndIgnoresOlderCancellation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        auto *client = StartupFlowTestAccess::pendingAnalysis(window, 45, 7);
        StartupFlowTestAccess::rpc(window, "ai.cancel", {{"runId", 6}});
        QCOMPARE(response["data"].toObject()["cancelled"], QJsonValue(false));
        emit client->usageAvailable(123, 77);
        emit client->completed("result");
        QCOMPARE(response["id"], QJsonValue(45));
        QCOMPARE(response["data"].toObject()["inputTokens"], QJsonValue(123));
        QCOMPARE(response["data"].toObject()["outputTokens"], QJsonValue(77));
        response = {};
        emit client->cancelled();
        emit client->failed("late failure");
        QVERIFY(response.isEmpty());
        StartupFlowTestAccess::pendingAnalysis(window, 46, 8);
        emit client->completed("second");
        QCOMPARE(response["id"], QJsonValue(46));
        QCOMPARE(response["data"].toObject()["inputTokens"], QJsonValue(0));
    }

    void workbenchIsolatesAgentRequestsOnTheSameWorkspace() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(40, 32, QImage::Format_RGB32);
        image.fill(Qt::blue);
        window.openCapturedDocument(fromImage(image, "screen", "Screenshot"));
        window.setPageContext("For the current request");
        QJsonObject result;
        StartupFlowTestAccess::observeRpcResult(window, result);
        QSignalSpy cancelled(&window, &B2Window::agentSessionCancelled);
        const auto previous = dir.filePath("previous.json");
        const auto current = dir.filePath("current.json");
        window.setAgentSession(true, previous);
        QJsonObject request{{"agentGeneration", StartupFlowTestAccess::agentGeneration(window)},
                            {"payload", StartupFlowTestAccess::snapshot(window)}};
        window.setAgentSession(true, current);
        for (const auto *method : {"agent.complete", "agent.cancel"}) {
            result = {};
            StartupFlowTestAccess::rpc(window, method, request);
            QCOMPARE(result["ok"], QJsonValue(false));
            QVERIFY(window.isAgentSessionActive());
            QVERIFY(!QFileInfo::exists(previous));
            QVERIFY(!QFileInfo::exists(current));
        }
        QCOMPARE(cancelled.count(), 0);
        request["agentGeneration"] = StartupFlowTestAccess::agentGeneration(window);
        StartupFlowTestAccess::rpc(window, "agent.complete", request);
        QCOMPARE(result["ok"], QJsonValue(true));
        QVERIFY(QFileInfo::exists(current));
        QVERIFY(!window.isAgentSessionActive());
    }

    void workbenchSettingsAreAtomicAndOcrExportStaysIndependent() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto settings = quietSettings();
        settings.updateSource = "github";
        settings.includeRecognizedText = false;
        settings.regionOcrEnabled = false;
        const auto file = dir.filePath("settings.ini");
        B2Window window(settings, file);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        QSignalSpy changes(&window, &B2Window::preferencesUpdated);
        StartupFlowTestAccess::rpc(window, "settings.save", {{"includeOcr", true}});
        QVERIFY2(response["ok"].toBool(), qPrintable(response["error"].toString()));
        const auto prefs = response["data"].toObject();
        QCOMPARE(prefs["includeOcr"].toBool(), true);
        QCOMPARE(prefs["includeRecognizedText"].toBool(true), false);
        QCOMPARE(changes.size(), 1);
        const auto saved = loadSettings(file);
        QVERIFY(saved.regionOcrEnabled && !saved.includeRecognizedText);
        StartupFlowTestAccess::rpc(window, "settings.save", {{"includeOcr", false}, {"includeRecognizedText", "true"}});
        QCOMPARE(response["errorCode"].toString(), QString("invalid_settings"));
        QVERIFY(loadSettings(file).regionOcrEnabled);
        QCOMPARE(changes.size(), 1);
        window.offerUpdate(offeredRelease());
        QCOMPARE(StartupFlowTestAccess::updateState(window)["updateSource"].toString(), QString("github"));
        window.setSettingsApplyHandler([](const AppSettings &) { return QStringLiteral("Rejected"); });
        StartupFlowTestAccess::rpc(window, "settings.resetDefaults");
        QVERIFY(!response["ok"].toBool(true));
        QVERIFY(!StartupFlowTestAccess::updateState(window).isEmpty());
        QCOMPARE(changes.size(), 1);
        window.setSettingsApplyHandler({});
        StartupFlowTestAccess::rpc(window, "settings.resetShortcuts");
        QVERIFY(response["ok"].toBool());
        QCOMPARE(changes.size(), 2);
        StartupFlowTestAccess::rpc(window, "settings.resetDefaults");
        QVERIFY(response["ok"].toBool());
        QCOMPARE(changes.size(), 3);
        QCOMPARE(loadSettings(file).updateSource, defaultSettings().updateSource);
        QVERIFY(StartupFlowTestAccess::updateState(window).isEmpty());
    }

    void workbenchRejectsOversizedEmbeddedClipboardBatchAtomically() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test clipboard.");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        QImage image(16, 16, QImage::Format_RGB32);
        image.fill(Qt::green);
        QList<QUrl> urls;
        for (int i = 0; i <= MaxEmbeddedImages; ++i) {
            const auto path = dir.filePath(QString("image-%1.png").arg(i));
            QVERIFY(image.save(path));
            urls.append(QUrl::fromLocalFile(path));
        }
        const auto paste = [&] {
            auto *files = new QMimeData;
            files->setUrls(urls);
            QGuiApplication::clipboard()->setMimeData(files);
            StartupFlowTestAccess::rpc(window, "clipboard.pasteImage", {{"embed", true}});
        };
        paste();
        QVERIFY(!response["ok"].toBool(true));
        QVERIFY(!window.hasDocument());
        urls.removeLast();
        paste();
        QVERIFY(response["ok"].toBool());
        QCOMPARE(response["data"].toObject()["images"].toArray().size(), MaxEmbeddedImages);
        QVERIFY(!window.hasDocument());
        QGuiApplication::clipboard()->clear();
    }

    void workbenchRestoresActiveIdAfterReorderAndRemoval() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        auto settings = quietSettings();
        settings.confirmBeforeDiscard = false;
        B2Window window(settings, fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(40, 32, QImage::Format_RGB32);
        image.fill(Qt::red);
        for (const auto *name : {"First", "Second", "Third"})
            window.openCapturedDocument(fromImage(image, "file", name));
        const auto &pages = StartupFlowTestAccess::pages(window);
        const auto firstId = pages[0].id, secondId = pages[1].id, thirdId = pages[2].id;
        StartupFlowTestAccess::rpc(window, "page.select", {{"pageId", secondId}});
        StartupFlowTestAccess::rpc(window, "page.reorder", {{"pageId", firstId}, {"targetIndex", 2}});
        StartupFlowTestAccess::rpc(window, "page.reorder", {{"pageId", thirdId}, {"targetIndex", 0}});
        const auto file = fixture.filePath("gallery.edithere");
        saveBytes(file, StartupFlowTestAccess::imageSetProject(window));
        QVERIFY(window.openMediaPath(file));
        QCOMPARE(pages.first().id, thirdId);
        QCOMPARE(StartupFlowTestAccess::activePage(window), secondId);
        StartupFlowTestAccess::rpc(window, "page.remove", {{"pageId", secondId}});
        QCOMPARE(StartupFlowTestAccess::activePage(window), firstId);
        saveBytes(file, StartupFlowTestAccess::imageSetProject(window));
        QVERIFY(window.openMediaPath(file));
        QCOMPARE(pages.size(), 2);
        QCOMPARE(StartupFlowTestAccess::activePage(window), firstId);
    }

    void workbenchRejectsOverLimitBatchesWithoutAddingAnyPages() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        QJsonObject response;
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        StartupFlowTestAccess::observeRpcResult(window, response);
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(Qt::blue);
        B2Page page;
        page.name = "Page";
        page.document = fromImage(image, "file", page.name);
        StartupFlowTestAccess::appendFiles(window, QVector<B2Page>(63, page));
        const auto &pages = StartupFlowTestAccess::pages(window);
        const auto active = StartupFlowTestAccess::activePage(window);
        const auto before = StartupFlowTestAccess::snapshot(window);
        QVERIFY(!window.hasUnsavedChanges());
        QVERIFY_EXCEPTION_THROWN(StartupFlowTestAccess::appendFiles(window, {page, page}), std::runtime_error);
        QCOMPARE(pages.size(), 63);
        QCOMPARE(StartupFlowTestAccess::activePage(window), active);
        QCOMPARE(StartupFlowTestAccess::snapshot(window), before);
        QVERIFY(!window.hasUnsavedChanges());
        StartupFlowTestAccess::appendFiles(window, {page});
        QCOMPARE(pages.size(), 64);
        StartupFlowTestAccess::rpc(window, "image.import", {
            {"name", "extra.png"}, {"base64", QString::fromLatin1(encodePng(image).toBase64())}});
        QCOMPARE(response["ok"].toBool(true), false);
        QVERIFY(!response["error"].toString().isEmpty());
        QCOMPARE(pages.size(), 64);
        QVERIFY(!StartupFlowTestAccess::imageSetProject(window).isEmpty());

        // Shared image storage keeps the test small while checking the decoded pixel limit.
        page.document.image = QImage(2000, 2000, QImage::Format_Grayscale8);
        window.openCapturedDocument(fromImage(image, "screen", "New"), true);
        QVERIFY_EXCEPTION_THROWN(StartupFlowTestAccess::appendFiles(window, QVector<B2Page>(32, page)), std::runtime_error);
        QCOMPARE(pages.size(), 1);
        QVERIFY(!window.hasUnsavedChanges());
    }

    void workbenchImageReplacementChecksTheWholeSetBeforeCommit() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        B2Page page;
        page.name = "Shared image";
        QImage image(2000, 2000, QImage::Format_Grayscale8);
        image.fill(Qt::white);
        page.document = fromImage(image, "file", page.name);
        page.document.blocksDetected = true;
        StartupFlowTestAccess::appendFiles(window, QVector<B2Page>(32, page));
        const auto before = StartupFlowTestAccess::snapshot(window);
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        image = QImage(2001, 2000, QImage::Format_Grayscale8);
        image.fill(Qt::black);
        StartupFlowTestAccess::rpc(window, "image.updatePage", {
            {"pageId", StartupFlowTestAccess::activePage(window)}, {"generation", before["generation"]},
            {"pngBase64", QString::fromLatin1(encodePng(image).toBase64())}});
        QCOMPARE(response.value("ok"), QJsonValue(false));
        QCOMPARE(StartupFlowTestAccess::snapshot(window), before);
        QVERIFY(!window.hasUnsavedChanges());
    }

    void workbenchRenamesAndReordersWithoutReplacingPages() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(40, 40, QImage::Format_RGB32);
        image.fill(Qt::red);
        window.openCapturedDocument(fromImage(image, "file", "First"));
        window.openCapturedDocument(fromImage(image, "file", "Second"));
        const auto &pages = StartupFlowTestAccess::pages(window);
        const auto firstId = pages.first().id, secondId = pages.last().id;
        StartupFlowTestAccess::rpc(window, "page.rename", {{"pageId", secondId}, {"name", "   Renamed  "}});
        QCOMPARE(pages.last().name, "Renamed");
        QCOMPARE(pages.last().document.title, "Renamed");
        for (int i = 0; i < 2; ++i)
            StartupFlowTestAccess::rpc(window, "page.move", {{"pageId", secondId}, {"offset", -1}});
        QCOMPARE(pages.first().id, secondId);
        QCOMPARE(pages.last().id, firstId);
        QVERIFY(window.hasUnsavedChanges());
    }

    void workbenchRoutesVideoFromFileDialogAndRestoresFullscreen() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.showMaximized();
        StartupFlowTestAccess::rpc(window, "window.fullscreen");
        QTRY_VERIFY(window.isFullScreen());
        StartupFlowTestAccess::rpc(window, "window.close");
        QTRY_VERIFY(window.isMaximized());
        QVERIFY(window.isVisible());

        const auto path = fixture.filePath("existing-video.edithere");
        VideoProject video;
        video.source = fixture.filePath("moved.mp4");
        video.durationMs = 4000;
        QImage image(60, 40, QImage::Format_RGB32);
        image.fill(Qt::green);
        auto doc = fromImage(image, "video", "review");
        doc.notes.append(Note{.point = {10, 12}, .comment = "Keep this frame"});
        video.frames.append({1234567, doc});
        saveBytes(path, serializeVideoProject(video));
        QSignalSpy requested(&window, &B2Window::videoOpened);
        QVERIFY(chooseWorkbenchFile(window, path));
        QTRY_COMPARE(requested.size(), 1);
        QVERIFY(window.hasDocument() && !window.hasImageSet() && window.isMaximized());
        const auto snapshot = StartupFlowTestAccess::snapshot(window);
        const auto restored = StartupFlowTestAccess::videoProject(window, snapshot);
        QCOMPARE(restored.frames.size(), 1);
        QCOMPARE(restored.frames.first().timestampUs, 1234567);
        QCOMPARE(restored.frames.first().document.notes.first().comment, QString("Keep this frame"));
        QVERIFY(!StartupFlowTestAccess::transport(window)["available"].toBool());
        const auto feedback = QJsonDocument::fromJson(StartupFlowTestAccess::videoFeedback(window, snapshot)).object();
        QCOMPARE(feedback["schemaVersion"].toString(), QString("video-feedback-1"));
        QCOMPARE(feedback["frames"].toArray().first().toObject()["timestampUs"].toInteger(), 1234567);
    }

    void invalidDroppedVideoKeepsCurrentWorkbench() {
        QTemporaryDir dir;
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(48, 48, QImage::Format_RGB32);
        image.fill(Qt::blue);
        window.openCapturedDocument(fromImage(image, "screen", "untouched"));
        const auto before = StartupFlowTestAccess::snapshot(window);
        const auto id = StartupFlowTestAccess::activePage(window);
        const auto invalid = dir.filePath("bad.mp4");
        saveBytes(invalid, "not a video");
        StartupFlowTestAccess::drop(window, before["generation"], invalid);
        QTRY_VERIFY_WITH_TIMEOUT(!StartupFlowTestAccess::openingVideo(window), 17000);
        QCOMPARE(StartupFlowTestAccess::activePage(window), id);
        QCOMPARE(StartupFlowTestAccess::snapshot(window)["generation"], before["generation"]);
        QVERIFY(StartupFlowTestAccess::transport(window).isEmpty());
    }

    void droppedVideoStaysInWorkbenchAndSavesOnlyMarkedFrames() {
        const auto source = qEnvironmentVariable("EDITHERE_VIDEO_TEST_SOURCE");
        if (source.isEmpty()) QSKIP("Set EDITHERE_VIDEO_TEST_SOURCE to a local test video");
        QTemporaryDir dir;
        B2Window window(quietSettings(), dir.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        const auto handle = window.winId();
        auto snapshot = [&] { return StartupFlowTestAccess::snapshot(window); };
        auto transport = [&] { return StartupFlowTestAccess::transport(window); };
        StartupFlowTestAccess::drop(window, snapshot()["generation"], source);
        QTRY_VERIFY_WITH_TIMEOUT(window.hasDocument(), 15000);
        QCOMPARE(window.winId(), handle);
        QVERIFY(window.isVisible() && !window.hasImageSet());
        QVERIFY(transport()["available"].toBool() && transport()["durationMs"].toInteger() > 1000);
        QCOMPARE(StartupFlowTestAccess::videoProject(window, snapshot()).frames.size(), 0);
        const auto initial = StartupFlowTestAccess::activePage(window);
        const QJsonValue generation = snapshot()["generation"];
        QJsonObject response;
        StartupFlowTestAccess::observeRpcResult(window, response);
        auto action = [&](const QString &name, bool discard, int ms = 0) {
            StartupFlowTestAccess::rpc(window, "video.transport",
                {{"generation", generation}, {"pageId", StartupFlowTestAccess::activePage(window)},
                 {"action", name}, {"discardPreview", discard}, {"positionMs", ms}});
        };
        action("seek", false, 1000);
        QVERIFY2(response["ok"].toBool(), qPrintable(response["error"].toString()));
        QTRY_VERIFY_WITH_TIMEOUT(StartupFlowTestAccess::activePage(window) != initial, 8000);
        QCOMPARE(StartupFlowTestAccess::pages(window).size(), 2);
        const auto second = StartupFlowTestAccess::activePage(window);
        QVERIFY(!window.hasImageSet());
        action("play", true);
        QVERIFY2(response["ok"].toBool(), qPrintable(response["error"].toString()));
        QTRY_VERIFY(transport()["playing"].toBool());
        QTest::qWait(400);
        action("pause", true);
        QTRY_VERIFY_WITH_TIMEOUT(!transport()["playing"].toBool() && StartupFlowTestAccess::activePage(window) != second, 5000);
        auto payload = snapshot();
        auto pages = payload["pages"].toArray();
        QCOMPARE(pages.size(), 2);
        auto first = pages.first().toObject();
        QCOMPARE(first["id"], initial);
        first["annotations"] = QJsonArray{QJsonObject{{"kind", "global"}, {"id", "first"}, {"number", 1}, {"text", "cut"}}};
        pages[0] = first;
        payload["pages"] = pages;
        const auto result = StartupFlowTestAccess::videoProject(window, payload);
        QCOMPARE(result.frames.size(), 1);
        QCOMPARE(result.frames.first().timestampUs, first["timestampUs"].toInteger());
        const auto output = dir.filePath("review.edithere");
        saveBytes(output, serializeVideoProject(result));
        QCOMPARE(loadVideoProject(output).frames.first().document.notes.first().comment, QString("cut"));
        payload["pages"] = QJsonArray{pages.last(), pages.first()};
        QVERIFY_EXCEPTION_THROWN(StartupFlowTestAccess::videoProject(window, payload), std::runtime_error);
        StartupFlowTestAccess::rpc(window, "page.select", {{"generation", generation}, {"pageId", initial},
            {"discardPreviewId", StartupFlowTestAccess::activePage(window)}});
        QCOMPARE(StartupFlowTestAccess::pages(window).size(), 1);
        QCOMPARE(transport()["positionMs"].toInteger(), first["timestampUs"].toInteger() / 1000);
        window.openEmpty();
        action("play", true);
        QVERIFY(transport().isEmpty() && !window.hasDocument());
    }

    void workbenchShowsCapturedDocumentAfterMinimize() {
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        B2Window window(quietSettings(), fixture.filePath("settings.ini"));
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::blue);
        for (const auto state : {Qt::WindowNoState, Qt::WindowMaximized}) {
            window.setWindowState(state | Qt::WindowMinimized);
            window.show();
            QVERIFY(window.isMinimized());
            window.hide();
            window.openCapturedDocument(fromImage(image, "screen", "Capture"), true);
            QVERIFY(window.hasDocument());
            QVERIFY(window.isVisible());
            QVERIFY(!window.isMinimized());
            QCOMPARE(window.isMaximized(), state == Qt::WindowMaximized);
        }
    }

    void workbenchCloseRespectsDiscardDecision() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        auto settings = quietSettings();
        settings.confirmBeforeDiscard = true;
        B2Window workbench(settings, directory.filePath("settings.ini"));
        workbench.setAttribute(Qt::WA_DontShowOnScreen);
        QImage image(120, 80, QImage::Format_RGB32);
        image.fill(Qt::blue);
        const auto input = directory.filePath("clean.png");
        QVERIFY(image.save(input));

        QVERIFY(chooseWorkbenchFile(workbench, input));
        QVERIFY(workbench.hasDocument() && !workbench.hasUnsavedChanges());
        workbench.close();
        QVERIFY(!workbench.hasDocument() && !workbench.isVisible());

        workbench.openCapturedDocument(fromImage(image, "screen", "First capture"));
        QVERIFY(workbench.hasDocument() && !workbench.hasUnsavedChanges());
        workbench.openCapturedDocument(fromImage(image, "screen", "Second capture"));
        QVERIFY(workbench.hasUnsavedChanges());

        for (const auto choice : {QMessageBox::Cancel, QMessageBox::Discard}) {
            bool prompted = false;
            QTimer::singleShot(0, &workbench, [&] {
                if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    auto *button = dialog->button(choice);
                    prompted = button && dialog->button(QMessageBox::Save) &&
                               dialog->button(QMessageBox::Discard) && dialog->button(QMessageBox::Cancel);
                    if (button) button->click();
                    else dialog->reject();
                }
            });
            workbench.close();
            QVERIFY(prompted);
            const bool kept = choice == QMessageBox::Cancel;
            QCOMPARE(workbench.hasDocument(), kept);
            QCOMPARE(workbench.hasUnsavedChanges(), kept);
            QCOMPARE(workbench.isVisible(), kept);
        }
    }
    void annotationShortcutRespectsDiscardDecision_data() {
        QTest::addColumn<bool>("discard");
        QTest::addColumn<bool>("viaTray");
        QTest::addColumn<bool>("minimized");
        QTest::newRow("cancel-keeps-edits") << false << false << false;
        QTest::newRow("discard-opens-empty") << true << false << false;
        QTest::newRow("restore-before-cancel") << false << false << true;
        QTest::newRow("restore-before-discard") << true << false << true;
#ifndef Q_OS_MACOS
        QTest::newRow("tray-cancel-keeps-edits") << false << true << false;
        QTest::newRow("tray-restore-before-discard") << true << true << true;
#endif
    }
    void annotationShortcutRespectsDiscardDecision() {
        QFETCH(bool, discard);
        QFETCH(bool, viaTray);
        QFETCH(bool, minimized);
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        auto shortcut = controller.findChild<GlobalShortcut *>("annotateShortcut");
        QVERIFY(editor && shortcut);
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        auto document = fromImage(picture, "file", "尚未保存的批注");
        Note note;
        note.isGlobal = true;
        note.comment = "保留这条批注";
        document.notes.append(note);
        document.dirty = true;
        editor->setDocument(document);
        if (minimized) {
            editor->showMinimized();
            QTRY_VERIFY(editor->isMinimized());
        }
        bool prompted = false;
        bool restoredBeforePrompt = false;
        QTimer::singleShot(0, [&] {
            auto question = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(question);
            prompted = true;
            restoredBeforePrompt = editor->isVisible() && !editor->isMinimized() && question->isVisible();
            if (viaTray) {
                // Reentrant tray notifications during the discard question must
                // neither replace work nor leave a delayed capture behind.
                auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
                emit tray->activated(QSystemTrayIcon::DoubleClick);
                emit tray->activated(QSystemTrayIcon::Trigger);
            }
            question->button(discard ? QMessageBox::Discard : QMessageBox::Cancel)->click();
        });
        QVERIFY(annotation(controller, shortcut, viaTray));
        QVERIFY(prompted);
        QVERIFY(restoredBeforePrompt);
        if (viaTray) {
            QTest::qWait(QApplication::doubleClickInterval() + 30);
            QVERIFY(!controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        }
        if (discard) {
            QVERIFY(editor->isVisible());
            QVERIFY(!editor->hasDocument());
            QVERIFY(editor->findChild<QWidget *>("emptyWell")->isVisible());
        } else {
            QVERIFY(editor->hasDocument());
            QCOMPARE(editor->document().id, document.id);
            QCOMPARE(editor->document().png, document.png);
            QVERIFY(editor->document().notes == document.notes);
            QVERIFY(editor->document().dirty);
        }
        editor->hide();
    }
    void annotationShortcutPreservesActiveAgentSession_data() {
        QTest::addColumn<bool>("viaTray");
        QTest::newRow("shortcut") << false;
#ifndef Q_OS_MACOS
        QTest::newRow("tray") << true;
#endif
    }
    void annotationShortcutPreservesActiveAgentSession() {
        QFETCH(bool, viaTray);
        QTemporaryDir directory;
        const auto input = directory.filePath("input.png");
        const auto output = directory.filePath("feedback.json");
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        QVERIFY(picture.save(input));
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        auto shortcut = controller.findChild<GlobalShortcut *>("annotateShortcut");
        QVERIFY(editor && shortcut);
        const auto response = controller.handleAgentRequest({{"command", "annotate"}, {"input", input},
                                                              {"output", output}, {"timeout", 60}});
        QVERIFY(response.value("pending").toBool());
        const auto id = editor->document().id;
        QSignalSpy finished(&controller, &Controller::agentSessionFinished);
        QVERIFY(annotation(controller, shortcut, viaTray));
        QVERIFY(editor->hasDocument());
        QCOMPARE(editor->document().id, id);
        QVERIFY(controller.handleAgentRequest({{"command", "status"}}).value("agentSession").toBool());
        QCOMPARE(finished.count(), 0);
        QVERIFY(!QFileInfo::exists(output));
        controller.cancelAgentSession(response.value("session").toString(), "cancelled", "Test cleanup");
        editor->hide();
    }
    void annotationShortcutDoesNotInterruptModalOrCapture_data() {
        annotationShortcutPreservesActiveAgentSession_data();
    }
    void annotationShortcutDoesNotInterruptModalOrCapture() {
        QFETCH(bool, viaTray);
        QTemporaryDir directory;
        Controller controller(nullptr, quietSettings(), directory.filePath("settings.ini"));
        auto editor = editorOf(controller);
        auto shortcut = controller.findChild<GlobalShortcut *>("annotateShortcut");
        QVERIFY(editor && shortcut);
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        const auto document = fromImage(picture, "file", "正在使用的图片");
        editor->setDocument(document);
        editor->hide();
        QDialog modal(editor);
        modal.setModal(true);
        modal.show();
        QTRY_COMPARE(QApplication::activeModalWidget(), &modal);
        QVERIFY(annotation(controller, shortcut, viaTray));
        QCOMPARE(editor->document().id, document.id);
        QVERIFY(!editor->isVisible());
        modal.reject();
        QTRY_VERIFY(!QApplication::activeModalWidget());

        // Trigger while the capture preparation is queued; no screen read is needed.
        controller.capture();
        QVERIFY(controller.handleAgentRequest({{"command", "status"}}).value("capturing").toBool());
        QVERIFY(annotation(controller, shortcut, viaTray));
        QCOMPARE(editor->document().id, document.id);
        QVERIFY(!editor->isVisible());
    }
    void clipboardPinsCanBeToggledAndReboundWhileOpen() {
        QTemporaryDir directory;
        auto settings = quietSettings();
        settings.language = LanguageMode::SimplifiedChinese;
        settings.launchAtLogin = launchAtLoginEnabled();
        Controller controller(nullptr, settings, directory.filePath("settings.ini"));
        auto *clipboard = QApplication::clipboard();
        clipboard->setText("No image");
        auto *pinShortcut = controller.findChild<GlobalShortcut *>("pinClipboardShortcut");
        auto *toggle = controller.findChild<GlobalShortcut *>("togglePinsShortcut");
        QVERIFY(pinShortcut && toggle);
        QVERIFY(QMetaObject::invokeMethod(pinShortcut, "triggered"));
        QVERIFY(StartupFlowTestAccess::pins(controller).isEmpty());

        QImage image(80, 60, QImage::Format_RGB32);
        image.fill(Qt::darkGreen);
        clipboard->setImage(image);
        auto *editor = editorOf(controller);
        auto *pinAction = editor->findChild<QAction *>("trayPinClipboard");
        QVERIFY(pinAction);
        pinAction->trigger();
        QTRY_COMPARE(StartupFlowTestAccess::pins(controller).size(), 1);
        QVERIFY(QMetaObject::invokeMethod(pinShortcut, "triggered"));
        const auto pins = StartupFlowTestAccess::pins(controller);
        QCOMPARE(pins.size(), 2);
        for (const auto *pin : pins) {
            QVERIFY(pin->isVisible());
            QCOMPARE(pin->image().pixelColor(0, 0), image.pixelColor(0, 0));
        }
        QVERIFY(QMetaObject::invokeMethod(toggle, "triggered"));
        for (const auto *pin : pins) QVERIFY(!pin->isVisible());
        QVERIFY(QMetaObject::invokeMethod(toggle, "triggered"));
        for (const auto *pin : pins) QVERIFY(pin->isVisible());

        auto next = settings;
        next.shortcuts["pinClose"] = QKeySequence("F6");
        next.shortcuts["pinCopy"] = {};
        const auto error = StartupFlowTestAccess::applySettings(controller, next);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        for (auto *pin : pins) {
            QSignalSpy copied(pin, &PinnedImageWindow::copyRequested);
            QTest::keyClick(pin, Qt::Key_C, Qt::ControlModifier);
            QCOMPARE(copied.count(), 0);
            QTest::keyClick(pin, Qt::Key_Escape);
            QVERIFY(pin->isVisible());
            QTest::keyClick(pin, Qt::Key_F6);
            QVERIFY(!pin->isVisible());
        }
        QVERIFY(StartupFlowTestAccess::pins(controller).isEmpty());
        clipboard->clear();
    }

    void pinGlobalShortcutsRollBackTogether() {
#ifdef Q_OS_WIN
        QTemporaryDir directory;
        const auto path = directory.filePath("settings.ini");
        auto settings = quietSettings();
        settings.language = LanguageMode::SimplifiedChinese;
        settings.launchAtLogin = launchAtLoginEnabled();
        settings.shortcuts["pinClipboard"] = QKeySequence("Ctrl+Alt+Shift+F17");
        settings.shortcuts["togglePins"] = QKeySequence("Ctrl+Alt+Shift+F18");
        QVERIFY(saveSettings(settings, nullptr, path));
        Controller controller(nullptr, settings, path);
        auto *pin = controller.findChild<GlobalShortcut *>("pinClipboardShortcut");
        auto *toggle = controller.findChild<GlobalShortcut *>("togglePinsShortcut");
        QCOMPARE(pin->sequence(), settings.shortcuts.value("pinClipboard"));
        QCOMPARE(toggle->sequence(), settings.shortcuts.value("togglePins"));

        GlobalShortcut occupied;
        const QKeySequence blocked("Ctrl+Alt+Shift+F19");
        QVERIFY2(occupied.start(blocked), qPrintable(occupied.lastError()));
        auto next = settings;
        next.shortcuts["pinClipboard"] = QKeySequence("Ctrl+Alt+Shift+F20");
        next.shortcuts["togglePins"] = blocked;
        QVERIFY(!StartupFlowTestAccess::applySettings(controller, next).isEmpty());
        QCOMPARE(pin->sequence(), settings.shortcuts.value("pinClipboard"));
        QCOMPARE(toggle->sequence(), settings.shortcuts.value("togglePins"));
        QCOMPARE(loadSettings(path).shortcuts, settings.shortcuts);

        next = settings;
        std::swap(next.shortcuts["pinClipboard"], next.shortcuts["togglePins"]);
        const auto error = StartupFlowTestAccess::applySettings(controller, next);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(pin->sequence(), next.shortcuts.value("pinClipboard"));
        QCOMPARE(toggle->sequence(), next.shortcuts.value("togglePins"));
        QCOMPARE(loadSettings(path).shortcuts, next.shortcuts);
#else
        QSKIP("Native registration rollback uses Windows hotkeys");
#endif
    }

    void unrelatedSettingsSaveLeavesInactiveShortcutsUnregistered() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto settingsFile = directory.filePath("settings.ini");
        auto settings = quietSettings();
        settings.language = LanguageMode::SimplifiedChinese;
        settings.launchAtLogin = launchAtLoginEnabled();
        settings.shortcuts["capture"] = QKeySequence("Ctrl+Alt+Shift+F21", QKeySequence::PortableText);
        settings.shortcuts["annotate"] = QKeySequence("Ctrl+Alt+Shift+F22", QKeySequence::PortableText);
#ifdef Q_OS_WIN
        GlobalShortcut occupiedCapture;
        GlobalShortcut occupiedAnnotate;
        QVERIFY2(occupiedCapture.start(settings.shortcuts.value("capture")), qPrintable(occupiedCapture.lastError()));
        QVERIFY2(occupiedAnnotate.start(settings.shortcuts.value("annotate")), qPrintable(occupiedAnnotate.lastError()));
#endif
        QVERIFY(saveSettings(settings, nullptr, settingsFile));
        Controller controller(nullptr, settings, settingsFile);
        auto capture = controller.findChild<GlobalShortcut *>("captureShortcut");
        auto annotate = controller.findChild<GlobalShortcut *>("annotateShortcut");
        QVERIFY(capture && annotate);
#ifndef Q_OS_WIN
        // Simulate inactive bindings on desktops without reliable global shortcut registration.
        capture->stop();
        annotate->stop();
#endif
        QVERIFY(capture->sequence().isEmpty());
        QVERIFY(annotate->sequence().isEmpty());

        auto next = settings;
        next.updateSource = "atomgit";
        const auto error = StartupFlowTestAccess::applySettings(controller, next);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(loadSettings(settingsFile).updateSource, next.updateSource);
        QCOMPARE(loadSettings(settingsFile).shortcuts, settings.shortcuts);
        QVERIFY(capture->sequence().isEmpty());
        QVERIFY(annotate->sequence().isEmpty());
    }
    void annotationShortcutSettingsApplyIsTransactional_data() {
        QTest::addColumn<bool>("saveChanges");
        QTest::newRow("native-and-cancel") << false;
        QTest::newRow("save-rollback-disable") << true;
    }
    void annotationShortcutSettingsApplyIsTransactional() {
        QFETCH(bool, saveChanges);
#ifdef Q_OS_WIN
        QString startupError;
        const bool hasLoginItem = launchAtLoginEnabled(&startupError);
        QTemporaryDir directory;
        const auto settingsFile = directory.filePath("settings.ini");
        const QKeySequence originalCapture("Ctrl+Alt+Shift+F17", QKeySequence::PortableText);
        const QKeySequence originalAnnotate("Ctrl+Alt+Shift+F18", QKeySequence::PortableText);
        const QKeySequence occupied("Ctrl+Alt+Shift+F19", QKeySequence::PortableText);
        const QKeySequence replacement("Ctrl+Alt+Shift+F20", QKeySequence::PortableText);
        auto settings = quietSettings();
        settings.language = LanguageMode::SimplifiedChinese;
        settings.launchAtLogin = startupError.isEmpty() && hasLoginItem;
        settings.shortcuts["capture"] = originalCapture;
        settings.shortcuts["annotate"] = originalAnnotate;
        QVERIFY(saveSettings(settings, nullptr, settingsFile));
        Controller controller(nullptr, settings, settingsFile);
        StartupFlowTestAccess::useLegacyUi(controller);
        auto editor = editorOf(controller);
        auto capture = controller.findChild<GlobalShortcut *>("captureShortcut");
        auto annotate = controller.findChild<GlobalShortcut *>("annotateShortcut");
        auto trayAction = editor ? editor->findChild<QAction *>("trayAnnotate") : nullptr;
        QVERIFY(editor && capture && annotate && trayAction);
        QCOMPARE(capture->sequence(), originalCapture);
        QCOMPARE(annotate->sequence(), originalAnnotate);
        // Check the OS registration and deliver its native message without relying on keyboard focus.
        GlobalShortcut verifier;
        QVERIFY(!verifier.start(originalAnnotate));
        QVERIFY(StartupFlowTestAccess::postHotkey(*annotate, VK_F18));
        QTRY_VERIFY_WITH_TIMEOUT(editor->isVisible(), 1500);
        QVERIFY(!editor->hasDocument());

        auto editBindings = [&](const QKeySequence &captureKey, const QKeySequence &annotateKey,
                                bool save, bool expectConflict = false) {
            QTimer::singleShot(0, [&] {
                auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                QTimer::singleShot(1500, dialog, &QDialog::reject);
                QVERIFY(capture->sequence().isEmpty());
                QVERIFY(annotate->sequence().isEmpty());
                dialog->findChild<QKeySequenceEdit *>("shortcut_capture")->setKeySequence(captureKey);
                dialog->findChild<QKeySequenceEdit *>("shortcut_annotate")->setKeySequence(annotateKey);
                auto single = dialog->findChild<QComboBox *>("traySingleClick");
                auto twice = dialog->findChild<QComboBox *>("trayDoubleClick");
                QVERIFY(single && twice);
                single->setCurrentIndex(single->findData("none"));
                twice->setCurrentIndex(twice->findData("show"));
                if (save) {
                    dialog->findChild<QPushButton *>("settingsSave")->click();
                    if (expectConflict) {
                        QVERIFY(dialog->isVisible());
                        auto error = dialog->findChild<QLabel *>("errorLabel");
                        QVERIFY(error && error->isVisible());
                        QVERIFY(!error->text().isEmpty());
                        dialog->reject();
                    }
                } else {
                    dialog->reject();
                }
            });
            controller.openSettings();
        };
        editBindings(replacement, occupied, false);
        QCOMPARE(capture->sequence(), originalCapture);
        QCOMPARE(annotate->sequence(), originalAnnotate);
        QCOMPARE(loadSettings(settingsFile).shortcuts, settings.shortcuts);
        QCOMPARE(loadSettings(settingsFile).trayDoubleClick, QString("annotate"));
        if (!saveChanges) {
            editor->hide();
            return;
        }

        editBindings(originalCapture, originalAnnotate, true);
        QCOMPARE(capture->sequence(), originalCapture);
        QCOMPARE(annotate->sequence(), originalAnnotate);
        QCOMPARE(loadSettings(settingsFile).shortcuts, settings.shortcuts);

        // Both registrations must be released before saving a swap.
        editBindings(originalAnnotate, originalCapture, true);
        QCOMPARE(capture->sequence(), originalAnnotate);
        QCOMPARE(annotate->sequence(), originalCapture);
        const auto saved = loadSettings(settingsFile);
        QCOMPARE(saved.shortcuts.value("capture"), originalAnnotate);
        QCOMPARE(saved.shortcuts.value("annotate"), originalCapture);
        QCOMPARE(saved.traySingleClick, QString("none"));
        QCOMPARE(saved.trayDoubleClick, QString("show"));
        QImage current(80, 60, QImage::Format_RGB32); current.fill(Qt::blue);
        const auto document = fromImage(current, "file", "设置保存后立即生效");
        editor->setDocument(document); editor->hide();
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        emit tray->activated(QSystemTrayIcon::DoubleClick);
        QVERIFY(editor->isVisible());
        QCOMPARE(editor->document().id, document.id);
        QVERIFY(trayAction->text().contains(originalCapture.toString(QKeySequence::NativeText)));

        GlobalShortcut blocker;
        QVERIFY2(blocker.start(occupied), qPrintable(blocker.lastError()));
        editBindings(replacement, occupied, true, true);
        QCOMPARE(capture->sequence(), originalAnnotate);
        QCOMPARE(annotate->sequence(), originalCapture);
        QVERIFY(loadSettings(settingsFile) == saved);
        QImage picture(120, 80, QImage::Format_RGB32);
        picture.fill(Qt::blue);
        editor->setDocument(fromImage(picture, "file", "注册恢复后打开空窗口"));
        editor->hide();
        QVERIFY(!verifier.start(originalCapture));
        QVERIFY(StartupFlowTestAccess::postHotkey(*annotate, VK_F17));
        QTRY_VERIFY_WITH_TIMEOUT(editor->isVisible() && !editor->hasDocument(), 1500);

        editBindings(originalAnnotate, {}, true);
        QVERIFY(annotate->sequence().isEmpty());
        QVERIFY(loadSettings(settingsFile).shortcuts.value("annotate").isEmpty());
        QVERIFY(!trayAction->text().contains(originalCapture.toString(QKeySequence::NativeText)));
        GlobalShortcut released;
        QVERIFY2(released.start(originalCapture), qPrintable(released.lastError()));
        editor->hide();
#endif
    }
};
QTEST_MAIN(StartupFlowTests)
#include "startup_flow_test.moc"
