#include "b2window.h"
#include "videoplayback.h"

#include <QBuffer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSignalBlocker>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace h2d {
namespace {
void retirePlayer(VideoPlayback *player, QObject *owner) {
    if (!player) return;
    player->disconnect(owner);
    player->clear();
    player->deleteLater();
}

B2Page videoPage(Document document, qint64 timestampUs, const QString &source) {
    B2Page page;
    page.id = document.id;
    page.timestampUs = timestampUs;
    page.name = QFileInfo(source).fileName();
    page.routeHint = videoTimeLabel(timestampUs / 1000);
    page.document = std::move(document);
    return page;
}

QByteArray previewJpeg(const QVideoFrame &frame) {
    auto image = VideoPlayback::imageForFrame(frame);
    if (image.width() > 1280 || image.height() > 720)
        image = image.scaled(1280, 720, Qt::KeepAspectRatio, Qt::FastTransformation);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPEG", 82)) return {};
    return bytes;
}
} // namespace

void B2Window::stopVideo() {
    ++videoEpoch_;
    retirePlayer(std::exchange(openingVideo_, nullptr), this);
    retirePlayer(std::exchange(videoPlayer_, nullptr), this);
    transientFrame_.clear();
}

QJsonObject B2Window::videoState() const {
    if (!workspace_.video) return {};
    const auto &video = *workspace_.video;
    return {{"durationMs", video.durationMs}, {"positionMs", video.positionMs},
            {"playing", videoPlayer_ && videoPlayer_->playing()},
            {"seeking", videoPlayer_ && videoPlayer_->positioning()},
            {"available", videoPlayer_ != nullptr}, {"generation", workspaceGeneration_}};
}

void B2Window::pushTransportState() {
    if (jsReady_ && workspace_.video) pushEvent("video.state", videoState());
}

void B2Window::videoError(const QString &message) {
    // Neither an unreadable new video nor a failed seek destroys the last editable frame.
    if (jsReady_) {
        pushEvent("video.error", {{"message", message}, {"generation", workspaceGeneration_}});
        pushTransportState();
    } else {
        pendingVideoError_ = message;
    }
}

bool B2Window::openVideoByPath(const QString &path) {
    const bool raw = isVideoFile(path);
    if (!raw && !isVideoProjectFile(path)) return false;
    if (agentSession_ || checkingReplacement_ || savingProject_) {
        videoError(tr("请先完成当前批注或保存操作，再打开视频。"));
        return false;
    }
    VideoProject video;
    if (raw) {
        const QFileInfo file(path);
        if (!file.isFile()) throw std::runtime_error(tr("视频文件不存在").toStdString());
        video.source = file.absoluteFilePath();
        video.capture = {{"source", "video"}, {"capturedAt", timestamp()}, {"fileName", file.fileName().left(1024)}};
    } else {
        video = loadVideoProject(path);
    }
    if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
    startVideo(std::move(video));
    return true;
}

