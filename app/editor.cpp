#include "editor.h"
#include "groupnotesdialog.h"
#include "feedbackclipboard.h"
#include "agentprotocol.h"
#include "aifeedbacksnapshot.h"
#include "aiinstructionsdialog.h"
#include <QActionGroup>
#include "ocr.h"
#include "diagnostics.h"
#include "videoplayback.h"
#include "imagearea.h"
#include "guide.h"
#include "inlinenoteedit.h"
#include "detector.h"
#include "explosion.h"
#include "platform.h"
#include "projectfiles.h"
#include "settings.h"
#include "ui.h"
#include "fonts.h"
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QSignalBlocker>
#include <QStyle>
#include <QStandardPaths>
#include <QSet>
#include <QTextDocument>
#include <QToolTip>
#include <QTransform>
#include <QtMath>
#include <QWheelEvent>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTabBar>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <functional>
#include <utility>
namespace h2d {
namespace {
QString limitedText(QString text, qsizetype limit) {
    text.truncate(limit);
    if (!text.isEmpty() && text.back().isHighSurrogate()) text.chop(1);
    return text;
}
QString toolbarGlyph(const QString &id) {
    if (id == "saveProject") return "save";
    if (id == "saveImage") return "image-save";
    if (id == "copyJson") return "json-copy-file";
    if (id == "copyJsonText") return "json-copy-text";
    if (id == "exportJson") return "json";
    if (id == "generateInstructions") return "notes";
    if (id == "capture") return "capture";
    if (id == "fit") return "fit";
    if (id == "copyImage") return "image-copy";
    qWarning() << "Unknown toolbar action:" << id;
    return {};
}
// The editor's own bar: its height, and the inset the shell keeps around the client
// area inside the window frame.
constexpr int kTitleBarHeight = 42;
constexpr int kShellInset = 1;
class JsonPreview final : public QPlainTextEdit {
  public:
    using QPlainTextEdit::QPlainTextEdit;
    std::function<void()> copyJson;

  protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (event->matches(QKeySequence::Copy)) {
            if (copyJson)
                copyJson();
            event->accept();
            return;
        }
        QPlainTextEdit::keyPressEvent(event);
    }
    void contextMenuEvent(QContextMenuEvent *event) override {
        QMenu menu(this);
        auto copy = menu.addAction(QCoreApplication::translate("h2d", "复制完整 JSON"));
        copy->setEnabled(bool(copyJson) && !toPlainText().isEmpty());
        connect(copy, &QAction::triggered, this, [this] {
            if (copyJson)
                copyJson();
        });
        menu.addAction(QCoreApplication::translate("h2d", "全选"), this, &QPlainTextEdit::selectAll);
        menu.exec(event->globalPos());
    }
};
} // namespace
Editor::Editor(QWidget *parent) : QWidget(parent) {
    const bool nativeControls = usesNativeWindowControls();
    setWindowFlags(nativeControls ? Qt::Window : Qt::Window | Qt::FramelessWindowHint);
#ifdef Q_OS_WIN
    // This is an opaque editor, not a capture overlay. A translucent top-level
    // uses a layered backing store on Windows, which can leave most of the
    // surface transparent after moving between monitors with different DPI.
    setAutoFillBackground(true);
#elif !defined(Q_OS_MAC)
    setAttribute(Qt::WA_TranslucentBackground);
#endif
    setAcceptDrops(true);
    setMinimumSize(740, 400);
    shell_ = new QWidget(this);
    shell_->setObjectName("editorShell");
    auto bar = new DragBar(shell_, true);
    connect(bar, &DragBar::maximizeRequested, this, &Editor::toggleMaximized);
    bar_ = bar;
    body_ = new QWidget(shell_);
    QWidget *shell = body_;
    fitShell();
    auto layout = new QVBoxLayout(shell);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    bar->setObjectName("editorTitleBar");
    bar->setFixedHeight(kTitleBarHeight);
    auto header = new QHBoxLayout(bar);
    header->setContentsMargins(14, 0, 6, 0);
    auto brand = new QLabel(bar);
    brand->setObjectName("brand");
    header->addWidget(brand);
    meta_ = new QLabel(bar);
    meta_->setProperty("muted", true);
    meta_->setObjectName("captureContextLabel"); meta_->setTextFormat(Qt::PlainText);
    meta_->setMaximumWidth(360); meta_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    header->addSpacing(10);
    header->addWidget(meta_);
    header->addStretch();
    auto jsonHelp = textButton(tr("无法使用？"), false, bar);
    jsonHelp->setObjectName("jsonHelp");
    header->addWidget(jsonHelp);
    connect(jsonHelp, &QPushButton::clicked, this, &Editor::showJsonHelp);
    hideAnnotations_ = iconButton("eye", {}, bar);
    hideAnnotations_->setObjectName("hideAnnotations");
    hideAnnotations_->setCheckable(true);
    header->addWidget(hideAnnotations_);
    connect(hideAnnotations_, &QPushButton::clicked, this, &Editor::toggleAnnotations);
    regionOcrToggle_ = textButton(QStringLiteral("OCR"), false, bar);
    regionOcrToggle_->setObjectName("toggleRegionOcr");
    regionOcrToggle_->setProperty("tool", true);
    regionOcrToggle_->setFixedSize(44, 34);
    styleControl(regionOcrToggle_, QStringLiteral("padding:4px; min-width:34px; max-width:34px;"));
    regionOcrToggle_->setCheckable(true);
    header->addWidget(regionOcrToggle_);
    connect(regionOcrToggle_, &QPushButton::toggled, this, &Editor::setRegionOcrEnabled);
    auto magnifier=iconButton("magnifier", {}, bar);
    magnifier->setObjectName("toggleMagnifier");
    magnifier->setCheckable(true); magnifier->setChecked(true);
    header->addWidget(magnifier);
    connect(magnifier,&QPushButton::toggled,this,[this,magnifier](bool enabled) {
        canvas_->setMagnifierEnabled(enabled);
        magnifier->setToolTip(enabled ? tr("关闭放大镜") : tr("开启放大镜"));
        magnifier->setAccessibleName(magnifier->toolTip());
    });
    explosion_ = textButton({}, false, bar);
    explosion_->setProperty("glyphName", "explode");
    explosion_->setIcon(glyph("explode"));
    explosion_->setObjectName("explodeButton");
    explosion_->setEnabled(false);
    explosion_->setCheckable(true);
    header->addWidget(explosion_);
    connect(explosion_, &QPushButton::clicked, this, &Editor::explode);
    auto capture = iconButton("capture", {}, bar);
    capture->setObjectName("captureImage");
    auto help = iconButton("help", {}, bar);
    help->setObjectName("showGuide");
    connect(help, &QPushButton::clicked, this, &Editor::showGuide);
    auto open = iconButton("open", {}, bar);
    open->setObjectName("importDocument");
    auto settings = iconButton("settings", {}, bar);
    settings->setObjectName("openSettings");
    connect(settings, &QPushButton::clicked, this, [this] {
        finishNoteEdit();
        emit settingsRequested();
    });
    auto minimize = iconButton("window-minimize", {}, bar);
    minimize->setObjectName("minimizeWindow");
    fullscreen_ = iconButton("fullscreen", {}, bar);
    fullscreen_->setObjectName("fullscreenWindow");
    fullscreen_->setCheckable(true);
    auto close = iconButton("close", {}, bar);
    close->setObjectName("closeWindow");
    header->addWidget(open);
    header->addWidget(capture);
    header->addWidget(settings);
    header->addWidget(help);
    // With the system title bar the traffic lights are the window controls: the
    // editor's own three buttons would be a second, wrong set in the top right.
    // They keep their actions (and remain the fullscreen state holder) but leave
    // the layout, so the bar ends at the tools above.
    if (nativeControls) {
        for (auto button : {minimize, fullscreen_, close})
            button->hide();
    } else {
        header->addWidget(minimize);
        header->addWidget(fullscreen_);
        header->addWidget(close);
    }
    connect(capture, &QPushButton::clicked, this, &Editor::captureRequested);
    connect(open, &QPushButton::clicked, this, [this] { openFile(); });
    connect(minimize, &QPushButton::clicked, this, &QWidget::showMinimized);
#ifdef Q_OS_WIN
    connect(fullscreen_, &QPushButton::clicked, this, [this] {
        if (isFullScreen())
            toggleFullscreen();
        else
            toggleMaximized();
    });
    fullscreenShortcut_ = new QShortcut(QKeySequence(Qt::Key_F11), this);
    fullscreenShortcut_->setContext(Qt::WidgetWithChildrenShortcut);
    fullscreenShortcut_->setAutoRepeat(false);
    connect(fullscreenShortcut_, &QShortcut::activated, this, &Editor::toggleFullscreen);
#else
    connect(fullscreen_, &QPushButton::clicked, this, &Editor::toggleFullscreen);
#endif
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    agentBanner_ = new QWidget(shell);
    agentBanner_->setObjectName("agentSessionBanner");
    auto agentRow = new QHBoxLayout(agentBanner_);
    agentRow->setContentsMargins(14, 8, 14, 8);
    auto agentHint = mutedLabel({}, agentBanner_);
    agentHint->setObjectName("agentSessionHint");
    agentRow->addWidget(agentHint);
    agentRow->addStretch();
    auto agentCancel = textButton({}, false, agentBanner_);
    agentCancel->setObjectName("agentCancel");
    auto agentFinish = textButton({}, true, agentBanner_);
    agentFinish->setObjectName("agentFinish");
    agentCancel->setEnabled(false);
    agentFinish->setEnabled(false);
    agentRow->addWidget(agentCancel);
    agentRow->addWidget(agentFinish);
    connect(agentCancel, &QPushButton::clicked, this, &Editor::agentCancelRequested);
    connect(agentFinish, &QPushButton::clicked, this, &Editor::agentFinishRequested);
    agentBanner_->hide();
    layout->addWidget(agentBanner_);
    auto content = new QHBoxLayout;
    content->setSpacing(0);
    content->setContentsMargins(0, 0, 0, 0);
    imageScroll_ = new ImageArea(shell);
    imageScroll_->setObjectName("imageWell");
    canvas_ = new Canvas;
    imageScroll_->setCanvas(canvas_);
    imageScroll_->viewport()->setMouseTracking(true);
    videoPlayback_ = new VideoPlayback(shell);
    videoPlayback_->videoWidget()->setParent(imageScroll_->viewport());
    videoPlayback_->videoWidget()->hide();
    canvas_->installEventFilter(this);
    content->addWidget(imageScroll_, 1);
    notesPanel_ = new QWidget(shell);
    notesPanel_->setObjectName("notesPanel");
    notesPanel_->setFixedWidth(360);
    auto side = new QVBoxLayout(notesPanel_);
    side->setContentsMargins(8, 8, 8, 6);
    side->setSpacing(6);
    noteCount_ = new QLabel(notesPanel_);
    noteCount_->setObjectName("noteCount");
    noteCount_->setProperty("sectionTitle", true);
    auto noteHeader = new QHBoxLayout;
    noteHeader->setContentsMargins(5, 0, 2, 0);
    noteHeader->addWidget(noteCount_);
    noteHeader->addStretch();
    auto globalNote = iconButton("note-add", {}, notesPanel_);
    globalNote->setObjectName("addGlobalNote");
    globalNote->setFixedSize(28, 28);
    noteHeader->addWidget(globalNote);
    connect(globalNote, &QPushButton::clicked, this, &Editor::addGlobalNote);
    side->addLayout(noteHeader);
    notesScroll_ = new QScrollArea(notesPanel_);
    notesScroll_->setObjectName("notesScroll");
    notesScroll_->setWidgetResizable(true);
    noteContainer_ = new QWidget;
    noteContainer_->setObjectName("noteContainer");
    noteLayout_ = new QVBoxLayout(noteContainer_);
    noteLayout_->setContentsMargins(0, 2, 0, 0);
    noteLayout_->setSpacing(6);
    noteLayout_->setAlignment(Qt::AlignTop);
    emptyNotes_ = mutedLabel({}, noteContainer_);
    emptyNotes_->setObjectName("emptyNotes");
    emptyNotes_->setWordWrap(true);
    emptyNotes_->hide();
    noteLayout_->addWidget(emptyNotes_);
    notesScroll_->setWidget(noteContainer_);
    side->addWidget(notesScroll_, 1);
    inspectorSeparator_ = new QWidget(notesPanel_);
    inspectorSeparator_->setObjectName("inspectorSeparator");
    inspectorSeparator_->setFixedHeight(1);
    inspectorSeparator_->hide();
    side->addWidget(inspectorSeparator_);
    detailsStack_ = new QStackedWidget(shell);
    detailsStack_->setObjectName("detailsStack");
    detailsStack_->setFixedWidth(360);
    detailsStack_->addWidget(notesPanel_);
    content->addWidget(detailsStack_);
    dismissLayout_ = textButton({}, false, imageScroll_->viewport());
    dismissLayout_->setObjectName("dismissLayoutRegion");
    dismissLayout_->setFocusPolicy(Qt::NoFocus);
    styleControl(dismissLayout_, "padding:3px 10px; min-height:20px;");
    dismissLayout_->hide();
    connect(dismissLayout_, &QPushButton::clicked, this, &Editor::removeSelected);
    wave_ = new ExplosionWave(imageScroll_->viewport());
    wave_->setGeometry(imageScroll_->viewport()->rect());
    // What the middle of the window says when there is no picture in it yet. It sits
    // on the viewport rather than in a layout so that it covers exactly the place a
    // picture is going to land, which is the place to aim a drop at.
    emptyWell_ = new QWidget(imageScroll_->viewport());
    emptyWell_->setObjectName("emptyWell");
    auto well = new QVBoxLayout(emptyWell_);
    well->setContentsMargins(24, 24, 24, 24);
    well->setSpacing(16);
    well->addStretch();
    emptyHint_ = mutedLabel({}, emptyWell_);
    emptyHint_->setObjectName("emptyHint");
    emptyHint_->setAlignment(Qt::AlignCenter);
    emptyHint_->setWordWrap(true);
    emptyHint_->setStyleSheet("font-size:13px;");
    // The label takes the whole width and centres its own text: a wrapped QLabel
    // asked for a sizeHint slightly narrower than the line really is, and on a
    // scaled display that clipped the tail into a second line.
    well->addWidget(emptyHint_);
    // A drop is not the only way in: the button opens the same file chooser the tray
    // entry does, so the window is usable without anything to drag into it.
    emptyImport_ = textButton({}, true, emptyWell_);
    emptyImport_->setObjectName("emptyImport");
    emptyImport_->setMinimumWidth(184);
    emptyImport_->setFixedHeight(34);
    connect(emptyImport_, &QPushButton::clicked, this, [this] { openFile(); });
    well->addWidget(emptyImport_, 0, Qt::AlignCenter);
    well->addStretch();
    emptyWell_->installEventFilter(this);
    emptyWell_->setGeometry(imageScroll_->viewport()->rect());
    emptyWell_->hide();
    layout->addLayout(content, 1);
    setBar_ = new QWidget(shell);
    setBar_->setObjectName("imageSetBar");
    auto setRow = new QHBoxLayout(setBar_);
    setRow->setContentsMargins(14, 6, 14, 6);
    setTitle_ = new QLabel(setBar_);
    setTabs_ = new QTabBar(setBar_);
    setTabs_->setObjectName("imageSetTabs");
    setTabs_->setExpanding(false);
    setTabs_->setUsesScrollButtons(true);
    setRow->addWidget(setTitle_);
    setRow->addWidget(setTabs_, 1);
    auto groupNotes = textButton(tr("整组意见"), false, setBar_);
    groupNotes->setObjectName("imageSetGroupNotes");
    setRow->addWidget(groupNotes);
    connect(groupNotes, &QPushButton::clicked, this, &Editor::editGroupNotes);
    connect(setTabs_, &QTabBar::currentChanged, this, &Editor::selectSetPage);
    setBar_->hide();
    layout->addWidget(setBar_);
    layout->addWidget(videoPlayback_);
    videoPlayback_->hide();
    connect(videoPlayback_, &VideoPlayback::framePaused, this, &Editor::showVideoPreview);
    connect(videoPlayback_, &VideoPlayback::frameCaptured, this, &Editor::displayVideoFrame);
    connect(videoPlayback_, &VideoPlayback::frameCaptureFailed, this, &Editor::toast);
    connect(videoPlayback_, &VideoPlayback::playbackStarted, this, [this] {
        if (!video_) return;
        finishNoteEdit(); commitVideoFrame(); resetLayoutTools();
        showVideoPreview(videoPlayback_->frameSize(), videoPlayback_->positionMs() * 1000);
        detailsStack_->setEnabled(false); updateControls();
    });
    connect(videoPlayback_, &VideoPlayback::positioningStarted, this, [this] {
        if (!video_) return;
        finishNoteEdit(); commitVideoFrame();
        showVideoPreview(videoPlayback_->frameSize(), videoPlayback_->positionMs() * 1000);
        updateControls();
    });
    connect(videoPlayback_, &VideoPlayback::metadataChanged, this, [this](qint64 duration) {
        if (video_) { video_->durationMs = duration; updateVideoFrames(); }
    });
    connect(videoPlayback_, &VideoPlayback::reviewRequested, this, &Editor::reviewVideoFrame);
    connect(videoPlayback_, &VideoPlayback::failed, this, [this](const QString &error) {
        diagnostics::write(diagnostics::Level::Error, "video.playback", error);
        videoPlayback_->videoWidget()->hide();
        toast(error); detailsStack_->setEnabled(true); updateControls();
    });
    connect(videoPlayback_, &VideoPlayback::sourceRelocationRequested, this, [this] {
        if (!video_) return;
        const int project = projectGeneration_;
        const QString path = QFileDialog::getOpenFileName(this, tr("重新指定视频"), {},
            tr("视频 (*.mp4 *.mov *.mkv *.webm *.avi *.m4v);;所有文件 (*)"));
        if (path.isEmpty() || project != projectGeneration_ || !video_) return;
        finishNoteEdit(); commitVideoFrame();
        video_->source = QFileInfo(path).absoluteFilePath(); video_->dirty = true;
        emit projectEdited();
        videoPlayback_->open(video_->source, videoFrameUs_ >= 0 ? videoFrameUs_ / 1000 : video_->positionMs);
    });
    qApp->installEventFilter(this);
    hint_ = mutedLabel({}, shell);
    hint_->setAlignment(Qt::AlignCenter);
    hint_->setFixedHeight(26);
    hint_->setObjectName("editorHint");
    hint_->hide();
    auto dock = new QHBoxLayout;
    dock_ = dock;
    dock->setContentsMargins(12, 3, 12, 10);
    dock->setSpacing(4);
    dock->addStretch();
    QStringList names{"smart", "point", "rect", "select"};
    for (int i = 0; i < 4; i++) {
        auto button = iconButton(names[i], {}, shell);
        button->setCheckable(true);
        button->setObjectName("mode_" + names[i]);
        modes_.append(button);
        dock->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, i] { setMode(static_cast<Canvas::Mode>(i)); });
    }
    dock->addSpacing(10);
    undo_ = iconButton("undo", {}, shell);
    redo_ = iconButton("redo", {}, shell);
    dock->addWidget(undo_);
    dock->addWidget(redo_);
    connect(undo_, &QPushButton::clicked, this, &Editor::undo);
    connect(redo_, &QPushButton::clicked, this, &Editor::redo);
    dock->addSpacing(10);
    auto minus = iconButton("zoom-out", {}, shell), plus = iconButton("zoom-in", {}, shell);
    minus->setObjectName("zoomOut");
    plus->setObjectName("zoomIn");
    zoom_ = textButton("100%", false, shell);
    zoom_->setObjectName("imageZoom");
    zoom_->setFixedWidth(64);
    dock->addWidget(minus);
    dock->addWidget(zoom_);
    dock->addWidget(plus);
    connect(minus, &QPushButton::clicked, this, [this] { zoom(canvas_->zoom() / 1.2); });
    connect(plus, &QPushButton::clicked, this, [this] { zoom(canvas_->zoom() * 1.2); });
    connect(zoom_, &QPushButton::clicked, this, [this] {
        if (fitted_)
            zoom(canvas_->nativeZoom());
        else
            fit();
    });
    notesToggle_ = iconButton("notes", {}, shell);
    notesToggle_->setCheckable(true);
    notesToggle_->setObjectName("collapseNotes");
    dock->addWidget(notesToggle_);
    connect(notesToggle_, &QPushButton::clicked, this, [this] {
        detailsStack_->setVisible(!detailsStack_->isVisible());
        updateControls();
    });
    auto separator = new QWidget(shell);
    separator->setObjectName("toolbarSeparator");
    separator->setFixedSize(1, 24);
    dock->addSpacing(5);
    dock->addWidget(separator);
    dock->addSpacing(5);
    for (const auto &definition : toolbarActionDefinitions()) {
        const QString icon = toolbarGlyph(definition.id);
        if (icon.isEmpty()) continue;
        auto button = iconButton(icon, {}, shell);
        button->setObjectName(definition.id);
        outputButtons_.insert(definition.id, button);
        dock->addWidget(button);
        if (definition.id == "saveProject") connect(button, &QPushButton::clicked, this, [this] { saveProject(); });
        else if (definition.id == "saveImage") connect(button, &QPushButton::clicked, this, [this] { saveImage(true); });
        else if (definition.id == "copyJsonText") {
            connect(button, &QPushButton::clicked, this, &Editor::copyJsonText);
            copyJsonTextOptions_ = makeCopyJsonTextOptions(button, "copyJsonTextOptions");
        }
        else if (definition.id == "copyJson") connect(button, &QPushButton::clicked, this, &Editor::copyJson);
        else if (definition.id == "exportJson") connect(button, &QPushButton::clicked, this, &Editor::exportJson);
        else if (definition.id == "generateInstructions") connect(button, &QPushButton::clicked, this, &Editor::generateInstructions);
        else if (definition.id == "capture") connect(button, &QPushButton::clicked, this, &Editor::captureRequested);
        else if (definition.id == "fit") connect(button, &QPushButton::clicked, this, &Editor::fit);
        else if (definition.id == "copyImage") connect(button, &QPushButton::clicked, this, &Editor::copyImage);
    }
    auto more = iconButton("more", {}, shell);
    more->setObjectName("moreActions");
    dock->addWidget(more);
    connect(more, &QPushButton::clicked, this, [this, more] { showContext(more->mapToGlobal(QPoint(0, 0))); });
    dock->addStretch();
    auto grip = new QSizeGrip(shell);
    dock->addWidget(grip);
    layout->addLayout(dock);
    connect(canvas_, &Canvas::editRequested, this, &Editor::editNote);
    connect(canvas_, &Canvas::hintChanged, hint_, &QLabel::setText);
    connect(canvas_, &Canvas::zoomRequested, this, [this](double value, QPointF anchor) {
        zoomAt(value, QPointF(canvas_->pos()) + anchor);
    });
    connect(canvas_, &Canvas::contextRequested, this, &Editor::showContext);
    connect(canvas_, &Canvas::panRequested, this, &Editor::panImage);
    connect(canvas_, &Canvas::regionRequested, this, &Editor::addManualRegion);
    connect(canvas_, &Canvas::movementAnnotationRequested, this, &Editor::editMovement);
    connect(canvas_, &Canvas::geometryChanged, this, [this](const Note &n, QRectF layerRect) {
        finishNoteEdit();
        const auto note = std::find_if(doc_.notes.cbegin(), doc_.notes.cend(),
            [&](const Note &stored) { return stored.id == n.id; });
        if (note == doc_.notes.cend()) return;
        const auto index = note - doc_.notes.cbegin();
        if (!note->embeddedImageId.isEmpty()) {
            const auto layer = std::find_if(doc_.embeddedImages.cbegin(), doc_.embeddedImages.cend(),
                [&](const EmbeddedImage &item) { return item.id == note->embeddedImageId; });
            if (layer == doc_.embeddedImages.cend() || layerRect.isEmpty() || layer->rect == layerRect) return;
            const auto imageIndex = layer - doc_.embeddedImages.cbegin();
            history_.remember(doc_);
            auto &image = doc_.embeddedImages[imageIndex];
            image.rect = layerRect;
            doc_.notes[index].rect = embeddedAnnotationRect(image, doc_.image.rect());
        } else {
            if (note->rect == n.rect && note->point == n.point) return;
            history_.remember(doc_);
            auto &stored = doc_.notes[index];
            stored.point = n.point;
            stored.rect = n.rect;
            if (!stored.movementSource) {
                stored.recognizedText = {};
                recognizedRegions_.remove(n.id);
            }
        }
        // A drag starts from a copy. Keep any text or metadata edited since then.
        doc_.notes[index].updatedAt = n.updatedAt;
        changed();
    });
    connect(canvas_, &Canvas::selectionChanged, this, [this] { renderNotes(); });
    const auto defaults = defaultSettings();
    auto shortcut = [this, &defaults](const QString &id, auto handler) {
        auto s = new QShortcut(defaults.shortcuts.value(id), this);
        s->setObjectName("shortcutAction_" + id);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        shortcuts_.insert(id, s);
        connect(s, &QShortcut::activated, this, handler);
    };
    shortcut("undo", &Editor::undo);
    shortcut("redo", &Editor::redo);
    shortcut("save", [this] { saveProject(); });
    shortcut("open", [this] { openFile(); });
    shortcut("copy", &Editor::copyImage);
    shortcut("pinImage", [this] {
        if (videoPreview_ && !ensureVideoAnnotationFrame()) return;
        if (hasDocument()) emit pinImageRequested(doc_.image);
    });
    shortcut("copyJson", &Editor::copyJson);
    shortcut("saveImage", [this] { saveImage(true); });
    shortcut("hideAnnotations", &Editor::toggleAnnotations);
    shortcut("addGlobalNote", &Editor::addGlobalNote);
    shortcut("paste", &Editor::pasteImage);
    shortcut("export", &Editor::exportJson);
    shortcut("fit", &Editor::fit);
    shortcut("delete", &Editor::removeSelected);
    shortcut("close", [this] {
        if (guideActive()) {
            dismissGuide();
            return;
        }
        if (isFullScreen()) {
            toggleFullscreen();
            return;
        }
        if (explosionActive_) {
            if (componentEditing_ && (!layoutCanvas_->selected().isEmpty() || layoutCanvas_->drawingMode()))
                layoutCanvas_->cancelInteraction();
            else
                setExplosionActive(false);
        } else
            this->close();
    });
    shortcut("smart", [this] { setMode(Canvas::Smart); });
    shortcut("point", [this] { setMode(Canvas::Point); });
    shortcut("rectangle", [this] { setMode(Canvas::Rectangle); });
    shortcut("adjust", [this] { setMode(Canvas::Adjust); });
    shortcut("explode", &Editor::explode);
    shortcut("component", [this] {
        if (explosionActive_)
            setComponentEditing(true);
    });
    setShortcuts(defaults.shortcuts);
    resize(1260, 850);
    // Every label of the permanent chrome is set here, so a live language change
    // only has to call this again.
    retranslate();
}
void Editor::retranslate() {
    const auto brandLabel = tr("EditHere");
    setWindowTitle(brandLabel);
    if (auto brand = findChild<QLabel *>("brand"))
        brand->setText(brandLabel);
    // Header and dock buttons carry an icon, so their tooltip is the only label
    // they have; it doubles as the accessible name.
    auto tooltip = [this](const char *name, const QString &text) {
        if (auto button = findChild<QPushButton *>(name)) {
            button->setToolTip(text);
            button->setAccessibleName(text);
        }
    };
    tooltip("captureImage", tr("重新截图"));
    tooltip("showGuide", tr("使用引导"));
    tooltip("importDocument", tr("导入图片、视频或项目"));
    tooltip("openSettings", tr("设置"));
    tooltip("minimizeWindow", tr("最小化"));
    tooltip("closeWindow", tr("关闭当前截图"));
    tooltip("addGlobalNote", tr("添加全局批注"));
    tooltip("zoomOut", tr("缩小"));
    tooltip("zoomIn", tr("放大"));
    tooltip("moreActions", tr("更多操作"));
    updateAnnotationVisibility();
    updateRegionOcrButton();
    if (auto magnifier = findChild<QPushButton *>("toggleMagnifier"))
        tooltip("toggleMagnifier", magnifier->isChecked() ? tr("关闭放大镜") : tr("开启放大镜"));
    if (auto agentHint = findChild<QLabel *>("agentSessionHint"))
        agentHint->setText(tr("AI 正在等待你的修改意见"));
    if (auto cancel = findChild<QPushButton *>("agentCancel"))
        cancel->setText(tr("取消"));
    if (auto finish = findChild<QPushButton *>("agentFinish"))
        finish->setText(tr("完成并返回 AI"));
    emptyNotes_->setText(tr("圈出位置，或添加一条全局意见。"));
    if (emptyHint_)
        emptyHint_->setText(tr("可拖入图片或视频，也可粘贴图片"));
    if (emptyImport_)
        emptyImport_->setText(tr("导入图片、视频或项目"));
    if (videoPlayback_) videoPlayback_->retranslate();
    if (video_) updateVideoFrames();
    zoom_->setToolTip(tr("切换适应窗口 / 原始像素 1:1"));
    zoom_->setAccessibleName(zoom_->toolTip());
    auto primary = [](QPushButton *button, const QString &text) {
        button->setToolTip(text);
        button->setAccessibleName(text);
    };
    primary(undo_, tr("撤销"));
    primary(redo_, tr("重做"));
    dismissLayout_->setText(tr("取消选框"));
    dismissLayout_->setToolTip(tr("复位并取消选框，保留原图和文字批注 (Delete)"));
    updateLayoutDismissButton();
    if (explosion_)
        explosion_->setText(tr("大爆炸"));
    updateToolLabels();
    updateFullscreenButton();
    updateToolbar();
    if (canvas_)
        canvas_->retranslate();
    if (layoutCanvas_)
        layoutCanvas_->retranslate();
    if (layoutInspector_)
        layoutInspector_->retranslate();
    // Note cards cache translated placeholders, fold labels and accessibility
    // names, so drop them and let renderNotes() build them again.
    for (auto it = noteCards_.begin(); it != noteCards_.end(); ++it)
        if (it.value()) {
            noteLayout_->removeWidget(it.value());
            it.value()->hide();
            it.value()->deleteLater();
        }
    noteCards_.clear();
    noteEditors_.clear();
    if (hasDocument())
        renderNotes();
    else {
        noteCount_->setText(tr("批注 %1 条").arg(0));
        emptyNotes_->hide();
    }
    updateLayoutControls();
}
void Editor::updatePageContextLabel() {
    const QJsonObject context = video_ && (videoPreview_ || !hasDocument() || !doc_.capture.contains("page"))
                                    ? video_->capture : doc_.capture;
    const QString page = context["page"].toString();
    const QSize size = hasDocument() ? doc_.image.size() : videoPreview_ ? canvas_->imageSize() : QSize();
    QString base = size.isEmpty() ? QString() : QString("%1 × %2").arg(size.width()).arg(size.height());
    if (video_) base += " · " + videoTimeLabel(videoPreview_ ? video_->positionMs : std::max<qint64>(0, videoFrameUs_) / 1000);
    const QString full = page.isEmpty() ? base : base.isEmpty() ? page : base + " · " + page;
    meta_->setText(QFontMetrics(meta_->font()).elidedText(full, Qt::ElideRight, 350));
    meta_->setToolTip(full);
    meta_->setProperty("pageContext", page);
}
void Editor::setPageContext(const QString &page) {
    const QString trimmed = page.trimmed();
    validatePageContext(trimmed);
    auto apply = [&](QJsonObject &capture, const QString &source, const QString &at) {
        if (capture.isEmpty()) capture = {{"source", source}, {"capturedAt", at}};
        capture["page"] = trimmed; capture["pageSource"] = "agent"; validateCaptureContext(capture);
    };
    if (video_) {
        apply(video_->capture, "video", timestamp());
        for (auto &frame : video_->frames) { apply(frame.document.capture, frame.document.source, frame.document.createdAt); frame.document.dirty = true; }
        video_->dirty = true;
    }
    if (hasDocument()) { apply(doc_.capture, doc_.source, doc_.createdAt); doc_.dirty = true; commitVideoFrame(); }
    if (video_ || hasDocument()) emit projectEdited();
    updatePageContextLabel();
}
void Editor::showGuide() {
    finishNoteEdit();
    if (!hasDocument()) setDocument(fromImage(exampleImage(), "demo", tr("引导示例")));
    if (!guide_) {
        guide_ = new GuideOverlay(this);
        connect(guide_, &GuideOverlay::dismissed, this, &Editor::guideDismissed);
    }
    if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
    guide_->start();
}
void Editor::dismissGuide() {
    if (guide_) guide_->dismiss();
}
bool Editor::guideActive() const {
    return guide_ && guide_->isVisible();
}
void Editor::setShortcuts(const QMap<QString, QKeySequence> &bindings) {
    for (auto it = shortcuts_.begin(); it != shortcuts_.end(); ++it) {
        const auto sequence = bindings.value(it.key());
        it.value()->setKey(sequence);
        it.value()->setEnabled(!sequence.isEmpty());
    }
    if (fullscreenShortcut_)
        fullscreenShortcut_->setEnabled(!bindings.values().contains(fullscreenShortcut_->key()));
    updateToolLabels();
}
void Editor::updateToolLabels() {
    const QStringList ids{"smart", "point", "rectangle", "adjust"};
    const QStringList labels{tr("智能选块"), tr("点标注"), tr("框选"), tr("调整批注")};
    auto label = [this](const QString &id, const QString &name) {
        const auto shortcut = shortcuts_.value(id);
        const auto key = shortcut ? shortcut->key().toString(QKeySequence::NativeText) : QString();
        return key.isEmpty() ? name : name + " (" + key + ")";
    };
    for (int i = 0; i < modes_.size(); ++i)
        modes_[i]->setToolTip(label(ids[i], labels[i]));
    explosion_->setToolTip(label("explode", tr("大爆炸")));
}
void Editor::setDocument(Document document, const QString &projectPath) {
    dismissGuide();
    finishNoteEdit();
    clearProjectMedia();
    projectPath_ = projectPath;
    showDocument(std::move(document));
}
void Editor::showDocument(Document document) {
    stopViewportPan();
    const bool standalone = !video_ && !imageSet_;
    const bool preserveView = video_ && canvas_->imageSize() == document.image.size();
    if (video_) history_.activateFrame(videoFrameUs_, document);
    if (imageSet_) history_.activate(imageSet_->pages.at(setPageIndex_).id);
    if (!document.embeddedImages.isEmpty()) synchronizeEmbeddedImageNotes(document);
    const auto previousMode = canvas_->mode();
    const auto previousOrigin = imageScroll_->imageOrigin();
    const bool previousFitted = fitted_;
    if (!preserveView) {
        annotationsVisible_ = true;
        updateAnnotationVisibility();
    }
    resetLayoutTools();
    cancelRegionRecognition();
    doc_ = std::move(document);
    if (standalone &&
        (doc_.dirty || (projectPath_.isEmpty() && (doc_.source == "screen" || doc_.source == "clipboard"))))
        emit projectEdited();
    normalizeNoteParents(doc_);
    for (const auto &note : doc_.notes) recognizedRegions_.insert(note.id, recognitionKey(note));
    videoPreview_ = false;
    detailsStack_->setEnabled(true);
    canvas_->setDocument(&doc_);
    if (preserveView) canvas_->setMode(previousMode);
    else setMode(static_cast<Canvas::Mode>(preferences_.defaultTool));
    fitted_ = preserveView ? previousFitted : preferences_.fitImageOnOpen;
    canvas_->setLayoutPreview(doc_.layout.has_value());
    updateLayoutControls();
    if (!preserveView) detailsStack_->show();
    detailsStack_->setCurrentWidget(notesPanel_);
    meta_->setText(QString("%1 × %2").arg(doc_.image.width()).arg(doc_.image.height()));
    updatePageContextLabel();
    renderNotes();
    if (!preserveView) {
        if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
        show();
    }
    if (!preserveView) configureNativeWindow(this, false);
    QRect available = QGuiApplication::screenAt(QCursor::pos())
                          ? QGuiApplication::screenAt(QCursor::pos())->availableGeometry()
                          : QGuiApplication::primaryScreen()->availableGeometry();
    if (standalone && !isFullScreen() && !isMaximized()) {
        resize(std::min(1260, available.width() - 60), std::min(850, available.height() - 80));
        move(available.center() - rect().center());
    }
    const int generation = ++generation_;
    if (preserveView) imageScroll_->setImageOrigin(previousOrigin);
    else {
        // The first layout pass can run after an immediate pan or wheel event.
        // Only initialize the view if it is still the one we left here.
        const auto origin = imageScroll_->imageOrigin();
        const auto scale = canvas_->zoom();
        QTimer::singleShot(0, this, [this, generation, origin, scale, fitOnOpen = fitted_] {
            if (generation != generation_ || fitted_ != fitOnOpen) return;
            if (fitted_) fit();
            else if (qFuzzyCompare(scale, canvas_->zoom()) && imageScroll_->imageOrigin() == origin) {
                zoom(canvas_->nativeZoom());
                imageScroll_->centerImage();
            }
        });
    }
    // Only analyze a video frame once the user stops stepping through the timeline.
    if (video_) QTimer::singleShot(250, this, [this, generation] { detectCurrentFrame(generation); });
    else detectCurrentFrame(generation);
    if (!preserveView) {
        raise(); activateWindow(); canvas_->setFocus();
    }
    syncVideoGeometry();
    if (videoPlayback_) videoPlayback_->videoWidget()->hide();
    updateControls();
    updateEmptyState();
}
void Editor::detectCurrentFrame(int generation) {
    if (generation != generation_) return;
    if (doc_.blocksDetected) return;
    if (video_ && (videoPlayback_->playing() || videoPlayback_->positioning())) {
        QTimer::singleShot(250, this, [this, generation] { detectCurrentFrame(generation); });
        return;
    }
    auto watcher = new QFutureWatcher<QVector<Candidate>>(this);
    connect(watcher, &QFutureWatcher<QVector<Candidate>>::finished, this, [this, watcher, generation] {
        if (generation == generation_) {
            mergeDetectedBlocks(doc_.candidates, watcher->result());
            doc_.blocksDetected = true;
            canvas_->refresh();
            updateLayoutControls();
        }
        watcher->deleteLater();
    });
    watcher->setFuture(QtConcurrent::run([image = doc_.image] { return detectBlocks(image); }));
}
void Editor::commitSetPage() {
    if (!imageSet_ || setPageIndex_ < 0 || setPageIndex_ >= imageSet_->pages.size()) return;
    imageSet_->pages[setPageIndex_].document = doc_;
    if (doc_.dirty) imageSet_->dirty = true;
}
void Editor::updateSetPages() {
    if (!imageSet_ || !setTabs_) return;
    QSignalBlocker blocked(setTabs_);
    while (setTabs_->count() > imageSet_->pages.size()) setTabs_->removeTab(setTabs_->count() - 1);
    for (int i = 0; i < imageSet_->pages.size(); ++i) {
        const auto &page = imageSet_->pages[i];
        const int count = documentAnnotationCount(page.document);
        const QString label = count ? QString("%1 · %2").arg(page.name).arg(count) : page.name;
        if (i >= setTabs_->count()) setTabs_->addTab(label); else setTabs_->setTabText(i, label);
        setTabs_->setTabToolTip(i, page.name);
    }
    setTabs_->setCurrentIndex(setPageIndex_);
    setTitle_->setText(imageSet_->name);
    setTitle_->setToolTip(tr("只返回有批注的页面；AI 按页面 ID 维护组图"));
    setBar_->show();
}
void Editor::selectSetPage(int index) {
    if (!imageSet_ || index < 0 || index >= imageSet_->pages.size() || index == setPageIndex_) return;
    finishNoteEdit(); commitSetPage();
    setPageIndex_ = index;
    imageSet_->activeId = imageSet_->pages.at(index).id;
    showDocument(imageSet_->pages.at(index).document);
    updateSetPages();
}
void Editor::setImageSet(ImageSet project, const QString &path) {
    validateImageSet(project);
    dismissGuide(); finishNoteEdit(); clearProjectMedia();
    imageSet_ = std::move(project); setPageIndex_ = -1;
    projectPath_ = path;
    selectSetPage(imageSet_->activePageIndex());
}
void Editor::editGroupNotes() {
    if (!imageSet_) return;
    finishNoteEdit();
    const auto project = projectGeneration_;
    GroupNotesDialog dialog(imageSet_->groupNotes, this);
    if (dialog.exec() != QDialog::Accepted || project != projectGeneration_ || !imageSet_) return;
    if (dialog.notes() == imageSet_->groupNotes) return;
    imageSet_->groupNotes = editableGroupNotes(dialog.notes());
    imageSet_->dirty = true; updateSetPages();
    emit projectEdited();
}
void Editor::markFeedbackSubmitted() {
    clearDirtyFlags();
}
bool Editor::projectDirty() const {
    return doc_.dirty || (imageSet_ && imageSet_->dirty) || (video_ && video_->dirty);
}
void Editor::clearDirtyFlags() {
    doc_.dirty = false;
    if (imageSet_) {
        imageSet_->dirty = false;
        for (auto &page : imageSet_->pages) page.document.dirty = false;
    }
    if (video_) {
        video_->dirty = false;
        for (auto &frame : video_->frames) frame.document.dirty = false;
    }
}
void Editor::clearProjectMedia() {
    ++projectGeneration_;
    history_.clear();
    imageSet_.reset();
    setPageIndex_ = -1;
    setBar_->hide();
    video_.reset(); videoFrameUs_ = -1;
    videoPreview_ = false;
    canvas_->setPreviewSize({});
    if (videoPlayback_) { videoPlayback_->clear(); videoPlayback_->hide(); videoPlayback_->videoWidget()->hide(); }
    if (detailsStack_) detailsStack_->setEnabled(true);
}
void Editor::loadMedia(const QString &path) {
    if (isImageSetFile(path)) { setImageSet(loadImageSet(path), path.endsWith(".edithere", Qt::CaseInsensitive) ? path : QString()); }
    else if (isVideoFile(path)) {
        if (!QFileInfo(path).isFile()) throw std::runtime_error(tr("视频文件不存在").toStdString());
        VideoProject project;
        project.source = QFileInfo(path).absoluteFilePath();
        project.capture = {{"source", "video"}, {"capturedAt", timestamp()}, {"fileName", QFileInfo(path).fileName().left(1024)}};
        setVideoProject(std::move(project));
    } else if (isVideoProjectFile(path)) {
        setVideoProject(loadVideoProject(path), path.endsWith(".edithere", Qt::CaseInsensitive) ? path : QString());
    } else {
        setDocument(loadDocument(path), path.endsWith(".edithere", Qt::CaseInsensitive) ? path : QString());
    }
}
void Editor::setVideoProject(VideoProject project, const QString &path) {
    dismissGuide(); finishNoteEdit(); cancelRegionRecognition(); stopViewportPan();
    clearProjectMedia(); resetLayoutTools(); ++generation_;
    std::sort(project.frames.begin(), project.frames.end(), [](const VideoFrame &a, const VideoFrame &b) {
        return a.timestampUs < b.timestampUs;
    });
    video_ = std::move(project); projectPath_ = path;
    doc_ = {}; canvas_->setDocument(nullptr);
    videoPlayback_->show();
    renderNotes(); updateControls(); updateEmptyState();
    show(); configureNativeWindow(this, false); raise(); activateWindow();
    if (!video_->frames.isEmpty()) {
        // Review is available independently of source-video availability.
        const auto frame = video_->frames.first();
        videoFrameUs_ = frame.timestampUs;
        showDocument(frame.document);
        videoPlayback_->reviewAt(frame.timestampUs);
    }
    const QUrl source(video_->source);
    // A saved project can move from Windows to another OS. QFileInfo there
    // treats C:/... as relative while QUrl treats C as a protocol; retain it as
    // a missing local source rather than asking the media backend to open it.
    const bool windowsPath = video_->source.size() >= 3 && video_->source[0].isLetter() &&
                             video_->source[1] == ':' &&
                             (video_->source[2] == '/' || video_->source[2] == '\\');
    const bool local = windowsPath || QFileInfo(video_->source).isAbsolute() ||
                       source.scheme().isEmpty() || source.isLocalFile();
    const QString localPath = source.isLocalFile() ? source.toLocalFile() : video_->source;
    if (!local || QFileInfo(localPath).isFile())
        videoPlayback_->open(video_->source, video_->positionMs);
    else toast(tr("源视频未找到，可查看已保存的批注画面，或重新指定视频。"));
    updateVideoFrames();
    updatePageContextLabel();
}
void Editor::commitVideoFrame() {
    if (!video_ || videoFrameUs_ < 0 || doc_.image.isNull()) return;
    if (doc_.dirty) video_->dirty = true;
    auto document = doc_;
    document.notes = history_.committedNotes(doc_);
    // This is an editable-frame snapshot, not an export boundary. Serialising
    // it here used to validate an unfinished comment from an OCR callback and
    // let the resulting exception escape through Qt's event loop.
    const bool annotated = hasEditableVideoFrame(document);
    auto &frames = video_->frames;
    auto it = std::lower_bound(frames.begin(), frames.end(), videoFrameUs_,
        [](const VideoFrame &frame, qint64 time) { return frame.timestampUs < time; });
    const bool exists = it != frames.end() && it->timestampUs == videoFrameUs_;
    if (annotated) {
        if (exists) {
            // Most edits only change text or geometry. Avoid rebuilding every
            // timeline marker and recounting every other frame on each commit.
            const bool sameCount = documentAnnotationCount(it->document) == documentAnnotationCount(document);
            it->document = std::move(document);
            if (sameCount) return;
        } else frames.insert(it, VideoFrame{videoFrameUs_, std::move(document)});
    } else if (exists) {
        history_.retireFrame(std::move(document));
        frames.erase(it);
    } else return;
    updateVideoFrames();
}
void Editor::showVideoPreview(const QSize &size, qint64 timestampUs) {
    if (!video_ || size.isEmpty()) return;
    const bool preserveView = canvas_->imageSize() == size;
    const bool changeSurface = !videoPreview_ || !preserveView;
    const auto previousOrigin = imageScroll_->imageOrigin();
    if (!videoPreview_) {
        finishNoteEdit(); commitVideoFrame(); cancelRegionRecognition(); resetLayoutTools();
        history_.activate({});
        doc_ = {}; videoFrameUs_ = -1;
        ++generation_; // Invalidate analysis belonging to the previous captured frame.
        renderNotes();
    }
    videoPreview_ = true;
    if (changeSurface) canvas_->setPreviewSize(size);
    if (preserveView) imageScroll_->setImageOrigin(previousOrigin);
    else {
        fitted_ = preferences_.fitImageOnOpen;
        if (fitted_) fit();
        else { zoom(canvas_->nativeZoom()); imageScroll_->centerImage(); }
        const int generation = generation_;
        QTimer::singleShot(0, this, [this, generation] {
            if (generation == generation_ && videoPreview_ && fitted_) fit();
        });
    }
    video_->positionMs = std::max<qint64>(0, timestampUs / 1000);
    meta_->setText(tr("%1 × %2 · %3").arg(size.width()).arg(size.height()).arg(videoTimeLabel(video_->positionMs)));
    updatePageContextLabel();
    syncVideoGeometry();
    auto view = videoPlayback_->videoWidget();
    if (!view->isVisible()) { view->show(); view->raise(); }
    detailsStack_->setEnabled(!videoPlayback_->playing() && !videoPlayback_->positioning());
    updateControls(); updateEmptyState();
}
bool Editor::ensureVideoAnnotationFrame() {
    if (!video_ || !videoPreview_) return hasDocument();
    if (videoPlayback_->playing() || videoPlayback_->positioning()) return false;
    const bool captured = videoPlayback_->captureCurrentFrame();
    // A pixel readback can succeed while creating its editable document fails.
    // Leave the video visible and let the next annotation attempt retry.
    if (!hasDocument()) videoPlayback_->cancelFrameCapture();
    return captured && hasDocument();
}
void Editor::displayVideoFrame(const QImage &image, qint64 timestampUs) {
    if (!video_) return;
    try {
        finishNoteEdit(); commitVideoFrame();
        // Keep the current draft and undo history when pausing again on the same frame.
        if (videoFrameUs_ == timestampUs && hasDocument()) {
            videoPlayback_->videoWidget()->hide(); detailsStack_->setEnabled(true); updateControls(); return;
        }
        Document next;
        const auto it = std::find_if(video_->frames.cbegin(), video_->frames.cend(), [timestampUs](const VideoFrame &frame) {
            return frame.timestampUs == timestampUs;
        });
        if (it != video_->frames.cend()) next = it->document;
        else {
            next = fromImage(image.convertToFormat(QImage::Format_RGB32), "video", tr("视频画面 %1").arg(videoTimeLabel(timestampUs / 1000)), true);
            if (!video_->capture.isEmpty()) {
                const auto capturedAt = next.createdAt; next.capture = video_->capture; next.capture["capturedAt"] = capturedAt;
            }
        }
        videoFrameUs_ = timestampUs;
        showDocument(std::move(next));
        video_->positionMs = timestampUs / 1000;
        meta_->setText(tr("%1 × %2 · %3").arg(doc_.image.width()).arg(doc_.image.height()).arg(videoTimeLabel(timestampUs / 1000)));
        updatePageContextLabel();
        updateVideoFrames();
    } catch (const std::exception &error) {
        showError(QString::fromUtf8(error.what()));
    }
}
void Editor::reviewVideoFrame(qint64 timestampUs) {
    if (!video_) return;
    finishNoteEdit(); commitVideoFrame();
    const auto it = std::find_if(video_->frames.cbegin(), video_->frames.cend(), [timestampUs](const VideoFrame &frame) {
        return frame.timestampUs == timestampUs;
    });
    if (it == video_->frames.cend()) return;
    const auto document = it->document;
    videoPlayback_->reviewAt(timestampUs);
    if (videoFrameUs_ != timestampUs || !hasDocument()) {
        videoFrameUs_ = timestampUs;
        showDocument(document);
    } else {
        detailsStack_->setEnabled(true);
        updateControls();
    }
    video_->positionMs = timestampUs / 1000;
    meta_->setText(tr("%1 × %2 · %3").arg(doc_.image.width()).arg(doc_.image.height()).arg(videoTimeLabel(timestampUs / 1000)));
    updatePageContextLabel();
    updateVideoFrames();
}
void Editor::updateVideoFrames() {
    if (!video_) return;
    QVector<QPair<qint64, int>> frames;
    for (const auto &frame : video_->frames) frames.append({frame.timestampUs, documentAnnotationCount(frame.document)});
    videoPlayback_->setAnnotatedFrames(frames);
}
void Editor::syncVideoGeometry() {
    if (!videoPlayback_ || canvas_->imageSize().isEmpty()) return;
    auto view = videoPlayback_->videoWidget();
    view->setGeometry(QRect(canvas_->mapTo(imageScroll_->viewport(), QPoint()), canvas_->size()));
}
VideoProject Editor::videoProject() {
    finishNoteEdit(); commitVideoFrame();
    if (!video_) throw std::runtime_error("No video project is open");
    if (videoPreview_) video_->positionMs = videoPlayback_->positionMs();
    return *video_;
}
int Editor::totalAnnotationCount() {
    finishNoteEdit();
    if (imageSet_) { commitSetPage(); return imageSetAnnotationCount(*imageSet_); }
    if (video_) { commitVideoFrame(); return videoAnnotationCount(*video_); }
    return documentAnnotationCount(doc_);
}
QByteArray Editor::projectBytes() {
    finishNoteEdit(); commitVideoFrame();
    if (imageSet_) { commitSetPage(); return serializeImageSet(*imageSet_); }
    if (video_ && videoPreview_) video_->positionMs = videoPlayback_->positionMs();
    return video_ ? serializeVideoProject(*video_) : serializeDocument(doc_, true);
}
void Editor::toggleMaximized() {
    if (!isMaximized()) {
        showMaximized();
        return;
    }
#ifdef Q_OS_WIN
    const QSize maximizedSize = size();
#endif
    showNormal();
#ifdef Q_OS_WIN
    // Qt's frameless window can lose its restore bounds when it is hidden,
    // minimized or switched to fullscreen while maximized.
    if (size() == maximizedSize && beforeMaximizeGeometry_.isValid() &&
        QGuiApplication::screenAt(beforeMaximizeGeometry_.center()))
        setGeometry(beforeMaximizeGeometry_);
#endif
}
void Editor::toggleFullscreen() {
    stopViewportPan();
    if (!isFullScreen()) {
        beforeFullscreenState_ = windowState() & ~Qt::WindowMinimized;
        beforeFullscreenGeometry_ = isMaximized() ? normalGeometry() : geometry();
        beforeFullscreenOrigin_ = imageScroll_->imageOrigin();
        beforeFullscreenGeneration_ = generation_;
        beforeFullscreenZoom_ = canvas_->zoom();
        if (isMaximized()) {
            // Windows 上窗口处于最大化状态时直接 showFullScreen() 不生效，
            // 需要先退出最大化，再在下一次事件循环中进入全屏。
            toggleMaximized();
            QTimer::singleShot(0, this, &QWidget::showFullScreen);
        } else
            showFullScreen();
    } else {
        if (beforeFullscreenState_.testFlag(Qt::WindowMaximized))
            showMaximized();
        else {
            showNormal();
            if (beforeFullscreenGeometry_.isValid())
                setGeometry(beforeFullscreenGeometry_);
        }
        // An origin saved for another page or zoom no longer describes this image.
        const int generation = beforeFullscreenGeneration_;
        const QPointF position = beforeFullscreenOrigin_;
        const double scale = beforeFullscreenZoom_;
        QTimer::singleShot(0, this, [this, generation, position, scale] {
            if (generation == generation_ && !isFullScreen() && !fitted_ && qFuzzyCompare(scale, canvas_->zoom()))
                imageScroll_->setImageOrigin(position);
        });
    }
    updateFullscreenButton();
}
void Editor::updateFullscreenButton() {
    if (!fullscreen_) return;
    const bool full = isFullScreen();
#ifdef Q_OS_WIN
    if (!full) {
        const bool maximized = isMaximized();
        const auto icon = maximized ? QStyle::SP_TitleBarNormalButton : QStyle::SP_TitleBarMaxButton;
        const auto label = maximized ? tr("还原窗口") : tr("最大化");
        fullscreen_->setChecked(maximized);
        // The title bar uses the platform's maximize/restore pixmaps in this state.
        fullscreen_->setProperty("glyphName", QVariant());
        fullscreen_->setIcon(style()->standardIcon(icon));
        fullscreen_->setToolTip(label);
        fullscreen_->setAccessibleName(label);
        return;
    }
#endif
    const QString name = full ? "fullscreen-exit" : "fullscreen";
    const QString label = full ? tr("退出全屏") : tr("全屏");
    fullscreen_->setChecked(full);
    fullscreen_->setProperty("glyphName", name);
    fullscreen_->setIcon(glyph(name));
    fullscreen_->setToolTip(label);
    fullscreen_->setAccessibleName(label);
}
bool Editor::event(QEvent *event) {
    const bool handled = QWidget::event(event);
    if (event->type() == QEvent::DevicePixelRatioChange && canvas_) {
        const double pixelZoom = canvas_->zoom() * zoomDeviceRatio_;
        const int generation = generation_;
        QTimer::singleShot(0, this, [this, pixelZoom, generation] {
            if (generation != generation_ || canvas_->imageSize().isEmpty()) return;
            if (fitted_) fit();
            else zoom(pixelZoom * canvas_->nativeZoom());
        });
    }
    return handled;
}
void Editor::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
#ifdef Q_OS_WIN
        const auto oldState = static_cast<QWindowStateChangeEvent *>(event)->oldState();
        if (isMaximized() && !(oldState & (Qt::WindowMinimized | Qt::WindowMaximized | Qt::WindowFullScreen)))
            beforeMaximizeGeometry_ = normalGeometry();
