#include "imageset.h"
#include "editor.h"
#include "ui.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QTimer>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
using namespace h2d;
namespace {
struct TestDirectory {
    QString path = QDir::current().absoluteFilePath("build-image-set/test-" + uniqueId());
    TestDirectory() { if (!QDir().mkpath(path)) throw std::runtime_error("Cannot create test directory"); }
    QString filePath(const QString &name) const { return QDir(path).filePath(name); }
};
ImageSet sample() {
    QImage image(320, 180, QImage::Format_ARGB32); image.fill(QColor("#24364c"));
    ImageSet set; set.name = "Desktop project";
    set.pages = {{"home", "Home", fromImage(image, "file", "Home")}, {"settings", "Settings", fromImage(image, "file", "Settings")}};
    Note note; note.isGlobal = true; note.comment = "Use a larger title";
    set.pages[1].document.notes.append(note);
    return set;
}
}
class ImageSetTests : public QObject {
    Q_OBJECT
  private slots:
    void groupNotesUseUtf16AndKeepSnapshotPositions() {
        const auto emoji = QString::fromUcs4(U"\U0001F642");
        auto set = sample();
        const auto limit = emoji.repeated(5000);
        set.groupNotes = {QJsonObject{{"text", limit}}};
        validateImageSet(set);
        QJsonArray snapshot{
            QJsonObject{{"id", "blank"}, {"text", " "}},
            QJsonObject{{"id", "long"}, {"text", limit + 'x'}},
        };
        auto issues = collectGroupNoteIssues(snapshot, true);
        QCOMPARE(issues.size(), 1);
        QCOMPARE(issues.first().reason, "group_note_too_long");
        QCOMPARE(issues.first().actual.toInt(), 10001);
        QCOMPARE(issues.first().groupNoteIndex, 2);
        QCOMPARE(issues.first().groupNoteId, "long");
        for (int i = 0; i < 1000; ++i)
            snapshot.append(QJsonObject{{"text", "note"}});
        issues = collectGroupNoteIssues(snapshot, true);
        QCOMPARE(issues.size(), 2);
        QCOMPARE(issues.last().reason, "too_many_group_notes");
        QCOMPARE(issues.last().groupNoteIndex, 1002);
    }

