#include "videoproject.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <stdexcept>
using namespace h2d;
namespace {
Document frameDocument(const QString &comment) {
    QImage image(320, 180, QImage::Format_ARGB32);
    image.fill(QColor("#26374f"));
    auto document = fromImage(image, "file", "Video frame");
    if (!comment.isEmpty()) {
        Note note;
        note.isPoint = false;
        note.rect = {80, 40, 100, 32};
        note.comment = comment;
        document.notes.append(note);
    }
    return document;
}
VideoProject sampleProject() {
    VideoProject project;
    project.source = "D:/missing-source/宣传动画.mp4";
    project.durationMs = 30000;
    project.positionMs = 12000;
    project.frames = {{12540999, frameDocument("第二个时间点：标题向右移动")},
                      {4000123, frameDocument("第一个时间点：标题改为 EditHere")}};
    return project;
}
QJsonObject projectRoot(const VideoProject &project) {
    return QJsonDocument::fromJson(serializeVideoProject(project)).object();
}
bool rejects(QJsonObject root) {
    QTemporaryDir directory;
    const auto path = directory.filePath("invalid.edithere");
    saveBytes(path, QJsonDocument(root).toJson());
    try {
        loadVideoProject(path);
        return false;
    } catch (const std::runtime_error &) {
        return true;
    }
}
QJsonObject changedFrame(QJsonObject root, int index, const QString &key, const QJsonValue &value) {
    auto frames = root["frames"].toArray();
    auto frame = frames[index].toObject();
    frame[key] = value;
    frames[index] = frame;
    root["frames"] = frames;
    return root;
}
} // namespace

