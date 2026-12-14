#include "settingsdialog.h"
#include "aisettingspage.h"
#include "diagnosticspage.h"
#include "diagnostics.h"
#include "i18n.h"
#include "ocr.h"
#include "ui.h"
#include "updatechecker.h"
#include <QCheckBox>
#include <QComboBox>
#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QProgressBar>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTabBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
namespace h2d {
namespace {
#ifdef Q_OS_WIN
constexpr bool windowsUpdates = true;
#else
constexpr bool windowsUpdates = false;
#endif
}
SettingsDialog::SettingsDialog(const AppSettings &settings, QWidget *parent, AiCredentials *credentials) : QDialog(parent) {
    setObjectName("settingsDialog");
    const auto screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
    const auto available = screen ? screen->availableGeometry().size() - QSize(24, 48) : QSize(980, 740);
    setMinimumSize(qMin(640, available.width()), qMin(560, available.height()));
    resize(QSize(980, 740).boundedTo(available));
    languageOnEntry_ = settings.language;
    appliedLanguage_ = settings.language;
    auto root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    sidebar_ = new QWidget(this);
    sidebar_->setObjectName("settingsSidebar");
    sidebar_->setAttribute(Qt::WA_StyledBackground);
    auto sidebarLayout = new QVBoxLayout(sidebar_);
    sidebarLayout->setContentsMargins(12, 24, 12, 20);
    sidebarLayout->setSpacing(12);
    auto identity = new QVBoxLayout;
    identity->setContentsMargins(12, 0, 12, 0);
    identity->setSpacing(4);
    sidebarBrand_ = new QLabel("EditHere", sidebar_);
    sidebarBrand_->setObjectName("settingsBrand");
    sidebarTitle_ = new QLabel(sidebar_);
    sidebarTitle_->setObjectName("settingsTitle");
    identity->addWidget(sidebarBrand_);
    identity->addWidget(sidebarTitle_);
    sidebarLayout->addLayout(identity);
    navigation_ = new QWidget(sidebar_);
    navigation_->setObjectName("settingsNavigation");
    sidebarLayout->addWidget(navigation_);
    sidebarLayout->addStretch();
    sidebarVersion_ = new QLabel(EDITHERE_VERSION, sidebar_);
    sidebarVersion_->setObjectName("settingsSidebarVersion");
    sidebarVersion_->setContentsMargins(12, 0, 0, 0);
    sidebarLayout->addWidget(sidebarVersion_);
    root->addWidget(sidebar_);
    auto content = new QWidget(this);
    content->setObjectName("settingsContent");
    content->setAttribute(Qt::WA_StyledBackground);
    auto contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);
    auto *pageHeader = new QWidget(content);
    pageHeader->setObjectName("settingsPageHeader");
    auto headerLayout = new QVBoxLayout(pageHeader);
    headerLayout->setContentsMargins(32, 28, 32, 16);
    pageTitle_ = new QLabel(pageHeader);
    pageTitle_->setObjectName("settingsPageTitle");
    headerLayout->addWidget(pageTitle_);
    contentLayout->addWidget(pageHeader);
    auto tabs = tabs_ = new QTabWidget(this);
    tabs->setObjectName("settingsTabs");
    tabs->tabBar()->hide();
    tabs->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    contentLayout->addWidget(tabs, 1);
    root->addWidget(content, 1);
    // Every page scrolls independently; the navigation and the save action stay
    // in place when a smaller display cannot fit a long form.
    const auto scrollPage = [tabs](QWidget *page) {
        page->setProperty("settingsBody", true);
        page->setAttribute(Qt::WA_StyledBackground);
        auto wrapper = new QScrollArea(tabs);
        const auto name = page->objectName();
        if (!name.isEmpty()) {
            wrapper->setObjectName(name);
            page->setObjectName(name + "Content");
        }
        wrapper->setWidgetResizable(true);
        wrapper->setFrameShape(QFrame::NoFrame);
        wrapper->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        if (auto pageLayout = page->layout()) pageLayout->setSizeConstraint(QLayout::SetMinAndMaxSize);
        wrapper->setWidget(page);
        return wrapper;
    };
    auto shortcuts = new QWidget;
    shortcuts->setProperty("settingsBody", true);
    shortcuts->setAttribute(Qt::WA_StyledBackground);
    auto shortcutLayout = new QVBoxLayout(shortcuts);
    shortcutLayout->setContentsMargins(32, 0, 32, 24);
    shortcutLayout->setSpacing(12);
    globalShortcutNotice_ = mutedLabel({}, shortcuts);
    globalShortcutNotice_->setObjectName("globalShortcutNotice");
    globalShortcutNotice_->setWordWrap(true);
    globalShortcutNotice_->hide();
    shortcutLayout->addWidget(globalShortcutNotice_);
    auto scroll = new QScrollArea(shortcuts);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto rows = new QWidget;
    rows->setProperty("settingsBody", true);
    rows->setAttribute(Qt::WA_StyledBackground);
    auto form = new QFormLayout(rows);
    form->setContentsMargins(0, 0, 8, 8);
    form->setHorizontalSpacing(24);
    form->setVerticalSpacing(10);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    for (const auto &definition : shortcutDefinitions()) {
        if (!shortcutGroupLabels_.contains(definition.scope)) {
            auto label = new QLabel(rows);
            label->setObjectName("settingsSection");
            shortcutGroupLabels_.insert(definition.scope, label);
            form->addRow(label);
        }
        auto input = new QKeySequenceEdit(rows);
        input->setObjectName("shortcut_" + definition.id);
        input->setMaximumSequenceLength(1);
        input->setClearButtonEnabled(true);
        input->setAttribute(Qt::WA_StyledBackground);
        for (auto clear : input->findChildren<QToolButton *>())
            clear->setIcon(glyph("close"));
        input->setMinimumWidth(200);
        keys_.insert(definition.id, input);
        auto rowLabel = new QLabel(rows);
        rowLabel->setBuddy(input);
        shortcutLabels_.append(rowLabel);
        form->addRow(rowLabel, input);
        connect(input, &QKeySequenceEdit::keySequenceChanged, this, [this] { error_->hide(); });
    }
    scroll->setWidget(rows);
    shortcutLayout->addWidget(scroll, 1);
    tabs->addTab(shortcuts, {});
    auto appearance = new QWidget;
    auto appearanceLayout = new QVBoxLayout(appearance);
    appearanceLayout->setContentsMargins(32, 0, 32, 28);
    appearanceLayout->setSpacing(14);
    appearanceTitle_ = new QLabel(appearance);
    appearanceTitle_->setObjectName("settingsSection");
    appearanceLayout->addWidget(appearanceTitle_);
    auto themeDescription = mutedLabel({}, appearance);
    themeDescription->setObjectName("themeDescription");
    themeDescription->setWordWrap(true);
    appearanceLayout->addWidget(themeDescription);
    theme_ = new QComboBox(appearance);
    theme_->setObjectName("themeMode");
    theme_->addItem({}, static_cast<int>(ThemeMode::System));
    theme_->addItem({}, static_cast<int>(ThemeMode::Light));
    theme_->addItem({}, static_cast<int>(ThemeMode::Dark));
    theme_->setMinimumHeight(36);
    appearanceLayout->addWidget(theme_);
    languageTitle_ = new QLabel(appearance);
    languageTitle_->setObjectName("settingsSection");
    appearanceLayout->addWidget(languageTitle_);
    auto languageDescription = mutedLabel({}, appearance);
    languageDescription->setObjectName("languageDescription");
    languageDescription->setWordWrap(true);
    appearanceLayout->addWidget(languageDescription);
    language_ = new QComboBox(appearance);
    language_->setObjectName("interfaceLanguage");
    language_->addItem({}, static_cast<int>(LanguageMode::System));
    language_->addItem({}, static_cast<int>(LanguageMode::SimplifiedChinese));
    language_->addItem({}, static_cast<int>(LanguageMode::TraditionalChinese));
    language_->addItem({}, static_cast<int>(LanguageMode::English));
    language_->setMinimumHeight(36);
    appearanceLayout->addWidget(language_);
    ocrTitle_ = new QLabel(appearance);
    ocrTitle_->setObjectName("settingsSection");
    appearanceLayout->addWidget(ocrTitle_);
    auto ocrDescription = mutedLabel({}, appearance);
    ocrDescription->setObjectName("ocrLanguageDescription");
    ocrDescription->setWordWrap(true);
    appearanceLayout->addWidget(ocrDescription);
    ocrLanguage_ = new QComboBox(appearance);
    ocrLanguage_->setObjectName("ocrLanguage");
    // The reader and the interface offer the same three choices, so the stored value
    // means the same thing on both sides.
    ocrLanguage_->addItem({}, static_cast<int>(OcrLanguageMode::System));
    ocrLanguage_->addItem({}, static_cast<int>(OcrLanguageMode::SimplifiedChinese));
    ocrLanguage_->addItem({}, static_cast<int>(OcrLanguageMode::English));
    ocrLanguage_->setMinimumHeight(36);
    appearanceLayout->addWidget(ocrLanguage_);
    appearanceLayout->addStretch();
    tabs->addTab(scrollPage(appearance), {});
    auto defaults = new QWidget;
    // scrollPage() moves this name to the surrounding QScrollArea, so the tab
    // page keeps the object name the settings test and screenshots look for.
    defaults->setObjectName("settingsDefaultsPage");
    auto defaultsLayout = new QVBoxLayout(defaults);
    defaultsLayout->setContentsMargins(32, 0, 32, 28);
    defaultsLayout->setSpacing(18);
    captureOnStartup_ = new QCheckBox(defaults);
    captureOnStartup_->setObjectName("captureOnStartup");
    launchAtLogin_ = new QCheckBox(defaults);
    launchAtLogin_->setObjectName("launchAtLogin");
    fitImageOnOpen_ = new QCheckBox(defaults);
    fitImageOnOpen_->setObjectName("fitImageOnOpen");
    embedFeedbackImage_ = new QCheckBox(defaults);
    embedFeedbackImage_->setObjectName("defaultEmbedImage");
    copyJsonTextWithImage_ = new QCheckBox(defaults);
    copyJsonTextWithImage_->setObjectName("defaultCopyJsonTextWithImage");
    includeWindowTitle_ = new QCheckBox(defaults);
    includeWindowTitle_->setObjectName("includeWindowTitle");
    includeRecognizedText_ = new QCheckBox(defaults);
    includeRecognizedText_->setObjectName("includeRecognizedText");
    confirmBeforeDiscard_ = new QCheckBox(defaults);
    confirmBeforeDiscard_->setObjectName("confirmBeforeDiscard");
    defaultsLayout->addWidget(captureOnStartup_);
    auto loginLayout = new QVBoxLayout;
    loginLayout->setSpacing(6);
    loginLayout->addWidget(launchAtLogin_);
    launchAtLoginNotice_ = mutedLabel({}, defaults);
    launchAtLoginNotice_->setObjectName("launchAtLoginNotice");
    launchAtLoginNotice_->setWordWrap(true);
    launchAtLoginNotice_->hide();
    loginLayout->addWidget(launchAtLoginNotice_);
    defaultsLayout->addLayout(loginLayout);
    defaultsLayout->addWidget(fitImageOnOpen_);
    defaultsLayout->addWidget(embedFeedbackImage_);
    defaultsLayout->addWidget(copyJsonTextWithImage_);
    defaultsLayout->addWidget(includeRecognizedText_);
    defaultsLayout->addWidget(includeWindowTitle_);
    defaultsLayout->addWidget(confirmBeforeDiscard_);
    auto feedbackRow = new QHBoxLayout;
    feedbackDir_ = new QLineEdit(defaults);
    feedbackDir_->setObjectName("feedbackDir");
    feedbackDir_->setMinimumWidth(120);
    auto browse = new QToolButton(defaults);
    browse->setText("…");
    browse->setObjectName("feedbackDirBrowse");
    connect(browse, &QToolButton::clicked, this, [this] {
        const auto dir = QFileDialog::getExistingDirectory(
            this, tr("选择反馈临时目录"),
            feedbackDir_->text().isEmpty() ? QString() : feedbackDir_->text());
        if (!dir.isEmpty())
            feedbackDir_->setText(QDir::toNativeSeparators(dir));
    });
    feedbackRow->addWidget(feedbackDir_, 1);
    feedbackRow->addWidget(browse);
    auto feedbackLabel = new QLabel(defaults);
    feedbackLabel->setObjectName("feedbackDirLabel");
    feedbackLabel->setBuddy(feedbackDir_);
    auto feedbackForm = new QFormLayout;
    feedbackForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    feedbackForm->addRow(feedbackLabel, feedbackRow);
    defaultsLayout->addLayout(feedbackForm);
    auto exportHint = mutedLabel({}, defaults);
    exportHint->setObjectName("exportHint");
    exportHint->setWordWrap(true);
    defaultsLayout->addWidget(exportHint);
    auto toolForm = new QFormLayout;
    defaultTool_ = new QComboBox(defaults);
    defaultTool_->setObjectName("defaultTool");
    defaultTool_->addItems({"", "", "", ""});
    auto toolLabel = new QLabel(defaults);
    toolLabel->setObjectName("defaultToolLabel");
    toolLabel->setBuddy(defaultTool_);
    toolForm->addRow(toolLabel, defaultTool_);
    defaultsLayout->addLayout(toolForm);
    trayTitle_ = new QLabel(defaults);
    trayTitle_->setObjectName("settingsSection");
    defaultsLayout->addWidget(trayTitle_);
    auto trayForm = new QFormLayout;
    trayForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    traySingleClick_ = new QComboBox(defaults);
    traySingleClick_->setObjectName("traySingleClick");
    trayDoubleClick_ = new QComboBox(defaults);
    trayDoubleClick_->setObjectName("trayDoubleClick");
    for (const auto &definition : trayActionDefinitions()) {
        traySingleClick_->addItem(QString(), definition.id);
        trayDoubleClick_->addItem(QString(), definition.id);
    }
    auto singleLabel = new QLabel(defaults);
    singleLabel->setObjectName("traySingleClickLabel");
    singleLabel->setBuddy(traySingleClick_);
    auto doubleLabel = new QLabel(defaults);
    doubleLabel->setObjectName("trayDoubleClickLabel");
    doubleLabel->setBuddy(trayDoubleClick_);
    trayForm->addRow(singleLabel, traySingleClick_);
    trayForm->addRow(doubleLabel, trayDoubleClick_);
    defaultsLayout->addLayout(trayForm);
    auto trayHint = mutedLabel({}, defaults);
    trayHint->setObjectName("trayClickHint");
    trayHint->setWordWrap(true);
    defaultsLayout->addWidget(trayHint);
#ifdef Q_OS_MACOS
    // Cocoa opens the assigned native menu on mouse-down and reports its
    // tracking as Trigger. Keep REG-200/202 and do not advertise inert settings.
    traySingleClick_->setEnabled(false);
    trayDoubleClick_->setEnabled(false);
#endif
    for (auto combo : {traySingleClick_, trayDoubleClick_})
        connect(combo, &QComboBox::currentIndexChanged, this, [this] { error_->hide(); });
    defaultsLayout->addStretch();
    tabs->addTab(scrollPage(defaults), {});