    void feedbackOnlyIncludesAnnotatedPages() {
        const auto value = QJsonDocument::fromJson(serializeImageSetFeedback(sample())).object();
        QCOMPARE(value["schemaVersion"].toString(), QString(ImageSetFeedbackVersion));
        QCOMPARE(value["pages"].toArray().size(), 1);
        QCOMPARE(value["pages"].toArray()[0].toObject()["id"].toString(), QString("settings"));
        QCOMPARE(value["pages"].toArray()[0].toObject()["index"].toInt(), 2);
        QVERIFY(value["pages"].toArray()[0].toObject()["feedback"].toObject().contains("image"));
        QVERIFY(!value["pageIndex"].toArray()[0].toObject().contains("imageFile"));
        QVERIFY(!value["pageIndex"].toArray()[0].toObject().contains("image"));
    }
    void agentPrivacyAppliesToAnnotatedPages() {
        auto set = sample();
        set.pages[1].document.capture["windowTitle"] = "Private window";
        Editor editor;
        editor.setPreferences(defaultSettings());
        editor.setImageSet(set);
        FeedbackExportOptions options;
        options.mode = ImageExportMode::None;
        auto check = [&](bool expected) {
            const auto root = QJsonDocument::fromJson(editor.agentFeedbackBundle(options).json).object();
            const auto pages = root["pages"].toArray();
            QCOMPARE(pages.size(), 1);
            const auto feedback = pages.first().toObject()["feedback"].toObject();
            QCOMPARE(feedback["capture"].toObject().contains("windowTitle"), expected);
        };
        check(true);
        options.includeWindowTitle = false;
        check(false);
    }
    void fileFeedbackReopensWithItsPageImagesAndRejectsSwappedPixels() {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        auto set = sample();
        auto &home = set.pages[0].document;
        home.image.fill(Qt::red);
        home.png = encodeOpaquePng(home.image);
        Note note;
        note.point = QPoint(8, 10);
        note.comment = "Edit home";
        home.notes.append(note);
        const auto bundle = buildImageSetFeedbackBundle(set);
        QCOMPARE(bundle.files.size(), 2);
        const auto path = folder.filePath("feedback.json");
        saveBytes(path, bundle.json);
        QVERIFY_EXCEPTION_THROWN(loadImageSet(path), std::runtime_error);
        for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it)
            saveBytes(folder.filePath(it.key()), it.value());
        const auto restored = loadImageSet(path);
        QCOMPARE(restored.pages.size(), 2);
        QCOMPARE(restored.pages[0].document.png, home.png);
        QCOMPARE(restored.pages[0].document.notes.first().comment, note.comment);
        QCOMPARE(restored.pages[1].document.png, set.pages[1].document.png);
        auto root = QJsonDocument::fromJson(bundle.json).object();
        const auto pages = root["pages"].toArray();
        auto first = pages[0].toObject();
        for (const auto &wrong : {QString("../outside.png"), pages[1].toObject()["imageFile"].toString()}) {
            first["imageFile"] = wrong;
            root["pages"] = QJsonArray{first, pages[1]};
            saveBytes(path, QJsonDocument(root).toJson());
            QVERIFY_EXCEPTION_THROWN(loadImageSet(path), std::runtime_error);
        }
        saveBytes(path, bundle.json);
        saveBytes(folder.filePath(pages[0].toObject()["imageFile"].toString()), set.pages[1].document.png);
        QVERIFY_EXCEPTION_THROWN(loadImageSet(path), std::runtime_error);
    }
    void projectRoundTripKeepsEveryPageAndGroupNotes() {
        try {
        TestDirectory dir;
        auto set = sample(); set.groupNotes.append(QJsonObject{{"text", "Consistent spacing"}});
        set.pages[1].document.favorite = true;
        const auto project = serializeImageSet(set);
        saveBytes(dir.filePath("project.edithere"), project);
        const auto artifacts = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        if (!artifacts.isEmpty()) {
            QVERIFY(QDir().mkpath(artifacts));
            saveBytes(QDir(artifacts).filePath("image-set-project-v1.json"), project);
        }
        QVERIFY(isImageSetFile(dir.filePath("project.edithere")));
        const auto restored = loadImageSet(dir.filePath("project.edithere"));
        QCOMPARE(restored.pages.size(), 2);
        QCOMPARE(restored.pages[1].id, QString("settings"));
        QVERIFY(!restored.pages[0].document.favorite);
        QVERIFY(restored.pages[1].document.favorite);
        QCOMPARE(restored.pages[1].document.notes[0].comment, QString("Use a larger title"));
        QCOMPARE(imageSetAnnotationCount(restored), 2);
        auto external = QJsonDocument::fromJson(project).object();
        auto pages = external["pages"].toArray();
        auto second = pages[1].toObject();
        second["favorite"] = false;
        pages[1] = second;
        external["pages"] = pages;
        saveBytes(dir.filePath("project.edithere"), QJsonDocument(external).toJson());
        QVERIFY(!loadImageSet(dir.filePath("project.edithere")).pages[1].document.favorite);
        second["favorite"] = "true";
        pages[1] = second;
        external["pages"] = pages;
        saveBytes(dir.filePath("project.edithere"), QJsonDocument(external).toJson());
        QVERIFY_EXCEPTION_THROWN(loadImageSet(dir.filePath("project.edithere")), std::runtime_error);
        } catch (const std::exception &error) { QFAIL(error.what()); }
    }
    void activePageRoundTripsByIdAndLegacyProjectsOpenAtTheFirstPage() {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto file = folder.filePath("gallery.edithere");
        Editor editor;
        editor.setImageSet(sample());
        auto *tabs = editor.findChild<QTabBar *>("imageSetTabs");
        QVERIFY(tabs);
        QCOMPARE(tabs->currentIndex(), 0);
        tabs->setCurrentIndex(1);
        saveBytes(file, editor.projectBytes());
        editor.loadMedia(file);
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(editor.document().notes.first().comment, "Use a larger title");

        auto set = loadImageSet(file);
        QCOMPARE(set.activeId, "settings");
        set.pages.move(1, 0);
        saveBytes(file, serializeImageSet(set));
        editor.loadMedia(file);
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(editor.document().notes.size(), 1);
        QVERIFY(!QJsonDocument::fromJson(serializeImageSetFeedback(set)).object().contains("activeId"));

        auto legacy = QJsonDocument::fromJson(serializeImageSet(sample())).object();
        legacy.remove("activeId");
        saveBytes(file, QJsonDocument(legacy).toJson());
        editor.loadMedia(file);
        QCOMPARE(tabs->currentIndex(), 0);
        QVERIFY(editor.document().notes.isEmpty());
        legacy["activeId"] = "removed-by-cli";
        saveBytes(file, QJsonDocument(legacy).toJson());
        QCOMPARE(loadImageSet(file).activeId, "home");
    }
    void manifestReplacementKeepsPageIdentityAndRejectsStaleHash() {
        TestDirectory dir; auto set = sample();
        const auto image = dir.filePath("home.png"); saveBytes(image, set.pages[0].document.png);
        const auto manifest = dir.filePath("set.json");
        QJsonObject value{{"schemaVersion", ImageSetVersion}, {"name", "Project"}, {"pages", QJsonArray{QJsonObject{{"id", "home"}, {"name", "Home"}, {"path", "home.png"}, {"favorite", true}}}}};
        saveBytes(manifest, QJsonDocument(value).toJson());
        QCOMPARE(loadImageSet(manifest).pages[0].id, QString("home"));
        QVERIFY(loadImageSet(manifest).pages[0].document.favorite);
        QImage next(200, 100, QImage::Format_ARGB32); next.fill(Qt::red); saveBytes(image, encodePng(next));
        const auto updated = loadImageSet(manifest);
        QCOMPARE(updated.pages[0].id, QString("home")); QCOMPARE(updated.pages[0].document.image.size(), QSize(200, 100));
        auto page = value["pages"].toArray()[0].toObject(); page["sha256"] = QString(64, '0'); value["pages"] = QJsonArray{page};
        saveBytes(manifest, QJsonDocument(value).toJson());
        QVERIFY_EXCEPTION_THROWN(loadImageSet(manifest), std::runtime_error);
    }
    void editingOneGroupNoteKeepsOtherNotesIdsAndParagraphs() {
        auto set = sample();
        const QJsonObject one{{"id", "one"}, {"number", 4}, {"text", "Line 1\n\nLine 2"}};
        const QJsonObject two{{"id", "two"}, {"number", 9}, {"text", "Original second note"}};
        set.groupNotes = {one, two};
        Editor editor;
        editor.setImageSet(set);
        auto *open = editor.findChild<QPushButton *>("imageSetGroupNotes");
        QVERIFY(open);
        QTimer::singleShot(0, &editor, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto *input = dialog->findChild<QPlainTextEdit *>();
            QVERIFY(input);
            auto *selector = dialog->findChild<QComboBox *>("groupNoteSelector");
            QVERIFY(selector);
            QCOMPARE(selector->count(), 2);
            QVERIFY(selector->itemText(0).startsWith("#4 "));
            selector->setCurrentIndex(1);
            input->setPlainText("Revised second note");
            QVERIFY(selector->currentText().startsWith("#9 "));
            dialog->accept();
        });
        open->click();
        const auto saved = QJsonDocument::fromJson(editor.projectBytes()).object()["groupNotes"].toArray();
        QCOMPARE(saved.size(), 2);
        QCOMPARE(saved[0].toObject(), one);
        QCOMPARE(saved[1].toObject()["id"].toString(), QString("two"));
        QCOMPARE(saved[1].toObject()["number"].toInt(), 9);
        QCOMPARE(saved[1].toObject()["text"].toString(), QString("Revised second note"));
        QVERIFY(editor.hasUnsavedChanges());
        const auto exported = QJsonDocument::fromJson(editor.agentFeedback(false)).object()["groupNotes"].toArray();
        QCOMPARE(exported.size(), 2);
        QCOMPARE(exported[1].toObject()["number"].toInt(), 2);
        QVERIFY(!exported[1].toObject().contains("id"));
    }
    void groupDialogCannotModifyAReplacementProject() {
        Editor editor;
        editor.setImageSet(sample());
        auto *open = editor.findChild<QPushButton *>("imageSetGroupNotes");
        QVERIFY(open);
        const QJsonArray replacementNotes{QJsonObject{{"text", "New project"}}};
        QTimer::singleShot(0, &editor, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(3000, dialog, &QDialog::reject);
            auto *input = dialog->findChild<QPlainTextEdit *>();
            QVERIFY(input);
            input->setPlainText("Old project");
            auto next = sample();
            next.groupNotes = replacementNotes;
            editor.setImageSet(next);
            dialog->accept();
        });
        open->click();
        QCOMPARE(QJsonDocument::fromJson(editor.projectBytes()).object()["groupNotes"].toArray(), replacementNotes);
        QVERIFY(!editor.hasUnsavedChanges());
    }
    void switchingPagesPreservesEditsAndSubmittedReviewCanBeReplaced() {
        Editor editor; editor.setImageSet(sample());
        auto tabs = editor.findChild<QTabBar *>("imageSetTabs"); QVERIFY(tabs); QCOMPARE(tabs->count(), 2);
        QCOMPARE(editor.document().notes.size(), 0);
        tabs->setCurrentIndex(1); QCOMPARE(editor.document().notes.size(), 1);
        auto &doc = const_cast<Document &>(editor.document()); doc.notes[0].comment = "Edited settings title"; doc.dirty = true;
        tabs->setCurrentIndex(0); tabs->setCurrentIndex(1);
        QCOMPARE(editor.document().notes[0].comment, QString("Edited settings title"));
        QVERIFY(editor.hasUnsavedChanges());
        const auto feedback = QJsonDocument::fromJson(editor.agentFeedback(true)).object();
        QCOMPARE(feedback["pages"].toArray().size(), 1);
        editor.markFeedbackSubmitted(); QVERIFY(!editor.hasUnsavedChanges());
        editor.setDocument(sample().pages[0].document); QVERIFY(!editor.hasImageSet()); QVERIFY(tabs->parentWidget()->isHidden());
    }
    void exportRevealsThePageAndNoteWithUnresolvedOwnership() {
        auto set = sample();
        set.pages[1].snapshotPageIndex = 8;
        auto &doc = set.pages[1].document;
        doc.layout = createLayout(doc.image.size(), {{QRect(10, 10, 80, 60), manualTarget()}});
        const auto group = doc.layout->groups.first();
        transformLayoutGroup(*doc.layout, group.id, group.originalBounds.translated(90, 0));
        Note child;
        child.isPoint = false;
        child.rect = QRect(170, 20, 30, 30);
        child.comment = "Resolve this note";
        child.parent = ParentLink{group.originalBounds, ParentState::Unknown};
        doc.notes = {child};
        Editor editor;
        editor.setImageSet(set);
        auto *tabs = editor.findChild<QTabBar *>("imageSetTabs");
        QVERIFY(tabs);
        QCOMPARE(tabs->currentIndex(), 0);
        try {
            editor.agentFeedbackBundle({});
            QFAIL("An unresolved parent must block export");
        } catch (const DocumentValidationError &error) {
            QVERIFY(!error.issues.isEmpty());
            QCOMPARE(error.issues.first().pageId, set.pages[1].id);
            QCOMPARE(error.issues.first().pageIndex, 8);
        }
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(editor.canvas()->selected(), child.id);
        auto *standalone = editor.findChild<QPushButton *>("keepAsStandalone");
        QVERIFY(standalone && standalone->isVisible());
        standalone->click();
        QVERIFY_THROWS_NO_EXCEPTION(editor.agentFeedbackBundle({}));
    }
    void switchingPagesKeepsHistoryAndDetectionLocalToEachPage() {
        auto set = sample();
        auto &first = set.pages[0].document;
        first = fromImage(exampleImage(), "file", "Home");
        first.candidates.append({QRect(2, 3, 12, 14), manualTarget()});
        Editor editor;
        editor.setImageSet(set);
        const auto tabs = editor.findChild<QTabBar *>("imageSetTabs");
        const auto add = editor.findChild<QPushButton *>("addGlobalNote");
        QPushButton *undo = nullptr, *redo = nullptr;
        for (auto *button : editor.findChildren<QPushButton *>()) {
            if (button->toolTip() == "撤销") undo = button;
            if (button->toolTip() == "重做") redo = button;
        }
        QVERIFY(tabs && add && undo && redo);
        QTRY_VERIFY(editor.document().candidates.size() > 1);
        const auto count = editor.document().candidates.size();
        add->click();
        QCOMPARE(editor.document().notes.size(), 1);
        auto *text = editor.findChild<QPlainTextEdit *>("noteText_" + editor.document().notes.first().id);
        QVERIFY(text);
        text->setPlainText("Home page only");
        tabs->setCurrentIndex(1);
        QVERIFY(!undo->isEnabled());
        QCOMPARE(editor.document().notes.first().comment, "Use a larger title");
        tabs->setCurrentIndex(0);
        QVERIFY(undo->isEnabled());
        undo->click();
        QVERIFY(editor.document().notes.isEmpty());
        tabs->setCurrentIndex(1);
        QVERIFY(!redo->isEnabled());
        tabs->setCurrentIndex(0);
        QVERIFY(redo->isEnabled());
        redo->click();
        QCOMPARE(editor.document().notes.first().comment, "Home page only");
        const auto explode = editor.findChild<QPushButton *>("explodeButton");
        QVERIFY(explode);
        QTRY_VERIFY(explode->isEnabled());
        QCOMPARE(editor.document().candidates.size(), count);
        QCOMPARE(editor.document().candidates.first().bounds, QRect(2, 3, 12, 14));
        editor.setImageSet(sample());
        QVERIFY(!undo->isEnabled() && !redo->isEnabled());
    }
    void duplicateIdsFailAndGroupOnlyFeedbackDoesNotAttachImages() {
        auto set = sample(); set.pages[1].id = "home";
        QVERIFY_EXCEPTION_THROWN(serializeImageSet(set), std::runtime_error);
        set = sample(); set.pages[1].document.notes.clear(); set.groupNotes.append(QJsonObject{{"text", "Use dark mode"}});
        const auto value = QJsonDocument::fromJson(serializeImageSetFeedback(set)).object();
        QCOMPARE(value["pages"].toArray().size(), 0); QCOMPARE(value["groupNotes"].toArray().size(), 1);
    }
    void rendersProjectReview() {
        applyTheme();
        auto set = sample();
        const auto manifest = qEnvironmentVariable("EDITHERE_SET_VISUAL_MANIFEST");
        if (!manifest.isEmpty()) set = loadImageSet(manifest);
        Editor editor; editor.setImageSet(set);
        auto tabs = editor.findChild<QTabBar *>("imageSetTabs");
        QVERIFY(tabs); tabs->setCurrentIndex(1);
        QTest::qWait(100);
        const auto image = editor.grab();
        QVERIFY(!image.isNull()); QVERIFY(image.width() >= 600);
        const auto output = qEnvironmentVariable("EDITHERE_SET_VISUAL_OUTPUT");
        if (!output.isEmpty()) QVERIFY(image.save(output));
    }
};
QTEST_MAIN(ImageSetTests)
#include "imageset_test.moc"
