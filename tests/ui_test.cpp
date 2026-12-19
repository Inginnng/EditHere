#include "feedback_test_helpers.h"
#include "controller.h"
#include "capturetoolbar.h"
#include "editor.h"
#include "videoplayback.h"
#include "ocr.h"
#include "explosion.h"
#include "overlay.h"
#include "settingsdialog.h"
#include "ui.h"
#include "fonts.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QMimeData>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QFutureWatcher>
#include <QGraphicsEffect>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextLayout>
#include <QtMath>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalSpy>
#include <QSystemTrayIcon>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleOptionButton>
#include <QKeyEvent>
#include <QPointer>
#include <QScrollBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextCursor>
#include <QTimer>
#include <QToolTip>
#include <QVariantAnimation>
#include <QWheelEvent>
using namespace h2d;

// macOS keeps the system title bar, so close, minimize and zoom are the traffic
// lights there and the editor draws no buttons of its own for them. The actions and
// their regressions are the same on both, so a test asks which chrome this platform
// has instead of assuming one.
static bool hasOwnWindowButtons() {
    return !usesNativeWindowControls();
}
// Where the crosshair is, which is where the window thinks the pointer is: a white
// cross nine pixels each way on a screen that has nothing else as light. It is read off
// the rendering rather than asked of the window, because what has to hold is what the
// user sees.
static QPoint crosshair(const QImage &image, int left, int right) {
    int row = -1, start = 0, longest = 0;
    for (int y = 100; y < 300; ++y) {
        int first = -1, width = 0;
        for (int x = left; x <= right; ++x) {
            const QColor pixel = image.pixelColor(x, y);
            const bool light = pixel.red() > 244 && pixel.green() > 244 && pixel.blue() > 244;
            if (light) {
                if (first < 0)
                    first = x;
                ++width;
            } else if (width > longest) {
                longest = width;
                row = y;
                start = first;
                width = 0;
                first = -1;
            }
        }
        if (width > longest) {
            longest = width;
            row = y;
            start = first;
        }
    }
    return {start + longest / 2, row};
}
// Puts the pointer on a point and makes sure the window is told about it. A move to
// where the pointer already is is not delivered at all, and a test that runs after
// another one that left the pointer on the same spot would otherwise be testing a
// window that never saw the pointer arrive.
static void movePointerTo(QWidget &overlay, QPoint at) {
    QTest::mouseMove(&overlay, at + QPoint(3, 3));
    QTest::mouseMove(&overlay, at);
}
// The same, on a point that is not a whole pixel. A mouse is put where the system can
// put it, and on a scaled display that is a fraction of a pixel off the pixel that was
// aimed at, which is the ordinary state of affairs rather than an oddity.
static void putPointerOn(QWidget &overlay, QPointF at) {
    for (const QPointF &spot : {at + QPointF(3, 3), at}) {
        QMouseEvent move(QEvent::MouseMove, spot, spot, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&overlay, &move);
    }
}
// The rectangles the window's own tools occupy. They are children, so they are painted
// over the magnifier, and the panel has to be placed clear of them.
static QVector<QRectF> magnifierTools(QWidget &overlay) {
    QVector<QRectF> tools{QRectF(0, 0, overlay.width(), captureInstructionHeight)};
    for (const auto &name : {QStringLiteral("captureToolbar"), QStringLiteral("captureSidebar"),
                             QStringLiteral("captureStatus")}) {
        const auto *tool = overlay.findChild<QWidget *>(name);
        if (tool != nullptr && tool->isVisible())
            tools.append(tool->geometry());
    }
    return tools;
}
// Where the magnifier panel lands for a pointer at `at`, asked of the one function the
// window itself uses, so the test cannot end up looking somewhere else.
static QRect magnifierPanel(QWidget &overlay, QPoint at, QSize window) {
    return magnifierPlacement(at, window, magnifierTools(overlay)).toRect();
}
// A table drawn on a plain screen: three columns and four rows of one-pixel lines.
// It is the ordinary shape that offers several blocks at one spot — a cell inside a
// row inside the whole table — which is what gives the wheel something to choose
// between. The lines are what the detector finds, so the blocks it reports are a
// pixel or two off these numbers.
static QImage tableShot() {
    QImage image(800, 600, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter p(&image);
    const QRect table(70, 60, 600, 400);
    for (int x = 0; x <= 3; ++x)
        p.fillRect(table.x() + x * table.width() / 3, table.y(), 1, table.height() + 1,
                   QColor("#404040"));
    for (int y = 0; y <= 4; ++y)
        p.fillRect(table.x(), table.y() + y * table.height() / 4, table.width() + 1, 1,
                   QColor("#404040"));
    return image;
}
// Two rectangles that name the same block: what the detector finds sits a pixel or two
// off the lines it was given, so "the same" has to mean "within a couple of pixels".
static bool sameBlock(const QRect &a, const QRect &b) {
    return std::abs(a.x() - b.x()) <= 4 && std::abs(a.y() - b.y()) <= 4 &&
           std::abs(a.width() - b.width()) <= 6 && std::abs(a.height() - b.height()) <= 6;
}
// The colour a recognised block is marked with, and the only reason a pixel that
// colour can appear inside a screen that has none of it.
static bool isAccentColour(const QColor &colour) {
    return std::abs(colour.red() - 0) < 40 && std::abs(colour.green() - 122) < 40 &&
           std::abs(colour.blue() - 255) < 40;
}
// Read JSON from clipboard — supports both file-URL (new copy behavior) and text (legacy).
static QJsonDocument clipboardJson(QJsonParseError *error = nullptr) {
    const auto *mime = QApplication::clipboard()->mimeData();
    if (!mime) return QJsonDocument();
    const auto urls = mime->urls();
    if (!urls.isEmpty()) {
        QFile file(urls.first().toLocalFile());
        if (file.open(QIODevice::ReadOnly)) return QJsonDocument::fromJson(file.readAll(), error);
    }
    return QJsonDocument::fromJson(mime->text().toUtf8(), error);
}

class UiTests : public QObject {
    Q_OBJECT
  private:
    void artifact(QWidget &widget, const QString &name) {
        const QString folder = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        if (!folder.isEmpty()) {
            QDir().mkpath(folder);
            QVERIFY(widget.grab().save(QDir(folder).filePath(name)));
        }
    }
    QPushButton *toolButton(Editor &editor, const QString &tooltip) {
        for (auto button : editor.findChildren<QPushButton *>())
            if (button->toolTip() == tooltip)
                return button;
        return nullptr;
    }
    Document gridDocument() {
        QImage image(800, 600, QImage::Format_ARGB32);
        image.fill(QColor("#f3f4f7"));
        QPainter painter(&image);
        const QVector<QColor> colors{QColor("#4676c9"), QColor("#4c967c"), QColor("#c67453"),
                                     QColor("#9b70be"), QColor("#557e89"), QColor("#b69848")};
        painter.setFont(QFont(qApp->font().family(), 26, QFont::DemiBold));
        QVector<Candidate> candidates;
        auto candidate = [&](QRect rect, const QString &label) {
            auto target = manualTarget();
            target["source"] = "vision";
            target["label"] = label;
            target["method"] = "test-grid";
            candidates.append({rect, target});
        };
        for (int i = 0; i < 6; ++i) {
            const QRect cell(60 + (i % 2) * 120, 60 + (i / 2) * 90, 120, 90);
            painter.fillRect(cell, colors[i]);
            painter.setPen(Qt::white);
            painter.drawText(cell, Qt::AlignCenter, QString::number(i + 1));
            candidate(cell, QString::number(i + 1));
        }
        painter.end();
        candidate({60, 150, 240, 90}, "34");
        candidate({60, 150, 240, 180}, "3456");
        candidate({60, 60, 240, 270}, "整个表格");
        auto document = fromImage(image, "demo", "组件布局回归示例");
        document.candidates = candidates;
        return document;
    }
    Document documentWithSticker() {
        auto doc = gridDocument();
        QImage badge(16, 12, QImage::Format_ARGB32);
        badge.fill(Qt::red);
        QPainter painter(&badge);
        painter.fillRect(0, 0, 8, 12, Qt::green);
        painter.end();
        doc.embeddedImages.append({"badge", "badge.png", {}, QRectF(320.25, 110.5, 120, 80), QRectF(8, 0, 8, 12),
                                   badge, "image/png", encodePng(badge), 90});
        synchronizeEmbeddedImageNotes(doc);
        return doc;
    }
    QPoint canvasPoint(LayoutCanvas *canvas, QPointF imagePoint) {
        return {qRound(imagePoint.x() * canvas->zoom()), qRound(imagePoint.y() * canvas->zoom())};
    }
    void wheel(LayoutCanvas *canvas, QPointF imagePoint, int delta = 120) {
        const QPoint position = canvasPoint(canvas, imagePoint);
        QWheelEvent event(QPointF(position), QPointF(canvas->mapToGlobal(position)), QPoint(),
                          QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &event);
    }
    void drag(LayoutCanvas *canvas, QPointF start, QPointF end) {
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, start));
        QTest::mouseMove(canvas, canvasPoint(canvas, end));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, end));
    }
    void finishInlineNote(Editor &editor, const QString &comment, const QString &id = {}) {
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        const QString noteId = id.isEmpty() ? editor.document().notes.last().id : id;
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + noteId);
        QVERIFY(input);
        QTRY_VERIFY_WITH_TIMEOUT(input->isVisible(), 1500);
        QCOMPARE(input->property("noteId").toString(), noteId);
        input->setFocus();
        input->setPlainText(comment);
        auto surface = editor.layoutCanvas() && editor.layoutCanvas()->isVisible()
                           ? static_cast<QWidget *>(editor.layoutCanvas()) : static_cast<QWidget *>(editor.canvas());
        surface->setFocus();
        QTRY_VERIFY(!input->hasFocus());
        QTest::qWait(20); // Finish the queued focus-out transaction before testing undo.
        QVERIFY(QApplication::activeModalWidget() == nullptr);
    }
  private slots:
    void regionOcrTogglePreservesTextAndStopsPendingRecognition() {
        auto document = gridDocument();
        Note existing; existing.isPoint = false; existing.rect = {60, 60, 120, 90}; existing.comment = "Keep title";
        existing.recognizedText = {{"text", "Existing title"}, {"engine", "windows-ocr"}};
        Note pending; pending.isPoint = false; pending.rect = {180, 60, 120, 90}; pending.comment = "Pending title";
        document.notes = {existing, pending};
        Editor editor; editor.setDocument(document);
        auto toggle = editor.findChild<QPushButton *>("toggleRegionOcr"); QVERIFY(toggle && toggle->isVisible());
        QVERIFY(toggle->isCheckable()); QVERIFY(toggle->isChecked());
        // Qt draws a tooltip in a QLabel parented to the widget, so a rule the button
        // applies to itself reaches the tooltip too: a width there clipped the OCR
        // hint down to one character.
        QLabel tooltip(toggle->toolTip(), toggle);
        tooltip.show();
        QCOMPARE(tooltip.maximumWidth(), QWIDGETSIZE_MAX);
        tooltip.hide();
        QSignalSpy preferences(&editor, &Editor::regionOcrPreferenceChanged);
        QTest::mouseClick(toggle, Qt::LeftButton);
        QVERIFY(!toggle->isChecked()); QVERIFY(toggle->toolTip().contains("开启"));
        QCOMPARE(preferences.size(), 1); QCOMPARE(preferences.first().first().toBool(), false);
        QTest::qWait(350);
        QVERIFY(!editor.findChild<OcrEngine *>("regionTextRecognizer"));
        QCOMPARE(editor.document().notes[0].recognizedText, existing.recognizedText);
        QVERIFY(editor.document().notes[1].recognizedText.isEmpty());
        const auto feedback = QJsonDocument::fromJson(editor.agentFeedback(true)).object();
        QCOMPARE(feedback["objects"].toArray()[0].toObject()["ocrtext"].toString(), QString("Existing title"));
        artifact(editor, "region-ocr-disabled.png");
        editor.resize(740, 500); QTest::qWait(30);
        QCOMPARE(editor.width(), 740);
        QVERIFY(toggle->isVisible());
        auto hide = editor.findChild<QPushButton *>("hideAnnotations"); QVERIFY(hide);
        QVERIFY(!QRect(toggle->mapTo(&editor, QPoint()), toggle->size()).intersects(QRect(hide->mapTo(&editor, QPoint()), hide->size())));
        auto close = editor.findChild<QPushButton *>("closeWindow"); QVERIFY(close);
        if (hasOwnWindowButtons())
            QVERIFY(editor.rect().contains(QRect(close->mapTo(&editor, QPoint()), close->size())));
        QStyleOptionButton style; style.initFrom(toggle);
        const auto contents = toggle->style()->subElementRect(QStyle::SE_PushButtonContents, &style, toggle);
        QVERIFY(contents.width() >= toggle->fontMetrics().horizontalAdvance(toggle->text()));
        artifact(editor, "region-ocr-compact.png");
        editor.hide();
    }
    void regionOcrToggleCancelsInFlightAndResumes() {
#ifndef Q_OS_WIN
        QSKIP("this automatic recognition integration fixture uses the Windows system recognizer");
#endif
        if (!OcrEngine::supported() || !OcrEngine::availableLanguages().contains("en-US", Qt::CaseInsensitive))
            QSKIP("English system recognizer is unavailable");
        QImage image(600, 180, QImage::Format_ARGB32); image.fill(Qt::white);
        QPainter painter(&image); painter.setPen(Qt::black); painter.setFont(QFont("Segoe UI", 36));
        painter.drawText(image.rect(), Qt::AlignCenter, "EDITHERE"); painter.end();
        auto document = fromImage(image, "file", "OCR toggle");
        Note note; note.isPoint = false; note.rect = image.rect(); note.comment = "Change title"; document.notes = {note};
        auto settings = defaultSettings(); settings.regionOcrEnabled = false; settings.ocrLanguage = OcrLanguageMode::English;
        Editor editor; editor.setPreferences(settings); editor.setDocument(document);
        auto toggle = editor.findChild<QPushButton *>("toggleRegionOcr"); QVERIFY(toggle && !toggle->isChecked());
        QTest::qWait(350); QVERIFY(!editor.findChild<OcrEngine *>("regionTextRecognizer"));
        toggle->click(); QVERIFY(toggle->isChecked());
        QTRY_VERIFY_WITH_TIMEOUT(editor.findChild<OcrEngine *>("regionTextRecognizer") &&
                                editor.findChild<OcrEngine *>("regionTextRecognizer")->busy(), 5000);
        toggle->click(); QVERIFY(!toggle->isChecked());
        QVERIFY(!editor.findChild<OcrEngine *>("regionTextRecognizer")->busy());
        QTest::qWait(350); QVERIFY(editor.document().notes[0].recognizedText.isEmpty());
        toggle->click(); QVERIFY(toggle->isChecked());
        QTRY_VERIFY_WITH_TIMEOUT(editor.document().notes[0].recognizedText["text"].toString().contains("EDITHERE", Qt::CaseInsensitive), 45000);
        const auto recognized = editor.document().notes[0].recognizedText;
        toggle->click();
        QCOMPARE(editor.document().notes[0].recognizedText, recognized);
        artifact(editor, "region-ocr-resumed.png");
        editor.hide();
    }
    void regionOcrPreferenceSurvivesControllerRestart() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("settings.ini");
        auto settings = defaultSettings();
        settings.shortcuts["capture"] = {}; settings.shortcuts["annotate"] = {};
        settings.captureOnStartup = false; settings.checkUpdatesOnStartup = false;
        for (int session = 0; session < 2; ++session) {
            Controller controller(nullptr, session == 0 ? settings : loadSettings(path), path);
            auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray"); QVERIFY(tray && tray->contextMenu());
            auto editor = qobject_cast<Editor *>(tray->contextMenu()->parentWidget()); QVERIFY(editor);
            editor->setDocument(gridDocument());
            auto toggle = editor->findChild<QPushButton *>("toggleRegionOcr"); QVERIFY(toggle);
            QCOMPARE(toggle->isChecked(), session == 0);
            toggle->click();
            QCOMPARE(loadSettings(path).regionOcrEnabled, session != 0);
            QVERIFY(loadSettings(path).includeRecognizedText);
            QVERIFY(loadSettings(path).confirmBeforeDiscard);
            editor->hide();
        }
    }
    void restoringRecognizedTextKeepsMetadataAndRedo() {
        auto doc = gridDocument();
        Note note;
        note.isPoint = false;
        note.rect = {20, 20, 100, 60};
        note.comment = "Keep this";
        note.recognizedText = {{"text", "Title"}, {"engine", "windows-ocr"}, {"confidence", 0.9}};
        doc.notes = {note};
        Editor editor;
        editor.setDocument(doc);
        auto *input = editor.findChild<QPlainTextEdit *>("recognizedText_" + note.id);
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        QVERIFY(input && undo && redo);
        input->setPlainText("Future title");
        undo->click();
        editor.markFeedbackSubmitted();
        QVERIFY(redo->isEnabled());
        input->setPlainText("Temporary title");
        input->setPlainText("Title");
        QVERIFY(!editor.hasUnsavedChanges());
        QCOMPARE(editor.document().notes, doc.notes);
        QVERIFY(!undo->isEnabled() && redo->isEnabled());
        redo->click();
        QCOMPARE(editor.document().notes.first().recognizedText["text"].toString(), QString("Future title"));
    }
    void emptyManualCutDoesNotDirtyProjectOrBreakHistory() {
        Editor editor;
        auto doc = gridDocument();
        editor.setDocument(doc);
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        QVERIFY(undo && redo);
        editor.canvas()->regionRequested({40, 30, 80, 60});
        QVERIFY(!editor.hasUnsavedChanges());
        QVERIFY(editor.document().notes.isEmpty());
        QVERIFY(editor.document().layout && undo->isEnabled());
        undo->click();
        QVERIFY(!editor.hasUnsavedChanges() && redo->isEnabled());
        // A pointer released outside the image can leave a degenerate cut.
        editor.canvas()->regionRequested({});
        QVERIFY(editor.document().notes.isEmpty());
        QVERIFY(redo->isEnabled());
        redo->click();
        QVERIFY(!editor.hasUnsavedChanges());
    }
    void recognizedTextEditingAndDeletionApplyToGroupedMovements() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), {{{20, 20, 100, 60}, manualTarget()}});
        QString group;
        for (const auto &item : document.layout->groups) if (item.originalBounds == QRectF(20, 20, 100, 60)) group = item.id;
        QVERIFY(!group.isEmpty()); transformLayoutGroup(*document.layout, group, {220, 20, 100, 60});
        Note first; first.isPoint = false; first.movementSource = QRectF(20, 20, 100, 60); first.rect = {220, 20, 100, 60};
        first.recognizedText = {{"text", "Original title"}, {"engine", "windows-ocr"}, {"confidence", 0.8}};
        auto second = first; second.id = uniqueId(); second.comment = "Keep aligned";
        second.recognizedText.remove("confidence");
        document.notes = {first, second};
        Editor editor; editor.setDocument(document); QTest::qWait(20);
        auto text = editor.findChild<QPlainTextEdit *>("recognizedText_" + first.id); QVERIFY(text && text->isVisible());
        text->setFocus();
        text->setPlainText("Temporary title");
        text->setPlainText("Original title");
        QVERIFY(!editor.hasUnsavedChanges());
        QCOMPARE(editor.document().notes, document.notes);
        text->clear();
        text->setPlainText("Edited title");
        auto feedback = QJsonDocument::fromJson(editor.agentFeedback(true)).object();
        QCOMPARE(feedback["objects"].toArray()[0].toObject()["ocrtext"].toString(), QString("Edited title"));
        for (const auto &note : editor.document().notes) {
            QCOMPARE(note.recognizedText["text"].toString(), QString("Edited title"));
            QCOMPARE(note.recognizedText["engine"].toString(), QString("windows-ocr"));
            QVERIFY(note.recognizedText["edited"] == true); QVERIFY(!note.recognizedText.contains("confidence"));
        }
        const auto cards = editor.findChildren<QWidget *>("noteCard");
        QWidget *firstCard = nullptr, *secondCard = nullptr;
        for (auto card : cards) {
            if (card->property("noteId").toString() == first.id) firstCard = card;
            if (card->property("noteId").toString() == second.id) secondCard = card;
        }
        QVERIFY(firstCard && secondCard);
        auto secondText = secondCard->findChild<QPlainTextEdit *>("noteText_" + second.id);
        QVERIFY(secondText);
        QTest::mouseClick(secondCard->findChild<QLabel *>("noteCoordinates"), Qt::LeftButton);
        QTRY_VERIFY(secondText->hasFocus());
        auto clear = firstCard->findChild<QPushButton *>("clearRecognizedText"); QVERIFY(clear);
        QTest::mouseClick(clear, Qt::LeftButton);
        feedback = QJsonDocument::fromJson(editor.agentFeedback(true)).object();
        QVERIFY(!feedback["objects"].toArray()[0].toObject().contains("ocrtext"));
        for (const auto &note : editor.document().notes) QCOMPARE(note.recognizedText, (QJsonObject{{"text", ""}, {"edited", true}}));
        artifact(editor, "recognized-text-deleted.png");
    }
    void agentExportRespectsRequestAndUserPrivacyIndependently() {
        auto document = gridDocument();
        document.capture["windowTitle"] = "Private window";
        Note note; note.isPoint = false; note.rect = {20, 20, 100, 60}; note.comment = "Shorten";
        note.recognizedText = {{"text", "Private text"}, {"engine", "windows-ocr"}};
        document.notes = {note};
        Editor editor;
        auto settings = defaultSettings();
        editor.setPreferences(settings);
        editor.setDocument(document);
        FeedbackExportOptions options;
        options.mode = ImageExportMode::None;
        auto check = [&](bool text, bool title) {
            const auto feedback = QJsonDocument::fromJson(editor.agentFeedbackBundle(options).json).object();
            QCOMPARE(feedback["objects"].toArray().size(), 1);
            QCOMPARE(feedback["objects"].toArray().first().toObject().contains("ocrtext"), text);
            QCOMPARE(feedback["capture"].toObject().contains("windowTitle"), title);
        };
        check(true, true);
        options.includeRecognizedText = false;
        check(false, true);
        options.includeWindowTitle = false;
        check(false, false);
        options.includeRecognizedText = true;
        settings.includeRecognizedText = false;
        editor.setPreferences(settings);
        check(false, false);
        options.includeWindowTitle = true;
        check(false, true);
    }
    void commentLimitDoesNotSplitAnEmoji() {
        auto document = gridDocument();
        Note note; note.isGlobal = true; note.comment = "Edit me";
        document.notes = {note};
        Editor editor;
        editor.setDocument(document);
        auto text = editor.findChild<QPlainTextEdit *>("noteText_" + note.id);
        QVERIFY(text);
        const auto prefix = QString(9999, 'a');
        text->setPlainText(prefix + QString::fromUcs4(U"\U0001F642"));
        QCOMPARE(text->toPlainText(), prefix);
        QCOMPARE(editor.document().notes.first().comment, prefix);
    }
    void recognizedTextExportPreferenceIncludesAgentClipboardAndProject() {
        auto document = gridDocument();
        Note note; note.isPoint = false; note.rect = {20, 20, 100, 60}; note.comment = "Shorten";
        note.recognizedText = {{"text", "Screenshot label"}, {"engine", "windows-ocr"}}; document.notes = {note};
        Editor editor; auto settings = defaultSettings(); settings.includeRecognizedText = false; editor.setPreferences(settings); editor.setDocument(document);
        auto feedback = QJsonDocument::fromJson(editor.agentFeedback(true)).object();
        QVERIFY(!feedback["objects"].toArray()[0].toObject().contains("ocrtext"));
        const auto project = QJsonDocument::fromJson(editor.projectBytes()).object();
        QCOMPARE(project["annotations"].toArray()[0].toObject()["recognizedText"].toObject(), note.recognizedText);
        settings.includeRecognizedText = true; editor.setPreferences(settings);
        feedback = QJsonDocument::fromJson(editor.agentFeedback(true)).object();
        QCOMPARE(feedback["objects"].toArray()[0].toObject()["ocrtext"].toString(), note.recognizedText["text"].toString());
        artifact(editor, "recognized-text-editor.png");
    }
    void newManualRegionKeepsExistingRecognition_data() {
        QTest::addColumn<bool>("existingLayout");
        QTest::addColumn<bool>("pointNote");
        QTest::addColumn<bool>("translucent");
        QTest::newRow("first-manual-region") << false << false << false;
        QTest::newRow("additional-manual-region") << true << false << false;
        QTest::newRow("point-in-existing-region") << true << true << false;
        QTest::newRow("translucent-image") << false << false << true;
    }
    void newManualRegionKeepsExistingRecognition() {
        QFETCH(bool, existingLayout);
        QFETCH(bool, pointNote);
        QFETCH(bool, translucent);
        auto document = gridDocument();
        if (translucent) {
            auto image = document.image; image.fill(QColor(47, 83, 151, 37));
            auto replacement = fromImage(image, "file", "Transparent OCR region");
            replacement.candidates = document.candidates; document = std::move(replacement);
        }
        if (existingLayout) document.layout = createLayout(document.image.size(), document.candidates);
        Note note; note.isPoint = pointNote; note.point = {90, 90}; note.rect = {60, 60, 120, 90};
        note.comment = "Keep this annotation";
        note.recognizedText = {{"text", "Previously recognized text"}, {"engine", "windows-ocr"}};
        document.notes = {note};
        Editor editor; editor.setDocument(document);
        editor.canvas()->regionRequested({500, 350, 100, 80});
        finishInlineNote(editor, "New annotation");
        QCOMPARE(editor.document().notes.size(), 2);
        // Wait past the OCR debounce. Previously the new layout invalidated the
        // old note and cleared its text before recognizing the new annotation.
        QTest::qWait(350);
        QCOMPARE(editor.document().notes[0].recognizedText, note.recognizedText);
        QCOMPARE(editor.document().notes[0].comment, note.comment);
    }
    void layoutAdjustmentsKeepExistingRecognition_data() {
        QTest::addColumn<QString>("operation");
        for (const auto &operation : {"unrelated", "inside-region", "move-region", "move-point", "scale-region", "scale-point"})
            QTest::newRow(operation) << QString(operation);
    }
    void layoutAdjustmentsKeepExistingRecognition() {
        QFETCH(QString, operation);
        auto document = gridDocument();
        const QRect source = operation == "unrelated" ? QRect(180, 240, 120, 90) : QRect(60, 60, 120, 90);
        document.candidates = {{source, manualTarget()}};
        document.layout = createLayout(document.image.size(), document.candidates);
        QString group;
        for (const auto &item : document.layout->groups) if (item.originalBounds == source) group = item.id;
        QVERIFY(!group.isEmpty());
        Note note; note.isPoint = false; note.rect = {40, 40, 280, 140}; note.comment = "Keep this region";
        if (operation.startsWith("move-") || operation.startsWith("scale-")) note.rect = source;
        note.isPoint = operation.endsWith("point"); note.point = source.center();
        note.recognizedText = {{"text", "Previously recognized text"}, {"engine", "windows-ocr"}};
        document.notes = {note};
        Editor editor; editor.setDocument(document); editor.explode();
        auto text = editor.findChild<QPlainTextEdit *>("recognizedText_" + note.id); QVERIFY(text);
        QSignalSpy textChanges(text, &QPlainTextEdit::textChanged);
        auto canvas = editor.layoutCanvas(); QVERIFY(canvas);
        auto state = canvas->state();
        transformLayoutGroup(state, group, operation.startsWith("scale-") ? QRectF(60, 60, 180, 135) : QRectF(500, 350, 120, 90));
        canvas->setState(state); canvas->changed();
        QTest::qWait(350);
        QCOMPARE(editor.document().notes[0].recognizedText, note.recognizedText);
        QCOMPARE(text->toPlainText(), QString("Previously recognized text"));
        QVERIFY(textChanges.isEmpty());
    }
    void newScreenshotAnnotationRunsSystemOcrAndCancelsStaleResults() {
#ifndef Q_OS_WIN
        QSKIP("this automatic recognition integration fixture uses the Windows system recognizer");
#endif
        if (!OcrEngine::supported() || !OcrEngine::availableLanguages().contains("en-US", Qt::CaseInsensitive))
            QSKIP("English system recognizer is unavailable");
        QImage image(600, 180, QImage::Format_ARGB32); image.fill(Qt::white);
        QPainter painter(&image); painter.setPen(Qt::black); painter.setFont(QFont("Segoe UI", 36));
        painter.drawText(image.rect(), Qt::AlignCenter, "EDITHERE"); painter.end();
        auto document = fromImage(image, "file", "Automatic screenshot OCR");
        Editor editor; auto settings = defaultSettings(); settings.ocrLanguage = OcrLanguageMode::English; editor.setPreferences(settings); editor.setDocument(document);
        Note note; note.isPoint = false; note.rect = image.rect(); note.comment = "Change this title";
        editor.canvas()->editRequested(note, true, {}); editor.agentFeedback(true);
        QTRY_VERIFY_WITH_TIMEOUT(!editor.document().notes[0].recognizedText["text"].toString().isEmpty(), 45000);
        const auto metadata = editor.document().notes[0].recognizedText;
        QVERIFY2(metadata["text"].toString().contains("EDITHERE", Qt::CaseInsensitive), qPrintable(metadata["text"].toString()));
        QCOMPARE(metadata["engine"].toString(), QString("windows-ocr")); QVERIFY(!metadata.contains("confidence"));
        artifact(editor, "recognized-text-automatic.png");
        // A manual correction made while a recognition request is starting must survive its completion.
        auto next = editor.document(); next.notes[0].recognizedText = {}; editor.setDocument(next);
        auto moved = next.notes[0]; moved.rect = {0, 0, 590, 180}; editor.canvas()->geometryChanged(moved);
        QTRY_VERIFY_WITH_TIMEOUT(editor.findChild<OcrEngine *>("regionTextRecognizer")->busy(), 3000);
        auto replacement = fromImage(image, "file", "Replacement document");
        Note replacementNote; replacementNote.point = {20, 20}; replacementNote.comment = "Keep replacement";
        replacement.notes = {replacementNote}; editor.setDocument(replacement);
        QTest::qWait(1000);
        QCOMPARE(editor.document().id, replacement.id); QVERIFY(editor.document().notes[0].recognizedText.isEmpty());
        QVERIFY(!editor.findChild<OcrEngine *>("regionTextRecognizer")->busy());
    }

    void initTestCase() {
        // Keep the save-failure test's file chooser inspectable through Qt on every platform.
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QStandardPaths::setTestModeEnabled(true);
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() == "offscreen") {
            const QString fonts = qEnvironmentVariable("WINDIR") + "/Fonts/";
            QVERIFY(QFontDatabase::addApplicationFont(fonts + "segoeui.ttf") >= 0);
            QVERIFY(QFontDatabase::addApplicationFont(fonts + "msyh.ttc") >= 0);
        }