#endif
        updateFullscreenButton();
    }
    if (event->type() == QEvent::LanguageChange) {
        // Cards cache their own placeholder and fold labels, so commit the pending
        // edit and let renderNotes() build them again in the new language.
        finishNoteEdit();
        retranslate();
    }
    if (event->type() == QEvent::ActivationChange && !isActiveWindow())
        stopViewportPan();
}
void Editor::panImage(QPoint delta) {
    if (canvas_->imageSize().isEmpty() || delta.isNull()) return;
    fitted_ = false;
    imageScroll_->setImageOrigin(imageScroll_->imageOrigin() + delta);
}
void Editor::stopViewportPan() {
    if (!viewportPanning_) return;
    viewportPanning_ = false;
    imageScroll_->viewport()->unsetCursor();
}
void Editor::fit() {
    if (canvas_->imageSize().isEmpty())
        return;
    fitted_ = true;
    QSize area = imageScroll_->viewport()->size() - QSize(36, 36);
    const auto imageSize = canvas_->imageSize();
    canvas_->setZoom(std::min({canvas_->nativeZoom(), double(std::max(80, area.width())) / imageSize.width(),
                               double(std::max(80, area.height())) / imageSize.height()}));
    if (layoutCanvas_)
        layoutCanvas_->setZoom(canvas_->zoom());
    imageScroll_->centerImage();
    updateZoomLabel();
}
void Editor::zoom(double value) {
    zoomAt(value, QPointF(imageScroll_->viewport()->width() / 2.0,
                          imageScroll_->viewport()->height() / 2.0));
}
void Editor::zoomAt(double value, QPointF viewportAnchor) {
    if (canvas_->imageSize().isEmpty())
        return;
    if (value == 0) {
        fit();
        return;
    }
    if (!std::isfinite(value)) return;
    const QPointF imagePoint = (viewportAnchor - imageScroll_->imageOrigin()) / canvas_->zoom();
    fitted_ = false;
    canvas_->setZoom(value);
    if (layoutCanvas_)
        layoutCanvas_->setZoom(canvas_->zoom());
    imageScroll_->setImageOrigin(viewportAnchor - imagePoint * canvas_->zoom());
    updateZoomLabel();
}
void Editor::updateZoomLabel() {
    zoomDeviceRatio_ = canvas_->devicePixelRatioF();
    const double percent = canvas_->zoom() * zoomDeviceRatio_ * 100;
    zoom_->setText((percent < 3 ? QString::number(percent, 'f', 1) : QString::number(qRound(percent))) + "%");
}
void Editor::fitShell() {
    if (!shell_)
        return;
    const int width = this->width(), height = this->height();
    const int inner = std::max(0, width - 2 * kShellInset);
    shell_->setGeometry(0, 0, width, height);
    if (bar_)
        bar_->setGeometry(kShellInset, kShellInset, inner, kTitleBarHeight);
    if (body_)
        body_->setGeometry(kShellInset, kShellInset + kTitleBarHeight, inner,
                           std::max(0, height - 2 * kShellInset - kTitleBarHeight));
}
void Editor::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    fitShell();
    if (wave_)
        wave_->setGeometry(imageScroll_->viewport()->rect());
    if (emptyWell_)
        emptyWell_->setGeometry(imageScroll_->viewport()->rect());
    updateToolbar();
}
void Editor::setPreferences(const AppSettings &settings) {
    const bool recognitionChanged = preferences_.regionOcrEnabled != settings.regionOcrEnabled;
    preferences_ = settings;
    if (recognitionChanged) {
        cancelRegionRecognition();
        if (preferences_.regionOcrEnabled) scheduleRegionRecognition();
    }
    updateRegionOcrButton();
    if (zoom_) updateToolbar();
}
void Editor::updateToolbar() {
    const bool compact = width() < 1100;
    if (copyJsonTextOptions_) {
        copyJsonTextOptions_->setToolTip(tr("复制 JSON 内容选项"));
        copyJsonTextOptions_->setAccessibleName(tr("复制 JSON 内容选项"));
    }
    for (const auto &definition : toolbarActionDefinitions()) {
        auto button = outputButtons_.value(definition.id);
        if (!button) continue;
        const bool allowed = definition.id != "generateInstructions" || preferences_.aiAnalysisEnabled;
        button->setVisible(allowed && (preferences_.toolbarActions.contains(definition.id) ||
                           (definition.id == "copyJsonText" && preferences_.toolbarActions.contains("copyJson"))));
        button->setToolTip(definition.id == "copyJson"
            ? tr("直接复制文件（携带原图信息），适用于可以发送文件的 Agent。")
            : definition.id == "copyJsonText"
                ? (preferences_.copyJsonTextWithImage
                    ? tr("复制 JSON 文本（携带原图信息），适用于无法发送文件的 Agent。")
                    : tr("复制 JSON 文本（默认不携带原图信息），适用于无法发送文件的 Agent。"))
                : definition.label);
        button->setAccessibleName(definition.label);
        const bool labelled = definition.id == "copyJson" || definition.id == "copyJsonText" || definition.id == "generateInstructions" ||
                              definition.id == "exportJson" || (!compact && definition.id == "copyImage");
        button->setProperty("tool", !labelled);
        button->setProperty("primary", definition.id == "copyJson");
        button->setText(labelled ? definition.label : QString());
        button->style()->unpolish(button);
        button->style()->polish(button);
        button->setIcon(glyph(button->property("glyphName").toString(), definition.id == "copyJson" ? QColor(Qt::white) : QColor()));
        // Let the polished style account for the icon, spacing, padding and border.
        // A fixed allowance beyond the text width clips labels inside the padded content area.
        button->setFixedSize(labelled ? button->sizeHint().width() : 34, 34);
    }
    // Keep the permanent tools accessible when optional actions exceed the window width.
    if (dock_) {
        dock_->invalidate();
        const QStringList overflowOrder{"fit", "capture", "copyImage", "saveImage", "exportJson", "saveProject", "copyJsonText", "copyJson", "generateInstructions"};
        for (const auto &id : overflowOrder) {
            if (dock_->sizeHint().width() <= width()-2) break;
            if (auto button = outputButtons_.value(id); button && !button->isHidden()) {
                button->hide();
                dock_->invalidate();
            }
        }
    }
}
void Editor::setMode(Canvas::Mode mode) {
    finishNoteEdit();
    canvas_->setMode(mode);
    if (explosionActive_ && (mode == Canvas::Smart || mode == Canvas::Rectangle)) {
        setComponentEditing(true);
        layoutCanvas_->setDrawing(mode == Canvas::Rectangle);
    } else {
        setComponentEditing(false);
        canvas_->setLayoutPreview(doc_.layout.has_value());
        canvas_->setFocus();
    }
    updateLayoutControls();
    updateControls();
}
void Editor::updateControls() {
    const bool playingVideo = video_ && (videoPlayback_->playing() || videoPlayback_->positioning());
    const bool canAnnotate = hasDocument() || (videoPreview_ && !canvas_->imageSize().isEmpty());
    for (int i = 0; i < modes_.size(); i++)
        modes_[i]->setEnabled(!playingVideo && canAnnotate);
    if (auto global = findChild<QPushButton *>("addGlobalNote")) global->setEnabled(!playingVideo && canAnnotate);
    explosion_->setEnabled(!playingVideo && canAnnotate &&
                           (videoPreview_ || doc_.layout.has_value() || doc_.blocksDetected));
    for (int i = 0; i < modes_.size(); i++)
        modes_[i]->setChecked(i == (componentEditing_ ? (layoutCanvas_->drawingMode() ? Canvas::Rectangle : Canvas::Smart) : canvas_->mode()));
    const bool pending = history_.pendingChange(doc_);
    undo_->setEnabled(history_.canUndo() || pending);
    redo_->setEnabled(history_.canRedo() && !pending);
    notesToggle_->setChecked(!detailsStack_->isHidden());
    notesToggle_->setToolTip(detailsStack_->isHidden() ? tr("展开批注框") : tr("收起批注框"));
    for (auto it = outputButtons_.begin(); it != outputButtons_.end(); ++it)
        it.value()->setEnabled(it.key()=="capture" || hasDocument() || video_.has_value());
    if (copyJsonTextOptions_) copyJsonTextOptions_->setEnabled(hasDocument() || video_.has_value());
    hideAnnotations_->setEnabled(hasDocument());
}
QString Editor::coords(const Note &n) const {
    if (n.isGlobal) return tr("全局");
    if (n.movementSource) return tr("位置变化");
    return n.isPoint ? tr("点 (%1,%2)").arg(n.point.x()).arg(n.point.y())
                     : tr("框 (%1,%2)→(%3,%4)").arg(n.rect.x()).arg(n.rect.y())
                           .arg(n.rect.x() + n.rect.width()).arg(n.rect.y() + n.rect.height());
}
void Editor::renderNotes() {
    if (renderingNotes_) return;
    renderingNotes_ = true;
    const auto markers = doc_.layout ? movementMarkers(*doc_.layout, doc_.notes) : QVector<MovementMarker>{};
    QSet<QString> noteIds, orphanIds;
    QHash<int, QString> orphanKeys;
    for (const auto &note : doc_.notes) noteIds.insert(note.id);
    // Nested movements can share a top-left corner. Imported note IDs are
    // arbitrary, so a generated movement key must also avoid the real IDs.
    for (const auto &marker : markers) {
        if (marker.noteIndex >= 0) continue;
        auto key = "__mv_" + noteSourceKey(marker.source);
        while (noteIds.contains(key) || orphanIds.contains(key)) key.prepend('_');
        orphanKeys.insert(marker.number, key);
        orphanIds.insert(key);
    }
    // Retain cards across a focus-out or OCR refresh, but never reuse a
    // movement placeholder as a text editor when switching documents.
    for (auto it = noteCards_.begin(); it != noteCards_.end();) {
        const bool orphan = it.value() && it.value()->property("orphanMovement").toBool();
        if (!(orphan ? orphanIds : noteIds).contains(it.key())) {
            if (it.value()) {
                noteLayout_->removeWidget(it.value());
                // A frame switch can leave the old card queued for deletion for
                // one event turn. Do not let its answer buttons shadow the
                // visible card when callers look them up by object name.
                for (auto button : it.value()->findChildren<QPushButton *>())
                    if (button->objectName() == "keepAsChild" || button->objectName() == "keepAsStandalone")
                        button->setObjectName({});
                it.value()->hide(); it.value()->deleteLater();
            }
            noteEditors_.remove(it.key());
            it = noteCards_.erase(it);
        } else ++it;
    }
    const auto count = doc_.notes.size() + orphanKeys.size();
    emptyNotes_->setVisible(count == 0);
    noteCount_->setText(tr("批注 %1 条").arg(count));
    int number = 0;
    for (const auto &n : doc_.notes) {
        QWidget *card = noteCards_.value(n.id);
        if (!card) {
            auto frame = new QFrame(noteContainer_);
            card = frame;
            card->setObjectName("noteCard");
            card->setProperty("noteId", n.id);
            card->setFocusPolicy(Qt::ClickFocus);
            card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
            auto l = new QVBoxLayout(card);
            l->setContentsMargins(7, 5, 7, 5);
            l->setSpacing(3);
            auto row = new QHBoxLayout;
            row->setSpacing(4);
            auto badge = new QLabel(card);
            badge->setObjectName("noteBadge");
            badge->setAlignment(Qt::AlignCenter);
            badge->setFixedSize(22, 22);
            row->addWidget(badge);
            auto position = mutedLabel({}, card);
            position->setObjectName("noteCoordinates");
            position->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            row->addWidget(position, 1);
            auto edit = iconButton("edit", tr("编辑批注"), card), remove = iconButton("trash", tr("删除批注"), card);
            edit->setFixedSize(24, 24); remove->setFixedSize(24, 24);
            edit->setIconSize({16, 16}); remove->setIconSize({16, 16});
            row->addWidget(edit); row->addWidget(remove);
            l->addLayout(row);
            auto text = new InlineNoteEdit(card);
            text->setObjectName("noteText_" + n.id);
            text->setProperty("noteId", n.id);
            text->setAccessibleName(tr("批注内容"));
            text->setPlaceholderText(tr("写下你的想法…"));
            text->setTabChangesFocus(true);
            text->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            text->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            l->addWidget(text);
            // The question is only revealed on hover so an unresolved note stays
            // compact; ✅/❌ answer it. Until one is chosen the export is blocked.
            auto prompt = new QWidget(card);
            prompt->setObjectName("parentPrompt");
            prompt->setCursor(Qt::PointingHandCursor);
            auto promptLayout = new QHBoxLayout(prompt);
            promptLayout->setContentsMargins(0, 2, 0, 0); promptLayout->setSpacing(4);
            auto question = mutedLabel(tr("归属待确认"), prompt);
            question->setObjectName("parentPromptText");
            question->setWordWrap(true);
            promptLayout->addWidget(question, 1);
            auto keepChild = new QPushButton(QStringLiteral("✅"), prompt);
            keepChild->setObjectName("keepAsChild");
            keepChild->setAccessibleName(tr("是，作为子批注"));
            auto keepAlone = new QPushButton(QStringLiteral("❌"), prompt);
            keepAlone->setObjectName("keepAsStandalone");
            keepAlone->setAccessibleName(tr("否，独立对象"));
            for (auto button : {keepChild, keepAlone}) {
                button->setFixedSize(24, 20);
                button->setCursor(Qt::PointingHandCursor);
                promptLayout->addWidget(button);
            }
            prompt->installEventFilter(this);
            l->addWidget(prompt);
            connect(keepChild, &QPushButton::clicked, this, [this, id = n.id] {
                finishNoteEdit();
                std::optional<Note> parent;
                for (const auto &note : doc_.notes) if (note.id == id && note.parent)
                    parent = missingMovementNote(note.parent->source);
                if (doc_.notes.size() + (parent ? 1 : 0) > MaxNotes) {
                    showError(tr("最多支持 1000 条批注")); return;
                }
                remember();
                if (parent) doc_.notes.append(*parent);
                for (auto &note : doc_.notes) if (note.id == id) {
                    if (note.parent) note.parent->state = ParentState::Child;
                    break;
                }
                doc_.dirty = true; changed();
            });
            connect(keepAlone, &QPushButton::clicked, this, [this, id = n.id] {
                finishNoteEdit(); remember();
                for (auto &note : doc_.notes) if (note.id == id) {
                    note.parent.reset();
                    break;
                }
                doc_.dirty = true; changed();
            });
            auto recognition = new QWidget(card);
            recognition->setObjectName("recognizedTextSection");
            auto recognitionLayout = new QVBoxLayout(recognition);
            recognitionLayout->setContentsMargins(0, 4, 0, 0); recognitionLayout->setSpacing(2);
            auto recognitionRow = new QHBoxLayout;
            auto recognitionLabel = mutedLabel(tr("区域文字"), recognition);
            recognitionLabel->setObjectName("recognizedTextLabel"); recognitionRow->addWidget(recognitionLabel, 1);
            auto clearRecognition = iconButton("trash", tr("删除识别文字"), recognition);
            clearRecognition->setObjectName("clearRecognizedText"); clearRecognition->setFixedSize(24, 24);
            recognitionRow->addWidget(clearRecognition); recognitionLayout->addLayout(recognitionRow);
            auto recognized = new InlineNoteEdit(recognition);
            recognized->setObjectName("recognizedText_" + n.id); recognized->setProperty("noteId", n.id);
            recognized->setAccessibleName(tr("识别的区域文字")); recognized->setTabChangesFocus(true);
            recognized->setExpanded(false); recognitionLayout->addWidget(recognized);
            l->addWidget(recognition);
            recognized->started = [this, id=n.id] { beginNoteEdit(id); };
            recognized->finished = [this, id=n.id] {
                QTimer::singleShot(0, this, [this, id, generation = generation_] {
                    if (generation == generation_ && history_.editingId() == id) finishNoteEdit();
                });
            };
            recognized->cancelled = [this] { cancelNoteEdit(); };
            connect(recognized, &QPlainTextEdit::textChanged, this, [this,recognized,id=n.id] {
                recognized->fitContent();
                if (renderingNotes_) return;
                const auto value = limitedText(recognized->toPlainText(), 500);
                beginNoteEdit(id);
                if (recognized->toPlainText() != value) { QSignalBlocker blocker(recognized); recognized->setPlainText(value); }
                for (auto &note : doc_.notes) if (note.id == id) {
                    const auto *before = history_.originalNote();
                    if (before && value == before->recognizedText.value("text").toString()) {
                        history_.restoreRecognition(doc_, *before);
                    } else if (value.trimmed().isEmpty()) {
                        updateRecognizedText(id, {{"text", ""}, {"edited", true}});
                    } else {
                        // Deleting all characters installs a cleared marker. If the
                        // user then types a replacement, recover the original engine.
                        auto metadata = note.recognizedText;
                        if (!metadata.contains("engine")) {
                            if (before) metadata = before->recognizedText;
                            if (!metadata.contains("engine")) metadata["engine"] = "manual";
                        }
                        metadata["text"] = value;
                        metadata["edited"] = true;
                        metadata.remove("confidence");
                        updateRecognizedText(id, metadata);
                    }
                    break;
                }
                doc_.dirty = true;
                emit projectEdited();
                updateControls();
            });
            connect(clearRecognition, &QPushButton::clicked, this, [this,id=n.id] {
                finishNoteEdit(); remember();
                updateRecognizedText(id, {{"text", ""}, {"edited", true}});
                changed();
            });
            auto fold = new QPushButton(card);
            fold->setObjectName("foldNote");
            fold->setProperty("noteId", n.id);
            fold->setCursor(Qt::PointingHandCursor);
            fold->setFocusPolicy(Qt::NoFocus);
            fold->hide();
            l->addWidget(fold, 0, Qt::AlignRight);
            text->presentationChanged = [text, fold] {
                fold->setVisible(text->needsCollapse());
                fold->setText(text->isExpanded() ? tr("收起") : tr("展开"));
                fold->setAccessibleName(text->isExpanded() ? tr("收起批注全文") : tr("展开批注全文"));
            };
            connect(fold, &QPushButton::clicked, this, [this,text,id=n.id] {
                finishNoteEdit();
                if (text->hasFocus()) text->clearFocus();
                text->setExpanded(!text->isExpanded());
                if (text->isExpanded()) revealNote(id);
            });
            text->setExpanded(n.id == history_.editingId());
            noteCards_.insert(n.id, card); noteEditors_.insert(n.id, text);
            text->started = [this, id=n.id] { beginNoteEdit(id); };
            text->finished = recognized->finished;
            text->cancelled = [this] { cancelNoteEdit(); };
            connect(text, &QPlainTextEdit::textChanged, this, [this,text,id=n.id] {
                text->fitContent();
                if (renderingNotes_) return;
                // Selecting the note synchronously redraws unfocused editors
                // from the model. Keep the incoming edit across that redraw.
                const auto value = limitedText(text->toPlainText(), 10000);
                beginNoteEdit(id);
                if (text->toPlainText() != value) { QSignalBlocker blocker(text); text->setPlainText(value); }
                for (auto &note : doc_.notes) if (note.id == id) {
                    note.comment = value;
                    break;
                }
                doc_.dirty = true;
                emit projectEdited();
                canvas_->refresh();
                if (layoutCanvas_) layoutCanvas_->setAnnotations(doc_.notes, doc_.embeddedImages);
                revealNote(id);
                updateControls();
            });
            connect(text, &QPlainTextEdit::cursorPositionChanged, this, [this,text,id=n.id] {
                if (!renderingNotes_ && text->hasFocus() && history_.editingId() == id) revealNote(id);
            });
            connect(edit, &QPushButton::clicked, this, [this,id=n.id] { focusNote(id); });
            connect(remove, &QPushButton::clicked, this, [this,id=n.id] {
                deleteNote(id);
            });
        }
        if (n.movementSource) {
            card->installEventFilter(this);
            card->setProperty("movementSource", *n.movementSource);
            card->setProperty("movementDestination", QRectF(n.rect));
            card->setCursor(Qt::PointingHandCursor);
            for (auto label : card->findChildren<QLabel *>()) label->installEventFilter(this);
        } else {
            card->setProperty("movementSource", QVariant());
            card->setProperty("movementDestination", QVariant());
            card->setCursor(Qt::ArrowCursor);
        }
        card->setProperty("selected", canvas_->selected().contains(n.id));
        card->setProperty("unresolvedParent", n.parent && n.parent->state == ParentState::Unknown);
        card->setProperty("childNote", n.parent && n.parent->state == ParentState::Child);
        if (auto prompt = card->findChild<QWidget *>("parentPrompt"))
            prompt->setVisible(n.parent && n.parent->state == ParentState::Unknown);
        card->style()->unpolish(card); card->style()->polish(card);
        card->findChild<QLabel *>("noteBadge")->setText(QString::number(++number));
        auto position = card->findChild<QLabel *>("noteCoordinates");
        const QString coordinates = coords(n);
        position->setText(n.parent && n.parent->state == ParentState::Child
                              ? tr("属于上级 · %1").arg(coordinates) : coordinates);
        position->setToolTip(coordinates);
        auto text = static_cast<InlineNoteEdit *>(noteEditors_.value(n.id).data());
        if ((!text->hasFocus() || history_.editingId() != n.id) && text->toPlainText()!=n.comment) { QSignalBlocker blocker(text); text->setPlainText(n.comment); }
        text->setAccessibleName(tr("批注 %1 内容").arg(number));
        text->fitContent();
        auto recognition = card->findChild<QWidget *>("recognizedTextSection");
        auto recognized = static_cast<InlineNoteEdit *>(recognition->findChild<QPlainTextEdit *>("recognizedText_" + n.id));
        const auto recognizedText = n.recognizedText["text"].toString();
        if ((!recognized->hasFocus() || history_.editingId() != n.id) && recognized->toPlainText() != recognizedText) { QSignalBlocker blocker(recognized); recognized->setPlainText(recognizedText); }
        recognized->fitContent();
        recognition->setVisible(!recognizedText.isEmpty());
        noteLayout_->insertWidget(number-1,card,0,Qt::AlignTop);
    }
    // Display movements without text annotations as orphan cards.
    if (doc_.layout) {
        for (const auto &marker : markers) {
            if (marker.noteIndex >= 0)
                continue; // already shown as a note card
            const QString key = orphanKeys.value(marker.number);
            QWidget *card = noteCards_.value(key);
            if (!card) {
                auto frame = new QFrame(noteContainer_);
                card = frame;
                card->setObjectName("noteCard");
                card->setProperty("noteId", key);
                card->setProperty("orphanMovement", true);
                card->setFocusPolicy(Qt::ClickFocus);
                card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
                auto l = new QVBoxLayout(card);
                l->setContentsMargins(7, 5, 7, 5);
                l->setSpacing(3);
                auto row = new QHBoxLayout;
                row->setSpacing(4);
                auto badge = new QLabel(card);
                badge->setObjectName("noteBadge");
                badge->setAlignment(Qt::AlignCenter);
                badge->setFixedSize(22, 22);
                row->addWidget(badge);
                auto position = mutedLabel({}, card);
                position->setObjectName("noteCoordinates");
                position->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                row->addWidget(position, 1);
                auto remove = iconButton("trash", tr("删除批注"), card);
                remove->setFixedSize(24, 24); row->addWidget(remove);
                connect(remove, &QPushButton::clicked, this, [this,card,key] {
                    deleteNote(key, card->property("movementSource").toRectF());
                });
                l->addLayout(row);
                auto text = mutedLabel(tr("点击此处为这次移动添加文字…"), card);
                text->setWordWrap(true);
                l->addWidget(text);
                card->setCursor(Qt::PointingHandCursor);
                card->installEventFilter(this);
                for (auto label : card->findChildren<QLabel *>())
                    label->installEventFilter(this);
                noteCards_.insert(key, card);
            }
            card->setProperty("movementSource", marker.source);
            card->setProperty("movementDestination", marker.destination);
            card->setProperty("selected", false);
            card->style()->unpolish(card); card->style()->polish(card);
            card->findChild<QLabel *>("noteBadge")->setText(QString::number(marker.number));
            auto position = card->findChild<QLabel *>("noteCoordinates");
            const QString coords = tr("移动 (%1,%2) → (%3,%4)")
                                       .arg(int(marker.source.x())).arg(int(marker.source.y()))
                                       .arg(int(marker.destination.x())).arg(int(marker.destination.y()));
            position->setText(coords); position->setToolTip(coords);
            noteLayout_->insertWidget(marker.number - 1, card, 0, Qt::AlignTop);
        }
    }
    renderingNotes_ = false;
}
void Editor::beginNoteEdit(const QString &id) {
    if (history_.editingId() == id) return;
    finishNoteEdit();
    collapseOtherNotes(id);
    history_.begin(doc_, id);
    canvas_->select(id);
}
void Editor::finishNoteEdit() {
    if (!history_.editing()) return;
    history_.commit(doc_);
    changed(false);
}
void Editor::cancelNoteEdit() {
    if (!history_.editing()) return;
    history_.cancel(doc_);
    canvas_->select({});
    changed(false);
}
void Editor::collapseOtherNotes(const QString &id) {
    for (auto it=noteEditors_.begin();it!=noteEditors_.end();++it) {
        if (it.key()==id || !it.value()) continue;
        auto text=static_cast<InlineNoteEdit *>(it.value().data());
        text->clearFocus();
        text->setExpanded(false);
    }
}
void Editor::revealNote(const QString &id) {
    QTimer::singleShot(0, this, [this, id, generation = generation_] {
        if (generation != generation_) return;
        auto text=noteEditors_.value(id);
        if (!text || text->isHidden() || !noteCards_.value(id) || (history_.editing() && history_.editingId()!=id)) return;
        noteLayout_->activate();
        // The range update follows the new card/expanded editor geometry in Qt's layout queue.
        QTimer::singleShot(0, this, [this, id, generation] {
            if (generation != generation_) return;
            auto text=noteEditors_.value(id);
            if (!text || !noteCards_.value(id) || (history_.editing() && history_.editingId()!=id)) return;
            const QPoint position=text->mapTo(noteContainer_,text->hasFocus() ? text->cursorRect().center() : QPoint(0,0));
            notesScroll_->ensureVisible(position.x(),position.y(),8,38);
        });
    });
}
void Editor::focusNote(const QString &id) {
    beginNoteEdit(id);
    collapseOtherNotes(id);
    detailsStack_->show();
    canvas_->select(id);
    renderNotes();
    if (auto text=noteEditors_.value(id)) {
        static_cast<InlineNoteEdit *>(text.data())->setExpanded(true);
        noteCards_.value(id)->show();
        text->setFocus(Qt::OtherFocusReason);
        revealNote(id);
    }
    // Newly inserted cards may not be focusable until their first layout pass.
    QTimer::singleShot(0, this, [this, id, generation = generation_] {
        if (generation != generation_ || history_.editingId() != id) return;
        if (auto text=noteEditors_.value(id)) { text->setFocus(Qt::OtherFocusReason); revealNote(id); }
    });
    updateControls();
}
void Editor::editNote(Note note, bool fresh, QPoint) {
    finishNoteEdit();
    if (fresh) {
        // A movement note describes the component itself, so it can never become
        // a child of that same component.
        if (!note.isGlobal && !note.isPoint && !note.movementSource && !note.parent)
            note.parent = classifyParent(note.rect, doc_.layout);
        const auto parent = note.parent && note.parent->state == ParentState::Child
            ? missingMovementNote(note.parent->source) : std::optional<Note>{};
        if (doc_.notes.size() + 1 + (parent ? 1 : 0) > MaxNotes) {
            showError(tr("最多支持 1000 条批注")); return;
        }
        history_.begin(doc_, note.id, true);
        if (parent) doc_.notes.append(*parent);
        doc_.notes.append(note);
        normalizeNoteParents(doc_);
        scheduleRegionRecognition();
    }
    focusNote(note.id);
}
std::optional<Note> Editor::missingMovementNote(const QRectF &source) const {
    for (const auto &note : doc_.notes)
        if (note.movementSource && noteSourceKey(*note.movementSource) == noteSourceKey(source)) return {};
    if (!doc_.layout) return {};
    for (const auto &movement : layoutMovements(*doc_.layout)) {
        if (noteSourceKey(movement.source) != noteSourceKey(source)) continue;
        Note parent;
        parent.isPoint = false;
        parent.movementSource = movement.source;
        parent.rect = movement.destination.toAlignedRect();
        return parent;
    }
    return {};
}
void Editor::updateRecognizedText(const QString &id, const QJsonObject &text) {
    std::optional<QRectF> source;
    for (const auto &note : doc_.notes) if (note.id == id) { source = note.movementSource; break; }
    for (auto &note : doc_.notes)
        if (note.id == id || (source && note.movementSource == source)) note.recognizedText = text;
}
QByteArray Editor::recognitionKey(const Note &note) const {
    QJsonObject value{{"global", note.isGlobal}, {"point", note.isPoint},
                      {"x", note.point.x()}, {"y", note.point.y()}, {"rect", rectJson(note.rect)}};
    if (note.movementSource) {
        const auto r = *note.movementSource;
        value = {{"sourceX", r.x()}, {"sourceY", r.y()}, {"sourceW", r.width()}, {"sourceH", r.height()}};
    }
    return QJsonDocument(value).toJson(QJsonDocument::Compact);
}
void Editor::cancelRegionRecognition() {
    ++recognitionGeneration_;
    recognitionScheduled_ = false;
    recognizedRegions_.clear();
    if (regionOcr_) regionOcr_->cancel();
}
void Editor::setRegionOcrEnabled(bool enabled) {
    if (preferences_.regionOcrEnabled == enabled) return;
    preferences_.regionOcrEnabled = enabled;
    cancelRegionRecognition();
    updateRegionOcrButton();
    if (enabled) scheduleRegionRecognition();
    emit regionOcrPreferenceChanged(enabled);
}
void Editor::updateRegionOcrButton() {
    if (!regionOcrToggle_) return;
    const QSignalBlocker blocker(regionOcrToggle_);
    regionOcrToggle_->setChecked(preferences_.regionOcrEnabled);
    const auto label = preferences_.regionOcrEnabled ? tr("关闭区域文字识别（OCR）") : tr("开启区域文字识别（OCR）");
    regionOcrToggle_->setToolTip(label);
    regionOcrToggle_->setAccessibleName(label);
}
void Editor::scheduleRegionRecognition() {
    if (!preferences_.regionOcrEnabled || recognitionScheduled_ || !hasDocument()) return;
    recognitionScheduled_ = true;
    const int generation = recognitionGeneration_;
    QTimer::singleShot(200, this, [this, generation] {
        if (generation != recognitionGeneration_) return;
        recognitionScheduled_ = false;
        recognizeNextRegion();
    });
}
void Editor::recognizeNextRegion() {
    if (!preferences_.regionOcrEnabled || !hasDocument() || (regionOcr_ && regionOcr_->busy())) return;
    for (auto &note : doc_.notes) {
        // OCR belongs to the selected screenshot content. Rearranging that
        // content must preserve both saved text and an in-flight first result.
        if (note.isGlobal || !note.recognizedText.isEmpty() || recognizedRegions_.contains(note.id)) continue;
        const auto key = recognitionKey(note);
        recognizedRegions_.insert(note.id, key);
        QImage picture;
        try { picture = noteRecognitionImage(doc_, note); }
        catch (const std::exception &) { continue; }
        if (picture.isNull()) continue;
        if (!regionOcr_) { regionOcr_ = new OcrEngine(this); regionOcr_->setObjectName("regionTextRecognizer"); }
        const QString id = note.id, documentId = doc_.id;
        const int generation = recognitionGeneration_;
        QPointer<Editor> self(this);
        regionOcr_->recognize(picture, preferences_.ocrLanguage,
            [self, generation, documentId, id, key](OcrResult result) {
                if (!self || !self->preferences_.regionOcrEnabled || generation != self->recognitionGeneration_ || documentId != self->doc_.id) return;
                for (auto &current : self->doc_.notes) {
                    if (current.id != id || !current.recognizedText.isEmpty() ||
                        !self->recognizedRegions_.contains(id) || self->recognizedRegions_.value(id) != key) continue;
                    const auto text = limitedText(result.text().trimmed(), 500);
                    if (result.ok && !text.isEmpty()) {
#ifdef Q_OS_WIN
                        const QString engine = "windows-ocr";
#elif defined(Q_OS_APPLE)
                        const QString engine = "apple-vision";
#else
                        const QString engine = "tesseract";
#endif
                        current.recognizedText = {{"text", text}, {"engine", engine}};
                        if (!result.engineLanguage.isEmpty()) current.recognizedText.insert("language", result.engineLanguage.left(100));
                        self->updateRecognizedText(id, current.recognizedText);
                        self->history_.keepRecognition(current);
                        self->changed();
                    }
                    break;
                }
                self->scheduleRegionRecognition();
            });
        renderNotes();
        return;
    }
}
void Editor::addGlobalNote() {
    if (!ensureVideoAnnotationFrame()) return;
    Note note; note.isGlobal=true;
    editNote(note,true,{});
}
void Editor::editMovement(QRectF source, QRectF destination) {
    for (const auto &note : doc_.notes) if (note.movementSource && *note.movementSource==source) { focusNote(note.id); return; }
    Note note; note.isPoint=false; note.rect=destination.toAlignedRect(); note.movementSource=source;
    editNote(note,true,{});
}
void Editor::addManualRegion(QRect area) {
    finishNoteEdit();
    try {
        area = area.intersected(doc_.image.rect());
        if (area.isEmpty()) return;
        const auto before = doc_.layout ? *doc_.layout : createLayout(doc_.image.size(), doc_.candidates);
        auto after = before;
        if (addLayoutRegion(after, area).isEmpty()) return;
        // Do not consume redo on a failed cut. As in the component editor,
        // a reusable outline alone has no feedback to save.
        history_.rememberLayout(before);
        history_.remember(doc_);
        doc_.layout = std::move(after);
        if (layoutCanvas_) layoutCanvas_->setState(*doc_.layout);
        canvas_->setLayoutPreview(true);
        changed(false);
        Note note; note.isPoint=false; note.rect=area;
        editNote(note,true,{});
    } catch(const std::exception &error) { showError(QString::fromUtf8(error.what())); }
}
void Editor::toggleAnnotations() {
    annotationsVisible_ = !annotationsVisible_;
    updateAnnotationVisibility();
}
void Editor::updateAnnotationVisibility() {
    hideAnnotations_->setChecked(!annotationsVisible_);
    hideAnnotations_->setToolTip(annotationsVisible_ ? tr("隐藏画面批注") : tr("显示画面批注"));
    hideAnnotations_->setAccessibleName(hideAnnotations_->toolTip());
    hideAnnotations_->setProperty("glyphName", annotationsVisible_ ? "eye" : "eye-off");
    hideAnnotations_->setIcon(glyph(annotationsVisible_ ? "eye" : "eye-off"));
    canvas_->setAnnotationsVisible(annotationsVisible_);
    if (layoutCanvas_) layoutCanvas_->setAnnotationsVisible(annotationsVisible_);
}
bool Editor::eventFilter(QObject *object, QEvent *event) {
    if (auto owner = qobject_cast<QWidget *>(object); owner && owner->window() != this)
        return QWidget::eventFilter(object, event);
    // An unresolved note shows a compact "归属待确认" chip that turns into the
    // actual question while the pointer is over it.
    if ((event->type() == QEvent::Enter || event->type() == QEvent::Leave) &&
        object->objectName() == "parentPrompt") {
        if (auto text = object->findChild<QLabel *>("parentPromptText"))
            text->setText(event->type() == QEvent::Enter
                              ? tr("这个框是指大爆炸移动后的内容吗？")
                              : tr("归属待确认"));
    }
    if (object == canvas_ && (event->type() == QEvent::Move || event->type() == QEvent::Resize))
        syncVideoGeometry();
    if (object == layoutCanvas_ && (event->type() == QEvent::Move || event->type() == QEvent::Resize))
        updateLayoutDismissButton();
    if (object == canvas_ && videoPreview_ && event->type() == QEvent::MouseButtonPress) {
        const auto mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && mouse->buttons() == Qt::LeftButton &&
            !(mouse->modifiers() & Qt::AltModifier) &&
            canvas_->mode() != Canvas::Adjust && !ensureVideoAnnotationFrame()) return true;
    }
    if (object == canvas_ && video_ && (videoPlayback_->playing() || videoPlayback_->positioning()) &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease ||
         event->type() == QEvent::MouseButtonDblClick) &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
        return true;
    if (video_ && event->type() == QEvent::KeyPress) {
        auto owner = qobject_cast<QWidget *>(object);
        const auto key = static_cast<QKeyEvent *>(event);
        if (owner && owner->window() == this && key->key() == Qt::Key_Space &&
            key->modifiers() == Qt::NoModifier && !qobject_cast<QPlainTextEdit *>(owner) &&
            !qobject_cast<QTextEdit *>(owner) && !qobject_cast<QLineEdit *>(owner)) {
            if (!key->isAutoRepeat()) { finishNoteEdit(); videoPlayback_->toggle(); }
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonPress &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        auto card = qobject_cast<QWidget *>(object);
        while (card && card->objectName() != "noteCard") {
            // Let buttons and text editors receive their own mouse events.
            // The card shortcut must not consume a delete press or text selection.
            if (qobject_cast<QAbstractButton *>(card) || qobject_cast<QPlainTextEdit *>(card)) {
                card = nullptr;
                break;
            }
            card = card->parentWidget();
        }
        if (card && card->property("movementSource").isValid()) {
            // The card can be removed, moved or replaced while the click is queued.
            const auto id = card->property("noteId").toString();
            QTimer::singleShot(0, this, [this, id, generation = generation_] {
                if (generation != generation_) return;
                const auto current = noteCards_.value(id);
                if (!current || !current->property("movementSource").isValid()) return;
                if (!current->property("orphanMovement").toBool()) {
                    focusNote(id);
                    return;
                }
                editMovement(current->property("movementSource").toRectF(),
                             current->property("movementDestination").toRectF());
            });
            return true;
        }
    }
    if (object == imageScroll_->viewport()) {
        // The viewport settles at its real size after the window does, so the layers
        // pinned to it are synced here rather than only in resizeEvent, where the
        // viewport rect can still be the old one — the empty-window hint once kept
        // its construction-time size and its button showed as a sliver in the corner.
        if (event->type() == QEvent::Resize) {
            const QSize area = static_cast<QResizeEvent *>(event)->size();
            // Opening a note, the page strip or the Agent banner can change the
            // viewport without a window resize. Keep manual pan and zoom untouched.
            if (fitted_) fit();
            if (wave_)
                wave_->resize(area);
            if (emptyWell_)
                emptyWell_->resize(area);
            if (componentEditing_)
                updateLayoutDismissButton();
        }
        if (event->type() == QEvent::MouseButtonPress) {
            const auto mouse = static_cast<QMouseEvent *>(event);
            if (!canvas_->imageSize().isEmpty() && mouse->button() == Qt::MiddleButton &&
                mouse->buttons() == Qt::MiddleButton) {
                viewportPanning_ = true;
                viewportPanPosition_ = mouse->globalPosition().toPoint();
                imageScroll_->viewport()->setCursor(Qt::ClosedHandCursor);
                event->accept();
                return true;
            }
            if (viewportPanning_) return true;
        } else if (event->type() == QEvent::MouseMove && viewportPanning_) {
            const auto mouse = static_cast<QMouseEvent *>(event);
            if (!(mouse->buttons() & Qt::MiddleButton)) {
                stopViewportPan();
                return false;
            }
            const auto position = mouse->globalPosition().toPoint();
            panImage(position - viewportPanPosition_);
            viewportPanPosition_ = position;
            event->accept();
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease && viewportPanning_) {
            if (static_cast<QMouseEvent *>(event)->button() == Qt::MiddleButton)
                stopViewportPan();
            event->accept();
            return true;
        } else if (event->type() == QEvent::Hide || event->type() == QEvent::FocusOut ||
                   event->type() == QEvent::UngrabMouse) {
            stopViewportPan();
        }
        if (viewportPanning_ && event->type() == QEvent::Wheel) return true;
    }
    // The empty-window hint covers the whole viewport, so a picture aimed at the
    // middle of the window lands on it instead of on the window. It does not know how
    // to open a picture, so the drop is handed straight back to the window.
    if (object == emptyWell_) {
        if (event->type() == QEvent::DragEnter) {
            dragEnterEvent(static_cast<QDragEnterEvent *>(event));
            return true;
        }
        if (event->type() == QEvent::DragMove) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::Drop) {
            dropEvent(static_cast<QDropEvent *>(event));
            return true;
        }
    }
    if (object==imageScroll_->viewport() && event->type()==QEvent::Wheel && !canvas_->imageSize().isEmpty()) {
        const auto wheel=static_cast<QWheelEvent *>(event);
        QWidget *active=imageScroll_->widget();
        const auto point=active->mapFrom(imageScroll_->viewport(),wheel->position().toPoint());
        if (!active->rect().contains(point)) {
            const double factor = wheelZoomFactor(*wheel);
            if (factor != 1.0) zoomAt(canvas_->zoom() * factor, wheel->position());
            wheel->accept(); return true;
        }
    }
    return QWidget::eventFilter(object,event);
}
void Editor::toast(const QString &message) {
    hint_->setText(message);
    QToolTip::showText(mapToGlobal(QPoint(width()/2,height()-65)),message,this,{},2000);
}
QPushButton *Editor::makeCopyJsonTextOptions(QPushButton *parent, const QString &name) {
    // Reserve the trailing edge of the copy button for its options. The child
    // follows the button's visibility and never takes a separate toolbar slot.
    parent->setStyleSheet("QPushButton#copyJsonText { padding-right:32px; }");
    auto button = textButton({}, false, parent);
    button->setIcon(QIcon(glyph("more", QColor("#80848e")).pixmap(36, 36)
                              .transformed(QTransform().rotate(90))));
    button->setIconSize(QSize(18, 18));
    button->setObjectName(name);
    button->setFixedSize(24, 28);
    button->setProperty("tool", true);
    styleControl(button, QStringLiteral("padding:0; min-width:0; min-height:0; border:0;"));
    auto row = new QHBoxLayout(parent);
    row->setContentsMargins(0, 0, 3, 0);
    row->setSpacing(0);
    row->addStretch();
    row->addWidget(button);
    button->setToolTip(tr("复制 JSON 内容选项"));
    button->setAccessibleName(tr("复制 JSON 内容选项"));
    auto menu = new QMenu(button);
    menu->setObjectName(name + "Menu");
    auto group = new QActionGroup(menu);
    auto withoutImage = menu->addAction(tr("不携带原图信息"));
    auto withImage = menu->addAction(tr("携带原图信息（嵌入 JSON）"));
    withoutImage->setObjectName("copyJsonTextWithoutImage");
    withImage->setObjectName("copyJsonTextWithImage");
    for (auto action : {withoutImage, withImage}) {
        action->setCheckable(true);
        group->addAction(action);
    }
    auto update = [this, withoutImage, withImage] {
        withoutImage->setText(tr("不携带原图信息"));
        withImage->setText(tr("携带原图信息（嵌入 JSON）"));
        withoutImage->setChecked(!preferences_.copyJsonTextWithImage);
        withImage->setChecked(preferences_.copyJsonTextWithImage);
    };
    update();
    connect(menu, &QMenu::aboutToShow, menu, update);
    connect(withoutImage, &QAction::triggered, this, [this] { setCopyJsonTextWithImage(false); });
    connect(withImage, &QAction::triggered, this, [this] { setCopyJsonTextWithImage(true); });
    connect(button, &QPushButton::clicked, menu, [button, menu] {
        menu->popup(button->mapToGlobal(QPoint(0, -menu->sizeHint().height())));
    });
    return button;
}
void Editor::setCopyJsonTextWithImage(bool enabled) {
    if (preferences_.copyJsonTextWithImage == enabled) return;
    preferences_.copyJsonTextWithImage = enabled;
    emit exportPreferencesChanged(preferences_.imageExportMode, enabled);
    updateToolbar();
}
QString Editor::copyFeedbackText() {
    const bool embed = preferences_.copyJsonTextWithImage;
    QApplication::clipboard()->setText(QString::fromUtf8(agentFeedback(embed)));
    return embed ? tr("JSON 文本已复制（包含原图编码）") : tr("JSON 文本已复制（不含原图编码）");
}
QString Editor::copyFeedbackFiles(const FeedbackBundle &bundle) {
    const auto urls = writeClipboardFeedback(bundle, preferences_.feedbackDir);
    auto mime = new QMimeData;
    mime->setUrls(urls);
    QApplication::clipboard()->setMimeData(mime);
    return tr("JSON 与配套图片文件已复制");
}
void Editor::copyJsonText() {
    if (!hasDocument() && !video_) return;
    try {
        toast(copyFeedbackText());
    } catch (const std::exception &error) { showError(QString::fromUtf8(error.what())); }
}
void Editor::showJsonHelp() {
    QMessageBox help(this);
    help.setObjectName("jsonHelpDialog");
    help.setWindowTitle(tr("无法使用 JSON？"));
    help.setTextFormat(Qt::RichText);
    help.setText(tr(
        "<h3>1. 发送 JSON 文本被截断，又无法发送 JSON 文件？</h3>"
        "<p>在“复制 JSON 内容”按钮内的选项中选择“不携带原图信息”，再复制 JSON 内容，并向 Agent 一起上传原图。</p>"
        "<h3>2. 都不支持上传，只支持对话怎么办？</h3>"
        "<p>可以尝试发送不包含原图信息的 JSON 文本。但由于没有附带原图，暂时无法确认效果。</p>"
        "<h3>3. AI 没认出来原图信息怎么办？</h3>"
        "<p>可以在提示词中加一句：“参考 JSON 文件中的图片信息……”；如果仍失败，建议使用第一种方式。</p>"
        "<h3>4. 粘贴文件时只有 JSON，没有图片？</h3>"
        "<p>部分客户端只接收文件列表中的一个附件。先粘贴“复制 JSON 内容”，再用“复制带批注图片”（Ctrl+C）单独粘贴 PNG 图片。按钮若未显示，可从底部“更多”菜单进入。组图和视频按需逐页或逐帧复制，也可保存图片后拖入客户端。</p>"));
    help.setStandardButtons(QMessageBox::Ok);
    help.exec();
}
void Editor::copyJson() {
    if (!hasDocument() && !video_) return;
    try {
        FeedbackExportOptions options;
        options.mode = preferences_.imageExportMode == ImageExportMode::Embedded ? ImageExportMode::Embedded : ImageExportMode::File;
        toast(copyFeedbackFiles(agentFeedbackBundle(options)));
    } catch (const std::exception &error) { showError(QString::fromUtf8(error.what())); }
}
void Editor::changed(bool contentChanged) {
    normalizeNoteParents(doc_);
    if (contentChanged) {
        doc_.dirty = true;
        emit projectEdited();
    }
    if (video_) commitVideoFrame();
    if (imageSet_) { commitSetPage(); updateSetPages(); }
    canvas_->refresh();
    if (layoutCanvas_)
        layoutCanvas_->setAnnotations(doc_.notes, doc_.embeddedImages);
    renderNotes();
    updateControls();
    scheduleRegionRecognition();
}
void Editor::remember() {
    finishNoteEdit();
    history_.remember(doc_);
}
void Editor::restore(EditorHistory::Snapshot snapshot) {
    const bool layoutChanged = doc_.layout != snapshot.layout;
    const bool contentChanged = doc_.dirty || doc_.notes != snapshot.notes ||
                                !std::equal(doc_.embeddedImages.cbegin(), doc_.embeddedImages.cend(),
                                            snapshot.embeddedImages.cbegin(), snapshot.embeddedImages.cend(),
                                            [](const EmbeddedImage &a, const EmbeddedImage &b) {
                                                return a.id == b.id && a.rect == b.rect;
                                            }) ||
                                (doc_.layout ? exportLayoutChanges(*doc_.layout) : QJsonArray()) !=
                                    (snapshot.layout ? exportLayoutChanges(*snapshot.layout) : QJsonArray());
    // A drag invalidates the old OCR request. Undoing the drag must likewise
    // reject a late result for the moved region, but layout remaps keep pixels.
    if (!layoutChanged) {
        for (const auto &note : snapshot.notes) {
            const auto it = recognizedRegions_.find(note.id);
            if (it != recognizedRegions_.end() && it.value() != recognitionKey(note))
                recognizedRegions_.erase(it);
        }
    }
    doc_.notes = std::move(snapshot.notes);
    doc_.layout = std::move(snapshot.layout);
    doc_.embeddedImages = std::move(snapshot.embeddedImages);
    if (layoutCanvas_ && doc_.layout)
        layoutCanvas_->setState(*doc_.layout);
    if (layoutChanged)
        canvas_->setLayoutPreview(doc_.layout.has_value());
    canvas_->select({});
    changed(contentChanged);
    updateLayoutControls();
}
void Editor::undo() {
    finishNoteEdit();
    if (auto snapshot = history_.undo(doc_)) restore(std::move(*snapshot));
}
void Editor::redo() {
    finishNoteEdit();
    if (auto snapshot = history_.redo(doc_)) restore(std::move(*snapshot));
}
void Editor::updateLayoutDismissButton() {
    if (!componentEditing_ || layoutCanvas_->selected().size() != 1) {
        dismissLayout_->hide();
        return;
    }
    // Anchor in the viewport so the button can sit in the margin of a small
    // image and stays reachable when the image has been panned or zoomed.
    const auto viewport = imageScroll_->viewport();
    const auto bounds = layoutCanvas_->selectionBounds();
    const auto zoom = layoutCanvas_->zoom();
    const QRectF box(bounds.topLeft() * zoom + layoutCanvas_->pos(), bounds.size() * zoom);
    const auto visible = box.intersected(viewport->rect());
    if (visible.isEmpty()) {
        dismissLayout_->hide();
        return;
    }
    constexpr int gap = 10, margin = 4;
    const auto size = dismissLayout_->sizeHint();
    const int above = qFloor(box.top()) - gap - size.height();
    const int y = above >= margin ? above : qCeil(box.bottom()) + gap;
    const int x = qRound(visible.center().x() - size.width() / 2.0);
    dismissLayout_->setGeometry(std::clamp(x, margin, std::max(margin, viewport->width() - size.width() - margin)),
                                std::clamp(y, margin, std::max(margin, viewport->height() - size.height() - margin)),
                                size.width(), size.height());
    dismissLayout_->show();
    dismissLayout_->raise();
}
void Editor::updateLayoutControls() {
    explosion_->setChecked(explosionActive_);
    explosion_->setIcon(glyph("explode",explosionActive_ ? QColor(Qt::white) : QColor()));
    if (!componentEditing_)
        hint_->setText(doc_.layout ? tr("在调整后的画面批注 · 滚轮切换范围 · 单击或拖动框选")
                                   : tr("滚轮切换范围 · 单击批注 · 拖动框选"));
    updateControls();
}
void Editor::setComponentEditing(bool enabled) {
    enabled = enabled && explosionActive_ && layoutCanvas_;
    componentEditing_ = enabled;
    if (enabled) {
        layoutCanvas_->setAnnotations(doc_.notes, doc_.embeddedImages);
        layoutCanvas_->setZoom(canvas_->zoom());
        switchCanvas(layoutCanvas_);
        inspectorSeparator_->show();
        inspectorScroll_->show();
        detailsStack_->setCurrentWidget(notesPanel_);
        detailsStack_->show();
        layoutCanvas_->setFocus();
        hint_->setText(tr("悬停滚轮选范围 · 拖边改宽高 · 拖角等比 · 点标注或框选可添加意见"));
    } else {
        if (layoutCanvas_)
            layoutCanvas_->cancelInteraction();
        canvas_->setLayoutPreview(doc_.layout.has_value());
        switchCanvas(canvas_);
        detailsStack_->setCurrentWidget(notesPanel_);
        if (inspectorScroll_) inspectorScroll_->hide();
        inspectorSeparator_->hide();
        canvas_->setFocus();
    }
    updateLayoutControls();
}
void Editor::switchCanvas(QWidget *target) {
    stopViewportPan();
    if (imageScroll_->widget() == target)
        return;
    const QPointF origin = imageScroll_->imageOrigin();
    if (auto previous = imageScroll_->takeWidget()) {
        previous->hide();
        previous->setParent(this);
    }
    imageScroll_->setCanvas(target);
    target->show();
    imageScroll_->setImageOrigin(origin);
}
void Editor::resetLayoutTools() {
    explosionActive_ = false;
    componentEditing_ = false;

    dismissLayout_->hide();
    inspectorSeparator_->hide();
    if (layoutCanvas_) {
        disconnect(layoutCanvas_, nullptr, this, nullptr);
        switchCanvas(canvas_);
        delete inspectorScroll_;
        layoutInspector_ = nullptr;
        inspectorScroll_ = nullptr;
        delete layoutCanvas_;
        layoutCanvas_ = nullptr;
    }
    detailsStack_->setCurrentWidget(notesPanel_);
    explosion_->setChecked(false);
    wave_->hide();
}
void Editor::commitLayoutChange() {
    if (!layoutCanvas_ || !doc_.layout || doc_.layout == layoutCanvas_->state()) return;
    remember();
    const auto &before = *doc_.layout;
    const auto &after = layoutCanvas_->state();
    auto notes = remapNotes(doc_.notes, before, after);
    QVector<int> owner;
    const auto markers = movementMarkers(after, notes, &owner);
    QSet<QString> removed;
    if (after.groups.size() < before.groups.size()) {
        for (const auto &movement : layoutMovements(before)) removed.insert(noteSourceKey(movement.source));
        for (const auto &movement : layoutMovements(after)) removed.remove(noteSourceKey(movement.source));
    }

    // Ownership uses the same containment rules as drawing and export. A card
    // tied to a subregion can belong to a larger movement without an exact match.
    QVector<Note> result;
    result.reserve(notes.size() + markers.size());
    QSet<int> occupied;
    for (int i = 0; i < notes.size(); ++i) {
        auto &note = notes[i];
        if (note.movementSource) {
            const bool dismissed = removed.contains(noteSourceKey(*note.movementSource));
            const bool hasText = !note.comment.trimmed().isEmpty();
            const bool hasOcr = !note.recognizedText.value("text").toString().isEmpty();
            if ((owner[i] < 0 || dismissed) && !hasText && !hasOcr) continue;
            if (dismissed && hasText) {
                note.movementSource.reset();
                const auto parent = classifyParent(note.rect, after);
                if (parent && parent->state == ParentState::Child) note.parent = parent;
            } else if (owner[i] >= 0) occupied.insert(owner[i]);
        }
        result.append(std::move(note));
    }
    // A movement takes its place among future notes as soon as it is made.
    for (int i = 0; i < markers.size() && result.size() < MaxNotes; ++i) {
        if (occupied.contains(i)) continue;
        Note note;
        note.isPoint = false;
        note.rect = markers[i].destination.toAlignedRect();
        note.movementSource = markers[i].source;
        result.append(std::move(note));
    }
    const bool modified = doc_.notes != result || exportLayoutChanges(before) != exportLayoutChanges(after);
    doc_.notes = std::move(result);
    doc_.layout = after;
    changed(modified);
}
void Editor::setExplosionActive(bool enabled) {
    if (enabled && !ensureVideoAnnotationFrame()) return;
    if (!hasDocument() || enabled == explosionActive_)
        return;
    if (enabled) {
        if (!doc_.layout)
            doc_.layout = createLayout(doc_.image.size(), doc_.candidates);
        history_.rememberLayout(*doc_.layout);
        if (!layoutCanvas_) {
            layoutCanvas_ = new LayoutCanvas(doc_.image, *doc_.layout, this);
            inspectorScroll_ = new QScrollArea(notesPanel_);
            inspectorScroll_->setObjectName("componentInspectorScroll");
            inspectorScroll_->setMaximumHeight(220);
            inspectorScroll_->setWidgetResizable(true);
            layoutInspector_ = new LayoutInspector(layoutCanvas_);
            inspectorScroll_->setWidget(layoutInspector_);
            auto resizeInspector = [this] {
                if(inspectorScroll_ && layoutInspector_) inspectorScroll_->setFixedHeight(std::clamp(layoutInspector_->sizeHint().height(),50,210));
            };
            connect(layoutCanvas_,&LayoutCanvas::selectionChanged,this,resizeInspector);
            connect(layoutCanvas_, &LayoutCanvas::selectionChanged, this, &Editor::updateLayoutDismissButton);
            resizeInspector();
            static_cast<QVBoxLayout *>(notesPanel_->layout())->addWidget(inspectorScroll_);
            connect(layoutCanvas_, &LayoutCanvas::changed, this, &Editor::commitLayoutChange);
            connect(layoutCanvas_, &LayoutCanvas::hintChanged, this, [this](const QString &hint) {
                if (componentEditing_)
                    hint_->setText(hint);
            });
            connect(layoutCanvas_, &LayoutCanvas::zoomRequested, this, [this](double value, QPointF anchor) {
                zoomAt(value, QPointF(layoutCanvas_->pos()) + anchor);
            });
            connect(layoutCanvas_, &LayoutCanvas::panRequested, this, &Editor::panImage);
            connect(layoutCanvas_, &LayoutCanvas::movementAnnotationRequested,this,&Editor::editMovement);
            layoutCanvas_->setAnnotationsVisible(annotationsVisible_);
            connect(layoutCanvas_, &LayoutCanvas::noteEditRequested, this,
                    [this](const QString &id, QPoint position) {
                        for (const auto &note : doc_.notes)
                            if (note.id == id) {
                                editNote(note, false, position);
                                break;
                            }
                    });
            connect(layoutCanvas_, &LayoutCanvas::annotationRequested, this,
                    [this](QRect area, QPoint position) {
                        Note note;
                        note.isPoint = false;
                        note.rect = area;
                        editNote(note, true, position);
                    });
        }
        explosionActive_ = true;
        canvas_->setLayoutPreview(true);
        setComponentEditing(true);
        wave_->setGeometry(imageScroll_->viewport()->rect());
        wave_->start();
    } else {
        explosionActive_ = false;
        setComponentEditing(false);
        wave_->hide();
    }
    updateLayoutControls();
}
void Editor::explode() {
    finishNoteEdit();
    if (!ensureVideoAnnotationFrame())
        return;
    try {
        setExplosionActive(!explosionActive_);
    } catch (const std::exception &error) {
        explosion_->setChecked(explosionActive_);
        showError(QString::fromUtf8(error.what()));
    }
}
void Editor::removeSelected() {
    finishNoteEdit();
    if (componentEditing_) {
        layoutCanvas_->setFocus();
        layoutCanvas_->dismissSelection();
        return;
    }
    const auto id = canvas_->selected();
    if (id.isEmpty())
        return;
    deleteNote(id);
}
void Editor::deleteNote(const QString &id, std::optional<QRectF> movementSource) {
    finishNoteEdit();
    // Finishing a blank draft can already have removed the selected card.
    if (!movementSource && std::none_of(doc_.notes.cbegin(), doc_.notes.cend(),
            [&](const Note &note) { return note.id == id; })) return;
    history_.remember(doc_);
    if (movementSource) {
        Note note; note.id = id; note.isPoint = false; note.movementSource = movementSource;
        note.rect = movementSource->toAlignedRect(); doc_.notes.append(note);
    }
    removeNote(doc_, id);
    if (layoutCanvas_ && doc_.layout) layoutCanvas_->setState(*doc_.layout);
    canvas_->select({});
    changed();
    updateLayoutControls();
}
void Editor::copyImage() {
    finishNoteEdit();
    if (videoPreview_ && !ensureVideoAnnotationFrame()) return;
    if (hasDocument()) {
        try {
            const auto image = previewImage(doc_);
            const auto png = encodePng(image);
            auto mime = new QMimeData;
            mime->setImageData(image);
            // Image-only paste must also work in clients that request PNG bytes
            // instead of Qt's native image format. Keep file-list copy separate.
            mime->setData("image/png", png);
            QApplication::clipboard()->setMimeData(mime);
            toast(tr("带批注图片已复制"));
        } catch (const std::exception &error) {
            showError(QString::fromUtf8(error.what()));
        }
    }
}
void Editor::showError(const QString &text) {
    diagnostics::write(diagnostics::Level::Error, "editor.operation", text,
        {{"media", video_ ? "video" : "image"}, {"width", doc_.image.width()}, {"height", doc_.image.height()}});
    QMessageBox::warning(this, "EditHere", text);
}
bool Editor::saveProject() {
    finishNoteEdit();
    if (!hasDocument() && !video_)
        return true;
    // The suggestion has to be an absolute path. A bare file name is resolved
    // against the process working directory, which is "/" for an application
    // started by Finder, so macOS offered to save the project in the read-only
    // file-system root and the write failed (issue #39).
    const QString suggestion = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                   .filePath(tr("设计反馈.edithere"));
    const int project = projectGeneration_;
    QString path = QFileDialog::getSaveFileName(this, tr("保存 EditHere 项目"),
                                                projectPath_.isEmpty() ? suggestion : projectPath_,
                                                tr("EditHere 项目 (*.edithere)"));
    if (path.isEmpty() || project != projectGeneration_)
        return false;
    if (!path.endsWith(".edithere", Qt::CaseInsensitive))
        path += ".edithere";
    try {
        requireManualSaveTarget(path);
        const auto bytes = projectBytes();
        saveBytes(path, bytes);
        projectPath_ = path;
        clearDirtyFlags();
        QString associationError;
        if (!QStandardPaths::isTestModeEnabled())
            registerProjectFileAssociation(&associationError);
        if (!associationError.isEmpty())
            diagnostics::write(diagnostics::Level::Warning, "project.file_association", associationError);
        diagnostics::write(diagnostics::Level::Info, "project.save", "Project saved",
                           {{"media", video_ ? "video" : "image"}, {"bytes", double(bytes.size())}});
        toast(associationError.isEmpty() ? tr("项目已保存，可双击继续编辑") : tr("项目已保存，可从 EditHere 导入继续编辑"));
        return true;
    } catch (const std::exception &e) {
        showError(QString::fromUtf8(e.what()));
        return false;
    }
}
void Editor::requireManualSaveTarget(const QString &dest) const {
    if (!agentSession_ || agentOutput_.isEmpty()) return;
    QStringList pageIds, frameIds;
    if (imageSet_)
        for (const auto &page : imageSet_->pages) pageIds.append(page.id);
    if (video_)
        for (const auto &frame : video_->frames) frameIds.append(frame.document.id);
    requireUnreservedSavePath(dest, agentOutput_, agentExportOptions_, pageIds, frameIds);
}

