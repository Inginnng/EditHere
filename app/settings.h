#pragma once
#include "capturesession.h"
#include "feedbackexport.h"
#include "aiconfig.h"
#include <QKeySequence>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>
class QKeyEvent;
namespace h2d {
enum class ThemeMode { System, Light, Dark };
// Interface language. "System" follows the operating system and falls back to
// English on systems that speak neither Chinese script; the built-in source
// language is Simplified Chinese, so zh_CN needs no translation file.
// New choices are appended: OcrLanguageMode is cast to this enum and relies on
// the first three values keeping their order.
enum class LanguageMode { System, SimplifiedChinese, English, TraditionalChinese };
// Language the screen reader uses. Kept apart from the interface language,
// because reading a Chinese page on an English interface is a normal thing to do.
enum class OcrLanguageMode { System, SimplifiedChinese, English };
struct AppSettings {
    ThemeMode theme = ThemeMode::System;
    LanguageMode language = LanguageMode::System;
    OcrLanguageMode ocrLanguage = OcrLanguageMode::System;
    QMap<QString, QKeySequence> shortcuts;
    QStringList toolbarActions = {"saveProject", "saveImage", "exportJson", "generateInstructions", "copyJsonText", "copyJson", "copyImage"};
    bool captureOnStartup = true;
    QString traySingleClick = "capture";
    QString trayDoubleClick = "annotate";
    bool launchAtLogin = false;
    bool fitImageOnOpen = true;
    bool embedOriginal = true; // Legacy preference, retained for settings compatibility.
    ImageExportMode imageExportMode = ImageExportMode::File;
    bool copyJsonTextWithImage = false;
    QString workspaceExportAction = "annotated";
    bool includeFeedbackPreview = false;
    bool includeWindowTitle = true;
    bool includeRecognizedText = true;
    bool regionOcrEnabled = true;
    // Whether closing the annotation window asks about unsaved changes. Turning it off
    // is what the "don't ask again" box on that question does: from then on closing
    // throws the changes away instead of stopping to ask. It is a preference rather
    // than a one-off so that it can be turned back on in the settings.
    bool confirmBeforeDiscard = true;
    bool checkUpdatesOnStartup = true;
    bool autoSyncSkills = false;
    bool showInstalledSkillsOnly = false;
    QString updateSource = "auto";
    bool aiAnalysisEnabled = false;
    QString aiProviderId = "openai";
    QMap<QString, AiConnectionSettings> aiProviders;
    // Hand-edited system prompt for AI analysis. Empty means the built-in prompt.
    QString aiSystemPrompt;
    QString feedbackDir; // Empty = default CacheLocation/feedback.
    int defaultTool = 0; // Canvas::Smart, Point, Rectangle, Adjust.
    // The corner radius, border and shadow every capture starts from. Set from the
    // capture window's style panel, and only when the user asks for it to be kept.
    CaptureStyle captureStyle;
    Qt::Orientation scrollAxis = Qt::Vertical;
    bool scrollAutoCrop = false;
    bool scrollUltraLong = false;
    bool operator==(const AppSettings &) const = default;
};
struct ShortcutDefinition {
    QString id, label;
    bool global = false;
    QKeySequence defaultKey;
    QString scope = "workspace";
};
struct ToolbarActionDefinition {
    QString id, label;
};
QVector<ShortcutDefinition> shortcutDefinitions();
bool matchesShortcut(const QKeyEvent &event, const QKeySequence &sequence);
QString shortcutCaption(const QString &label, const QKeySequence &sequence);
QVector<ToolbarActionDefinition> toolbarActionDefinitions();
QVector<ToolbarActionDefinition> trayActionDefinitions();
AppSettings defaultSettings();
// Either the request or the user can independently opt out of sensitive fields.
FeedbackExportOptions applyExportPreferences(FeedbackExportOptions options, const AppSettings &settings);
bool recognizedTextExportEnabled(const QString &filePath = {});
bool windowTitleExportEnabled(const QString &filePath = {});
AppSettings loadSettings(const QString &filePath = {});
bool saveSettings(const AppSettings &settings, QString *error = nullptr, const QString &filePath = {});
bool hasSeenGuide(const QString &filePath = {});
bool markGuideSeen(QString *error = nullptr, const QString &filePath = {});
QString validateSettings(const AppSettings &settings);
} // namespace h2d