#endif
        applyTheme();
        QVERIFY(QFontMetrics(qApp->font()).inFontUcs4('A'));
        QVERIFY(QFontMetrics(qApp->font()).inFontUcs4(0x4e2d));
    }

    void suppliedPageContextDisplaysAsTextAndPrivacyAppliesEverywhere() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        auto document = gridDocument();
        document.capture["windowTitle"] = "private@example.com - Editor";
        document.capture["appName"] = "game.exe";
        Editor editor; auto settings = defaultSettings(); settings.feedbackDir = temporary.path(); settings.includeWindowTitle = false;
        editor.setPreferences(settings); editor.setDocument(document); editor.setPageContext("<b>游戏主页面</b>\n只作页面说明");
        const auto label = editor.findChild<QLabel *>("captureContextLabel"); QVERIFY(label); QCOMPARE(label->textFormat(), Qt::PlainText);
        QCOMPARE(label->property("pageContext").toString(), QString("<b>游戏主页面</b>\n只作页面说明"));
        const auto check = [&](const QJsonObject &value) {
            const auto capture = value["capture"].toObject();
            QVERIFY(!capture.contains("windowTitle")); QCOMPARE(capture["appName"].toString(), QString("game.exe"));
            QCOMPARE(capture["page"].toString(), QString("<b>游戏主页面</b>\n只作页面说明")); QCOMPARE(capture["pageSource"].toString(), QString("agent"));
        };
        check(QJsonDocument::fromJson(editor.agentFeedback(true)).object());
        editor.findChild<QPushButton *>("copyJsonText")->click(); check(clipboardJson().object());
        editor.findChild<QPushButton *>("copyJson")->click(); check(clipboardJson().object());
        const auto project = QJsonDocument::fromJson(editor.projectBytes()).object();
        QCOMPARE(project["capture"].toObject()["windowTitle"].toString(), QString("private@example.com - Editor"));
        const auto path = temporary.filePath("page.edithere"); saveBytes(path, editor.projectBytes());
        QCOMPARE(loadDocument(path).capture, editor.document().capture);
        editor.markFeedbackSubmitted();
        editor.openEmpty();
        QVERIFY(label->text().isEmpty());
        QVERIFY(label->toolTip().isEmpty());
        QVERIFY(label->property("pageContext").toString().isEmpty());
        QVERIFY(!editor.findChild<QPushButton *>("explodeButton")->isEnabled());
        editor.hide();
    }
    void settingsAreAvailableFromTrayWithoutAScreenshot() {
        auto settings = defaultSettings();
        settings.shortcuts["capture"] = {};
        settings.shortcuts["annotate"] = {};
        settings.captureOnStartup = false;
        Controller controller(nullptr, settings);
        controller.start(false);
        QTest::qWait(100);
        for (auto widget : QApplication::topLevelWidgets())
            QVERIFY(!qobject_cast<Overlay *>(widget));
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        QVERIFY(tray && tray->contextMenu());
        auto action = tray->contextMenu()->findChild<QAction *>("traySettings");
        QVERIFY(action);
        bool opened = false;
        QTimer::singleShot(80, &controller, [&] {
            auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            opened = true;
            QVERIFY(!dialog->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
            artifact(*dialog, "settings-shortcuts-light.png");
            auto theme = dialog->findChild<QComboBox *>("themeMode");
            QVERIFY(theme);
            dialog->reject();
        });
        QTimer::singleShot(2500, &controller, [] {
            if (auto dialog = QApplication::activeModalWidget())
                dialog->close();
        });
        action->trigger();
        QTRY_VERIFY(opened);
        QVERIFY(QApplication::activeModalWidget() == nullptr);
    }
    void historySwitchDoesNotUseDetectionFromThePreviousPicture() {
        ScreenFrame frame{"history-generation", {0, 0, 800, 600}, {}, tableShot(), false};
        Overlay overlay(frame);
        overlay.show();
        QImage blank(800, 600, QImage::Format_ARGB32);
        blank.fill(Qt::white);
        // Switch before the original worker can deliver its table detections.
        overlay.showHistoryPicture(blank);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        movePointerTo(overlay, QPoint(330, 210));
        QVERIFY(overlay.hovered());
        QCOMPARE(overlay.hovered()->bounds, blank.rect());
        // Returning to the live frame must detect it again rather than leave no blocks.
        overlay.showHistoryPicture(QImage());
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        movePointerTo(overlay, QPoint(330, 210));
        QVERIFY(overlay.hovered());
        QVERIFY(overlay.hovered()->bounds != frame.image.rect());
    }
    // Annotating a picture that already exists should not have to start with taking a
    // screenshot: the window opens empty and says what it is waiting for, and the
    // picture arrives by being dropped on it.
    void anEmptyAnnotationWindowSaysItIsWaitingForAPicture() {
        Editor editor;
        editor.setPreferences(defaultSettings());
        editor.openEmpty();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        QVERIFY2(!editor.hasDocument(), "the window opens with nothing in it");
        auto *well = editor.findChild<QWidget *>("emptyWell");
        QVERIFY2(well != nullptr, "an empty window has to say so");
        auto *hint = editor.findChild<QLabel *>("emptyHint");
        QVERIFY2(hint != nullptr, "an empty window has to say what it is waiting for");
        QVERIFY2(!hint->text().isEmpty(), "the hint has to actually say something");
        QVERIFY2(well->isVisible(), "an empty window shows the hint");
        {
            // The wrapped hint once asked for a width a hair narrower than its line,
            // and on a scaled display the tail clipped into a second line: the label
            // has to span the well so the line always fits.
            auto *hintLabel = editor.findChild<QLabel *>("emptyHint");
            auto *wellViewport = editor.findChild<QScrollArea *>("imageWell")->viewport();
            QVERIFY2(hintLabel->width() >= hintLabel->sizeHint().width(),
                     qPrintable(QStringLiteral("the hint line fits without wrapping (%1 < %2)")
                                    .arg(hintLabel->width()).arg(hintLabel->sizeHint().width())));
            QVERIFY2(wellViewport->width() - hintLabel->width() >= 0, "the hint lives inside the well");
        }
        // The well has to cover the viewport at the size the window opens with, not
        // the size it had while being constructed: with a stale geometry its button
        // once showed up as a sliver in the corner.
        auto *wellViewport = editor.findChild<QScrollArea *>("imageWell")->viewport();
        QTest::qWait(60);
        QCOMPARE(well->geometry(), QRect(QPoint(0, 0), wellViewport->size()));
        editor.resize(1240, 820);
        QTest::qWait(80);
        QCOMPARE(well->geometry(), QRect(QPoint(0, 0), wellViewport->size()));
        // The drop is not the only way in: the button opens the same file chooser as
        // the tray entry, so the window is usable with nothing to drag into it.
        auto *import = editor.findChild<QPushButton *>("emptyImport");
        QVERIFY2(import != nullptr, "an empty window offers to open a picture");
        QVERIFY2(import->isVisible() && !import->text().isEmpty(),
                 "the button says what it opens");
        bool asked = false;
        QTimer::singleShot(60, &editor, [&] {
            if (auto dialog = QApplication::activeModalWidget()) {
                asked = true;
                dialog->close();
            }
        });
        import->click();
        QVERIFY2(asked, "the button opens the file chooser rather than doing nothing");
        // Once a picture is in it, the hint gets out of the way.
        editor.setDocument(gridDocument());
        QVERIFY(editor.hasDocument());
        QVERIFY2(!well->isVisible(), "the hint is only for a window with no picture");
        // Closing and opening empty again is the same state, not a leftover one.
        editor.openEmpty();
        QVERIFY(!editor.hasDocument());
        QVERIFY(well->isVisible());
        // A picture dropped on the window still arrives: the well covers the whole
        // viewport, so the drop has to keep travelling up to the window itself.
        editor.openEmpty();
        QMimeData data;
        data.setData("PNG", encodePng(gridDocument().image));
        const QPoint at = editor.rect().center();
        QDragEnterEvent entering(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(editor.focusWidget() ? editor.focusWidget() : &editor, &entering);
        QDropEvent dropping(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(well, &dropping);
        QVERIFY2(editor.hasDocument(), "a picture dropped on the empty window lands in it");
        editor.hide();
    }
    void editorPastesImageMimeAndContinuesToLocalFile() {
        if (QGuiApplication::platformName() != "offscreen") QSKIP("Uses an isolated test clipboard.");
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        Editor editor;
        editor.setPreferences(defaultSettings());
        editor.setDocument(gridDocument());
        editor.show();
        QImage image(10, 9, QImage::Format_RGB32);
        image.fill(Qt::red);
        auto *clipboard = QApplication::clipboard();
        auto *encoded = new QMimeData;
        encoded->setData("PNG", encodePng(image));
        clipboard->setMimeData(encoded);
        editor.pasteImage();
        QCOMPARE(editor.document().image.size(), image.size());
        QCOMPARE(editor.document().image.pixelColor(0, 0), QColor(Qt::red));

        image.fill(Qt::blue);
        const auto path = fixture.filePath("alternate.png");
        QVERIFY(image.save(path));
        auto *mixed = new QMimeData;
        mixed->setData("image/png", QByteArray("broken PNG"));
        mixed->setUrls({QUrl("https://example.invalid/not-local.png"), QUrl::fromLocalFile(path)});
        clipboard->setMimeData(mixed);
        editor.pasteImage();
        QCOMPARE(editor.document().image.pixelColor(0, 0), QColor(Qt::blue));

        QImage tall(1, 32768, QImage::Format_RGB32);
        tall.fill(Qt::green);
        auto *limited = new QMimeData;
        limited->setData("image/png", encodePng(tall));
        const auto brokenPath = fixture.filePath("broken.png");
        QFile broken(brokenPath);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        QCOMPARE(broken.write("broken PNG"), 10);
        broken.close();
        limited->setUrls({QUrl::fromLocalFile(brokenPath)});
        clipboard->setMimeData(limited);
        QString message;
        QTimer dismiss;
        connect(&dismiss, &QTimer::timeout, &editor, [&] {
            if (auto box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                message = box->text();
                box->accept();
            }
        });
        dismiss.start(10);
        editor.pasteImage();
        dismiss.stop();
        QCOMPARE(message, QString::fromUtf8(ImageReadError(ImageReadError::DimensionsExceeded).what()));
        QCOMPARE(editor.document().image.pixelColor(0, 0), QColor(Qt::blue));
        clipboard->clear();
    }

    void droppingAnInvalidImagePreservesTheExistingDocument_data() {
        QTest::addColumn<QImage>("image");
        QTest::newRow("empty") << QImage();
        QImage wide(32768, 1, QImage::Format_ARGB32);
        wide.fill(Qt::white);
        QTest::newRow("dimension-limit") << wide;
    }
    void droppingAnInvalidImagePreservesTheExistingDocument() {
        QFETCH(QImage, image);
        Editor editor;
        editor.setPreferences(defaultSettings());
        editor.setDocument(gridDocument());
        editor.show();
        const auto original = editor.document().image;
        QString reported;
        QTimer dismiss;
        connect(&dismiss, &QTimer::timeout, &editor, [&] {
            if (auto box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                reported = box->text();
                box->accept();
            }
        });
        dismiss.start(10);
        QMimeData data;
        data.setImageData(image);
        QDragEnterEvent enter(editor.rect().center(), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&editor, &enter);
        QDropEvent drop(editor.rect().center(), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&editor, &drop);
        dismiss.stop();
        const auto kind = image.isNull() ? ImageReadError::Unreadable : ImageReadError::DimensionsExceeded;
        QCOMPARE(reported, QString::fromUtf8(ImageReadError(kind).what()));
        QVERIFY(!drop.isAccepted());
        QCOMPARE(editor.document().image, original);
        QVERIFY(!editor.hasUnsavedChanges());
        editor.hide();
    }
    // A family asked for by name can be missing on a slimmed-down Windows install,
    // and the digits then fall back into a symbol font (REG-108). Every family the
    // app ends up using has to be one the machine actually has, or none at all.
    void aFontThatIsNotInstalledIsNeverAskedForByName() {
        QVERIFY2(resolveFontFamily({"EditHere Missing Font XYZ"}).isEmpty(),
                 "an unknown family resolves to nothing, not to some other face");
        const QStringList installed = QFontDatabase::families();
        if (!installed.isEmpty()) {
            const QString picked =
                resolveFontFamily({"EditHere Missing Font XYZ", installed.first()});
            QVERIFY2(picked == installed.first(),
                     "the first installed candidate wins over the unknown one");
        }
        applyInterfaceFont();
        const QString family = qApp->font().family();
        QVERIFY2(family.isEmpty() || installed.contains(family, Qt::CaseInsensitive),
                 "the application font names an installed family or leaves it to the platform");
#ifdef Q_OS_LINUX
        if (!QFontDatabase::systemFont(QFontDatabase::GeneralFont).family().isEmpty()) {
            QVERIFY(!latinFontFamily().isEmpty());
            QVERIFY(!cjkFontFamily().isEmpty());
        }
#endif
    }
    void nativePixelZoomMatchesDisplayDensity_data() {
        QTest::addColumn<bool>("exploded");
        QTest::newRow("annotation") << false;
        QTest::newRow("layout") << true;
    }
    void nativePixelZoomMatchesDisplayDensity() {
        QFETCH(bool, exploded);
        Editor editor;
        auto preferences = defaultSettings();
        preferences.fitImageOnOpen = false;
        preferences.regionOcrEnabled = false;
        editor.setPreferences(preferences);
        editor.setDocument(gridDocument());
        auto canvas = editor.canvas();
        auto zoom = editor.findChild<QPushButton *>("imageZoom");
        QVERIFY(zoom);
        QTRY_COMPARE(zoom->text(), QString("100%"));
        QTRY_VERIFY(std::abs(canvas->zoom() * canvas->devicePixelRatioF() - 1) < 1e-9);
        const auto original = editor.document().image;
        const auto png = editor.document().png;
        if (exploded) editor.explode();
        editor.findChild<QPushButton *>("zoomIn")->click();
        QCOMPARE(zoom->text(), QString("120%"));
        zoom->click();
        QVERIFY(canvas->zoom() * canvas->devicePixelRatioF() <= 1.0 + 1e-9);
        zoom->click();
        QCOMPARE(zoom->text(), QString("100%"));
        QVERIFY(std::abs(canvas->zoom() * canvas->devicePixelRatioF() - 1) < 1e-9);
        if (exploded) QCOMPARE(editor.layoutCanvas()->zoom(), canvas->zoom());
        QEvent densityChange(QEvent::DevicePixelRatioChange);
        QApplication::sendEvent(&editor, &densityChange);
        QCoreApplication::processEvents();
        QCOMPARE(zoom->text(), QString("100%"));
        QCOMPARE(editor.document().image, original);
        QCOMPARE(editor.document().png, png);
    }
    void immediateZoomSurvivesOpeningTheDocument() {
        for (bool fitOnOpen : {true, false}) {
            Editor editor;
            auto preferences = defaultSettings();
            preferences.fitImageOnOpen = fitOnOpen;
            editor.setPreferences(preferences);
            editor.setDocument(gridDocument());
            editor.canvas()->zoomRequested(1.4, {120, 100});
            const auto origin = editor.canvas()->pos();
            QCoreApplication::processEvents();
            QCOMPARE(editor.canvas()->zoom(), 1.4);
            QCOMPARE(editor.canvas()->pos(), origin);
        }
    }
    void fittedCanvasTracksTheActualViewport() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1100, 720);
        auto well = editor.findChild<QScrollArea *>("imageWell");
        auto collapse = editor.findChild<QPushButton *>("collapseNotes");
        auto add = editor.findChild<QPushButton *>("addGlobalNote");
        QVERIFY(well && collapse && add);
        const auto centered = [well] {
            const auto rect = well->widget()->geometry();
            const auto view = well->viewport()->rect();
            const auto delta = rect.center() - view.center();
            return view.contains(rect) && qAbs(delta.x()) <= 1 && qAbs(delta.y()) <= 1;
        };
        QTRY_VERIFY(centered());
        const int initialWidth = well->viewport()->width();
        collapse->click();
        QTRY_VERIFY(well->viewport()->width() > initialWidth);
        QTRY_VERIFY(centered());
        // Adding a note reopens the inspector without resizing the top-level window.
        add->click();
        QTRY_COMPARE(well->viewport()->width(), initialWidth);
        QTRY_VERIFY_WITH_TIMEOUT(centered(), 1000);
        const int initialHeight = well->viewport()->height();
        editor.setAgentSession(true);
        QTRY_VERIFY(well->viewport()->height() < initialHeight);
        QTRY_VERIFY_WITH_TIMEOUT(centered(), 1000);
        // A manual zoom must survive the next layout pass, including a queued panel toggle.
        collapse->click();
        editor.canvas()->zoomRequested(1.4, {120, 100});
        const auto origin = editor.canvas()->pos();
        QTRY_VERIFY(well->viewport()->width() > initialWidth);
        QCoreApplication::processEvents();
        QCOMPARE(editor.canvas()->zoom(), 1.4);
        QCOMPARE(editor.canvas()->pos(), origin);
    }
    void fitIncludesBothEndsOfLongScreenshots() {
        QImage image(300, 30000, QImage::Format_RGB32);
        image.fill(Qt::white);
        auto document = fromImage(image, "demo", "long page");
        document.layout = createLayout(image.size(), {});
        Editor editor;
        editor.setDocument(document);
        editor.resize(1080, 600);
        auto well = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(well);
        QCoreApplication::processEvents();
        editor.fit();
        QVERIFY(well->viewport()->rect().contains(editor.canvas()->geometry()));
        QVERIFY(editor.canvas()->height() >= well->viewport()->height() - 40);
        editor.explode();
        QVERIFY(editor.layoutCanvas());
        QCOMPARE(editor.layoutCanvas()->zoom(), editor.canvas()->zoom());
        QVERIFY(well->viewport()->rect().contains(editor.layoutCanvas()->geometry()));
        editor.findChild<QPushButton *>("zoomIn")->click();
        QVERIFY(editor.canvas()->height() > well->viewport()->height());
        editor.fit();
        QVERIFY(well->viewport()->rect().contains(editor.layoutCanvas()->geometry()));
    }
    void defaultPreferencesApplyToNextImageAndExport() {
        Editor editor;
        auto preferences = defaultSettings();
        preferences.defaultTool = Canvas::Rectangle;
        preferences.fitImageOnOpen = false;
        preferences.imageExportMode = ImageExportMode::Embedded;
        editor.setPreferences(preferences);
        editor.setDocument(gridDocument());
        QTest::qWait(100);
        QCOMPARE(editor.canvas()->mode(), Canvas::Rectangle);
        QCOMPARE(editor.canvas()->zoom(), editor.canvas()->nativeZoom());
        bool inspected = false;
        QTimer::singleShot(60, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QVERIFY(!dialog->findChild<QComboBox *>("feedbackImageMode"));
            auto embedded = dialog->findChild<QCheckBox *>("feedbackEmbedImage");
            QVERIFY(embedded && embedded->isChecked());
            inspected = true;
            dialog->reject();
        });
        QTimer::singleShot(2000, &editor, [] {
            if (auto dialog = QApplication::activeModalWidget())
                dialog->close();
        });
        editor.exportJson();
        QVERIFY(inspected);
        preferences.defaultTool = Canvas::Point;
        editor.setPreferences(preferences);
        QCOMPARE(editor.canvas()->mode(), Canvas::Rectangle);
        editor.setDocument(gridDocument());
        QCOMPARE(editor.canvas()->mode(), Canvas::Point);
        editor.hide();
        SettingsDialog dialog(preferences);
        auto tabs = dialog.findChild<QTabWidget *>("settingsTabs");
        QVERIFY(tabs);
        dialog.show();
        tabs->setCurrentIndex(2);
        QTest::qWait(50);
        artifact(dialog, "settings-defaults-light.png");
        dialog.showUpdates();
        QTest::qWait(50);
        artifact(dialog, "settings-updates-light.png");
        auto status = dialog.findChild<QLabel *>("updateStatus");
        QVERIFY(status && status->text().contains("尚未"));
        applyTheme(ThemeMode::Dark);
        artifact(dialog, "settings-updates-dark.png");
        applyTheme(ThemeMode::System);
    }
    void shortcutChangesAndThemesPreserveFeedback() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note note;
        note.point = {120, 105};
        note.comment = "主题切换只改变界面，不改变原图与批注。";
        document.notes.append(note);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        const auto feedback = exportFeedback(editor.document(), true);
        auto keys = defaultSettings().shortcuts;
        keys["point"] = QKeySequence("Q");
        keys["smart"] = {};
        editor.setShortcuts(keys);
        auto point = editor.findChild<QShortcut *>("shortcutAction_point");
        auto smart = editor.findChild<QShortcut *>("shortcutAction_smart");
        QVERIFY(point && smart);
        QVERIFY(!smart->isEnabled());
        QCOMPARE(point->key(), QKeySequence("Q"));
        editor.activateWindow();
        editor.canvas()->setFocus();
        QTRY_VERIFY(editor.isActiveWindow());
        QTest::keyClick(editor.canvas(), Qt::Key_Q);
        QCOMPARE(editor.canvas()->mode(), Canvas::Point);
        QTest::keyClick(editor.canvas(), Qt::Key_R);
        QCOMPARE(editor.canvas()->mode(), Canvas::Rectangle);
        QTest::keyClick(editor.canvas(), Qt::Key_P);
        QCOMPARE(editor.canvas()->mode(), Canvas::Rectangle);
        QTest::keyClick(editor.canvas(), Qt::Key_B);
        QCOMPARE(editor.canvas()->mode(), Canvas::Rectangle);

        applyTheme(ThemeMode::Dark);
        QVERIFY(isDarkTheme());
        QVERIFY(qApp->palette().color(QPalette::Window).lightness() < 80);
        QVERIFY(qApp->palette().color(QPalette::WindowText).lightness() > 170);
        QTest::qWait(40);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        artifact(editor, "editor-dark.png");
        QTimer::singleShot(70, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            artifact(*dialog, "export-dark.png");
            dialog->reject();
        });
        editor.exportJson();
        auto darkSettings = defaultSettings();
        darkSettings.theme = ThemeMode::Dark;
        SettingsDialog settings(darkSettings, &editor);
        settings.show();
        QTest::qWait(40);
        artifact(settings, "settings-dark.png");
        auto tabs = settings.findChild<QTabWidget *>("settingsTabs");
        QVERIFY(tabs);
        tabs->setCurrentIndex(1);
        QTest::qWait(30);
        artifact(settings, "settings-appearance-dark.png");
        settings.hide();
        applyTheme(ThemeMode::Light);
        QVERIFY(!isDarkTheme());
        QVERIFY(qApp->palette().color(QPalette::Window).lightness() > 200);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        editor.hide();
    }

    void pointAndFrame() {
        applyTheme();
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto imageScroll = editor.findChild<QScrollArea *>("imageWell");
        auto notesPanel = editor.findChild<QWidget *>("notesPanel");
        QVERIFY(imageScroll && notesPanel && notesPanel->isVisible());
        QVERIFY(editor.document().notes.isEmpty());
        const QRect originalGeometry = editor.geometry();
        const QSize originalViewport = imageScroll->viewport()->size();
        const QRect originalNotesGeometry = notesPanel->geometry();
        artifact(editor, "empty-notes-layout.png");
        Canvas *canvas = editor.canvas();
        editor.findChild<QPushButton *>("mode_point")->click();
        QPoint target(qRound(200 * canvas->zoom()), qRound(100 * canvas->zoom()));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, target);
        QCOMPARE(editor.document().notes.size(), 1);
        finishInlineNote(editor, "Refine the button spacing. 标题字重调轻，卡片间距保持一致。");
        QCOMPARE(editor.geometry(), originalGeometry);
        QCOMPARE(imageScroll->viewport()->size(), originalViewport);
        QCOMPARE(notesPanel->geometry(), originalNotesGeometry);
        QVERIFY(editor.document().notes.first().comment.startsWith("Refine"));
        QVERIFY((editor.document().notes[0].point - QPoint(200, 100)).manhattanLength() <= 2);

        // Releasing a frame stores its reusable region and immediately focuses an inline draft.
        editor.findChild<QPushButton *>("mode_rect")->click();
        QSignalSpy regions(canvas, &Canvas::regionRequested);
        QPoint start(qRound(400 * canvas->zoom()), qRound(250 * canvas->zoom()));
        QPoint end(qRound(700 * canvas->zoom()), qRound(590 * canvas->zoom()));
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas, end);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, end);
        QCOMPARE(regions.size(), 1);
        QCOMPARE(editor.document().notes.size(), 2);
        QVERIFY(editor.document().layout.has_value());
        auto frameInput = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
        QVERIFY(frameInput);
        QTRY_VERIFY(frameInput->hasFocus());
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        QVERIFY(exportLayoutChanges(*editor.document().layout).isEmpty());
        finishInlineNote(editor, "这一块整体更轻盈，留白更从容。");
        QVERIFY(exportLayoutChanges(*editor.document().layout).isEmpty());
        QVERIFY(!editor.document().notes.last().isPoint);
        QVERIFY(editor.document().notes.last().rect.width() > 290);
        editor.findChild<QPushButton *>("mode_select")->click();
        artifact(editor, "editor.png");
        const auto note = editor.document().notes.last();
        QPoint handle(qRound((note.rect.x() + note.rect.width()) * canvas->zoom()),
                      qRound((note.rect.y() + note.rect.height()) * canvas->zoom()));
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, handle);
        QTest::mouseMove(canvas, handle + QPoint(20, 10));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, handle + QPoint(20, 10));
        QVERIFY(editor.document().notes.last().rect.width() > note.rect.width());
        QTimer::singleShot(80, [this] {
            auto dialog = QApplication::activeModalWidget();
            QVERIFY(dialog);
            artifact(*dialog, "export-dialog.png");
            dialog->close();
        });
        editor.exportJson();
        editor.hide();
    }
    void emptyNoteHintSurvivesSynchronousDocumentChanges() {
        const auto emptyDocument = gridDocument();
        auto annotatedDocument = emptyDocument;
        Note note;
        note.isGlobal = true;
        note.comment = "保留这条全局意见。";
        annotatedDocument.notes.append(note);
        Editor editor;
        editor.setDocument(emptyDocument);

        // Stay in this event-loop turn: deleteLater() must not be needed to keep the hint unique.
        for (int i = 0; i < 3; ++i) {
            editor.setDocument(emptyDocument);
            QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
            QVERIFY(editor.findChild<QLabel *>("emptyNotes")->isVisible());
            editor.setDocument(annotatedDocument);
            QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
            QVERIFY(editor.findChild<QLabel *>("emptyNotes")->isHidden());
        }
        editor.setDocument(emptyDocument);
        QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
        QPointer<QLabel> hint = editor.findChild<QLabel *>("emptyNotes");
        QVERIFY(hint->isVisible());
        QCOMPARE(hint->text(), QString("圈出位置，或添加一条全局意见。"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QTest::qWait(20);
        QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
        QVERIFY(hint && hint->isVisible());
        editor.hide();
    }
    void emptyNoteHintReturnsAfterDraftCancellationAndLastDeletion() {
        Editor editor;
        editor.setDocument(gridDocument());
        QTest::qWait(80);
        auto add = editor.findChild<QPushButton *>("addGlobalNote");
        QVERIFY(add);
        QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
        QPointer<QLabel> hint = editor.findChild<QLabel *>("emptyNotes");
        for (int i = 0; i < 3; ++i) {
            add->click();
            QCOMPARE(editor.document().notes.size(), 1);
            QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
            QVERIFY(hint && hint->isHidden());
            auto draft = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
            QVERIFY(draft);
            // Send Escape synchronously so all refreshes run before deferred widget deletion.
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(draft, &escape);
            QVERIFY(editor.hasDocument() && editor.isVisible());
            QVERIFY(editor.document().notes.isEmpty());
            QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
            QVERIFY(hint && hint->isVisible());
        }

        auto document = gridDocument();
        Note note;
        note.isGlobal = true;
        note.comment = "删除最后一条意见后应恢复空提示。";
        document.notes.append(note);
        editor.setDocument(document);
        QVERIFY(hint && hint->isHidden());
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + note.id);
        QVERIFY(input);
        QPushButton *remove = nullptr;
        for (auto button : input->parentWidget()->findChildren<QPushButton *>())
            if (button->toolTip() == "删除批注") remove = button;
        QVERIFY(remove);
        editor.canvas()->select(note.id);
        remove->click();
        QVERIFY(editor.document().notes.isEmpty());
        QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
        QVERIFY(hint && hint->isVisible());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QTest::qWait(20);
        QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
        QVERIFY(hint && hint->isVisible());
        QVERIFY(editor.findChildren<QWidget *>("noteCard").isEmpty());
        editor.hide();
    }
    void minimizeRestoresDocumentAndLayout() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note note;
        note.isGlobal = true;
        note.comment = "最小化后继续调整当前截图。";
        document.notes.append(note);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto minimize = editor.findChild<QPushButton *>("minimizeWindow");
        auto imageScroll = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(minimize && minimize->isEnabled() && imageScroll);
        QCOMPARE(minimize->isVisible(), hasOwnWindowButtons());
        QCOMPARE(minimize->toolTip(), QString("最小化"));
        editor.explode();
        QPointer<LayoutCanvas> canvas = editor.layoutCanvas();
        QVERIFY(canvas && canvas->isVisible());
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {100, 110}));
        QCOMPARE(canvas->selectionBounds(), QRectF(60, 60, 120, 90));
        canvas->transformSelection(QRectF(440, 60, 120, 90));
        QVERIFY(editor.document().dirty);
        QTest::qWait(30);
        const auto before = editor.document();
        const auto feedback = exportFeedback(before);
        const QRect geometry = editor.geometry();
        const QSize viewport = imageScroll->viewport()->size();
        const QStringList selection = canvas->selected();
        QSignalSpy hiddenToTray(&editor, &Editor::hiddenToTray);

        minimize->click();
        QTRY_VERIFY(editor.isMinimized());
        QVERIFY(editor.hasDocument());
        QCOMPARE(hiddenToTray.count(), 0);
        editor.showNormal();
        editor.activateWindow();
        QTRY_VERIFY(editor.isVisible() && !editor.isMinimized());
        QVERIFY(canvas && editor.layoutCanvas() == canvas && canvas->isVisible());
        QVERIFY(editor.explosionActive());
        QCOMPARE(editor.document().id, before.id);
        QCOMPARE(editor.document().png, before.png);
        QVERIFY(editor.document().notes == before.notes);
        QVERIFY(editor.document().layout == before.layout);
        QCOMPARE(stableFeedback(exportFeedback(editor.document())), stableFeedback(feedback));
        QVERIFY(editor.document().dirty);
        QCOMPARE(canvas->selected(), selection);
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);
        QCOMPARE(hiddenToTray.count(), 0);

        minimize->click();
        QTRY_VERIFY(editor.isMinimized());
        const auto replacement = gridDocument();
        editor.setDocument(replacement);
        QTRY_VERIFY(editor.isVisible() && !editor.isMinimized());
        QCOMPARE(editor.document().id, replacement.id);
        QVERIFY(editor.document().notes.isEmpty());
        QVERIFY(editor.layoutCanvas() == nullptr);
        QCOMPARE(editor.findChildren<QLabel *>("emptyNotes").size(), 1);
        QVERIFY(editor.findChild<QLabel *>("emptyNotes")->isVisible());
        QCOMPARE(hiddenToTray.count(), 0);
        editor.hide();
    }
    void mainHeaderSettingsOpensTheExistingSettingsDialog() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString settingsFile = temporary.filePath("settings.json");
        auto settings = defaultSettings();
        settings.shortcuts["capture"] = {};
        settings.shortcuts["annotate"] = {};
        settings.captureOnStartup = false;
        settings.checkUpdatesOnStartup = false;
        Controller controller(nullptr, settings, settingsFile);
        controller.start(false);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        QVERIFY(tray && tray->contextMenu());
        auto editor = qobject_cast<Editor *>(tray->contextMenu()->parentWidget());
        QVERIFY(editor);
        editor->setDocument(gridDocument());
        editor->resize(1240, 820);
        QTest::qWait(60);
        auto settingsButton = editor->findChild<QPushButton *>("openSettings");
        auto minimize = editor->findChild<QPushButton *>("minimizeWindow");
        auto fullscreen = editor->findChild<QPushButton *>("fullscreenWindow");
        auto close = editor->findChild<QPushButton *>("closeWindow");
        QVERIFY(settingsButton && minimize && fullscreen && close);
        QVERIFY(settingsButton->isVisible() && settingsButton->isEnabled());
        QCOMPARE(settingsButton->toolTip(), QString("设置"));
        // macOS has the traffic lights instead, in the window's top-left corner.
        QCOMPARE(minimize->isVisible(), hasOwnWindowButtons());
        QCOMPARE(fullscreen->isVisible(), hasOwnWindowButtons());
        QCOMPARE(close->isVisible(), hasOwnWindowButtons());
        if (hasOwnWindowButtons()) {
            QVERIFY(minimize->geometry().right() < fullscreen->geometry().left());
            QVERIFY(fullscreen->geometry().right() < close->geometry().left());
        }
        const auto before = exportFeedback(editor->document(), true);
        QSignalSpy requested(editor, &Editor::settingsRequested);
        int opened = 0;
        auto inspectSettings = [&] {
            auto dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto tabs = dialog->findChild<QTabWidget *>("settingsTabs");
            QVERIFY(tabs);
            QCOMPARE(tabs->currentIndex(), 0);
            QVERIFY(!dialog->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
            ++opened;
            dialog->reject();
        };
        QTimer::singleShot(60, &controller, inspectSettings);
        QTimer::singleShot(2000, &controller, [] {
            if (auto modal = QApplication::activeModalWidget()) modal->close();
        });
        settingsButton->click();
        QCOMPARE(opened, 1);
        QCOMPARE(requested.count(), 1);
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        QCOMPARE(stableFeedback(exportFeedback(editor->document(), true)), stableFeedback(before));
        QVERIFY(!QFileInfo::exists(settingsFile));

        QTimer::singleShot(60, &controller, [&] {
            auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            auto action = menu->findChild<QAction *>("editorSettings");
            menu->close();
            QVERIFY(action && action->isEnabled());
            QTimer::singleShot(60, &controller, inspectSettings);
            action->trigger();
        });
        QTimer::singleShot(2000, &controller, [] {
            if (auto popup = QApplication::activePopupWidget()) popup->close();
            if (auto modal = QApplication::activeModalWidget()) modal->close();
        });
        QTest::mouseClick(editor->canvas(), Qt::RightButton, Qt::NoModifier, QPoint(40, 40));
        QCOMPARE(opened, 2);
        QCOMPARE(requested.count(), 2);
        QCOMPARE(stableFeedback(exportFeedback(editor->document(), true)), stableFeedback(before));
        QVERIFY(!QFileInfo::exists(settingsFile));
        artifact(*editor, "main-header-controls.png");
        editor->hide();
    }
    void windowsEditorPaintsItsWholeSurfaceAfterMoveAndResize() {
#ifdef Q_OS_WIN
        Editor editor;
        editor.openEmpty();
        for (auto screen : QGuiApplication::screens()) {
            editor.move(screen->availableGeometry().topLeft() + QPoint(12, 12));
            for (const QSize size : {QSize(900, 580), QSize(1120, 700)}) {
                editor.resize(size);
                QTest::qWait(80);
                const auto image = editor.grab().toImage();
                QVERIFY(!image.isNull());
                QCOMPARE(image.size(), (QSizeF(editor.size()) * image.devicePixelRatio()).toSize());
                // The old layered surface left transparent pixels, including the
                // rounded corners. Every output pixel now has a painted background.
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x)
                        if (image.pixelColor(x, y).alpha() != 255)
                            QFAIL(qPrintable(QString("Unpainted editor pixel at %1,%2").arg(x).arg(y)));
                QVERIFY(editor.findChild<QPushButton *>("openSettings")->isVisible());
                QVERIFY(editor.findChild<QPushButton *>("closeWindow")->isVisible());
            }
        }
        artifact(editor, "editor-window-surface.png");
#else
        QSKIP("Windows uses the opaque editor surface; other desktops keep translucent corners");
#endif
    }
    void titleBarDoubleClickMaximizesAndRestoresWithoutChangingTheDocument() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1000, 650);
        auto bar = editor.findChild<QWidget *>("editorTitleBar");
        QVERIFY(bar);
        QTest::qWait(60);
        const auto geometry = editor.geometry();
        const auto feedback = exportFeedback(editor.document(), true);
        // Use the brand label too: unhandled label clicks must reach the bar.
        auto brand = editor.findChild<QLabel *>("brand");
        QVERIFY(brand);
        // QWidget's mouseDClick sends the double-click press only. Release each
        // button so this test cannot leave Qt Test's shared mouse state held.
        QTest::mouseDClick(brand, Qt::LeftButton);
        QTest::mouseRelease(brand, Qt::LeftButton);
        QTRY_VERIFY(editor.isMaximized());
        QTest::mouseDClick(bar, Qt::RightButton, Qt::NoModifier, QPoint(4, 4));
        QTest::mouseRelease(bar, Qt::RightButton, Qt::NoModifier, QPoint(4, 4));
        QVERIFY(editor.isMaximized());
        QTest::mouseDClick(bar, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QTRY_VERIFY(!editor.isMaximized());
        QTRY_COMPARE(editor.geometry(), geometry);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        editor.showFullScreen();
        QTRY_VERIFY(editor.isFullScreen());
        QTest::mouseDClick(bar, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        QVERIFY(editor.isFullScreen());
        editor.hide();

        // Capture toolbar bars are movable tools, not maximizable editor chrome.
        QWidget tool;
        DragBar toolBar(&tool);
        toolBar.resize(200, 42);
        tool.show();
        QTest::mouseDClick(&toolBar, Qt::LeftButton);
        QTest::mouseRelease(&toolBar, Qt::LeftButton);
        QVERIFY(!tool.isMaximized());
    }
    void windowControlsFollowThePlatformConvention() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1000, 650);
        QTest::qWait(60);
        auto bar = editor.findChild<QWidget *>("editorTitleBar");
        auto brand = editor.findChild<QLabel *>("brand");
        auto minimize = editor.findChild<QPushButton *>("minimizeWindow");
        auto fullscreen = editor.findChild<QPushButton *>("fullscreenWindow");
        auto close = editor.findChild<QPushButton *>("closeWindow");
        auto settings = editor.findChild<QPushButton *>("openSettings");
        QVERIFY(bar && brand && minimize && fullscreen && close && settings);
        // macOS: the system title bar keeps close, minimize and zoom as the traffic
        // lights, so no editor-drawn window buttons remain in the bar's top right.
        QCOMPARE(minimize->isVisible(), hasOwnWindowButtons());
        QCOMPARE(fullscreen->isVisible(), hasOwnWindowButtons());
        QCOMPARE(close->isVisible(), hasOwnWindowButtons());
        QCOMPARE(brand->mapTo(&editor, QPoint()).x(), 15);
        const QRect tools(settings->mapTo(bar, QPoint()), settings->size());
        QVERIFY(bar->rect().contains(tools));
        QVERIFY(brand->x() + brand->width() <= tools.left());
        editor.hide();
    }
    void pasteIntoEmptyEditorAcceptsImagesAndLocalImageFiles() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QImage picture(64, 48, QImage::Format_ARGB32);
        picture.fill(Qt::red);
        const auto first = QUrl::fromLocalFile(directory.filePath("图片 1.png"));
        const auto second = QUrl::fromLocalFile(directory.filePath("picture 2.png"));
        QVERIFY(picture.save(first.toLocalFile()));
        QVERIFY(picture.save(second.toLocalFile()));

        Editor editor;
        editor.openEmpty();
        QTRY_VERIFY(editor.isActiveWindow());
        auto paste = [&] { QTest::keySequence(&editor, QKeySequence(QKeySequence::Paste)); };
        auto copyFiles = [](const QList<QUrl> &urls) {
            auto *data = new QMimeData;
            data->setUrls(urls);
            QApplication::clipboard()->setMimeData(data);
        };
        copyFiles({QUrl("https://example.invalid/image.png")});
        paste();
        QVERIFY(!editor.hasDocument());
        copyFiles({first});
        paste();
        QCOMPARE(editor.document().image, picture);
        QVERIFY(!editor.hasImageSet());
        editor.openEmpty();

        copyFiles({first, second});
        paste();
        QVERIFY(editor.hasImageSet());
        QCOMPARE(editor.document().image, picture);
        editor.openEmpty();

        QApplication::clipboard()->setImage(picture);
        paste();
        QVERIFY(!editor.hasImageSet());
        QCOMPARE(editor.document().image, picture);
    }
    void wheelZoomUsesFinerStepsOnMacOS() {
        auto factor = [](int pixels, int angle, Qt::ScrollPhase phase) {
            const QWheelEvent event({}, {}, {0, pixels}, {0, angle}, Qt::NoButton, Qt::NoModifier, phase, false);
            return wheelZoomFactor(event);
        };
        QCOMPARE(factor(0, 0, Qt::ScrollEnd), 1.0);
#ifdef Q_OS_MACOS
        const double small = factor(2, 120, Qt::ScrollUpdate);
        QVERIFY(small > 1.0 && small < 1.01);
        QVERIFY(qAbs(small * factor(-2, -120, Qt::ScrollUpdate) - 1.0) < 1e-8);
        QCOMPARE(factor(0, 120, Qt::NoScrollPhase), 1.06);
        QCOMPARE(factor(240, 720, Qt::ScrollUpdate), 1.06);
        QCOMPARE(factor(40, 120, Qt::ScrollMomentum), 1.0);
#else
        QCOMPARE(factor(2, 120, Qt::ScrollUpdate), 1.12);
        QCOMPARE(factor(0, -120, Qt::NoScrollPhase), 1 / 1.12);
#endif
    }
    void windowsTitleBarButtonMaximizesWithinWorkArea() {
#ifdef Q_OS_WIN
        Editor editor;
        editor.openEmpty();
        auto button = editor.findChild<QPushButton *>("fullscreenWindow");
        QVERIFY(button && button->isVisible());
        const QRect originalGeometry = editor.geometry();
        button->click();
        QTRY_VERIFY(editor.isMaximized());
        QVERIFY(!editor.isFullScreen());
        if (QGuiApplication::platformName() == "windows")
            QTRY_COMPARE(editor.geometry(), editor.screen()->availableGeometry());
        QCOMPARE(button->toolTip(), QString("还原窗口"));
        button->click();
        QTRY_VERIFY(!editor.isMaximized());
        QTRY_COMPARE(editor.geometry(), originalGeometry);
        QCOMPARE(button->toolTip(), QString("最大化"));
#else
        QSKIP("The Windows title bar has a dedicated maximize action.");
#endif
    }
    void windowsTitleBarRestoresAfterWindowIsReopened_data() {
        QTest::addColumn<QString>("transition");
        QTest::addColumn<bool>("doubleClick");
        QTest::newRow("hidden") << QString("hidden") << false;
        QTest::newRow("minimized") << QString("minimized") << false;
        QTest::newRow("fullscreen") << QString("fullscreen") << false;
        QTest::newRow("hidden-double-click") << QString("hidden") << true;
    }
    void windowsTitleBarRestoresAfterWindowIsReopened() {
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() != "windows") QSKIP("Requires the native Windows window state.");
        QFETCH(QString, transition);
        QFETCH(bool, doubleClick);
        Editor editor;
        editor.openEmpty();
        const QRect workArea = editor.screen()->availableGeometry();
        if (workArea.width() < 900 || workArea.height() < 650) QSKIP("Requires room for a smaller normal window.");
        editor.setGeometry(QRect(workArea.topLeft() + QPoint(40, 50), QSize(850, 550)));
        QVERIFY(QTest::qWaitForWindowExposed(&editor));
        auto button = editor.findChild<QPushButton *>("fullscreenWindow");
        QVERIFY(button && button->isVisible());
        const QRect originalGeometry = editor.geometry();
        QTest::mouseClick(button, Qt::LeftButton);
        QTRY_VERIFY(editor.isMaximized());
        QTRY_COMPARE(editor.geometry(), workArea);

        if (transition == "fullscreen") {
            editor.activateWindow();
            QTRY_VERIFY(editor.isActiveWindow());
            QTest::keyClick(&editor, Qt::Key_F11);
            QTRY_VERIFY(editor.isFullScreen());
            QTest::mouseClick(button, Qt::LeftButton);
            QTRY_VERIFY(!editor.isFullScreen());
        } else {
            if (transition == "hidden") {
                editor.hide();
                QVERIFY(!editor.isVisible());
            } else {
                editor.showMinimized();
                QTRY_VERIFY(editor.isMinimized());
            }
            editor.openEmpty();
        }
        QTRY_VERIFY(editor.isVisible() && !editor.isMinimized() && editor.isMaximized());
        QTRY_COMPARE(editor.geometry(), workArea);
        if (doubleClick) {
            auto *bar = editor.findChild<QWidget *>("editorTitleBar");
            QVERIFY(bar);
            QTest::mouseDClick(bar, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
            QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, QPoint(4, 4));
        } else {
            QTest::mouseClick(button, Qt::LeftButton);
        }
        QTRY_VERIFY(!editor.isMaximized());
        QTRY_COMPARE(editor.geometry(), originalGeometry);