void Editor::setAgentSession(bool active, const QString &output, const FeedbackExportOptions &options) {
    agentSession_ = active;
    agentOutput_ = output;
    agentExportOptions_ = options;
    agentBanner_->findChild<QPushButton *>("agentFinish")->setEnabled(active);
    agentBanner_->findChild<QPushButton *>("agentCancel")->setEnabled(active);
    agentBanner_->setVisible(active);
}
bool Editor::hasUnsavedChanges() {
    finishNoteEdit();
    // Agent requests also protect images that exist only in this editor.
    return projectDirty() || (hasDocument() && projectPath_.isEmpty() &&
                              (doc_.source == "screen" || doc_.source == "clipboard"));
}
QByteArray Editor::agentFeedback(bool embed) {
    FeedbackExportOptions options;
    options.mode = embed ? ImageExportMode::Embedded : ImageExportMode::None;
    // A standalone JSON string cannot carry the preview sidecar that a file
    // bundle can add for an image with pasted content.
    if (imageSet_ || video_) return agentFeedbackBundle(options).json;
    return serializeFeedback(doc_, prepareFeedbackExport(options));
}
FeedbackBundle Editor::agentFeedbackBundle(FeedbackExportOptions options) {
    options = prepareFeedbackExport(options);
    if (imageSet_) return buildImageSetFeedbackBundle(*imageSet_, options);
    return video_ ? buildVideoFeedbackBundle(*video_, options) : buildFeedbackBundle(doc_, options);
}
FeedbackExportOptions Editor::prepareFeedbackExport(FeedbackExportOptions options) {
    finishNoteEdit();
    commitVideoFrame();
    commitSetPage();
    options = applyExportPreferences(options, preferences_);
    if (imageSet_) {
        const auto issues = collectImageSetNoteIssues(*imageSet_, true);
        if (issues.isEmpty()) return options;
        const auto &first = issues.first();
        // Snapshot indices need not match tab order. Use stable page IDs.
        for (int i = 0; i < imageSet_->pages.size(); ++i) {
            if (imageSet_->pages.at(i).id != first.pageId) continue;
            selectSetPage(i);
            if (!first.noteId.isEmpty()) focusNote(first.noteId);
            break;
        }
        throw DocumentValidationError(issues);
    }
    // The bundle contains every annotated frame. Reveal the unresolved frame
    // before reporting the same validation error used by all export boundaries.
    auto revealUnresolved = [this](const Document &document, qint64 frameUs) {
        auto normalized = document;
        normalizeNoteParents(normalized);
        for (const auto &note : normalized.notes) {
            if (!note.parent || note.parent->state != ParentState::Unknown) continue;
            if (video_ && frameUs != videoFrameUs_) reviewVideoFrame(frameUs);
            focusNote(note.id);
            requireConfirmedNoteParents(normalized);
        }
    };
    if (video_) {
        // Copy IDs/documents: revealing a frame commits the old one and can
        // invalidate references into the project's frame vector.
        const auto frames = video_->frames;
        for (const auto &frame : frames) revealUnresolved(frame.document, frame.timestampUs);
    } else revealUnresolved(doc_, -1);
    return options;
}