class VideoProjectTests : public QObject {
    Q_OBJECT
  private slots:
    void defaultAndFramePageContextSurviveProjectsAndFeedbackWithTitlePrivacy() {
        auto project = sampleProject();
        project.capture = {{"source", "video"}, {"capturedAt", "2026-10-17T00:00:00Z"},
                           {"fileName", "game.mp4"}, {"windowTitle", "Game document"}, {"appName", "Game.exe"},
                           {"page", "默认游戏界面"}, {"pageSource", "agent"}};
        project.frames[0].document.capture.insert("page", "背包页面");
        project.frames[0].document.capture.insert("pageSource", "agent");
        project.frames[0].document.capture.insert("windowTitle", "Frame document");
        project.frames[1].document.capture.insert("page", "游戏主页面");
        project.frames[1].document.capture.insert("pageSource", "agent");
        QTemporaryDir directory;
        const auto path = directory.filePath("video.edithere"); saveBytes(path, serializeVideoProject(project));
        const auto restoredProject = loadVideoProject(path);
        QCOMPARE(restoredProject.capture, project.capture);
        QCOMPARE(restoredProject.frames[0].document.capture["page"].toString(), QString("游戏主页面"));
        QCOMPARE(restoredProject.frames[1].document.capture["page"].toString(), QString("背包页面"));
        FeedbackExportOptions options; options.mode = ImageExportMode::Embedded;
        const auto bundle = buildVideoFeedbackBundle(project, options);
        const auto root = QJsonDocument::fromJson(bundle.json).object(); QCOMPARE(root["capture"].toObject(), project.capture);
        const auto feedbackPath = directory.filePath("feedback.json"); saveBytes(feedbackPath, bundle.json);
        const auto restored = loadVideoProject(feedbackPath);
        QCOMPARE(restored.capture, project.capture);
        QCOMPARE(restored.frames[0].document.capture["page"].toString(), QString("游戏主页面"));
        QCOMPARE(restored.frames[1].document.capture["page"].toString(), QString("背包页面"));
        options.includeWindowTitle = false;
        const auto filtered = QJsonDocument::fromJson(buildVideoFeedbackBundle(project, options).json).object();
        QVERIFY(!filtered["capture"].toObject().contains("windowTitle"));
        QCOMPARE(filtered["capture"].toObject()["appName"].toString(), QString("Game.exe"));
        for (const auto &frame : filtered["frames"].toArray()) QVERIFY(!frame.toObject()["feedback"].toObject()["capture"].toObject().contains("windowTitle"));
        const auto folder = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        if (!folder.isEmpty()) {
            QVERIFY(QDir().mkpath(folder));
            saveBytes(QDir(folder).filePath("video-feedback-capture.json"), bundle.json);
            saveBytes(QDir(folder).filePath("video-project-capture.json"), serializeVideoProject(project));
        }
        auto invalid = project;
        invalid.capture.remove("pageSource");
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(invalid), std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(buildVideoFeedbackBundle(invalid), std::runtime_error);
        auto wrongRoot = root; auto capture = root["capture"].toObject(); capture["unknown"] = true; wrongRoot["capture"] = capture;
        saveBytes(feedbackPath, QJsonDocument(wrongRoot).toJson());
        QVERIFY_EXCEPTION_THROWN(loadVideoProject(feedbackPath), std::runtime_error);
    }
    void fileBundlesContainEveryFrameWithCheckedHashesAndSeparatePreviews() {
        const auto project = sampleProject();
        FeedbackExportOptions options; options.preview = true;
        const auto bundle = buildVideoFeedbackBundle(project, options);
        const auto root = QJsonDocument::fromJson(bundle.json).object();
        QCOMPARE(bundle.files.size(), 4);
        QTemporaryDir directory;
        const auto path = directory.filePath("video-feedback.json");
        saveBytes(path, bundle.json);
        for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) saveBytes(directory.filePath(it.key()), it.value());
        const auto frames = root["frames"].toArray();
        for (const auto &value : frames) {
            const auto frame = value.toObject();
            const auto image = frame["feedback"].toObject()["image"].toObject();
            QCOMPARE(image["mode"].toString(), QString("file"));
            QCOMPARE(frame["imageFile"], image["file"]);
            const auto png = bundle.files.value(image["file"].toString());
            QVERIFY(!png.isEmpty()); QCOMPARE(QImage::fromData(png).size(), QSize(320, 180));
            QCOMPARE(image["sha256"].toString(), QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex()));
            const auto previewName = image["preview"].toString();
            QVERIFY(previewName.endsWith(".annotated.png"));
            QVERIFY(!QImage::fromData(bundle.files.value(previewName), "PNG").isNull());
        }
        QCOMPARE(loadVideoProject(path).frames.size(), 2);
        const auto firstImage = frames[0].toObject()["feedback"].toObject()["image"].toObject();
        auto different = project.frames[1].document.image; different.setPixelColor(0, 0, Qt::magenta);
        saveBytes(directory.filePath(firstImage["file"].toString()), encodePng(different));
        QVERIFY_EXCEPTION_THROWN(loadVideoProject(path), std::runtime_error);
        const auto folder = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        if (!folder.isEmpty()) {
            QDir().mkpath(folder);
            saveBytes(QDir(folder).filePath("video-feedback-file.json"), bundle.json);
            for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) saveBytes(QDir(folder).filePath(it.key()), it.value());
        }
    }
    void frameSidecarsCannotAliasAnotherFrameOrItsPreview() {
        auto project = sampleProject();
        FeedbackExportOptions options;
        options.preview = true;
        for (const auto &other : {QString("a.annotated"), QString("A"), QString(245, 'x')}) {
            project.frames[0].document.id = "a";
            project.frames[1].document.id = other;
            const auto bundle = buildVideoFeedbackBundle(project, options);
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            QSet<QString> names;
            for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) {
                names.insert(it.key().toCaseFolded());
                saveBytes(dir.filePath(it.key()), it.value());
            }
            QCOMPARE(names.size(), 4);
            const auto path = dir.filePath("feedback.json");
            saveBytes(path, bundle.json);
            const auto restored = loadVideoProject(path);
            QCOMPARE(restored.frames.size(), 2);
            QCOMPARE(restored.frames[0].document.id, other);
            QCOMPARE(restored.frames[1].document.id, QString("a"));
        }
    }
    void cliDefaultFileBundleIsCompleteAndNeverOverwritesExistingAttachments() {
        const auto project = sampleProject();
        QTemporaryDir directory;
        const auto input = directory.filePath("input.edithere"); saveBytes(input, serializeVideoProject(project));
        const auto executable = QCoreApplication::applicationDirPath() +
#ifdef Q_OS_WIN
            "/edithere-cli.exe";
#else
            "/edithere-cli";
#endif
        const auto output = directory.filePath("feedback.json");
        const auto firstSidecar = directory.filePath("frame-" + project.frames[0].document.id + ".png");
        const QByteArray preexisting("unique existing pixels"); saveBytes(firstSidecar, preexisting);
        QProcess blocked; blocked.start(executable, {"export", input, "--output", output, "--preview"});
        QVERIFY(blocked.waitForStarted()); QVERIFY(blocked.waitForFinished(15000)); QCOMPARE(blocked.exitCode(), 5);
        QVERIFY(!QFileInfo::exists(output));
        QFile existing(firstSidecar); QVERIFY(existing.open(QIODevice::ReadOnly)); QCOMPARE(existing.readAll(), preexisting); existing.close();
        QCOMPARE(QDir(directory.path()).entryList(QDir::Files).size(), 2);
        QVERIFY(QFile::remove(firstSidecar));
        QProcess process; process.start(executable, {"export", input, "--output", output, "--preview"});
        QVERIFY(process.waitForStarted()); QVERIFY(process.waitForFinished(15000)); QCOMPARE(process.exitCode(), 0);
        const auto receipt = QJsonDocument::fromJson(process.readAllStandardOutput()).object(); QVERIFY(receipt["ok"].toBool());
        QVERIFY(receipt["imageIncluded"].toBool());
        QCOMPARE(loadVideoProject(output).frames.size(), 2);
        QFile json(output); QVERIFY(json.open(QIODevice::ReadOnly)); const auto original = json.readAll(); json.close();
        QCOMPARE(QDir(directory.path()).entryList(QDir::Files).size(), 6);
        QProcess duplicate; duplicate.start(executable, {"export", input, "--output", output, "--preview"});
        QVERIFY(duplicate.waitForStarted()); QVERIFY(duplicate.waitForFinished(15000)); QCOMPARE(duplicate.exitCode(), 5);
        QVERIFY(json.open(QIODevice::ReadOnly)); QCOMPARE(json.readAll(), original);
        QCOMPARE(QDir(directory.path()).entryList(QDir::Files).size(), 6);
    }
    void recognizedFrameTextHasMatchingIndexAndExportSwitch() {
        auto project = sampleProject();
        auto &note = project.frames[0].document.notes[0];
        note.recognizedText = {{"text", "Frame title"}, {"engine", "windows-ocr"}};
        const auto root = QJsonDocument::fromJson(serializeVideoFeedback(project, true)).object();
        const auto indexed = root["objects"].toArray()[1].toObject()["ocrtext"].toString();
        QCOMPARE(indexed, note.recognizedText["text"].toString());
        const auto nested = root["frames"].toArray()[1].toObject()["feedback"].toObject()["objects"].toArray()[0].toObject()["ocrtext"].toString();
        QCOMPARE(nested, indexed);
        const auto omitted = QJsonDocument::fromJson(serializeVideoFeedback(project, true, false, false)).object();
        QVERIFY(!omitted["objects"].toArray()[1].toObject().contains("ocrtext"));
        QVERIFY(!omitted["frames"].toArray()[1].toObject()["feedback"].toObject()["objects"].toArray()[0].toObject().contains("ocrtext"));
        const auto folder = qEnvironmentVariable("H2D_TEST_ARTIFACTS");
        if (!folder.isEmpty()) {
            QDir().mkpath(folder);
            const auto bundle = buildVideoFeedbackBundle(project);
            saveBytes(QDir(folder).filePath("video-feedback-ocr.json"), bundle.json);
            for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) saveBytes(QDir(folder).filePath(it.key()), it.value());
        }
    }

    void sameCoordinatesAtDifferentTimesRemainSeparate() {
        const auto project = sampleProject();
        const auto feedback = QJsonDocument::fromJson(serializeVideoFeedback(project, true)).object();
        QCOMPARE(feedback["schemaVersion"].toString(), QString("video-feedback-1"));
        QCOMPARE(feedback["video"].toObject()["source"].toString(), project.source);
        QCOMPARE(feedback["video"].toObject()["width"].toInt(), 320);
        QCOMPARE(feedback["video"].toObject()["height"].toInt(), 180);
        const auto frames = feedback["frames"].toArray();
        const auto objects = feedback["objects"].toArray();
        QCOMPARE(frames.size(), 2);
        QCOMPARE(objects.size(), 2);
        QCOMPARE(videoAnnotationCount(project), 2);
        QCOMPARE(frames[0].toObject()["timestampUs"].toInteger(), 4000123);
        QCOMPARE(frames[0].toObject()["timestampMs"].toInteger(), 4000);
        QCOMPARE(frames[1].toObject()["timestampUs"].toInteger(), 12540999);
        QCOMPARE(frames[1].toObject()["timestampMs"].toInteger(), 12540);
        QCOMPARE(objects[0].toObject()["source"], objects[1].toObject()["source"]);
        QVERIFY(objects[0].toObject()["frameId"] != objects[1].toObject()["frameId"]);
        for (int i = 0; i < frames.size(); ++i) {
            const auto frame = frames[i].toObject();
            const auto object = objects[i].toObject();
            QCOMPARE(object["frameId"], frame["id"]);
            QCOMPARE(object["timestampMs"], frame["timestampMs"]);
            QVERIFY(!frame.contains("imageFile"));
            auto existingFeedback = frame["feedback"].toObject();
            QVERIFY(existingFeedback.contains("image"));
            QCOMPARE(existingFeedback["objects"].toArray().size(), 1);
            // A frame is ordinary image feedback: no special video-aware parser
            // or removal of timestamp fields is required before loading it.
            const auto parsed = loadFeedback(existingFeedback, {});
            QCOMPARE(parsed.image.size(), QSize(320, 180));
            QCOMPARE(parsed.notes.size(), 1);
            QCOMPARE(parsed.notes[0].rect, QRect(80, 40, 100, 32));
            QCOMPARE(parsed.notes[0].comment, object["annotations"].toArray()[0].toObject()["text"].toString());
        }
        QVERIFY(!feedback["video"].toObject().contains("data"));
    }

    void projectRestoresLayoutNotesAndMissingSourceVideo() {
        auto project = sampleProject();
        auto &document = project.frames[0].document;
        document.notes.clear();
        document.layout = createLayout(document.image.size(), {});
        const auto group = addLayoutRegion(*document.layout, QRectF(10, 20, 40, 30));
        transformLayoutGroup(*document.layout, group, QRectF(100, 40, 50, 40));
        Note movement;
        movement.isPoint = false;
        movement.rect = {100, 40, 50, 40};
        movement.movementSource = QRectF(10, 20, 40, 30);
        // Empty text is valid: the graphical movement carries the instruction.
        document.notes.append(movement);
        Note global;
        global.isGlobal = true;
        global.comment = "这一帧整体减少留白";
        document.notes.append(global);
        QTemporaryDir directory;
        const auto path = directory.filePath("video.edithere");
        saveBytes(path, serializeVideoProject(project));
        QVERIFY(isVideoProjectFile(path));
        const auto restored = loadVideoProject(path);
        QCOMPARE(restored.source, project.source);
        QCOMPARE(restored.durationMs, project.durationMs);
        QCOMPARE(restored.positionMs, project.positionMs);
        QVERIFY(!restored.dirty);
        QCOMPARE(restored.frames.size(), 2);
        const auto &roundTrip = restored.frames[1].document;
        QCOMPARE(restored.frames[1].timestampUs, project.frames[0].timestampUs);
        QCOMPARE(roundTrip.id, document.id);
        QCOMPARE(roundTrip.png, document.png);
        QCOMPARE(roundTrip.image, document.image);
        QCOMPARE(roundTrip.notes, document.notes);
        QCOMPARE(roundTrip.layout, document.layout);
        const auto root = projectRoot(restored);
        QCOMPARE(root["frames"].toArray()[1].toObject()["document"].toObject()["schemaVersion"].toString(), QString("3.0.0"));
    }

    void imageOnlyFrameKeepsEditableOverlayAndOriginalPixels() {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        auto project = sampleProject();
        auto frame = frameDocument({});
        QImage badge(12, 8, QImage::Format_ARGB32);
        badge.fill(Qt::red);
        const QRectF placement(30, 50, 36, 24);
        frame.embeddedImages.append({"badge", "badge.png", {}, placement, {}, badge, "image/png", encodePng(badge)});
        project.frames.append({0, frame});
        const auto path = folder.filePath("overlays.edithere");
        const auto bytes = serializeVideoProject(project);
        const auto root = QJsonDocument::fromJson(bytes).object();
        auto nested = root["frames"].toArray().first().toObject()["document"].toObject();
        QCOMPARE(nested["schemaVersion"].toString(), QString("3.1.0"));
        nested.remove("embeddedImages");
        QVERIFY(rejects(changedFrame(root, 0, "document", nested)));
        saveBytes(path, bytes);
        const auto restored = loadVideoProject(path);
        QCOMPARE(restored.frames.size(), 3);
        QCOMPARE(restored.frames.first().timestampUs, 0);
        const auto &document = restored.frames.first().document;
        QCOMPARE(document.png, frame.png);
        QCOMPARE(document.embeddedImages.size(), 1);
        QCOMPARE(document.embeddedImages.first().rect, placement);
        QCOMPARE(document.embeddedImages.first().bytes, frame.embeddedImages.first().bytes);
        QCOMPARE(document.notes.size(), 1);
        QCOMPARE(document.notes.first().embeddedImageId, QString("badge"));
        QCOMPARE(renderDocumentResult(document).pixelColor(40, 60), QColor(Qt::red));
    }

    void blankFramesAreOmittedAndMovementOnlyFramesRemain() {
        auto project = sampleProject();
        project.frames.append({0, frameDocument({})});
        auto movementOnly = frameDocument({});
        movementOnly.layout = createLayout(movementOnly.image.size(), {});
        const auto group = addLayoutRegion(*movementOnly.layout, QRectF(10, 10, 30, 20));
        transformLayoutGroup(*movementOnly.layout, group, QRectF(120, 60, 60, 40));
        project.frames.append({18000000, movementOnly});
        const auto root = projectRoot(project);
        QCOMPARE(root["frames"].toArray().size(), 3);
        const auto feedback = QJsonDocument::fromJson(serializeVideoFeedback(project, false)).object();
        QCOMPARE(feedback["frames"].toArray().size(), 3);
        QCOMPARE(feedback["objects"].toArray().size(), 3);
        const auto last = feedback["frames"].toArray().last().toObject()["feedback"].toObject();
        QVERIFY(last["objects"].toArray()[0].toObject().contains("movement"));
        QCOMPARE(last["objects"].toArray()[0].toObject()["annotations"].toArray().size(), 0);
    }

    void countsEachCommentAndUnannotatedMovementOnce() {
        auto project = sampleProject();
        auto document = frameDocument({});
        const QRectF source(10, 10, 40, 20), target(100, 60, 40, 20);
        document.layout = importLayoutSequences({{source, {target}},
            {QRectF(10, 100, 30, 20), {QRectF(150, 100, 30, 20)}}}, document.image.size());
        for (const auto *comment : {"Move title", "Align to grid"}) {
            Note note;
            note.isPoint = false;
            note.rect = target.toAlignedRect();
            note.movementSource = source;
            note.comment = comment;
            document.notes.append(note);
        }
        QCOMPARE(documentAnnotationCount(document), 3);
        project.frames.append({18000000, document});
        QCOMPARE(videoAnnotationCount(project), 5);
    }

    void emptyMovementCardsCountOnlyWhenTheirFeedbackSurvives() {
        auto document = frameDocument({});
        const QRectF source(10, 10, 200, 100), jitter(10.2, 10.2, 200.6, 99.7);
        document.layout = importLayoutSequences({{source, {jitter}}}, document.image.size());
        Note card;
        card.isPoint = false;
        card.movementSource = source;
        card.rect = jitter.toAlignedRect();
        document.notes = {card};
        QCOMPARE(documentAnnotationCount(document), 0);
        QVERIFY(exportFeedback(document)["objects"].toArray().isEmpty());
        document.notes.first().recognizedText = {{"text", "Title"}, {"engine", "test"}};
        QCOMPARE(documentAnnotationCount(document), 1);
        QCOMPARE(exportFeedback(document)["objects"].toArray().size(), 1);
        const auto target = source.translated(60, 0);
        document.layout = importLayoutSequences({{source, {target}}}, document.image.size());
        document.notes.first().rect = target.toRect();
        card.id = uniqueId();
        card.rect = target.toRect();
        document.notes.append(card);
        QCOMPARE(documentAnnotationCount(document), 1);
        document.notes.last().comment = "Keep this";
        QCOMPARE(documentAnnotationCount(document), 1);
        document.notes.first().comment = "And this";
        QCOMPARE(documentAnnotationCount(document), 2);
    }

    void feedbackOmitsFramesContainingOnlyResizeJitter() {
        auto project = sampleProject();
        project.frames.clear();
        auto document = frameDocument({});
        document.layout = importLayoutSequences({{QRectF(10, 10, 200, 100), {QRectF(10.2, 10.2, 200.6, 99.7)}}}, document.image.size());
        project.frames.append({100000, document});
        QCOMPARE(projectRoot(project)["frames"].toArray().size(), 1); // Editable storage remains lossless.
        QCOMPARE(videoAnnotationCount(project), 0);
        FeedbackExportOptions options;
        options.preview = true;
        const auto bundle = buildVideoFeedbackBundle(project, options);
        const auto feedback = QJsonDocument::fromJson(bundle.json).object();
        QVERIFY(feedback["frames"].toArray().isEmpty());
        QVERIFY(feedback["objects"].toArray().isEmpty());
        QVERIFY(bundle.files.isEmpty());
        QCOMPARE(feedback["video"].toObject()["width"].toInt(), 0);
        QCOMPARE(feedback["video"].toObject()["height"].toInt(), 0);
        project.frames.append({200000, frameDocument("Keep this frame")});
        const auto mixed = buildVideoFeedbackBundle(project, options);
        QCOMPARE(mixed.files.size(), 2);
        for (const auto &filename : mixed.files.keys()) QVERIFY(!filename.contains(document.id));
        QCOMPARE(QJsonDocument::fromJson(mixed.json).object()["frames"].toArray().size(), 1);
    }
    void feedbackRoundTripUsesOneImageAndDoesNotDuplicateIndexNotes() {
        const auto project = sampleProject();
        QTemporaryDir directory;
        const auto path = directory.filePath("video-feedback.json");
        const auto bundle = buildVideoFeedbackBundle(project);
        saveBytes(path, bundle.json);
        for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) saveBytes(directory.filePath(it.key()), it.value());
        QVERIFY(isVideoProjectFile(path));
        const auto restored = loadVideoProject(path);
        QCOMPARE(restored.source, project.source);
        QCOMPARE(restored.frames.size(), 2);
        QCOMPARE(videoAnnotationCount(restored), 2);
        QCOMPARE(restored.frames[0].document.notes.size(), 1);
        QCOMPARE(restored.frames[0].document.notes[0].comment, project.frames[1].document.notes[0].comment);
        QCOMPARE(restored.frames[0].document.id, project.frames[1].document.id);
        QCOMPARE(restored.frames[0].document.image, project.frames[1].document.image);
        // The project form remains lossless and editable after feedback import.
        saveBytes(directory.filePath("resaved.edithere"), serializeVideoProject(restored));
        QCOMPARE(loadVideoProject(directory.filePath("resaved.edithere")).frames.size(), 2);
    }

    void noImageFeedbackLoadsOnlyWithMatchingFrameFiles() {
        const auto project = sampleProject();
        const auto bytes = serializeVideoFeedback(project, false);
        const auto root = QJsonDocument::fromJson(bytes).object();
        QTemporaryDir directory;
        const auto path = directory.filePath("video-feedback.json");
        saveBytes(path, bytes);
        QVERIFY(!bytes.contains("data:image/"));
        for (const auto &frame : root["frames"].toArray()) {
            const auto image = frame.toObject()["feedback"].toObject()["image"].toObject();
            QCOMPARE(image["mode"].toString(), QString("none"));
            QVERIFY(!image.contains("file") && !image.contains("dataUrl"));
            QVERIFY(!frame.toObject().contains("imageFile"));
        }
        QVERIFY_EXCEPTION_THROWN(loadVideoProject(path), std::runtime_error);
        for (const auto &frame : project.frames)
            saveBytes(directory.filePath("frame-" + frame.document.id + ".png"), frame.document.png);
        const auto restored = loadVideoProject(path);
        QCOMPARE(restored.frames.size(), 2);
        QCOMPARE(restored.frames[0].document.image, project.frames[1].document.image);
        QCOMPARE(restored.frames[0].document.notes[0].comment, project.frames[1].document.notes[0].comment);
        QImage wrong(20, 20, QImage::Format_RGB32);
        wrong.fill(Qt::red);
        saveBytes(directory.filePath("frame-" + project.frames[1].document.id + ".png"), encodePng(wrong));
        QVERIFY_EXCEPTION_THROWN(loadVideoProject(path), std::runtime_error);
    }

    void rejectsInvalidTimeIdsDimensionsAndMissingEmbeddedProjectFrames() {
        const auto root = projectRoot(sampleProject());
        QVERIFY(rejects(changedFrame(root, 0, "timestampUs", -1)));
        QVERIFY(rejects(changedFrame(root, 0, "timestampUs", 4000123.5)));
        QVERIFY(rejects(changedFrame(root, 0, "timestampMs", 4001)));
        QVERIFY(rejects(changedFrame(root, 0, "timestampUs", 31000000)));
        auto duplicate = root;
        auto frames = duplicate["frames"].toArray();
        frames.append(frames[0]);
        duplicate["frames"] = frames;
        QVERIFY(rejects(duplicate));
        QVERIFY(rejects(changedFrame(root, 1, "id", root["frames"].toArray()[0].toObject()["id"])));
        QVERIFY(rejects(changedFrame(root, 0, "id", "../escape")));
        auto document = root["frames"].toArray()[0].toObject()["document"].toObject();
        auto capture = document["capture"].toObject();
        capture["width"] = 321;
        document["capture"] = capture;
        QVERIFY(rejects(changedFrame(root, 0, "document", document)));
        capture["width"] = 320;
        capture["pngBase64"] = QJsonValue::Null;
        document["capture"] = capture;
        QVERIFY(rejects(changedFrame(root, 0, "document", document)));
        auto badVideo = root;
        auto video = root["video"].toObject();
        video["positionMs"] = 30001;
        badVideo["video"] = video;
        QVERIFY(rejects(badVideo));
        badVideo["unexpected"] = true;
        QVERIFY(rejects(badVideo));
    }

    void rejectsInconsistentFeedbackIndexAndUnsafeImageFiles() {
        auto root = QJsonDocument::fromJson(serializeVideoFeedback(sampleProject(), true)).object();
        auto changed = root;
        auto objects = root["objects"].toArray();
        auto object = objects[0].toObject();
        object["timestampMs"] = 9999;
        objects[0] = object;
        changed["objects"] = objects;
        QVERIFY(rejects(changed));
        object["timestampMs"] = root["objects"].toArray()[0].toObject()["timestampMs"];
        object["frameId"] = "unknown-frame";
        objects[0] = object;
        changed["objects"] = objects;
        QVERIFY(rejects(changed));
        QVERIFY(rejects(changedFrame(root, 0, "imageFile", "../outside.png")));
        auto video = root["video"].toObject();
        video["height"] = 181;
        changed = root;
        changed["video"] = video;
        QVERIFY(rejects(changed));
    }

    void serializerRejectsInvalidOrAmbiguousProjectState() {
        auto project = sampleProject();
        project.frames[0].timestampUs = -1;
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(project), std::runtime_error);
        project = sampleProject();
        project.frames[0].document.id = project.frames[1].document.id;
        QVERIFY_EXCEPTION_THROWN(serializeVideoFeedback(project), std::runtime_error);
        project = sampleProject();
        project.frames[0].timestampUs = project.frames[1].timestampUs;
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(project), std::runtime_error);
        project = sampleProject();
        QImage other(321, 180, QImage::Format_RGB32);
        other.fill(Qt::white);
        project.frames[0].document = fromImage(other, "file", "different-size");
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(project), std::runtime_error);
        project = sampleProject();
        project.source.clear();
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(project), std::runtime_error);
        project = sampleProject();
        while (project.frames.size() <= MaxVideoFrames)
            project.frames.append(project.frames.first());
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(project), std::runtime_error);
    }

    void aggregateLimitsBoundDecodedImagesAndAnnotationMemory() {
        VideoProject project;
        project.source = "missing.mp4";
        QImage image(2000, 2000, QImage::Format_ARGB32);
        image.fill(Qt::white);
        auto document = fromImage(image, "file", "Shared pixels");
        Note note;
        note.point = {10, 10};
        note.comment = "修改这里";
        document.notes.append(note);
        // Image and PNG copies share backing storage in the test. The serialized
        // video would need 132 million independent decoded screenshot pixels.
        for (int i = 0; i < 33; ++i) {
            auto copy = document;
            copy.id = uniqueId();
            project.frames.append({qint64(i) * 1000000, copy});
        }
        QVERIFY_EXCEPTION_THROWN(serializeVideoProject(project), std::runtime_error);
        project.frames.clear();
        document = frameDocument({});
        for (int i = 0; i < MaxNotes; ++i) {
            Note copy;
            copy.point = {10, 10};
            copy.comment = "批注";
            document.notes.append(copy);
        }
        for (int i = 0; i < 11; ++i) {
            auto copy = document;
            copy.id = uniqueId();
            project.frames.append({qint64(i) * 1000000, copy});
        }
        QVERIFY_EXCEPTION_THROWN(serializeVideoFeedback(project, false), std::runtime_error);
    }

    void relativeVideoAddressesResolveAgainstProjectDirectory() {
        auto project = sampleProject();
        project.source = "../media/演示.mp4";
        QTemporaryDir directory;
        const auto path = directory.filePath("relative.edithere");
        saveBytes(path, serializeVideoProject(project));
        const auto restored = loadVideoProject(path);
        QCOMPARE(restored.source, QDir::cleanPath(directory.filePath(project.source)));
        const auto feedbackPath = directory.filePath("relative.json");
        saveBytes(feedbackPath, serializeVideoFeedback(project, true));
        QCOMPARE(loadVideoProject(feedbackPath).source, restored.source);
        project.source = "https://example.com/media.mp4";
        saveBytes(path, serializeVideoProject(project));
        QCOMPARE(loadVideoProject(path).source, project.source);
    }

    void emptyProjectStillReferencesVideoAndExportsValidZeroDimensions() {
        VideoProject project;
        project.source = "relative-video.mp4";
        QTemporaryDir directory;
        const auto path = directory.filePath("empty.edithere");
        saveBytes(path, serializeVideoProject(project));
        QCOMPARE(loadVideoProject(path).source, directory.filePath(project.source));
        const auto feedback = QJsonDocument::fromJson(serializeVideoFeedback(project)).object();
        QCOMPARE(feedback["frames"].toArray().size(), 0);
        QCOMPARE(feedback["video"].toObject()["width"].toInt(), 0);
        QCOMPARE(feedback["video"].toObject()["height"].toInt(), 0);
        QCOMPARE(videoAnnotationCount(project), 0);
    }

    void fileRecognitionAndTimestampLabels() {
        QVERIFY(isVideoFile("demo.MP4"));
        QVERIFY(isVideoFile("演示.webm"));
        QVERIFY(!isVideoFile("capture.png"));
        QVERIFY(!isVideoProjectFile("nonexistent.edithere"));
        QCOMPARE(videoTimeLabel(0), QString("00:00.000"));
        QCOMPARE(videoTimeLabel(12540), QString("00:12.540"));
        QCOMPARE(videoTimeLabel(3600123), QString("01:00:00.123"));
        QCOMPARE(videoTimeLabel(-10), QString("00:00.000"));
    }

    void cliExportsVideoAndHonorsNoImage() {
        const auto project = sampleProject();
        QTemporaryDir directory;
        const auto input = directory.filePath("input.edithere");
        saveBytes(input, serializeVideoProject(project));
#ifdef Q_OS_WIN
        const auto executable = QCoreApplication::applicationDirPath() + "/edithere-cli.exe";
#else
        const auto executable = QCoreApplication::applicationDirPath() + "/edithere-cli";
#endif
        for (const bool embed : {true, false}) {
            const auto output = directory.filePath(embed ? "embedded.json" : "without-images.json");
            QStringList arguments{"export", input, "--output", output};
            arguments.append(embed ? "--embed-image" : "--no-image");
            QProcess process;
            process.start(executable, arguments);
            QVERIFY2(process.waitForStarted(), qPrintable(process.errorString()));
            QVERIFY(process.waitForFinished(15000));
            QCOMPARE(process.exitCode(), 0);
            const auto result = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
            QVERIFY(result["ok"].toBool());
            QCOMPARE(result["annotations"].toInt(), 2);
            QCOMPARE(result["frames"].toInt(), 2);
            QCOMPARE(result["imageIncluded"].toBool(), embed);
            QCOMPARE(result["schemaVersion"].toString(), QString("video-feedback-1"));
            QFile file(output);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto feedback = QJsonDocument::fromJson(file.readAll()).object();
            for (const auto &frame : feedback["frames"].toArray()) {
                const auto image = frame.toObject()["feedback"].toObject()["image"].toObject();
                QCOMPARE(image["mode"].toString(), embed ? QString("embedded") : QString("none"));
                QCOMPARE(image.contains("dataUrl"), embed);
                QVERIFY(!image.contains("file"));
            }
        }
    }
};
QTEST_MAIN(VideoProjectTests)
#include "video_project_test.moc"
