#include "projectfiles.h"
#include "feedbackpaths.h"
#include <stdexcept>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace h2d {
namespace {
// Free functions have no tr(); the enclosing "h2d" context groups them so the
// translation file stays easy to review.
inline QString tr(const char *text) {
    return QCoreApplication::translate("h2d", text);
}
} // namespace
void requireUnreservedSavePath(const QString &dest, const QString &output, const FeedbackExportOptions &options,
                               const QStringList &pageIds, const QStringList &frameIds) {
    if (output.isEmpty()) return;
    const auto normalized = [](const QString &path) {
        const QFileInfo info(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
        const auto file = info.canonicalFilePath();
        if (!file.isEmpty()) return file;
        const auto parent = QFileInfo(info.absolutePath()).canonicalFilePath();
        return parent.isEmpty() ? info.absoluteFilePath() : QDir(parent).filePath(info.fileName());
    };
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    const QFileInfo target(normalized(dest));
    const QFileInfo reserved(normalized(output));
    if (target.absolutePath().compare(reserved.absolutePath(), sensitivity) != 0) return;
    const auto check = [&](const QString &filename) {
        if (target.fileName().compare(filename, sensitivity) == 0)
            throw std::runtime_error(tr("这个路径用于保存 AI 反馈，请另选文件。").toStdString());
    };
    check(reserved.fileName());
    const auto checkImages = [&](const FeedbackExportOptions &item) {
        if (item.mode == ImageExportMode::File) check(item.imageFile);
        if (item.preview) check(item.previewFile.isEmpty()
            ? QFileInfo(item.imageFile).completeBaseName() + ".annotated.png" : item.previewFile);
    };
    if (pageIds.isEmpty() && frameIds.isEmpty()) checkImages(options);
    for (int i = 0; i < pageIds.size(); ++i) checkImages(imageSetPageOptions(options, i + 1, pageIds.at(i)));
    for (const auto &id : frameIds) checkImages(videoFrameOptions(options, id));
}

bool registerProjectFileAssociation(QString *error) {
    if (error)
        error->clear();
#ifdef Q_OS_WIN
    const QString executable = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    if (!QFileInfo(executable).isFile()) {
        if (error)
            *error = tr("找不到当前 EditHere 程序");
        return false;
    }
    const QString classes = QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\");
    const QString progId = QStringLiteral("EditHere.Project");
    QSettings handler(classes + progId, QSettings::NativeFormat);
    handler.setValue(QStringLiteral("."), QStringLiteral("EditHere 项目"));
    handler.setValue(QStringLiteral("DefaultIcon/."), QStringLiteral("\"%1\",0").arg(executable));
    handler.setValue(QStringLiteral("shell/open/command/."),
                     QStringLiteral("\"%1\" \"%2\"").arg(executable, QStringLiteral("%1")));
    handler.sync();
    if (handler.status() != QSettings::NoError) {
        if (error)
            *error = tr("无法为当前用户注册项目打开方式");
        return false;
    }
    QSettings extension(classes + QStringLiteral(".edithere"), QSettings::NativeFormat);
    QSettings merged(QStringLiteral("HKEY_CLASSES_ROOT\\.edithere"), QSettings::NativeFormat);
    const QString existingDefault = merged.value(QStringLiteral(".")).toString();
    extension.setValue(QStringLiteral("OpenWithProgids/") + progId, QString{});
    if (existingDefault.isEmpty())
        extension.setValue(QStringLiteral("."), progId);
    extension.sync();
    if (extension.status() != QSettings::NoError) {
        if (error)
            *error = tr("项目已保存，但无法注册文件打开方式");
        return false;
    }
    // Notify Explorer without adding a new link dependency to the portable build.
    if (const HMODULE shell = LoadLibraryW(L"shell32.dll")) {
        using Notify = void(WINAPI *)(LONG, UINT, LPCVOID, LPCVOID);
        if (const auto notify = reinterpret_cast<Notify>(GetProcAddress(shell, "SHChangeNotify")))
            notify(0x08000000L /* SHCNE_ASSOCCHANGED */, 0, nullptr, nullptr);
        FreeLibrary(shell);
    }
#endif
    return true;
}
} // namespace h2d