bool Editor::allowReplace() {
    if (agentSession_) {
        toast(tr("请先完成或取消当前 AI 批注任务"));
        return false;
    }
    finishNoteEdit();
    if (!projectDirty())
        return true;
    const int project = projectGeneration_;
    auto answer = QMessageBox::question(
        this, tr("保留当前修改？"), tr("当前批注或布局修改尚未保存。是否先保存项目？"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (project != projectGeneration_ || answer == QMessageBox::Cancel)
        return false;
    return answer == QMessageBox::Discard || saveProject();
}
void Editor::openEmpty() {
    // Restore the editor before it owns a modal save/discard question.
    if (isMinimized())
        setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    configureNativeWindow(this, false);
    raise();
    activateWindow();
    if (!allowReplace())
        return;
    resetWorkspace();
    updateEmptyState();
}
void Editor::resetWorkspace() {
    ++generation_;
    cancelRegionRecognition();
    clearProjectMedia();
    stopViewportPan();
    resetLayoutTools();
    doc_ = {};
    projectPath_.clear();
    canvas_->setDocument(nullptr);
    updatePageContextLabel();
    renderNotes();
    updateControls();
}
void Editor::updateEmptyState() {
    // An empty window that says nothing looks broken, and one that says what it is
    // waiting for is the whole feature: the picture comes from somewhere else.
    if (emptyWell_ == nullptr)
        return;
    // Synced here as well, so a window shown at the size it was created with still
    // covers the whole viewport on its first appearance.
    emptyWell_->setGeometry(imageScroll_->viewport()->rect());
    const bool empty = !hasDocument() && !video_ && !guideActive();
    emptyWell_->setVisible(empty);
    emptyWell_->raise();
    // The viewport can still be settling: on some machines the first layout pass lands
    // after this call, so the size is taken once more once everything has been shown.
    if (empty)
        QTimer::singleShot(0, this, [this] {
            if (emptyWell_ && emptyWell_->isVisible())
                emptyWell_->setGeometry(imageScroll_->viewport()->rect());
        });
    // Nothing has been opened yet, so there is no picture-shaped panel either: the
    // canvas keeps its background for a picture and loses it while waiting for one.
    // The flag goes through a property and a re-polish rather than an inline
    // stylesheet, which would cascade down onto the hint and its button.
    if (imageScroll_->property("empty").toBool() != empty) {
        imageScroll_->setProperty("empty", empty ? QVariant(true) : QVariant(false));
        if (auto *style = imageScroll_->style()) {
            style->unpolish(imageScroll_);
            style->polish(imageScroll_);
        }
    }
}
bool Editor::confirmDiscardOnClose() {
    finishNoteEdit();
    if (!projectDirty())
        return true;
    // What the box said the last time it was shown: from then on closing throws the
    // changes away. Saving is still one button away while the window is open, so
    // nothing is lost that the user could have wanted to keep.
    if (!preferences_.confirmBeforeDiscard)
        return true;
    QMessageBox box(this);
    box.setWindowTitle(tr("保留当前修改？"));
    box.setText(tr("当前批注或布局修改尚未保存。是否先保存项目？"));
    box.setIcon(QMessageBox::Question);
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    auto *never = new QCheckBox(tr("不再提醒，可在设置中修改"), &box);
    box.setCheckBox(never);
    const int project = projectGeneration_;
    const auto answer = box.exec();
    if (project != projectGeneration_) return false;
    if (never->isChecked()) {
        preferences_.confirmBeforeDiscard = false;
        emit preferencesChanged();
    }
    if (answer == QMessageBox::Cancel)
        return false;
    return answer == QMessageBox::Discard || saveProject();
}
void Editor::openFile(const QString &provided) {
    const int project = projectGeneration_;
    const QStringList paths = provided.isEmpty()
        ? QFileDialog::getOpenFileNames(this, tr("打开图片、视频或项目"), {},
            tr("图片、视频或项目 (*.png *.jpg *.jpeg *.webp *.bmp *.mp4 *.mov *.mkv *.webm *.avi *.m4v *.json *.edithere);;所有文件 (*)"))
        : QStringList{provided};
    if (project == projectGeneration_) openFiles(paths);
}
bool Editor::openFiles(const QStringList &paths, std::exception_ptr *failure) {
    if (paths.isEmpty()) return false;
    if (!allowReplace()) {
        if (failure) *failure = {};
        return false;
    }
    try {
        if (paths.size() == 1) {
            loadMedia(paths.first());
        } else {
            ImageSet set;
            set.name = tr("项目组图");
            ImageSetSize size;
            for (const auto &file : paths) {
                Document document;
                try {
                    document = loadDocument(file);
                } catch (const std::exception &) {
                    if (!failure) throw;
                    retainImageFailure(*failure, std::current_exception());
                    continue;
                }
                // A bad clipboard item can be skipped. The set's memory and
                // page limits apply to the entire import, including valid files.
                size.add(document);
                set.pages.append({uniqueId(), QFileInfo(file).completeBaseName(), std::move(document)});
            }
            if (set.pages.isEmpty()) return false;
            setImageSet(std::move(set));
        }
        return true;
    } catch (const std::exception &e) {
        if (failure) retainImageFailure(*failure, std::current_exception());
        else showError(QString::fromUtf8(e.what()));
        return false;
    }
}
void Editor::pasteImage() {
    const auto *mime = QApplication::clipboard()->mimeData();
    if (!mime) return;
    try {
        std::exception_ptr failure;
        const auto image = readMimeImage(*mime, failure);
        if (!image.isNull()) {
            auto doc = fromImage(image, "clipboard", tr("剪贴板图片"));
            if (allowReplace()) setDocument(std::move(doc));
            return;
        }
        const auto paths = mimeImagePaths(*mime);
        if (!paths.isEmpty()) {
            if (openFiles(paths, &failure)) return;
        }
        if (failure) std::rethrow_exception(failure);
    } catch (const std::exception &e) {
        showError(QString::fromUtf8(e.what()));
    }
}
void Editor::saveImage(bool annotated) {
    finishNoteEdit();
    if (videoPreview_ && !ensureVideoAnnotationFrame()) return;
    if (!hasDocument())
        return;
    const int generation = generation_;
    const bool layoutPreview = !annotated && doc_.layout.has_value();
    // Anchored suggestions for the same reason as the project dialog: a bare
    // "preview.png" is resolved against the working directory, which is "/" for
    // an application started by Finder (issue #39).
    const QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString suggested = annotated       ? QDir(pictures).filePath(QStringLiteral("preview.png"))
                              : layoutPreview ? QDir(pictures).filePath(QStringLiteral("layout.png"))
                                              : doc_.imageFile;
    QString path = QFileDialog::getSaveFileName(this,
                                                annotated       ? tr("保存带批注图片")
                                                : layoutPreview ? tr("保存调整效果")
                                                                : tr("保存原图"),
                                                suggested,
                                                tr("PNG 图片 (*.png)"));
    if (path.isEmpty() || generation != generation_ || (layoutPreview && !doc_.layout))
        return;
    if (!path.endsWith(".png", Qt::CaseInsensitive))
        path += ".png";
    try {
        requireManualSaveTarget(path);
        saveBytes(path, annotated       ? encodePng(previewImage(doc_))
                        : layoutPreview ? encodePng(renderLayout(doc_.image, *doc_.layout))
                                        : doc_.png);
        hint_->setText(tr("图片已保存"));
    } catch (const std::exception &e) {
        showError(QString::fromUtf8(e.what()));
    }
}
void Editor::exportJson() {
    finishNoteEdit();
    if (!hasDocument() && !video_) return;
    QDialog dialog(this);
    const int project = projectGeneration_;
    dialog.setObjectName("feedbackDialog"); dialog.setWindowTitle(tr("查看 JSON")); dialog.resize(730, 640);
    auto layout = new QVBoxLayout(&dialog); layout->setContentsMargins(24, 22, 24, 22);
    auto title = new QLabel(tr("查看 JSON  ·  批注 %1 条").arg(totalAnnotationCount()), &dialog);
    QFont font = title->font(); font.setPointSize(15); font.setBold(true); title->setFont(font); layout->addWidget(title);
    auto embedded = new QCheckBox(tr("原图嵌入 JSON"), &dialog);
    embedded->setObjectName("feedbackEmbedImage");
    embedded->setChecked(preferences_.imageExportMode == ImageExportMode::Embedded);
    embedded->setToolTip(tr("未勾选时将 JSON 与原图作为独立文件复制。"));
    layout->addWidget(embedded);
    auto json = new JsonPreview(&dialog); json->setAccessibleName(tr("标准化 JSON")); json->setReadOnly(true);
    json->setLineWrapMode(QPlainTextEdit::WidgetWidth); json->setFont(QFont(h2d::monoFontFamily(), 10)); layout->addWidget(json, 1);
    auto status = mutedLabel({}, &dialog); status->setObjectName("exportStatus"); status->setWordWrap(true); layout->addWidget(status);
    auto ai = textButton(tr("AI解析"), false, &dialog);
    ai->setObjectName("generateInstructions");
    ai->setVisible(preferences_.aiAnalysisEnabled);
    ai->setIcon(glyph("notes"));
    ai->setToolTip(tr("AI 解析（预览）：把画面与批注转成文字需求，结果请核对。"));
    connect(ai, &QPushButton::clicked, &dialog, [&] {
        dialog.accept();
        QTimer::singleShot(0, this, [this, project] {
            if (project == projectGeneration_) generateInstructions();
        });
    });
    auto row = new QHBoxLayout;
    auto close = textButton(tr("关闭"), false, &dialog),
         copy = textButton(tr("复制 JSON 与图片"), true, &dialog), copyText = textButton(tr("复制 JSON 内容"), false, &dialog);
    copy->setObjectName("copyJsonFile"); copyText->setObjectName("copyJsonText");
    close->setProperty("glyphName", "close"); close->setIcon(glyph("close"));
    copy->setProperty("glyphName", "json-copy-file"); copy->setIcon(glyph("json-copy-file", Qt::white));
    copyText->setProperty("glyphName", "json-copy-text"); copyText->setIcon(glyph("json-copy-text"));
    makeCopyJsonTextOptions(copyText, "copyJsonTextOptions");
    row->addWidget(ai); row->addStretch(); row->addWidget(close); row->addWidget(copyText); row->addWidget(copy); layout->addLayout(row);
    FeedbackBundle bundle;
    auto refresh = [&] {
        if (project != projectGeneration_) { dialog.reject(); return; }
        try {
            FeedbackExportOptions options;
            options.mode = embedded->isChecked() ? ImageExportMode::Embedded : ImageExportMode::File;
            options.preview = false;
            bundle = agentFeedbackBundle(options);
            auto readable = QJsonDocument::fromJson(bundle.json).object();
            auto fold = [&](QJsonObject feedback) {
                auto image = feedback["image"].toObject();
                if (image.contains("dataUrl")) image["dataUrl"] = image["dataUrl"].toString().section(',', 0, 0) + tr(",[图片编码已折叠]");
                feedback["image"] = image; return feedback;
            };
            if (video_ || imageSet_) {
                const QString key = imageSet_ ? "pages" : "frames";
                auto frames = readable[key].toArray();
                for (qsizetype index = 0; index < frames.size(); ++index) { auto frame = frames[index].toObject(); frame["feedback"] = fold(frame["feedback"].toObject()); frames[index] = frame; }
                readable[key] = frames;
            } else readable = fold(readable);
            json->setPlainText(QString::fromUtf8(formatFeedbackJson(readable, true)));
            copy->setEnabled(true); copyText->setEnabled(true);
            status->setText(options.mode == ImageExportMode::File ? tr("原图作为配套文件保存；请将 JSON 与图片一起交给 Agent。")
                : tr("图片编码仅在预览中折叠，复制文件包含完整原图。"));
        } catch (const std::exception &error) {
            bundle = {}; json->clear(); copy->setEnabled(false); copyText->setEnabled(false);
            status->setText(QString::fromUtf8(error.what()));
        }
        copyText->setToolTip(preferences_.copyJsonTextWithImage
            ? tr("复制 JSON 文本（携带原图信息），适用于无法发送文件的 Agent。")
            : tr("复制 JSON 文本（默认不携带原图信息），适用于无法发送文件的 Agent。"));
    };
    auto copyTextContent = [&] {
        if (project != projectGeneration_) { dialog.reject(); return; }
        if (bundle.json.isEmpty()) return;
        try {
            status->setText(copyFeedbackText());
        } catch (const std::exception &error) { status->setText(QString::fromUtf8(error.what())); }
    };
    json->copyJson = copyTextContent;
    connect(embedded, &QCheckBox::toggled, &dialog, [&](bool enabled) {
        preferences_.imageExportMode = enabled ? ImageExportMode::Embedded : ImageExportMode::File;
        emit exportPreferencesChanged(preferences_.imageExportMode, preferences_.copyJsonTextWithImage);
    });
    connect(this, &Editor::exportPreferencesChanged, &dialog, refresh);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(copyText, &QPushButton::clicked, &dialog, copyTextContent);
    connect(copy, &QPushButton::clicked, &dialog, [&] {
        if (project != projectGeneration_) { dialog.reject(); return; }
        if (bundle.json.isEmpty()) return;
        try {
            status->setText(copyFeedbackFiles(bundle));
        } catch (const std::exception &error) { status->setText(QString::fromUtf8(error.what())); }
    });
    refresh(); dialog.exec();
}
void Editor::generateInstructions() {
    if (!preferences_.aiAnalysisEnabled || (!hasDocument() && !video_)) return;
    AiFeedbackInput input;
    try {
        const auto options = prepareFeedbackExport({});
        input = imageSet_ ? aiFeedbackSnapshot(*imageSet_, options) : video_ ? aiFeedbackSnapshot(*video_, options) : aiFeedbackSnapshot(doc_, options);
    } catch (const std::exception &error) {
        showError(QString::fromUtf8(error.what())); return;
    }
    AiInstructionsDraft draft;
    for (;;) {
        int result;
        {
            AiInstructionsDialog dialog(preferences_, input, this, nullptr, draft);
            result = dialog.exec();
            draft = dialog.draft();
            const auto provider = preferences_.aiProviderId;
            const auto prompt = preferences_.aiSystemPrompt;
            dialog.applyTo(preferences_);
            if (provider != preferences_.aiProviderId || prompt != preferences_.aiSystemPrompt)
                emit aiPreferencesChanged(preferences_.aiProviderId, preferences_.aiSystemPrompt);
        }
        if (result != AiInstructionsDialog::Configure) break;
        emit aiSettingsRequested();
        if (!preferences_.aiAnalysisEnabled) break;
    }
}
void Editor::showContext(QPoint p) {
    finishNoteEdit();
    QMenu menu(this);
    auto settings = menu.addAction(glyph("settings"), tr("设置…"), this, &Editor::settingsRequested);
    settings->setObjectName("editorSettings");
    menu.addAction(glyph("layout-settings"),tr("自定义工具栏…"),this,&Editor::toolbarSettingsRequested);
    bool hiddenActions=false;
    for (const auto &definition : toolbarActionDefinitions()) {
        if (definition.id == "generateInstructions" && !preferences_.aiAnalysisEnabled) continue;
        auto button=outputButtons_.value(definition.id);
        if (!button || !button->isHidden()) continue;
        if (!hiddenActions) { menu.addSeparator(); hiddenActions=true; }
        auto action=menu.addAction(glyph(toolbarGlyph(definition.id)),definition.label,button,&QPushButton::click);
        action->setObjectName("more_"+definition.id);
        action->setEnabled(button->isEnabled());
        if (definition.id == "copyJsonText") {
            auto options = menu.addMenu(tr("复制 JSON 内容选项"));
            options->setObjectName("moreCopyJsonTextOptions");
            options->setEnabled(button->isEnabled());
            auto group = new QActionGroup(options);
            auto withoutImage = options->addAction(tr("不携带原图信息"));
            auto withImage = options->addAction(tr("携带原图信息（嵌入 JSON）"));
            withoutImage->setObjectName("moreCopyJsonTextWithoutImage");
            withImage->setObjectName("moreCopyJsonTextWithImage");
            for (auto choice : {withoutImage, withImage}) { choice->setCheckable(true); group->addAction(choice); }
            withoutImage->setChecked(!preferences_.copyJsonTextWithImage);
            withImage->setChecked(preferences_.copyJsonTextWithImage);
            connect(withoutImage, &QAction::triggered, this, [this] { setCopyJsonTextWithImage(false); });
            connect(withImage, &QAction::triggered, this, [this] { setCopyJsonTextWithImage(true); });
        }
    }
    menu.addSeparator();
    menu.addAction(glyph("open"),tr("导入图片、视频或项目"),this,[this] { openFile(); });
    menu.addAction(glyph("close"),tr("关闭当前截图"),this,&QWidget::close);
    menu.exec(p);
}
void Editor::closeEvent(QCloseEvent *e) {
    e->ignore();
    if (agentSession_) {
        finishNoteEdit();
        emit agentCancelRequested();
        hide();
        emit hiddenToTray();
        return;
    }
    if (guideActive()) { dismissGuide(); return; }
    if (!confirmDiscardOnClose())
        return;
    resetWorkspace();
    hide();
    emit hiddenToTray();
}
void Editor::dragEnterEvent(QDragEnterEvent *e) {
    // A file being dragged in is the ordinary case; an image coming straight from
    // another program is the other one, and it is worth taking because that is what
    // "drag this picture over to annotate it" means when the picture is not a file.
    if (e->mimeData()->hasUrls() || hasMimeImage(*e->mimeData()))
        e->acceptProposedAction();
}
void Editor::dropEvent(QDropEvent *e) {
    if (!e->mimeData()->hasUrls() && hasMimeImage(*e->mimeData())) {
        if (agentSession_) {
            toast(tr("请先完成或取消当前 AI 批注任务"));
            return;
        }
        if (!allowReplace())
            return;
        try {
            std::exception_ptr failure;
            const auto image = readMimeImage(*e->mimeData(), failure);
            if (failure) std::rethrow_exception(failure);
            setDocument(fromImage(image, "drop", tr("拖入的图片")));
            e->acceptProposedAction();
        } catch (const std::exception &error) {
            e->ignore();
            showError(QString::fromUtf8(error.what()));
        }
        return;
    }
    QStringList paths;
    for (const auto &url : e->mimeData()->urls()) {
        if (!url.isLocalFile()) return;
        paths.append(url.toLocalFile());
    }
    if (openFiles(paths))
        e->acceptProposedAction();
}
} // namespace h2d