    auto scrollCapturePage = new QWidget;
    scrollCapturePage->setObjectName("settingsScrollPage");
    auto scrollLayout = new QVBoxLayout(scrollCapturePage);
    scrollLayout->setContentsMargins(32, 0, 32, 28);
    scrollLayout->setSpacing(14);
    auto scrollHint = new QLabel(scrollCapturePage);
    scrollHint->setObjectName("scrollSettingsHint");
    scrollHint->setWordWrap(true);
    scrollLayout->addWidget(scrollHint);
    auto scrollForm = new QFormLayout;
    scrollAxis_ = new QComboBox(scrollCapturePage);
    scrollAxis_->setObjectName("scrollDefaultAxis");
    scrollAxis_->addItem({}, static_cast<int>(Qt::Vertical));
    scrollAxis_->addItem({}, static_cast<int>(Qt::Horizontal));
    auto axisLabel = new QLabel(scrollCapturePage);
    axisLabel->setObjectName("scrollAxisLabel");
    axisLabel->setBuddy(scrollAxis_);
    scrollForm->addRow(axisLabel, scrollAxis_);
    scrollLayout->addLayout(scrollForm);
    scrollAutoCrop_ = new QCheckBox(scrollCapturePage);
    scrollAutoCrop_->setObjectName("scrollDefaultAutoCrop");
    scrollLayout->addWidget(scrollAutoCrop_);
    scrollUltraLong_ = new QCheckBox(scrollCapturePage);
    scrollUltraLong_->setObjectName("scrollUltraLong");
    scrollLayout->addWidget(scrollUltraLong_);
    scrollLayout->addStretch();
    tabs->addTab(scrollPage(scrollCapturePage), {});