#else
        QSKIP("Requires Windows.");
#endif
    }
    void fullscreenPreservesTheEditingSession_data() {
        QTest::addColumn<bool>("explosion");
        QTest::addColumn<bool>("maximized");
        QTest::newRow("annotation-normal") << false << false;
        QTest::newRow("explosion-normal") << true << false;
        QTest::newRow("annotation-maximized") << false << true;
        QTest::newRow("explosion-maximized") << true << true;
    }
    void fullscreenPreservesTheEditingSession() {
        QFETCH(bool, explosion);
        QFETCH(bool, maximized);
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note note;
        note.isGlobal = true;
        note.comment = "全屏前后的布局和意见保持一致。";
        document.notes.append(note);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1100, 720);
        if (maximized) editor.showMaximized();
        QTest::qWait(60);
        if (maximized) QTRY_VERIFY(editor.isMaximized());
        if (explosion) {
            editor.explode();
            auto canvas = editor.layoutCanvas();
            QVERIFY(canvas && canvas->isVisible());
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {100, 110}));
            canvas->transformSelection(QRectF(440, 60, 120, 90));
        }
        auto plus = toolButton(editor, "放大");
        auto fullscreen = editor.findChild<QPushButton *>("fullscreenWindow");
        auto imageScroll = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(plus && fullscreen && imageScroll);
        for (int i = 0; editor.canvas()->zoom() < 2.0 && i < 16; ++i) plus->click();
        QTest::qWait(30);
        auto horizontal = imageScroll->horizontalScrollBar();
        auto vertical = imageScroll->verticalScrollBar();
        QVERIFY(horizontal->maximum() > 240 && vertical->maximum() > 200);
        horizontal->setValue(240);
        vertical->setValue(200);
        const QPoint offsets(horizontal->value(), vertical->value());
        const QRect geometry = editor.geometry();
        const auto before = editor.document();
        const auto feedback = exportFeedback(before, true);
        const double zoom = editor.canvas()->zoom();
        QPointer<LayoutCanvas> layoutCanvas = editor.layoutCanvas();
        const QStringList selection = layoutCanvas ? layoutCanvas->selected() : QStringList();
        QSignalSpy hiddenToTray(&editor, &Editor::hiddenToTray);
#ifdef Q_OS_WIN
        const QString normalLabel = maximized ? QString("还原窗口") : QString("最大化");
        const bool checkedInWindowedMode = maximized;
        editor.activateWindow();
        QTRY_VERIFY(editor.isActiveWindow());
        const auto enterFullscreen = [&] { QTest::keyClick(&editor, Qt::Key_F11); };
#else
        const QString normalLabel = "全屏";
        const bool checkedInWindowedMode = false;
        const auto enterFullscreen = [&] { fullscreen->click(); };