void B2Window::startVideo(VideoProject project, bool relocate) {
    retirePlayer(std::exchange(openingVideo_, nullptr), this);
    const bool review = !project.frames.isEmpty();
    if (review) {
        // A project remains reviewable, including its exact saved pixels, even
        // if the video was moved or this machine lacks the source codec.
        if (!allowReplace()) return;
        resetWorkspace();
        for (auto &frame : project.frames) {
            auto page = videoPage(std::move(frame.document), frame.timestampUs, project.source);
            page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
            workspace_.pages.append(std::move(page));
        }
        project.frames.clear();
        auto selected = std::find_if(workspace_.pages.cbegin(), workspace_.pages.cend(),
            [&](const B2Page &page) { return page.timestampUs / 1000 == project.positionMs; });
        if (selected == workspace_.pages.cend()) selected = workspace_.pages.cbegin();
        workspace_.activePageId = selected->id;
        project.positionMs = selected->timestampUs / 1000;
        workspace_.video = project;
        pushWorkspaceState();
        navigateToView("workspace");
        detectNextPage();
        emit videoOpened();
    }
    if (!QFileInfo(project.source).isFile()) {
        videoError(tr("源视频未找到，可查看已保存的批注画面，或重新指定视频。"));
        return;
    }

    // Decode into a candidate player before asking to discard anything. A new
    // open, clearing the workspace or cancelling a replacement invalidates it.
    auto *player = openingVideo_ = new VideoPlayback(this);
    player->hide();
    const int generation = workspaceGeneration_;
    const auto fail = [this, player, generation](const QString &message) {
        if (openingVideo_ != player) return;
        retirePlayer(std::exchange(openingVideo_, nullptr), this);
        if (generation == workspaceGeneration_) videoError(message);
    };
    connect(player, &VideoPlayback::failed, this, fail);
    connect(player, &VideoPlayback::frameCaptureFailed, this, fail);
    auto *deadline = new QTimer(player);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, this, [fail] { fail(tr("无法读取当前视频画面")); });
    deadline->start(15000);
    connect(player, &VideoPlayback::framePaused, this, [player] { player->captureCurrentFrame(); });
    const auto source = project.source;
    const auto position = project.positionMs;
    connect(player, &VideoPlayback::frameCaptured, this,
            [this, player, generation, review, relocate, deadline, fail, project = std::move(project)]
            (const QImage &image, qint64 pts) mutable {
        if (openingVideo_ != player) return;
        deadline->stop();
        if (generation != workspaceGeneration_ || agentSession_) {
            retirePlayer(std::exchange(openingVideo_, nullptr), this);
            return;
        }
        const bool keepPages = review || relocate;
        if (keepPages && (!workspace_.video || workspace_.pages.isEmpty() ||
                workspace_.pages.first().document.image.size() != image.size() ||
                (player->durationMs() > 0 && workspace_.pages.last().timestampUs / 1000 > player->durationMs()))) {
            fail(tr("视频尺寸或时长与已保存的批注画面不匹配。"));
            return;
        }
        B2Page first;
        if (!keepPages) {
            try {
                auto doc = fromImage(image.convertToFormat(QImage::Format_RGB32), "video", videoTimeLabel(pts / 1000), true);
                doc.capture = project.capture;
                first = videoPage(std::move(doc), pts, project.source);
            } catch (const std::exception &e) {
                return fail(QString::fromUtf8(e.what()));
            }
            if (!allowReplace() || openingVideo_ != player || generation != workspaceGeneration_ || agentSession_) {
                if (openingVideo_ == player) retirePlayer(std::exchange(openingVideo_, nullptr), this);
                return;
            }
        }
        openingVideo_ = nullptr;
        player->disconnect(this);
        if (!keepPages) {
            resetWorkspace();
            first.mediaUrl = server_.registerImage(first.id, first.document.image, first.document.png);
            workspace_.activePageId = first.id;
            workspace_.pages.append(std::move(first));
            project.positionMs = pts / 1000;
            workspace_.video = std::move(project);
        } else {
            retirePlayer(std::exchange(videoPlayer_, nullptr), this);
            if (relocate) {
                workspace_.video->source = project.source;
                workspace_.video->capture["fileName"] = QFileInfo(project.source).fileName().left(1024);
                for (auto &page : workspace_.pages) page.name = QFileInfo(project.source).fileName();
                markWorkspaceDirty();
            }
            for (const auto &page : std::as_const(workspace_.pages))
                if (page.id == workspace_.activePageId) player->reviewAt(page.timestampUs);
        }
        if (player->durationMs() > 0) workspace_.video->durationMs = player->durationMs();
        attachVideoPlayer(player);
        pushWorkspaceState();
        detectNextPage();
        navigateToView("workspace");
        if (!keepPages) emit videoOpened();
    });
    player->open(source, position);
}

void B2Window::attachVideoPlayer(VideoPlayback *player) {
    videoPlayer_ = player;
    ++videoEpoch_;
    connect(player, &VideoPlayback::playingFrame, this, [this, player](const QVideoFrame &frame) {
        if (videoPreviewBusy_ || !jsReady_ || !isVisible()) return;
        videoPreviewBusy_ = true;
        const auto epoch = videoEpoch_;
        auto *watcher = new QFutureWatcher<QByteArray>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, player, watcher, epoch, pts = frame.startTime()] {
            videoPreviewBusy_ = false;
            watcher->deleteLater();
            if (epoch != videoEpoch_ || player != videoPlayer_ || !player->playing()) return;
            const auto jpeg = watcher->result();
            if (jpeg.isEmpty()) return;
            pushEvent("video.preview", {{"generation", workspaceGeneration_},
                {"positionMs", pts >= 0 ? pts / 1000 : player->positionMs()},
                {"url", server_.registerVideoPreview(jpeg)}});
        });
        watcher->setFuture(QtConcurrent::run(previewJpeg, frame));
    });
    connect(player, &VideoPlayback::metadataChanged, this, [this](qint64 duration) {
        if (duration > 0) workspace_.video->durationMs = duration;
        pushTransportState();
    });
    connect(player, &VideoPlayback::framePaused, this, [this, player] {
        ++videoEpoch_;
        player->captureCurrentFrame();
        pushTransportState();
    });
    connect(player, &VideoPlayback::frameCaptured, this, &B2Window::displayVideoFrame);
    connect(player, &VideoPlayback::frameCaptureFailed, this, &B2Window::videoError);
    connect(player, &VideoPlayback::failed, this, [this](const QString &message) {
        ++videoEpoch_;
        retirePlayer(std::exchange(videoPlayer_, nullptr), this);
        videoError(message);
    });
}