    auto toolbar = new QWidget;
    toolbar->setObjectName("settingsToolbarPage");
    auto toolbarLayout = new QVBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(32, 0, 32, 28);
    toolbarLayout->setSpacing(18);
    toolbarTitle_ = new QLabel(toolbar);
    toolbarTitle_->setObjectName("settingsSection");
    toolbarLayout->addWidget(toolbarTitle_);
    for (const auto &definition : toolbarActionDefinitions()) {
        auto checkbox = new QCheckBox(toolbar);
        checkbox->setObjectName("toolbar_" + definition.id);
        toolbarActions_.insert(definition.id, checkbox);
        toolbarLayout->addWidget(checkbox);
        connect(checkbox, &QCheckBox::toggled, this, [this] { error_->hide(); });
    }
    toolbarLayout->addStretch();
    tabs->addTab(scrollPage(toolbar), {});

    auto aboutContent = new QWidget;
    aboutContent->setProperty("settingsBody", true);
    aboutContent->setAttribute(Qt::WA_StyledBackground);
    aboutContent->setObjectName("aboutContent");
    auto aboutLayout = new QVBoxLayout(aboutContent);
    aboutLayout->setContentsMargins(32, 0, 32, 28);
    aboutLayout->setSpacing(18);
    versionLabel_ = new QLabel(aboutContent);
    versionLabel_->setObjectName("settingsSection");
    aboutLayout->addWidget(versionLabel_);
    auto description = mutedLabel({}, aboutContent);
    description->setObjectName("aboutDescription");
    description->setWordWrap(true);
    aboutLayout->addWidget(description);

    // The note explains why the program exists, but it is not something every
    // reader needs on screen while changing a setting, so it opens on request.
    auto noteButton = textButton({}, false, aboutContent);
    noteButton->setObjectName("aboutNoteButton");
    aboutLayout->addWidget(noteButton, 0, Qt::AlignLeft);

