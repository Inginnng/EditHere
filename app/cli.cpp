#include "agentprotocol.h"
#include "agentconnection.h"
#include "localauth.h"
#include "agentlaunch.h"
#include "diagnostics.h"
#include "model.h"
#include "settings.h"
#include "videoproject.h"
#include "imageset.h"
#include <QCoreApplication>
#include <QImageReader>
#include <QGuiApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <cstdio>
#include <memory>
using namespace h2d;
namespace {
int printResult(const QJsonObject &result) {
    if (!result["ok"].toBool()) {
        diagnostics::Options options;
        options.directory = QDir(agentStateLocation()).filePath("logs");
        if (diagnostics::start(options)) {
            const auto error = result["error"].toObject();
            diagnostics::write(diagnostics::Level::Error, "cli.request", error["message"].toString(),
                               {{"code", error["code"]}, {"connection", result["connection"]}});
            diagnostics::stop();
        }
    }
    const auto json = QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n';
    std::fwrite(json.constData(), 1, size_t(json.size()), stdout);
    std::fflush(stdout);
    return agentExitCode(result);
}
QString guiExecutable() {
#ifdef Q_OS_WIN
    return QDir(QCoreApplication::applicationDirPath()).filePath("EditHere.exe");
#else
    return QDir(QCoreApplication::applicationDirPath()).filePath("EditHere");
#endif
}
}
int main(int argc, char **argv) {
    // Numbered previews draw fonts. Only offline preview export needs a GUI
    // runtime; it creates no window. Headless Linux uses the bundled offscreen plugin.
    bool renderPreview = argc > 1 && QByteArray(argv[1]) == "export";
    bool previewRequested = false;
    for (int index = 2; index < argc; ++index) if (QByteArray(argv[index]) == "--preview") previewRequested = true;
    std::unique_ptr<QCoreApplication> application;
    if (renderPreview && previewRequested) {
#ifdef Q_OS_LINUX
        if (qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
#endif
        application = std::make_unique<QGuiApplication>(argc, argv);
    } else application = std::make_unique<QCoreApplication>(argc, argv);
    QImageReader::setAllocationLimit(256);
    auto &app = *application;
    app.setApplicationName("edithere-cli");
    app.setApplicationVersion(EDITHERE_VERSION);
    auto args = app.arguments();
    args.removeFirst();
    if (args == QStringList{"--help"} || args == QStringList{"help"} || args.isEmpty()) {
        std::puts("EditHere Agent CLI " EDITHERE_VERSION "\n"
                  "Usage:\n"
                  "  edithere-cli --help | --version\n"
                  "  edithere-cli status\n"
                  "  edithere-cli windows\n"
                  "  edithere-cli open <image-video-or-project> [--page-context <page>]\n"
                  "  edithere-cli capture --annotate --output <new.json> [--screen | --window <title> | --window-id <id>] [--embed-image | --no-image] [--preview] [--timeout <seconds>] [--page-context <page>]\n"
                  "  edithere-cli capture --output <new.png> [--screen | --window <title> | --window-id <id>]\n"
                  "  edithere-cli capture\n"
                  "  edithere-cli export <project> --output <new.json> [--embed-image | --no-image] [--preview]\n"
                  "  edithere-cli annotate <image-video-or-project> --output <new.json> [--embed-image | --no-image] [--preview] [--timeout <seconds>] [--page-context <page>]\n\n"
                  "capture --annotate opens the editor directly on the display under the pointer, or on the specified target.\n"
                  "capture --annotate and annotate wait for Finish and return to AI (default timeout 1800s; range 1..86400).\n"
                  "Feedback saves the original beside JSON by default. Output and sidecars must not exist; their parent must exist.\n"
                  "Video projects export video-feedback-1: timestamped frames and an object index linked by frameId.\n"
                  "Source videos stay referenced by path. --embed-image embeds originals; --no-image keeps only image metadata. --preview adds lossless numbered PNG previews.\n"
                  "Bare capture only acknowledges acceptance. It does not create an AI session or enable Finish and return to AI.\n"
                  "open only acknowledges acceptance. capture --output writes a new PNG without opening the editor. status and windows are read-only.\n"
                  "Project image-set manifests (edithere-image-set-1) keep stable page IDs; only annotated pages are returned.\n"
                  "Results are one UTF-8 JSON object on stdout. No feedback file is written on cancel/timeout.\n"
                  "Exit codes: 0 success, 2 arguments/protocol/ambiguity, 3 unavailable, 4 busy, 5 I/O, 6 cancelled, 7 timeout, 8 desktop access required.");
        return 0;
    }
    if (args == QStringList{"--version"}) { std::puts("EditHere " EDITHERE_VERSION); return 0; }
    const auto command = args.takeFirst();
    const bool withPath = command == "open" || command == "export" || command == "annotate";
    if (!withPath && command != "status" && command != "capture" && command != "windows")
        return printResult(agentError("invalid_arguments", "Unknown command. Run edithere-cli --help."));
    QString input, output, pageContext, windowQuery;
    quint64 windowId = 0;
    FeedbackExportOptions options;
    options.includeRecognizedText = recognizedTextExportEnabled();
    options.includeWindowTitle = windowTitleExportEnabled();
    int timeoutSeconds = 1800;
    if (withPath) {
        if (args.isEmpty() || args.first().startsWith("--"))
            return printResult(agentError("invalid_arguments", "An image, video or project path is required."));
        input = QFileInfo(args.takeFirst()).absoluteFilePath();
    }
    bool outputSeen = false, imageSeen = false, timeoutSeen = false, previewSeen = false, pageSeen = false;
    bool annotateSeen = false, screenSeen = false, windowSeen = false, windowIdSeen = false;
    while (!args.isEmpty()) {
        const auto option = args.takeFirst();
        if (option == "--output" && !outputSeen && (command == "export" || command == "annotate" || command == "capture") && !args.isEmpty()) {
            outputSeen = true;
            output = QFileInfo(args.takeFirst()).absoluteFilePath();
        } else if (option == "--annotate" && !annotateSeen && command == "capture") {
            annotateSeen = true;
        } else if (option == "--screen" && !screenSeen && command == "capture") {
            screenSeen = true;
        } else if (option == "--window" && !windowSeen && command == "capture" && !args.isEmpty()) {
            windowSeen = true;
            windowQuery = args.takeFirst().trimmed();
            if (windowQuery.isEmpty())
                return printResult(agentError("invalid_arguments", "--window title query cannot be empty."));
        } else if (option == "--window-id" && !windowIdSeen && command == "capture" && !args.isEmpty()) {
            windowIdSeen = true;
            bool ok = false;
            windowId = args.takeFirst().toULongLong(&ok);
            if (!ok || windowId == 0)
                return printResult(agentError("invalid_arguments", "--window-id must be a positive integer handle."));
        } else if ((option == "--no-image" || option == "--embed-image") && !imageSeen && (command == "export" || command == "annotate" || command == "capture")) {
            imageSeen = true; options.mode = option == "--embed-image" ? ImageExportMode::Embedded : ImageExportMode::None;
        } else if (option == "--preview" && !previewSeen && (command == "export" || command == "annotate" || command == "capture")) {
            previewSeen = true; options.preview = true;
        } else if (option == "--page-context" && !pageSeen && (command == "open" || command == "annotate" || command == "capture") && !args.isEmpty()) {
            pageSeen = true; pageContext = args.takeFirst().trimmed();
            try { validatePageContext(pageContext); } catch (const std::exception &error) { return printResult(agentError("invalid_arguments", QString::fromUtf8(error.what()))); }
        } else if (option == "--timeout" && !timeoutSeen && (command == "annotate" || command == "capture") && !args.isEmpty()) {
            timeoutSeen = true;
            bool ok = false; timeoutSeconds = args.takeFirst().toInt(&ok);
            if (!ok || timeoutSeconds < 1 || timeoutSeconds > 86400)
                return printResult(agentError("invalid_arguments", "--timeout must be between 1 and 86400 seconds."));
        } else return printResult(agentError("invalid_arguments", "Unknown, duplicate or incomplete option: " + option));
    }
    if (command == "capture") {
        const int targetCount = (screenSeen ? 1 : 0) + (windowSeen ? 1 : 0) + (windowIdSeen ? 1 : 0);
        if (targetCount > 1)
            return printResult(agentError("invalid_arguments", "--screen, --window and --window-id are mutually exclusive."));
        if (annotateSeen && !outputSeen)
            return printResult(agentError("invalid_arguments", "--output <new.json> is required with capture --annotate."));
        if (!annotateSeen && (pageSeen || imageSeen || previewSeen || timeoutSeen))
            return printResult(agentError("invalid_arguments", "--page-context, --embed-image, --no-image, --preview and --timeout with capture require --annotate."));
        if (!outputSeen && targetCount > 0)
            return printResult(agentError("invalid_arguments", "--screen, --window and --window-id require --output."));
    }
    if ((command == "export" || command == "annotate") && !outputSeen)
        return printResult(agentError("invalid_arguments", "--output <new.json> is required."));
    if (withPath && !QFileInfo(input).isFile())
        return printResult(agentError("io_error", "Input file does not exist: " + input));
    if (outputSeen) {
        const auto error = (command == "capture" && !annotateSeen)
            ? validateNewCapturePath(output)
            : validateNewFeedbackPath(output);
        if (!error.isEmpty()) return printResult(agentError("io_error", error));
    }
    options.imageFile = QFileInfo(output).completeBaseName() + ".png";
    options.previewFile = QFileInfo(output).completeBaseName() + ".annotated.png";
    auto receiptPath = [&](const QString &name) -> QJsonValue { return name.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QFileInfo(output).dir().filePath(name)); };
    if (command == "export") {
        try {
            if (isImageSetFile(input)) {
                const auto project = loadImageSet(input);
                const auto bundle = buildImageSetFeedbackBundle(project, options);
                writeNewFeedbackBundle(output, bundle);
                return printResult({{"ok", true}, {"command", "export"}, {"output", output}, {"annotations", bundle.annotationCount}, {"pages", project.pages.size()}, {"imageIncluded", options.mode != ImageExportMode::None}, {"schemaVersion", ImageSetFeedbackVersion}});
            }
            if (isVideoProjectFile(input)) {
                const auto project = loadVideoProject(input);
                const auto bundle = buildVideoFeedbackBundle(project, options);
                writeNewFeedbackBundle(output, bundle);
                return printResult({{"ok", true}, {"command", "export"}, {"output", output},
                                    {"annotations", bundle.annotationCount},
                                    {"frames", project.frames.size()}, {"imageIncluded", options.mode != ImageExportMode::None},
                                    {"imageFile", QJsonValue(QJsonValue::Null)}, {"previewFile", QJsonValue(QJsonValue::Null)},
                                    {"schemaVersion", "video-feedback-1"}});
            }
            const auto doc = loadDocument(input);
            const auto bundle = buildFeedbackBundle(doc, options);
            writeNewFeedbackBundle(output, bundle);
            return printResult({{"ok", true}, {"command", "export"}, {"output", output},
                                {"annotations", bundle.annotationCount}, {"imageIncluded", options.mode != ImageExportMode::None},
                                {"imageFile", receiptPath(bundle.imageFile)}, {"previewFile", receiptPath(bundle.previewFile)},
                                {"schemaVersion", FeedbackSchemaVersion}});
        } catch (const std::exception &error) { return printResult(agentError("io_error", QString::fromUtf8(error.what()))); }
    }
    QLocalSocket socket;
    socket.setReadBufferSize(MaxAgentMessageBytes + 4);
    const auto connection = ensureAgentConnection(command != "status", EDITHERE_VERSION,
        [&](AgentEndpoint endpoint, int timeout) {
            const QFileInfo directory(ipcRuntimeDirectory());
            if (directory.exists() || directory.isSymLink()) {
                if (const auto error = validateIpcDirectory(); !error.isEmpty())
                    return AgentSocketResult{false, QLocalSocket::SocketAccessError, error};
            }
            if (endpoint == AgentEndpoint::Agent) return connectAgentSocket(socket, agentServerName(), timeout);
            QLocalSocket desktop;
            auto result = connectAgentSocket(desktop, desktopForwardServerName(), timeout);
#ifdef Q_OS_WIN
            if (!result.connected && result.error == QLocalSocket::ServerNotFoundError)
                result = connectAgentSocket(desktop, legacyDesktopServerName(), timeout);
#endif
            if (result.connected || result.error != QLocalSocket::ServerNotFoundError) return result;
            // Detect an old GUI without sending any unauthenticated command.
            return connectAgentSocket(desktop, previousDesktopServerName(), timeout);
        }, [] {
            const auto executable = guiExecutable();
            if (!QFileInfo(executable).isFile())
                return QString("Cannot find EditHere next to this CLI. Install or unpack the complete application.");
            return launchAgentDesktop(executable);
        });
    if (!connection.isEmpty()) return printResult(connection);
    QByteArray token;
    if (const auto error = readIpcCredentials(token); !error.isEmpty())
        return printResult(agentError("authentication_required", error));
    if (const auto error = ipcPeerError(socket); !error.isEmpty())
        return printResult(agentError("authentication_required", error));
    QJsonObject request{{"protocol", 1}, {"token", QString::fromLatin1(token)}, {"command", command}};
    if (withPath) request["input"] = input;
    if (pageSeen) request["pageContext"] = pageContext;
    if (outputSeen) {
        request["output"] = output;
        if (command != "capture" || annotateSeen) {
            request["imageMode"] = options.mode == ImageExportMode::File ? "file" : options.mode == ImageExportMode::Embedded ? "embedded" : "none";
            request["preview"] = options.preview;
        }
    }
    if (command == "capture") {
        if (annotateSeen) { request["annotate"] = true; request["timeout"] = timeoutSeconds; }
        if (screenSeen) request["screen"] = true;
        if (windowSeen) request["window"] = windowQuery;
        if (windowIdSeen) request["windowId"] = QString::number(windowId);
    }
    if (command == "annotate") request["timeout"] = timeoutSeconds;
    const auto message = encodeAgentMessage(request);
    if (socket.write(message) != message.size())
        return printResult(agentConnectionError({false, socket.error(), socket.errorString()}, AgentEndpoint::Agent, "send", "Unable to send the request."));
    socket.flush();
    const qint64 deadlineMs = (command == "annotate" || (command == "capture" && annotateSeen)) ? qint64(timeoutSeconds) * 1000 + 10000 : 30000;
    QElapsedTimer waiting; waiting.start();
    QByteArray responseBytes;
    while (waiting.elapsed() < deadlineMs) {
        responseBytes += socket.readAll();
        QString error; QJsonObject response;
        const auto state = takeAgentMessage(responseBytes, response, error);
        if (state == AgentFrameState::Complete) return printResult(response);
        if (state == AgentFrameState::Invalid) return printResult(agentError("protocol_error", error));
        if (socket.state() == QLocalSocket::UnconnectedState)
            return printResult(agentConnectionError({false, socket.error(), socket.errorString()}, AgentEndpoint::Agent, "response", "EditHere disconnected before returning a result. No completion was confirmed."));
        socket.waitForReadyRead(int(qBound<qint64>(qint64(0), deadlineMs - waiting.elapsed(), qint64(500))));
    }
    socket.abort();
    return printResult(agentError("timeout", "EditHere did not respond in time. Your edits remain in the application."));
}
