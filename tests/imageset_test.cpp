#include "imageset.h"
#include "editor.h"
#include "ui.h"
#include <QFile>
#include <QDir>
#include <QJsonDocument>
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
