#include "feedbackclipboard.h"
#include "agentprotocol.h"
#include "model.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>

namespace h2d {
namespace {
constexpr auto markerName = ".edithere-feedback-bundle";

QString feedbackClipboardName(const FeedbackBundle &bundle) {
    const auto feedback = QJsonDocument::fromJson(bundle.json).object();
    auto firstComment = [](const QJsonObject &imageFeedback) {
        for (const auto &object : imageFeedback["objects"].toArray())
            for (const auto &annotation : object.toObject()["annotations"].toArray()) {
                const auto text = annotation.toObject()["text"].toString().simplified();
                if (!text.isEmpty()) return text;
            }
        return QString{};
    };
    QString stem = firstComment(feedback);
    if (stem.isEmpty())
        for (const auto &frame : feedback["frames"].toArray()) {
            stem = firstComment(frame.toObject()["feedback"].toObject());
            if (!stem.isEmpty()) break;
        }
    stem.replace(QRegularExpression("[\\\\/:*?\"<>|\\x{0000}-\\x{001f}\\x{007f}]"), "_");
    stem = stem.left(80);
    if (!stem.isEmpty() && stem.back().isHighSurrogate()) stem.chop(1);
    while (stem.startsWith('.') || stem.startsWith(' ')) stem.remove(0, 1);
    while (stem.endsWith('.') || stem.endsWith(' ')) stem.chop(1);
    if (stem.isEmpty()) stem = "feedback";
    if (!safeFeedbackImageName(stem + ".png")) stem.prepend('_');
    return stem + ".json";
}

QString fingerprint(const QByteArray &bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool matchesCacheEntry(const QFileInfo &entry, const QJsonObject &files) {
    const auto expected = files.value(entry.fileName()).toString();
    if (expected.isEmpty()) return false;
    QFile file(entry.absoluteFilePath());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) && file.error() == QFile::NoError &&
           QString::fromLatin1(hash.result().toHex()) == expected;
}

// A configured cache may be a user's normal documents folder. Never infer
// ownership from an edithere-* prefix or from an image extension alone.
void expireClipboardBundles(const QDir &parent) {
    const auto cutoff = QDateTime::currentDateTime().addDays(-7);
    for (const auto &folder : parent.entryInfoList({"edithere-*"}, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (folder.isJunction()) continue;
        const QDir directory(folder.absoluteFilePath());
        const QFileInfo marker(directory.filePath(markerName));
        if (!marker.isFile() || marker.isSymLink() || marker.lastModified() >= cutoff || marker.size() > 128 * 1024) continue;
        QFile file(marker.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) continue;
        const auto manifest = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        if (manifest["version"].toInt() != 3) continue;
        const auto files = manifest["files"].toObject();
        const auto entries = directory.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        if (files.isEmpty() || files.size() + 1 != entries.size()) continue;
        bool owned = true;
        for (const auto &entry : entries) {
            if (!entry.isFile() || entry.isSymLink() || entry.lastModified() >= cutoff ||
                (entry.fileName() != markerName && !matchesCacheEntry(entry, files))) {
                owned = false;
                break;
            }
        }
        if (!owned) continue;
        for (const auto &entry : entries)
            if (entry.fileName() != markerName && !QFile::remove(entry.absoluteFilePath())) {
                owned = false;
                break;
            }
        if (owned && QFile::remove(marker.absoluteFilePath())) parent.rmdir(folder.fileName());
    }
}
} // namespace

QList<QUrl> writeClipboardFeedback(const FeedbackBundle &bundle, const QString &configuredDir, ClipboardNaming naming) {
    const QDir parent(configuredDir.isEmpty()
        ? QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath("feedback")
        : configuredDir);
    const bool fixed = naming == ClipboardNaming::Fixed;
    const QString jsonName = fixed ? QStringLiteral("feedback.json") : feedbackClipboardName(bundle);
    const QString name = (fixed ? QStringLiteral("edithere-b2-") : QStringLiteral("edithere-")) +
                         QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + "-" + uniqueId();
    if (!parent.mkpath(".") || !parent.mkdir(name))
        throw std::runtime_error("Unable to create feedback clipboard folder.");
    const QDir directory(parent.absoluteFilePath(name));
    const QString marker = directory.filePath(markerName);
    const QString path = directory.filePath(jsonName);
    QList<QUrl> urls{QUrl::fromLocalFile(path)};
    QJsonObject files{{jsonName, fingerprint(bundle.json)}};
    for (auto it = bundle.files.cbegin(); it != bundle.files.cend(); ++it) {
        urls.append(QUrl::fromLocalFile(directory.filePath(it.key())));
        files.insert(it.key(), fingerprint(it.value()));
    }
    try {
        saveBytes(marker, QJsonDocument(QJsonObject{{"version", 3}, {"files", files}}).toJson(QJsonDocument::Compact));
        writeNewFeedbackBundle(path, bundle);
    } catch (...) {
        QFile::remove(marker);
        parent.rmdir(name);
        throw;
    }
    expireClipboardBundles(parent);
    return urls;
}
} // namespace h2d
