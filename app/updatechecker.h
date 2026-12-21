#pragma once
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QDeadlineTimer>
#include <QJsonObject>
#include <QLocale>
#include <functional>
#include <memory>
#include <optional>
namespace h2d {
class UpdateCheckerTestAccess;
class UpdateChecker final : public QObject {
    Q_OBJECT
  public:
    enum Status { Current, Available, NewerLocal, Failed };
    enum Source { GitHub, Gitee, AtomGit };
    struct Asset {
        QString name;
        QUrl url;
        qint64 size = 0;
    };
    struct Result {
        Status status;
        QString message;
        QUrl url;
        QString tagName;
        Asset installer;
        Asset installerHash;
        Asset portable;
        Asset portableHash;
        bool portableInstallerSupported = false;
        Asset installerSignature;
        bool rateLimited = false;
    };
    explicit UpdateChecker(QObject *parent = nullptr);
    ~UpdateChecker() override;
    static QUrl releasesUrl(Source source = GitHub);
    static Result parseRelease(const QByteArray &bytes, const QString &currentVersion,
                               Source source = GitHub);
    static Result parseReleases(const QByteArray &bytes, const QString &currentVersion,
                                Source source = Gitee);
    static Result selectRelease(const Result &github, const Result &gitee);
    static Result selectRelease(const QVector<Result> &releases, Source preferred);
    static Source preferredSource(const QString &preference,
                                  QLocale::Territory territory = QLocale::system().territory());
    static QString sourceName(Source source);
    void setSourcePreference(const QString &preference);
    void cancelCheck();
    // Resolves the temporary path a package is downloaded to and drops whatever
    // is already there. The writer appends, so a leftover file from a previous
    // attempt would be concatenated with the new package and fail the SHA256
    // check with "安装包已损坏或不完整".
    static QString prepareDownloadTarget(const QString &directory, const QString &packageName);
    static bool verifyPackage(const QString &filePath, const QString &expectedHash, QString *error);
    static bool installedCopy();
    static bool canAutoInstall(const Result &result, bool installed, bool windows);
    void setInstallConfirmation(std::function<bool()> confirmation) { confirmInstall_ = std::move(confirmation); }
    // Called after READY. This check must not open dialogs or pump the event loop.
    void setExitConfirmation(std::function<bool()> confirmation) { confirmExit_ = std::move(confirmation); }
    void check();
    void checkOtherSourcesOnce();
    bool busy() const {
        return busy_;
    }
    bool downloading() const {
        return installing_;
    }
    const Result & lastResult() const {
        return lastResult_;
    }
    void downloadAndInstall(const Asset &package, const Asset &hashAsset, bool isInstaller,
                            const QString &expectedVersion, const Asset &signatureAsset);
    void downloadAndInstall(const Asset &package, const Asset &hashAsset, bool isInstaller,
                            const QString &expectedVersion = {});
    void cancelDownload();
    static QString installationResultPath();
    static bool installationInProgress(const QString &target, const QString &installerDataRoot = {});
    static QString installationResultMessage(const QJsonObject &receipt, const QString &target,
                                             const QString &currentVersion);
  signals:
    void finished(h2d::UpdateChecker::Status status, QString message, QUrl url);
    void downloadProgress(qint64 received, qint64 total);
    void installStarted();
    void installFailed(QString message);
    void installerPreparing();

  private:
    friend class UpdateCheckerTestAccess;
    void startCheck(bool skipLimitedSource);
    void requestSource(Source source);
    Result checkError(Source source, int status, QNetworkReply::NetworkError error,
                      const QByteArray &retryAfter, const QByteArray &remaining);
    Result limitedSource(Source source) const;
    void collectSource(Source source, Result result);
    void completeCheck();
    void finish(Result result);
    void verifyAndInstall(const QString &filePath, const QString &expectedHash, bool isInstaller);
    bool startVerifiedInstaller(const QString &filePath, const QString &expectedHash, bool isInstaller,
                                QString *error);
    void failInstall(const QString &message);
    void downloadPackage(const Asset &package, const Asset &hashAsset, const Asset &signatureAsset);
    void downloadMetadata(const Asset &asset, int limit, std::function<void(QByteArray)> completed);
    bool scheduleDownloadRetry(const QNetworkReply &reply, std::function<void()> retry);
    QNetworkReply *getDownloadReply(const QNetworkRequest &request);
    bool prepareHandoff(const QString &filePath, const QString &expectedHash, QString *error);
    bool writeHandoffAction(const QString &action);
    void pollHandoff();
    void cancelHandoff();
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    QPointer<QNetworkReply> giteeReply_;
    QPointer<QNetworkReply> atomgitReply_;
    QPointer<QNetworkReply> downloadReply_;
    QPointer<QNetworkReply> hashReply_;
    QTimer timeout_;
    QTimer handoffTimer_;
    QElapsedTimer handoffDeadline_;
    int handoffTimeoutMs_ = 120000;
    bool awaitingHandoff_ = false;
    QString expectedInstallVersion_, handoffToken_, handoffTarget_, handoffId_;
    QByteArray output_;
    QByteArray giteeOutput_;
    QByteArray atomgitOutput_;
    std::optional<Result> githubResult_, giteeResult_;
    std::optional<Result> atomgitResult_;
    QDeadlineTimer rateLimit_[3];
    int limitedStatus_[3]{};
    int giteePage_ = 1;
    int atomgitPage_ = 1;
    QString sourcePreference_ = "auto";
    Source preferredSource_ = GitHub;
    QVector<Source> requestedSources_{GitHub, Gitee};
    QString downloadPath_;
    QString downloadFileName_;
    int downloadRetries_ = 0;
    QByteArray signatureMetadata_;
#ifdef EDITHERE_UPDATE_TEST_TRUST
    // Only the separate test executable has a synthetic network transport.
    std::function<QNetworkReply *(const QNetworkRequest &)> testGet_;
#endif
    bool busy_ = false;
    bool isInstallerUpdate_ = false;
    bool installing_ = false;
    std::shared_ptr<QTemporaryDir> downloadDirectory_;
    std::unique_ptr<QSaveFile> downloadFile_;
    std::function<bool()> confirmInstall_;
    std::function<bool()> confirmExit_;
    std::function<bool(QProcess &)> launchInstaller_;
    Result lastResult_;
};
} // namespace h2d
Q_DECLARE_METATYPE(h2d::UpdateChecker::Status)