    auto license = mutedLabel({}, aboutContent);
    license->setObjectName("aboutLicense");
    license->setWordWrap(true);
    license->setTextFormat(Qt::RichText);
    license->setOpenExternalLinks(true);
    aboutLayout->addWidget(license);
    checkUpdatesOnStartup_ = new QCheckBox(aboutContent);
    checkUpdatesOnStartup_->setObjectName("checkUpdatesOnStartup");
    aboutLayout->addWidget(checkUpdatesOnStartup_);
    auto sourceRow = new QHBoxLayout;
    auto sourceLabel = new QLabel(aboutContent);
    sourceLabel->setObjectName("updateSourceLabel");
    updateSource_ = new QComboBox(aboutContent);
    updateSource_->setObjectName("updateSource");
    updateSource_->addItem(QString(), "auto");
    updateSource_->addItem("AtomGit", "atomgit");
    updateSource_->addItem("GitHub", "github");
    updateSource_->addItem("Gitee", "gitee");
    sourceLabel->setBuddy(updateSource_);
    sourceRow->addWidget(sourceLabel);
    sourceRow->addWidget(updateSource_, 1);
    aboutLayout->addLayout(sourceRow);
    auto sourceHint = mutedLabel({}, aboutContent);
    sourceHint->setObjectName("updateSourceHint");
    sourceHint->setWordWrap(true);
    aboutLayout->addWidget(sourceHint);
    auto status = new QLabel(aboutContent);
    status->setObjectName("updateStatus");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    aboutLayout->addWidget(status);
    auto check = textButton({}, true, aboutContent);
    check->setObjectName("checkUpdates");
    auto releases = textButton({}, false, aboutContent);
    releases->setObjectName("openReleases");
    auto cancelUpdate = textButton({}, false, aboutContent);
    cancelUpdate->setObjectName("cancelUpdate");
    cancelUpdate->hide();
    auto updateActions = new QHBoxLayout;
    updateActions->addWidget(check);
    updateActions->addWidget(releases);
    updateActions->addWidget(cancelUpdate);
    updateActions->addStretch();
    aboutLayout->addLayout(updateActions);
    auto progressBar = new QProgressBar(aboutContent);
    progressBar->setObjectName("updateProgress");
    progressBar->setVisible(false);
    aboutLayout->addWidget(progressBar);
    auto feedback = mutedLabel({}, aboutContent);
    feedback->setObjectName("aboutFeedback");
    feedback->setWordWrap(true);
    // The group number is the whole point of the line, so let it be selected.
    feedback->setTextInteractionFlags(Qt::TextSelectableByMouse);
    aboutLayout->addWidget(feedback);
    aboutLayout->addStretch();
    // The note makes the page taller than a small window, so it scrolls like the
    // shortcut page instead of pushing the update controls out of reach.
    auto aboutScroll = new QScrollArea(tabs);
    aboutScroll->setObjectName("settingsAboutPage");
    aboutScroll->setWidgetResizable(true);
    aboutScroll->setFrameShape(QFrame::NoFrame);
    aboutScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    aboutScroll->setWidget(aboutContent);
    tabs->addTab(aboutScroll, {});
    auto diagnosticPage = new DiagnosticsPage(tabs);
    if (auto pageLayout = diagnosticPage->layout()) pageLayout->setContentsMargins(32, 0, 32, 28);
    if (auto duplicateTitle = diagnosticPage->findChild<QLabel *>("settingsSection")) duplicateTitle->hide();
    tabs->addTab(scrollPage(diagnosticPage), {});
    auto *labs = new QWidget;
    labs->setObjectName("settingsAiPage");
    auto *labsLayout = new QVBoxLayout(labs);
    labsLayout->setContentsMargins(0, 0, 0, 0);
    labsLayout->setSpacing(0);
    auto *toggleLayout = new QVBoxLayout;
    toggleLayout->setContentsMargins(32, 0, 32, 0);
    toggleLayout->setSpacing(6);
    aiAnalysisEnabled_ = new QCheckBox(labs);
    aiAnalysisEnabled_->setObjectName("aiAnalysisEnabled");
    toggleLayout->addWidget(aiAnalysisEnabled_);
    auto *hint = mutedLabel({}, labs);
    hint->setObjectName("aiAnalysisHint");
    hint->setWordWrap(true);
    toggleLayout->addWidget(hint);
    labsLayout->addLayout(toggleLayout);
    aiPage_ = new AiSettingsPage(labs, credentials);
    labsLayout->addWidget(aiPage_);
    labsLayout->addStretch();
    connect(aiAnalysisEnabled_, &QCheckBox::toggled, aiPage_, &QWidget::setVisible);
    connect(aiAnalysisEnabled_, &QCheckBox::toggled, toolbarActions_.value("generateInstructions"), &QWidget::setVisible);
    aiPage_->hide();
    toolbarActions_.value("generateInstructions")->hide();
    tabs->addTab(scrollPage(labs), {});
    auto navigationLayout = new QVBoxLayout(navigation_);
    navigationLayout->setContentsMargins(0, 0, 0, 0);
    navigationLayout->setSpacing(4);
    navigationButtons_.resize(tabs->count());
    const QStringList navIcons{"select", "sun", "settings", "scroll", "layout-settings", "help", "json", "notes"};
    for (int index : {1, 2, 0, 3, 4, 7, 6, 5}) {
        auto button = textButton({}, false, navigation_);
        button->setObjectName("settingsNav_" + QString::number(index));
        button->setProperty("settingsNav", true);
        button->setCheckable(true);
        button->setIcon(glyph(navIcons[index]));
        button->setIconSize({18, 18});
        button->setMinimumHeight(20);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        navigationButtons_[index] = button;
        navigationLayout->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, tabs, index] {
            tabs->setCurrentIndex(index);
            updateNavigation();
        });
    }
    connect(tabs, &QTabWidget::currentChanged, this, [this] { updateNavigation(); });
    connect(noteButton, &QPushButton::clicked, this, [this] {
        // Built on demand so it always reflects the language that is active when
        // it is opened, and so a reader who never asks pays nothing for it.
        auto *note = new QDialog(this);
        note->setObjectName("authorNoteDialog");
        note->setAttribute(Qt::WA_DeleteOnClose);
        note->setWindowModality(Qt::WindowModal);
        note->setWindowTitle(tr("作者留言"));
        note->setFixedWidth(520);
        auto layout = new QVBoxLayout(note);
        layout->setContentsMargins(24, 22, 24, 20);
        layout->setSpacing(16);
        auto heading = new QLabel(tr("作者留言"), note);
        heading->setObjectName("authorNoteHeading");
        layout->addWidget(heading);
        auto text = new QLabel(note);
        text->setObjectName("authorNoteText");
        text->setWordWrap(true);
        text->setTextFormat(Qt::PlainText);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse);
        text->setText(tr("我是印迹，学生个人开发者。\n\n"
                         "做它的原因很直接：Vibe Coding 时 AI 像一台许愿机，一句话就能变出能跑的界面；"
                         "可一旦要改细节，想法很清楚，但要表达就很困难。于是我想，能不能把需求直接标在图上——"
                         "哪一块、多大、往哪挪，让想法先被看见，再被实现。EditHere 就是这个想法的产物。\n\n"
                         "最近在忙秋招，更新会慢一些，但不会停，很多设想中的功能也在逐步实现。"
                         "我希望能从 EditHere 出发，挖掘更多人与 AI 交互的创新工具，开发最好的人机交互软件！\n\n"
                         "如果你觉得它有用，欢迎在 GitHub 点一个 Star，这对我很重要，或把遇到的问题提给我。"
                         "感谢使用它的你。"));
        layout->addWidget(text);
        auto actions = new QHBoxLayout;
        auto close = textButton(tr("关闭"), false, note);
        close->setObjectName("authorNoteClose");
        auto star = textButton(tr("去 GitHub 点个 Star"), true, note);
        star->setObjectName("authorNoteStar");
        star->setToolTip(tr("在浏览器中打开 EditHere 的 GitHub 仓库。"));
        actions->addWidget(close);
        actions->addStretch();
        actions->addWidget(star);
        layout->addLayout(actions);
        connect(close, &QPushButton::clicked, note, &QDialog::accept);
        connect(star, &QPushButton::clicked, note, [] {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/Inginnng/EditHere")));
        });
        note->adjustSize();
        note->show();
    });
    updater_ = new UpdateChecker(this);
    connect(updateSource_, &QComboBox::currentIndexChanged, this, [this, status, releases] {
        const auto source = updateSource_->currentData().toString();
        if (source == activeUpdateSource_) return;
        const auto problem = updateSourceHandler_ ? updateSourceHandler_(source) : QString();
        if (!problem.isEmpty()) {
            const QSignalBlocker blocker(updateSource_);
            updateSource_->setCurrentIndex(updateSource_->findData(activeUpdateSource_));
            status->setText(problem);
            return;
        }
        const bool recheck = updater_->busy() || !updateResult_.tagName.isEmpty();
        activeUpdateSource_ = source;
        updater_->setSourcePreference(source);
        updateResult_ = {UpdateChecker::Failed, {}, {}, {}, {}, {}, {}, {}};
        releases->setProperty("updateAvailable", false);
        releases->setProperty("automaticUpdate", false);
        releases->setProperty("releaseUrl", UpdateChecker::releasesUrl(UpdateChecker::preferredSource(source)));
        releases->setText(tr("打开发布页"));
        findChild<QPushButton *>("checkUpdates")->setEnabled(true);
        status->setText(tr("更新源已保存。"));
        if (recheck) showUpdates(true);
    });
    connect(cancelUpdate, &QPushButton::clicked, updater_, &UpdateChecker::cancelDownload);
    connect(check, &QPushButton::clicked, this, [this, status, check] {
        if (updater_->downloading()) return;
        status->setText(tr("正在检查更新…"));
        check->setEnabled(false);
        updater_->check();
    });
    connect(updater_, &UpdateChecker::finished, this, [this] { offerUpdate(updater_->lastResult()); });
    connect(releases, &QPushButton::clicked, this, [this, releases, status, progressBar, cancelUpdate] {
        if (releases->property("updateAvailable").toBool()) {
            const auto &result = updateResult_;
            const bool isInstaller = UpdateChecker::installedCopy();
            if (!UpdateChecker::canAutoInstall(result, isInstaller, windowsUpdates)) {
                if (!QDesktopServices::openUrl(result.url))
                    status->setText(tr("无法打开浏览器，请访问：%1").arg(result.url.toString()));
                return;
            }
            status->setText(tr("正在下载安装器…"));
            releases->setEnabled(false);
            updateSource_->setEnabled(false);
            findChild<QPushButton *>("checkUpdates")->setEnabled(false);
            progressBar->setVisible(true);
            progressBar->setRange(0, 100);
            progressBar->setValue(0);
            cancelUpdate->show();
            updater_->downloadAndInstall(result.installer, result.installerHash, isInstaller, result.tagName,
                                         result.installerSignature);
        } else {
            const auto url = releases->property("releaseUrl").toUrl();
            const auto releaseUrl = url.isEmpty()
                ? UpdateChecker::releasesUrl(UpdateChecker::preferredSource(activeUpdateSource_)) : url;
            if (!QDesktopServices::openUrl(releaseUrl))
                status->setText(tr("无法打开浏览器，请访问：%1").arg(releaseUrl.toString()));
        }
    });
    connect(updater_, &UpdateChecker::downloadProgress, this,
            [progressBar](qint64 received, qint64 total) {
                if (total > 0) {
                    progressBar->setRange(0, 100);
                    progressBar->setValue(static_cast<int>(received * 100 / total));
                } else {
                    progressBar->setRange(0, 0);
                }
            });
    connect(updater_, &UpdateChecker::installerPreparing, this, [this, status, progressBar] {
        status->setText(tr("正在检查安装条件并准备更新，当前工作将保留到安装器就绪。"));
        progressBar->setRange(0, 0);
    });
    connect(updater_, &UpdateChecker::installStarted, this, [this] {
        // Updating is not saving the settings draft. Restore the live preview,
        // and let the controller own the already-confirmed application exit.
        reject();
        emit updateInstallStarted();
    });
    connect(updater_, &UpdateChecker::installFailed, this,
            [this, status, releases, progressBar, cancelUpdate](const QString &message) {
                status->setText(message);
                releases->setEnabled(true);
                updateSource_->setEnabled(true);
                findChild<QPushButton *>("checkUpdates")->setEnabled(true);
                progressBar->setVisible(false);
                cancelUpdate->hide();
            });
    footer_ = new QWidget(content);
    footer_->setObjectName("settingsFooter");
    footer_->setAttribute(Qt::WA_StyledBackground);
    auto footerLayout = new QVBoxLayout(footer_);
    footerLayout->setContentsMargins(24, 16, 24, 18);
    footerLayout->setSpacing(10);
    error_ = new QLabel(footer_);
    error_->setObjectName("errorLabel");
    error_->setProperty("error", true);
    error_->setWordWrap(true);
    error_->hide();
    footerLayout->addWidget(error_);
    auto actions = new QHBoxLayout;
    auto reset = textButton({}, false, footer_);
    reset->setObjectName("settingsReset");
    reset->setProperty("settingsQuiet", true);
    auto guide = textButton({}, false, footer_);
    guide->setObjectName("restartGuide");
    guide->setProperty("settingsQuiet", true);
    auto cancel = textButton({}, false, footer_);
    cancel->setObjectName("settingsCancel");
    auto saveButton = textButton({}, true, footer_);
    saveButton->setObjectName("settingsSave");
    saveButton->setDefault(true);
    actions->addWidget(reset);
    actions->addWidget(guide);
    actions->addStretch();
    actions->addWidget(cancel);
    actions->addWidget(saveButton);
    footerLayout->addLayout(actions);
    contentLayout->addWidget(footer_);
    connect(reset, &QPushButton::clicked, this, [this] {
        setDraft(defaultSettings());
        error_->hide();
    });
    connect(cancel, &QPushButton::clicked, this, &SettingsDialog::reject);
    connect(guide, &QPushButton::clicked, this, [this] {
        reject();
        emit guideRequested();
    });
    connect(saveButton, &QPushButton::clicked, this, &SettingsDialog::save);
    connect(theme_, &QComboBox::currentIndexChanged, this, [this] { error_->hide(); });
    connect(language_, &QComboBox::currentIndexChanged, this, [this] {
        error_->hide();
        applyLanguage(static_cast<LanguageMode>(language_->currentData().toInt()));
    });
    connect(launchAtLogin_, &QCheckBox::toggled, this, [this] { error_->hide(); });
    // Every label is set in retranslate(), so the constructor has to call it too.
    retranslate();
    setDraft(settings);
    updateNavigation();
    updateAppearance();
}
void SettingsDialog::changeEvent(QEvent *event) {
    QDialog::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        retranslate();
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange)
        updateAppearance();
}
void SettingsDialog::retranslate() {
    setWindowTitle(tr("EditHere 设置"));
    if (auto title = findChild<QLabel *>("settingsTitle"))
        title->setText(tr("设置"));
    shortcutGroupLabels_.value("global")->setText(tr("全局快捷键"));
    shortcutGroupLabels_.value("capture")->setText(tr("截图界面快捷键"));
    shortcutGroupLabels_.value("pin")->setText(tr("贴图窗口快捷键"));
    shortcutGroupLabels_.value("workspace")->setText(tr("应用内快捷键"));
    const auto definitions = shortcutDefinitions();
    for (int i = 0; i < shortcutLabels_.size() && i < definitions.size(); ++i) {
        shortcutLabels_[i]->setText(definitions[i].label);
        const auto input = keys_.value(definitions[i].id);
        if (!input)
            continue;
        input->setAccessibleName(definitions[i].label + tr("快捷键"));
        input->setToolTip(definitions[i].global ? tr("在其他应用中也可使用；清空则停用。")
                                                : tr("在 EditHere 编辑窗口中使用；清空则停用。"));
        if (auto field = input->findChild<QLineEdit *>())
            field->setPlaceholderText(tr("点击录制快捷键"));
    }
    const QStringList tabTitles{tr("快捷键"), tr("外观"), tr("默认行为"), tr("长截图"),
                                tr("工具栏"), tr("关于与更新"), tr("诊断日志"), tr("实验室")};
    for (int i = 0; i < tabs_->count() && i < tabTitles.size(); ++i) {
        tabs_->setTabText(i, tabTitles[i]);
        if (i < navigationButtons_.size()) {
            navigationButtons_[i]->setAccessibleName(tabTitles[i]);
            navigationButtons_[i]->setToolTip(tabTitles[i]);
        }
    }
    aiAnalysisEnabled_->setText(tr("AI 解析"));
    findChild<QLabel *>("aiAnalysisHint")->setText(
        tr("在批注工作台显示 AI 解析。运行时，画面和批注会发送给你配置的模型服务。关闭后仍可将批注返回给 Agent。"));
    if (aiPage_) aiPage_->retranslate();
    if (appearanceTitle_)
        appearanceTitle_->setText(tr("外观模式"));
    if (auto description = findChild<QLabel *>("themeDescription"))
        description->setText(tr("选择适合你的界面。跟随系统会随系统外观自动切换。"));
    theme_->setAccessibleName(tr("外观模式"));
    theme_->setItemText(0, tr("跟随系统"));
    theme_->setItemText(1, tr("亮色"));
    theme_->setItemText(2, tr("暗色"));
    if (languageTitle_)
        languageTitle_->setText(tr("界面语言"));
    if (auto description = findChild<QLabel *>("languageDescription"))
        description->setText(tr("切换后立即预览；保存后生效，取消则回到原来的语言。"));
    language_->setAccessibleName(tr("界面语言"));
    language_->setItemText(0, tr("跟随系统"));
    language_->setItemText(1, languageDisplayName(LanguageMode::SimplifiedChinese));
    language_->setItemText(2, languageDisplayName(LanguageMode::TraditionalChinese));
    language_->setItemText(3, languageDisplayName(LanguageMode::English));
    if (ocrTitle_)
        ocrTitle_->setText(tr("文字识别语言"));
    if (auto description = findChild<QLabel *>("ocrLanguageDescription"))
        description->setText(tr("截图后点击文字识别或按 T 时使用的语言。跟随系统由系统已安装的识别语言决定。"));
    ocrLanguage_->setAccessibleName(tr("文字识别语言"));
    ocrLanguage_->setItemText(0, tr("跟随系统"));
    ocrLanguage_->setItemText(1, ocrLanguageLabel(OcrLanguageMode::SimplifiedChinese));
    ocrLanguage_->setItemText(2, ocrLanguageLabel(OcrLanguageMode::English));
    captureOnStartup_->setText(tr("启动后立即截图"));
    captureOnStartup_->setToolTip(tr("关闭后启动时只驻留托盘；可使用托盘菜单或全局快捷键开始截图。"));
    trayTitle_->setText(tr("托盘图标"));
    findChild<QLabel *>("traySingleClickLabel")->setText(tr("单击"));
    findChild<QLabel *>("trayDoubleClickLabel")->setText(tr("双击"));
    traySingleClick_->setAccessibleName(tr("托盘图标：单击"));
    trayDoubleClick_->setAccessibleName(tr("托盘图标：双击"));
    for (const auto &definition : trayActionDefinitions()) {
        traySingleClick_->setItemText(traySingleClick_->findData(definition.id), definition.label);
        trayDoubleClick_->setItemText(trayDoubleClick_->findData(definition.id), definition.label);
    }
#ifdef Q_OS_MACOS
    findChild<QLabel *>("trayClickHint")->setText(tr("macOS 使用原生状态栏菜单，暂不支持自定义单击和双击。请从菜单选择动作或使用快捷键。"));
#else
    findChild<QLabel *>("trayClickHint")->setText(tr("单击会等待系统双击间隔；菜单动作和快捷键立即响应。Linux 的双击支持取决于桌面托盘。"));
#endif
    launchAtLogin_->setText(tr("开机时启动 EditHere"));
    launchAtLogin_->setToolTip(tr("请保留程序所在文件夹；移动后需重新设置。"));
    fitImageOnOpen_->setText(tr("打开图片时自动适应窗口"));
    fitImageOnOpen_->setToolTip(tr("关闭后以 100% 显示，仍可随时缩放或使用适应窗口。"));
    includeWindowTitle_->setText(tr("导出时附带窗口标题"));
    includeWindowTitle_->setToolTip(tr("关闭后反馈 JSON 不包含窗口标题，应用名称与页面描述仍会保留。"));
    includeRecognizedText_->setText(tr("导出时附带区域文字"));
    includeRecognizedText_->setToolTip(tr("自动在本机识别批注区域文字。关闭后导出 JSON 不包含识别文字，项目仍保留结果。"));
    embedFeedbackImage_->setText(tr("原图嵌入 JSON"));
    embedFeedbackImage_->setToolTip(tr("未勾选时将 JSON 与原图作为独立文件复制。"));
    copyJsonTextWithImage_->setText(tr("复制 JSON 内容时携带原图信息"));
    copyJsonTextWithImage_->setToolTip(tr("默认不携带原图信息；也可在复制按钮内的选项中快速切换。"));
    confirmBeforeDiscard_->setText(tr("关闭批注窗口时询问是否保存"));
    confirmBeforeDiscard_->setToolTip(
        tr("关闭后不再弹出「是否保存当前修改」，直接放弃未保存的批注。在批注窗口里勾选「不再提醒」会关掉这一项。"));
    if (auto label = findChild<QLabel *>("feedbackDirLabel"))
        label->setText(tr("反馈临时目录"));
    feedbackDir_->setPlaceholderText(tr("默认：缓存目录下的 feedback"));
    feedbackDir_->setToolTip(tr("自定义反馈 JSON 临时文件的保存位置。留空使用默认缓存目录。"));
    if (auto browse = findChild<QToolButton *>("feedbackDirBrowse"))
        browse->setToolTip(tr("选择反馈临时目录"));
    if (auto hint = findChild<QLabel *>("exportHint"))
        hint->setText(tr("包含原图的 JSON 可独立还原。保存项目始终包含原图。"));
    if (auto label = findChild<QLabel *>("defaultToolLabel"))
        label->setText(tr("默认标注工具"));
    if (auto hint = findChild<QLabel *>("scrollSettingsHint"))
        hint->setText(tr("长截图默认由你滚动页面；截取时仍可切换方向和自动裁剪。"));
    if (auto label = findChild<QLabel *>("scrollAxisLabel"))
        label->setText(tr("默认截图方向"));
    scrollAxis_->setItemText(0, tr("垂直"));
    scrollAxis_->setItemText(1, tr("水平"));
    scrollAutoCrop_->setText(tr("反向滚动时自动裁剪"));
    scrollUltraLong_->setText(tr("超长截图（最长 200 万像素）"));
    scrollUltraLong_->setToolTip(tr("分块采集并保存 PNG；超过编辑器图像上限时可保存，复制、贴图和编辑受图像大小限制。"));
    defaultTool_->setAccessibleName(tr("默认标注工具"));
    const QStringList tools{tr("智能选块"), tr("点标注"), tr("框选标注"), tr("调整批注")};
    for (int i = 0; i < defaultTool_->count() && i < tools.size(); ++i)
        defaultTool_->setItemText(i, tools[i]);
    if (toolbarTitle_)
        toolbarTitle_->setText(tr("显示在底部工具栏"));
    for (const auto &definition : toolbarActionDefinitions()) {
        auto checkbox = toolbarActions_.value(definition.id);
        if (!checkbox)
            continue;
        checkbox->setText(definition.label);
        checkbox->setAccessibleName(tr("在工具栏显示") + definition.label);
        if (definition.id == "saveImage")
            checkbox->setToolTip(tr("保存包含批注和布局调整的图片。"));
        else if (definition.id == "exportJson")
            checkbox->setToolTip(tr("打开 JSON 预览，可查看或复制反馈。"));
        else if (definition.id == "copyJson")
            checkbox->setToolTip(tr("将 JSON 与配套原图文件复制到剪贴板。"));
    }
    if (versionLabel_)
        versionLabel_->setText(tr("EditHere") + "  " EDITHERE_VERSION);
    if (auto description = findChild<QLabel *>("aboutDescription"))
        description->setText(tr("截图、批注与布局调整，让设计修改意见更清楚。"));
    if (auto note = findChild<QPushButton *>("aboutNoteButton")) {
        note->setText(tr("作者留言"));
        note->setAccessibleName(tr("作者留言"));
        note->setToolTip(tr("关于为什么做 EditHere，以及怎样参与。"));
    }
    if (auto license = findChild<QLabel *>("aboutLicense"))
        license->setText(tr(R"(<a href="https://github.com/Inginnng/EditHere/blob/codex/native/LICENSING.md">查看许可说明</a>)"));
    checkUpdatesOnStartup_->setText(tr("启动时检查更新"));
    findChild<QLabel *>("updateSourceLabel")->setText(tr("更新源"));
    updateSource_->setItemText(0, tr("自动（按系统地区）"));
    findChild<QLabel *>("updateSourceHint")->setText(
        tr("中国大陆优先 AtomGit，其他地区优先 GitHub。手动选择后自动保存。"));
    if (auto status = findChild<QLabel *>("updateStatus"); status && status->text().isEmpty())
        status->setText(tr("尚未检查更新。"));
    if (auto check = findChild<QPushButton *>("checkUpdates"))
        check->setText(tr("检查更新"));
    if (auto releases = findChild<QPushButton *>("openReleases"))
        releases->setText(releases->property("automaticUpdate").toBool() ? tr("立即更新") : tr("打开发布页"));
    if (auto cancelUpdate = findChild<QPushButton *>("cancelUpdate"))
        cancelUpdate->setText(tr("取消"));
    if (auto feedback = findChild<QLabel *>("aboutFeedback"))
        feedback->setText(tr("也可以加入 QQ 群 1018416966（反馈信息专用）；加群时请说明来自 GitHub。"));
    if (auto reset = findChild<QPushButton *>("settingsReset"))
        reset->setText(tr("恢复默认"));
    if (auto guide = findChild<QPushButton *>("restartGuide")) {
        guide->setText(tr("使用引导"));
        guide->setToolTip(tr("关闭设置并打开使用引导；未保存的设置将不会保存。"));
    }
    if (auto cancel = findChild<QPushButton *>("settingsCancel"))
        cancel->setText(tr("取消"));
    if (auto save = findChild<QPushButton *>("settingsSave"))
        save->setText(saving_ ? tr("正在保存…") : tr("保存设置"));
    updateNavigation();
}
void SettingsDialog::applyLanguage(LanguageMode mode) {
    if (mode == appliedLanguage_)
        return;
    if (!installLanguage(mode)) {
        diagnostics::write(diagnostics::Level::Error, "settings.language", "Interface translation could not be loaded");
        error_->setText(tr("界面语言加载失败，请重新安装 EditHere。"));
        error_->show();
        QSignalBlocker blocker(language_);
        language_->setCurrentIndex(language_->findData(static_cast<int>(appliedLanguage_)));
        return;
    }
    appliedLanguage_ = mode;
    // Qt sends LanguageChange to every top-level widget, which covers the editor
    // window and its canvases. The tray menu is a child, so it is updated through
    // this signal instead, and this dialog rebuilds its own labels directly.
    emit languageApplied();
    retranslate();
}
void SettingsDialog::reject() {
    if (saving_) return;
    updater_->cancelDownload();
    // Cancelling undoes the live language preview along with every other edit.
    applyLanguage(languageOnEntry_);
    QDialog::reject();
}
void SettingsDialog::done(int result) {
    if (!saving_) QDialog::done(result);
}
void SettingsDialog::showUpdates(bool checkNow) {
    tabs_->setCurrentWidget(findChild<QWidget *>("settingsAboutPage"));
    if (checkNow)
        QTimer::singleShot(0, findChild<QPushButton *>("checkUpdates"), &QPushButton::click);
}
void SettingsDialog::offerUpdate(const UpdateChecker::Result &result, bool installNow) {
    updateResult_ = result;
    showUpdates();
    findChild<QLabel *>("updateStatus")->setText(result.message);
    findChild<QPushButton *>("checkUpdates")->setEnabled(true);
    auto releases = findChild<QPushButton *>("openReleases");
    releases->setProperty("updateAvailable", result.status == UpdateChecker::Available);
    releases->setProperty("releaseUrl", result.url);
    const bool automatic = UpdateChecker::canAutoInstall(result, UpdateChecker::installedCopy(), windowsUpdates);
    if (windowsUpdates && result.status == UpdateChecker::Available && !automatic)
        findChild<QLabel *>("updateStatus")->setText(result.message +
            tr(" 此版本不满足可信安装条件，请前往发布页手动下载。"));
    releases->setProperty("automaticUpdate", automatic);
    releases->setText(automatic ? tr("立即更新") : tr("打开发布页"));
    // Use the release already checked at startup, including its matched package
    // and checksum; do not start a second GitHub/Gitee query.
    if (installNow && result.status == UpdateChecker::Available)
        QTimer::singleShot(0, releases, &QPushButton::click);
}
void SettingsDialog::showToolbar() {
    tabs_->setCurrentWidget(findChild<QWidget *>("settingsToolbarPage"));
}
void SettingsDialog::showAi() {
    tabs_->setCurrentWidget(findChild<QWidget *>("settingsAiPage"));
}
void SettingsDialog::setLaunchAtLoginNotice(const QString &notice) {
    launchAtLoginNotice_->setText(notice);
    launchAtLoginNotice_->setVisible(!notice.isEmpty());
}
void SettingsDialog::setGlobalShortcutNotice(const QString &notice) {
    globalShortcutNotice_->setText(notice);
    globalShortcutNotice_->setVisible(!notice.isEmpty());
}
void SettingsDialog::setDraft(const AppSettings &settings) {
    {
        const QSignalBlocker blocker(updateSource_);
        updateSource_->setCurrentIndex(updateSource_->findData(settings.updateSource));
        activeUpdateSource_ = settings.updateSource;
        updater_->setSourcePreference(settings.updateSource);
    }
    aiAnalysisEnabled_->setChecked(settings.aiAnalysisEnabled);
    aiPage_->setSettings(settings);
    captureStyle_ = settings.captureStyle;
    for (auto it = keys_.cbegin(); it != keys_.cend(); ++it)
        it.value()->setKeySequence(settings.shortcuts.value(it.key()));
    for (auto it = toolbarActions_.cbegin(); it != toolbarActions_.cend(); ++it)
        it.value()->setChecked(settings.toolbarActions.contains(it.key()));
    theme_->setCurrentIndex(theme_->findData(static_cast<int>(settings.theme)));
    language_->setCurrentIndex(language_->findData(static_cast<int>(settings.language)));
    ocrLanguage_->setCurrentIndex(ocrLanguage_->findData(static_cast<int>(settings.ocrLanguage)));
    captureOnStartup_->setChecked(settings.captureOnStartup);
    traySingleClick_->setCurrentIndex(traySingleClick_->findData(settings.traySingleClick));
    trayDoubleClick_->setCurrentIndex(trayDoubleClick_->findData(settings.trayDoubleClick));
    launchAtLogin_->setChecked(settings.launchAtLogin);
    fitImageOnOpen_->setChecked(settings.fitImageOnOpen);
    legacyEmbedOriginal_ = settings.embedOriginal;
    embedFeedbackImage_->setChecked(settings.imageExportMode == ImageExportMode::Embedded);
    copyJsonTextWithImage_->setChecked(settings.copyJsonTextWithImage);
    legacyIncludeFeedbackPreview_ = settings.includeFeedbackPreview;
    regionOcrEnabled_ = settings.regionOcrEnabled;
    includeRecognizedText_->setChecked(settings.includeRecognizedText);
    includeWindowTitle_->setChecked(settings.includeWindowTitle);
    confirmBeforeDiscard_->setChecked(settings.confirmBeforeDiscard);
    checkUpdatesOnStartup_->setChecked(settings.checkUpdatesOnStartup);
    feedbackDir_->setText(QDir::toNativeSeparators(settings.feedbackDir));
    scrollAxis_->setCurrentIndex(scrollAxis_->findData(static_cast<int>(settings.scrollAxis)));
    scrollAutoCrop_->setChecked(settings.scrollAutoCrop);
    scrollUltraLong_->setChecked(settings.scrollUltraLong);
    defaultTool_->setCurrentIndex(settings.defaultTool);
}
AppSettings SettingsDialog::settings() const {
    AppSettings result;
    result.aiAnalysisEnabled = aiAnalysisEnabled_->isChecked();
    aiPage_->applyTo(result);
    result.captureStyle = captureStyle_;
    result.captureOnStartup = captureOnStartup_->isChecked();
    result.traySingleClick = traySingleClick_->currentData().toString();
    result.trayDoubleClick = trayDoubleClick_->currentData().toString();
    result.launchAtLogin = launchAtLogin_->isChecked();
    result.fitImageOnOpen = fitImageOnOpen_->isChecked();
    result.imageExportMode = embedFeedbackImage_->isChecked() ? ImageExportMode::Embedded : ImageExportMode::File;
    result.copyJsonTextWithImage = copyJsonTextWithImage_->isChecked();
    result.embedOriginal = legacyEmbedOriginal_;
    result.includeFeedbackPreview = legacyIncludeFeedbackPreview_;
    result.regionOcrEnabled = regionOcrEnabled_;
    result.includeRecognizedText = includeRecognizedText_->isChecked();
    result.includeWindowTitle = includeWindowTitle_->isChecked();
    result.confirmBeforeDiscard = confirmBeforeDiscard_->isChecked();
    result.checkUpdatesOnStartup = checkUpdatesOnStartup_->isChecked();
    result.updateSource = updateSource_->currentData().toString();
    result.feedbackDir = QDir::fromNativeSeparators(feedbackDir_->text().trimmed());
    result.scrollAxis = static_cast<Qt::Orientation>(scrollAxis_->currentData().toInt());
    result.scrollAutoCrop = scrollAutoCrop_->isChecked();
    result.scrollUltraLong = scrollUltraLong_->isChecked();
    result.defaultTool = defaultTool_->currentIndex();
    result.language = static_cast<LanguageMode>(language_->currentData().toInt());
    result.ocrLanguage = static_cast<OcrLanguageMode>(ocrLanguage_->currentData().toInt());
    result.theme = static_cast<ThemeMode>(theme_->currentData().toInt());
    result.toolbarActions.clear();
    for (const auto &definition : toolbarActionDefinitions())
        if (toolbarActions_.value(definition.id)->isChecked())
            result.toolbarActions.append(definition.id);
    for (auto it = keys_.cbegin(); it != keys_.cend(); ++it)
        result.shortcuts.insert(it.key(), it.value()->keySequence());
    return result;
}
void SettingsDialog::setApplyHandler(std::function<QString(const AppSettings &)> handler) {
    apply_ = std::move(handler);
}
void SettingsDialog::setUpdatePreparationHandler(std::function<bool()> handler) {
    updater_->setInstallConfirmation(std::move(handler));
}
void SettingsDialog::setUpdateExitConfirmation(std::function<bool()> handler) {
    updater_->setExitConfirmation(std::move(handler));
}
void SettingsDialog::resizeEvent(QResizeEvent *event) {
    QDialog::resizeEvent(event);
    updateNavigation();
}
void SettingsDialog::updateNavigation() {
    if (!sidebar_ || !tabs_ || navigationButtons_.isEmpty()) return;
    const bool compact = width() < 820;
    if (compactNavigation_ != compact || sidebar_->minimumWidth() == 0) {
        compactNavigation_ = compact;
        sidebar_->setFixedWidth(compact ? 60 : 176);
        sidebarBrand_->setVisible(!compact);
        sidebarTitle_->setVisible(!compact);
        sidebarVersion_->setVisible(!compact);
        sidebar_->layout()->setContentsMargins(compact ? 8 : 12, 24, compact ? 8 : 12, 20);
        sidebar_->setProperty("compact", compact);
        // A compact rail keeps the label available to keyboards and screen
        // readers through the same accessible name and tooltip.
        for (auto button : navigationButtons_) {
            button->setProperty("compact", compact);
            button->style()->unpolish(button);
            button->style()->polish(button);
        }
    }
    const QStringList navIcons{"select", "sun", "settings", "scroll", "layout-settings", "help", "json", "notes"};
    for (int i = 0; i < navigationButtons_.size(); ++i) {
        auto button = navigationButtons_[i];
        const bool selected = tabs_->currentIndex() == i;
        button->setChecked(selected);
        button->setText(compact ? QString() : tabs_->tabText(i));
        button->setIcon(glyph(navIcons[i], selected ? accent() : QColor()));
    }
    pageTitle_->setText(tabs_->tabText(tabs_->currentIndex()));
}
void SettingsDialog::updateAppearance() {
    if (updatingAppearance_ || !sidebar_) return;
    updatingAppearance_ = true;
    const bool dark = isDarkTheme();
    const auto css = QString(R"(
QDialog#settingsDialog { background:%1; font-size:13px; }
QWidget#settingsSidebar { background:%2; border-right:1px solid %3; }
QWidget#settingsContent, QTabWidget#settingsTabs::pane { background:%1; border:0; }
QTabWidget#settingsTabs QWidget[settingsBody="true"] { background:%1; }
QLabel#settingsBrand { font-size:18px; font-weight:600; }
QLabel#settingsTitle, QLabel#settingsSidebarVersion { color:%4; font-size:12px; }
QLabel#settingsPageTitle { font-size:24px; font-weight:600; }
QWidget#settingsNavigation QPushButton[settingsNav="true"] { background:transparent; border:1px solid transparent; border-radius:7px; color:%4; padding:7px 12px; text-align:left; }
QWidget#settingsNavigation QPushButton[settingsNav="true"]:hover { background:%5; color:%6; }
QWidget#settingsNavigation QPushButton[settingsNav="true"]:checked { background:%7; color:%8; font-weight:600; }
QWidget#settingsNavigation QPushButton[settingsNav="true"]:focus { border-color:%8; }
QWidget#settingsNavigation QPushButton[compact="true"] { padding:7px 11px; }
QWidget#settingsFooter { background:%1; border-top:1px solid %3; }
QWidget#settingsFooter QPushButton[settingsQuiet="true"] { background:transparent; color:%4; padding:7px 8px; }
QWidget#settingsFooter QPushButton[settingsQuiet="true"]:hover { background:%5; color:%6; }
QWidget#settingsFooter QPushButton#settingsSave { padding:8px 19px; }
QWidget#settingsDialog QLabel#settingsSection { font-size:13px; font-weight:600; }
)").arg(dark ? "#23252b" : "#ffffff", dark ? "#1c1e23" : "#f6f7f9",
        dark ? "#34363e" : "#e9eaee", dark ? "#a1a5b2" : "#727886",
        dark ? "#2a2d35" : "#edeff3", dark ? "#ebedf3" : "#222631",
        dark ? "#263750" : "#e8f1ff", accent().name());
    if (styleSheet() != css) setStyleSheet(css);
    updateNavigation();
    updatingAppearance_ = false;
}
void SettingsDialog::setSaving(bool saving) {
    saving_ = saving;
    tabs_->setEnabled(!saving);
    navigation_->setEnabled(!saving);
    footer_->setEnabled(!saving);
    if (auto button = findChild<QPushButton *>("settingsSave"))
        button->setText(saving ? tr("正在保存…") : tr("保存设置"));
}
void SettingsDialog::save() {
    if (saving_) return;
    const auto draft = settings();
    auto error = validateSettings(draft);
    if (!error.isEmpty()) {
        diagnostics::write(diagnostics::Level::Error, "settings.apply", error);
        error_->setText(error);
        error_->show();
        return;
    }
    error_->hide();
    const bool hadCredentialChanges = aiPage_->hasPendingCredentials();
    setSaving(true);
    const QPointer<SettingsDialog> guard(this);
    aiPage_->saveCredentials([guard, draft, hadCredentialChanges](bool ok) {
        if (!guard) return;
        guard->setSaving(false);
        if (!ok) {
            guard->showAi();
            return; // The API page retains the credential backend's error.
        }
        const auto error = guard->apply_ ? guard->apply_(draft) : QString();
        if (!error.isEmpty()) {
            guard->applyLanguage(guard->languageOnEntry_);
            diagnostics::write(diagnostics::Level::Error, "settings.apply", error);
            guard->error_->setText(hadCredentialChanges
                ? tr("密钥已保存；其他设置保存失败：%1").arg(error) : error);
            guard->error_->show();
            return;
        }
        guard->accept();
    });
}
} // namespace h2d
