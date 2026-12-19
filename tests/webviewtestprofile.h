#pragma once
#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

namespace h2d {
// Declare this before the window so its controller is released first, even
// when a Qt Test assertion returns early. Each test owns just one profile.
class WebViewTestProfile {
  public:
    QTemporaryDir fixture;

    bool activate() {
        active_ = fixture.isValid() && qputenv(setting, fixture.filePath("profile").toLocal8Bit());
        return active_;
    }

    ~WebViewTestProfile() {
        if (!active_) return;
        if (previous_.isNull()) qunsetenv(setting);
        else qputenv(setting, previous_);

        // Close() returns before the browser finishes flushing preferences.
        // Windows denies the directory rename while the profile is locked.
        // Retire it before deletion and check for late writes to the old name.
        QDir root(fixture.path());
        QElapsedTimer quiet;
        const bool cleared = QTest::qWaitFor([&] {
            if (root.exists("profile")) {
                quiet.invalidate();
                if (!root.rename("profile", "retired")) return false;
            }
            if (!QDir(root.filePath("retired")).removeRecursively()) return false;
            if (!quiet.isValid()) quiet.start();
            return quiet.hasExpired(100);
        }, 5000);
        QVERIFY2(cleared, qPrintable("WebView2 did not release its test profile: " + root.path()));
    }

  private:
    static constexpr auto setting = "WEBVIEW2_USER_DATA_FOLDER";
    const QByteArray previous_ = qgetenv(setting);
    bool active_ = false;
};
} // namespace h2d