void B2Window::displayVideoFrame(const QImage &image, qint64 pts) {
    if (!workspace_.video || pts < 0) return;
    auto &pages = workspace_.pages;
    auto &video = *workspace_.video;
    const auto previous = std::exchange(transientFrame_, {});
    const auto existing = std::find_if(pages.cbegin(), pages.cend(),
        [pts](const B2Page &page) { return page.timestampUs == pts; });
    QString selected;
    if (existing != pages.cend()) {
        selected = existing->id;
    } else {
        qint64 pixels = qint64(image.width()) * image.height();
        int frames = 1;
        for (const auto &page : std::as_const(pages)) {
            if (page.id == previous) continue;
            ++frames;
            if (image.size() != page.document.image.size()) return videoError(tr("视频画面必须保持原始尺寸。"));
            pixels += qint64(page.document.image.width()) * page.document.image.height();
        }
        if (pixels > MaxVideoProjectPixels || frames > MaxVideoFrames)
            return videoError(tr("标注帧总像素或数量超过限制，请先保存项目。"));
        try {
            auto doc = fromImage(image.convertToFormat(QImage::Format_RGB32), "video", videoTimeLabel(pts / 1000), true);
            if (!video.capture.isEmpty()) {
                doc.capture = video.capture;
                doc.capture["capturedAt"] = doc.createdAt;
            }
            auto page = videoPage(std::move(doc), pts, video.source);
            selected = page.id;
            page.mediaUrl = server_.registerImage(page.id, page.document.image, page.document.png);
            const auto pos = std::lower_bound(pages.cbegin(), pages.cend(), pts,
                [](const B2Page &a, qint64 time) { return a.timestampUs < time; });
            pages.insert(pos - pages.cbegin(), std::move(page));
        } catch (const std::exception &e) {
            return videoError(QString::fromUtf8(e.what()));
        }
    }
    // Only the client knows whether a frame has edits that have not been
    // exported yet. Never evict a frame without that explicit acknowledgement.
    if (!previous.isEmpty() && previous != selected) {
        pages.removeIf([&](const B2Page &page) { return page.id == previous; });
        server_.removeImage(previous);
    }
    workspace_.activePageId = selected;
    video.positionMs = pts / 1000;
    workspaceSnapshot_ = {};
    pushWorkspaceState();
    detectNextPage();
}

void B2Window::handleVideoTransport(const QJsonValue &id, const QJsonObject &params) {
    requireCurrentSnapshot(params);
    if (!workspace_.video || params.value("generation").toInt(-1) != workspaceGeneration_ ||
        params.value("pageId").toString() != workspace_.activePageId || savingProject_ || checkingReplacement_)
        return sendRpcResult(id, false, {}, tr("工作台已切换，请重新保存。"));
    const auto action = params.value("action").toString();
    if (action == "relocate") {
        const auto path = QFileDialog::getOpenFileName(this, tr("重新指定视频"), {},
            tr("视频 (*.mp4 *.mov *.mkv *.webm *.avi *.m4v *.wmv *.mpg *.mpeg *.ogv *.ts *.mts *.m2ts)"));
        if (!path.isEmpty() && params.value("generation").toInt(-1) == workspaceGeneration_ && workspace_.video) {
            VideoProject replacement = *workspace_.video;
            replacement.source = path;
            startVideo(std::move(replacement), true);
        }
        return sendRpcResult(id, true);
    }
    if (!videoPlayer_) return sendRpcResult(id, false, {}, tr("请重新指定视频。"));
    if (action == "play" || action == "seek") {
        transientFrame_ = params.value("discardPreview").toBool() ? workspace_.activePageId : QString{};
        ++videoEpoch_;
        if (action == "play") {
            if (!videoPlayer_->playing()) videoPlayer_->toggle();
        } else {
            const auto position = params.value("positionMs").toInteger(-1);
            if (position < 0) return sendRpcResult(id, false, {}, tr("视频时长或播放位置不正确"));
            // Don't publish a spurious pause frame from the old playhead.
            if (videoPlayer_->playing()) {
                const QSignalBlocker block(videoPlayer_);
                videoPlayer_->pause();
            }
            videoPlayer_->seek(position);
        }
    } else if (action == "pause") {
        if (videoPlayer_->playing()) videoPlayer_->pause();
    } else return sendRpcResult(id, false, {}, QStringLiteral("Unknown video action"));
    pushTransportState();
    sendRpcResult(id, true);
}
} // namespace h2d