#endif
        QCOMPARE(fullscreen->toolTip(), normalLabel);

        enterFullscreen();
        QTRY_VERIFY(editor.isFullScreen());
        QVERIFY(fullscreen->isChecked());
        QCOMPARE(fullscreen->isVisible(), hasOwnWindowButtons());
        QCOMPARE(fullscreen->toolTip(), QString("退出全屏"));
        QVERIFY(editor.findChild<QPushButton *>("openSettings")->isVisible());
        QCOMPARE(editor.findChild<QPushButton *>("closeWindow")->isVisible(), hasOwnWindowButtons());
        QCOMPARE(editor.canvas()->zoom(), zoom);
        QCOMPARE(editor.explosionActive(), explosion);
        QVERIFY(!editor.windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        if (explosion) {
            QVERIFY(layoutCanvas && editor.layoutCanvas() == layoutCanvas);
            QCOMPARE(layoutCanvas->zoom(), zoom);
            QCOMPARE(layoutCanvas->selected(), selection);
        }
        horizontal->setValue(0);
        vertical->setValue(0);
        fullscreen->click();
        QTRY_VERIFY(!editor.isFullScreen());
        QTRY_COMPARE(editor.isMaximized(), maximized);
        if (!maximized) QTRY_COMPARE(editor.geometry(), geometry);
        QTRY_COMPARE(QPoint(horizontal->value(), vertical->value()), offsets);
        QCOMPARE(fullscreen->isChecked(), checkedInWindowedMode);
        QCOMPARE(fullscreen->toolTip(), normalLabel);
        QCOMPARE(editor.canvas()->zoom(), zoom);
        QVERIFY(editor.document().layout == before.layout);
        QVERIFY(editor.document().notes == before.notes);
        QCOMPARE(editor.document().dirty, before.dirty);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        QCOMPARE(hiddenToTray.count(), 0);

        enterFullscreen();
        QTRY_VERIFY(editor.isFullScreen());
        editor.activateWindow();
        QTRY_VERIFY(editor.isActiveWindow());
        if (!explosion && !maximized) {
            // Escape belongs to the active guide or note editor before the window control.
            editor.showGuide();
            auto next = editor.findChild<QPushButton *>("guideNext");
            QVERIFY(next && editor.guideActive());
            QTest::keyClick(next, Qt::Key_Escape);
            QVERIFY(!editor.guideActive() && editor.isFullScreen());
            auto add = editor.findChild<QPushButton *>("addGlobalNote");
            QVERIFY(add);
            add->click();
            auto input = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
            QVERIFY(input);
            QTRY_VERIFY(input->hasFocus());
            QTest::keyClick(input, Qt::Key_Escape);
            QVERIFY(editor.isFullScreen());
            QTRY_COMPARE(editor.document().notes.size(), before.notes.size());
            artifact(editor, "fullscreen-annotation.png");
        }
        QWidget *surface = explosion ? static_cast<QWidget *>(editor.layoutCanvas())
                                     : static_cast<QWidget *>(editor.canvas());
        surface->setFocus();
        QTest::keyClick(surface, Qt::Key_Escape);
        QTRY_VERIFY(!editor.isFullScreen());
        QTRY_COMPARE(editor.isMaximized(), maximized);
        QTRY_COMPARE(QPoint(horizontal->value(), vertical->value()), offsets);
        QCOMPARE(editor.explosionActive(), explosion);
        QCOMPARE(editor.document().id, before.id);
        QCOMPARE(editor.document().png, before.png);
        QVERIFY(editor.document().layout == before.layout);
        QVERIFY(editor.document().notes == before.notes);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        QCOMPARE(hiddenToTray.count(), 0);
        QVERIFY(editor.isVisible() && editor.hasDocument());
        editor.hide();
    }
    void middleDraggingPansTheImageWithoutEditing_data() {
        QTest::addColumn<bool>("explosion");
        QTest::addColumn<bool>("blankViewport");
        QTest::addColumn<bool>("fitted");
        for (bool explosion : {false, true})
            for (bool blank : {false, true})
                for (bool fitted : {false, true}) {
                    const QByteArray name = QByteArray(explosion ? "explosion" : "annotation") +
                        (blank ? "-blank-viewport" : "-canvas") + (fitted ? "-fitted" : "-zoomed");
                    QTest::newRow(name.constData()) << explosion << blank << fitted;
                }
    }
    void middleDraggingPansTheImageWithoutEditing() {
        QFETCH(bool, explosion);
        QFETCH(bool, blankViewport);
        QFETCH(bool, fitted);
        auto document = gridDocument();
        if (blankViewport) {
            QImage image(1600, 80, QImage::Format_ARGB32);
            image.fill(QColor("#f3f4f7"));
            document = fromImage(image, "demo", "宽图画布留白");
            document.candidates.append({QRect(60, 10, 120, 50), manualTarget()});
        }
        document.layout = createLayout(document.image.size(), document.candidates);
        Note note;
        note.isGlobal = true;
        note.comment = "拖动视野不会改变组件位置。";
        document.notes.append(note);
        Editor editor;
        auto preferences = defaultSettings();
        preferences.fitImageOnOpen = false;
        editor.setPreferences(preferences);
        editor.setDocument(document);
        editor.resize(1100, 720);
        QTest::qWait(60);
        if (explosion) {
            editor.explode();
            auto canvas = editor.layoutCanvas();
            QVERIFY(canvas);
            const QPointF target = blankViewport ? QPointF(100, 35) : QPointF(100, 110);
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, target));
            QVERIFY(!canvas->selected().isEmpty());
        }
        auto plus = toolButton(editor, "放大");
        auto scroll = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(plus && scroll);
        if (fitted) editor.fit();
        else for (int i = 0; editor.canvas()->zoom() < 2.0 && i < 16; ++i) plus->click();
        QTest::qWait(30);
        auto horizontal = scroll->horizontalScrollBar();
        auto vertical = scroll->verticalScrollBar();
        QWidget *canvas = explosion ? static_cast<QWidget *>(editor.layoutCanvas())
                                    : static_cast<QWidget *>(editor.canvas());
        QCOMPARE(scroll->widget(), canvas);
        if (!fitted) {
            horizontal->setValue(240);
            if (!blankViewport) vertical->setValue(200);
        } else {
            QVERIFY(canvas->width() <= scroll->viewport()->width());
            QVERIFY(canvas->height() <= scroll->viewport()->height());
        }
        const QPoint beforeOffset(horizontal->value(), vertical->value());
        const QPoint beforePosition = canvas->pos();
        const QRect geometry = editor.geometry();
        const auto before = editor.document();
        const auto feedback = exportFeedback(before, true);
        const double zoom = editor.canvas()->zoom();
        const QStringList selection = explosion ? editor.layoutCanvas()->selected() : QStringList(editor.canvas()->selected());
        QWidget *surface = blankViewport ? scroll->viewport() : canvas;
        const QPoint viewportPosition = blankViewport ? QPoint(140, scroll->viewport()->height() - 20)
                                                      : QPoint(160, 160);
        const QPoint start = scroll->viewport()->mapToGlobal(viewportPosition);
        if (blankViewport) QVERIFY(!canvas->rect().contains(canvas->mapFromGlobal(start)));
        else QVERIFY(canvas->rect().contains(canvas->mapFromGlobal(start)));
        auto mouse = [&](QEvent::Type type, const QPoint &global, Qt::MouseButton button,
                         Qt::MouseButtons buttons) {
            QMouseEvent event(type, QPointF(surface->mapFromGlobal(global)), QPointF(global),
                              button, buttons, Qt::NoModifier);
            QApplication::sendEvent(surface, &event);
        };
        mouse(QEvent::MouseButtonPress, start, Qt::MiddleButton, Qt::MiddleButton);
        // Continue the same gesture until the entire image has passed every viewport edge.
        const int farX = canvas->width() + scroll->viewport()->width() + 300;
        const int farY = canvas->height() + scroll->viewport()->height() + 300;
        const QVector<QPoint> offsets{{farX, 0}, {-farX, 0}, {0, farY}, {0, -farY}, {130, -85}};
        for (const QPoint &offset : offsets) {
            mouse(QEvent::MouseMove, start + offset, Qt::NoButton, Qt::MiddleButton);
            QTRY_COMPARE(canvas->pos(), beforePosition + offset);
            QCOMPARE(QPoint(horizontal->value(), vertical->value()), beforeOffset - offset);
            if (offset.x() == farX) QVERIFY(canvas->geometry().left() > scroll->viewport()->width());
            if (offset.x() == -farX) QVERIFY(canvas->geometry().right() < 0);
            if (offset.y() == farY) QVERIFY(canvas->geometry().top() > scroll->viewport()->height());
            if (offset.y() == -farY) QVERIFY(canvas->geometry().bottom() < 0);
        }
        const QPoint finalOffset = offsets.last();
        mouse(QEvent::MouseButtonRelease, start + finalOffset, Qt::MiddleButton, Qt::NoButton);
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(editor.canvas()->zoom(), zoom);
        QCOMPARE(editor.explosionActive(), explosion);
        QCOMPARE(explosion ? editor.layoutCanvas()->selected() : QStringList(editor.canvas()->selected()), selection);
        QCOMPARE(editor.document().dirty, before.dirty);
        QVERIFY(editor.document().layout == before.layout);
        QVERIFY(editor.document().notes == before.notes);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        // Releasing the middle button must end the pan, including on empty viewport space.
        mouse(QEvent::MouseMove, start + finalOffset + QPoint(30, 20), Qt::NoButton, Qt::NoButton);
        QCOMPARE(canvas->pos(), beforePosition + finalOffset);
        QCOMPARE(editor.geometry(), geometry);

        const QPoint pannedPosition = canvas->pos();
        editor.explode();
        QCOMPARE(scroll->widget()->pos(), pannedPosition);
        QCOMPARE(editor.canvas()->zoom(), zoom);
        editor.explode();
        QCOMPARE(scroll->widget(), canvas);
        QCOMPARE(canvas->pos(), pannedPosition);
        QCOMPARE(editor.canvas()->zoom(), zoom);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        QCOMPARE(editor.document().dirty, before.dirty);
        editor.fit();
        QTRY_VERIFY(qAbs(canvas->geometry().center().x() - scroll->viewport()->rect().center().x()) <= 1);
        QTRY_VERIFY(qAbs(canvas->geometry().center().y() - scroll->viewport()->rect().center().y()) <= 1);
        QVERIFY(canvas->width() <= scroll->viewport()->width());
        QVERIFY(canvas->height() <= scroll->viewport()->height());
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        editor.hide();
    }
    void wheelZoomKeepsThePixelUnderThePointer_data() {
        QTest::addColumn<bool>("explosion");
        QTest::addColumn<bool>("blankViewport");
        QTest::addColumn<int>("modifier");
        for (bool explosion : {false, true})
            for (bool blank : {false, true})
                for (int modifier : {int(Qt::NoModifier), int(Qt::ControlModifier), int(Qt::MetaModifier)}) {
                    const QByteArray name = QByteArray(explosion ? "explosion" : "annotation") +
                        (blank ? "-blank-viewport" : "-canvas") +
                        (modifier == Qt::ControlModifier ? "-ctrl" : modifier == Qt::MetaModifier ? "-meta" : "-plain");
                    QTest::newRow(name.constData()) << explosion << blank << modifier;
                }
    }
    void wheelZoomKeepsThePixelUnderThePointer() {
        QFETCH(bool, explosion);
        QFETCH(bool, blankViewport);
        QFETCH(int, modifier);
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1100, 720);
        QTest::qWait(60);
        if (explosion) {
            editor.explode();
            auto layout = editor.layoutCanvas();
            QVERIFY(layout);
            QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 110}));
            QVERIFY(!layout->selected().isEmpty());
        }
        editor.fit();
        QTest::qWait(30);
        auto scroll = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(scroll);
        QWidget *canvas = explosion ? static_cast<QWidget *>(editor.layoutCanvas())
                                    : static_cast<QWidget *>(editor.canvas());
        QCOMPARE(scroll->widget(), canvas);
        // Start with an off-center camera: anchored zoom must preserve a deliberate pan.
        const QPoint start = canvas->mapToGlobal(canvas->rect().center());
        auto mouse = [&](QEvent::Type type, const QPoint &global, Qt::MouseButton button,
                         Qt::MouseButtons buttons) {
            QMouseEvent event(type, QPointF(canvas->mapFromGlobal(global)), QPointF(global),
                              button, buttons, Qt::NoModifier);
            QApplication::sendEvent(canvas, &event);
        };
        mouse(QEvent::MouseButtonPress, start, Qt::MiddleButton, Qt::MiddleButton);
        mouse(QEvent::MouseMove, start + QPoint(85, -45), Qt::NoButton, Qt::MiddleButton);
        mouse(QEvent::MouseButtonRelease, start + QPoint(85, -45), Qt::MiddleButton, Qt::NoButton);
        const double initialZoom = editor.canvas()->zoom();
        const QPoint initialPosition = canvas->pos();
        // Plain wheel uses empty image content; modifiers must zoom even over a selected component.
        const QPointF imagePoint = modifier == Qt::NoModifier ? QPointF(650.25, 450.75) : QPointF(100.25, 110.75);
        const QPointF cursor = blankViewport ? QPointF(8.25, 8.75)
            : QPointF(canvas->pos()) + imagePoint * initialZoom;
        QVERIFY(scroll->viewport()->rect().contains(cursor.toPoint()));
        if (blankViewport) QVERIFY(!QRectF(canvas->geometry()).contains(cursor));
        else QVERIFY(QRectF(canvas->geometry()).contains(cursor));
        const QPointF anchoredPixel = (cursor - QPointF(canvas->pos())) / initialZoom;
        const auto before = editor.document();
        const auto feedback = exportFeedback(before, true);
        const QStringList selection = explosion ? editor.layoutCanvas()->selected() : QStringList(editor.canvas()->selected());
        const QRect geometry = editor.geometry();
        bool largerThanViewport = false;
        for (int cycle = 0; cycle < 2; ++cycle) {
            for (int step = 0; step < 16; ++step) {
                QWidget *surface = blankViewport ? scroll->viewport() : canvas;
                const QPointF local = blankViewport ? cursor : cursor - QPointF(canvas->pos());
                const QPointF global = QPointF(scroll->viewport()->mapToGlobal(QPoint())) + cursor;
                const double oldZoom = editor.canvas()->zoom();
                QWheelEvent event(local, global, QPoint(), QPoint(0, step < 8 ? 120 : -120),
                                  Qt::NoButton, Qt::KeyboardModifiers(modifier), Qt::NoScrollPhase, false);
                QApplication::sendEvent(surface, &event);
                const double newZoom = editor.canvas()->zoom();
                if (step < 8) QVERIFY(newZoom > oldZoom);
                else QVERIFY(newZoom < oldZoom);
                const QPointF mapped = QPointF(canvas->pos()) + anchoredPixel * newZoom;
                QVERIFY2(qAbs(mapped.x() - cursor.x()) <= 1.2 && qAbs(mapped.y() - cursor.y()) <= 1.2,
                         qPrintable(QString("Cursor anchor drifted: expected (%1, %2), actual (%3, %4)")
                             .arg(cursor.x()).arg(cursor.y()).arg(mapped.x()).arg(mapped.y())));
                largerThanViewport |= canvas->width() > scroll->viewport()->width() &&
                                      canvas->height() > scroll->viewport()->height();
                if (explosion) QCOMPARE(editor.layoutCanvas()->zoom(), newZoom);
            }
            QVERIFY(qAbs(editor.canvas()->zoom() - initialZoom) < 1e-9);
            QVERIFY((canvas->pos() - initialPosition).manhattanLength() <= 2);
        }
        QVERIFY(largerThanViewport);
        QCOMPARE(editor.explosionActive(), explosion);
        QCOMPARE(explosion ? editor.layoutCanvas()->selected() : QStringList(editor.canvas()->selected()), selection);
        QCOMPARE(editor.document().dirty, before.dirty);
        QVERIFY(editor.document().layout == before.layout);
        QVERIFY(editor.document().notes == before.notes);
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        QCOMPARE(editor.geometry(), geometry);
        editor.hide();
    }
    void controllerActivationRestoresMinimizedDocument() {
        auto settings = defaultSettings();
        settings.shortcuts["capture"] = {};
        settings.shortcuts["annotate"] = {};
        settings.captureOnStartup = false;
        settings.checkUpdatesOnStartup = false;
        Controller controller(nullptr, settings);
        controller.start(false);
        auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
        QVERIFY(tray && tray->contextMenu());
        auto editor = qobject_cast<Editor *>(tray->contextMenu()->parentWidget());
        QVERIFY(editor);
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        document.layout->pieces[0].destination.moveLeft(440);
        document.dirty = true;
        Note note;
        note.isGlobal = true;
        note.comment = "恢复窗口后保留未保存的意见和布局。";
        document.notes.append(note);
        editor->setDocument(document);
        QTest::qWait(30);
        auto minimize = editor->findChild<QPushButton *>("minimizeWindow");
        QVERIFY(minimize);
        QCOMPARE(minimize->isVisible(), hasOwnWindowButtons());
        QSignalSpy hiddenToTray(editor, &Editor::hiddenToTray);
        minimize->click();
        QTRY_VERIFY(editor->isMinimized());
        controller.activate();
        QTRY_VERIFY(editor->isVisible() && !editor->isMinimized());
        QCOMPARE(editor->document().id, document.id);
        QCOMPARE(editor->document().png, document.png);
        QVERIFY(editor->document().notes == document.notes);
        QVERIFY(editor->document().layout == document.layout);
        QVERIFY(editor->document().dirty);
        QCOMPARE(hiddenToTray.count(), 0);
        editor->hide();
    }
    void existingNoteHistoryTracksRealChangesOnly() {
        auto document = gridDocument();
        Note note;
        note.isGlobal = true;
        note.comment = "Original";
        note.updatedAt = "2025-01-01T00:00:00.000Z";
        document.notes = {note};
        Editor editor;
        editor.setDocument(document);
        auto *input = editor.findChild<QPlainTextEdit *>("noteText_" + note.id);
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        QVERIFY(input && undo && redo);
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
        input->setFocus();
        input->setPlainText("New comment");
        QVERIFY(undo->isEnabled());
        undo->click();
        QCOMPARE(editor.document().notes, document.notes);
        QCOMPARE(input->toPlainText(), note.comment);
        QVERIFY(redo->isEnabled());
        editor.markFeedbackSubmitted();

        input->setPlainText("Temporary text");
        QVERIFY(undo->isEnabled() && !redo->isEnabled());
        input->setPlainText("  Original  ");
        QVERIFY(!undo->isEnabled() && redo->isEnabled());
        QVERIFY(!editor.hasUnsavedChanges());
        QCOMPARE(editor.document().notes, document.notes);
        redo->click();
        QCOMPARE(editor.document().notes.first().comment, "New comment");
        QCOMPARE(input->toPlainText(), QString("New comment"));
        QVERIFY(editor.document().notes.first().updatedAt != note.updatedAt);
    }
    void deletingStickerRemovesLayerFromSavedProjectAndUndoRestoresIt() {
        const auto doc = documentWithSticker();
        Editor editor;
        editor.setDocument(doc);
        auto *remove = editor.findChild<QShortcut *>("shortcutAction_delete");
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        QVERIFY(remove && undo && redo);
        editor.canvas()->select(doc.notes.first().id);
        remove->activated();
        QVERIFY(editor.document().notes.isEmpty());
        QVERIFY(editor.document().embeddedImages.isEmpty());
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto path = folder.filePath("without-sticker.edithere");
        saveBytes(path, editor.projectBytes());
        const auto reopened = loadDocument(path);
        QVERIFY(reopened.notes.isEmpty());
        QVERIFY(reopened.embeddedImages.isEmpty());

        undo->click();
        QCOMPARE(editor.document().notes, doc.notes);
        QCOMPARE(editor.document().embeddedImages.size(), 1);
        const auto &layer = editor.document().embeddedImages.first();
        QCOMPARE(layer.rect, doc.embeddedImages.first().rect);
        QCOMPARE(layer.sourceRect, doc.embeddedImages.first().sourceRect);
        QCOMPARE(layer.rotation, 90.);
        QCOMPARE(layer.image.cacheKey(), doc.embeddedImages.first().image.cacheKey());
        redo->click();
        QVERIFY(editor.document().notes.isEmpty());
        QVERIFY(editor.document().embeddedImages.isEmpty());
    }
    void stickerIsPaintedAndMovesWithItsAnnotation() {
        const auto doc = documentWithSticker();
        Editor editor;
        editor.setDocument(doc);
        auto *canvas = editor.canvas();
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        QVERIFY(canvas && undo && redo);
        canvas->setMode(Canvas::Adjust);
        canvas->setZoom(1);
        const QPoint center(380, 150), delta(100, 60);
        const auto sample = [](QWidget *widget, QPointF pos) {
            const auto shot = widget->grab();
            return shot.toImage().pixelColor((pos * shot.devicePixelRatio()).toPoint());
        };
        // The red source crop rotates into this strip outside the unrotated rect.
        const QPoint strip = center + QPoint(-12, 50);
        QCOMPARE(sample(canvas, strip), QColor(Qt::red));
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, center);
        QMouseEvent move(QEvent::MouseMove, center + delta, canvas->mapToGlobal(center + delta),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        const auto preview = sample(canvas, strip + delta);
        QVERIFY(preview.red() > 220 && preview.green() < 40);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, center + delta);
        QCOMPARE(editor.document().embeddedImages.first().rect, doc.embeddedImages.first().rect.translated(delta));
        QCOMPARE(editor.document().notes.first().rect, doc.notes.first().rect.translated(delta));
        canvas->setAnnotationsVisible(false);
        QCOMPARE(sample(canvas, strip + delta), QColor(Qt::red));
        QCOMPARE(sample(canvas, strip), doc.image.pixelColor(strip));
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto path = folder.filePath("moved-sticker.edithere");
        saveBytes(path, editor.projectBytes());
        const auto reopened = loadDocument(path);
        QCOMPARE(reopened.notes, editor.document().notes);
        QCOMPARE(reopened.embeddedImages.first().rect, editor.document().embeddedImages.first().rect);
        QCOMPARE(renderDocumentResult(reopened).pixelColor(strip + delta), QColor(Qt::red));
        undo->click();
        QCOMPARE(editor.document().notes, doc.notes);
        QCOMPARE(editor.document().embeddedImages.first().rect, doc.embeddedImages.first().rect);
        redo->click();
        QCOMPARE(editor.document().notes, reopened.notes);
        QCOMPARE(editor.document().embeddedImages.first().rect, reopened.embeddedImages.first().rect);
        editor.explode();
        auto *layout = editor.layoutCanvas();
        QVERIFY(layout);
        layout->setAnnotationsVisible(false);
        QCOMPARE(sample(layout, QPointF(strip + delta) * layout->zoom()), QColor(Qt::red));
    }
    void resizingRotatedStickerKeepsOppositeCornerAndCrop() {
        auto doc = documentWithSticker();
        doc.notes.clear(); // A layer-only document still needs one editable card.
        Editor editor;
        editor.setDocument(doc);
        QCOMPARE(editor.document().notes.size(), 1);
        auto *canvas = editor.canvas();
        canvas->setZoom(1);
        canvas->setMode(Canvas::Adjust);
        canvas->select(editor.document().notes.first().id);
        // A 90-degree rotation maps the local bottom-right to the lower left.
        const QPoint handle(340, 211), end = handle + QPoint(-20, 30);
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, handle);
        QMouseEvent move(QEvent::MouseMove, end, canvas->mapToGlobal(end),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, end);
        const auto &resized = editor.document().embeddedImages.first();
        QCOMPARE(resized.rect.size(), QSizeF(150, 100));
        QCOMPARE(resized.rect.center(), QPointF(370.25, 165.5));
        QCOMPARE(resized.rotation, 90.);
        QCOMPARE(resized.sourceRect, doc.embeddedImages.first().sourceRect);
        QCOMPARE(editor.document().notes.first().rect, QRect(320, 90, 101, 151));
    }
    void videoHistorySurvivesRecaptureAfterDeletingLastNote() {
        auto frame = gridDocument();
        Note note;
        note.isGlobal = true;
        note.comment = "Reconsider this frame";
        frame.notes = {note};
        VideoProject project;
        project.source = "D:/missing/recapture.mp4";
        project.durationMs = 10000;
        project.frames = {{1000000, frame}};
        Editor editor;
        editor.setVideoProject(project);
        auto *player = editor.findChild<VideoPlayback *>();
        auto *remove = editor.findChild<QShortcut *>("shortcutAction_delete");
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        QVERIFY(player && remove && undo && redo);
        editor.canvas()->select(note.id);
        remove->activated();
        QVERIFY(editor.videoProject().frames.isEmpty());
        editor.markFeedbackSubmitted();
        player->framePaused(frame.image.size(), 2000000);
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
        player->frameCaptured(frame.image, 2000000);
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
        player->frameCaptured(frame.image, 1000000);
        QVERIFY(!editor.hasUnsavedChanges());
        QVERIFY(undo->isEnabled());
        undo->click();
        QCOMPARE(editor.document().notes, frame.notes);
        QCOMPARE(editor.videoProject().frames.size(), 1);
        QCOMPARE(editor.videoProject().frames.first().document.id, frame.id);
        redo->click();
        QVERIFY(editor.videoProject().frames.isEmpty());
        player->framePaused(frame.image.size(), 2000000);
        auto different = frame.image;
        different.fill(Qt::black);
        player->frameCaptured(different, 1000000);
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
    }
    void videoReviewPreservesImageOnlyFrameOnSave() {
        auto frame = gridDocument();
        QImage badge(12, 8, QImage::Format_ARGB32);
        badge.fill(Qt::red);
        frame.embeddedImages.append({"badge", "badge.png", {}, QRectF(30, 50, 36, 24), {},
                                     badge, "image/png", encodePng(badge)});
        synchronizeEmbeddedImageNotes(frame);
        VideoProject project;
        project.source = "D:/missing/overlay-review.mp4";
        project.durationMs = 10000;
        project.frames = {{1000000, frame}};
        Editor editor;
        editor.setVideoProject(project);
        const auto saved = editor.videoProject();
        QCOMPARE(saved.frames.size(), 1);
        QCOMPARE(saved.frames.first().document.embeddedImages.size(), 1);
        const auto frames = QJsonDocument::fromJson(editor.projectBytes()).object()["frames"].toArray();
        QCOMPARE(frames.size(), 1);
        const auto images = frames.first().toObject()["document"].toObject()["embeddedImages"].toArray();
        QCOMPARE(images.size(), 1);
        QCOMPARE(images.first().toObject()["id"].toString(), QString("badge"));
    }
    void videoReviewKeepsHistoryPerFrameAndClearsItForANewProject() {
        auto first = gridDocument(), second = gridDocument();
        Note initial;
        initial.isGlobal = true;
        initial.comment = "First frame";
        first.notes = {initial};
        Note other;
        other.isGlobal = true;
        other.comment = "Second frame";
        second.notes = {other};
        VideoProject project;
        project.source = "D:/missing/history-review.mp4";
        project.durationMs = 10000;
        project.frames = {{1000000, first}, {2000000, second}};
        Editor editor;
        editor.setVideoProject(project);
        auto *frames = editor.findChild<QComboBox *>("videoAnnotatedFrames");
        auto *undo = toolButton(editor, "撤销"), *redo = toolButton(editor, "重做");
        auto *input = editor.findChild<QPlainTextEdit *>("noteText_" + initial.id);
        QVERIFY(frames && undo && redo && input);
        input->setPlainText("Revised");
        frames->activated(1);
        QCOMPARE(editor.document().id, first.id);
        QVERIFY(undo->isEnabled());
        frames->activated(2);
        QCOMPARE(editor.document().id, second.id);
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
        frames->activated(1);
        QCOMPARE(editor.document().notes.first().comment, "Revised");
        QVERIFY(undo->isEnabled());
        undo->click();
        QCOMPARE(editor.document().notes, first.notes);
        frames->activated(2);
        QVERIFY(!redo->isEnabled());
        frames->activated(1);
        QVERIFY(redo->isEnabled());
        redo->click();
        QCOMPARE(editor.document().notes.first().comment, "Revised");
        editor.setVideoProject(project);
        QCOMPARE(editor.document().notes, first.notes);
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
    }
    void inlineNotesCommitOnBlurAndCancelEmptyDraft() {
        Editor editor;
        editor.setDocument(gridDocument());
        QTest::qWait(80);
        auto point = editor.findChild<QPushButton *>("mode_point");
        auto plus = toolButton(editor, "放大");
        auto undo = toolButton(editor, "撤销"), redo = toolButton(editor, "重做");
        QVERIFY(point && plus && undo && redo);
        point->click();
        auto canvas = editor.canvas();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier,
                          QPoint(qRound(110 * canvas->zoom()), qRound(100 * canvas->zoom())));
        QCOMPARE(editor.document().notes.size(), 1);
        const QString id = editor.document().notes[0].id;
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + id);
        QVERIFY(input && input->hasFocus());
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        input->setPlainText("  整体更轻盈，减少装饰。  ");
        QTest::mouseClick(plus, Qt::LeftButton); // An ordinary click outside the editor commits the draft.
        QTRY_VERIFY(!input->hasFocus());
        QTRY_COMPARE(editor.document().notes[0].comment, QString("整体更轻盈，减少装饰。"));
        QVERIFY(undo->isEnabled());
        undo->click();
        QVERIFY(editor.document().notes.isEmpty());
        redo->click();
        QCOMPARE(editor.document().notes.size(), 1);
        QCOMPARE(editor.document().notes[0].id, id);
        QCOMPARE(editor.document().notes[0].comment, QString("整体更轻盈，减少装饰。"));

        input = editor.findChild<QPlainTextEdit *>("noteText_" + id);
        QVERIFY(input);
        input->setFocus();
        input->setPlainText("文字修改应当作为一次撤销。");
        QTest::mouseClick(plus, Qt::LeftButton);
        QTRY_VERIFY(!input->hasFocus());
        QTest::qWait(20);
        undo->click();
        QCOMPARE(editor.document().notes[0].comment, QString("整体更轻盈，减少装饰。"));
        redo->click();
        QCOMPARE(editor.document().notes[0].comment, QString("文字修改应当作为一次撤销。"));

        const auto beforeEmpty = editor.document().notes;
        editor.findChild<QPushButton *>("addGlobalNote")->click();
        QCOMPARE(editor.document().notes.size(), 2);
        QVERIFY(editor.document().notes.last().isGlobal);
        QTest::mouseClick(plus, Qt::LeftButton);
        QTRY_COMPARE(editor.document().notes.size(), 1);
        QVERIFY(editor.document().notes == beforeEmpty);
        artifact(editor, "inline-note-editor.png");
        editor.hide();
    }
    void globalNotesRemainCompactAndExportWithoutCoordinates() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto add = editor.findChild<QPushButton *>("addGlobalNote");
        QVERIFY(add);
        for (int i = 0; i < 8; ++i) {
            add->click();
            QCOMPARE(editor.document().notes.size(), i + 1);
            QVERIFY(editor.document().notes.last().isGlobal);
            finishInlineNote(editor, QString("整体意见 %1：留白更从容。").arg(i + 1));
        }
        auto notesPanel = editor.findChild<QWidget *>("notesPanel");
        auto scroll = notesPanel->findChild<QScrollArea *>();
        QVERIFY(scroll);
        scroll->verticalScrollBar()->setValue(0);
        QTest::qWait(20);
        const auto cards = notesPanel->findChildren<QWidget *>("noteCard");
        QCOMPARE(cards.size(), 8);
        int fullyVisible = 0;
        for (auto card : cards) {
            QVERIFY2(card->height() <= 105, "Short notes must not expand into tall fixed-height cards");
            const QRect area(card->mapTo(scroll->viewport(), QPoint()), card->size());
            if (scroll->viewport()->rect().contains(area)) ++fullyVisible;
        }
        QVERIFY2(fullyVisible >= 6, "The reserved sidebar should show more than five short notes at once");
        const auto feedback = exportFeedback(editor.document());
        const auto objects = feedback["objects"].toArray();
        QCOMPARE(objects.size(), 8);
        for (const auto &value : objects) {
            const auto obj = value.toObject();
            QCOMPARE(obj["kind"].toString(), QString("global")); // 全局意见省略坐标源
            QVERIFY(!obj.contains("source"));
            QVERIFY(!obj.contains("movement"));
            QCOMPARE(obj["annotations"].toArray().size(), 1);
        }
        QVERIFY(!editor.document().layout.has_value() ||
                exportLayoutChanges(*editor.document().layout).isEmpty());
        artifact(editor, "compact-global-notes.png");
        editor.hide();
    }
    void newGlobalNoteIsFocusedAndVisibleAfterMoreThanTenNotes() {
        for (bool explosion : {false, true}) {
            auto document = gridDocument();
            document.layout = createLayout(document.image.size(), document.candidates);
            for (int i = 0; i < 12; ++i) {
                Note note;
                note.isGlobal = true;
                note.comment = QString("整体意见 %1：保持视觉风格一致。").arg(i + 1);
                document.notes.append(note);
            }
            Editor editor;
            editor.setDocument(document);
            editor.resize(1240, 760);
            QTest::qWait(80);
            if (explosion) {
                editor.explode();
                auto layout = editor.layoutCanvas();
                QVERIFY(layout);
                QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 110}));
            }
            auto scroll = editor.findChild<QScrollArea *>("notesScroll");
            auto count = editor.findChild<QLabel *>("noteCount");
            auto add = editor.findChild<QPushButton *>("addGlobalNote");
            QVERIFY(scroll && count && add);
            QCOMPARE(count->text(), QString("批注 12 条"));
            QTRY_VERIFY(scroll->verticalScrollBar()->maximum() > 0);
            scroll->verticalScrollBar()->setValue(0);
            add->click();
            QCOMPARE(editor.document().notes.size(), 13);
            QCOMPARE(count->text(), QString("批注 13 条"));
            auto input = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
            QVERIFY(input);
            QTRY_VERIFY(input->hasFocus());
            auto cursorVisible = [&] {
                const QRect cursor(input->viewport()->mapTo(scroll->viewport(), input->cursorRect().topLeft()),
                                   input->cursorRect().size());
                return scroll->viewport()->rect().contains(cursor);
            };
            QTRY_VERIFY2(cursorVisible(), "A newly inserted note's actual text cursor must be inside the sidebar viewport");
            QVERIFY(scroll->verticalScrollBar()->value() > 0);
            finishInlineNote(editor, "新增意见：统一材质与色调。");
            QCOMPARE(editor.document().notes.last().comment, QString("新增意见：统一材质与色调。"));
            if (explosion) {
                auto inspector = editor.findChild<QScrollArea *>("componentInspectorScroll");
                QVERIFY(inspector && inspector->isVisible());
            }
            artifact(editor, explosion ? "new-note-after-twelve-explosion.png" : "new-note-after-twelve.png");
            editor.hide();
        }
    }
    void longNotesExpandFullyAndFoldWhenAnotherNoteIsAddedOrEdited() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1240, 760);
        QTest::qWait(80);
        auto add = editor.findChild<QPushButton *>("addGlobalNote");
        auto scroll = editor.findChild<QScrollArea *>("notesScroll");
        QVERIFY(add && scroll);
        auto foldFor = [&](const QString &id) -> QPushButton * {
            for (auto fold : editor.findChildren<QPushButton *>("foldNote"))
                if (fold->property("noteId").toString() == id) return fold;
            return nullptr;
        };
        auto cardFor = [&](const QString &id) -> QWidget * {
            for (auto card : editor.findChildren<QWidget *>("noteCard"))
                if (card->property("noteId").toString() == id) return card;
            return nullptr;
        };
        add->click();
        const QString shortId = editor.document().notes.last().id;
        finishInlineNote(editor, "第一行意见\n第二行意见", shortId);
        auto shortFold = foldFor(shortId);
        QVERIFY(shortFold && !shortFold->isVisible());
        add->click();
        const QString longId = editor.document().notes.last().id;
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + longId);
        auto fold = foldFor(longId);
        QVERIFY(input && fold);
        QTRY_VERIFY(input->hasFocus());
        QStringList lines;
        for (int i = 0; i < 42; ++i)
            lines.append(QString("第 %1 条：让留白更从容，保留自然质感与完整的设计说明。").arg(i + 1));
        const QString fullText = lines.join('\n');
        input->setPlainText(fullText);
        input->moveCursor(QTextCursor::End);
        QTRY_VERIFY(fold->isVisible());
        QCOMPARE(fold->text(), QString("收起"));
        QCOMPARE(input->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        QCOMPARE(input->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
        QTRY_COMPARE(input->verticalScrollBar()->maximum(), 0);
        QTRY_VERIFY(input->height() > scroll->viewport()->height());
        auto cursorVisible = [&] {
            const QRect cursor(input->viewport()->mapTo(scroll->viewport(), input->cursorRect().topLeft()),
                               input->cursorRect().size());
            return scroll->viewport()->rect().contains(cursor);
        };
        QTRY_VERIFY2(cursorVisible(), "Typing beyond the visible sidebar must scroll the outer list to the cursor");
        // Let all text-change reveal callbacks finish: cursor-only keyboard navigation must work too.
        QTest::qWait(40);
        QTest::keyClick(input, Qt::Key_Home, Qt::ControlModifier);
        QCOMPARE(input->textCursor().position(), 0);
        QTRY_VERIFY2(cursorVisible(), "Ctrl+Home must reveal the cursor through the outer notes list");
        QTest::qWait(40);
        QTest::keyClick(input, Qt::Key_End, Qt::ControlModifier);
        QCOMPARE(input->textCursor().position(), fullText.size());
        QTRY_VERIFY2(cursorVisible(), "Ctrl+End must reveal the cursor without changing any text");
        QCOMPARE(input->toPlainText(), fullText);
        QTRY_COMPARE(input->verticalScrollBar()->maximum(), 0);
        const int expandedHeight = input->height();
        QCOMPARE(input->toPlainText(), fullText);
        QCOMPARE(editor.document().notes.last().comment, fullText);
        QVERIFY(input->viewport()->graphicsEffect() && !input->viewport()->graphicsEffect()->isEnabled());
        artifact(editor, "long-note-expanded.png");

        fold->click();
        QTRY_COMPARE(fold->text(), QString("展开"));
        QVERIFY(input->height() < expandedHeight / 3);
        // fitContent() collapses the note to its second line; how many pixels a
        // line is depends on the platform's CJK font metrics, so take the bound
        // from the lines Qt actually laid out instead of a fixed number.
        qreal tallestLine = 0;
        for (QTextBlock block = input->document()->begin(); block.isValid(); block = block.next()) {
            const QTextLayout *layout = block.layout();
            for (int i = 0; i < layout->lineCount(); ++i)
                tallestLine = std::max(tallestLine, qreal(layout->lineAt(i).height()));
        }
        QVERIFY(tallestLine > 0);
        const qreal margin = input->document()->documentMargin();
        // A collapsed note is two lines tall, with a 40 px floor.
        const int collapsedHeight = std::max(40, int(qCeil(2 * tallestLine + 2 * margin)) + 4);
        QVERIFY(input->viewport()->height() <= collapsedHeight);
        QCOMPARE(input->verticalScrollBar()->value(), 0);
        QVERIFY(input->viewport()->graphicsEffect()->isEnabled());
        QCOMPARE(input->toPlainText(), fullText);
        const auto objs = exportFeedback(editor.document())["objects"].toArray();
        QCOMPARE(objs.last().toObject()["annotations"].toArray().last().toObject()["text"].toString(), fullText);
        artifact(editor, "long-note-collapsed.png");
        fold->click();
        QTRY_COMPARE(fold->text(), QString("收起"));
        QTRY_COMPARE(input->height(), expandedHeight);
        QTRY_COMPARE(input->verticalScrollBar()->maximum(), 0);
        QCOMPARE(input->toPlainText(), fullText);

        // Adding another note folds the previous one, without discarding text or moving data.
        add->click();
        const QString thirdId = editor.document().notes.last().id;
        auto third = editor.findChild<QPlainTextEdit *>("noteText_" + thirdId);
        QVERIFY(third);
        QTRY_VERIFY(third->hasFocus());
        QCOMPARE(fold->text(), QString("展开"));
        QVERIFY(input->viewport()->graphicsEffect()->isEnabled());
        finishInlineNote(editor, "新的一条整体意见。", thirdId);
        QCOMPARE(editor.document().notes[1].comment, fullText);
        auto longCard = cardFor(longId);
        auto shortCard = cardFor(shortId);
        QVERIFY(longCard && shortCard);
        QPushButton *editLongNote = nullptr, *editShortNote = nullptr;
        for (auto button : longCard->findChildren<QPushButton *>())
            if (button->toolTip() == "编辑批注") editLongNote = button;
        for (auto button : shortCard->findChildren<QPushButton *>())
            if (button->toolTip() == "编辑批注") editShortNote = button;
        QVERIFY(editLongNote && editShortNote);
        editLongNote->click();
        QTRY_VERIFY(input->hasFocus());
        QCOMPARE(fold->text(), QString("收起"));
        QTRY_COMPARE(input->height(), expandedHeight);
        editShortNote->click();
        auto shortInput = editor.findChild<QPlainTextEdit *>("noteText_" + shortId);
        QVERIFY(shortInput);
        QTRY_VERIFY(shortInput->hasFocus());
        QCOMPARE(fold->text(), QString("展开"));
        QVERIFY(!shortFold->isVisible());
        QCOMPARE(input->toPlainText(), fullText);
        QCOMPARE(editor.document().notes[1].comment, fullText);
        editor.hide();
    }
    void componentInspectorStaysBelowTheScrollableNotes() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        for (int i = 0; i < 12; ++i) {
            Note note;
            note.isGlobal = true;
            note.comment = QString("组件布局意见 %1：大小与间距保持统一。").arg(i + 1);
            document.notes.append(note);
        }
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto notes = editor.findChild<QWidget *>("notesPanel");
        auto scroll = editor.findChild<QScrollArea *>("notesScroll");
        auto separator = editor.findChild<QWidget *>("inspectorSeparator");
        QVERIFY(notes && scroll && separator && !separator->isVisible());
        editor.explode();
        auto layout = editor.layoutCanvas();
        QVERIFY(layout);
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 110}));
        auto inspector = editor.findChild<QScrollArea *>("componentInspectorScroll");
        auto guides = editor.findChild<QCheckBox *>("layoutGuides");
        QVERIFY(inspector && guides);
        QCOMPARE(guides->text(), QString("显示分解框"));
        QTRY_VERIFY(inspector->isVisible() && separator->isVisible());
        QTest::qWait(30);
        const QRect scrollRect(scroll->mapTo(notes, QPoint()), scroll->size());
        const QRect separatorRect(separator->mapTo(notes, QPoint()), separator->size());
        const QRect inspectorRect(inspector->mapTo(notes, QPoint()), inspector->size());
        QVERIFY(scrollRect.bottom() < separatorRect.top());
        QVERIFY(separatorRect.bottom() < inspectorRect.top());
        QVERIFY(notes->height() - 1 - inspectorRect.bottom() <= 8);
        QVERIFY(separatorRect.height() <= 2 && separatorRect.width() >= notes->width() - 24);
        QTRY_VERIFY(scroll->verticalScrollBar()->maximum() > 0);
        scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
        QTest::qWait(30);
        QCOMPARE(QRect(inspector->mapTo(notes, QPoint()), inspector->size()), inspectorRect);
        QCOMPARE(QRect(separator->mapTo(notes, QPoint()), separator->size()), separatorRect);
        QVERIFY(scroll->viewport()->height() >= 180);
        for (auto label : notes->findChildren<QLabel *>("noteCoordinates")) {
            QVERIFY(!label->text().contains("【"));
            QVERIFY(!label->text().contains("】"));
        }
        artifact(editor, "bottom-component-inspector.png");
        editor.explode();
        QVERIFY(!inspector->isVisible() && !separator->isVisible());
        QCOMPARE(editor.document().notes.size(), 12);
        editor.hide();
    }
    void annotationVisibilityPreservesDataAndCopyIncludesMarks() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note note;
        note.point = {120, 80};
        note.comment = "保持自然、克制的视觉风格。";
        document.notes.append(note);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        editor.explode();
        auto layout = editor.layoutCanvas();
        QVERIFY(layout);
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 130}));
        layout->transformSelection(QRectF(440, 60, 120, 90));
        const auto feedback = exportFeedback(editor.document(), true);
        const auto state = *editor.document().layout;
        auto hide = editor.findChild<QPushButton *>("hideAnnotations");
        QVERIFY(hide);
        hide->click();
        QVERIFY(hide->isChecked());
        QCOMPARE(hide->property("glyphName").toString(), QString("eye-off"));
        QCOMPARE(hide->toolTip(), QString("显示画面批注"));
        QCOMPARE(hide->accessibleName(), hide->toolTip());
        QVERIFY(!editor.canvas()->annotationsVisible());
        QVERIFY(!layout->annotationsVisible());
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        QVERIFY(editor.document().layout == state);
        editor.explode();
        QVERIFY(!editor.canvas()->annotationsVisible());
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        auto copy = editor.findChild<QPushButton *>("copyImage");
        QVERIFY(copy);
        copy->click();
        const auto expected = previewImage(editor.document()).convertToFormat(QImage::Format_ARGB32);
        QTRY_COMPARE(QApplication::clipboard()->image().convertToFormat(QImage::Format_ARGB32), expected);
        hide->click();
        QVERIFY(editor.canvas()->annotationsVisible());
        QCOMPARE(stableFeedback(exportFeedback(editor.document(), true)), stableFeedback(feedback));
        // Loading another document resets visibility and every part of its toggle.
        hide->click();
        editor.setDocument(gridDocument());
        QVERIFY(editor.canvas()->annotationsVisible());
        QVERIFY(!hide->isChecked());
        QCOMPARE(hide->property("glyphName").toString(), QString("eye"));
        QCOMPARE(hide->toolTip(), QString("隐藏画面批注"));
        QCOMPARE(hide->accessibleName(), hide->toolTip());
        editor.hide();
    }
    void annotatedClipboardKeepsHighResolutionPixels() {
        QImage source(3840, 2160, QImage::Format_RGB32);
        for (int y = 0; y < source.height(); ++y)
            for (int x = 0; x < source.width(); ++x)
                source.setPixel(x, y, qRgb((x * 37) % 256, (y * 53) % 256, (x + y) % 256));
        auto document = fromImage(source, "file", "4K clipboard");
        Note note; note.point = {480, 400}; note.comment = "Keep this detail sharp";
        document.notes.append(note);
        Editor editor; editor.setDocument(document);
        auto copy = editor.findChild<QPushButton *>("copyImage"); QVERIFY(copy);
        QApplication::clipboard()->setText("previous JSON text");
        copy->click();
        const auto copied = QApplication::clipboard()->image().convertToFormat(QImage::Format_ARGB32);
        const auto mime = QApplication::clipboard()->mimeData();
        QVERIFY(mime && mime->hasImage());
        QVERIFY(!mime->hasUrls());
        QVERIFY(!mime->hasText());
        QVERIFY(mime->hasFormat("image/png"));
        QCOMPARE(QImage::fromData(mime->data("image/png"), "PNG").convertToFormat(QImage::Format_ARGB32), copied);
        QCOMPARE(copied.size(), QSize(5472, 2352));
        QCOMPARE(copied.copy(96 + 1200, 96 + 100, 600, 200),
                 source.copy(1200, 100, 600, 200).convertToFormat(QImage::Format_ARGB32));
        editor.hide();
    }
    void blankViewportWheelZoomsBothSurfacesWithoutChangingLayout() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto scroll = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(scroll);
        const auto baseline = exportFeedback(editor.document());
        auto send = [&](QPoint delta) {
            const QPoint position(2, 2);
            QVERIFY(!scroll->widget()->rect().contains(scroll->widget()->mapFrom(scroll->viewport(), position)));
            QWheelEvent event(QPointF(position), QPointF(scroll->viewport()->mapToGlobal(position)), QPoint(),
                              delta, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(scroll->viewport(), &event);
        };
        double before = editor.canvas()->zoom();
        send({120, 0});
        QCOMPARE(editor.canvas()->zoom(), before);
        send({0, -120});
        QVERIFY(editor.canvas()->zoom() < before);
        editor.explode();
        before = editor.layoutCanvas()->zoom();
        send({0, -120});
        QVERIFY(editor.layoutCanvas()->zoom() < before);
        QCOMPARE(editor.layoutCanvas()->zoom(), editor.canvas()->zoom());
        QCOMPARE(stableFeedback(exportFeedback(editor.document())), stableFeedback(baseline));
        editor.hide();
    }
    void toolbarPreferencesKeepCoreToolsAndSettingsReachable() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1600, 900);
        QTest::qWait(80);
        const auto defaults = defaultSettings();
        auto visibleByDefault = defaults.toolbarActions;
        visibleByDefault.removeAll("generateInstructions"); // Labs opt-in takes precedence over toolbar placement.
        for (const auto &definition : toolbarActionDefinitions()) {
            auto action = editor.findChild<QPushButton *>(definition.id);
            QVERIFY(action);
            QCOMPARE(action->isVisible(), visibleByDefault.contains(definition.id));
            if (definition.id == "copyJson" || definition.id == "copyJsonText")
                QVERIFY(action->toolTip().contains("Agent"));
            else
                QCOMPARE(action->toolTip(), definition.label);
            if (action->isVisible() && !action->text().isEmpty()) {
                QStyleOptionButton option;
                option.initFrom(action);
                option.text = action->text();
                option.icon = action->icon();
                option.iconSize = action->iconSize();
                const auto contents = action->style()->subElementRect(QStyle::SE_PushButtonContents, &option, action);
                const int required = action->fontMetrics().size(Qt::TextShowMnemonic, action->text()).width()
                    + action->iconSize().width() + 4;
                QVERIFY2(contents.width() >= required, qPrintable(definition.id));
            }
        }
        artifact(editor, "toolbar-labels.png");
        QVERIFY(!editor.findChild<QPushButton *>("componentTool"));
        QVERIFY(!editor.findChild<QPushButton *>("manualRegion"));
        auto separator = editor.findChild<QWidget *>("toolbarSeparator");
        auto collapse = editor.findChild<QPushButton *>("collapseNotes");
        auto save = editor.findChild<QPushButton *>("saveProject");
        QVERIFY(separator && collapse && save && separator->isVisible());
        const QRect separatorRect(separator->mapTo(&editor, QPoint()), separator->size());
        const QRect collapseRect(collapse->mapTo(&editor, QPoint()), collapse->size());
        const QRect saveRect(save->mapTo(&editor, QPoint()), save->size());
        QVERIFY(separatorRect.left() > collapseRect.right());
        QVERIFY(separatorRect.right() < saveRect.left());
        QVERIFY(separatorRect.width() <= 2 && separatorRect.height() >= 15);

        auto preferences = defaults;
        preferences.toolbarActions = {"copyJson", "capture", "fit"};
        editor.setPreferences(preferences);
        for (const auto &definition : toolbarActionDefinitions())
            QCOMPARE(editor.findChild<QPushButton *>(definition.id)->isVisible(),
                     (preferences.toolbarActions.contains(definition.id) || definition.id == "copyJsonText"));
        QSignalSpy captures(&editor, &Editor::captureRequested);
        editor.findChild<QPushButton *>("capture")->click();
        QCOMPARE(captures.size(), 1);
        auto imageWell = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(imageWell);
        editor.canvas()->zoomRequested(0.25);
        QCOMPARE(editor.canvas()->zoom(), 0.25);
        editor.findChild<QPushButton *>("fit")->click();
        QVERIFY(editor.canvas()->zoom() > 0.25);

        preferences.toolbarActions.clear();
        editor.setPreferences(preferences);
        for (const auto &id : {"mode_smart", "mode_point", "mode_rect", "mode_select", "collapseNotes", "moreActions"})
            QVERIFY(editor.findChild<QPushButton *>(id)->isVisible());
        for (const auto &name : {"撤销", "重做", "缩小", "放大"})
            QVERIFY(toolButton(editor, name)->isVisible());
        for (const auto &definition : toolbarActionDefinitions())
            QVERIFY(!editor.findChild<QPushButton *>(definition.id)->isVisible());

        // Hidden actions remain operational through the same menu; choosing them needs no hidden UI.
        auto triggerMore = [&](const QString &id) {
            bool selected = false;
            QTimer::singleShot(30, &editor, [&] {
                auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                for (const auto &definition : toolbarActionDefinitions()) {
                    auto action = menu->findChild<QAction *>("more_" + definition.id);
                    if (definition.id == "generateInstructions") {
                        QVERIFY(!action);
                        continue;
                    }
                    QVERIFY(action && action->isEnabled());
                    QCOMPARE(action->text(), definition.label);
                }
                auto action = menu->findChild<QAction *>("more_" + id);
                QVERIFY(action);
                selected = true;
                action->trigger();
                menu->close();
            });
            QTimer::singleShot(1500, &editor, [] { if (auto menu = QApplication::activePopupWidget()) menu->close(); });
            editor.findChild<QPushButton *>("moreActions")->click();
            QVERIFY(selected);
        };
        QApplication::clipboard()->clear();
        triggerMore("copyJson");
        QTRY_COMPARE(stableFeedback(clipboardJson().object()), stableFeedback(exportFeedback(editor.document())));
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        triggerMore("capture");
        QCOMPARE(captures.size(), 2);
        editor.canvas()->zoomRequested(0.25);
        triggerMore("fit");
        QVERIFY(editor.canvas()->zoom() > 0.25);
        QSignalSpy settingsRequested(&editor, &Editor::toolbarSettingsRequested);
        bool selected = false;
        QTimer::singleShot(30, &editor, [&] {
            auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            for (auto action : menu->actions()) if (action->text() == "自定义工具栏…") {
                selected = true;
                action->trigger();
                menu->close();
                return;
            }
            menu->close();
            QFAIL("Toolbar customization must remain available when all optional actions are hidden");
        });
        QTimer::singleShot(1500, &editor, [] { if (auto menu = QApplication::activePopupWidget()) menu->close(); });
        editor.findChild<QPushButton *>("moreActions")->click();
        QVERIFY(selected);
        QCOMPARE(settingsRequested.size(), 1);
        editor.setPreferences(defaults);
        for (const auto &definition : toolbarActionDefinitions())
            QCOMPARE(editor.findChild<QPushButton *>(definition.id)->isVisible(),
                     visibleByDefault.contains(definition.id));
        editor.hide();
    }
    void importedNoteIdCannotReuseAMovementPlaceholder() {
        auto doc = gridDocument();
        doc.layout = createLayout(doc.image.size(), doc.candidates);
        const auto group = doc.layout->groups.first();
        transformLayoutGroup(*doc.layout, group.id, group.originalBounds.translated(20, 10));
        Editor editor;
        editor.setDocument(doc);
        auto placeholder = editor.findChild<QWidget *>("noteCard");
        QVERIFY(placeholder && placeholder->property("orphanMovement").toBool());
        const int expected = editor.totalAnnotationCount() + 1;
        Note note;
        note.id = placeholder->property("noteId").toString();
        note.isGlobal = true;
        note.comment = "Imported note";
        doc.id = uniqueId();
        doc.notes = {note};
        editor.setDocument(doc);
        auto text = editor.findChild<QPlainTextEdit *>("noteText_" + note.id);
        QVERIFY(text);
        QCOMPARE(text->toPlainText(), note.comment);
        QCOMPARE(editor.totalAnnotationCount(), expected);
        const auto visibleCards = [&editor] {
            int count = 0;
            for (auto card : editor.findChildren<QWidget *>("noteCard"))
                if (card->isVisible()) ++count;
            return count;
        };
        QTRY_COMPARE(visibleCards(), expected);
    }
    void queuedMovementClickDoesNotAnnotateTheNextDocument() {
        auto doc = gridDocument();
        doc.layout = createLayout(doc.image.size(), doc.candidates);
        const auto group = doc.layout->groups.first();
        transformLayoutGroup(*doc.layout, group.id, group.originalBounds.translated(20, 10));
        Editor editor;
        editor.setDocument(doc);
        auto card = editor.findChild<QWidget *>("noteCard");
        QVERIFY(card && card->property("orphanMovement").toBool());
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(2, 2), QPointF(card->mapToGlobal(QPoint(2, 2))),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(card, &press);
        // A second page can even have the same movement and sidebar card ID.
        doc.id = uniqueId();
        editor.setDocument(doc);
        QCoreApplication::processEvents();
        QVERIFY(editor.document().notes.isEmpty());
    }
    void movementCardsCountAndOpenTextFromSidebar() {
        auto doc = gridDocument();
        doc.layout = createLayout(doc.image.size(), doc.candidates);
        transformLayoutGroup(*doc.layout, doc.layout->groups[0].id,
                             doc.layout->groups[0].originalBounds.translated(20, 10));
        const auto markers = movementMarkers(*doc.layout, doc.notes);
        QVERIFY(!markers.isEmpty());
        Editor editor;
        editor.setDocument(doc);
        auto count = editor.findChild<QLabel *>("noteCount");
        QVERIFY(count);
        const auto expected = QString("批注 %1 条").arg(markers.size());
        QCOMPARE(count->text(), expected);
        QVERIFY(!editor.findChild<QLabel *>("emptyNotes")->isVisible());
        QWidget *movement = nullptr;
        for (auto card : editor.findChildren<QWidget *>("noteCard"))
            if (card->property("orphanMovement").toBool() && card->isVisible()) { movement = card; break; }
        QVERIFY(movement);
        QTest::mouseClick(movement->findChild<QLabel *>("noteCoordinates"), Qt::LeftButton);
        QTRY_COMPARE(editor.document().notes.size(), 1);
        const auto id = editor.document().notes.first().id;
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + id);
        QVERIFY(input);
        QTRY_VERIFY(input->hasFocus());
        QCOMPARE(count->text(), expected);
        finishInlineNote(editor, "移动后与标题对齐");
        QCOMPARE(editor.document().notes.first().comment, QString("移动后与标题对齐"));
        QCOMPARE(count->text(), expected);
        QTest::mouseClick(editor.findChild<QWidget *>("noteText_" + id)->parentWidget(), Qt::LeftButton, Qt::NoModifier, QPoint(2, 2));
        QTRY_VERIFY(input->hasFocus());
        QCOMPARE(editor.document().notes.size(), 1);
        artifact(editor, "movement-card-edit.png");
        editor.hide();
    }
    void childAnnotationLandsBelowItsComponentCard() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        const auto group = document.layout->groups[0];
        transformLayoutGroup(*document.layout, group.id, group.originalBounds.translated(60, 40));
        const QRectF moved = layoutBounds(*document.layout, group.id);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(60);
        QCOMPARE(editor.document().notes.size(), 0); // 组件只是被移动，还没有写过批注
        auto canvas = editor.canvas();
        QVERIFY(canvas);
        // 智能框选直接在结果画面上画一个区域批注（矩形工具是「手动区域」切块）。
        editor.findChild<QPushButton *>("mode_smart")->click();
        // 避开位移箭头所在的直线，否则按下会被当成「给这次位移写批注」。
        const QPoint start = (moved.topLeft() + QPointF(80, 12)).toPoint();
        const QPoint end = (moved.topLeft() + QPointF(108, 44)).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas, end);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, end);
        QTRY_COMPARE(editor.document().notes.size(), 2);
        const auto notes = editor.document().notes;
        QVERIFY(notes[0].movementSource.has_value());
        QVERIFY(notes[1].parent && notes[1].parent->state == ParentState::Child);
        finishInlineNote(editor, "这个按钮要更圆", notes[1].id);
        QTest::qWait(60);
        auto cardY = [&](const QString &id) {
            for (auto card : editor.findChildren<QWidget *>("noteCard"))
                if (card->property("noteId").toString() == id && card->isVisible())
                    return card->mapTo(&editor, QPoint(0, 0)).y();
            return -1;
        };
        QVERIFY(cardY(notes[0].id) >= 0);
        QVERIFY2(cardY(notes[1].id) > cardY(notes[0].id), "child card must sit below its component card");
        editor.hide();
    }
    void automaticParentAndChildShareOneEditingTransaction() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        const auto group = document.layout->groups[0];
        transformLayoutGroup(*document.layout, group.id, group.originalBounds.translated(60, 40));
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        const QRect childBounds((layoutBounds(*document.layout, group.id).topLeft() + QPointF(20, 15)).toPoint(), QSize(20, 20));
        auto create = [&] {
            Note child; child.isPoint = false; child.rect = childBounds;
            editor.canvas()->editRequested(child, true, {});
            return child.id;
        };
        auto id = create();
        QCOMPARE(editor.document().notes.size(), 2);
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + id);
        QVERIFY(input);
        QTest::keyClick(input, Qt::Key_Escape);
        QCOMPARE(editor.document().notes.size(), 0);
        QCOMPARE(editor.document().dirty, document.dirty);
        QVERIFY(!toolButton(editor, "撤销")->isEnabled());

        id = create();
        editor.agentFeedback(true); // Finishing an empty draft also removes the parent card.
        QCOMPARE(editor.document().notes.size(), 0);
        id = create();
        finishInlineNote(editor, "Child opinion", id);
        QCOMPARE(editor.document().notes.size(), 2);
        const auto complete = editor.document().notes;
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().notes.size(), 0);
        toolButton(editor, "重做")->click();
        QCOMPARE(editor.document().notes, complete);
        QVERIFY(editor.document().notes[1].parent);
        const auto parentId = editor.document().notes[0].id;
        QWidget *parentCard = nullptr;
        for (auto card : editor.findChildren<QWidget *>("noteCard"))
            if (card->property("noteId").toString() == parentId) parentCard = card;
        QVERIFY(parentCard);
        QPushButton *remove = nullptr;
        for (auto button : parentCard->findChildren<QPushButton *>())
            if (button->toolTip() == "删除批注") remove = button;
        QVERIFY(remove);
        remove->click();
        QCOMPARE(editor.document().notes.size(), 1);
        QVERIFY(!editor.document().notes[0].parent);
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().notes, complete);
        toolButton(editor, "重做")->click();
        QVERIFY(!editor.document().notes[0].parent);
        toolButton(editor, "撤销")->click();
        auto explode = editor.findChild<QPushButton *>("explodeButton");
        QVERIFY(explode);
        explode->click();
        auto layout = editor.layoutCanvas();
        QVERIFY(layout);
        const QPointF pick = layoutBounds(layout->state(), group.id).bottomRight() - QPointF(5, 5);
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, pick));
        QCOMPARE(layout->selected(), QStringList{group.id});
        layout->transformSelection(group.originalBounds);
        QCOMPARE(editor.document().notes.size(), 1);
        QVERIFY(!editor.document().notes[0].parent);
        toolButton(editor, "撤销")->click();
        QVERIFY(editor.document().notes[1].parent);
        toolButton(editor, "重做")->click();
        QVERIFY(!editor.document().notes[0].parent);
        // Moving the component out again is a new movement. The old child stays
        // standalone; only undoing the return-home action restores its ownership.
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier,
                          canvasPoint(layout, group.originalBounds.bottomRight() - QPointF(5, 5)));
        QCOMPARE(layout->selected(), QStringList{group.id});
        layout->transformSelection(group.originalBounds.translated(90, 70));
        QCOMPARE(editor.document().notes.size(), 2);
        QCOMPARE(editor.document().notes[0].id, id);
        QVERIFY(!editor.document().notes[0].parent);
        QVERIFY(editor.document().notes[1].movementSource);
        const auto standalone = editor.document().notes;
        const auto objects = exportFeedback(editor.document())["objects"].toArray();
        QCOMPARE(objects.size(), 2);
        for (const auto &object : objects) QVERIFY(!object.toObject().contains("children"));
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().notes.size(), 1);
        QVERIFY(!editor.document().notes[0].parent);
        toolButton(editor, "重做")->click();
        QCOMPARE(editor.document().notes, standalone);
        editor.hide();
    }
    void ownershipConfirmationAndDiscardAreUndoable() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        const auto group = document.layout->groups[0];
        transformLayoutGroup(*document.layout, group.id, group.originalBounds.translated(60, 40));
        Note child; child.isPoint = false;
        child.rect = QRect((layoutBounds(*document.layout, group.id).topRight() - QPointF(10, -15)).toPoint(),
                           QSize(20, 20));
        child.comment = "Confirm this partial overlap";
        child.parent = ParentLink{group.originalBounds, ParentState::Unknown};
        document.notes = {child};
        Editor editor;
        editor.setDocument(document);
        QVERIFY_EXCEPTION_THROWN(serializeFeedback(editor.document()), std::runtime_error);
        auto yes = editor.findChild<QPushButton *>("keepAsChild");
        QVERIFY(yes && yes->isVisible());
        yes->click();
        QCOMPARE(editor.document().notes.size(), 2);
        QVERIFY(editor.document().notes[0].movementSource);
        QCOMPARE(editor.document().notes[1].id, child.id);
        QVERIFY(editor.document().notes[1].parent->state == ParentState::Child);
        const auto confirmed = editor.document().notes;
        QCOMPARE(exportFeedback(editor.document())["objects"].toArray()[0].toObject()["children"].toArray().size(), 1);
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().notes, document.notes);
        toolButton(editor, "重做")->click();
        QCOMPARE(editor.document().notes, confirmed);
        toolButton(editor, "撤销")->click();
        auto no = editor.findChild<QPushButton *>("keepAsStandalone");
        QVERIFY(no && no->isVisible());
        no->click();
        QCOMPARE(editor.document().notes.size(), 1);
        QVERIFY(!editor.document().notes[0].parent);
        const auto standalone = editor.document().notes;
        for (const auto &object : exportFeedback(editor.document())["objects"].toArray())
            QVERIFY(!object.toObject().contains("children"));
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().notes, document.notes);
        toolButton(editor, "重做")->click();
        QCOMPARE(editor.document().notes, standalone);
        editor.hide();
    }
    void exportingVideoRevealsUnresolvedOwnershipOnAnotherFrame() {
        auto first = gridDocument();
        Note point; point.point = {10, 10}; point.comment = "First frame"; first.notes = {point};
        auto second = gridDocument();
        second.layout = createLayout(second.image.size(), second.candidates);
        const auto group = second.layout->groups[0];
        transformLayoutGroup(*second.layout, group.id, group.originalBounds.translated(60, 40));
        Note child;
        child.isPoint = false; child.rect = {220, 120, 50, 20}; child.comment = "Resolve this frame";
        child.parent = ParentLink{group.originalBounds, ParentState::Unknown};
        second.notes = {child};
        VideoProject project;
        project.source = "D:/missing/child-ownership.mp4"; project.durationMs = 10000;
        project.frames = {{1000, first}, {2000, second}};
        Editor editor;
        editor.setVideoProject(project);
        QCOMPARE(editor.document().id, first.id);
        QVERIFY_EXCEPTION_THROWN(editor.agentFeedbackBundle({}), std::runtime_error);
        QCOMPARE(editor.document().id, second.id);
        auto no = editor.findChild<QPushButton *>("keepAsStandalone");
        QVERIFY(no && no->isVisible());
        no->click();
        QVERIFY(!editor.document().notes[0].parent);
        QVERIFY_THROWS_NO_EXCEPTION(editor.agentFeedbackBundle({}));
        editor.hide();
    }
    void parentAndChildCreationReservesBothSlotsBeforeMutating() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        const auto group = document.layout->groups[0];
        transformLayoutGroup(*document.layout, group.id, group.originalBounds.translated(60, 40));
        for (int index = 0; index < MaxNotes - 1; ++index) {
            Note note; note.point = {10, 10}; note.comment = "Existing";
            document.notes.append(note);
        }
        Editor editor;
        editor.setDocument(document);
        Note child; child.isPoint = false;
        child.rect = QRect((layoutBounds(*document.layout, group.id).topLeft() + QPointF(20, 15)).toPoint(), QSize(20, 20));
        bool rejected = false;
        QTimer::singleShot(0, &editor, [&] {
            if (auto dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                rejected = dialog->text().contains("1000");
                dialog->accept();
            }
        });
        editor.canvas()->editRequested(child, true, {});
        QVERIFY(rejected);
        QCOMPARE(editor.document().notes, document.notes);
        QCOMPARE(editor.document().dirty, document.dirty);
        QVERIFY(!toolButton(editor, "撤销")->isEnabled());
        editor.hide();
    }
    void movementKeepsCreationOrderWithoutText() {
        Editor editor;
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        editor.setDocument(document);
        editor.resize(1240, 820);
        editor.findChild<QPushButton *>("addGlobalNote")->click();
        finishInlineNote(editor, "移动前的批注");
        editor.findChild<QPushButton *>("explodeButton")->click();
        auto layout = editor.layoutCanvas();
        QVERIFY(layout);
        layout->zoomRequested(1.0);
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 110}));
        QVERIFY(!layout->selected().isEmpty());
        layout->transformSelection(QRectF(440, 60, 120, 90));
        QCOMPARE(editor.document().notes.size(), 2);
        QVERIFY(editor.document().notes[1].movementSource.has_value());
        QVERIFY(editor.document().notes[1].comment.isEmpty());
        const QString movementId = editor.document().notes[1].id;
        editor.findChild<QPushButton *>("addGlobalNote")->click();
        finishInlineNote(editor, "移动后的批注");
        QCOMPARE(editor.document().notes.size(), 3);
        QCOMPARE(editor.document().notes[1].id, movementId);
        auto count = editor.findChild<QLabel *>("noteCount");
        QCOMPARE(count->text(), QString("批注 3 条"));
        auto movementCard = editor.findChild<QWidget *>("noteText_" + movementId)->parentWidget();
        auto badge = movementCard->findChild<QLabel *>("noteBadge");
        QCOMPARE(badge->text(), QString("2"));
        QCOMPARE(editor.document().notes[2].comment, QString("移动后的批注"));
        QTest::mouseClick(movementCard->findChild<QLabel *>("noteCoordinates"), Qt::LeftButton);
        auto movementText = editor.findChild<QPlainTextEdit *>("noteText_" + movementId);
        QTRY_VERIFY(movementText->hasFocus());
        finishInlineNote(editor, "移动的说明", movementId);
        QCOMPARE(editor.document().notes[1].id, movementId);
        QCOMPARE(badge->text(), QString("2"));
        QCOMPARE(count->text(), QString("批注 3 条"));
        auto saved = serializeDocument(editor.document(), true);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = directory.filePath("ordered.edithere");
        saveBytes(path, saved);
        const auto loaded = loadDocument(path);
        QCOMPARE(loaded.notes.size(), 3);
        QCOMPARE(loaded.notes[1].id, movementId);
        editor.hide();
    }
    void deletingMovementRestoresLayoutAndSupportsHistory_data() {
        QTest::addColumn<bool>("withText");
        QTest::addColumn<bool>("focused");
        QTest::newRow("empty movement") << false << false;
        QTest::newRow("written movement") << true << false;
        QTest::newRow("empty movement while editing") << false << true;
        QTest::newRow("written movement while editing") << true << true;
    }
    void deletingMovementRestoresLayoutAndSupportsHistory() {
        QFETCH(bool, withText);
        QFETCH(bool, focused);
        Editor editor;
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note ordinary; ordinary.point = {100, 110}; ordinary.comment = "先添加的普通批注";
        ordinary.recognizedText = {{"text", "保留识别"}, {"engine", "fixture"}};
        document.notes = {ordinary};
        editor.setDocument(document); editor.resize(1240, 820);
        editor.findChild<QPushButton *>("explodeButton")->click();
        auto layout = editor.layoutCanvas(); layout->zoomRequested(1.0);
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {140, 90}));
        QVERIFY(!layout->selected().isEmpty());
        layout->transformSelection(QRectF(440, 60, 180, 135));
        QCOMPARE(editor.document().notes.size(), 2);
        const auto movementId = editor.document().notes[1].id;
        if (withText) finishInlineNote(editor, "后添加的位移批注", movementId);
        const auto objects = exportFeedback(editor.document())["objects"].toArray();
        QCOMPARE(objects.size(), 2);
        QCOMPARE(objects[0].toObject()["annotations"].toArray()[0].toObject()["number"].toInt(), 1);
        QVERIFY(objects[1].toObject().contains("movement"));
        for (const auto &object : objects) {
            QVERIFY(!object.toObject().contains("movements")); QVERIFY(!object.toObject().contains("result"));
        }
        const auto imported = loadFeedback(exportFeedback(editor.document(), true), {});
        QCOMPARE(imported.notes.size(), 2);
        QCOMPARE(imported.notes[0].comment, ordinary.comment);
        QVERIFY(imported.notes[1].movementSource.has_value());
        QCOMPARE(imported.notes[1].comment.isEmpty(), !withText);
        const auto movedLayout = editor.document().layout;
        const auto movedNotes = editor.document().notes;
        QTest::qWait(20); // Aim after the initial show/resize has laid out the visible buttons.
        auto card = editor.findChild<QWidget *>("noteText_" + movementId)->parentWidget();
        QPushButton *remove = nullptr;
        for (auto button : card->findChildren<QPushButton *>()) if (button->toolTip() == "删除批注") remove = button;
        QVERIFY(remove);
        if (focused) {
            auto input = editor.findChild<QPlainTextEdit *>("noteText_" + movementId);
            input->setFocus(); QTRY_VERIFY(input->hasFocus());
        }
        QPointer<QPushButton> heldButton = remove;
        QSignalSpy clicks(remove, &QPushButton::clicked);
        const QPoint pressedAt = remove->mapToGlobal(remove->rect().center());
        QTest::mousePress(remove, Qt::LeftButton, Qt::NoModifier, remove->mapFromGlobal(pressedAt));
        QTest::qWait(25); // Focus-out and layout updates can run before release.
        QVERIFY(heldButton); QVERIFY(heldButton->isDown());
        QTest::mouseRelease(heldButton, Qt::LeftButton, Qt::NoModifier, heldButton->mapFromGlobal(pressedAt));
        QCOMPARE(clicks.size(), 1);
        QCOMPARE(editor.document().notes, document.notes);
        QCOMPARE(renderLayout(editor.document().image, *editor.document().layout).convertToFormat(QImage::Format_ARGB32), document.image);
        QVERIFY(movementMarkers(*editor.document().layout, editor.document().notes).isEmpty());
        QVERIFY(!exportFeedback(editor.document())["objects"].toArray()[0].toObject().contains("movement"));
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().layout, movedLayout); QCOMPARE(editor.document().notes, movedNotes);
        toolButton(editor, "重做")->click();
        QCOMPARE(editor.document().notes, document.notes);
        QVERIFY(movementMarkers(*editor.document().layout, editor.document().notes).isEmpty());
    }
    void deletingOrphanMovementRestoresLayout() {
        Editor editor; auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        const auto group = document.layout->groups.first().id;
        transformLayoutGroup(*document.layout, group, {440, 60, 180, 135});
        editor.setDocument(document); editor.resize(1240, 820);
        QWidget *card = nullptr;
        for (auto candidate : editor.findChildren<QWidget *>("noteCard"))
            if (candidate->property("orphanMovement").toBool()) card = candidate;
        QVERIFY(card);
        QPushButton *remove = nullptr;
        for (auto button : card->findChildren<QPushButton *>()) if (button->toolTip() == "删除批注") remove = button;
        QVERIFY(remove); QTest::mouseClick(remove, Qt::LeftButton);
        QVERIFY(editor.document().notes.isEmpty());
        QCOMPARE(renderLayout(editor.document().image, *editor.document().layout).convertToFormat(QImage::Format_ARGB32), document.image);
        QVERIFY(exportFeedback(editor.document())["objects"].toArray().isEmpty());
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().layout, document.layout);
        QVERIFY(editor.document().notes.isEmpty());
    }
    void deletingOrphanMovementWhileAnotherNoteIsBeingEdited() {
        Editor editor; auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        const auto group = document.layout->groups.first().id;
        transformLayoutGroup(*document.layout, group, {440, 60, 180, 135});
        Note ordinary; ordinary.isGlobal = true; ordinary.comment = "先前的意见";
        document.notes = {ordinary};
        editor.setDocument(document); editor.resize(1240, 820);
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + ordinary.id); QVERIFY(input);
        input->setFocus(); QTRY_VERIFY(input->hasFocus());
        input->setPlainText("刚刚修改的意见");
        QCOMPARE(editor.document().notes.first().comment, QString("刚刚修改的意见"));
        QWidget *card = nullptr;
        for (auto candidate : editor.findChildren<QWidget *>("noteCard"))
            if (candidate->property("orphanMovement").toBool() && candidate->isVisible()) card = candidate;
        QVERIFY(card);
        QPushButton *remove = nullptr;
        for (auto button : card->findChildren<QPushButton *>()) if (button->toolTip() == "删除批注") remove = button;
        QVERIFY(remove);
        QPointer<QPushButton> heldButton = remove;
        QSignalSpy clicks(remove, &QPushButton::clicked);
        const QPoint pressedAt = remove->mapToGlobal(remove->rect().center());
        QTest::mousePress(remove, Qt::LeftButton, Qt::NoModifier, remove->mapFromGlobal(pressedAt));
        QTest::qWait(25);
        QVERIFY(heldButton); QVERIFY(heldButton->isDown());
        QTest::mouseRelease(heldButton, Qt::LeftButton, Qt::NoModifier, heldButton->mapFromGlobal(pressedAt));
        QCOMPARE(clicks.size(), 1);
        QCOMPARE(editor.document().notes.size(), 1);
        QCOMPARE(editor.document().notes.first().comment, QString("刚刚修改的意见"));
        QCOMPARE(renderLayout(editor.document().image, *editor.document().layout).convertToFormat(QImage::Format_ARGB32), document.image);
        toolButton(editor, "撤销")->click();
        QCOMPARE(editor.document().layout, document.layout);
        QCOMPARE(editor.document().notes.first().comment, QString("刚刚修改的意见"));
    }
    void emptyMovementAnnotationFollowsItsBlock() {
        Editor editor;
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        editor.setDocument(document);
        editor.resize(1240, 820);
        editor.findChild<QPushButton *>("explodeButton")->click();
        auto layout = editor.layoutCanvas();
        QVERIFY(layout);
        layout->zoomRequested(1.0);
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 110}));
        QVERIFY(!layout->selected().isEmpty());
        const auto home = layout->selectionBounds();
        layout->transformSelection(QRectF(440, 60, 120, 90));
        QCOMPARE(editor.document().notes.size(), 1);
        QVERIFY(editor.document().notes.first().movementSource.has_value());
        // Putting the block back leaves no movement, and an empty movement annotation
        // has nothing else to stand on.
        layout->transformSelection(home);
        QVERIFY(editor.document().notes.isEmpty());
        QVERIFY(movementMarkers(*editor.document().layout, editor.document().notes).isEmpty());
        QCOMPARE(editor.findChild<QLabel *>("noteCount")->text(), QString("批注 0 条"));
        // Text written for a movement is feedback of its own and outlives the block
        // returning to its place.
        layout->transformSelection(QRectF(440, 60, 120, 90));
        const QString movementId = editor.document().notes.first().id;
        finishInlineNote(editor, "这一格挪到右边", movementId);
        auto reset = editor.findChild<QPushButton *>("resetDetectedRegion");
        auto dismiss = editor.findChild<QPushButton *>("dismissLayoutRegion");
        QVERIFY(reset && dismiss && reset->isVisible() && dismiss->isVisible());
        reset->click();
        QCOMPARE(layout->selectionBounds(), home);
        QVERIFY(reset->isHidden() && dismiss->isVisible());
        layout->transformSelection(QRectF(440, 60, 120, 90));
        QTest::keyClick(layout, Qt::Key_Delete);
        QVERIFY(layout->selected().isEmpty());
        QVERIFY(dismiss->isHidden());
        QVERIFY(exportLayoutChanges(layout->state()).isEmpty());
        QCOMPARE(editor.document().notes.size(), 1);
        QCOMPARE(editor.document().notes.first().id, movementId);
        QVERIFY(!editor.document().notes.first().movementSource);
        QCOMPARE(editor.document().notes.first().rect, home.toAlignedRect());
        QCOMPARE(editor.document().notes.first().comment, QString("这一格挪到右边"));
        editor.hide();
    }
    void separateJsonClipboardFormatsAndHelp() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        Editor editor;
        auto preferences = defaultSettings(); preferences.feedbackDir = temporary.path();
        editor.setPreferences(preferences);
        editor.setDocument(gridDocument());
        editor.resize(1280, 850);
        QTest::qWait(60);
        auto text = editor.findChild<QPushButton *>("copyJsonText");
        auto file = editor.findChild<QPushButton *>("copyJson");
        auto options = editor.findChild<QPushButton *>("copyJsonTextOptions");
        QVERIFY(text && file && options && text->isVisible() && file->isVisible() && options->isVisible());
        QCOMPARE(options->parentWidget(), text);
        QVERIFY(text->rect().contains(options->geometry()));
        QStyleOptionButton style; style.initFrom(text);
        const auto contents = text->style()->subElementRect(QStyle::SE_PushButtonContents, &style, text);
        QVERIFY(contents.right() < options->geometry().left());
        QVERIFY(!options->icon().isNull());
        QVERIFY(text->toolTip().contains("默认不携带原图信息"));
        text->click();
        QVERIFY(QApplication::clipboard()->mimeData()->hasText());
        QVERIFY(!QApplication::clipboard()->mimeData()->hasUrls());
        QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("none"));
        auto include = options->findChild<QAction *>("copyJsonTextWithImage");
        auto exclude = options->findChild<QAction *>("copyJsonTextWithoutImage");
        QVERIFY(include && exclude);
        QSignalSpy changes(&editor, &Editor::exportPreferencesChanged);
        include->trigger();
        QCOMPARE(changes.size(), 1);
        text->click();
        const auto embedded = clipboardJson().object()["image"].toObject();
        QCOMPARE(embedded["mode"].toString(), QString("embedded"));
        QVERIFY(embedded["dataUrl"].toString().startsWith("data:image/png;base64,"));
        QCOMPARE(QByteArray::fromBase64(embedded["dataUrl"].toString().section(',', 1).toLatin1()), editor.document().png);
        const auto clipboardBeforeOptions = QApplication::clipboard()->text();
        QSignalSpy copies(text, &QPushButton::clicked);
        QTest::mouseClick(options, Qt::LeftButton);
        QVERIFY(copies.isEmpty());
        auto textMenu = options->findChild<QMenu *>("copyJsonTextOptionsMenu");
        QVERIFY(textMenu && textMenu->isVisible());
        QCOMPARE(QApplication::clipboard()->text(), clipboardBeforeOptions);
        artifact(*textMenu, "json-text-options.png");
        textMenu->close();
        file->click();
        QVERIFY(QApplication::clipboard()->mimeData()->hasUrls());
        QCOMPARE(QApplication::clipboard()->mimeData()->urls().size(), 2);
        QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("file"));
        artifact(editor, "json-actions.png");
        bool checked = false;
        QTimer::singleShot(60, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto copyText = dialog->findChild<QPushButton *>("copyJsonText");
            auto copyFile = dialog->findChild<QPushButton *>("copyJsonFile");
            auto embed = dialog->findChild<QCheckBox *>("feedbackEmbedImage");
            auto dialogOptions = dialog->findChild<QPushButton *>("copyJsonTextOptions");
            QVERIFY(copyText && copyFile && embed && dialogOptions);
            QCOMPARE(dialogOptions->parentWidget(), copyText);
            QVERIFY(copyText->rect().contains(dialogOptions->geometry()));
            QVERIFY(!dialog->findChild<QPushButton *>("saveFeedbackBundle"));
            QVERIFY(!dialog->findChild<QComboBox *>("feedbackImageMode"));
            QVERIFY(!dialog->findChild<QCheckBox *>("feedbackPreview"));
            QVERIFY(!dialog->findChild<QCheckBox *>("compressFeedbackImage"));
            QVERIFY(!embed->isChecked());
            artifact(*dialog, "json-preview-file-mode.png");
            copyText->click();
            QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("embedded"));
            QCOMPARE(QByteArray::fromBase64(clipboardJson().object()["image"].toObject()["dataUrl"].toString().section(',', 1).toLatin1()), editor.document().png);
            dialogOptions->findChild<QAction *>("copyJsonTextWithoutImage")->trigger();
            copyText->click();
            QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("none"));
            embed->setChecked(true);
            copyFile->click();
            QCOMPARE(QApplication::clipboard()->mimeData()->urls().size(), 1);
            QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("embedded"));
            // The file-mode checkbox must not overwrite the independent text choice.
            copyText->click();
            QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("none"));
            artifact(*dialog, "json-preview-actions.png");
            checked = true;
            dialog->accept();
        });
        QTimer::singleShot(3000, &editor, [] { if (auto dialog = QApplication::activeModalWidget()) dialog->close(); });
        editor.exportJson();
        QVERIFY(checked);
        // Main file copy uses the same remembered checkbox choice after closing.
        file->click();
        QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("embedded"));
        text->click();
        QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("none"));
        QTimer::singleShot(60, &editor, [&] {
            if (auto dialog = QApplication::activeModalWidget()) {
                artifact(*dialog, "json-help.png"); dialog->close();
            }
        });
        editor.findChild<QPushButton *>("jsonHelp")->click();
        editor.hide();
    }
    void jsonCopyPreferencesSurviveControllerRestart() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        const auto path = temporary.filePath("settings.ini");
        auto initial = defaultSettings();
        initial.shortcuts["capture"] = {}; initial.shortcuts["annotate"] = {};
        initial.captureOnStartup = false; initial.checkUpdatesOnStartup = false;
        initial.feedbackDir = temporary.filePath("feedback");
        {
            Controller controller(nullptr, initial, path);
            auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
            QVERIFY(tray && tray->contextMenu());
            auto editor = qobject_cast<Editor *>(tray->contextMenu()->parentWidget()); QVERIFY(editor);
            editor->setDocument(gridDocument());
            auto options = editor->findChild<QPushButton *>("copyJsonTextOptions"); QVERIFY(options);
            options->findChild<QAction *>("copyJsonTextWithImage")->trigger();
            QVERIFY(loadSettings(path).copyJsonTextWithImage);
            QCOMPARE(loadSettings(path).imageExportMode, ImageExportMode::File);
            QVERIFY(loadSettings(path).confirmBeforeDiscard);
            bool changed = false;
            QTimer::singleShot(30, editor, [&] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()); QVERIFY(dialog);
                auto embed = dialog->findChild<QCheckBox *>("feedbackEmbedImage"); QVERIFY(embed);
                embed->setChecked(true); changed = true; dialog->accept();
            });
            QTimer::singleShot(2000, editor, [] { if (auto modal = QApplication::activeModalWidget()) modal->close(); });
            editor->exportJson(); QVERIFY(changed);
            QCOMPARE(loadSettings(path).imageExportMode, ImageExportMode::Embedded);
            QVERIFY(loadSettings(path).copyJsonTextWithImage);
            editor->hide();
        }
        {
            Controller controller(nullptr, loadSettings(path), path);
            auto tray = controller.findChild<QSystemTrayIcon *>("edithereTray");
            QVERIFY(tray && tray->contextMenu());
            auto editor = qobject_cast<Editor *>(tray->contextMenu()->parentWidget()); QVERIFY(editor);
            editor->setDocument(gridDocument());
            editor->findChild<QPushButton *>("copyJsonText")->click();
            QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("embedded"));
            editor->findChild<QPushButton *>("copyJson")->click();
            QCOMPARE(QApplication::clipboard()->mimeData()->urls().size(), 1);
            auto options = editor->findChild<QPushButton *>("copyJsonTextOptions");
            options->findChild<QAction *>("copyJsonTextWithoutImage")->trigger();
            QVERIFY(!loadSettings(path).copyJsonTextWithImage);
            QCOMPARE(loadSettings(path).imageExportMode, ImageExportMode::Embedded);
            QVERIFY(loadSettings(path).confirmBeforeDiscard);
            editor->hide();
        }
    }
    void videoJsonCopyUsesIndependentTextAndFileChoices() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        auto first = gridDocument(), second = gridDocument();
        Note note; note.point = {100, 110}; note.comment = "调整第一帧的按钮"; first.notes = {note};
        note.id = uniqueId(); note.comment = "调整第二帧的标题"; second.notes = {note};
        VideoProject project; project.source = "D:/missing/copy-options.mp4"; project.durationMs = 10000;
        project.frames = {{1000000, first}, {2000000, second}};
        Editor editor; auto preferences = defaultSettings(); preferences.feedbackDir = temporary.path();
        preferences.includeFeedbackPreview = true; editor.setPreferences(preferences); editor.setVideoProject(project);
        auto checkImages = [&](const QString &mode) {
            const auto frames = clipboardJson().object()["frames"].toArray(); QCOMPARE(frames.size(), 2);
            for (const auto &frame : frames) {
                const auto image = frame.toObject()["feedback"].toObject()["image"].toObject();
                QCOMPARE(image["mode"].toString(), mode);
                QCOMPARE(image["width"].toInt(), first.image.width());
                QCOMPARE(image["height"].toInt(), first.image.height());
                QCOMPARE(image["sha256"].toString().size(), 64);
                QCOMPARE(image.contains("dataUrl"), mode == "embedded");
                QVERIFY(!image.contains("preview"));
            }
        };
        auto text = editor.findChild<QPushButton *>("copyJsonText");
        auto file = editor.findChild<QPushButton *>("copyJson");
        auto options = editor.findChild<QPushButton *>("copyJsonTextOptions"); QVERIFY(text && file && options);
        text->click(); checkImages("none"); QVERIFY(!QApplication::clipboard()->mimeData()->hasUrls());
        options->findChild<QAction *>("copyJsonTextWithImage")->trigger();
        text->click(); checkImages("embedded");
        file->click(); checkImages("file"); QCOMPARE(QApplication::clipboard()->mimeData()->urls().size(), 3);
        for (const auto &url : QApplication::clipboard()->mimeData()->urls()) QVERIFY(QFileInfo::exists(url.toLocalFile()));
        bool changed = false;
        QTimer::singleShot(30, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()); QVERIFY(dialog);
            QVERIFY(!dialog->findChild<QPushButton *>("saveFeedbackBundle"));
            QVERIFY(!dialog->findChild<QComboBox *>("feedbackImageMode"));
            auto ai = dialog->findChild<QPushButton *>("generateInstructions");
            QVERIFY(!ai || !ai->isVisible());
            auto embed = dialog->findChild<QCheckBox *>("feedbackEmbedImage"); QVERIFY(embed); embed->setChecked(true);
            auto dialogOptions = dialog->findChild<QPushButton *>("copyJsonTextOptions"); QVERIFY(dialogOptions);
            dialogOptions->findChild<QAction *>("copyJsonTextWithoutImage")->trigger();
            dialog->findChild<QPushButton *>("copyJsonFile")->click(); checkImages("embedded");
            QCOMPARE(QApplication::clipboard()->mimeData()->urls().size(), 1);
            dialog->findChild<QPushButton *>("copyJsonText")->click(); checkImages("none");
            changed = true; dialog->accept();
        });
        QTimer::singleShot(3000, &editor, [] { if (auto modal = QApplication::activeModalWidget()) modal->close(); });
        editor.exportJson(); QVERIFY(changed);
        file->click(); checkImages("embedded"); text->click(); checkImages("none");
        editor.hide();
    }
    void compactToolbarKeepsJsonTextOptionsInMoreMenu() {
        auto settings = defaultSettings();
        settings.aiAnalysisEnabled = true;
        Editor editor; editor.setPreferences(settings);
        editor.setDocument(gridDocument()); editor.resize(760, 650); QTest::qWait(60);
        auto options = editor.findChild<QPushButton *>("copyJsonTextOptions");
        auto text = editor.findChild<QPushButton *>("copyJsonText"); QVERIFY(options && text);
        auto ai = editor.findChild<QPushButton *>("generateInstructions");
        QVERIFY(ai && ai->isVisible() && ai->isEnabled());
        QCOMPARE(ai->text(), QString("AI解析"));
        QVERIFY(!ai->property("tool").toBool());
        QVERIFY(!ai->property("primary").toBool());
        QCOMPARE(ai->height(), editor.findChild<QPushButton *>("copyJson")->height());
        QVERIFY(!text->isVisible()); QVERIFY(!options->isVisible());
        artifact(editor, "json-actions-compact.png");
        bool selected = false;
        QTimer::singleShot(30, &editor, [&] {
            auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget()); QVERIFY(menu);
            auto submenu = menu->findChild<QMenu *>("moreCopyJsonTextOptions"); QVERIFY(submenu);
            auto include = submenu->findChild<QAction *>("moreCopyJsonTextWithImage"); QVERIFY(include && include->isEnabled());
            artifact(*menu, "json-actions-compact-more.png");
            include->trigger(); selected = true; menu->close();
        });
        QTimer::singleShot(2000, &editor, [] { if (auto popup = QApplication::activePopupWidget()) popup->close(); });
        editor.findChild<QPushButton *>("moreActions")->click(); QVERIFY(selected);
        text->click(); QCOMPARE(clipboardJson().object()["image"].toObject()["mode"].toString(), QString("embedded"));
        editor.resize(1280, 850); QTest::qWait(60);
        QVERIFY(text->isVisible() && options->isVisible());
        QVERIFY(text->rect().contains(options->geometry()));
        editor.hide();
    }
    void aiParsingRequiresOptInAndFitsMinimumToolbar() {
        Editor editor;
        editor.show();
        auto ai = editor.findChild<QPushButton *>("generateInstructions");
        QVERIFY(ai);
        QCOMPARE(ai->text(), QString("AI解析"));
        editor.resize(1280, 850);
        QVERIFY(!ai->isVisible());
        auto settings = defaultSettings();
        settings.aiAnalysisEnabled = true;
        editor.setPreferences(settings);
        QTRY_VERIFY(ai->isVisible());
        QVERIFY(!ai->isEnabled()); // The empty home still exposes the feature.
        editor.setDocument(gridDocument());
        QTRY_VERIFY(ai->isEnabled());
        artifact(editor, "ai-toolbar-desktop-light.png");
        for (int width : {1280, 960, 760, 740}) {
            editor.resize(width, 650);
            QTRY_VERIFY(ai->isVisible());
            QVERIFY(QRect(QPoint(), editor.size()).contains(QRect(ai->mapTo(&editor, QPoint()), ai->size())));
        }
        artifact(editor, "ai-toolbar-minimum-light.png");
        applyTheme(ThemeMode::Dark);
        editor.setPreferences(settings);
        QTest::qWait(1);
        artifact(editor, "ai-toolbar-minimum-dark.png");
        editor.setPreferences(defaultSettings());
        QVERIFY(!ai->isVisible());
        applyTheme(ThemeMode::Light);
        editor.hide();
    }
    void feedbackFileClipboardIncludesOriginalWithoutLegacyPreview() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        Editor editor; auto preferences = defaultSettings(); preferences.feedbackDir = temporary.path();
        preferences.imageExportMode = ImageExportMode::File; preferences.includeFeedbackPreview = true;
        editor.setPreferences(preferences);
        auto document = gridDocument(); Note note; note.point = {100, 100}; note.comment = "Move this control"; document.notes.append(note);
        editor.setDocument(document);
        editor.findChild<QPushButton *>("copyJson")->click();
        const auto urls = QApplication::clipboard()->mimeData()->urls(); QCOMPARE(urls.size(), 2);
        const QString jsonPath = urls.first().toLocalFile();
        QCOMPARE(QFileInfo(jsonPath).fileName(), QString("Move this control.json"));
        QFile json(jsonPath); QVERIFY(json.open(QIODevice::ReadOnly));
        const auto feedback = QJsonDocument::fromJson(json.readAll()).object(); const auto image = feedback["image"].toObject();
        QCOMPARE(image["mode"].toString(), QString("file")); QVERIFY(!image.contains("preview"));
        const QDir directory = QFileInfo(jsonPath).dir();
        for (const auto &url : urls) { QVERIFY(QFileInfo::exists(url.toLocalFile())); QCOMPARE(QFileInfo(url.toLocalFile()).absolutePath(), directory.absolutePath()); }
        QVERIFY(directory.entryList({"*.annotated.jpg"}, QDir::Files).isEmpty());
        const auto restored = loadDocument(jsonPath); QCOMPARE(restored.image, document.image); QCOMPARE(restored.notes.first().comment, note.comment);
        // A second copy must not overwrite the first bundle's image references.
        editor.findChild<QPushButton *>("copyJson")->click();
        QVERIFY(QApplication::clipboard()->mimeData()->urls().first().toLocalFile() != jsonPath);
        QVERIFY(QFileInfo::exists(jsonPath));
        editor.hide();
    }
    void feedbackClipboardNamesAreSafeAndUseTheFirstComment() {
        QTemporaryDir temporary; QVERIFY(temporary.isValid());
        Editor editor; auto preferences = defaultSettings(); preferences.feedbackDir = temporary.path();
        editor.setPreferences(preferences);
        auto document = gridDocument();
        Note note; note.comment = "../改成蓝色:  按钮?\n下一行"; document.notes.append(note);
        editor.setDocument(document);
        editor.findChild<QPushButton *>("copyJson")->click();
        const auto path = QApplication::clipboard()->mimeData()->urls().first().toLocalFile();
        QCOMPARE(QFileInfo(path).fileName(), QString("_改成蓝色_ 按钮_ 下一行.json"));
        QVERIFY(QFileInfo::exists(path));
        document.notes = {note}; document.notes[0].comment = "CON";
        editor.setDocument(document); editor.findChild<QPushButton *>("copyJson")->click();
        QCOMPARE(QFileInfo(QApplication::clipboard()->mimeData()->urls().first().toLocalFile()).fileName(), QString("_CON.json"));
        document.notes.clear(); editor.setDocument(document); editor.findChild<QPushButton *>("copyJson")->click();
        QCOMPARE(QFileInfo(QApplication::clipboard()->mimeData()->urls().first().toLocalFile()).fileName(), QString("feedback.json"));
        editor.hide();
    }
    void primaryCopiesCompleteJsonAndSmallButtonOpensPreview() {
        Editor editor;
        editor.setDocument(gridDocument());
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto copy = editor.findChild<QPushButton *>("copyJson");
        auto view = editor.findChild<QPushButton *>("exportJson");
        QVERIFY(copy && view && copy->isVisible() && view->isVisible());
        QCOMPARE(copy->text(), QString("复制 JSON 与图片"));
        QVERIFY(copy->property("primary").toBool());
        QCOMPARE(view->text(), QString("查看 JSON"));
        QVERIFY(!view->property("primary").toBool());
        QCOMPARE(view->toolTip(), QString("查看 JSON"));
        QVERIFY(copy->width() >= view->width());
        editor.findChild<QPushButton *>("addGlobalNote")->click();
        auto input = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
        QVERIFY(input);
        QTRY_VERIFY(input->hasFocus());
        input->setPlainText("  复制按钮应当提交正在编辑的意见，并包含完整原图。  ");
        QApplication::clipboard()->clear();
        copy->click();
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        QCOMPARE(editor.document().notes.size(), 1);
        QCOMPARE(editor.document().notes[0].comment, QString("复制按钮应当提交正在编辑的意见，并包含完整原图。"));
        const auto expected = exportFeedback(editor.document());
        QTRY_COMPARE(stableFeedback(clipboardJson().object()), stableFeedback(expected));
        QCOMPARE(QApplication::clipboard()->mimeData()->urls().size(), 2);
        const QString imagePath = QApplication::clipboard()->mimeData()->urls().at(1).toLocalFile();
        QFile imageFile(imagePath); QVERIFY(imageFile.open(QIODevice::ReadOnly));
        QCOMPARE(imageFile.readAll(), editor.document().png);
        bool opened = false;
        QTimer::singleShot(60, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto preview = dialog->findChild<QPlainTextEdit *>();
            auto embedded = dialog->findChild<QCheckBox *>("feedbackEmbedImage");
            QVERIFY(preview && embedded && !embedded->isChecked());
            auto json = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
            QCOMPARE(json["image"].toObject()["mode"].toString(), QString("file"));
            json.remove("image"); // The readable preview abbreviates only the base64 value.
            auto withoutImage = expected;
            withoutImage.remove("image");
            QCOMPARE(stableFeedback(json), stableFeedback(withoutImage));
            opened = true;
            dialog->reject();
        });
        QTimer::singleShot(1800, &editor, [] { if (auto modal = QApplication::activeModalWidget()) modal->close(); });
        view->click();
        QVERIFY(opened);
        editor.hide();
    }
    void canvasIgnoresHorizontalAndZeroWheelEvents() {
        auto document = gridDocument();
        Canvas canvas;
        canvas.setDocument(&document);
        canvas.setMode(Canvas::Smart);
        canvas.show();
        QTest::qWait(20);
        const QPoint position(120, 195);
        auto sendWheel = [&](QPoint delta, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
                             Qt::ScrollPhase phase = Qt::NoScrollPhase) {
            QWheelEvent event(QPointF(position), QPointF(canvas.mapToGlobal(position)), QPoint(), delta,
                              Qt::NoButton, modifiers, phase, false);
            QApplication::sendEvent(&canvas, &event);
        };
        QSignalSpy hints(&canvas, &Canvas::hintChanged);
        QSignalSpy zooms(&canvas, &Canvas::zoomRequested);
        QSignalSpy edits(&canvas, &Canvas::editRequested);
        sendWheel({0, 120});
        QCOMPARE(hints.size(), 1);
        sendWheel({120, 0});
        sendWheel({}, Qt::NoModifier, Qt::ScrollEnd);
        QCOMPARE(hints.size(), 1);
        QVERIFY(zooms.isEmpty());
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, position);
        QCOMPARE(edits.size(), 1);
        QCOMPARE(qvariant_cast<Note>(edits.first().first()).rect, QRect(60, 150, 240, 90));

        sendWheel({120, 0}, Qt::ControlModifier);
        sendWheel({}, Qt::ControlModifier, Qt::ScrollEnd);
        canvas.setMode(Canvas::Point);
        sendWheel({120, 0});
        sendWheel({}, Qt::NoModifier, Qt::ScrollEnd);
        QVERIFY(zooms.isEmpty());
        sendWheel({0, -120});
        QCOMPARE(zooms.size(), 1);
        QVERIFY(zooms.first().first().toDouble() < canvas.zoom());
    }
    void explosionCutsInsideDetectionAndDismissesWithoutErasing() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), {{{40, 40, 600, 440}, manualTarget()}});
        Note existing;
        existing.point = {100, 100};
        existing.comment = "保留已有意见";
        document.notes.append(existing);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(60);
        editor.findChild<QPushButton *>("explodeButton")->click();
        auto canvas = editor.layoutCanvas();
        QVERIFY(canvas);
        canvas->zoomRequested(1.0);
        auto dismiss = editor.findChild<QPushButton *>("dismissLayoutRegion");
        QVERIFY(dismiss && dismiss->isHidden());
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {320, 280}));
        QVERIFY(dismiss->isVisible());
        dismiss->click();
        const auto dismissed = canvas->state();
        QCOMPARE(dismissed.groups.size(), 1);
        QCOMPARE(renderLayout(document.image, dismissed).convertToFormat(QImage::Format_ARGB32), document.image);
        QCOMPARE(editor.document().notes, document.notes);
        auto undo = toolButton(editor, "撤销");
        QVERIFY(undo && undo->isEnabled());
        undo->click();
        QCOMPARE(canvas->state(), *document.layout);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {320, 280}));
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(canvas->state(), dismissed);
        undo->click();

        // Start on an existing pin inside the detected parent. The rectangle
        // tool must win, then let the next drag move just this new cut.
        editor.findChild<QPushButton *>("mode_rect")->click();
        drag(canvas, {100, 100}, {220, 180});
        QCOMPARE(canvas->selectionBounds(), QRectF(100, 100, 120, 80));
        QVERIFY(!canvas->drawingMode() && dismiss->isVisible());
        QCOMPARE(dismiss->parentWidget(), canvas->parentWidget());
        const auto beforeMove = dismiss->geometry();
        QVERIFY(beforeMove.bottom() < canvas->mapToParent(canvasPoint(canvas, {160, 100})).y());
        QVERIFY(exportLayoutChanges(canvas->state()).isEmpty());
        drag(canvas, {160, 140}, {350, 300});
        QCOMPARE(canvas->selectionBounds(), QRectF(290, 260, 120, 80));
        const auto moved = renderLayout(document.image, canvas->state());
        QCOMPARE(moved.pixelColor(160, 140).alpha(), 0);
        QCOMPARE(moved.pixelColor(350, 300), document.image.pixelColor(160, 140));
        QCOMPARE(moved.pixelColor(70, 70), document.image.pixelColor(70, 70));
        QCOMPARE(editor.document().notes.size(), 2);
        QVERIFY(editor.document().notes.last().movementSource.has_value());
        QCOMPARE(dismiss->pos() - beforeMove.topLeft(), QPoint(190, 160));
        const auto beforeDismiss = canvas->state();
        const auto oldPosition = canvas->pos();
        canvas->move(0, -255);
        QVERIFY(dismiss->geometry().top() > canvas->mapToParent(canvasPoint(canvas, {350, 340})).y());
        canvas->move(-401, -255);
        QVERIFY(dismiss->isVisible());
        QVERIFY(dismiss->parentWidget()->rect().contains(dismiss->geometry()));
        canvas->move(-420, -255);
        QVERIFY(dismiss->isHidden());
        canvas->move(oldPosition);
        QVERIFY(dismiss->isVisible());
        QTest::mouseClick(dismiss, Qt::LeftButton);
        QVERIFY(dismiss->isHidden());
        QVERIFY(canvas->selected().isEmpty());
        QCOMPARE(canvas->state().groups.size(), 2);
        QCOMPARE(canvas->state().groups.first().id, document.layout->groups.first().id);
        QCOMPARE(renderLayout(document.image, canvas->state()).convertToFormat(QImage::Format_ARGB32),
                 document.image);
        QCOMPARE(editor.document().notes, document.notes);
        undo->click();
        QCOMPARE(canvas->state(), beforeDismiss);
        QCOMPARE(editor.document().notes.size(), 2);
        toolButton(editor, "重做")->click();
        QCOMPARE(editor.document().notes, document.notes);
        QVERIFY(exportLayoutChanges(canvas->state()).isEmpty());
    }
    void dismissFreshManualCutDuringNoteEntry() {
        Editor editor;
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), {});
        editor.setDocument(document);
        editor.resize(1240, 820);
        editor.explode();
        auto canvas = editor.layoutCanvas();
        auto dismiss = editor.findChild<QPushButton *>("dismissLayoutRegion");
        QVERIFY(canvas && dismiss);
        canvas->zoomRequested(1.0);
        editor.findChild<QPushButton *>("mode_rect")->click();
        drag(canvas, {150, 150}, {280, 210});
        QCOMPARE(editor.document().notes.size(), 1);
        auto draft = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.first().id);
        QVERIFY(draft);
        QTRY_VERIFY(draft->hasFocus());
        QVERIFY(dismiss->isVisible());
        QTest::mouseClick(dismiss, Qt::LeftButton);
        QVERIFY(editor.document().notes.isEmpty());
        QCOMPARE(canvas->state().groups.size(), 1);
        QVERIFY(dismiss->isHidden());

        editor.findChild<QPushButton *>("mode_rect")->click();
        drag(canvas, {150, 150}, {280, 210});
        QCOMPARE(editor.document().notes.size(), 1);
        draft = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.first().id);
        QVERIFY(draft);
        QTRY_VERIFY(draft->hasFocus());
        draft->setPlainText("保留意见");
        QTest::mouseClick(dismiss, Qt::LeftButton);
        QCOMPARE(canvas->state().groups.size(), 1);
        QCOMPARE(editor.document().notes.size(), 1);
        QCOMPARE(editor.document().notes.first().comment, QString("保留意见"));
        QCOMPARE(editor.document().notes.first().rect, QRect(150, 150, 130, 60));
    }
    void fastCanvasDragsUseReleaseCoordinates() {
        auto document = gridDocument();
        Note note;
        note.isPoint = false;
        note.rect = {60, 60, 120, 90};
        note.comment = "Move this";
        document.notes = {note};
        const QPoint start(120, 105), end(155, 140);
        const auto destination = note.rect.translated(end - start);
        // Deliver only press and release, without synthesising a move in between.
        auto drag = [&](QWidget &canvas) {
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(start), QPointF(canvas.mapToGlobal(start)),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&canvas, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(end), QPointF(canvas.mapToGlobal(end)),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(&canvas, &release);
        };
        Canvas annotations;
        annotations.setDocument(&document);
        annotations.setMode(Canvas::Adjust);
        QSignalSpy geometry(&annotations, &Canvas::geometryChanged);
        drag(annotations);
        QCOMPARE(geometry.size(), 1);
        QCOMPARE(qvariant_cast<Note>(geometry.first().first()).rect, destination);

        const auto baseline = createLayout(document.image.size(), {{note.rect, manualTarget()}});
        LayoutCanvas layout(document.image, baseline);
        QSignalSpy changes(&layout, &LayoutCanvas::changed);
        drag(layout);
        QCOMPARE(changes.size(), 1);
        QCOMPARE(layout.selectionBounds(), QRectF(destination));
        layout.undo();
        QCOMPARE(layout.state(), baseline);
    }
    void explosionCancelsInterruptedGesturesAndPreservesSelectionOnFocusChange() {
        auto document = gridDocument();
        const auto baseline = createLayout(document.image.size(), document.candidates);
        LayoutCanvas canvas(document.image, baseline);
        LayoutInspector inspector(&canvas);
        canvas.show();
        QTest::qWait(20);
        QSignalSpy changes(&canvas, &LayoutCanvas::changed);
        const QPoint start(100, 110), end(140, 135);
        auto pointerMove = [&](QPoint position, Qt::MouseButtons buttons) {
            QMouseEvent event(QEvent::MouseMove, QPointF(position), QPointF(canvas.mapToGlobal(position)),
                              Qt::NoButton, buttons, Qt::NoModifier);
            QApplication::sendEvent(&canvas, &event);
        };
        auto loseFocus = [&](Qt::FocusReason reason) {
            QFocusEvent event(QEvent::FocusOut, reason);
            QApplication::sendEvent(&canvas, &event);
        };
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, start);
        pointerMove(end, Qt::LeftButton);
        QVERIFY(canvas.state() != baseline);
        QVERIFY(changes.isEmpty());
        loseFocus(Qt::ActiveWindowFocusReason);
        QVERIFY(canvas.state() == baseline);
        QVERIFY(canvas.selected().isEmpty());
        pointerMove(end + QPoint(50, 25), Qt::NoButton);
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(canvas.state() == baseline);
        QVERIFY(changes.isEmpty());

        canvas.setDrawing(true);
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, start);
        pointerMove(end, Qt::LeftButton);
        loseFocus(Qt::ActiveWindowFocusReason);
        QVERIFY(!canvas.drawingMode());
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, end);
        QVERIFY(canvas.state() == baseline);
        QVERIFY(changes.isEmpty());

        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, start);
        const auto selected = canvas.selected();
        QVERIFY(!selected.isEmpty());
        loseFocus(Qt::MouseFocusReason);
        QCOMPARE(canvas.selected(), selected);
        QVERIFY(canvas.state() == baseline);
        auto x = inspector.findChild<QDoubleSpinBox *>("layoutX");
        QVERIFY(x && x->isEnabled());
        x->setValue(80);
        QVERIFY(QMetaObject::invokeMethod(x, "editingFinished", Qt::DirectConnection));
        QCOMPARE(canvas.selectionBounds().x(), 80.0);
        QCOMPARE(changes.size(), 1);
    }
    void explosionWaveRestartsAndFinishesWithoutTakingInput() {
        QWidget host;
        host.resize(480, 320);
        QPlainTextEdit input(&host);
        input.setGeometry(host.rect());
        ExplosionWave wave(&host);
        wave.setGeometry(host.rect());
        host.show();
        input.setFocus();
        QTRY_VERIFY(input.hasFocus());

        auto animation = wave.findChild<QVariantAnimation *>("explosionWaveAnimation");
        QVERIFY(animation);
        QVERIFY(animation->duration() > 0);
        QVERIFY(wave.isHidden());
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        QVERIFY(wave.testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(wave.focusPolicy(), Qt::NoFocus);
        QSignalSpy finished(animation, &QVariantAnimation::finished);

        wave.start();
        QVERIFY(wave.isVisible());
        QCOMPARE(animation->state(), QAbstractAnimation::Running);
        QVERIFY(input.hasFocus());
        const auto hit = host.childAt(host.rect().center());
        QVERIFY(hit && (hit == &input || input.isAncestorOf(hit)));
        animation->setCurrentTime(animation->duration() / 2);
        QVERIFY(animation->currentTime() > 0);

        wave.start();
        QCOMPARE(animation->currentTime(), 0);
        QCOMPARE(animation->state(), QAbstractAnimation::Running);
        QVERIFY(wave.isVisible());
        QVERIFY(input.hasFocus());
        QVERIFY(finished.isEmpty());

        // Advance near the end, then let the animation's own timer finish the lifecycle.
        animation->setCurrentTime(animation->duration() - 1);
        QTRY_VERIFY_WITH_TIMEOUT(wave.isHidden(), 1000);
        QCOMPARE(finished.size(), 1);
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        QSignalSpy frames(animation, &QVariantAnimation::valueChanged);
        QTest::qWait(60);
        QVERIFY(frames.isEmpty());
        QVERIFY(input.hasFocus());
    }
    void explosionWaveHidingCancelsTheAnimationAndCanRestart() {
        QWidget host;
        host.resize(480, 320);
        ExplosionWave wave(&host);
        wave.setGeometry(host.rect());
        host.show();
        auto animation = wave.findChild<QVariantAnimation *>("explosionWaveAnimation");
        QVERIFY(animation);
        QSignalSpy finished(animation, &QVariantAnimation::finished);

        wave.start();
        animation->setCurrentTime(animation->duration() / 3);
        wave.hide();
        QVERIFY(wave.isHidden());
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        const int stoppedTime = animation->currentTime();
        QSignalSpy frames(animation, &QVariantAnimation::valueChanged);
        QTest::qWait(60);
        QCOMPARE(animation->currentTime(), stoppedTime);
        QVERIFY(frames.isEmpty());
        QVERIFY(finished.isEmpty());

        wave.start();
        QVERIFY(wave.isVisible());
        QCOMPARE(animation->currentTime(), 0);
        QCOMPARE(animation->state(), QAbstractAnimation::Running);
        host.hide();
        QVERIFY(!wave.isVisible());
        QCOMPARE(animation->state(), QAbstractAnimation::Stopped);
        QVERIFY(finished.isEmpty());
    }
    void explosionSelectionTransformAndManualRegion() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto imageScroll = editor.findChild<QScrollArea *>("imageWell");
        auto explode = editor.findChild<QPushButton *>("explodeButton");
        QVERIFY(imageScroll && explode && explode->isEnabled());
        const QRect geometry = editor.geometry();
        const QSize viewport = imageScroll->viewport()->size();
        explode->click();
        auto canvas = editor.layoutCanvas();
        QVERIFY(canvas && editor.explosionActive() && explode->isChecked());
        QVERIFY(!editor.document().dirty);
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        QCOMPARE(canvas->window(), &editor);
        QVERIFY(!editor.windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QTest::qWait(30);
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);

        auto animation = editor.findChild<QVariantAnimation *>("explosionWaveAnimation");
        auto wave = editor.findChild<QWidget *>("explosionWave");
        QVERIFY(animation && wave && wave->isVisible());
        QVERIFY(wave->testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(animation->state(), QAbstractAnimation::Running);
        animation->pause();
        animation->setCurrentTime(400);
        artifact(editor, "inline-wave.png");
        animation->resume();

        const QPointF three(120, 195);
        QTest::mouseMove(canvas, canvasPoint(canvas, three));
        for (int i = 0; i < 3; ++i)
            wheel(canvas, three);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, three));
        QCOMPARE(canvas->selectionBounds(), QRectF(60, 60, 240, 270));

        auto clear = editor.findChild<QPushButton *>("clearLayoutSelection");
        QVERIFY(clear);
        clear->click();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {100, 110}));
        QCOMPARE(canvas->selectionBounds(), QRectF(60, 60, 120, 90));
        const QStringList selection = canvas->selected();
        const QString firstId = selection.isEmpty() ? QString() : selection.first();

        auto before = canvas->selectionBounds();
        const QPointF east(before.right(), before.center().y());
        drag(canvas, east, east + QPointF(40, 0));
        auto afterEdge = canvas->selectionBounds();
        QVERIFY(afterEdge.width() > before.width() + 35);
        QVERIFY(qAbs(afterEdge.height() - before.height()) < 0.01);
        QCOMPARE(canvas->selected(), QStringList(firstId));

        const QPointF corner = afterEdge.bottomRight();
        drag(canvas, corner, corner + QPointF(48, 27));
        const auto afterCorner = canvas->selectionBounds();
        QVERIFY(afterCorner.width() > afterEdge.width());
        QVERIFY(qAbs(afterCorner.width() / afterCorner.height() - afterEdge.width() / afterEdge.height()) <
                0.001);
        wheel(canvas, afterCorner.center());
        const auto afterWheel = canvas->selectionBounds();
        QVERIFY(afterWheel.width() > afterCorner.width());
        QVERIFY(qAbs(afterWheel.width() / afterWheel.height() - afterCorner.width() / afterCorner.height()) <
                0.001);

        auto x = editor.findChild<QDoubleSpinBox *>("layoutX");
        QVERIFY(x && x->isEnabled());
        x->setValue(440.25);
        QVERIFY(QMetaObject::invokeMethod(x, "editingFinished", Qt::DirectConnection));
        QVERIFY(qAbs(canvas->selectionBounds().x() - 440.25) < 0.01);
        const auto moved = renderLayout(document.image, canvas->state());
        QCOMPARE(moved.pixelColor(120, 105).alpha(), 0);
        QVERIFY(moved.pixelColor(460, 105).alpha() > 0);

        const auto beforeManual = canvas->state();
        auto manual = editor.findChild<QPushButton *>("mode_rect");
        QVERIFY(manual);
        manual->click();
        QVERIFY(canvas->drawingMode());
        drag(canvas, {200, 165}, {270, 215});
        QCOMPARE(canvas->state().groups.size(), beforeManual.groups.size() + 1);
        QVERIFY(!canvas->selected().isEmpty());
        QVERIFY(!canvas->drawingMode());
        const auto afterManual = canvas->state();
        // Moving the block above is already an annotation, so the manual draft is
        // the second one and stays behind it.
        QCOMPARE(editor.document().notes.size(), 2);
        QVERIFY(editor.document().notes.first().movementSource.has_value());
        auto manualDraft = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
        QVERIFY(manualDraft);
        QTRY_VERIFY(manualDraft->hasFocus());
        canvas->setFocus();
        QTRY_COMPARE(editor.document().notes.size(), 1);
        QVERIFY(editor.document().notes.first().movementSource.has_value());
        auto undo = toolButton(editor, "撤销"), redo = toolButton(editor, "重做");
        QVERIFY(undo && redo && undo->isEnabled());
        undo->click();
        QVERIFY(canvas->state() == beforeManual);
        QVERIFY(redo->isEnabled());
        redo->click();
        QVERIFY(canvas->state() == afterManual);
        QVERIFY(editor.document().layout == afterManual);

        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier,
                          canvasPoint(canvas, layoutBounds(canvas->state(), firstId).bottomLeft() + QPointF(16, -16)));
        QCOMPARE(canvas->selected(), QStringList(firstId));
        animation->stop();
        wave->hide();
        artifact(editor, "inline-explosion.png");
        const QString folder = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        if (!folder.isEmpty())
            QVERIFY(renderLayout(document.image, canvas->state())
                        .save(QDir(folder).filePath("inline-result.png")));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->selected().isEmpty());
        manual->click();
        QVERIFY(canvas->drawingMode());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->drawingMode());
        QVERIFY(!canvas->drawingMode());
        QVERIFY(editor.isVisible());
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);
        editor.hide();
    }
    void editorRetainsInlineLayoutUntilScreenshotCloses() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note note;
        note.point = {120, 105};
        note.comment = "将第一格移到右侧，批注跟随组件。";
        document.notes.append(note);
        const auto originalNotes = document.notes;
        const auto initialLayout = *document.layout;
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto imageScroll = editor.findChild<QScrollArea *>("imageWell");
        auto explode = editor.findChild<QPushButton *>("explodeButton");
        QVERIFY(imageScroll && explode && explode->isEnabled());
        const QRect geometry = editor.geometry();
        const QSize viewport = imageScroll->viewport()->size();
        explode->click();
        QPointer<LayoutCanvas> canvas = editor.layoutCanvas();
        QVERIFY(canvas && editor.explosionActive());
        QVERIFY(QApplication::activeModalWidget() == nullptr);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {100, 110}));
        QCOMPARE(canvas->selectionBounds(), QRectF(60, 60, 120, 90));
        auto destination = canvas->selectionBounds();
        destination.moveLeft(440);
        canvas->transformSelection(destination);
        QVERIFY(editor.document().layout.has_value());
        QCOMPARE(editor.document().notes[0].point, QPoint(500, 105));
        QCOMPARE(editor.document().notes[0].comment, note.comment);
        const auto appliedNotes = editor.document().notes;
        const auto appliedLayout = *editor.document().layout;
        const auto feedback = exportFeedback(editor.document());
        QCOMPARE(feedback.keys(), QStringList({"annotationSpace", "capture", "image", "objects", "schemaVersion", "tool"}));
        const auto objects = feedback["objects"].toArray();
        bool foundMovement = false;
        for (const auto &value : objects) {
            const auto obj = value.toObject();
            const auto movement = obj["movement"].toObject();
            if (!movement.isEmpty()) {
                foundMovement = true;
                // 源坐标 = from，movements[0].to = to
                QCOMPARE(obj["source"].toObject(),
                         (QJsonObject{{"x1", 60.}, {"y1", 60.}, {"x2", 180.}, {"y2", 150.}}));
                QCOMPARE(movement["rect"].toObject(),
                         (QJsonObject{{"x1", 440.}, {"y1", 60.}, {"x2", 560.}, {"y2", 150.}}));
            }
        }
        QVERIFY(foundMovement);

        auto undo = toolButton(editor, "撤销"), redo = toolButton(editor, "重做");
        QVERIFY(undo && redo && undo->isEnabled());
        undo->click();
        QVERIFY(editor.document().layout == initialLayout);
        QVERIFY(canvas->state() == initialLayout);
        QVERIFY(editor.document().notes == originalNotes);
        QVERIFY(editor.explosionActive());
        QVERIFY(redo->isEnabled());
        redo->click();
        QVERIFY(editor.document().layout == appliedLayout);
        QVERIFY(canvas->state() == appliedLayout);
        QVERIFY(editor.document().notes == appliedNotes);

        // Replaying the decorative wave must preserve the edited result and the active selection.
        auto wave = editor.findChild<ExplosionWave *>("explosionWave");
        auto animation = editor.findChild<QVariantAnimation *>("explosionWaveAnimation");
        QVERIFY(wave && animation);
        canvas->setFocus();
        QTRY_VERIFY(canvas->hasFocus());
        const QStringList selected = canvas->selected();
        const bool dirty = editor.document().dirty;
        const auto feedbackBeforeWave = serializeFeedback(editor.document(), true);
        QSignalSpy layoutChanges(canvas, &LayoutCanvas::changed);
        wave->start();
        animation->setCurrentTime(animation->duration() / 2);
        wave->start();
        animation->setCurrentTime(animation->duration());
        QVERIFY(wave->isHidden());
        QVERIFY(canvas->hasFocus());
        QCOMPARE(canvas->selected(), selected);
        QVERIFY(layoutChanges.isEmpty());
        QVERIFY(editor.document().layout == appliedLayout);
        QVERIFY(canvas->state() == appliedLayout);
        QVERIFY(editor.document().notes == appliedNotes);
        QCOMPARE(editor.document().dirty, dirty);
        QCOMPARE(stableFeedback(serializeFeedback(editor.document(), true)), stableFeedback(feedbackBeforeWave));

        QStringList pieceIds;
        for (const auto &piece : canvas->state().pieces)
            pieceIds.append(piece.id);
        explode->click();
        QVERIFY(!editor.explosionActive() && !explode->isChecked());
        QVERIFY(editor.canvas()->layoutPreview());
        QVERIFY(!canvas->isVisible());
        QVERIFY(editor.document().layout == appliedLayout);
        QVERIFY(editor.document().notes == appliedNotes);
        QTest::qWait(30);
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);
        artifact(editor, "inline-result-preview.png");

        explode->click();
        QVERIFY(editor.explosionActive() && explode->isChecked());
        QCOMPARE(editor.layoutCanvas(), canvas.data());
        QVERIFY(canvas->state() == appliedLayout);
        QStringList resumedIds;
        for (const auto &piece : canvas->state().pieces)
            resumedIds.append(piece.id);
        QCOMPARE(resumedIds, pieceIds);
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);

        bool discarded = false;
        QTimer dismiss;
        connect(&dismiss, &QTimer::timeout, &editor, [&] {
            if (auto prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                if (auto discard = prompt->button(QMessageBox::Discard)) {
                    discarded = true;
                    discard->click();
                }
            }
        });
        QTimer::singleShot(3000, &editor, [] {
            if (auto active = QApplication::activeModalWidget())
                active->close();
        });
        dismiss.start(20);
        editor.close();
        dismiss.stop();
        QVERIFY(discarded);
        QVERIFY(!editor.isVisible());
        QVERIFY(!editor.hasDocument());
        QVERIFY(!editor.document().layout.has_value());
        QVERIFY(editor.layoutCanvas() == nullptr);
        QVERIFY(canvas.isNull());
        QVERIFY(!editor.explosionActive());
        editor.setDocument(gridDocument());
        QVERIFY(editor.hasDocument());
        QVERIFY(editor.layoutCanvas() == nullptr);
        QVERIFY(!editor.document().layout.has_value());
        editor.hide();
    }
    void explosionEditsAndAnnotationsShareResult() {
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(80);
        auto explode = editor.findChild<QPushButton *>("explodeButton");
        auto component = editor.findChild<QPushButton *>("mode_smart");
        auto imageScroll = editor.findChild<QScrollArea *>("imageWell");
        QVERIFY(explode && component && imageScroll);
        explode->click();
        auto layout = editor.layoutCanvas();
        QVERIFY(layout && editor.explosionActive() && explode->isChecked());
        layout->zoomRequested(1.0);
        QCOMPARE(layout->zoom(), 1.0);
        const QRect geometry = editor.geometry();
        const QSize viewport = imageScroll->viewport()->size();
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {100, 110}));
        QCOMPARE(layout->selectionBounds(), QRectF(60, 60, 120, 90));
        const auto componentId = layout->selected();
        layout->transformSelection(QRectF(440, 60, 120, 90));
        const auto movedLayout = *editor.document().layout;
        QCOMPARE(renderLayout(document.image, movedLayout).pixelColor(120, 105).alpha(), 0);

        // Point and rectangle tools annotate the edited image without disabling explosion.
        QTest::keyClick(layout, Qt::Key_P);
        auto result = editor.canvas();
        QCOMPARE(result->mode(), Canvas::Point);
        QVERIFY(result->isVisible() && result->layoutPreview());
        QVERIFY(editor.explosionActive() && explode->isChecked());
        QVERIFY(component->isVisible() && !component->isChecked());
        QCOMPARE(result->zoom(), 1.0);
        QTest::mouseClick(result, Qt::LeftButton, Qt::NoModifier, QPoint(500, 80));
        QCOMPARE(editor.document().notes.size(), 2);
        finishInlineNote(editor, "标题希望更有编辑感。");
        QCOMPARE(editor.document().notes[1].point, QPoint(500, 80));
        QVERIFY(editor.document().layout == movedLayout);

        // A child annotation sits directly below its component, so look cards up
        // by their content instead of assuming they are appended last.
        const auto idOfPoint = [&](QPoint point) {
            for (const auto &note : editor.document().notes)
                if (note.isPoint && note.point == point) return note.id;
            return QString();
        };
        const auto idOfRegion = [&](QRect rect) {
            for (const auto &note : editor.document().notes)
                if (!note.isPoint && note.rect == rect) return note.id;
            return QString();
        };
        // The shared frame tool also starts its annotation immediately in explosion mode.
        editor.findChild<QPushButton *>("mode_rect")->click();
        QVERIFY(layout->isVisible() && layout->drawingMode());
        const auto beforeManualFeedback = exportLayoutChanges(*editor.document().layout);
        drag(layout, {450, 70}, {540, 125});
        QCOMPARE(editor.document().notes.size(), 3);
        const auto frameId = idOfRegion(QRect(450, 70, 90, 55));
        QVERIFY(!frameId.isEmpty());
        auto frameInput = editor.findChild<QPlainTextEdit *>("noteText_" + frameId);
        QVERIFY(frameInput);
        QTRY_VERIFY(frameInput->hasFocus());
        QVERIFY(!layout->drawingMode());
        QCOMPARE(layout->selectionBounds(), QRectF(450, 70, 90, 55));
        QCOMPARE(exportLayoutChanges(*editor.document().layout), beforeManualFeedback);
        auto annotate = editor.findChild<QPushButton *>("annotateComponent");
        QVERIFY(annotate && annotate->isEnabled());
        QCOMPARE(annotate->property("glyphName").toString(), QString("note-add"));
        finishInlineNote(editor, "这个区域的内容需要对齐。", frameId);
        QCOMPARE(editor.document().notes[1].id, frameId); // 子批注紧跟所属组件
        QCOMPARE(idOfRegion(QRect(450, 70, 90, 55)), frameId);
        const auto firstNotes = editor.document().notes;
        const auto firstLayout = *editor.document().layout;
        const auto originalPieceCount = firstLayout.pieces.size();
        component->click();
        QCOMPARE(result->mode(), Canvas::Smart);
        QVERIFY(editor.explosionActive() && explode->isChecked());
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);
        QTest::qWait(30);
        auto notesPanel = editor.findChild<QWidget *>("notesPanel");
        QVERIFY(notesPanel && notesPanel->isVisible());
        auto inspector = editor.findChild<QScrollArea *>("componentInspectorScroll");
        QVERIFY(inspector && inspector->isVisible() && notesPanel->isVisible());
        int visibleNoteCards = 0;
        for (auto card : notesPanel->findChildren<QWidget *>("noteCard"))
            if (card->isVisible())
                ++visibleNoteCards;
        // Orphan movements (movements without a linked note) also get sidebar cards.
        const auto markers = movementMarkers(*editor.document().layout, editor.document().notes);
        const int orphanCards = std::count_if(markers.begin(), markers.end(),
                                               [](const MovementMarker &m) { return m.noteIndex < 0; });
        QCOMPARE(visibleNoteCards, editor.document().notes.size() + orphanCards);
        artifact(editor, "result-annotations.png");

        // A selected annotation in the hidden result canvas must not be deleted in component mode.
        QCOMPARE(result->selected(), idOfRegion(QRect(450, 70, 90, 55)));
        component->click();
        QCOMPARE(editor.layoutCanvas(), layout);
        QVERIFY(layout->isVisible() && component->isChecked());
        QTest::keyClick(layout, Qt::Key_Delete);
        QVERIFY(editor.document().notes == firstNotes);
        QVERIFY(editor.document().layout == firstLayout);

        // Continue component adjustment and carry both annotations with the same pixels.
        layout->clearSelection();
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {450, 140}));
        QCOMPARE(layout->selected(), componentId);
        layout->transformSelection(QRectF(600, 240, 120, 90));
        const auto secondLayout = *editor.document().layout;
        const auto secondNotes = editor.document().notes;
        QVERIFY(std::any_of(secondNotes.begin(), secondNotes.end(),
                            [](const Note &n) { return n.isPoint && n.point == QPoint(660, 260); }));
        QVERIFY(std::any_of(secondNotes.begin(), secondNotes.end(),
                            [](const Note &n) { return !n.isPoint && n.rect == QRect(610, 250, 90, 55); }));
        QCOMPARE(secondLayout.pieces.size(), originalPieceCount);
        auto undo = toolButton(editor, "撤销"), redo = toolButton(editor, "重做");
        QVERIFY(undo && redo && undo->isEnabled());
        undo->click();
        QVERIFY(editor.document().layout == firstLayout);
        QVERIFY(editor.document().notes == firstNotes);
        QVERIFY(editor.explosionActive() && explode->isChecked());
        redo->click();
        QVERIFY(editor.document().layout == secondLayout);
        QVERIFY(editor.document().notes == secondNotes);
        QVERIFY(editor.explosionActive() && explode->isChecked());

        // Annotating a selected component and editing a badge never alter the cuts.
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {610, 320}));
        QCOMPARE(layout->selected(), componentId);
        QVERIFY(annotate && annotate->isEnabled());
        QSignalSpy geometryChanged(layout, &LayoutCanvas::changed);
        QSet<QString> beforeAnnotate;
        for (const auto &note : editor.document().notes) beforeAnnotate.insert(note.id);
        annotate->click();
        QString annotateId;
        for (const auto &note : editor.document().notes)
            if (!beforeAnnotate.contains(note.id)) annotateId = note.id;
        QVERIFY(!annotateId.isEmpty());
        finishInlineNote(editor, "保持这个组件的新位置。", annotateId);
        QCOMPARE(editor.document().notes.size(), 4);
        QVERIFY(!idOfRegion(QRect(600, 240, 120, 90)).isEmpty());
        QVERIFY(editor.explosionActive() && explode->isChecked() && layout->isVisible());
        QVERIFY(layout->state() == secondLayout);
        QCOMPARE(layout->selected(), componentId);
        const auto beforeTextEdit = editor.document().notes;
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {660, 260}));
        const auto pointId = idOfPoint(QPoint(660, 260));
        QVERIFY(!pointId.isEmpty());
        finishInlineNote(editor, "标题字号改成 24 像素。", pointId);
        QCOMPARE(editor.document().notes.size(), 4);
        const auto editedPoint = std::find_if(editor.document().notes.begin(), editor.document().notes.end(),
                                              [&](const Note &n) { return n.id == pointId; });
        QVERIFY(editedPoint != editor.document().notes.end());
        QCOMPARE(editedPoint->comment, QString("标题字号改成 24 像素。"));
        QCOMPARE(editedPoint->point, QPoint(660, 260));
        QCOMPARE(geometryChanged.count(), 0);
        QVERIFY(layout->state() == secondLayout);
        const auto afterTextEdit = editor.document().notes;
        undo->click();
        QVERIFY(editor.document().notes == beforeTextEdit);
        QVERIFY(editor.document().layout == secondLayout);
        redo->click();
        QVERIFY(editor.document().notes == afterTextEdit);
        QVERIFY(editor.document().layout == secondLayout);
        QVERIFY(editor.explosionActive() && explode->isChecked());
        QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, canvasPoint(layout, {610, 320}));
        QCOMPARE(layout->selected(), componentId);
        QTest::qWait(30);
        artifact(editor, "explosion-with-annotations.png");
        const auto feedback = exportFeedback(editor.document());
        QCOMPARE(feedback["annotationSpace"].toString(), QString("result"));
        const auto objects = feedback["objects"].toArray();
        bool foundMovement = false;
        for (const auto &value : objects) {
            const auto obj = value.toObject();
            if (obj.contains("movement")) {
                foundMovement = true;
                QCOMPARE(obj["source"].toObject(),
                         (QJsonObject{{"x1", 60.}, {"y1", 60.}, {"x2", 180.}, {"y2", 150.}}));
                QCOMPARE(obj["movement"].toObject()["rect"].toObject(),
                         (QJsonObject{{"x1", 600.}, {"y1", 240.}, {"x2", 720.}, {"y2", 330.}}));
            }
        }
        QVERIFY(foundMovement);
        QCOMPARE(editor.geometry(), geometry);
        QCOMPARE(imageScroll->viewport()->size(), viewport);
        editor.hide();
    }
    void compactFeedbackExportsSavesAndReopens() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        Note point;
        point.point = {120, 105};
        point.comment = "把第一格移到右边。";
        Note rectangle;
        rectangle.isPoint = false;
        rectangle.rect = {60, 150, 240, 90};
        rectangle.comment = "这一行的文字保持左对齐。";
        document.notes = {point, rectangle};
        Editor editor;
        editor.setDocument(document);
        editor.resize(1240, 820);
        QTest::qWait(60);
        editor.explode();
        QPointer<LayoutCanvas> canvas = editor.layoutCanvas();
        QVERIFY(canvas && editor.explosionActive());
        QVERIFY(!editor.document().dirty);

        // Editing only the temporary partition does not create user feedback.
        auto manual = editor.findChild<QPushButton *>("mode_rect");
        QVERIFY(manual);
        const int groupCount = canvas->state().groups.size();
        manual->click();
        drag(canvas, {500, 400}, {600, 450});
        QCOMPARE(canvas->state().groups.size(), groupCount + 1);
        QCOMPARE(editor.document().notes.size(), 3);
        auto manualDraft = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.last().id);
        QVERIFY(manualDraft);
        QTRY_VERIFY(manualDraft->hasFocus());
        canvas->setFocus();
        QTRY_COMPARE(editor.document().notes.size(), 2);
        QVERIFY(!editor.document().dirty);
        QVERIFY(exportLayoutChanges(*editor.document().layout).isEmpty());
        canvas->clearSelection();
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvasPoint(canvas, {100, 110}));
        QCOMPARE(canvas->selectionBounds(), QRectF(60, 60, 120, 90));
        auto destination = canvas->selectionBounds();
        destination.moveLeft(440);
        canvas->transformSelection(destination);
        QVERIFY(editor.document().dirty);
        const auto expectedFeedback = exportFeedback(editor.document());
        const auto expectedEmbedded = exportFeedback(editor.document(), true);
        const auto expectedImage = renderLayout(editor.document().image, *editor.document().layout);
        const auto expectedObjects = expectedFeedback["objects"].toArray();
        QVERIFY(expectedObjects.size() >= 3); // 移动 + 点 + 矩形

        auto exportButton = editor.findChild<QPushButton *>("exportJson");
        QVERIFY(exportButton);
        QCOMPARE(exportButton->toolTip(), QString("查看 JSON"));
        bool exportChecked = false;
        QTimer::singleShot(60, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto text = dialog->findChild<QPlainTextEdit *>();
            QVERIFY(text && text->isVisible());
            QJsonParseError error;
            const auto parsed = QJsonDocument::fromJson(text->toPlainText().toUtf8(), &error);
            QCOMPARE(error.error, QJsonParseError::NoError);
            QVERIFY(parsed.isObject());
            auto embedded = dialog->findChild<QCheckBox *>("feedbackEmbedImage");
            QVERIFY(embedded && !embedded->isChecked());
            embedded->setChecked(true);
            auto textOptions = dialog->findChild<QPushButton *>("copyJsonTextOptions");
            QVERIFY(textOptions);
            textOptions->findChild<QAction *>("copyJsonTextWithImage")->trigger();
            auto preview = QJsonDocument::fromJson(text->toPlainText().toUtf8()).object();
            QCOMPARE(preview.keys(), QStringList({"annotationSpace", "capture", "image", "objects", "schemaVersion", "tool"}));
            QVERIFY(preview["image"].toObject()["dataUrl"].toString().startsWith("data:image/png;base64,"));
            QVERIFY(preview["image"] != expectedEmbedded["image"]);
            preview.remove("image");
            auto expectedWithoutImage = expectedFeedback; expectedWithoutImage.remove("image");
            QCOMPARE(stableFeedback(preview), stableFeedback(expectedWithoutImage));
            QPushButton *copy = nullptr;
            for (auto button : dialog->findChildren<QPushButton *>())
                if (button->text() == "复制 JSON 与图片")
                    copy = button;
            QVERIFY(copy && copy->isEnabled());
            copy->click();
            QTRY_COMPARE(stableFeedback(clipboardJson().object()), stableFeedback(expectedEmbedded));
            const auto copied = clipboardJson(&error);
            QCOMPARE(error.error, QJsonParseError::NoError);
            QCOMPARE(stableFeedback(copied.object()), stableFeedback(expectedEmbedded));
            QTRY_VERIFY(dialog->findChild<QLabel *>("exportStatus")->text().startsWith("JSON 与配套图片文件已复制"));
            const auto encoded =
                copied.object()["image"].toObject()["dataUrl"].toString().mid(QString("data:image/png;base64,").size());
            QCOMPARE(QByteArray::fromBase64(encoded.toLatin1()), document.png);
            QApplication::clipboard()->clear();
            dialog->raise();
            dialog->activateWindow();
            text->setFocus();
            QTRY_VERIFY(dialog->isActiveWindow() && text->hasFocus());
            text->selectAll();
            QTest::keyClick(text, Qt::Key_C, Qt::ControlModifier);
            QTRY_COMPARE(stableFeedback(clipboardJson().object()), stableFeedback(expectedEmbedded));
            const auto keyboardCopy =
                clipboardJson(&error);
            QCOMPARE(error.error, QJsonParseError::NoError);
            QCOMPARE(stableFeedback(keyboardCopy.object()), stableFeedback(expectedEmbedded));
            const auto keyboardImage =
                keyboardCopy.object()["image"].toObject()["dataUrl"].toString().mid(QString("data:image/png;base64,").size());
            QCOMPARE(QByteArray::fromBase64(keyboardImage.toLatin1()), document.png);
            text->moveCursor(QTextCursor::Start);
            artifact(*dialog, "embedded-export.png");
            embedded->setChecked(false);
            QVERIFY(!embedded->isChecked());
            const auto compact = QJsonDocument::fromJson(text->toPlainText().toUtf8(), &error);
            QCOMPARE(error.error, QJsonParseError::NoError);
            QCOMPARE(stableFeedback(compact.object()), stableFeedback(expectedFeedback));
            QCOMPARE(compact.object()["image"].toObject()["mode"].toString(), QString("file"));
            copy->click();
            QTRY_COMPARE(stableFeedback(clipboardJson().object()), stableFeedback(expectedFeedback));
            artifact(*dialog, "compact-export.png");
            exportChecked = true;
            dialog->reject();
        });
        exportButton->click();
        QVERIFY(exportChecked);
        QVERIFY(editor.document().dirty);

        const QString path = dir.filePath("review.edithere");
        bool selectedFile = false, saveError = false;
        QTimer chooseFile;
        connect(&chooseFile, &QTimer::timeout, &editor, [&] {
            auto active = QApplication::activeModalWidget();
            if (auto dialog = qobject_cast<QFileDialog *>(active); dialog && !selectedFile) {
                selectedFile = true;
                // selectFile() preserves focused text in a visible dialog; fill the field explicitly.
                auto filename = dialog->findChild<QLineEdit *>("fileNameEdit");
                QVERIFY(filename);
                filename->setText(path);
                QCOMPARE(dialog->selectedFiles(), QStringList({path}));
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            } else if (auto error = qobject_cast<QMessageBox *>(active)) {
                saveError = true;
                error->accept();
            }
        });
        QTimer::singleShot(3000, &editor, [] {
            if (auto active = QApplication::activeModalWidget())
                active->close();
        });
        chooseFile.start(20);
        const bool saved = editor.saveProject();
        chooseFile.stop();
        QVERIFY(selectedFile && !saveError && saved);
        QVERIFY(!editor.document().dirty);
        QVERIFY(!QFileInfo::exists(dir.filePath("review.png")));
        QFile savedJson(path);
        QVERIFY(savedJson.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto parsed = QJsonDocument::fromJson(savedJson.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        QCOMPARE(parsed.object()["schemaVersion"].toString(), QString("3.0.0"));
        QCOMPARE(parsed.object()["tool"].toString(), QString("EditHere"));
        QVERIFY(parsed.object()["capture"].isObject());
        QVERIFY(parsed.object()["layout"].isObject());
        QCOMPARE(parsed.object()["annotations"].toArray().size(), 3);
        const auto restored = loadDocument(path);
        QVERIFY(restored.layout.has_value());
        QCOMPARE(restored.png, document.png);
        QCOMPARE(renderLayout(restored.image, *restored.layout), expectedImage);
        QCOMPARE(restored.notes.size(), 3);
        QVERIFY(restored.notes[0].isPoint);
        QCOMPARE(restored.notes[0].point, QPoint(500, 105));
        QCOMPARE(restored.notes[0].comment, point.comment);
        QVERIFY(!restored.notes[1].isPoint);
        QCOMPARE(restored.notes[1].rect, rectangle.rect);
        QCOMPARE(restored.notes[1].comment, rectangle.comment);
        QCOMPARE(stableFeedback(exportFeedback(restored)), stableFeedback(expectedFeedback));

        bool unexpectedPrompt = false;
        QTimer rejectUnexpectedPrompt;
        connect(&rejectUnexpectedPrompt, &QTimer::timeout, &editor, [&] {
            if (auto active = QApplication::activeModalWidget()) {
                unexpectedPrompt = true;
                active->close();
            }
        });
        rejectUnexpectedPrompt.start(20);
        editor.close();
        rejectUnexpectedPrompt.stop();
        QVERIFY(!unexpectedPrompt);
        QVERIFY(!editor.hasDocument());
        QVERIFY(!editor.document().layout.has_value());
        QVERIFY(editor.layoutCanvas() == nullptr);
        QVERIFY(canvas.isNull());
        QVERIFY(!editor.isVisible());
    }
    void previewLimitDoesNotLoseExportedFeedback() {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        auto document = gridDocument();
        Note note; note.point = {120, 100}; note.comment = QString("line\n").repeated(1900);
        document.notes.append(note); document.dirty = true;
        QVERIFY_EXCEPTION_THROWN(previewImage(document), std::runtime_error);
        Editor editor; auto preferences = defaultSettings(); preferences.feedbackDir = directory.path();
        editor.setPreferences(preferences); editor.setDocument(document);
        QApplication::clipboard()->setText("previous clipboard content");
        bool warned = false;
        QTimer::singleShot(60, &editor, [&] {
            auto warning = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()); QVERIFY(warning);
            QVERIFY(warning->text().contains("预览图片过大"));
            warned = true; warning->accept();
        });
        QTimer::singleShot(3000, &editor, [] { if (auto dialog = QApplication::activeModalWidget()) dialog->close(); });
        editor.findChild<QPushButton *>("copyImage")->click();
        QVERIFY(warned);
        QCOMPARE(QApplication::clipboard()->text(), QString("previous clipboard content"));
        bool exported = false;
        QTimer::singleShot(60, &editor, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()); QVERIFY(dialog);
            auto copy = dialog->findChild<QPushButton *>("copyJsonFile");
            auto embedded = dialog->findChild<QCheckBox *>("feedbackEmbedImage");
            QVERIFY(copy && embedded && copy->isEnabled());
            QVERIFY(!dialog->findChild<QPushButton *>("saveFeedbackBundle"));
            QVERIFY(!dialog->findChild<QCheckBox *>("feedbackPreview"));
            for (bool embed : {false, true}) {
                embedded->setChecked(embed); copy->click();
                const auto urls = QApplication::clipboard()->mimeData()->urls();
                QCOMPARE(urls.size(), embed ? 1 : 2);
                const auto restored = loadDocument(urls.first().toLocalFile());
                QCOMPARE(restored.image, document.image);
                QCOMPARE(restored.notes.first().comment, note.comment);
            }
            exported = true; dialog->reject();
        });
        QTimer::singleShot(5000, &editor, [] { if (auto dialog = QApplication::activeModalWidget()) dialog->close(); });
        editor.exportJson(); QVERIFY(exported); QVERIFY(editor.document().dirty); editor.hide();
    }
    void oldSaveDialogCannotWriteAReplacementProject() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Editor editor;
        auto first = gridDocument();
        first.dirty = true;
        editor.setDocument(first);
        const auto path = dir.filePath("first.edithere");
        bool selected = false;
        QTimer::singleShot(0, &editor, [&] {
            auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto *filename = dialog->findChild<QLineEdit *>("fileNameEdit");
            QVERIFY(filename);
            filename->setText(path);
            auto replacement = first; // An imported copy can reuse every ID.
            replacement.title = "Second";
            editor.setDocument(replacement);
            selected = QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
        });
        const bool saved = editor.saveProject();
        QVERIFY(selected);
        QVERIFY(!saved);
        QCOMPARE(editor.document().title, QString("Second"));
        QVERIFY(editor.hasUnsavedChanges());
        QVERIFY(!QFileInfo::exists(path));
    }
    void invalidExportKeepsUnsavedWork() {
        QTemporaryDir dir;
        auto document = gridDocument();
        document.layout = createLayout(document.image.size(), document.candidates);
        document.layout->pieces[0].destination.moveLeft(900);
        document.dirty = true;
        Editor editor;
        editor.setDocument(document);
        bool rejectedExport = false;
        QTimer::singleShot(80, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto json = dialog->findChild<QPlainTextEdit *>();
            QVERIFY(json);
            bool copyDisabled = false, textDisabled = false;
            for (auto button : dialog->findChildren<QPushButton *>()) {
                if (button->text() == "复制 JSON 与图片")
                    copyDisabled = !button->isEnabled();
                if (button->text() == "复制 JSON 内容")
                    textDisabled = !button->isEnabled();
            }
            rejectedExport = json->toPlainText().isEmpty() && copyDisabled && textDisabled;
            dialog->reject();
        });
        editor.exportJson();
        QVERIFY(rejectedExport);
        QVERIFY(editor.document().dirty);
        QVERIFY(editor.document().layout == document.layout);

        const QString path = dir.filePath("invalid-project.edithere");
        bool selectedFile = false, errorShown = false;
        QTimer driver;
        connect(&driver, &QTimer::timeout, &editor, [&] {
            auto active = QApplication::activeModalWidget();
            if (auto dialog = qobject_cast<QFileDialog *>(active); dialog && !selectedFile) {
                selectedFile = true;
                // selectFile() preserves focused text in a visible dialog; fill the field explicitly.
                auto filename = dialog->findChild<QLineEdit *>("fileNameEdit");
                QVERIFY(filename);
                filename->setText(path);
                QCOMPARE(dialog->selectedFiles(), QStringList({path}));
                QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            } else if (auto error = qobject_cast<QMessageBox *>(active)) {
                errorShown = true;
                error->accept();
            }
        });
        QTimer::singleShot(3000, &editor, [] {
            if (auto active = QApplication::activeModalWidget())
                active->close();
        });
        driver.start(20);
        const bool saved = editor.saveProject();
        driver.stop();
        QVERIFY(selectedFile && errorShown);
        QVERIFY(!saved);
        QVERIFY(!QFileInfo::exists(path));
        QVERIFY(!QFileInfo::exists(dir.filePath("invalid-project.png")));
        QVERIFY(editor.document().dirty);
        QVERIFY(editor.document().layout == document.layout);
        editor.hide();
    }
    void screenCropUsesImagePixels() {
        QImage image = exampleImage();
        ScreenFrame frame{"test", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTest::qWait(50);
        QSignalSpy accepted(&overlay, &Overlay::accepted);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {30, 70});
        QTest::mouseMove(&overlay, {300, 260});
        artifact(overlay, "crop-overlay.png");
        QCOMPARE(accepted.count(), 0);
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        // Releasing the button settles the region instead of finishing the capture: the
        // bar beside it is where copying, pinning, saving, reading and 批注 live, so
        // nothing reaches the editor until 批注 is chosen.
        QCOMPARE(accepted.count(), 0);
        QVERIFY(!overlay.findChildren<QPushButton *>().isEmpty());
        QTest::keyClick(&overlay, Qt::Key_Return);
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(accepted.first().first().toRect(), QRect(60, 140, 540, 380));
        QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QCOMPARE(accepted.count(), 1);
        overlay.hide();
    }
    void aSettledSelectionFollowsTheWholeDrag_data() {
        QTest::addColumn<double>("scale");
        QTest::newRow("100-percent") << 1.0;
        QTest::newRow("125-percent") << 1.25;
        QTest::newRow("200-percent") << 2.0;
    }
    void aSettledSelectionFollowsTheWholeDrag() {
        QFETCH(double, scale);
        QImage image(qRound(800 * scale), qRound(600 * scale), QImage::Format_ARGB32);
        image.fill(QColor(32, 36, 42));
        ScreenFrame frame{"moving", {-800, -100, 800, 600}, image.rect(), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        const QRect original(qRound(100 * scale), qRound(150 * scale), qRound(220 * scale),
                             qRound(160 * scale));
        overlay.setSelections({original});
        QTest::keyClick(&overlay, Qt::Key_R);
        QCOMPARE(overlay.selection(), original);
        const QPoint press(180, 220);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, press);
        const auto pixel = [scale](QPoint point) {
            return QPoint(qRound(point.x() * scale), qRound(point.y() * scale));
        };
        // Each event stays relative to the original press. Repeated events at the
        // same point must not pull the selection back, including at screen edges.
        for (const QPoint at : {QPoint(190, 225), QPoint(240, 255), QPoint(470, 360),
                                QPoint(700, 500), QPoint(798, 598), QPoint(798, 598),
                                QPoint(5, 5), QPoint(5, 5), press}) {
            QMouseEvent move(QEvent::MouseMove, at, overlay.mapToGlobal(at), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&overlay, &move);
            const QPoint desired = original.topLeft() + pixel(at) - pixel(press);
            const QPoint confined(std::clamp(desired.x(), 0, image.width() - original.width()),
                                   std::clamp(desired.y(), 0, image.height() - original.height()));
            QCOMPARE(overlay.selection(), QRect(confined, original.size()));
        }
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, press);
        QCOMPARE(overlay.selection(), original);
        overlay.hide();
    }
    void selectionResizeCursorMatchesHitArea_data() {
        QTest::addColumn<double>("scale");
        QTest::newRow("100-percent") << 1.0;
        QTest::newRow("125-percent") << 1.25;
        QTest::newRow("200-percent") << 2.0;
    }
    void selectionResizeCursorMatchesHitArea() {
        QFETCH(double, scale);
        QImage image(qRound(800 * scale), qRound(600 * scale), QImage::Format_ARGB32);
        image.fill(QColor(32, 36, 42));
        ScreenFrame frame{"resize-cursor", {0, 0, 800, 600}, image.rect(), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        const QRect area(qRound(200 * scale), qRound(180 * scale), qRound(400 * scale),
                         qRound(240 * scale));
        overlay.setSelections({area});
        QTest::keyClick(&overlay, Qt::Key_R);
        QCOMPARE(overlay.selection(), area);
        const QVector<QPoint> corners{area.topLeft(), area.topRight(), area.bottomLeft(),
                                      area.bottomRight()};
        const QVector<QPoint> inward{{1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
        for (int index = 0; index < corners.size(); ++index) {
            QTest::keyClick(&overlay, Qt::Key_R);
            const QPoint corner(qRound(corners[index].x() / scale),
                                qRound(corners[index].y() / scale));
            const Qt::CursorShape resizeCursor = index == 0 || index == 3
                                                     ? Qt::SizeFDiagCursor
                                                     : Qt::SizeBDiagCursor;
            movePointerTo(overlay, corner);
            QCOMPARE(overlay.cursor().shape(), resizeCursor);
            // The visible handle is four pixels across, but its seven-pixel reach
            // must advertise resizing too, including at fractional display scales.
            const QPoint near = corner + inward[index] * 6;
            movePointerTo(overlay, near);
            QCOMPARE(overlay.cursor().shape(), resizeCursor);
            movePointerTo(overlay, corner + inward[index] * 9);
            QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);

            // A second, painted crosshair used to remain over the native cursor.
            // Its right arm is away from the round handle and the blue frame here.
            const QPoint inside = corner + inward[index] * 4;
            movePointerTo(overlay, inside);
            QCOMPARE(overlay.cursor().shape(), resizeCursor);
            const QImage shot = overlay.grab().toImage();
            const QPoint probe(qRound((inside.x() + 8) * double(shot.width()) / overlay.width()),
                               qRound(inside.y() * double(shot.height()) / overlay.height()));
            const QColor colour = shot.pixelColor(probe);
            QVERIFY2(colour.red() < 230 || colour.green() < 230 || colour.blue() < 230,
                     "a resize handle must not retain the painted white crosshair");

            // The same near-corner point really resizes. The cursor is already
            // correct before pressing, remains correct during the drag, and stays
            // correct over the new corner after releasing.
            QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, near);
            QCOMPARE(overlay.cursor().shape(), resizeCursor);
            const QPoint end = near + inward[index] * 10;
            QTest::mouseMove(&overlay, end);
            QVERIFY(overlay.selection() != area);
            QCOMPARE(overlay.cursor().shape(), resizeCursor);
            QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, end);
            QCOMPARE(overlay.cursor().shape(), resizeCursor);
        }
        overlay.hide();
    }
    void selectionResizeCursorFollowsSelectionModes() {
        QImage image(800, 600, QImage::Format_ARGB32);
        image.fill(QColor(32, 36, 42));
        ScreenFrame frame{"resize-modes", {0, 0, 800, 600}, image.rect(), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        const QRect area(200, 180, 400, 240);
        overlay.setSelections({area});
        QTest::keyClick(&overlay, Qt::Key_R);
        movePointerTo(overlay, area.topLeft() + QPoint(8, 8));
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        QTest::keyClick(&overlay, Qt::Key_Left);
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        QTest::keyClick(&overlay, Qt::Key_Up);
        QCOMPARE(overlay.cursor().shape(), Qt::SizeFDiagCursor);

        QTest::keyClick(&overlay, Qt::Key_C);
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        QTest::mouseClick(&overlay, Qt::RightButton, Qt::NoModifier, area.topLeft());
        QCOMPARE(overlay.cursor().shape(), Qt::SizeFDiagCursor);
        QCOMPARE(overlay.selection(), area);
        overlay.setBusy(true);
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        overlay.setBusy(false);
        QCOMPARE(overlay.cursor().shape(), Qt::SizeFDiagCursor);

        movePointerTo(overlay, area.center());
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, area.center());
        QCOMPARE(overlay.cursor().shape(), Qt::SizeAllCursor);
        QTest::mouseMove(&overlay, area.center() + QPoint(12, 10));
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, area.center() + QPoint(12, 10));
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        overlay.resetSelection();
        QCOMPARE(overlay.cursor().shape(), Qt::CrossCursor);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {50, 50});
        QCOMPARE(overlay.cursor().shape(), Qt::BlankCursor);
        overlay.hide();
    }
    // REG-068: the region a capture came from was forgotten the moment the picture was
    // made, so pinning it dropped it in the middle of the screen. The window has to be
    // able to say where its region is on screen, in the units the window manager uses
    // rather than the pixels the screen was read at.
    void aCapturedRegionKnowsWhereItCameFrom() {
        QImage image = exampleImage();
        // The screen is measured at half the pixels it was read at, which is what a
        // display scaled by two looks like.
        ScreenFrame frame{"placement", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTest::qWait(50);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {30, 70});
        QTest::mouseMove(&overlay, {300, 260});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        const QRect selection = overlay.selection();
        QCOMPARE(selection, QRect(60, 140, 540, 380));
        const QRect placement = overlay.placementFor(selection.size());
        QCOMPARE(placement.size(), QSize(270, 190));
        QCOMPARE(placement.topLeft(), QPoint(30, 70));
        // A shadow makes the picture bigger than the region, and then the pin is
        // centred on the region instead of starting at its corner, so the picture it
        // holds still covers the thing it is a picture of.
        CaptureStyle shaded;
        shaded.shadow = true;
        shaded.shadowStrength = 60;
        const int reach = captureShadowRadius(shaded.shadow, shaded.shadowStrength);
        const QRect padded = overlay.placementFor(composeCapture(image.copy(selection), shaded).size());
        QCOMPARE(padded.size(), QSize(270 + reach, 190 + reach));
        // The halo reaches past the region on every side, so the body inside the
        // picture is what has to land on the region. It does, to within the pixel the
        // two halves of the rounding disagree by.
        const QRect body = padded.adjusted(reach / 2, reach / 2, -reach / 2, -reach / 2);
        QVERIFY2(std::abs(body.x() - placement.x()) <= 1 && std::abs(body.y() - placement.y()) <= 1 &&
                     std::abs(body.width() - placement.width()) <= 1 &&
                     std::abs(body.height() - placement.height()) <= 1,
                 "the shadowed picture has to sit on the region it was taken from");
        // A picture with no size has no place either.
        QVERIFY(overlay.placementFor(QSize(0, 0)).isEmpty());
        overlay.hide();

        // With nothing chosen there is nowhere to put anything.
        Overlay empty(frame);
        QVERIFY(empty.placementFor(QSize(10, 10)).isEmpty());
        empty.hide();
    }
    // REG-083: the halo was drawn on the capture window, which meant that while the
    // reader was still looking for a block a blue glow followed the pointer over the
    // whole screen. A shadow belongs to a pinned picture and nowhere else, so the
    // window has to leave it out — even with the strength slider turned up.
    void theCaptureWindowCastsNoShadowAroundTheRegion() {
        // A flat light screen, so the only thing that can darken a pixel is the halo.
        QImage image(1120, 720, QImage::Format_ARGB32);
        image.fill(QColor(240, 240, 240));
        ScreenFrame frame{"shadow", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTest::qWait(50);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QTest::mouseMove(&overlay, {300, 260});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        QVERIFY(!overlay.selection().isEmpty());
        // A capture starts with a shadow on, so "without one" has to be asked for.
        CaptureStyle bare;
        bare.shadow = false;
        overlay.setStyle(bare);
        QTest::qWait(30);
        const QImage plain = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        // A point just outside the region, on its left, where the halo has to reach
        // and where nothing else is drawn: the bar sits above the region and the
        // column of style tools to its right.
        const QPoint probe(overlay.selection().x() / 2 - 5, overlay.selection().center().y() / 2);
        CaptureStyle shaded = bare;
        shaded.shadow = true;
        shaded.shadowStrength = 60;
        overlay.setStyle(shaded);
        QTest::qWait(50);
        const QImage withShadow = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        artifact(overlay, "shadow-preview.png");
        QVERIFY2(plain.rect().contains(probe) && withShadow.rect().contains(probe),
                 "the probe has to be inside what was rendered");
        QVERIFY2(withShadow.pixelColor(probe) == plain.pixelColor(probe),
                 "a shadow on the capture window follows the pointer over the whole "
                 "screen while a region is still being looked for; it belongs to a pin");
        overlay.hide();
    }
    // REG-083: the magnifier and the colour readout used to disappear the moment the
    // region settled, so pointing at the picture that had just been taken showed
    // nothing until C was pressed. Reading a colour off your own capture is the common
    // case, not a mode.
    void theMagnifierStaysUpOverTheRegionThatWasJustTaken() {
        QImage image(1120, 720, QImage::Format_ARGB32);
        image.fill(QColor(240, 240, 240));
        ScreenFrame frame{"magnifier", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTest::qWait(50);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QTest::mouseMove(&overlay, {300, 260});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        QVERIFY(!overlay.selection().isEmpty());
        // Away from the region there is nothing of the user's to read, so it stays down.
        movePointerTo(overlay, {520, 40});
        QTest::qWait(30);
        const QImage away = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        // Returning to the settled region brings the magnifier up in the current theme.
        const QPoint at(200, 180);
        movePointerTo(overlay, at);
        for (const auto theme : {ThemeMode::Light, ThemeMode::Dark}) {
            applyTheme(theme);
            QTest::qWait(30);
            const auto over = overlay.grab().toImage();
            const QRect panel = magnifierPanel(overlay, at, overlay.size());
            for (const QRectF &tool : magnifierTools(overlay))
                QVERIFY(!tool.intersects(panel));
            const QPoint probe = (QPointF(panel.left() + 4, panel.center().y()) *
                                  over.devicePixelRatio()).toPoint();
            QVERIFY(away.rect().contains(probe));
            const QColor background = over.pixelColor(probe);
            QVERIFY(background != away.pixelColor(probe));
            const bool dark = theme == ThemeMode::Dark;
            QVERIFY(dark ? background.lightness() < 75 : background.lightness() > 205);
            artifact(overlay, dark ? "magnifier-dark.png" : "magnifier-light.png");
        }
        applyTheme(ThemeMode::Light);
        overlay.hide();
    }
    // #62: the selection outline stays on the screen; the magnifier must show
    // the original pixels, including where a recognised block meets the screen edge.
    void theMagnifierShowsRawPixelsAtTheScreenEdge() {
        QImage image(1120, 720, QImage::Format_ARGB32);
        const QColor original(240, 240, 240);
        image.fill(original);
        ScreenFrame frame{"magnifier", {0, 0, 560, 360}, image.rect(), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        const QPoint at(0, 225);
        movePointerTo(overlay, at);
        const QImage shot = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        artifact(overlay, "magnifier-screen-edge.png");
        const QRect panel = magnifierPanel(overlay, at, QSize(560, 360));
        const QRect zoom(panel.topLeft() + QPoint(magnifierPanelPadding, magnifierPanelPadding),
                         QSize(magnifierPanelWidth - magnifierPanelPadding * 2, magnifierZoomHeight));
        QVERIFY(shot.rect().contains(zoom));
        for (int row = zoom.top(); row < zoom.bottom(); ++row)
            for (int column = zoom.left(); column < zoom.right(); ++column)
                QVERIFY2(!isAccentColour(shot.pixelColor(column, row)),
                         "the selection outline must not obscure source pixels in the magnifier");
        QCOMPARE(shot.pixelColor(zoom.center() + QPoint(3, 3)), original);
        overlay.hide();
    }
    void theMagnifierKeepsSelectionEdgePixelsVisible_data() {
        QTest::addColumn<double>("scale");
        QTest::addColumn<bool>("settled");
        for (const double scale : {1.0, 1.25, 2.0})
            for (const bool settled : {false, true})
                QTest::newRow(qPrintable(QString("%1-%2").arg(scale).arg(settled ? "settled" : "drawing")))
                    << scale << settled;
    }
    void theMagnifierKeepsSelectionEdgePixelsVisible() {
        QFETCH(double, scale);
        QFETCH(bool, settled);
        QImage image(qRound(560 * scale), qRound(360 * scale), QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                image.setPixelColor(x, y, QColor(40 + (x % 3) * 50, 80 + (y % 3) * 35, 110));
        ScreenFrame frame{"magnifier", {0, 0, 560, 360}, image.rect(), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QTest::mouseMove(&overlay, {300, 260});
        if (settled)
            QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        const QPoint at = settled ? QPoint(100, 180) : QPoint(300, 260);
        movePointerTo(overlay, at);
        const QImage shot = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        artifact(overlay, QString("magnifier-raw-%1-%2.png").arg(scale).arg(settled));
        const QRect panel = magnifierPanel(overlay, at, QSize(560, 360));
        const QRectF zoom(QPointF(panel.left() + magnifierPanelPadding, panel.top() + magnifierPanelPadding),
                          QSizeF(magnifierPanelWidth - magnifierPanelPadding * 2, magnifierZoomHeight));
        QVERIFY(shot.rect().contains(zoom.toRect()));
        const QPoint sample(qRound(at.x() * scale), qRound(at.y() * scale));
        // Check a neighbourhood across the blue border. Each grid cell must be one
        // original device pixel, at full brightness, with no smoothing or overlay.
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const QPoint probe = (zoom.center() + QPointF(dx * magnifierZoomCell + 3,
                                                              dy * magnifierZoomCell + 3)).toPoint();
                QCOMPARE(shot.pixelColor(probe), image.pixelColor(sample + QPoint(dx, dy)));
            }
        overlay.hide();
    }
    // REG-090: an arrow key took its step in pixels of the grab and then rounded the
    // answer back into pixels of the pointer. On a scaled display that rounding
    // sometimes landed on the pixel the step had started from, which is a key that
    // looks dead; and it rounded each axis on its own, which is a key that moves the
    // pointer two ways at once, the first press going askew and the ones after it
    // going straight because the askew part had been rounded out of them. A step is one
    // whole pixel of the pointer now, on the axis that was pressed and nowhere else.
    void highDpiColourAimingVisitsEveryCapturedPixel_data() {
        QTest::addColumn<double>("scale");
        QTest::newRow("4k-125-percent") << 1.25;
        QTest::newRow("4k-150-percent") << 1.5;
        QTest::newRow("4k-175-percent") << 1.75;
        QTest::newRow("4k-200-percent") << 2.0;
    }
    void highDpiColourAimingVisitsEveryCapturedPixel() {
        QFETCH(double, scale);
        QImage image(3840, 2160, QImage::Format_RGB32);
        image.fill(Qt::white);
        const QPoint start(800, 700);
        for (int y = -10; y <= 10; ++y)
            for (int x = -10; x <= 10; ++x)
                image.setPixelColor(start + QPoint(x, y), QColor(40 + x, 80 + y, 120));
        const QSize logical(qRound(image.width() / scale), qRound(image.height() / scale));
        ScreenFrame frame{"4k-secondary", QRect(QPoint(-3840, -200), logical),
                          QRect(QPoint(-3840, -300), image.size()), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(logical);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 10000);
        overlay.setSelections({QRect(700, 600, 400, 300)});
        QTest::keyClick(&overlay, Qt::Key_R);
        putPointerOn(overlay, QPointF(double(start.x()) * logical.width() / image.width(),
                                     double(start.y()) * logical.height() / image.height()));
        QTest::keyClick(&overlay, Qt::Key_C);
        const QVector<QPair<Qt::Key, QPoint>> steps{
            {Qt::Key_Right, {1, 0}}, {Qt::Key_Right, {1, 0}}, {Qt::Key_Up, {0, -1}},
            {Qt::Key_Left, {-1, 0}}, {Qt::Key_Down, {0, 1}}};
        QPoint pixel = start;
        for (const auto &step : steps) {
            QTest::keyClick(&overlay, step.first);
            pixel += step.second;
            QTest::keyClick(&overlay, Qt::Key_C);
            const auto expected = image.pixelColor(pixel).name();
            const auto actual = QApplication::clipboard()->text();
            QVERIFY2(actual.compare(expected, Qt::CaseInsensitive) == 0,
                     qPrintable(QString("One key must visit one captured pixel: %1,%2 expected %3, got %4")
                                    .arg(pixel.x()).arg(pixel.y()).arg(expected, actual)));
        }
        overlay.hide();
    }
    void arrowKeysMoveThePointerOneStepAtATime() {
        // A display at one and a quarter: the grab is 700 pixels across and the window
        // is 560, which is the 125% setting where the rounding showed. Whole-number
        // scalings hide the fault, which is why it took one of these to see it.
        QImage image(700, 450, QImage::Format_ARGB32);
        image.fill(QColor(240, 240, 240));
        ScreenFrame frame{"steps", {0, 0, 560, 360}, {0, 0, 700, 450}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        QVERIFY(overlay.selection().isEmpty());
        // Neither does a mouse land on a whole pixel: at one and a quarter the only
        // places it can be put are fifths of a pixel apart. Starting from such a point
        // is what used to send the first press off at an angle.
        putPointerOn(overlay, QPointF(200.8, 179.2));
        QTest::qWait(50);
        // What comes back after the pointer has been asked to move: the system puts it
        // on the nearest place it can address — a fifth of a pixel short of the one
        // that was asked for — and then reports that place as a move of the mouse. The
        // report is not the user, and taking it as one is what pulled the aim back and
        // made a key do nothing.
        const auto echo = [&] {
            const QPointF at = overlay.pointer();
            const QPointF rounded(std::floor(at.x() * 1.25) / 1.25,
                                  std::floor(at.y() * 1.25) / 1.25);
            QMouseEvent move(QEvent::MouseMove, rounded, rounded, Qt::NoButton, Qt::NoButton,
                             Qt::NoModifier);
            QApplication::sendEvent(&overlay, &move);
            QVERIFY2(overlay.pointer() == at,
                     qPrintable(QString("the answer of the system must not move the pointer "
                                        "back off %1,%2 (it is at %3,%4)")
                                    .arg(at.x())
                                    .arg(at.y())
                                    .arg(overlay.pointer().x())
                                    .arg(overlay.pointer().y())));
        };
        const QPointF start = overlay.pointer();
        const QPoint drawn = crosshair(
            overlay.grab().toImage().convertedTo(QImage::Format_ARGB32), 150, 240);
        QVERIFY2(std::abs(drawn.x() - start.x()) <= 2 && std::abs(drawn.y() - start.y()) <= 2,
                 qPrintable(QString("the crosshair is drawn where the pointer is (%1,%2 and %3,%4)")
                                .arg(drawn.x())
                                .arg(drawn.y())
                                .arg(start.x())
                                .arg(start.y())));
        // Right, up, left, down and back again, in runs: every press has to move the
        // pointer one step, and no press may touch the axis that was not pressed.
        const QVector<QPair<Qt::Key, QPoint>> presses{
            {Qt::Key_Right, {1, 0}},  {Qt::Key_Right, {1, 0}}, {Qt::Key_Up, {0, -1}},
            {Qt::Key_Up, {0, -1}},    {Qt::Key_Up, {0, -1}},   {Qt::Key_Left, {-1, 0}},
            {Qt::Key_Down, {0, 1}},   {Qt::Key_Down, {0, 1}},  {Qt::Key_Left, {-1, 0}},
            {Qt::Key_Right, {1, 0}}};
        QPointF asked = start;
        for (const auto &press : presses) {
            QTest::keyClick(&overlay, press.first);
            QTest::qWait(20);
            const QPointF at = overlay.pointer();
            const QPoint moved(qRound((at.x() - asked.x()) * 1.25), qRound((at.y() - asked.y()) * 1.25));
            const bool sideways = press.second.x() != 0;
            const int along = sideways ? moved.x() : moved.y();
            const int across = sideways ? moved.y() : moved.x();
            const int expected = sideways ? press.second.x() : press.second.y();
            // A press that moves nothing is one that was rounded away. A press that
            // moves the other axis as well is the two axes being rounded each on its
            // own. A press that moves two steps is a step that was taken too coarse.
            // None of the three may happen, however fine the pixels underneath are.
            QVERIFY2(across == 0 && along == expected,
                     qPrintable(QString("one press is one step on the axis that was pressed and "
                                        "nothing on the other (moved %1,%2, expected %3,%4)")
                                    .arg(moved.x())
                                    .arg(moved.y())
                                    .arg(press.second.x())
                                    .arg(press.second.y())));
            asked = at;
            echo();
        }
        // Ten presses, ten steps: the pointer has to have arrived where they asked for,
        // not hovered about the place because every other press was taken back again.
        QVERIFY(QLineF(overlay.pointer(), start + QPointF(1 / 1.25, -1 / 1.25)).length() < 0.001);
        const QPoint ended = crosshair(
            overlay.grab().toImage().convertedTo(QImage::Format_ARGB32), 150, 240);
        QVERIFY2(std::abs(ended.x() - overlay.pointer().x()) <= 2 &&
                     std::abs(ended.y() - overlay.pointer().y()) <= 2,
                 qPrintable(QString("the crosshair follows the pointer to %1,%2 (it is at %3,%4)")
                                .arg(overlay.pointer().x())
                                .arg(overlay.pointer().y())
                                .arg(ended.x())
                                .arg(ended.y())));
        artifact(overlay, "magnifier-arrow-steps.png");
        overlay.hide();
    }
    // REG-092: the level the wheel asked for was dropped again as soon as the pointer
    // really moved. Every move threw the blocks away and looked afresh, and a fresh
    // look offers the smallest block under the pointer, which is how a whole row
    // turned back into a single cell the moment the pointer travelled into one.
    void theLevelPickedWithTheWheelIsKeptWhileMoving() {
        ScreenFrame frame{"kept", {0, 0, 800, 600}, {0, 0, 800, 600}, tableShot(), true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        const QPoint first(330, 210);
        movePointerTo(overlay, first);
        QTest::qWait(200);
        QVERIFY(overlay.hovered().has_value());
        const QRect cell = overlay.hovered()->bounds;
        QWheelEvent turn(QPointF(first), QPointF(overlay.mapToGlobal(first)), QPoint(),
                         QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&overlay, &turn);
        QTest::qWait(50);
        QVERIFY(overlay.hovered().has_value());
        const QRect row = overlay.hovered()->bounds;
        QVERIFY2(row != cell && sameBlock(row, QRect(70, 160, 600, 100)),
                 qPrintable(QString("the wheel picks the row rather than the cell (%1,%2 %3x%4)")
                                .arg(row.x())
                                .arg(row.y())
                                .arg(row.width())
                                .arg(row.height())));
        // Now to another cell of the same table, far away from the first one: the row
        // is still the level on offer there, not the cell that was arrived in.
        const QPoint second(530, 410);
        movePointerTo(overlay, second);
        QTest::qWait(100);
        QVERIFY2(overlay.hovered() && sameBlock(overlay.hovered()->bounds, QRect(70, 360, 600, 100)),
                 qPrintable(QString("the level picked with the wheel is still the one offered "
                                    "there (%1,%2 %3x%4, wanted 70,360 600x100)")
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.x() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.y() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.width() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.height() : -1)));
        artifact(overlay, "wheel-level-is-kept.png");
        overlay.hide();
    }
    // REG-092: fine-tuning with the arrow keys re-chose the block from scratch at every
    // step, so a block that had been settled on turned into whatever smaller block the
    // pointer had travelled into — and then had to be found all over again. A mouse
    // that travels is not fine-tuning, and there the block still follows the pointer.
    void fineTuningWithTheArrowKeysKeepsTheBlockOnOffer() {
        ScreenFrame frame{"fine", {0, 0, 800, 600}, {0, 0, 800, 600}, tableShot(), true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        // Just off the left edge of the table, where the screen itself is the block.
        const QPoint outside(65, 210);
        movePointerTo(overlay, outside);
        // The look for the blocks of the screen runs outside this window, and its answer
        // arrives when it arrives: it must not land in the middle of the fine-tuning
        // and be mistaken for what the keys did.
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QProcess *>().isEmpty(), 5000);
        QTest::qWait(200);
        QVERIFY(overlay.hovered().has_value());
        const QRect whole = overlay.hovered()->bounds;
        QVERIFY2(sameBlock(whole, QRect(0, 0, 800, 600)),
                 qPrintable(QString("off the table the screen itself is offered (%1,%2 %3x%4)")
                                .arg(whole.x())
                                .arg(whole.y())
                                .arg(whole.width())
                                .arg(whole.height())));
        // Ten presses of the right arrow, which is more than a tremble and lands inside
        // the table: fine-tuning must not hand back the cell that was arrived in.
        for (int i = 0; i < 10; ++i)
            QTest::keyClick(&overlay, Qt::Key_Right);
        QVERIFY2(overlay.hovered() && sameBlock(overlay.hovered()->bounds, whole),
                 qPrintable(QString("fine-tuning keeps the block on offer (%1,%2 %3x%4, was %5,%6 "
                                    "%7x%8)")
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.x() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.y() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.width() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.height() : -1)
                                .arg(whole.x())
                                .arg(whole.y())
                                .arg(whole.width())
                                .arg(whole.height())));
        // A mouse that travels somewhere else is not fine-tuning: the block follows it,
        // which is the whole point of finding blocks by hovering.
        movePointerTo(overlay, QPoint(330, 210));
        QTest::qWait(100);
        QVERIFY2(overlay.hovered() && !sameBlock(overlay.hovered()->bounds, whole),
                 qPrintable(QString("moving the mouse takes the block under the pointer (%1,%2 "
                                    "%3x%4)")
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.x() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.y() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.width() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.height() : -1)));
        artifact(overlay, "fine-tuning-keeps-the-block.png");
        overlay.hide();
    }
    // REG-091: the block the wheel had picked out did not survive an arrow key. Being
    // asked to move the pointer is answered with a move event of the pointer's own,
    // and that event started the search for a block all over again, which put the
    // smallest block under the pointer back and threw away the bigger one the wheel
    // had just picked. The answer of the system is not the user moving the mouse, so
    // the search is not started again for it.
    void theLayerPickedWithTheWheelSurvivesAnArrowKey() {
        // A table, because it is the ordinary shape that offers several blocks at one
        // spot — a cell inside a row inside the whole table — which is what gives the
        // wheel something to choose between.
        ScreenFrame frame{"layer", {0, 0, 800, 600}, {0, 0, 800, 600}, tableShot(), true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(800, 600);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        // A cell of the table: several blocks contain this spot, one inside the next.
        const QPoint spot(330, 210);
        movePointerTo(overlay, spot);
        QTest::qWait(200);
        QVERIFY2(overlay.hovered().has_value(),
                 qPrintable(QString("a block is offered at %1,%2").arg(spot.x()).arg(spot.y())));
        const QRect smallest = overlay.hovered()->bounds;
        // The wheel walks outwards through the blocks that contain the pointer: the
        // cell, then the row it sits in, then the table.
        QWheelEvent turn(QPointF(spot), QPointF(overlay.mapToGlobal(spot)), QPoint(), QPoint(0, 120),
                         Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&overlay, &turn);
        QTest::qWait(50);
        QVERIFY(overlay.hovered().has_value());
        const QRect bigger = overlay.hovered()->bounds;
        QVERIFY2(bigger != smallest,
                 qPrintable(QString("the wheel picks another block than the one first offered "
                                    "(%1,%2 %3x%4 and %5,%6 %7x%8)")
                                .arg(smallest.x())
                                .arg(smallest.y())
                                .arg(smallest.width())
                                .arg(smallest.height())
                                .arg(bigger.x())
                                .arg(bigger.y())
                                .arg(bigger.width())
                                .arg(bigger.height())));
        // Now an arrow key, which asks for the pointer to be put one step along. What
        // comes back is the answer of the system rather than the user, and it must not
        // start the search again: the block the wheel picked is still the one on offer.
        QTest::keyClick(&overlay, Qt::Key_Right);
        QTest::qWait(50);
        const QPointF at = overlay.pointer();
        QMouseEvent echo(QEvent::MouseMove, QPointF(at), QPointF(at), Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&overlay, &echo);
        QTest::qWait(50);
        QVERIFY2(overlay.hovered() && overlay.hovered()->bounds == bigger,
                 qPrintable(QString("the block picked with the wheel is still the one offered "
                                    "(%1,%2 %3x%4, but now %5,%6 %7x%8)")
                                .arg(bigger.x())
                                .arg(bigger.y())
                                .arg(bigger.width())
                                .arg(bigger.height())
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.x() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.y() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.width() : -1)
                                .arg(overlay.hovered() ? overlay.hovered()->bounds.height() : -1)));
        artifact(overlay, "layer-survives-arrow.png");
        overlay.hide();
    }
    // REG-089: while a block is still being looked for the arrows did nothing at all,
    // so the only way to point at a pixel was to move the mouse over it — the one
    // gesture that cannot land on one. The arrows aim the pointer before a capture just
    // as they do after one.
    void arrowsMoveThePointerBeforeAnythingHasBeenTaken() {
        QImage image(1120, 720, QImage::Format_ARGB32);
        // A screen that changes from column to column, so a pointer that has moved
        // shows a different enlargement even when nothing else about it has.
        for (int column = 0; column < image.width(); ++column)
            for (int row = 0; row < image.height(); ++row)
                image.setPixelColor(column, row, QColor(column % 256, 200, 200));
        ScreenFrame frame{"arrows", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        movePointerTo(overlay, {200, 180});
        QTest::qWait(50);
        // Nothing taken, nothing being drawn: this is the state the arrows were missing from.
        QVERIFY(overlay.selection().isEmpty());
        const QRect panel = magnifierPanel(overlay, QPoint(200, 180), QSize(560, 360));
        const QRect zoom(panel.topLeft() + QPoint(magnifierPanelPadding, magnifierPanelPadding),
                         QSize(magnifierPanelWidth - magnifierPanelPadding * 2, magnifierZoomHeight));
        const QImage before = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        QTest::keyClick(&overlay, Qt::Key_Right);
        QTest::qWait(50);
        const QImage after = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        artifact(overlay, "magnifier-arrow-before-capture.png");
        // The key aims, it does not take anything: there is still no region.
        QVERIFY(overlay.selection().isEmpty());
        QVERIFY2(before.copy(zoom) != after.copy(zoom),
                 "the enlargement is aimed by the pointer, so an arrow key has to move the "
                 "pointer while a block is still being looked for");
        overlay.hide();
    }
    // REG-088: the panel is painted by the window, but the bar and the column of tools
    // are its children and are painted over it, so a panel placed without looking at
    // them ends up half behind the toolbar — exactly the moment a colour is being read.
    void theMagnifierPanelKeepsClearOfTheTools() {
        const QSize window(760, 480);
        QImage image(window * 2, QImage::Format_ARGB32);
        image.fill(QColor(240, 240, 240));
        ScreenFrame frame{"magnifier", QRect(QPoint(), window), image.rect(), image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(window);
        QTest::qWait(50);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {120, 90});
        QTest::mouseMove(&overlay, {680, 225});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {680, 225});
        QVERIFY(!overlay.selection().isEmpty());
        const QPoint at(300, 208);
        movePointerTo(overlay, at);
        QTest::qWait(50);
        const auto *bar = overlay.findChild<QWidget *>(QStringLiteral("captureToolbar"));
        QVERIFY2(bar != nullptr && bar->isVisible(), "the bar has to be up for this to mean anything");
        // Without looking at the tools this is where the panel would go, and it is on
        // the bar: that is the situation being guarded against, not an assumption.
        QVERIFY2(magnifierPlacement(at, window, {}).toRect().intersects(bar->geometry()),
                 "the panel has to want the bar's place before stepping aside means anything");
        const QRect panel = magnifierPanel(overlay, at, window);
        QVERIFY2(!panel.isEmpty() && !panel.intersects(bar->geometry()),
                 "the panel is drawn by the window and the bar is drawn over it, so the "
                 "panel has to be placed somewhere the bar is not");
        // The original light pixels must remain visible throughout the panel;
        // a toolbar painted over it would remove a whole stretch of rows.
        const QImage shot = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        artifact(overlay, "magnifier-clear-of-the-bar.png");
        const QRect zoom(panel.topLeft() + QPoint(magnifierPanelPadding, magnifierPanelPadding),
                         QSize(magnifierPanelWidth - magnifierPanelPadding * 2, magnifierZoomHeight));
        QVERIFY2(shot.rect().contains(zoom), "the enlargement has to be inside what was rendered");
        int rows = 0;
        for (int row = zoom.top(); row < zoom.bottom(); ++row) {
            for (int column = zoom.left(); column < zoom.right(); ++column)
                if (shot.pixelColor(column, row) == QColor(240, 240, 240)) {
                    ++rows;
                    break;
                }
        }
        QVERIFY2(rows >= zoom.height() * 4 / 5,
                 qPrintable(QString("the enlargement has to be readable from top to bottom "
                                    "(%1 of %2 rows show source pixels)")
                                .arg(rows)
                                .arg(zoom.height())));
        overlay.hide();
    }
    // REG-087: an arrow key used to slide the whole region one pixel, which meant a
    // region that had been placed to the pixel slid away from where it was put and
    // there was no way to aim at one pixel of it. The arrows move the pointer now:
    // the region stays where the user left it and the aim is what travels.
    void arrowsMoveThePointerRatherThanTheRegion() {
        QImage image(1120, 720, QImage::Format_ARGB32);
        // A screen that changes from column to column, so a pointer that has moved
        // shows a different enlargement even when nothing else about it has.
        for (int column = 0; column < image.width(); ++column)
            for (int row = 0; row < image.height(); ++row)
                image.setPixelColor(column, row, QColor(column % 256, 200, 200));
        ScreenFrame frame{"arrows", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {100, 100});
        QTest::mouseMove(&overlay, {300, 260});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        const QRect settled = overlay.selection();
        QVERIFY(!settled.isEmpty());
        // Inside the region, which is what brings the enlargement up.
        movePointerTo(overlay, {200, 180});
        QTest::qWait(50);
        const QRect panel = magnifierPanel(overlay, QPoint(200, 180), QSize(560, 360));
        const QRect zoom(panel.topLeft() + QPoint(magnifierPanelPadding, magnifierPanelPadding),
                         QSize(magnifierPanelWidth - magnifierPanelPadding * 2, magnifierZoomHeight));
        const QImage before = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        QTest::keyClick(&overlay, Qt::Key_Right);
        QTest::qWait(50);
        const QImage after = overlay.grab().toImage().convertedTo(QImage::Format_ARGB32);
        artifact(overlay, "magnifier-arrow.png");
        QVERIFY2(overlay.selection() == settled,
                 "an arrow key must not move the region that has just been taken");
        QVERIFY2(before.copy(zoom) != after.copy(zoom),
                 "the arrow key has to move the pointer the enlargement is aimed with");
        overlay.hide();
    }
    // REG-076: a shadow is drawn for the eye. Reading text used to be handed the
    // decorated picture, so every line box was measured from an origin that had been
    // pushed out by the halo and the recogniser was asked to look at a dark border.
    void textIsReadFromTheRegionRatherThanFromItsDecoration() {
        QImage image = exampleImage();
        ScreenFrame frame{"ocr-source", {0, 0, 560, 360}, {0, 0, 1120, 720}, image, true};
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(560, 360);
        QTest::qWait(50);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {30, 70});
        QTest::mouseMove(&overlay, {300, 260});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {300, 260});
        const QImage bare = overlay.selectionPixels();
        QCOMPARE(bare, image.copy(overlay.selection()));
        // The decorated picture is the one the picture-making actions get, and it is
        // bigger by the halo; the bare one has to stay bare either way.
        CaptureStyle shaded;
        shaded.cornerRadius = 12;
        overlay.setStyle(shaded);
        const int reach = captureShadowRadius(shaded.shadow, shaded.shadowStrength);
        QVERIFY(reach > 0);
        QCOMPARE(overlay.selectionImage().size(), bare.size() + QSize(reach * 2, reach * 2));
        QCOMPARE(overlay.selectionPixels(), bare);
        overlay.hide();
    }
    void detectedBlockClickImmediatelyStartsAnnotation() {
        QImage image(160, 120, QImage::Format_ARGB32);
        image.fill(Qt::white);
        ScreenFrame frame{"click-test", {0, 0, 160, 120}, {}, image, false};
        Overlay overlay(frame);
        overlay.show();
        QSignalSpy accepted(&overlay, &Overlay::accepted);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        QTest::mouseMove(&overlay, {80, 60});
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {80, 60});
        QCOMPARE(accepted.count(), 0);
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {80, 60});
        // The block becomes the region, and 批注 is what takes it into the editor.
        QCOMPARE(accepted.count(), 0);
        QVERIFY(!overlay.findChildren<QPushButton *>().isEmpty());
        QTest::keyClick(&overlay, Qt::Key_Return);
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(accepted.first().first().toRect(), QRect(0, 0, 160, 120));
        QTest::mouseClick(&overlay, Qt::LeftButton, Qt::NoModifier, {80, 60});
        QCOMPARE(accepted.count(), 1);
        overlay.hide();

        Overlay cancelledOverlay(frame);
        cancelledOverlay.show();
        QSignalSpy cancelled(&cancelledOverlay, &Overlay::cancelled);
        QSignalSpy notAccepted(&cancelledOverlay, &Overlay::accepted);
        QTest::keyClick(&cancelledOverlay, Qt::Key_Escape);
        QCOMPARE(cancelled.count(), 1);
        QCOMPARE(notAccepted.count(), 0);
        cancelledOverlay.hide();
    }
    void captureToolbarStartsWithTheSizeControl() {
        QImage image(960, 640, QImage::Format_ARGB32);
        image.fill(QColor(236, 240, 246));
        QPainter bg(&image);
        bg.fillRect(140, 120, 400, 260, QColor(255, 255, 255));
        bg.setPen(QPen(QColor(180, 190, 205), 1));
        bg.drawRect(140, 120, 400, 260);
        bg.end();
        ScreenFrame frame{"drag-test", {0, 0, 960, 640}, {0, 0, 960, 640}, image, true};
        applyTheme(ThemeMode::Light);
        Overlay overlay(frame);
        overlay.show();
        overlay.setFixedSize(960, 640);
        QTRY_VERIFY_WITH_TIMEOUT(overlay.findChildren<QFutureWatcherBase *>().isEmpty(), 5000);
        QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, {140, 120});
        QTest::mouseMove(&overlay, {540, 380});
        QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, {540, 380});
        const QRect initialSelection = overlay.selection();
        QVERIFY(!initialSelection.isEmpty());
        auto *bar = overlay.findChild<CaptureToolbar *>(QStringLiteral("captureToolbar"));
        QVERIFY(bar != nullptr && bar->isVisible());
        QCOMPARE(bar->height(), 44);
        QVERIFY(!bar->findChild<QWidget *>(QStringLiteral("captureDragBar")));
        const auto *size = bar->findChild<QPushButton *>(QStringLiteral("captureSize"));
        QVERIFY(size && size->isVisible());
        QCOMPARE(size->mapTo(bar, QPoint()).x(), 8);
        QVERIFY(overlay.rect().contains(bar->geometry()));
        QCOMPARE(overlay.selection(), initialSelection);

        auto *sidebar = overlay.findChild<CaptureSidebar *>(QStringLiteral("captureSidebar"));
        QVERIFY(sidebar != nullptr && sidebar->isVisible());
        for (auto *btn : bar->findChildren<QPushButton *>()) {
            if (btn->property("tool").toBool())
                QCOMPARE(btn->size(), QSize(32, 32));
        }
        for (auto *btn : sidebar->findChildren<QPushButton *>()) {
            if (btn->property("tool").toBool())
                QCOMPARE(btn->size(), QSize(32, 32));
        }
        auto blueBounds = [](const QImage &img) {
            int minX = img.width(), minY = img.height(), maxX = -1, maxY = -1;
            for (int y = 0; y < img.height(); ++y) {
                for (int x = 0; x < img.width(); ++x) {
                    const QColor c = img.pixelColor(x, y);
                    if (c.blue() > 200 && c.red() < 40 && c.green() > 80 && c.green() < 180) {
                        minX = std::min(minX, x);
                        minY = std::min(minY, y);
                        maxX = std::max(maxX, x);
                        maxY = std::max(maxY, y);
                    }
                }
            }
            return maxX >= minX ? QRect(minX, minY, maxX - minX + 1, maxY - minY + 1) : QRect();
        };
        const QImage barImg = bar->grab().toImage();
        QCOMPARE(barImg.pixelColor(barImg.width() / 2, 3).alpha(), 255);
        const QRect barBlue = blueBounds(barImg);
        QVERIFY(!barBlue.isEmpty());
        QVERIFY(barBlue.width() >= qRound(28 * barImg.devicePixelRatio()));
        QVERIFY(barBlue.height() >= qRound(28 * barImg.devicePixelRatio()));
        QVERIFY(std::abs(barBlue.width() - barBlue.height()) <= 2);

        artifact(overlay, "capture-unified-light.png");
        applyTheme(ThemeMode::Dark);
        QTest::qWait(30);
        const QImage darkBarImg = bar->grab().toImage();
        const QRect darkBarBlue = blueBounds(darkBarImg);
        QVERIFY(!darkBarBlue.isEmpty());
        QVERIFY(std::abs(darkBarBlue.width() - darkBarBlue.height()) <= 2);
        artifact(overlay, "capture-unified-dark.png");
        applyTheme(ThemeMode::Light);
        overlay.hide();
    }

    void captureToolbarAnchorsBelowSelectionAndKeepsInstructionsClear() {
        QImage image(960, 640, QImage::Format_RGB32);
        image.fill(QColor("#202228"));
        applyTheme(ThemeMode::Light);
        Overlay overlay(ScreenFrame{"capture-layout", image.rect(), image.rect(), image, true});
        overlay.show();
        overlay.setFixedSize(image.size());
        auto *bar = overlay.findChild<CaptureToolbar *>();
        QVERIFY(bar);
        const auto hintPixel = [&overlay] {
            const QImage shot = overlay.grab().toImage();
            return shot.pixelColor((QPointF(overlay.width() / 2, 13) * shot.devicePixelRatio()).toPoint());
        };
        const auto select = [&](QPoint start, QPoint end, bool withMove) {
            QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, start);
            if (withMove)
                QTest::mouseMove(&overlay, end);
            QCOMPARE(hintPixel(), QColor(Qt::white));
            QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, end);
            QCOMPARE(hintPixel(), QColor(Qt::white));
            QVERIFY(bar->isVisible());
            QVERIFY(bar->y() >= captureInstructionHeight);
        };
        select({120, 90}, {880, 320}, false);
        QCOMPARE(bar->geometry().right() + 1, overlay.selection().x() + overlay.selection().width());
        QVERIFY(bar->y() > overlay.selection().bottom());

        overlay.resetSelection();
        select({120, 95}, {880, 630}, true);
        QVERIFY(overlay.rect().contains(bar->geometry()));
        QCOMPARE(bar->y(), captureInstructionHeight);

        auto *more = bar->findChild<QPushButton *>("captureMore");
        QVERIFY(more);
        bool foundMenu = false;
        bool foundIcon = false;
        QTimer::singleShot(0, &overlay, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu)
                return;
            foundMenu = menu->parentWidget() == more && menu->isVisible() && !menu->actions().isEmpty();
            const auto hasIcon = [](const QMenu *item) {
                const auto actions = item->actions();
                return std::any_of(actions.cbegin(), actions.cend(), [](const QAction *action) {
                    return !action->icon().isNull();
                });
            };
            foundIcon = hasIcon(menu);
            for (auto *submenu : menu->findChildren<QMenu *>())
                foundIcon |= hasIcon(submenu);
            menu->close();
        });
        QTest::mouseClick(more, Qt::LeftButton);
        QVERIFY(foundMenu);
        QVERIFY(!foundIcon);
    }

    void captureBrushAndMosaicRenderAtNativeResolutionAndUndo() {
        const QRect logical(0, 0, 900, 600);
        QImage image(logical.size() * 2, QImage::Format_RGB32);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            for (int x = 700; x < 900; x += 2)
                painter.fillRect(x, 480, 1, 160, Qt::black);
        }
        applyTheme(ThemeMode::Light);
        Overlay overlay(ScreenFrame{"capture-markup", logical, image.rect(), image, true});
        overlay.show();
        overlay.setFixedSize(logical.size());
        CaptureStyle style;
        style.shadow = false;
        overlay.setStyle(style);
        const auto drag = [&overlay](QPoint start, QPoint end) {
            QTest::mousePress(&overlay, Qt::LeftButton, Qt::NoModifier, start);
            QTest::mouseMove(&overlay, end);
            QTest::mouseRelease(&overlay, Qt::LeftButton, Qt::NoModifier, end);
        };
        drag({100, 100}, {790, 450});
        auto *bar = overlay.findChild<CaptureToolbar *>();
        QVERIFY(bar && bar->isVisible());
        const auto button = [bar](const QString &glyph) -> QPushButton * {
            for (auto *control : bar->findChildren<QPushButton *>())
                if (control->property("glyphName").toString() == glyph)
                    return control;
            return nullptr;
        };
        auto *brush = button("brush");
        auto *mosaic = button("mosaic");
        auto *undo = button("undo");
        auto *scroll = button("scroll");
        QVERIFY(brush && mosaic && undo && scroll);
        QVERIFY(!undo->isEnabled());
        const auto original = overlay.selectionPixels();
        const QRect area = overlay.selection();
        auto *readout = bar->findChild<QPushButton *>("captureSize");
        QVERIFY(readout);
        QVERIFY(readout->width() >= readout->fontMetrics().horizontalAdvance(readout->text()) + 12);
        auto *ratio = bar->findChild<QPushButton *>("captureRatio");
        QVERIFY(ratio);
        QVERIFY(ratio->mapTo(bar, QPoint(ratio->width(), 0)).x() <= brush->x());
        QTest::mouseClick(brush, Qt::LeftButton);
        QVERIFY(brush->isChecked());
        drag({180, 200}, {290, 200});
        const auto brushed = overlay.selectionImage();
        const QPoint strokeProbe = QPoint(440, 400) - area.topLeft();
        QCOMPARE(brushed.size(), original.size());
        QCOMPARE(brushed.pixelColor(strokeProbe), QColor("#ff453a"));
        QCOMPARE(original.pixelColor(strokeProbe), QColor(Qt::white));

        QTest::keyClick(&overlay, Qt::Key_M);
        QVERIFY(mosaic->isChecked());
        QVERIFY(!brush->isChecked());
        drag({355, 245}, {435, 310});
        QCOMPARE(overlay.selection(), area);
        QCOMPARE(overlay.selectionPixels(), original);
        const QImage edited = overlay.selectionImage();
        const QPoint mosaicProbe = QPoint(760, 540) - area.topLeft();
        const QColor pixelated = edited.pixelColor(mosaicProbe);
        QVERIFY(pixelated.red() > 40 && pixelated.red() < 215);
        QCOMPARE(edited.pixelColor(strokeProbe), QColor("#ff453a"));
        QCOMPARE(edited.pixelColor(QPoint(600, 530) - area.topLeft()), QColor(Qt::white));
        QVERIFY(!scroll->isEnabled());
        QVERIFY(undo->isEnabled());
        artifact(overlay, "capture-brush-mosaic.png");

        QSignalSpy copied(&overlay, &Overlay::copyRequested);
        QTest::keyClick(&overlay, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(copied.count(), 1);
        QTest::keyClick(&overlay, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(overlay.selectionImage(), brushed);
        QTest::mouseClick(undo, Qt::LeftButton);
        QCOMPARE(overlay.selectionImage(), original);
        QVERIFY(!undo->isEnabled());
        QVERIFY(scroll->isEnabled());
        QSignalSpy cancelled(&overlay, &Overlay::cancelled);
        QTest::keyClick(&overlay, Qt::Key_Escape);
        QVERIFY(!mosaic->isChecked());
        QCOMPARE(cancelled.count(), 0);
    }

    void captureAndScrollBarsShareUnifiedChromeActionsAndWording() {
        applyTheme(ThemeMode::Light);
        ScrollCaptureProgress progress;
        QImage shot(240, 320, QImage::Format_ARGB32);
        shot.fill(QColor("#f5f7fa"));
        progress.move(100, 100);
        progress.show();
        QTest::qWait(30);
        auto *finish = progress.findChild<QPushButton *>(QStringLiteral("scrollFinish"));
        QVERIFY(finish && !finish->isEnabled());
        progress.setProgress(shot, 2, shot.size(), QRect(0, 0, 240, 320), true, Qt::Vertical);
        QTest::qWait(30);
        QCOMPARE(progress.height(), 44);
        QVERIFY(!progress.findChild<QWidget *>(QStringLiteral("scrollDragBar")));
        const auto *size = progress.findChild<QLabel *>(QStringLiteral("scrollSize"));
        QVERIFY(size && size->isVisible());
        QCOMPARE(progress.layout()->itemAt(0)->widget(), static_cast<const QWidget *>(size));
        auto *pin = progress.findChild<QPushButton *>(QStringLiteral("scrollPin"));
        auto *save = progress.findChild<QPushButton *>(QStringLiteral("scrollSave"));
        auto *copy = progress.findChild<QPushButton *>(QStringLiteral("scrollCopy"));
        auto *cancel = progress.findChild<QPushButton *>(QStringLiteral("scrollCancel"));
        QVERIFY(finish && pin && save && copy && cancel);
        for (auto *btn : progress.findChildren<QPushButton *>()) {
            if (btn->property("tool").toBool())
                QCOMPARE(btn->size(), QSize(32, 32));
        }
        QVERIFY(finish->property("primary").toBool());
        QVERIFY(finish->x() < pin->x() && pin->x() < save->x() && save->x() < copy->x() && copy->x() < cancel->x());
        QCOMPARE(finish->toolTip(), QStringLiteral("批注"));
        QCOMPARE(pin->toolTip(), QStringLiteral("贴图"));
        QCOMPARE(save->toolTip(), QStringLiteral("保存图片"));
        QCOMPARE(copy->toolTip(), QStringLiteral("复制图像"));
        QVERIFY(!copy->toolTip().contains(QStringLiteral("关闭长截图")));
        auto blueBounds = [](const QImage &img) {
            int minX = img.width(), minY = img.height(), maxX = -1, maxY = -1;
            for (int y = 0; y < img.height(); ++y) {
                for (int x = 0; x < img.width(); ++x) {
                    const QColor c = img.pixelColor(x, y);
                    if (c.blue() > 200 && c.red() < 40 && c.green() > 80 && c.green() < 180) {
                        minX = std::min(minX, x);
                        minY = std::min(minY, y);
                        maxX = std::max(maxX, x);
                        maxY = std::max(maxY, y);
                    }
                }
            }
            return maxX >= minX ? QRect(minX, minY, maxX - minX + 1, maxY - minY + 1) : QRect();
        };
        const QImage scrollImg = progress.grab().toImage();
        QCOMPARE(scrollImg.pixelColor(scrollImg.width() / 2, 3).alpha(), 255);
        const QRect scrollBlue = blueBounds(scrollImg);
        QVERIFY(!scrollBlue.isEmpty());
        QVERIFY(scrollBlue.width() >= qRound(28 * scrollImg.devicePixelRatio()));
        QVERIFY(std::abs(scrollBlue.width() - scrollBlue.height()) <= 2);
        artifact(progress, "scroll-unified-light.png");
        applyTheme(ThemeMode::Dark);
        QTest::qWait(30);
        const QImage darkScrollImg = progress.grab().toImage();
        const QRect darkScrollBlue = blueBounds(darkScrollImg);
        QVERIFY(!darkScrollBlue.isEmpty());
        QVERIFY(std::abs(darkScrollBlue.width() - darkScrollBlue.height()) <= 2);
        artifact(progress, "scroll-unified-dark.png");
        applyTheme(ThemeMode::Light);
        progress.hide();
    }
    void roundedMenusAndTooltipsHaveTransparentCorners() {
        auto grabTransparent = [](QWidget *w) {
            const qreal dpr = w->devicePixelRatioF();
            QImage img(qRound(w->width() * dpr), qRound(w->height() * dpr), QImage::Format_ARGB32_Premultiplied);
            img.setDevicePixelRatio(dpr);
            img.fill(Qt::transparent);
            w->render(&img, QPoint(), QRegion(), QWidget::DrawWindowBackground | QWidget::DrawChildren);
            return img;
        };
        auto assertTransparentCorners = [](const QImage &img) {
            QVERIFY(img.width() >= 12 && img.height() >= 12);
            QCOMPARE(img.pixelColor(0, 0).alpha(), 0);
            QCOMPARE(img.pixelColor(img.width() - 1, 0).alpha(), 0);
            QCOMPARE(img.pixelColor(0, img.height() - 1).alpha(), 0);
            QCOMPARE(img.pixelColor(img.width() - 1, img.height() - 1).alpha(), 0);
        };
        const QString folder = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        auto saveImg = [&](const QImage &img, const QString &name) {
            if (!folder.isEmpty()) {
                QDir().mkpath(folder);
                QVERIFY(img.save(QDir(folder).filePath(name)));
            }
        };

        for (const auto mode : {ThemeMode::Dark, ThemeMode::Light}) {
            const QString tag = mode == ThemeMode::Dark ? QStringLiteral("dark") : QStringLiteral("light");
            applyTheme(mode);

            QMenu menu;
            menu.addAction(QStringLiteral("截图（Ctrl+Shift+A）"));
            menu.addAction(QStringLiteral("贴图（Ctrl+T）"));
            menu.addSeparator();
            menu.addAction(QStringLiteral("设置"));
            menu.popup(QPoint(120, 120));
            QTest::qWait(30);
            QVERIFY(menu.testAttribute(Qt::WA_TranslucentBackground));
            QVERIFY(menu.windowFlags().testFlag(Qt::NoDropShadowWindowHint));
            QVERIFY(!menu.autoFillBackground());
            const QImage menuImg = grabTransparent(&menu);
            assertTransparentCorners(menuImg);
            QVERIFY(menuImg.pixelColor(menuImg.width() / 2, menuImg.height() / 2).alpha() > 200);
            saveImg(menuImg, QStringLiteral("menu-rounded-%1.png").arg(tag));
            menu.hide();

            QWidget host;
            host.setObjectName(QStringLiteral("tooltipHost"));
            host.setAttribute(Qt::WA_AlwaysShowToolTips);
            host.resize(160, 60);
            host.move(100, 100);
            host.setToolTip(QStringLiteral("重置圆角、边框与阴影"));
            host.show();
            QVERIFY(QTest::qWaitForWindowExposed(&host));
            QHelpEvent tipHelp(QEvent::ToolTip, host.rect().center(), host.mapToGlobal(host.rect().center()));
            QApplication::sendEvent(&host, &tipHelp);
            QCoreApplication::processEvents();
            QVERIFY(QToolTip::isVisible());
            QWidget *tip = nullptr;
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (w->isVisible() && (w->inherits("QTipLabel") || w->windowType() == Qt::ToolTip)) {
                    tip = w;
                    break;
                }
            }
            if (!tip) {
                for (QWidget *w : QApplication::topLevelWidgets()) {
                    qDebug() << "TOPLEVEL:" << w->metaObject()->className() << w->objectName()
                             << "vis=" << w->isVisible() << "type=" << int(w->windowType());
                }
            }
            QVERIFY(tip != nullptr);
            QVERIFY(tip->testAttribute(Qt::WA_TranslucentBackground));
            QVERIFY(tip->windowFlags().testFlag(Qt::NoDropShadowWindowHint));
            QVERIFY(!tip->autoFillBackground());
            const QImage tipImg = grabTransparent(tip);
            assertTransparentCorners(tipImg);
            // Interior edge padding pixel (inside the border, left of text) must be dark glass, not white.
            const QColor inside = tipImg.pixelColor(qRound(4 * tipImg.devicePixelRatio()),
                                                    tipImg.height() / 2);
            QVERIFY(inside.alpha() > 200);
            QVERIFY(inside.red() < 60 && inside.green() < 60 && inside.blue() < 68);
            saveImg(tipImg, QStringLiteral("tooltip-rounded-%1.png").arg(tag));
            QToolTip::hideText();
            host.hide();
        }
        applyTheme(ThemeMode::Light);
    }
};
QTEST_MAIN(UiTests)
#include "ui_test.moc"
