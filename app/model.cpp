#include "model.h"
#include "fonts.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QImageReader>
#include <QDebug>
#include <QMimeData>
#include <QPixmap>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <functional>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace h2d {
namespace {
// Free functions have no tr(); the enclosing "h2d" context groups them so the
// translation file stays easy to review.
inline QString tr(const char *text) {
    return QCoreApplication::translate("h2d", text);
}
QJsonObject embeddedImageForFeedback(const EmbeddedImage &layer, QSize canvas);
void validateEmbeddedObject(const QJsonValue &value, QSize canvas);
void validateEmbeddedFeedback(const QJsonValue &value, QSize canvas);
} // namespace
static void fail(const QString &text) {
    throw std::runtime_error(text.toStdString());
}
static QByteArray embeddedFeedbackBytes(const QString &dataUrl, const QString &mime);
static QImage decodeFeedbackBytes(const QByteArray &bytes, const QString &expectedMime = {}, QSize expectedSize = {});
QString uniqueId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
}
QString timestamp() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}
bool Note::operator==(const Note &other) const {
    // Import/export grouping is session metadata, not persisted note content.
    return std::tie(id, isPoint, isGlobal, movementSource, embeddedImageId, parent, point, rect,
                    comment, target, recognizedText, createdAt, updatedAt) ==
           std::tie(other.id, other.isPoint, other.isGlobal, other.movementSource, other.embeddedImageId,
                    other.parent, other.point, other.rect, other.comment,
                    other.target, other.recognizedText, other.createdAt, other.updatedAt);
}
QJsonObject rectJson(const QRect &r) {
    return {{"x1", r.x()}, {"y1", r.y()}, {"x2", r.x() + r.width()}, {"y2", r.y() + r.height()}};
}
static int integer(const QJsonValue &v) {
    if (!v.isDouble() || !std::isfinite(v.toDouble()) || std::floor(v.toDouble()) != v.toDouble() ||
        std::abs(v.toDouble()) > 10000000)
        fail(tr("坐标格式不正确"));
    return v.toInt();
}
QRect jsonRect(const QJsonObject &o) {
    if (o.size() != 4 || !o.contains("x1") || !o.contains("y1") || !o.contains("x2") || !o.contains("y2"))
        fail(tr("矩形字段不正确"));
    const int x = integer(o["x1"]), y = integer(o["y1"]), r = integer(o["x2"]), b = integer(o["y2"]);
    if (r <= x || b <= y)
        fail(tr("矩形尺寸必须为正数"));
    return {x, y, r - x, b - y};
}
bool containsPixel(const QRect &r, QPoint p) {
    return p.x() >= r.x() && p.y() >= r.y() && p.x() < r.x() + r.width() && p.y() < r.y() + r.height();
}
QRect dragRect(QPoint a, QPoint b, QSize s) {
    int x1 = std::clamp(std::min(a.x(), b.x()), 0, s.width()),
        y1 = std::clamp(std::min(a.y(), b.y()), 0, s.height());
    int x2 = std::clamp(std::max(a.x(), b.x()), 0, s.width()),
        y2 = std::clamp(std::max(a.y(), b.y()), 0, s.height());
    return {x1, y1, x2 - x1, y2 - y1};
}
QRect moveRect(QRect r, QPoint d, QSize s, int h) {
    if (h < 0)
        return r.translated(std::clamp(d.x(), -r.x(), s.width() - r.x() - r.width()),
                            std::clamp(d.y(), -r.y(), s.height() - r.y() - r.height()));
    int x = r.x(), y = r.y(), xx = x + r.width(), yy = y + r.height();
    if (h == 0 || h == 6 || h == 7)
        x = std::clamp(x + d.x(), 0, xx - 1);
    if (h == 0 || h == 1 || h == 2)
        y = std::clamp(y + d.y(), 0, yy - 1);
    if (h == 2 || h == 3 || h == 4)
        xx = std::clamp(xx + d.x(), x + 1, s.width());
    if (h == 4 || h == 5 || h == 6)
        yy = std::clamp(yy + d.y(), y + 1, s.height());
    return {x, y, xx - x, yy - y};
}
QJsonObject manualTarget() {
    return {{"source", "manual"},
            // Not translated: "手动标注" is a stable target label written into the
            // feedback JSON and asserted by tests/fixtures/desktop-review.json. It is
            // marked for display-time translation through localizedLabel().
            {"label", QT_TRANSLATE_NOOP("EditHere", "手动标注")},
            {"controlType", QJsonValue::Null},
            {"automationId", QJsonValue::Null},
            {"method", "user-selection"},
            {"originalScreenBounds", QJsonValue::Null},
            {"clipped", false}};
}
QByteArray encodePng(const QImage &image) {
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG"))
        fail(tr("无法编码图片"));
    return png;
}
QByteArray encodeOpaquePng(const QImage &image) {
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    // Dropping the alpha channel and using a lighter deflate level halves the
    // time for a Full HD frame; the file stays a lossless PNG of the same pixels.
    if (!image.convertToFormat(QImage::Format_RGB32).save(&buffer, "PNG", 50))
        fail(tr("无法编码图片"));
    return png;
}
namespace {
QString imageReadMessage(ImageReadError::Kind kind) {
    switch (kind) {
    case ImageReadError::UnsupportedFormat: return tr("不支持或无法识别的图片格式");
    case ImageReadError::Unreadable: return tr("图片损坏或无法读取");
    case ImageReadError::DimensionsExceeded: return tr("图片尺寸超出限制（最多 3200 万像素，单边最多 32767 像素）");
    case ImageReadError::FileTooLarge: return tr("图片文件不能超过 48 MB");
    }
    Q_UNREACHABLE();
}

void checkImageSize(const QSize &size) {
    if (size.width() <= 0 || size.height() <= 0)
        throw ImageReadError(ImageReadError::Unreadable);
    if (size.width() > 32767 || size.height() > 32767 || qint64(size.width()) * size.height() > MaxPixels)
        throw ImageReadError(ImageReadError::DimensionsExceeded);
}

void checkImage(const QImage &image) {
    if (image.isNull()) throw ImageReadError(ImageReadError::Unreadable);
    checkImageSize(image.size());
}
} // namespace

ImageReadError::ImageReadError(Kind kind)
    : std::runtime_error(imageReadMessage(kind).toUtf8().constData()), kind_(kind) {}

QString ImageReadError::code() const {
    switch (kind_) {
    case UnsupportedFormat: return QStringLiteral("image_unsupported_format");
    case Unreadable: return QStringLiteral("image_unreadable");
    case DimensionsExceeded: return QStringLiteral("image_dimensions_exceeded");
    case FileTooLarge: return QStringLiteral("image_file_too_large");
    }
    Q_UNREACHABLE();
}

static Document documentForImage(const QImage &image, const QString &source, const QString &title) {
    checkImage(image);
    Document doc;
    doc.image = image.convertToFormat(QImage::Format_ARGB32);
    doc.image.setDevicePixelRatio(1);
    doc.source = source;
    doc.title = title;
    doc.capture = {{"source", source}, {"capturedAt", doc.createdAt}};
    if (source == "file" && !title.isEmpty() && !title.contains('/') && !title.contains('\\')) doc.capture.insert("fileName", title.left(1024));
    doc.imageFile = "capture-" + doc.id.left(8) + ".png";
    return doc;
}
Document fromImage(const QImage &image, const QString &source, const QString &title, bool opaque) {
    auto doc = documentForImage(image, source, title);
    doc.png = opaque ? encodeOpaquePng(doc.image) : encodePng(doc.image);
    return doc;
}
void validateRecognizedText(const QJsonObject &value, bool allowCleared) {
    if (allowCleared && value.size() == 2 && value["text"].isString() &&
        value["text"].toString().isEmpty() && value["edited"] == true) return;
    const QStringList fields{"text", "engine", "language", "confidence", "edited"};
    for (auto it = value.begin(); it != value.end(); ++it)
        if (!fields.contains(it.key())) fail(tr("识别文字字段不正确"));
    const auto text = value["text"].toString();
    if (!value["text"].isString() || text.size() > 500 ||
        text.trimmed().isEmpty() ||
        !value["engine"].isString() || value["engine"].toString().trimmed().isEmpty() ||
        value["engine"].toString().size() > 64)
        fail(tr("识别文字格式不正确"));
    if (value.contains("language") && (!value["language"].isString() || value["language"].toString().size() > 100))
        fail(tr("识别语言格式不正确"));
    if (value.contains("confidence") && (!value["confidence"].isDouble() || !std::isfinite(value["confidence"].toDouble()) ||
                                         value["confidence"].toDouble() < 0 || value["confidence"].toDouble() > 1))
        fail(tr("识别置信度不正确"));
    if (value.contains("edited") && !value["edited"].isBool()) fail(tr("识别编辑标记不正确"));
}
void validatePageContext(const QString &page) {
    if (page.size() > 500 || page.trimmed().isEmpty() || page.contains(QChar::Null)) fail(tr("页面描述必须为 1 至 500 字的非空文字"));
}
void validateCaptureContext(const QJsonObject &capture) {
    const QStringList fields{"source", "capturedAt", "fileName", "windowTitle", "appName", "page", "pageSource"};
    for (auto it = capture.constBegin(); it != capture.constEnd(); ++it) if (!fields.contains(it.key())) fail(tr("采集上下文字段不正确"));
    if (!capture["source"].isString() || !QStringList{"screen", "file", "clipboard", "demo", "scroll", "history", "pin", "drop", "video"}.contains(capture["source"].toString()))
        fail(tr("采集来源不正确"));
    const auto at = capture["capturedAt"].toString();
    static const QRegularExpression timezone("(?:Z|[+-]\\d{2}:\\d{2})$");
    if (!capture["capturedAt"].isString() || !QDateTime::fromString(at, Qt::ISODateWithMs).isValid() || !timezone.match(at).hasMatch())
        fail(tr("采集日期必须是带时区的 ISO 8601 日期"));
    for (const auto &field : {"windowTitle", "appName"})
        if (capture.contains(field) && (!capture[field].isString() || capture[field].toString().size() > 1000 || capture[field].toString().contains(QChar::Null)))
            fail(tr("窗口标题或应用名称不正确"));
    if (capture.contains("fileName")) {
        const auto filename = capture["fileName"].toString();
        if (!capture["fileName"].isString() || filename.isEmpty() || filename == "." || filename == ".." || filename.size() > 1024 || filename.contains('/') || filename.contains('\\') || filename.contains(QChar::Null))
            fail(tr("来源文件名必须是文件名，不能包含路径"));
    }
    if (capture.contains("page") != capture.contains("pageSource")) fail(tr("页面描述必须带有来源标记"));
    if (capture.contains("page")) {
        if (!capture["page"].isString() || capture["pageSource"] != "agent") fail(tr("页面描述或来源标记不正确"));
        validatePageContext(capture["page"].toString());
    }
}
QJsonObject exportCaptureContext(const QJsonObject &capture, bool includeWindowTitle) {
    validateCaptureContext(capture);
    auto value = capture;
    if (!includeWindowTitle) value.remove("windowTitle");
    return value;
}
QJsonObject ValidationIssue::json() const {
    QJsonObject result{{"scope", scope}, {"reason", reason}, {"field", field},
                       {"expected", expected}, {"actual", actual}, {"message", message}};
    if (pageIndex > 0) result["pageIndex"] = pageIndex;
    if (!pageId.isEmpty()) result["pageId"] = pageId;
    if (noteIndex > 0) {
        result["noteIndex"] = noteIndex;
        result["noteNumber"] = noteNumber;
        result["noteId"] = noteId;
        result["noteKind"] = noteKind;
        result["hasMovement"] = hasMovement;
    }
    if (groupNoteIndex > 0) {
        result["groupNoteIndex"] = groupNoteIndex;
        result["groupNoteId"] = groupNoteId;
    }
    return result;
}

DocumentValidationError::DocumentValidationError(const QVector<ValidationIssue> &validationIssues)
    : std::runtime_error(validationIssues.isEmpty() ? "Document validation failed" : validationIssues.first().message.toStdString()),
      issues(validationIssues) {}

static ValidationIssue noteIssue(const Note &note, int index, const QString &reason, const QString &field,
                                 const QString &expected, const QJsonValue &actual, const QString &message) {
    ValidationIssue issue{"page_note", reason, field, expected, actual, message};
    issue.noteIndex = index;
    issue.noteNumber = note.snapshotNumber > 0 ? note.snapshotNumber : index;
    issue.noteId = note.id;
    issue.noteKind = note.isGlobal ? "global" : note.isPoint ? "point" : "region";
    issue.hasMovement = note.movementSource.has_value();
    return issue;
}

QVector<ValidationIssue> collectDocumentValidationIssues(const Document &d) {
    QVector<ValidationIssue> issues;
    QSet<QString> ids;
    for (int i = 0; i < d.notes.size(); ++i) {
        const auto &n = d.notes[i];
        const auto add = [&](const QString &reason, const QString &field, const QString &expected,
                             const QJsonValue &actual, const QString &message) {
            issues.append(noteIssue(n, i + 1, reason, field, expected, actual, message));
        };
        if (n.id.isEmpty())
            add("empty_id", "id", "non_empty", "empty", tr("缺少批注编号。"));
        else if (ids.contains(n.id))
            add("duplicate_id", "id", "unique_id", "duplicate", tr("同一页有重复的批注编号。"));
        ids.insert(n.id);
        if (n.comment.size() > 10000)
            add("text_too_long", "text", "<=10000", int(n.comment.size()), tr("批注文字超过 10000 个 UTF-16 码元。"));
        else if (!n.movementSource && n.embeddedImageId.isEmpty() && n.comment.trimmed().isEmpty())
            add("empty_text", "text", "non_empty", 0, tr("请填写批注文字。"));
        if (n.movementSource) {
            const auto r = *n.movementSource;
            if (n.isGlobal || n.isPoint || !std::isfinite(r.x()) || !std::isfinite(r.y()) ||
                !std::isfinite(r.width()) || !std::isfinite(r.height()) || r.isEmpty() ||
                r.x() < 0 || r.y() < 0 || r.right() > d.image.width() + 1e-7 ||
                r.bottom() > d.image.height() + 1e-7)
                add("invalid_geometry", "rect", "within_canvas", "invalid", tr("关联移动区域无效。"));
        }
        if (n.isGlobal) continue;
        if (n.isPoint) {
            if (!containsPixel(QRect(QPoint(0, 0), d.image.size()), n.point))
                add("invalid_geometry", "point", "within_canvas", "invalid", tr("点标注超出画布。"));
        } else if (n.rect.isEmpty() || n.rect.x() < 0 || n.rect.y() < 0 ||
                   qint64(n.rect.x()) + n.rect.width() > d.image.width() ||
                   qint64(n.rect.y()) + n.rect.height() > d.image.height()) {
            add("invalid_geometry", "rect", "within_canvas", "invalid", tr("框选为空或超出画布。"));
        }
    }
    return issues;
}

static void validateDocumentStructure(const Document &d) {
    if (d.image.isNull() || qint64(d.image.width()) * d.image.height() > MaxPixels ||
        d.image.width() > 32767 || d.image.height() > 32767 || d.notes.size() > MaxNotes)
        fail(tr("图片或批注数量超出限制"));
    if (d.id.isEmpty() || !QDateTime::fromString(d.createdAt, Qt::ISODateWithMs).isValid())
        fail(tr("项目标识或日期不正确"));
    if (!d.capture.isEmpty()) validateCaptureContext(d.capture);
    if (!QStringList{"screen", "file", "clipboard", "demo", "scroll", "history", "pin", "drop", "video"}.contains(d.source))
        fail(tr("图片来源不正确"));
    if (!QRegularExpression("^[^\\\\/:*?\"<>|\\x00-\\x1f]+\\.png$", QRegularExpression::CaseInsensitiveOption)
             .match(d.imageFile)
             .hasMatch())
        fail(tr("原图文件名不正确"));
    if (d.screenBounds && d.screenBounds->isEmpty())
        fail(tr("屏幕范围不正确"));
    if (d.layout)
        validateLayout(*d.layout, d.image.size());
    for (const auto &n : d.notes) {
        if (!n.recognizedText.isEmpty()) {
            if (n.isGlobal) fail(tr("全局批注不能包含识别文字"));
            validateRecognizedText(n.recognizedText, true);
        }
        if (!QStringList{"manual", "vision", "uia", "accessibility"}.contains(
                n.target["source"].toString()) ||
            !n.target["label"].isString() || !n.target["method"].isString() || !n.target["clipped"].isBool())
            fail(tr("批注来源格式不正确"));
        if (n.target.size() != 7 ||
            (!n.target["controlType"].isNull() && !n.target["controlType"].isString()) ||
            (!n.target["automationId"].isNull() && !n.target["automationId"].isString()))
            fail(tr("批注来源字段不正确"));
        if (!n.target["originalScreenBounds"].isNull())
            jsonRect(n.target["originalScreenBounds"].toObject());
        if (!QDateTime::fromString(n.createdAt, Qt::ISODateWithMs).isValid() ||
            !QDateTime::fromString(n.updatedAt, Qt::ISODateWithMs).isValid())
            fail(tr("批注日期不正确"));
    }
}

void validateDocument(const Document &d) {
    auto issues = collectDocumentValidationIssues(d);
    if (!issues.isEmpty()) throw DocumentValidationError(issues);
    try {
        validateDocumentStructure(d);
    } catch (const std::runtime_error &error) {
        throw DocumentValidationError({{"document", "document_invalid", "document", "valid",
                                        "invalid", QString::fromUtf8(error.what())}});
    }
}

namespace {
QJsonObject floatingRectJson(QRectF r) {
    return {{"x1", r.left()}, {"y1", r.top()}, {"x2", r.right()}, {"y2", r.bottom()}};
}
QRectF floatingJsonRect(const QJsonObject &o) {
    if (o.size() != 4)
        fail(tr("移动区域字段不正确"));
    for (const auto &key : {"x1", "y1", "x2", "y2"})
        if (!o[key].isDouble() || !std::isfinite(o[key].toDouble()) ||
            std::abs(o[key].toDouble()) > 10000000)
            fail(tr("移动区域坐标不正确"));
    const QRectF r(QPointF(o["x1"].toDouble(), o["y1"].toDouble()),
                   QPointF(o["x2"].toDouble(), o["y2"].toDouble()));
    if (r.isEmpty())
        fail(tr("移动区域尺寸必须为正数"));
    return r;
}
bool sameMovementRect(QRectF a, QRectF b) {
    return std::abs(a.left() - b.left()) < 1e-7 && std::abs(a.top() - b.top()) < 1e-7 &&
           std::abs(a.right() - b.right()) < 1e-7 && std::abs(a.bottom() - b.bottom()) < 1e-7;
}
int movementIndex(const Note &note, const QJsonArray &changes) {
    if (!note.movementSource || note.isGlobal)
        return -1;
    for (int i = 0; i < changes.size(); ++i) {
        const auto source = floatingJsonRect(changes[i].toObject()["from"].toObject());
        if (sameMovementRect(source.intersected(*note.movementSource), *note.movementSource))
            return i;
    }
    return -1;
}
// Pixel export may split a moved parent around its edited children. Match visual
// trajectories separately, giving a child's own trajectory priority over its parent.
int movementIndex(const Note &note, const QVector<LayoutMovement> &movements) {
    if (!note.movementSource || note.isGlobal)
        return -1;
    int best = -1;
    double smallestArea = std::numeric_limits<double>::max();
    for (int i = 0; i < movements.size(); ++i) {
        const auto source = movements[i].source;
        if (sameMovementRect(source, *note.movementSource))
            return i;
        const double area = source.width() * source.height();
        if (area < smallestArea &&
            sameMovementRect(source.intersected(*note.movementSource), *note.movementSource)) {
            best = i;
            smallestArea = area;
        }
    }
    return best;
}
struct NoteTransform {
    double sx, sy, tx, ty;
    QPointF map(QPointF point) const {
        return {point.x() * sx + tx, point.y() * sy + ty};
    }
    bool matches(const NoteTransform &other) const {
        return std::abs(sx - other.sx) < 1e-8 && std::abs(sy - other.sy) < 1e-8 &&
               std::abs(tx - other.tx) < 1e-8 && std::abs(ty - other.ty) < 1e-8;
    }
};
bool containsLayoutPoint(QRectF rect, QPointF point) {
    return point.x() >= rect.left() && point.y() >= rect.top() && point.x() < rect.right() &&
           point.y() < rect.bottom();
}
QPointF sourcePoint(const LayoutPiece &piece, QPointF point) {
    return {piece.source.x() +
                (point.x() - piece.destination.x()) * piece.source.width() / piece.destination.width(),
            piece.source.y() +
                (point.y() - piece.destination.y()) * piece.source.height() / piece.destination.height()};
}
NoteTransform noteTransform(const LayoutPiece &before, const LayoutPiece &after) {
    const double sx =
        after.destination.width() / after.source.width() * before.source.width() / before.destination.width();
    const double sy = after.destination.height() / after.source.height() * before.source.height() /
                      before.destination.height();
    return {sx, sy,
            after.destination.x() +
                (before.source.x() - after.source.x()) * after.destination.width() / after.source.width() -
                before.destination.x() * sx,
            after.destination.y() +
                (before.source.y() - after.source.y()) * after.destination.height() / after.source.height() -
                before.destination.y() * sy};
}
QVector<QRectF> uncoveredRectangles(QRectF rect, QRectF covered) {
    QVector<QRectF> result;
    covered = rect.intersected(covered);
    if (covered.isEmpty())
        return {rect};
    // Adjacent transformed cuts can differ by machine precision at a shared
    // edge. Use the layout engine\'s geometric tolerance, not pixel rounding,
    // so these microscopic slivers do not become separate background content.
    if (covered.top() - rect.top() > 1e-7)
        result.append({rect.left(), rect.top(), rect.width(), covered.top() - rect.top()});
    if (rect.bottom() - covered.bottom() > 1e-7)
        result.append({rect.left(), covered.bottom(), rect.width(), rect.bottom() - covered.bottom()});
    if (covered.left() - rect.left() > 1e-7)
        result.append({rect.left(), covered.top(), covered.left() - rect.left(), covered.height()});
    if (rect.right() - covered.right() > 1e-7)
        result.append({covered.right(), covered.top(), rect.right() - covered.right(), covered.height()});
    return result;
}
using NotePieceMap = QHash<QString, QVector<const LayoutPiece *>>;
QVector<const LayoutPiece *> visiblePieceOrder(const LayoutState &state) {
    QVector<const LayoutPiece *> order;
    // Match paintLayout: changed pieces cover the original background, including
    // components returned to their source after they were brought to the front.
    for (bool changed : {true, false})
        for (auto it = state.pieces.crbegin(); it != state.pieces.crend(); ++it) {
            const auto a = it->source, b = it->destination;
            const bool moved = std::abs(a.left() - b.left()) > 1e-7 || std::abs(a.top() - b.top()) > 1e-7 ||
                               std::abs(a.right() - b.right()) > 1e-7 ||
                               std::abs(a.bottom() - b.bottom()) > 1e-7;
            if (moved == changed)
                order.append(&*it);
        }
    return order;
}
NotePieceMap correspondingPieces(const LayoutState &before, const LayoutState &after) {
    QHash<QString, const LayoutPiece *> byId;
    for (const auto &piece : after.pieces)
        byId.insert(piece.id, &piece);
    NotePieceMap result;
    for (const auto &piece : before.pieces) {
        const auto *matching = byId.value(piece.id, nullptr);
        if (matching && matching->source == piece.source) {
            result.insert(piece.id, {matching});
            continue;
        }
        QVector<const LayoutPiece *> parts;
        for (const auto &other : after.pieces)
            if (!piece.source.intersected(other.source).isEmpty())
                parts.append(&other);
        result.insert(piece.id, std::move(parts));
    }
    return result;
}
std::optional<NoteTransform> rectangleNoteTransform(QRectF rectangle,
                                                    const QVector<const LayoutPiece *> &ordered,
                                                    const NotePieceMap &correspondence) {
    QVector<QRectF> remaining{rectangle};
    std::optional<NoteTransform> transform;
    // Visible topmost pixels own the annotation. A rectangle moves only when all
    // of its visible pixels share one transform, including across manual cuts.
    for (const auto *it : ordered) {
        if (remaining.isEmpty())
            break;
        QVector<QRectF> next;
        for (const auto &region : remaining) {
            const QRectF intersection = region.intersected(it->destination);
            if (intersection.width() <= 1e-7 || intersection.height() <= 1e-7) {
                next.append(region);
                continue;
            }
            const QRectF source(sourcePoint(*it, intersection.topLeft()),
                                sourcePoint(*it, intersection.bottomRight()));
            double mappedArea = 0;
            for (const auto *mapped : correspondence.value(it->id)) {
                const auto &piece = *mapped;
                const QRectF part = source.intersected(piece.source);
                if (part.isEmpty())
                    continue;
                const auto current = noteTransform(*it, piece);
                if (transform && !transform->matches(current))
                    return std::nullopt;
                transform = current;
                mappedArea += part.width() * part.height();
            }
            if (std::abs(mappedArea - source.width() * source.height()) >
                std::max(1.0, source.width() * source.height()) * 1e-8)
                return std::nullopt;
            next.append(uncoveredRectangles(region, intersection));
            if (next.size() > MaxLayoutPieces)
                return std::nullopt;
        }
        remaining = std::move(next);
    }
    return remaining.isEmpty() ? transform : std::nullopt;
}
std::optional<QRect> quantizedComponentRectangle(QRect rectangle, const LayoutState &before,
                                                 const QVector<const LayoutPiece *> &ordered,
                                                 const NotePieceMap &correspondence) {
    std::optional<QRect> result;
    std::optional<NoteTransform> shared;
    // Selecting a fractional component creates an integer enclosing rectangle.
    // Only that exact enclosure qualifies; arbitrary cross-component frames keep
    // the strict rule above. Re-enclose true bounds after mapping to avoid drift.
    for (const auto &choice : layoutChoices(before, QRectF(rectangle).center())) {
        if (choice.bounds.toAlignedRect() != rectangle)
            continue;
        const auto transform = rectangleNoteTransform(choice.bounds, ordered, correspondence);
        if (!transform)
            return std::nullopt;
        const QRectF mapped(transform->map(choice.bounds.topLeft()),
                            transform->map(choice.bounds.bottomRight()));
        const auto enclosed = mapped.toAlignedRect().intersected(QRect(QPoint(0, 0), before.canvas));
        if (enclosed.isEmpty() || (result && (*result != enclosed || !shared->matches(*transform))))
            return std::nullopt;
        result = enclosed;
        shared = transform;
    }
    return result;
}
} // namespace
int movementAnnotationIndex(const Note &note, const LayoutState &layout) {
    return movementIndex(note, exportLayoutChanges(layout));
}
QVector<MovementMarker> movementMarkers(const LayoutState &layout, const QVector<Note> &notes,
                                        QVector<int> *noteToMarker) {
    const auto movements = layoutMovements(layout);
    QVector<int> firstNotes(movements.size(), -1);
    if (noteToMarker) noteToMarker->resize(notes.size());
    for (int i = 0; i < notes.size(); ++i) {
        const int movement = movementIndex(notes[i], movements);
        if (noteToMarker) (*noteToMarker)[i] = movement;
        if (movement >= 0 && firstNotes[movement] < 0)
            firstNotes[movement] = i;
    }
    QVector<MovementMarker> markers;
    QVector<int> markerByMovement;
    if (noteToMarker) markerByMovement.fill(-1, movements.size());
    int nextOrphan = notes.size() + 1;
    for (int i = 0; i < movements.size(); ++i) {
        const auto &movement = movements[i];
        if (sameMovementRect(movement.source, movement.destination))
            continue;
        const int noteIndex = firstNotes[i];
        const int number = noteIndex >= 0 ? noteIndex + 1 : nextOrphan++;
        if (noteToMarker) markerByMovement[i] = markers.size();
        markers.append({movement.source, movement.destination, number, noteIndex});
    }
    if (noteToMarker) {
        for (auto &index : *noteToMarker)
            if (index >= 0) index = markerByMovement[index];
    }
    return markers;
}
QLineF movementMarkerLine(const MovementMarker &marker) {
    QLineF line(marker.source.center(), marker.destination.center());
    if (line.length() <= 0.01) {
        const QLineF first(marker.source.topLeft(), marker.destination.topLeft());
        const QLineF last(marker.source.bottomRight(), marker.destination.bottomRight());
        line = first.length() >= last.length() ? first : last;
    }
    return line;
}
QPointF movementMarkerAnchor(const MovementMarker &marker, double zoom, QSizeF viewport) {
    const auto trajectory = movementMarkerLine(marker);
    const QLineF line(trajectory.p1() * zoom, trajectory.p2() * zoom);
    const auto clampAnchor = [&](QPointF anchor) {
        anchor.setX(std::clamp(anchor.x(), 14.0, std::max(14.0, viewport.width() - 14.0)));
        anchor.setY(std::clamp(anchor.y(), 14.0, std::max(14.0, viewport.height() - 14.0)));
        return anchor;
    };
    QPointF anchor = line.center();
    if (line.length() > 0 && line.length() < 40) {
        const QPointF normal(-line.dy() / line.length(), line.dx() / line.length());
        const auto positive = anchor + normal * 20;
        const auto negative = anchor - normal * 20;
        // Keep short arrows visible and prefer the side that fits inside the canvas.
        anchor = QLineF(positive, clampAnchor(positive)).length() <=
                         QLineF(negative, clampAnchor(negative)).length()
                     ? positive
                     : negative;
    }
    return clampAnchor(anchor);
}
std::optional<QRectF> movementAnnotationDestination(const Note &note, const LayoutState &layout) {
    if (!note.movementSource || note.isGlobal)
        return std::nullopt;
    // The selected parent retains its own frame even when a child moves outside it.
    for (const auto &movement : layoutMovements(layout))
        if (sameMovementRect(movement.source, *note.movementSource))
            return movement.destination;
    std::optional<NoteTransform> transform;
    double covered = 0;
    for (const auto &piece : layout.pieces) {
        const auto intersection = piece.source.intersected(*note.movementSource);
        if (intersection.width() <= 1e-7 || intersection.height() <= 1e-7)
            continue;
        const double sx = piece.destination.width() / piece.source.width();
        const double sy = piece.destination.height() / piece.source.height();
        const NoteTransform current{sx, sy, piece.destination.x() - piece.source.x() * sx,
                                    piece.destination.y() - piece.source.y() * sy};
        if (transform && !transform->matches(current))
            return std::nullopt;
        transform = current;
        covered += intersection.width() * intersection.height();
    }
    const double area = note.movementSource->width() * note.movementSource->height();
    if (!transform || std::abs(covered - area) > std::max(1.0, area) * 1e-8)
        return std::nullopt;
    return QRectF(transform->map(note.movementSource->topLeft()),
                  transform->map(note.movementSource->bottomRight()));
}
QVector<Note> remapNotes(const QVector<Note> &notes, const LayoutState &before, const LayoutState &after) {
    if (before.canvas != after.canvas || before.canvas.isEmpty())
        return notes;
    auto result = notes;
    const auto ordered = visiblePieceOrder(before);
    const auto correspondence = correspondingPieces(before, after);
    const int width = after.canvas.width(), height = after.canvas.height();
    for (auto &note : result) {
        if (note.isGlobal || !note.embeddedImageId.isEmpty())
            continue;
        if (note.movementSource) {
            if (const auto destination = movementAnnotationDestination(note, after)) {
                note.rect = destination->toAlignedRect().intersected(QRect(QPoint(0, 0), after.canvas));
                continue;
            }
        }
        if (note.isPoint) {
            // IDs can change during a manual cut; match the original pixels.
            for (const auto *it : ordered) {
                if (!containsLayoutPoint(it->destination, note.point))
                    continue;
                const auto source = sourcePoint(*it, note.point);
                for (const auto *mapped : correspondence.value(it->id)) {
                    const auto &piece = *mapped;
                    if (!containsLayoutPoint(piece.source, source))
                        continue;
                    const auto destination = noteTransform(*it, piece).map(note.point);
                    note.point = {std::clamp(qRound(destination.x()), 0, width - 1),
                                  std::clamp(qRound(destination.y()), 0, height - 1)};
                    break;
                }
                break;
            }
        } else if (auto transform = rectangleNoteTransform(QRectF(note.rect), ordered, correspondence)) {
            const auto topLeft = transform->map(QPointF(note.rect.topLeft()));
            const auto bottomRight = transform->map(
                QPointF(note.rect.x() + note.rect.width(), note.rect.y() + note.rect.height()));
            const int x1 = std::clamp(qRound(topLeft.x()), 0, width - 1);
            const int y1 = std::clamp(qRound(topLeft.y()), 0, height - 1);
            const int x2 = std::clamp(qRound(bottomRight.x()), x1 + 1, width);
            const int y2 = std::clamp(qRound(bottomRight.y()), y1 + 1, height);
            note.rect = {x1, y1, x2 - x1, y2 - y1};
        } else if (auto enclosed = quantizedComponentRectangle(note.rect, before, ordered, correspondence)) {
            note.rect = *enclosed;
        }
    }
    return result;
}
QImage noteRecognitionImage(const Document &doc, const Note &note) {
    if (note.isGlobal || !note.embeddedImageId.isEmpty() || doc.image.isNull()) return {};
    QRect area;
    if (note.movementSource) area = note.movementSource->toAlignedRect();
    else if (!note.isPoint) area = note.rect;
    else {
        CandidatePicker picker;
        auto candidates = doc.candidates;
        if (doc.layout) {
            candidates.clear();
            for (const auto &group : doc.layout->groups)
                candidates.append({layoutBounds(*doc.layout, group.id).toAlignedRect(), manualTarget()});
        }
        picker.update(candidates, note.point);
        if (const auto candidate = picker.current(); candidate &&
            candidate->bounds.size() != doc.image.size()) area = candidate->bounds;
        else area = QRect(note.point.x() - 120, note.point.y() - 40, 240, 80);
    }
    area = area.intersected(doc.image.rect());
    if (area.isEmpty()) return {};
    if (note.movementSource || !doc.layout) return doc.image.copy(area);
    // Render just the recognized crop: checking existing OCR must not allocate
    // and paint the entire screenshot once for every annotation.
    QImage picture(area.size(), QImage::Format_ARGB32_Premultiplied);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.translate(-area.topLeft());
    paintLayout(painter, doc.image, *doc.layout);
    painter.end();
    return picture;
}
void removeNote(Document &doc, const QString &id) {
    const auto found = std::find_if(doc.notes.cbegin(), doc.notes.cend(), [&](const Note &note) { return note.id == id; });
    if (found == doc.notes.cend()) return;
    // Saving regenerates missing sticker notes from their layers. Deleting the
    // card must remove the linked layer as part of the same edit.
    if (!found->embeddedImageId.isEmpty())
        doc.embeddedImages.removeIf([&](const EmbeddedImage &layer) { return layer.id == found->embeddedImageId; });
    if (found->movementSource && doc.layout) {
        const auto before = *doc.layout;
        auto after = before;
        auto movements = layoutMovements(before);
        const int index = movementIndex(*found, movements);
        if (index >= 0) {
            const auto target = movements[index];
            QSet<QString> members;
            for (const auto &group : before.groups)
                if (group.id == target.groupId) for (const auto &piece : group.pieces) members.insert(piece);
            if (members.isEmpty()) for (const auto &piece : before.pieces)
                if (sameMovementRect(piece.source.intersected(target.source), piece.source)) members.insert(piece.id);
            for (auto &piece : after.pieces) if (members.contains(piece.id)) piece.destination = piece.source;
            for (auto &movement : movements) {
                bool included = true, hasPieces = false;
                for (const auto &group : before.groups) if (group.id == movement.groupId) {
                    hasPieces = true;
                    for (const auto &piece : group.pieces) included &= members.contains(piece);
                }
                if (!hasPieces) for (const auto &piece : before.pieces)
                    if (!piece.source.intersected(movement.source).isEmpty()) {
                        hasPieces = true; included &= members.contains(piece.id);
                    }
                if (hasPieces && included) movement.destination = movement.source;
            }
            after.movements = movements;
            validateLayout(after, doc.image.size());
            doc.notes = remapNotes(doc.notes, before, after);
            doc.layout = std::move(after);
            // Other written opinions survive as ordinary annotations when their
            // component has returned home; empty movement placeholders vanish.
            doc.notes.removeIf([&](const Note &note) {
                const auto destination = movementAnnotationDestination(note, *doc.layout);
                return note.movementSource && destination && sameMovementRect(*note.movementSource, *destination) && note.comment.trimmed().isEmpty();
            });
            for (auto &note : doc.notes) if (note.movementSource) {
                const auto destination = movementAnnotationDestination(note, *doc.layout);
                if (destination && sameMovementRect(*note.movementSource, *destination)) note.movementSource.reset();
            }
        }
    }
    doc.notes.removeIf([&](const Note &note) { return note.id == id; });
    // Deleting a movement sends its component home; the annotations that belonged
    // to it are ordinary notes again, so they must stop showing a parent.
    normalizeNoteParents(doc);
}
static double feedbackScale(double value) {
    return std::max(0.01, std::floor(value * 100 + 0.5 + 1e-9) / 100);
}
static QRectF feedbackRectangle(QRectF rect, QSize bounds) {
    if (rect.isEmpty()) return QRectF(qRound(rect.x()), qRound(rect.y()), 0, 0);
    const int x1 = std::clamp(qRound(rect.left()), 0, bounds.width() - 1);
    const int y1 = std::clamp(qRound(rect.top()), 0, bounds.height() - 1);
    const int x2 = std::clamp(qRound(rect.right()), x1 + 1, bounds.width());
    const int y2 = std::clamp(qRound(rect.bottom()), y1 + 1, bounds.height());
    return QRectF(x1, y1, x2 - x1, y2 - y1);
}
static QRectF feedbackDestination(QRectF original, QRectF source, QRectF destination, QSize bounds) {
    auto rect = feedbackRectangle(destination, bounds);
    // Remove resize jitter from the target itself, so an omitted scale really
    // means unchanged dimensions. Internal project geometry keeps its precision.
    if (feedbackScale(destination.width() / original.width()) == 1 ||
        feedbackScale(rect.width() / source.width()) == 1) rect.setWidth(source.width());
    if (feedbackScale(destination.height() / original.height()) == 1 ||
        feedbackScale(rect.height() / source.height()) == 1) rect.setHeight(source.height());
    rect.moveLeft(std::min(rect.left(), bounds.width() - rect.width()));
    rect.moveTop(std::min(rect.top(), bounds.height() - rect.height()));
    return rect;
}
// Older projects can anchor a movement card to a subregion. Resolve it by
// the same exact-then-smallest-containing rule used by the canvas markers.
static QRectF feedbackMovementSource(const Note &note, const QVector<LayoutMovement> &movements) {
    const int index = movementIndex(note, movements);
    return index < 0 ? *note.movementSource : movements[index].source;
}
int documentAnnotationCount(const Document &document) {
    const auto bounds = document.image.size();
    if (bounds.isEmpty()) return document.notes.size();
    const auto movements = document.layout ? layoutMovements(*document.layout) : QVector<LayoutMovement>{};
    QHash<QRect, int> comments;
    for (const auto &movement : movements) {
        const auto source = feedbackRectangle(movement.source, bounds);
        if (source != feedbackDestination(movement.source, source, movement.destination, bounds))
            comments.insert(source.toRect(), 0);
    }
    // Older projects may not have materialized a card for every image yet.
    int count = int(document.embeddedImages.size());
    for (const auto &note : document.notes) {
        if (!note.embeddedImageId.isEmpty()) continue;
        if (!note.movementSource) {
            ++count;
            continue;
        }
        const bool hasText = !note.comment.trimmed().isEmpty();
        if (!hasText && note.recognizedText.value("text").toString().trimmed().isEmpty()) continue;
        const auto source = feedbackRectangle(feedbackMovementSource(note, movements), bounds);
        comments[source.toRect()] += hasText ? 1 : 0;
    }
    // A surviving movement or OCR-only object counts once until it has comments.
    for (int texts : std::as_const(comments)) count += std::max(1, texts);
    return count;
}
QString noteSourceKey(const QRectF &source) {
    return QString("%1,%2,%3,%4").arg(qRound(source.left())).arg(qRound(source.top()))
        .arg(qRound(source.right())).arg(qRound(source.bottom()));
}
namespace {
bool matchesParentSource(const QRectF &reference, const QRectF &movement) {
    if (sameMovementRect(reference, movement)) return true;
    // Older project/feedback notes stored integer bounds. Only those bounds may
    // resolve through pixel rounding; a fractional orphan must never be guessed.
    for (qreal value : {reference.left(), reference.top(), reference.right(), reference.bottom()})
        if (value != std::round(value)) return false;
    return noteSourceKey(reference) == noteSourceKey(movement);
}
QHash<QString, LayoutMovement> activeParentMovements(const std::optional<LayoutState> &layout) {
    QHash<QString, LayoutMovement> active;
    QSet<QString> ambiguous;
    if (!layout) return active;
    for (const auto &movement : layoutMovements(*layout)) {
        if (sameMovementRect(movement.source, movement.destination)) continue;
        const QString key = noteSourceKey(movement.source);
        if (active.contains(key)) ambiguous.insert(key);
        else active.insert(key, movement);
    }
    for (const auto &key : ambiguous) active.remove(key);
    return active;
}
}
std::optional<ParentLink> classifyParent(const QRect &rect, const std::optional<LayoutState> &layout) {
    if (!layout || rect.isEmpty()) return {};
    const QRectF target = feedbackRectangle(QRectF(rect), layout->canvas);
    std::optional<QRectF> contained, overlapped;
    qreal containedArea = 0, overlappedArea = 0;
    // Keep movement creation order for deterministic overlap ties.
    const auto active = activeParentMovements(layout);
    for (const auto &movement : layoutMovements(*layout)) {
        const auto owner = active.constFind(noteSourceKey(movement.source));
        if (owner == active.cend() || !sameMovementRect(owner->source, movement.source) ||
            sameMovementRect(movement.source, movement.destination)) continue;
        const QRectF source = feedbackRectangle(movement.source, layout->canvas);
        const QRectF destination = feedbackDestination(movement.source, source, movement.destination, layout->canvas);
        if (destination.isEmpty()) continue;
        if (destination.contains(target)) {
            const qreal area = destination.width() * destination.height();
            if (!contained || area < containedArea) {
                contained = movement.source;
                containedArea = area;
            }
        } else {
            const QRectF overlap = destination.intersected(target);
            const qreal area = overlap.width() * overlap.height();
            if (!overlap.isEmpty() && area > overlappedArea) {
                overlapped = movement.source;
                overlappedArea = area;
            }
        }
    }
    if (contained) return ParentLink{*contained, ParentState::Child};
    if (overlapped) return ParentLink{*overlapped, ParentState::Unknown};
    return {};
}
void groupChildNotes(QVector<Note> &notes) {
    QHash<QString, qsizetype> parents;
    for (qsizetype index = 0; index < notes.size(); ++index) {
        const auto &note = notes[index];
        if (!note.movementSource || note.isGlobal || note.isPoint) continue;
        const QString key = noteSourceKey(*note.movementSource);
        if (!parents.contains(key)) parents.insert(key, index);
    }
    QVector<QVector<Note>> children(notes.size());
    QSet<qsizetype> grouped;
    for (qsizetype index = 0; index < notes.size(); ++index) {
        const auto &note = notes[index];
        if (!note.parent || note.parent->state != ParentState::Child || note.movementSource) continue;
        const auto parent = parents.constFind(noteSourceKey(note.parent->source));
        if (parent == parents.cend() || parent.value() == index) continue;
        children[parent.value()].append(note);
        grouped.insert(index);
    }
    QVector<Note> ordered;
    ordered.reserve(notes.size());
    for (qsizetype index = 0; index < notes.size(); ++index) {
        if (grouped.contains(index)) continue;
        ordered.append(notes[index]);
        ordered += children[index];
    }
    notes = std::move(ordered);
}
static void normalizeParentLinks(Document &document) {
    const auto active = activeParentMovements(document.layout);
    for (auto &note : document.notes) {
        if (!note.parent) continue;
        const auto movement = active.constFind(noteSourceKey(note.parent->source));
        if (note.isGlobal || note.isPoint || note.movementSource || movement == active.cend() ||
            !matchesParentSource(note.parent->source, movement->source))
            note.parent.reset();
        else note.parent->source = movement->source;
    }
}

void normalizeNoteParents(Document &document) {
    normalizeParentLinks(document);
    groupChildNotes(document.notes);
}

void requireConfirmedNoteParents(const Document &document) {
    if (std::none_of(document.notes.cbegin(), document.notes.cend(), [](const Note &note) {
            return note.parent && note.parent->state == ParentState::Unknown;
        })) return;
    auto normalized = document;
    normalizeParentLinks(normalized);
    QVector<ValidationIssue> issues;
    for (int i = 0; i < normalized.notes.size(); ++i) {
        const auto &note = normalized.notes[i];
        if (note.parent && note.parent->state == ParentState::Unknown)
            issues.append(noteIssue(note, i + 1, "unconfirmed_parent", "parent",
                                    "confirmed_parent", "unknown", tr("有批注还没确认归属，请先选择“是，作为子批注”或“否，独立对象”。")));
    }
    if (!issues.isEmpty()) throw DocumentValidationError(issues);
}
static QJsonObject movementResult(const QJsonObject &source, const QJsonObject &destination, bool compact = true) {
    const auto number = [](const QJsonObject &rect, const char *key) { return rect[key].toDouble(); };
    QJsonObject result{{"rect", destination},
                       {"dx", number(destination, "x1") - number(source, "x1")},
                       {"dy", number(destination, "y1") - number(source, "y1")}};
    for (const auto &axis : {std::pair{"scaleX", std::pair{"x1", "x2"}},
                             std::pair{"scaleY", std::pair{"y1", "y2"}}}) {
        const auto [start, end] = axis.second;
        const auto ratio = (number(destination, end) - number(destination, start)) /
                           (number(source, end) - number(source, start));
        const auto scale = compact ? feedbackScale(ratio) : ratio;
        if (!compact || scale != 1) result.insert(axis.first, scale);
    }
    return result;
}
static QString feedbackSourceKey(QRectF rect) {
    return QString("%1,%2,%3,%4").arg(rect.left(), 0, 'g', 17).arg(rect.top(), 0, 'g', 17)
        .arg(rect.right(), 0, 'g', 17).arg(rect.bottom(), 0, 'g', 17);
}
static QJsonObject typedFeedbackObject(QJsonObject object) {
    const auto source = object.value("source");
    object.remove("source");
    if (source.isNull()) {
        object.insert("kind", "global");
    } else {
        const auto rect = source.toObject();
        if (rect["x1"] == rect["x2"] && rect["y1"] == rect["y2"]) {
            object.insert("kind", "point");
            object.insert("point", QJsonObject{{"x", rect["x1"]}, {"y", rect["y1"]}});
        } else {
            object.insert("kind", "region");
            object.insert("source", source);
        }
    }
    return object;
}
struct FeedbackProjection {
    QJsonArray objects;
    int annotationCount = 0;
};
static FeedbackProjection projectFeedback(const Document &input, bool includeRecognizedText) {
    auto doc = input;
    synchronizeEmbeddedImageNotes(doc);
    normalizeNoteParents(doc);
    validateDocument(doc);
    const auto movements = doc.layout ? layoutMovements(*doc.layout) : QVector<LayoutMovement>{};
    // Resolve only in the export copy, before looking for missing parent cards.
    // The editable project retains the precise source and target of each note.
    for (auto &note : doc.notes)
        if (note.movementSource) note.movementSource = feedbackMovementSource(note, movements);
    // Project-only empty cards are an implementation detail. Materialize missing
    // parents in this projection so their presence never changes IDs or numbers.
    const auto activeParents = activeParentMovements(doc.layout);
    QSet<QString> parentCards;
    for (const auto &note : doc.notes)
        if (note.movementSource) parentCards.insert(noteSourceKey(*note.movementSource));
    QVector<Note> projected;
    for (const auto &note : doc.notes) {
        if (note.parent && note.parent->state == ParentState::Child) {
            const QString key = noteSourceKey(note.parent->source);
            if (!parentCards.contains(key)) {
                const auto movement = activeParents.value(key);
                Note parent;
                parent.isPoint = false;
                parent.movementSource = movement.source;
                parent.rect = movement.destination.toAlignedRect();
                projected.append(parent);
                parentCards.insert(key);
            }
        }
        projected.append(note);
    }
    if (projected.size() > MaxNotes) fail(tr("图片或批注数量超出限制"));
    doc.notes = std::move(projected);
    groupChildNotes(doc.notes);
    // Look up each final target, then emit objects in the same order as notes.
    // A movement without a note follows the visible annotation list.
    QHash<QString, QRectF> destinations;
    for (const auto &m : movements) {
        const auto source = feedbackRectangle(m.source, doc.image.size());
        destinations.insert(feedbackSourceKey(source), feedbackDestination(m.source, source, m.destination, doc.image.size()));
    }
    struct ObjectEntry {
        QString id;
        QRectF source;
        bool isGlobal = false;
        std::optional<QRectF> destination;
        std::optional<ParentLink> parent;
        QString movementKey;
        QJsonArray texts;
        QJsonObject recognizedText;
        QJsonObject embeddedImage;
    };
    QVector<ObjectEntry> entries;
    QHash<QString, int> bySource;
    auto keyFor = feedbackSourceKey;
    auto ensureEntry = [&](QRectF source) -> int {
        const auto rounded = feedbackRectangle(source, doc.image.size());
        const QString key = keyFor(rounded);
        if (bySource.contains(key)) return bySource.value(key);
        ObjectEntry entry;
        entry.id = doc.feedbackObjectIds.value(keyFor(source));
        entry.source = rounded;
        if (destinations.contains(key) && destinations[key] != rounded)
            entry.destination = destinations[key];
        const QString movementKey = noteSourceKey(source);
        const auto movement = activeParents.constFind(movementKey);
        if (entry.destination && movement != activeParents.cend() && matchesParentSource(source, movement->source))
            entry.movementKey = movementKey;
        entries.append(entry);
        bySource.insert(key, entries.size() - 1);
        return entries.size() - 1;
    };
    int number = 0;
    for (const auto &note : doc.notes) {
        const QJsonObject annotation{{"number", ++number}, {"text", note.comment}};
        if (!note.embeddedImageId.isEmpty()) {
            const auto layer = std::find_if(doc.embeddedImages.cbegin(), doc.embeddedImages.cend(),
                [&note](const EmbeddedImage &image) { return image.id == note.embeddedImageId; });
            ObjectEntry entry;
            entry.source = note.rect;
            entry.embeddedImage = embeddedImageForFeedback(*layer, doc.image.size());
            if (!note.comment.trimmed().isEmpty())
                entry.texts.append(QJsonObject{{"number", number}, {"text", note.comment.trimmed()}});
            entries.append(entry);
            continue;
        }
        if (note.isGlobal) {
            ObjectEntry e;
            e.id = note.feedbackObjectId;
            e.isGlobal = true;
            e.texts.append(annotation);
            entries.append(e);
            continue;
        }
        if (note.movementSource) {
            const int idx = ensureEntry(*note.movementSource);
            if (entries[idx].id.isEmpty()) entries[idx].id = note.feedbackObjectId;
            if (!note.recognizedText.isEmpty()) entries[idx].recognizedText = note.recognizedText;
            if (!note.comment.trimmed().isEmpty())
                entries[idx].texts.append(annotation);
            continue;
        }
        // Standalone point or rect annotation.
        ObjectEntry e;
        e.id = note.feedbackObjectId;
        e.source = note.isPoint
            ? QRectF(note.point.x(), note.point.y(), 0, 0)
            : QRectF(note.rect);
        e.parent = note.parent;
        e.texts.append(annotation);
        e.recognizedText = note.recognizedText;
        entries.append(e);
    }
    for (const auto &movement : movements) ensureEntry(movement.source);
    for (auto &entry : entries) {
        if (entry.isGlobal) continue;
        entry.source = feedbackRectangle(entry.source, doc.image.size());
    }
    // Several imported annotations can belong to one object. Keep them together
    // while their targets agree; editing one target may split the object again.
    QVector<ObjectEntry> grouped;
    QHash<QString, int> byId;
    QSet<QString> reservedIds;
    for (const auto &entry : entries) {
        const bool hasRecognizedText = includeRecognizedText &&
            !entry.recognizedText["text"].toString().trimmed().isEmpty();
        if (!entry.destination && entry.embeddedImage.isEmpty() && entry.texts.isEmpty() && !hasRecognizedText)
            continue;
        if (!entry.id.isEmpty()) {
            reservedIds.insert(entry.id);
            if (byId.contains(entry.id)) {
                auto &existing = grouped[byId.value(entry.id)];
                if (existing.isGlobal == entry.isGlobal && existing.source == entry.source &&
                    existing.destination == entry.destination && existing.parent == entry.parent) {
                    for (const auto &text : entry.texts) existing.texts.append(text);
                    if (!entry.recognizedText.isEmpty()) existing.recognizedText = entry.recognizedText;
                    continue;
                }
            } else {
                byId.insert(entry.id, grouped.size());
                grouped.append(entry);
                continue;
            }
        }
        auto split = entry;
        split.id.clear();
        grouped.append(split);
    }
    // Assign object IDs first, then nest child notes under their moved component.
    // Nesting stays one level: a child that owns a movement of its own is promoted
    // back to the top level so readers never need recursive traversal.
    QVector<QJsonObject> built;
    built.reserve(grouped.size());
    QHash<QString, int> parentBySource;
    FeedbackProjection result;
    int nextId = 1;
    for (const auto &e : grouped) {
        // Count before nesting. An object's text notes count individually, and
        // a surviving movement, image or OCR region with no text counts once.
        result.annotationCount += std::max(1, int(e.texts.size()));
        QString id = e.id;
        if (id.isEmpty()) {
            do { id = "o" + QString::number(nextId++); } while (reservedIds.contains(id));
            reservedIds.insert(id);
        }
        QJsonObject obj{{"id", id}};
        if (e.isGlobal)
            obj.insert("source", QJsonValue(QJsonValue::Null));
        else
            obj.insert("source", floatingRectJson(e.source));
        if (e.destination) obj.insert("movement", movementResult(obj.value("source").toObject(), floatingRectJson(*e.destination)));
        if (!e.embeddedImage.isEmpty()) obj.insert("embeddedImage", e.embeddedImage);
        obj.insert("annotations", e.texts);
        if (includeRecognizedText && !e.recognizedText["text"].toString().trimmed().isEmpty())
            obj.insert("ocrtext", e.recognizedText["text"]);
        if (e.destination && !e.movementKey.isEmpty() && !parentBySource.contains(e.movementKey))
            parentBySource.insert(e.movementKey, built.size());
        built.append(typedFeedbackObject(obj));
    }
    QHash<int, QJsonArray> children;
    for (int index = 0; index < grouped.size(); ++index) {
        const auto &child = grouped[index];
        if (!child.parent || child.parent->state != ParentState::Child || child.isGlobal || child.destination) continue;
        const int parent = parentBySource.value(noteSourceKey(child.parent->source), -1);
        if (parent < 0) continue;
        children[parent].append(built[index]);
        built[index] = {};
    }
    for (auto it = children.cbegin(); it != children.cend(); ++it)
        built[it.key()].insert("children", it.value());
    for (const auto &object : built)
        if (!object.isEmpty()) result.objects.append(object);
    return result;
}

static QJsonObject feedbackEnvelope(const Document &doc, const FeedbackExportOptions &options,
                                    const QJsonArray &objects) {
    QJsonObject result{{"schemaVersion", FeedbackSchemaVersion},
                       {"tool", QJsonObject{{"name", "EditHere"}, {"version", EDITHERE_VERSION}}},
                       {"annotationSpace", "result"}, {"objects", objects}};
    QByteArray encoded = doc.png;
    QString mime = "image/png";
    QJsonObject image{{"mode", options.mode == ImageExportMode::File ? "file" : options.mode == ImageExportMode::Embedded ? "embedded" : "none"},
                      {"mimeType", mime}, {"width", doc.image.width()}, {"height", doc.image.height()},
                      {"devicePixelRatio", QJsonValue(QJsonValue::Null)},
                      {"sha256", QString::fromLatin1(QCryptographicHash::hash(encoded, QCryptographicHash::Sha256).toHex())}};
    if (options.mode == ImageExportMode::File) {
        if (!safeFeedbackImageName(options.imageFile) || !options.imageFile.endsWith(".png", Qt::CaseInsensitive))
            fail(tr("原图必须使用同目录的 PNG 文件名"));
        image.insert("file", options.imageFile);
    } else if (options.mode == ImageExportMode::Embedded) {
        validateProjectStorageSize(((qint64(encoded.size()) + 2) / 3) * 4, encoded.size());
        image.insert("dataUrl", "data:" + mime + ";base64," + QString::fromLatin1(encoded.toBase64()));
    }
    if (options.preview) {
        const QString name = options.previewFile.isEmpty() ? QFileInfo(options.imageFile).completeBaseName() + ".annotated.png" : options.previewFile;
        if (!safeFeedbackImageName(name) || !name.endsWith(".annotated.png", Qt::CaseInsensitive) ||
            (options.mode == ImageExportMode::File && name.compare(options.imageFile, Qt::CaseInsensitive) == 0))
            fail(tr("标注示意图文件名不正确"));
        image.insert("preview", name);
    }
    result.insert("image", image);
    if (!doc.capture.isEmpty()) result.insert("capture", exportCaptureContext(doc.capture, options.includeWindowTitle));
    return result;
}
QJsonObject exportFeedback(const Document &doc, const FeedbackExportOptions &options) {
    return feedbackEnvelope(doc, options, projectFeedback(doc, options.includeRecognizedText).objects);
}
QJsonObject exportFeedback(const Document &doc, bool embed, bool /*compress*/, bool includeRecognizedText) {
    FeedbackExportOptions options;
    options.mode = embed ? ImageExportMode::Embedded : ImageExportMode::None;
    options.includeRecognizedText = includeRecognizedText;
    return exportFeedback(doc, options);
}
static void appendFeedbackJson(QByteArray &json, const QJsonValue &value, bool indented, int depth) {
    if (!value.isObject() && !value.isArray()) {
        const auto encoded = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
        json.append(encoded.constData() + 1, encoded.size() - 2);
        return;
    }
    const bool object = value.isObject();
    const auto fields = value.toObject();
    auto keys = fields.keys();
    if (fields.contains("width") && fields.contains("height")) {
        keys.removeAll("height");
        keys.insert(keys.indexOf("width") + 1, "height");
    }
    // Nested child annotations read as a tail of the parent object, after its
    // own id, source, movement and text, rather than between them.
    if (fields.contains("children")) {
        keys.removeAll("children");
        keys.append("children");
    }
    const auto array = value.toArray();
    const qsizetype count = object ? keys.size() : array.size();
    json += object ? '{' : '[';
    for (qsizetype index = 0; index < count; ++index) {
        if (index) json += ',';
        if (indented) json += '\n' + QByteArray((depth + 1) * 4, ' ');
        if (object) {
            appendFeedbackJson(json, keys[index], false, 0);
            json += indented ? ": " : ":";
        }
        appendFeedbackJson(json, object ? fields.value(keys[index]) : array[index], indented, depth + 1);
    }
    if (indented && count) json += '\n' + QByteArray(depth * 4, ' ');
    json += object ? '}' : ']';
}
QByteArray formatFeedbackJson(const QJsonObject &feedback, bool indented) {
    QByteArray json;
    appendFeedbackJson(json, feedback, indented, 0);
    json += '\n';
    return json;
}
QByteArray serializeFeedback(const Document &doc, const FeedbackExportOptions &options) {
    requireConfirmedNoteParents(doc);
    auto bytes = formatFeedbackJson(exportFeedback(doc, options));
    validateProjectStorageSize(bytes.size());
    return bytes;
}
QByteArray serializeFeedback(const Document &doc, bool embed, bool /*compress*/, bool includeRecognizedText) {
    FeedbackExportOptions options;
    options.mode = embed ? ImageExportMode::Embedded : ImageExportMode::None;
    options.includeRecognizedText = includeRecognizedText;
    return serializeFeedback(doc, options);
}
static QJsonObject prepareFeedback(const Document &doc, const FeedbackExportOptions &requested,
                                   FeedbackBundle &bundle, bool omitEmptyPage) {
    requireConfirmedNoteParents(doc);
    auto options = requested;
    const bool includeResult = !requested.preview && !doc.embeddedImages.isEmpty() && options.mode != ImageExportMode::None;
    options.preview |= includeResult;
    const auto projection = projectFeedback(doc, options.includeRecognizedText);
    if (omitEmptyPage && projection.objects.isEmpty()) return {};
    bundle.annotationCount = projection.annotationCount;
    const auto feedback = feedbackEnvelope(doc, options, projection.objects);
    const auto image = feedback["image"].toObject();
    if (options.mode == ImageExportMode::File) {
        bundle.imageFile = image["file"].toString();
        bundle.files.insert(bundle.imageFile, doc.png);
    }
    if (options.preview) {
        const bool paintAnnotations = !includeResult || qobject_cast<QGuiApplication *>(QCoreApplication::instance());
        const auto png = encodePng(paintAnnotations ? previewImage(doc, includeResult) : renderDocumentResult(doc));
        if (png.size() > MaxImageFileBytes) fail(tr("标注示意图不能超过 48 MiB"));
        bundle.previewFile = image["preview"].toString();
        bundle.files.insert(bundle.previewFile, png);
    }
    return feedback;
}
FeedbackBundle buildFeedbackBundle(const Document &doc, const FeedbackExportOptions &requested) {
    FeedbackBundle bundle;
    bundle.json = formatFeedbackJson(prepareFeedback(doc, requested, bundle, false));
    validateProjectStorageSize(bundle.json.size());
    return bundle;
}
QJsonObject appendFeedbackPage(const Document &doc, const FeedbackExportOptions &options, FeedbackBundle &output) {
    FeedbackBundle page;
    const auto feedback = prepareFeedback(doc, options, page, true);
    if (feedback.isEmpty()) return {};
    // The enclosing project writes its own JSON. Preserve the per-page byte limit
    // (including the standalone newline) without reparsing the image data.
    validateProjectStorageSize(QJsonDocument(feedback).toJson(QJsonDocument::Compact).size() + 1);
    output.annotationCount += page.annotationCount;
    for (auto it = page.files.cbegin(); it != page.files.cend(); ++it)
        output.files.insert(it.key(), it.value());
    return feedback;
}
static QJsonObject documentObject(const Document &input, bool embed, bool current) {
    auto d = input;
    synchronizeEmbeddedImageNotes(d);
    normalizeNoteParents(d);
    validateDocument(d);
    QVector<Note> legacyNotes = d.notes;
    if (!current && (!d.embeddedImages.isEmpty() || std::any_of(d.notes.begin(), d.notes.end(), [](const Note &note) {
            return note.isGlobal || note.movementSource.has_value();
        })))
        fail(tr("这些批注需要当前 EditHere 项目格式"));
    if (d.layout && !current) {
        const auto original = createLayout(d.image.size(), {});
        legacyNotes = remapNotes(d.notes, *d.layout, original);
        if (remapNotes(legacyNotes, original, *d.layout) != d.notes)
            fail(tr("这些批注无法用旧版原图坐标保存，请使用当前反馈格式"));
    }
    QJsonObject capture{
        {"id", d.id},
        {"createdAt", d.createdAt},
        {"source", d.source},
        {"title", d.title},
        {"imageFile", d.imageFile},
        {"width", d.image.width()},
        {"height", d.image.height()},
        {"coordinateSpace", "image-pixels"},
        {"origin", "top-left"},
        {"rectangleConvention", "top-left-inclusive-bottom-right-exclusive"},
        {"screenBounds",
         d.screenBounds ? QJsonValue(rectJson(*d.screenBounds)) : QJsonValue(QJsonValue::Null)},
        {"sha256", QString::fromLatin1(QCryptographicHash::hash(d.png, QCryptographicHash::Sha256).toHex())},
        {"pngBase64",
         embed ? QJsonValue(QString::fromLatin1(d.png.toBase64())) : QJsonValue(QJsonValue::Null)}};
    if (current && !d.capture.isEmpty()) {
        for (const auto &field : {"fileName", "windowTitle", "appName", "page", "pageSource"})
            if (d.capture.contains(field)) capture.insert(field, d.capture[field]);
    }
    QJsonArray notes;
    int number = 0;
    bool ax = false;
    for (const auto &n : legacyNotes) {
        ax |= n.target["source"] == "accessibility";
        QJsonObject item{
            {"id", n.id},
            {"number", ++number},
            {"kind", n.isGlobal ? "global" : n.isPoint ? "point" : "rectangle"},
            {"point", n.isPoint && !n.isGlobal ? QJsonValue(QJsonObject{{"x", n.point.x()}, {"y", n.point.y()}})
                                : QJsonValue(QJsonValue::Null)},
            {"rectangle", n.isPoint || n.isGlobal ? QJsonValue(QJsonValue::Null) : QJsonValue(rectJson(n.rect))},
            {"comment", n.comment},
            {"target", n.target},
            {"createdAt", n.createdAt},
            {"updatedAt", n.updatedAt}};
        if (current && !n.recognizedText.isEmpty())
            item.insert("recognizedText", n.recognizedText);
        if (n.movementSource)
            item.insert("movementSource", floatingRectJson(*n.movementSource));
        if (!n.embeddedImageId.isEmpty())
            item.insert("embeddedImageId", n.embeddedImageId);
        if (current && n.parent)
            item.insert("parent", QJsonObject{{"source", floatingRectJson(n.parent->source)},
                                              {"state", n.parent->state == ParentState::Unknown
                                                            ? "unknown" : "child"}});
        notes.append(item);
    }
    QJsonObject result{{"schemaVersion", current ? (d.embeddedImages.isEmpty() ? "3.0.0" : "3.1.0") : d.layout ? "2.0.0"
                                         : ax     ? "1.1.0"
                                                  : "1.0.0"},
                       {"tool", "EditHere"},
                       {"exportedAt", timestamp()},
                       {"capture", capture},
                       {"annotations", notes}};
    if (d.layout) {
        auto layout = exportLayout(*d.layout);
        if (!current)
            layout.remove("movements");
        result.insert("layout", layout);
    }
    if (current) {
        result.insert("annotationSpace", "result");
        if (d.favorite) result.insert("favorite", true);
        if (!d.layout)
            result.insert("layout", QJsonValue::Null);
        if (!d.embeddedImages.isEmpty()) result.insert("embeddedImages", embeddedImagesForProject(d));
    }
    return result;
}
QJsonObject exportDocument(const Document &doc, bool embed) {
    return documentObject(doc, embed, false);
}
void validateProjectStorageSize(qint64 jsonBytes, qint64 externalImageBytes) {
    if (jsonBytes < 0 || jsonBytes > MaxProjectFileBytes)
        fail(tr("项目不能超过 96 MiB，未保存当前修改。请缩小图片或减少批注和分块后重试"));
    if (externalImageBytes < 0 || externalImageBytes > MaxImageFileBytes)
        fail(tr("配套原图不能超过 48 MiB，请缩小图片后重试"));
}
static QJsonDocument projectDocument(const Document &doc, bool embed) {
    // Reject an oversized embedded image before allocating its Base64 representation.
    qint64 imageBytes = 0;
    for (const auto &layer : doc.embeddedImages) imageBytes += ((qint64(layer.bytes.size()) + 2) / 3) * 4;
    if (embed) imageBytes += ((qint64(doc.png.size()) + 2) / 3) * 4;
    validateProjectStorageSize(imageBytes, embed ? 0 : doc.png.size());
    return QJsonDocument(documentObject(doc, embed, true));
}
QJsonObject embeddedProjectObject(const Document &doc) {
    const auto project = projectDocument(doc, true);
    validateProjectStorageSize(project.toJson(QJsonDocument::Indented).size());
    return project.object();
}
QByteArray serializeDocument(const Document &doc, bool embed) {
    auto bytes = projectDocument(doc, embed).toJson(QJsonDocument::Indented);
    validateProjectStorageSize(bytes.size());
    return bytes;
}
static void exactKeys(const QJsonObject &o, const QStringList &keys) {
    if (o.size() != keys.size())
        fail(tr("项目字段缺失或包含未知字段"));
    for (const auto &k : keys)
        if (!o.contains(k))
            fail(tr("项目缺少字段：%1").arg(k));
}

namespace {
QRectF embeddedRect(const QJsonValue &value, QSizeF bounds, bool placement = false) {
    const auto rect = floatingJsonRect(value.toObject());
    // A rotated image can straddle a crop boundary without changing its local frame.
    const int overhang = placement ? MaxImageSide : 0;
    if (rect.left() < -overhang - 1e-8 || rect.top() < -overhang - 1e-8 ||
        rect.right() > bounds.width() + overhang + 1e-8 || rect.bottom() > bounds.height() + overhang + 1e-8 ||
        rect.width() > MaxImageSide + 1e-8 || rect.height() > MaxImageSide + 1e-8)
        fail(tr("嵌入图片的格式、位置或大小无效。"));
    return rect;
}

QSize embeddedSize(const QJsonObject &value) {
    const QSize size(integer(value["naturalWidth"]), integer(value["naturalHeight"]));
    if (size.isEmpty() || size.width() > MaxImageSide || size.height() > MaxImageSide ||
        qint64(size.width()) * size.height() > MaxPixels)
        fail(tr("嵌入图片的格式、位置或大小无效。"));
    return size;
}

double normalizeRotation(double angle) {
    const double rounded = std::floor(std::fmod(angle, 360.0) * 100 + 0.5) / 100;
    return rounded > 180 ? rounded - 360 : rounded <= -180 ? rounded + 360 : rounded;
}

double embeddedRotation(const QJsonValue &value) {
    if (value.isUndefined()) return 0;
    const double angle = value.toDouble();
    if (!value.isDouble() || !std::isfinite(angle) || angle <= -180 || angle > 180)
        fail(tr("嵌入图片的格式、位置或大小无效。"));
    return normalizeRotation(angle);
}

void validateEmbeddedIdentity(const QJsonObject &value, QSet<QString> &ids) {
    const auto id = value["id"].toString(), name = value["name"].toString();
    const auto sourcePath = value["sourcePath"].toString();
    if (id.trimmed().isEmpty() || id.size() > 128 || ids.contains(id) ||
        name.trimmed().isEmpty() || name.size() > 255 || name.contains(QChar::Null) ||
        (value.contains("sourcePath") && (sourcePath.trimmed().isEmpty() || sourcePath.size() > 4096 ||
                                          sourcePath.contains(QChar::Null))))
        fail(tr("嵌入图片的格式、位置或大小无效。"));
    ids.insert(id);
}

QJsonObject embeddedMetadata(const EmbeddedImage &layer) {
    QJsonObject value{{"id", layer.id}, {"name", layer.name},
                      {"naturalWidth", layer.image.width()}, {"naturalHeight", layer.image.height()},
                      {"rect", floatingRectJson(layer.rect)}};
    if (!layer.sourcePath.isEmpty()) value.insert("sourcePath", layer.sourcePath);
    if (const double rotation = normalizeRotation(layer.rotation); rotation != 0) value.insert("rotation", rotation);
    return value;
}

QJsonObject embeddedImageForFeedback(const EmbeddedImage &layer, QSize canvas) {
    auto value = embeddedMetadata(layer);
    value.remove("id");
    value.remove("rect");
    const auto &rect = layer.rect;
    const double w = canvas.width(), h = canvas.height();
    value.insert("relativeRect", QJsonObject{{"x1", rect.left() / w}, {"y1", rect.top() / h},
                                             {"x2", rect.right() / w}, {"y2", rect.bottom() / h}});
    return value;
}

void validateEmbeddedObject(const QJsonValue &value, QSize canvas) {
    const auto image = value.toObject();
    QStringList fields{"name", "naturalWidth", "naturalHeight", "relativeRect"};
    if (image.contains("sourcePath")) fields.append("sourcePath");
    if (image.contains("rotation")) fields.append("rotation");
    exactKeys(image, fields);
    const auto relative = floatingJsonRect(image["relativeRect"].toObject());
    auto legacy = image;
    legacy.insert("id", "image");
    legacy.insert("rect", floatingRectJson(QRectF(relative.x() * canvas.width(), relative.y() * canvas.height(),
                                                  relative.width() * canvas.width(), relative.height() * canvas.height())));
    validateEmbeddedFeedback(QJsonArray{legacy}, canvas);
}

void validateEmbeddedFeedback(const QJsonValue &value, QSize canvas) {
    const auto layers = value.toArray();
    if (canvas.isEmpty() || layers.isEmpty() || layers.size() > MaxEmbeddedImages)
        fail(tr("嵌入图片的格式、位置或大小无效。"));
    QSet<QString> ids;
    for (const auto &item : layers) {
        const auto layer = item.toObject();
        QStringList fields{"id", "name", "naturalWidth", "naturalHeight", "rect", "relativeRect"};
        if (layer.contains("sourcePath")) fields.append("sourcePath");
        if (layer.contains("rotation")) fields.append("rotation");
        exactKeys(layer, fields);
        validateEmbeddedIdentity(layer, ids);
        embeddedSize(layer);
        embeddedRotation(layer["rotation"]);
        const auto rect = embeddedRect(layer["rect"], canvas, true);
        const auto relative = floatingJsonRect(layer["relativeRect"].toObject());
        if (std::abs(rect.left() / canvas.width() - relative.left()) > 1e-8 ||
            std::abs(rect.right() / canvas.width() - relative.right()) > 1e-8 ||
            std::abs(rect.top() / canvas.height() - relative.top()) > 1e-8 ||
            std::abs(rect.bottom() / canvas.height() - relative.bottom()) > 1e-8)
            fail(tr("嵌入图片的格式、位置或大小无效。"));
    }
}

} // namespace

QTransform embeddedImageTransform(const EmbeddedImage &layer) {
    QTransform transform;
    const auto center = layer.rect.center();
    transform.translate(center.x(), center.y());
    transform.rotate(normalizeRotation(layer.rotation));
    return transform.translate(-center.x(), -center.y());
}

QRect embeddedAnnotationRect(const EmbeddedImage &layer, const QRect &canvas) {
    const auto bounds = embeddedImageTransform(layer).mapRect(layer.rect);
    const auto snap = [](double n) { return std::abs(n - std::round(n)) < 1e-8 ? std::round(n) : n; };
    return QRectF(QPointF(snap(bounds.left()), snap(bounds.top())),
                  QPointF(snap(bounds.right()), snap(bounds.bottom()))).toAlignedRect().intersected(canvas);
}

void synchronizeEmbeddedImageNotes(Document &doc) {
    QSet<QString> linked;
    for (auto &note : doc.notes) {
        if (note.embeddedImageId.isEmpty()) continue;
        const auto layer = std::find_if(doc.embeddedImages.cbegin(), doc.embeddedImages.cend(),
            [&note](const EmbeddedImage &image) { return image.id == note.embeddedImageId; });
        if (layer == doc.embeddedImages.cend() || linked.contains(note.embeddedImageId) ||
            note.isPoint || note.isGlobal || note.movementSource || note.parent || !note.recognizedText.isEmpty())
            fail(tr("嵌入图片的格式、位置或大小无效。"));
        linked.insert(note.embeddedImageId);
        note.rect = embeddedAnnotationRect(*layer, doc.image.rect());
    }
    for (const auto &layer : doc.embeddedImages) {
        if (linked.contains(layer.id)) continue;
        Note note;
        note.isPoint = false;
        note.embeddedImageId = layer.id;
        note.rect = embeddedAnnotationRect(layer, doc.image.rect());
        doc.notes.append(note);
    }
}

QJsonArray embeddedImagesForProject(const Document &doc) {
    QJsonArray result;
    for (const auto &layer : doc.embeddedImages) {
        auto value = embeddedMetadata(layer);
        if (!layer.sourceRect.isNull()) value.insert("sourceRect", floatingRectJson(layer.sourceRect));
        value.insert("mimeType", layer.mimeType);
        value.insert("dataUrl", "data:" + layer.mimeType + ";base64," + QString::fromLatin1(layer.bytes.toBase64()));
        result.append(value);
    }
    return result;
}

QVector<EmbeddedImage> readEmbeddedImages(const QJsonValue &value, QSize canvas) {
    if (value.isUndefined()) return {};
    const auto layers = value.toArray();
    if (layers.isEmpty() || layers.size() > MaxEmbeddedImages)
        fail(tr("嵌入图片的格式、位置或大小无效。"));
    QSet<QString> ids;
    QVector<EmbeddedImage> result;
    qint64 totalBytes = 0;
    for (const auto &item : layers) {
        const auto layer = item.toObject();
        QStringList fields{"id", "name", "naturalWidth", "naturalHeight", "rect", "mimeType", "dataUrl"};
        for (const auto &field : {"sourcePath", "sourceRect", "rotation"}) if (layer.contains(field)) fields.append(field);
        exactKeys(layer, fields);
        validateEmbeddedIdentity(layer, ids);
        const auto size = embeddedSize(layer);
        const auto mime = layer["mimeType"].toString();
        const auto data = layer["dataUrl"].toString();
        totalBytes += data.size();
        validateProjectStorageSize(totalBytes);
        if (mime.isEmpty()) fail(tr("嵌入图片的格式、位置或大小无效。"));
        const auto rect = embeddedRect(layer["rect"], canvas, true);
        const auto sourceRect = layer.contains("sourceRect") ? embeddedRect(layer["sourceRect"], size) : QRectF{};
        const auto rotation = embeddedRotation(layer["rotation"]);
        auto bytes = embeddedFeedbackBytes(data, mime);
        auto image = decodeFeedbackBytes(bytes, mime, size);
        result.append({layer["id"].toString(), layer["name"].toString(), layer["sourcePath"].toString(),
                       rect, sourceRect, std::move(image), mime, std::move(bytes), rotation});
    }
    return result;
}

void paintEmbeddedImage(QPainter &painter, const EmbeddedImage &layer) {
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (layer.rotation != 0) painter.setWorldTransform(embeddedImageTransform(layer), true);
    painter.drawImage(layer.rect, layer.image,
                      layer.sourceRect.isNull() ? QRectF(layer.image.rect()) : layer.sourceRect);
    painter.restore();
}

QImage renderDocumentResult(const Document &doc) {
    QImage result = doc.layout ? renderLayout(doc.image, *doc.layout) : doc.image;
    if (!doc.embeddedImages.isEmpty()) {
        QPainter painter(&result);
        for (const auto &layer : doc.embeddedImages) paintEmbeddedImage(painter, layer);
    }
    return result;
}
// Convert only after validating the v3/v4 discriminated shape and derived arithmetic.
// The existing importer remains the single layout/numbering implementation.
static QJsonObject feedbackForImport(QJsonObject feedback) {
    const auto version = feedback.value("schemaVersion").toString();
    if (version != FeedbackSchemaVersion && version != "feedback-minimal-3")
        return feedback;
    if (!feedback["objects"].isArray() || feedback["objects"].toArray().size() > MaxNotes + MaxLayoutMovements)
        fail(tr("对象列表格式或数量不正确"));
    // Children are exported nested under their moved component. Flatten them here
    // so the single importer below keeps owning numbering and layout reconstruction.
    QJsonArray flattened;
    QVector<QPair<QJsonObject, QJsonValue>> pending;
    for (const auto &value : feedback["objects"].toArray())
        pending.append({value.toObject(), QJsonValue(QJsonValue::Undefined)});
    while (!pending.isEmpty()) {
        const auto item = pending.takeFirst();
        QJsonObject object = item.first;
        // These are private flattening fields, never part of incoming feedback.
        if (object.contains("parent") || object.contains("moved")) fail(tr("对象格式不正确"));
        QJsonArray children;
        if (object.contains("children")) {
            if (version != FeedbackSchemaVersion) fail(tr("不支持这个反馈版本"));
            if (!object["children"].isArray() || object["children"].toArray().isEmpty())
                fail(tr("子批注格式不正确"));
            if (object["kind"] != "region" || object.contains("embeddedImage")) fail(tr("只有框选区域可以拥有子批注"));
            children = object["children"].toArray();
            object.remove("children");
        }
        if (!item.second.isUndefined()) {
            if (object.value("source").isNull()) fail(tr("全局批注不能作为子批注"));
            object.insert("parent", item.second);
        }
        flattened.append(object);
        for (const auto &child : children) {
            if (!child.isObject()) fail(tr("子批注格式不正确"));
            pending.append({child.toObject(), object.value("source")});
        }
    }
    if (flattened.size() > MaxNotes + MaxLayoutMovements)
        fail(tr("对象列表格式或数量不正确"));
    QJsonArray objects;
    for (const auto &value : flattened) {
        if (!value.isObject()) fail(tr("对象格式不正确"));
        auto object = value.toObject();
        QStringList fields{"kind", "annotations"};
        for (const auto &key : {"id", "recognizedText", "ocrtext", "movements", "movement", "parent"}) if (object.contains(key)) fields.append(key);
        if (object.contains("ocrtext") && object.contains("recognizedText")) fail(tr("识别文字字段不正确"));
        const bool singleMovement = object.contains("movement");
        if (singleMovement && (object.contains("movements") || object.contains("result") || !object["movement"].isObject()))
            fail(tr("移动格式不正确"));
        if (object.contains("movements") && !object["movements"].isArray()) fail(tr("移动格式不正确"));
        const auto movements = singleMovement
            ? QJsonArray{QJsonObject{{"to", object["movement"].toObject()["rect"]}}}
            : object.value("movements").toArray();
        const auto kind = object["kind"].toString();
        if (object.contains("embeddedImage")) {
            if (version != FeedbackSchemaVersion || kind != "region" || singleMovement ||
                object.contains("movements") || object.contains("parent") ||
                object.contains("recognizedText") || object.contains("ocrtext"))
                fail(tr("嵌入图片的格式、位置或大小无效。"));
            fields.append("embeddedImage");
        }
        if (kind == "region") {
            fields.append("source");
            const auto source = floatingJsonRect(object["source"].toObject());
            if (source.width() <= 1e-7 || source.height() <= 1e-7) fail(tr("对象源区域尺寸不正确"));
            if (!movements.isEmpty()) {
                if (!singleMovement) fields.append("result");
                const auto resultValue = object.value(singleMovement ? "movement" : "result");
                if (!resultValue.isObject()) fail(tr("移动格式不正确"));
                const auto result = resultValue.toObject();
                QStringList resultFields{"rect", "dx", "dy"};
                for (const auto &key : {"scaleX", "scaleY"}) if (result.contains(key)) resultFields.append(key);
                exactKeys(result, resultFields);
                const auto destination = movements.last().toObject()["to"].toObject();
                floatingJsonRect(destination);
                const auto expected = movementResult(object["source"].toObject(), destination, false);
                if (!result["rect"].isObject()) fail(tr("移动格式不正确"));
                const auto rect = result["rect"].toObject();
                exactKeys(rect, {"x1", "y1", "x2", "y2"});
                const auto close = [](QJsonValue actual, double wanted) {
                    return actual.isDouble() && std::isfinite(actual.toDouble()) &&
                        std::abs(actual.toDouble() - wanted) <= std::max(1e-7, std::abs(wanted) * 1e-9);
                };
                for (const auto &key : {"x1", "y1", "x2", "y2"})
                    if (!close(rect[key], destination[key].toDouble())) fail(tr("移动格式不正确"));
                for (const auto &key : {"dx", "dy"})
                    if (!close(result[key], expected[key].toDouble())) fail(tr("移动格式不正确"));
                for (const auto &key : {"scaleX", "scaleY"}) {
                    const auto raw = expected[key].toDouble(), rounded = feedbackScale(raw);
                    if (result.contains(key) ? !close(result[key], raw) && !close(result[key], rounded) : rounded != 1)
                        fail(tr("移动格式不正确"));
                }
            }
        } else if (kind == "point") {
            fields.append("point");
            if (!object["point"].isObject()) fail(tr("点标注格式不正确"));
            const auto point = object["point"].toObject();
            exactKeys(point, {"x", "y"});
            const auto validCoordinate = [](const QJsonValue &value) {
                return value.isDouble() && std::isfinite(value.toDouble()) &&
                    std::floor(value.toDouble()) == value.toDouble() && value.toDouble() >= 0 &&
                    value.toDouble() <= 32767;
            };
            if (!validCoordinate(point["x"]) || !validCoordinate(point["y"]))
                fail(tr("点标注格式不正确"));
        } else if (kind != "global") {
            fail(tr("批注类型不正确"));
        }
        if (object.contains("parent")) {
            if (kind != "region" || !object["parent"].isObject()) fail(tr("子批注格式不正确"));
            floatingJsonRect(object["parent"].toObject());
        }
        exactKeys(object, fields);
        if (kind != "region" && !movements.isEmpty())
            fail(tr(kind == "global" ? "全局批注不能关联移动" : "点标注不能关联移动"));
        if (kind == "global" && (object.contains("recognizedText") || object.contains("ocrtext"))) fail(tr("全局批注不能包含识别文字"));
        if (object.contains("ocrtext")) {
            // Keep editable project storage independent from the compact export.
            // "imported" records provenance without inventing an OCR engine.
            QJsonObject text{{"text", object.take("ocrtext")}, {"engine", "imported"}};
            validateRecognizedText(text);
            object.insert("recognizedText", text);
        }
        if (kind == "point") {
            const auto point = object.take("point").toObject();
            object.insert("source", QJsonObject{{"x1", point["x"]}, {"y1", point["y"]},
                                               {"x2", point["x"]}, {"y2", point["y"]}});
        } else if (kind == "global") object.insert("source", QJsonValue::Null);
        object.insert("movements", movements);
        // Nested children make the flattened list longer than the incoming
        // "objects" array, so remember per object whether it arrived with the
        // compact "movement" field instead of re-reading the original array.
        if (singleMovement) object.insert("moved", true);
        object.remove("kind"); object.remove("result"); object.remove("movement"); objects.append(object);
    }
    feedback.insert("objects", objects);
    return feedback;
}
static void feedbackFields(const QJsonObject &feedback) {
    // Two accepted shapes: the object-oriented format ("objects") and the legacy
    // action-oriented format ("annotations" + "changes"). Both optionally carry
    // an "annotationSpace": "result" tag and an embedded "image" data URL.
    QStringList fields;
    if (feedback.contains("schemaVersion")) {
        // v3 predates child annotations, v4 adds them; both use the same object
        // shape, so each version is only distinguished by its own schema id.
        const auto version = feedback["schemaVersion"].toString();
        const bool previous = version == "feedback-minimal-2";
        const auto schemaId = previous                      ? "urn:edithere:feedback-minimal:2"
                              : version == "feedback-minimal-3" ? "urn:edithere:feedback-minimal:3"
                                                                : FeedbackSchemaId;
        if (!previous && version != "feedback-minimal-3" && version != FeedbackSchemaVersion)
            fail(tr("不支持这个反馈版本"));
        fields.append({"schemaVersion", "tool"});
        if (feedback.contains("exportedAt") || version != FeedbackSchemaVersion) fields.append("exportedAt");
        if (feedback.contains("$schema")) fields.append("$schema");
        if (((previous || feedback.contains("$schema")) && feedback["$schema"] != schemaId) ||
            !feedback.contains("objects") || feedback["annotationSpace"] != "result" ||
            !feedback["tool"].isObject())
            fail(tr("反馈元数据格式不正确"));
        const auto tool = feedback["tool"].toObject();
        exactKeys(tool, {"name", "version"});
        if (tool["name"] != "EditHere" || !tool["version"].isString() ||
            tool["version"].toString().trimmed().isEmpty() || tool["version"].toString().size() > 100)
            fail(tr("反馈工具信息不正确"));
        const auto exportedAt = feedback["exportedAt"].toString();
        static const QRegularExpression timezone("(?:Z|[+-]\\d{2}:\\d{2})$");
        if ((feedback.contains("exportedAt") || version != FeedbackSchemaVersion) && (!QDateTime::fromString(exportedAt, Qt::ISODateWithMs).isValid() ||
            !timezone.match(exportedAt).hasMatch()))
            fail(tr("反馈导出日期必须是带时区的 ISO 8601 日期"));
    }
    if (feedback.contains("objects"))
        fields.append("objects");
    else
        fields.append("annotations"), fields.append("changes");
    if (feedback.contains("capture")) {
        if (!feedback.contains("schemaVersion")) fail(tr("采集上下文需要当前反馈格式"));
        if (!feedback["capture"].isObject()) fail(tr("采集上下文必须是对象"));
        validateCaptureContext(feedback["capture"].toObject()); fields.append("capture");
    }
    if (feedback.contains("annotationSpace")) {
        if (feedback["annotationSpace"] != "result")
            fail(tr("批注坐标空间不正确"));
        fields.append("annotationSpace");
        if (feedback.contains("image"))
            fields.append("image");
    }
    if (feedback.contains("embeddedImages")) {
        if (feedback["schemaVersion"] != FeedbackSchemaVersion || !feedback["image"].isObject())
            fail(tr("嵌入图片的格式、位置或大小无效。"));
        const auto image = feedback["image"].toObject();
        validateEmbeddedFeedback(feedback["embeddedImages"], QSize(integer(image["width"]), integer(image["height"])));
        fields.append("embeddedImages");
    }
    exactKeys(feedback, fields);
}
static QByteArray feedbackPng(const QJsonValue &value) {
    const QString prefix = value.toString().startsWith("data:image/jpeg;base64,") ? "data:image/jpeg;base64," : "data:image/png;base64,";
    if (!value.isString())
        fail(tr("内嵌图片必须是支持的图片 data URL"));
    const QString data = value.toString();
    if (!data.startsWith(prefix))
        fail(tr("内嵌图片必须是支持的图片 data URL"));
    const qint64 encodedSize = data.size() - prefix.size();
    if (encodedSize <= 0 || encodedSize > ((MaxImageFileBytes + 2) / 3) * 4)
        fail(tr("内嵌原图不能超过 48 MiB"));
    const QByteArray encoded = data.mid(prefix.size()).toLatin1();
    auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.toBase64() != encoded)
        fail(tr("原图 Base64 不正确"));
    validateProjectStorageSize(0, decoded.decoded.size());
    if(prefix.contains("jpeg") != decoded.decoded.startsWith(QByteArray::fromHex("ffd8ff")))
        fail(tr("内嵌图片类型与编码不一致"));
    return decoded.decoded;
}
static QImage readFeedbackPng(QByteArray &png) {
    if(png.startsWith(QByteArray::fromHex("ffd8ff"))) {
        QBuffer buffer(&png); buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer,"JPEG");
        const QSize size=reader.size();
        if(!size.isValid() || size.width()>32767 || size.height()>32767 || qint64(size.width())*size.height()>MaxPixels)
            fail(tr("内嵌图片尺寸超出限制"));
        auto image=reader.read();
        if(image.isNull() || image.size()!=size) fail(tr("内嵌图片无法读取"));
        QByteArray lossless; QBuffer output(&lossless); output.open(QIODevice::WriteOnly);
        if(!image.save(&output,"PNG")) fail(tr("图片转换失败"));
        png=lossless;
        return image;
    }
    if (png.size() < 33 || !png.startsWith(QByteArray::fromHex("89504e470d0a1a0a0000000d49484452")))
        fail(tr("内嵌原图不是有效的 PNG"));
    const auto *header = reinterpret_cast<const uchar *>(png.constData());
    const quint32 width = qFromBigEndian<quint32>(header + 16);
    const quint32 height = qFromBigEndian<quint32>(header + 20);
    if (!width || !height || width > 32767 || height > 32767 || quint64(width) * height > MaxPixels)
        fail(tr("内嵌原图尺寸超出限制"));
    QBuffer buffer(&png);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "PNG");
    const QSize size{int(width), int(height)};
    if (reader.size() != size)
        fail(tr("内嵌原图尺寸不正确"));
    auto image = reader.read();
    if (image.isNull() || image.size() != size)
        fail(tr("内嵌原图无法读取"));
    return image;
}
static QJsonObject feedbackImageInfo(const QJsonValue &value) {
    if (!value.isObject()) fail(tr("原图信息必须是对象"));
    const auto info = value.toObject();
    const QString mode = info["mode"].toString();
    QStringList fields{"mode", "mimeType", "width", "height", "devicePixelRatio", "sha256"};
    if (mode == "file") fields.append("file");
    else if (mode == "embedded") fields.append("dataUrl");
    else if (mode != "none") fail(tr("不支持这个原图模式"));
    if (info.contains("preview")) fields.append("preview");
    exactKeys(info, fields);
    const auto mime = info["mimeType"].toString();
    if (!QStringList{"image/png", "image/jpeg", "image/webp", "image/gif", "image/bmp"}.contains(mime)) fail(tr("不支持这个原图类型"));
    const int width = integer(info["width"]), height = integer(info["height"]);
    if (width <= 0 || height <= 0 || width > 32767 || height > 32767 || qint64(width) * height > MaxPixels)
        fail(tr("原图尺寸超出限制"));
    const auto ratio = info["devicePixelRatio"];
    if (!ratio.isNull() && (!ratio.isDouble() || !std::isfinite(ratio.toDouble()) || ratio.toDouble() <= 0))
        fail(tr("原图缩放比例不正确"));
    static const QRegularExpression hash("^[0-9a-fA-F]{64}$");
    if (!info["sha256"].isString() || !hash.match(info["sha256"].toString()).hasMatch()) fail(tr("原图校验值格式不正确"));
    if (mode == "file" && (!info["file"].isString() || !safeFeedbackImageName(info["file"].toString()) ||
        (mime == "image/jpeg" ? !(info["file"].toString().endsWith(".jpg", Qt::CaseInsensitive) || info["file"].toString().endsWith(".jpeg", Qt::CaseInsensitive))
          : !info["file"].toString().endsWith("." + mime.mid(6), Qt::CaseInsensitive))))
        fail(tr("原图必须使用同目录的图片文件名"));
    if (info.contains("preview") && (!info["preview"].isString() || !safeFeedbackImageName(info["preview"].toString()) ||
        !(info["preview"].toString().endsWith(".annotated.png", Qt::CaseInsensitive) ||
          info["preview"].toString().endsWith(".annotated.jpg", Qt::CaseInsensitive)))) fail(tr("标注示意图文件名不正确"));
    if (mode == "embedded" && !info["dataUrl"].isString()) fail(tr("内嵌图片必须是支持的图片 data URL"));
    return info;
}
static QString feedbackImageMime(const QByteArray &bytes) {
    if (bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))) return "image/png";
    if (bytes.startsWith(QByteArray::fromHex("ffd8ff"))) return "image/jpeg";
    if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") return "image/webp";
    if (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a")) return "image/gif";
    if (bytes.startsWith("BM")) return "image/bmp";
    fail(tr("不支持这个原图编码"));
    return {};
}
static QImage decodeFeedbackBytes(const QByteArray &bytes, const QString &expectedMime, QSize expectedSize) {
    if (bytes.size() <= 0 || bytes.size() > MaxImageFileBytes) fail(tr("原图不能超过 48 MiB"));
    const auto mime = feedbackImageMime(bytes);
    if (!expectedMime.isEmpty() && mime != expectedMime) fail(tr("嵌入图片的格式、位置或大小无效。"));
    QBuffer buffer; buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, mime.mid(6).toLatin1()); reader.setAutoTransform(false);
    const QSize size = reader.size();
    if (size.isEmpty() || size.width() > MaxImageSide || size.height() > MaxImageSide || qint64(size.width()) * size.height() > MaxPixels)
        fail(tr("原图尺寸超出限制"));
    if (expectedSize.isValid() && size != expectedSize) fail(tr("嵌入图片的格式、位置或大小无效。"));
    const QImage image = reader.read();
    if (image.isNull() || image.size() != size) fail(tr("无法读取反馈原图"));
    return image;
}
static QByteArray embeddedFeedbackBytes(const QString &dataUrl, const QString &mime) {
    const QString prefix = "data:" + mime + ";base64,";
    if (!dataUrl.startsWith(prefix) || dataUrl.size() - prefix.size() > ((MaxImageFileBytes + 2) / 3) * 4)
        fail(tr("原图 data URL 类型或大小不正确"));
    const auto encoded = dataUrl.mid(prefix.size()).toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.isEmpty() || decoded.decoded.toBase64() != encoded) fail(tr("原图 Base64 不正确"));
    return decoded.decoded;
}
static void verifyFeedbackImage(const QJsonObject &info, const QByteArray &bytes, const QImage &image) {
    if (feedbackImageMime(bytes) != info["mimeType"].toString() || bytes.size() > MaxImageFileBytes ||
        QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()) != info["sha256"].toString().toLower())
        fail(tr("原图校验不一致，无法保证标注位置"));
    if (image.size() != QSize(info["width"].toInt(), info["height"].toInt())) fail(tr("原图尺寸与反馈不一致"));
}
Document loadFeedback(const QJsonObject &input, const QImage &original, const QByteArray &originalBytes) {
    const auto feedback = feedbackForImport(input);
    feedbackFields(feedback);
    QImage image = original;
    QByteArray png;
    if (feedback.contains("image")) {
        const auto value = feedback["image"];
        if (value.isString()) {
            png = feedbackPng(value);
            image = readFeedbackPng(png);
        } else {
            const auto info = feedbackImageInfo(value);
            if (info["mode"] == "embedded") {
                const QByteArray encoded = embeddedFeedbackBytes(info["dataUrl"].toString(), info["mimeType"].toString());
                image = decodeFeedbackBytes(encoded);
                verifyFeedbackImage(info, encoded, image);
                png = info["mimeType"] == "image/png" ? encoded : encodePng(image);
            } else {
                if (image.isNull()) fail(tr("此反馈未内嵌原图，请同时提供对应原图"));
                if (originalBytes.isEmpty()) png = encodePng(image);
                verifyFeedbackImage(info, originalBytes.isEmpty() ? png : originalBytes, image);
            }
        }
        if (!original.isNull() && image.cacheKey() != original.cacheKey() &&
            image.convertToFormat(QImage::Format_ARGB32) != original.convertToFormat(QImage::Format_ARGB32))
            fail(tr("内嵌原图与提供的图片不一致"));
    }
    auto doc = documentForImage(image, "file", tr("设计反馈"));
    doc.capture = feedback.contains("capture") ? feedback["capture"].toObject() : QJsonObject{};
    if (!doc.capture.isEmpty()) { doc.source = doc.capture["source"].toString(); doc.createdAt = doc.capture["capturedAt"].toString(); }
    if (png.isEmpty() && originalBytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))) png = originalBytes;
    doc.png = png.isEmpty() ? encodePng(originalBytes.isEmpty() ? doc.image : image) : std::move(png);
    if (feedback.contains("objects")) {
        // Object-oriented format. Each entry describes a source region (or a null
        // source for global feedback) together with its movements and text notes.
        if (!feedback["objects"].isArray() ||
            feedback["objects"].toArray().size() > MaxNotes + MaxLayoutMovements)
            fail(tr("对象列表格式或数量不正确"));
        const auto objects = feedback["objects"].toArray();
        // Source rects may be zero-area (point annotations). Parse them with a
        // lenient reader so a point source does not trip the positive-size check
        // that movement destinations must satisfy.
        auto sourceRect = [](const QJsonValue &value) {
            if (!value.isObject())
                fail(tr("对象源区域格式不正确"));
            const auto o = value.toObject();
            if (o.size() != 4 || !o.contains("x1") || !o.contains("y1") ||
                !o.contains("x2") || !o.contains("y2"))
                fail(tr("对象源区域字段不正确"));
            for (const auto &key : {"x1", "y1", "x2", "y2"})
                if (!o[key].isDouble() || !std::isfinite(o[key].toDouble()) ||
                    std::abs(o[key].toDouble()) > 10000000)
                    fail(tr("对象源区域坐标不正确"));
            const QRectF rect(QPointF(o["x1"].toDouble(), o["y1"].toDouble()),
                              QPointF(o["x2"].toDouble(), o["y2"].toDouble()));
            const bool point = rect.width() == 0 && rect.height() == 0;
            if (!point && (rect.width() <= 1e-7 || rect.height() <= 1e-7))
                fail(tr("对象源区域尺寸不正确"));
            return rect;
        };
        // Build the layout by adding regions and applying movements, mirroring
        // the interactive flow. This supports nested objects (parent + child
        // with overlapping sources) that the flat change-list cannot represent.
        QVector<LayoutSequence> layoutObjects;
        qsizetype noteCount = 0, movementCount = 0;
        QSet<QString> objectIds;
        QSet<int> annotationNumbers;
        const auto fitsImage = [&](QRectF rect) {
            return rect.left() >= 0 && rect.top() >= 0 && rect.right() <= image.width() + 1e-7 &&
                   rect.bottom() <= image.height() + 1e-7;
        };
        for (const auto &value : objects) {
            if (!value.isObject())
                fail(tr("对象格式不正确"));
            const auto obj = value.toObject();
            QStringList fields{"source", "movements", "annotations"};
            if (obj.contains("moved")) fields.append("moved");
            if (obj.contains("id")) {
                fields.append("id");
                const auto id = obj["id"].toString();
                if (!obj["id"].isString() || id.trimmed().isEmpty() || id.size() > 256 ||
                    objectIds.contains(id))
                    fail(tr("对象标识不正确或重复"));
                objectIds.insert(id);
            }
            if (obj.contains("recognizedText")) {
                if (!feedback.contains("schemaVersion") || !obj["recognizedText"].isObject() || obj["source"].isNull())
                    fail(tr("识别文字需要当前区域反馈格式"));
                fields.append("recognizedText");
                validateRecognizedText(obj["recognizedText"].toObject());
            }
            if (obj.contains("parent")) fields.append("parent");
            if (obj.contains("embeddedImage")) fields.append("embeddedImage");
            exactKeys(obj, fields);
            if (!obj["movements"].isArray() || !obj["annotations"].isArray())
                fail(tr("对象移动或批注格式不正确"));
            const auto movements = obj["movements"].toArray();
            const auto annotations = obj["annotations"].toArray();
            noteCount += annotations.size();
            movementCount += movements.size();
            if (noteCount > MaxNotes || movementCount > MaxLayoutMovements)
                fail(tr("批注或移动数量超出限制"));
            for (const auto &annotation : annotations) {
                QJsonValue text = annotation;
                if (annotation.isObject()) {
                    const auto item = annotation.toObject();
                    exactKeys(item, {"number", "text"});
                    const int number = integer(item["number"]);
                    if (number <= 0 || number > MaxNotes || annotationNumbers.contains(number))
                        fail(tr("批注编号不正确或重复"));
                    annotationNumbers.insert(number);
                    text = item["text"];
                }
                if (!text.isString() || text.toString().size() > 10000)
                    fail(tr("批注文字格式不正确"));
            }
            if (obj["source"].isNull()) {
                if (!movements.isEmpty())
                    fail(tr("全局批注不能关联移动"));
                continue;
            }
            const auto source = sourceRect(obj["source"]);
            if (!fitsImage(source))
                fail(tr("对象源区域超出画布"));
            // Reserve OCR-only regions before optional movement cards consume
            // the remaining budget, regardless of object order in the file.
            if (!source.isNull() && annotations.isEmpty() && obj.contains("recognizedText") &&
                ++noteCount > MaxNotes)
                fail(tr("批注或移动数量超出限制"));
            if (obj.contains("embeddedImage")) {
                validateEmbeddedObject(obj["embeddedImage"], image.size());
                if (source.isEmpty() || source != QRectF(source.toAlignedRect()) || annotations.size() > 1 ||
                    (!annotations.isEmpty() && (!annotations.first().isObject() ||
                        annotations.first().toObject()["text"].toString().trimmed().isEmpty())))
                    fail(tr("嵌入图片的格式、位置或大小无效。"));
            }
            if (obj.contains("id") && !source.isNull() && !movements.isEmpty())
                doc.feedbackObjectIds.insert(feedbackSourceKey(source), obj["id"].toString());
            if (source.isNull()) {
                if (!movements.isEmpty())
                    fail(tr("点标注不能关联移动"));
                if (!containsPixel(QRect(QPoint(0, 0), image.size()),
                                   QPoint(qRound(source.left()), qRound(source.top()))))
                    fail(tr("点标注超出画布"));
                continue;
            }
            LayoutSequence info;
            info.source = source;
            bool changed = false;
            for (const auto &movement : movements) {
                if (!movement.isObject())
                    fail(tr("移动格式不正确"));
                const auto moveObj = movement.toObject();
                exactKeys(moveObj, {"to"});
                const auto dest = floatingJsonRect(moveObj["to"].toObject());
                if (!fitsImage(dest) || dest.width() <= 1e-7 || dest.height() <= 1e-7)
                    fail(tr("移动目标超出画布或尺寸不正确"));
                changed |= !sameMovementRect(source, dest);
                info.destinations.append(dest);
            }
            if (changed)
                layoutObjects.append(info);
        }
        if (!layoutObjects.isEmpty()) {
            doc.layout = importLayoutSequences(layoutObjects, image.size());
        }
        QVector<std::pair<int, Note>> numberedNotes;
        int implicitNumber = 1;
        qsizetype implicitSlots = MaxNotes - noteCount;
        const auto annotationText = [](const QJsonValue &annotation) {
            return annotation.isString() ? annotation.toString() : annotation.toObject()["text"].toString();
        };
        const auto appendNote = [&](Note note, const QJsonValue &annotation) {
            int number = 0;
            if (annotation.isObject()) {
                number = annotation.toObject()["number"].toInt();
            } else {
                while (annotationNumbers.contains(implicitNumber))
                    ++implicitNumber;
                number = implicitNumber++;
            }
            numberedNotes.append({number, std::move(note)});
        };
        for (qsizetype objectIndex = 0; objectIndex < objects.size(); ++objectIndex) {
            const auto obj = objects[objectIndex].toObject();
            const auto texts = obj["annotations"].toArray();
            if (obj["source"].isNull()) {
                if (!obj["movements"].toArray().isEmpty())
                    fail(tr("全局批注不能关联移动"));
                for (const auto &text : texts) {
                    Note note;
                    note.feedbackObjectId = obj["id"].toString();
                    note.isGlobal = true;
                    note.isPoint = true;
                    note.comment = annotationText(text);
                    appendNote(std::move(note), text);
                }
                continue;
            }
            const auto source = sourceRect(obj["source"]);
            const bool isPoint = source.isNull();
            const auto movements = obj["movements"].toArray();
            const bool hasMovements = !movements.isEmpty();
            const bool currentMovement = obj.value("moved").toBool();
            // Pixel rounding can remove a movement while leaving its OCR region.
            const bool ocrRegion = !isPoint && obj.contains("recognizedText");
            if (texts.isEmpty() && (ocrRegion || (hasMovements && currentMovement && implicitSlots > 0))) {
                Note note; note.feedbackObjectId = obj["id"].toString(); note.isPoint = false; note.movementSource = source;
                const auto destination = hasMovements
                    ? floatingJsonRect(movements.last().toObject()["to"].toObject()) : source;
                note.rect = destination.toAlignedRect().intersected(QRect(QPoint(0, 0), image.size()));
                note.recognizedText = obj["recognizedText"].toObject();
                if (obj.contains("parent")) { note.parent = ParentLink{floatingJsonRect(obj["parent"].toObject()), ParentState::Child}; }
                appendNote(std::move(note), QJsonValue(QString()));
                if (!ocrRegion) --implicitSlots;
            }
            for (const auto &text : texts) {
                Note note;
                note.feedbackObjectId = obj["id"].toString();
                note.recognizedText = obj["recognizedText"].toObject();
                note.comment = annotationText(text);
                if (obj.contains("parent")) {
                    note.parent = ParentLink{floatingJsonRect(obj["parent"].toObject()), ParentState::Child};
                }
                if (isPoint) {
                    note.isPoint = true;
                    note.point = QPoint(qRound(source.left()), qRound(source.top()));
                    if (!containsPixel(QRect(QPoint(0, 0), image.size()), note.point))
                        fail(tr("点标注超出画布"));
                } else if (hasMovements) {
                    note.isPoint = false;
                    note.movementSource = source;
                    const auto finalDest =
                        floatingJsonRect(movements.last().toObject()["to"].toObject());
                    note.rect = finalDest.toAlignedRect()
                                    .intersected(QRect(QPoint(0, 0), image.size()));
                    if (note.rect.isEmpty())
                        fail(tr("框选超出画布"));
                } else {
                    note.isPoint = false;
                    note.rect =
                        source.toAlignedRect().intersected(QRect(QPoint(0, 0), image.size()));
                    if (note.rect.isEmpty())
                        fail(tr("框选超出画布"));
                }
                appendNote(std::move(note), text);
            }
        }
        std::sort(numberedNotes.begin(), numberedNotes.end(), [](const auto &left, const auto &right) {
            return left.first < right.first;
        });
        for (auto &entry : numberedNotes)
            doc.notes.append(std::move(entry.second));
    } else {
        // Legacy action-oriented format: annotations reference changes by index.
        if (!feedback["annotations"].isArray() || !feedback["changes"].isArray() ||
            feedback["annotations"].toArray().size() > MaxNotes)
            fail(tr("批注或变化列表格式不正确"));
        const auto changes = feedback["changes"].toArray();
        if (!changes.isEmpty())
            doc.layout = importLayoutChanges(changes, image.size());
        for (const auto &value : feedback["annotations"].toArray()) {
            if (!value.isObject())
                fail(tr("批注格式不正确"));
            auto annotation = value.toObject();
            const bool point = annotation.contains("point");
            const bool movement = annotation.contains("change");
            const bool global = !point && !movement && !annotation.contains("rectangle");
            exactKeys(annotation, global ? QStringList{"text"} : movement ? QStringList{"change", "text"}
                                  : point ? QStringList{"point", "text"} : QStringList{"rectangle", "text"});
            if (!annotation["text"].isString())
                fail(tr("批注文字格式不正确"));
            Note note;
            note.isPoint = point;
            note.isGlobal = global;
            note.comment = annotation["text"].toString();
            if (global) {
                note.isPoint = true;
            } else if (movement) {
                const int index = integer(annotation["change"]);
                if (index < 0 || index >= changes.size())
                    fail(tr("批注关联的移动不存在"));
                const auto change = changes[index].toObject();
                note.movementSource = floatingJsonRect(change["from"].toObject());
                note.rect = floatingJsonRect(change["to"].toObject()).toAlignedRect()
                                .intersected(QRect(QPoint(0, 0), image.size()));
            } else if (point) {
                if (!annotation["point"].isObject())
                    fail(tr("点标注格式不正确"));
                const auto position = annotation["point"].toObject();
                exactKeys(position, {"x", "y"});
                note.point = {integer(position["x"]), integer(position["y"])};
            } else {
                if (!annotation["rectangle"].isObject())
                    fail(tr("框标注格式不正确"));
                note.rect = jsonRect(annotation["rectangle"].toObject());
            }
            doc.notes.append(note);
        }
    }
    validateDocument(doc);
    if (doc.layout && !feedback.contains("annotationSpace"))
        doc.notes = remapNotes(doc.notes, createLayout(image.size(), {}), *doc.layout);
    normalizeNoteParents(doc);
    validateDocument(doc);
    return doc;
}
Document loadFeedbackFile(const QJsonObject &feedback, const QString &jsonPath, const QString &legacyImageName) {
    feedbackFields(feedback);
    const QFileInfo jsonFile(jsonPath);
    const auto value = feedback.value("image");
    if (value.isObject()) {
        const auto info = feedbackImageInfo(value);
        if (info.contains("preview")) {
            const QFileInfo preview(jsonFile.dir().filePath(info["preview"].toString()));
            if (!preview.exists() || !preview.isFile() || QFileInfo(preview.canonicalFilePath()).absolutePath() != jsonFile.dir().canonicalPath())
                fail(tr("请将 JSON 与标注示意图放在同一目录"));
            QFile file(preview.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > MaxImageFileBytes) fail(tr("无法读取标注示意图"));
            const auto bytes = file.readAll();
            const auto expectedMime = preview.suffix().compare("png", Qt::CaseInsensitive) == 0 ? "image/png" : "image/jpeg";
            if (feedbackImageMime(bytes) != expectedMime) fail(tr("标注示意图文件名不正确"));
            // A preview contains a notes panel and can be larger than the source.
            decodeFeedbackBytes(bytes);
        }
    }

    if (value.isString() || value.isObject() && feedbackImageInfo(value)["mode"] == "embedded")
        return loadFeedback(feedback, {});
    const QString filename = value.isObject() && value.toObject()["mode"] == "file" ? value.toObject()["file"].toString()
        : !legacyImageName.isEmpty() ? legacyImageName : jsonFile.completeBaseName() + ".png";
    if (!safeFeedbackImageName(filename)) fail(tr("原图文件名不正确"));
    const QFileInfo source(jsonFile.dir().filePath(filename));
    const QString directory = jsonFile.dir().canonicalPath();
    if (!source.exists() || !source.isFile()) fail(tr("请将 JSON 与原图 %1 放在同一目录").arg(filename));
    if (QFileInfo(source.canonicalFilePath()).absolutePath() != directory)
        fail(tr("原图不能通过符号链接读取其他目录"));
    QFile file(source.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > MaxImageFileBytes) fail(tr("无法读取反馈原图，图片最多 48 MiB"));
    const QByteArray original = file.readAll();
    const QImage image = decodeFeedbackBytes(original);
    auto document = loadFeedback(feedback, image, original);
    document.imageFile = QFileInfo(filename).completeBaseName() + ".png";
    return document;
}
namespace {
QByteArray normalizeImageFormat(QByteArray format) {
    format = format.toLower();
    if (format == "jpg" || format == "jpe" || format == "jfif") return "jpeg";
    if (format == "tif") return "tiff";
    return format;
}

void logImageReaderError(const QImageReader &reader) {
    qWarning() << "Image reader error" << reader.error() << reader.errorString();
}

bool imageDeviceFailed(QIODevice &device) {
    const auto *file = qobject_cast<const QFileDevice *>(&device);
    return file && file->error() != QFileDevice::NoError;
}

QImage decodeImage(QImageReader &reader) {
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.width() == 0 || size.height() == 0 || (size.width() > 0 && size.height() > 0))
        checkImageSize(size);
    const auto image = reader.read();
    if (image.isNull()) logImageReaderError(reader);
    checkImage(image);
    return image;
}

bool isRawImageMime(const QString &name) {
    return name.startsWith("image/") || name == "png" || name == "jfif" ||
        name == "application/x-qt-windows-mime;value=\"png\"" ||
        name == "application/x-qt-windows-mime;value=\"jfif\"";
}

int imageFailurePriority(const std::exception_ptr &failure) {
    if (!failure) return -1;
    try {
        std::rethrow_exception(failure);
    } catch (const ImageReadError &error) {
        switch (error.kind()) {
        case ImageReadError::DimensionsExceeded:
        case ImageReadError::FileTooLarge: return 3;
        case ImageReadError::Unreadable: return 2;
        case ImageReadError::UnsupportedFormat: return 1;
        }
    } catch (const std::exception &) {
        return 0;
    }
    return 0;
}
} // namespace

QImage readImage(QIODevice &device, const QByteArray &formatHint) {
    if (!device.isReadable()) throw ImageReadError(ImageReadError::Unreadable);
    if (device.isSequential()) {
        QByteArray bytes;
        char chunk[64 * 1024];
        while (bytes.size() <= MaxImageFileBytes) {
            const auto count = device.read(chunk, qMin<qint64>(sizeof chunk, MaxImageFileBytes + 1 - bytes.size()));
            if (count < 0) throw ImageReadError(ImageReadError::Unreadable);
            if (count == 0) break;
            bytes.append(chunk, count);
        }
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        return readImage(buffer, formatHint);
    }

    const auto start = device.pos();
    const auto remaining = device.size() - start;
    if (remaining > MaxImageFileBytes) throw ImageReadError(ImageReadError::FileTooLarge);
    char firstByte;
    if (start < 0 || remaining <= 0 || device.peek(&firstByte, 1) != 1 || imageDeviceFailed(device))
        throw ImageReadError(ImageReadError::Unreadable);

    {
        QImageReader reader(&device);
        reader.setDecideFormatFromContent(true);
        if (reader.canRead()) return decodeImage(reader);
        logImageReaderError(reader);
        if (reader.error() == QImageReader::DeviceError || imageDeviceFailed(device))
            throw ImageReadError(ImageReadError::Unreadable);
    }

    const auto normalized = normalizeImageFormat(formatHint);
    for (const auto &supported : QImageReader::supportedImageFormats()) {
        if (normalizeImageFormat(supported) != normalized) continue;
        if (!device.seek(start)) throw ImageReadError(ImageReadError::Unreadable);
        QImageReader reader(&device, supported);
        if (reader.canRead()) return decodeImage(reader);
        logImageReaderError(reader);
        throw ImageReadError(ImageReadError::Unreadable);
    }
    throw ImageReadError(ImageReadError::UnsupportedFormat);
}

bool hasMimeImage(const QMimeData &mime) {
    if (mime.hasImage() || mime.hasFormat("application/x-qt-image")) return true;
    const auto formats = mime.formats();
    return std::any_of(formats.begin(), formats.end(), [](const QString &format) {
        return isRawImageMime(format.toLower());
    });
}

void retainImageFailure(std::exception_ptr &failure, std::exception_ptr candidate) {
    if (imageFailurePriority(candidate) > imageFailurePriority(failure))
        failure = std::move(candidate);
}

QImage readMimeImage(const QMimeData &mime, std::exception_ptr &failure) {
    failure = {};
    auto formats = mime.formats();
    std::stable_partition(formats.begin(), formats.end(), [](const QString &format) {
        return format.compare("image/png", Qt::CaseInsensitive) == 0;
    });
    for (const auto &format : formats) {
        const auto name = format.toLower();
        if (!isRawImageMime(name)) continue;
        QByteArray hint;
        if (name.startsWith("image/")) {
            const auto hints = QImageReader::imageFormatsForMimeType(name.toLatin1());
            if (!hints.isEmpty()) hint = hints.first();
        } else {
            hint = name.contains("png") ? "png" : "jpeg";
        }
        auto bytes = mime.data(format);
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::ReadOnly);
        try {
            auto image = readImage(buffer, hint);
            failure = {};
            return image;
        } catch (const ImageReadError &) {
            retainImageFailure(failure, std::current_exception());
        }
    }

    // Qt may synthesize this representation from the same rejected image bytes.
    if (imageFailurePriority(failure) < 3 && (mime.hasImage() || mime.hasFormat("application/x-qt-image"))) {
        try {
            const auto data = mime.imageData();
            auto image = qvariant_cast<QImage>(data);
            if (image.isNull()) image = qvariant_cast<QPixmap>(data).toImage();
            checkImage(image);
            failure = {};
            return image;
        } catch (const ImageReadError &) {
            retainImageFailure(failure, std::current_exception());
        }
    }
    return {};
}

QStringList mimeImagePaths(const QMimeData &mime) {
    QStringList paths;
    const auto formats = QImageReader::supportedImageFormats();
    for (const auto &url : mime.urls()) {
        if (!url.isLocalFile()) continue;
        const QFileInfo file(url.toLocalFile());
        const auto suffix = normalizeImageFormat(file.suffix().toLatin1());
        if (file.isFile() && std::any_of(formats.begin(), formats.end(), [&](const QByteArray &format) {
                return normalizeImageFormat(format) == suffix;
            }))
            paths.append(file.filePath());
    }
    return paths;
}

Document loadDocument(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        fail(tr("无法打开文件"));
    if (!path.endsWith(".json", Qt::CaseInsensitive) &&
        !path.endsWith(".edithere", Qt::CaseInsensitive)) {
        return fromImage(readImage(file, QFileInfo(path).suffix().toLatin1()), "file", QFileInfo(path).fileName());
    }
    if (file.size() > MaxProjectFileBytes)
        fail(tr("项目文件不能超过 96 MB"));
    QJsonParseError error;
    const auto parsed = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !parsed.isObject())
        fail(tr("JSON 格式不正确"));
    return loadDocumentObject(parsed.object(), path);
}
Document loadDocumentObject(QJsonObject root, const QString &path) {
    const QString version = root.value("schemaVersion").toString();
    if (!root.contains("schemaVersion") || version.startsWith("feedback-") ||
        root.contains("objects") || root.contains("changes")) {
        feedbackFields(root);
        auto document = loadFeedbackFile(root, path);
        document.title = QFileInfo(path).completeBaseName();
        validateDocument(document);
        return document;
    }
    const bool withEmbeddedImages = version == "3.1.0";
    const bool current = withEmbeddedImages || version == "3.0.0";
    if ((!current && !QStringList{"1.0.0", "1.1.0", "2.0.0"}.contains(version)) ||
        root["tool"] != "EditHere")
        fail(tr("不支持这个项目版本"));
    QStringList fields{"schemaVersion", "tool", "exportedAt", "capture", "annotations"};
    if (version == "2.0.0" || current)
        fields.append("layout");
    if (withEmbeddedImages) fields.append("embeddedImages");
    if (current) {
        fields.append("annotationSpace");
        if (root.contains("favorite")) {
            if (!root["favorite"].isBool()) fail(tr("项目页面收藏格式不正确"));
            fields.append("favorite");
        }
        if (root["annotationSpace"] != "result" ||
            (!root["layout"].isNull() && !root["layout"].isObject()))
            fail(tr("项目坐标或布局格式不正确"));
    }
    exactKeys(root, fields);
    if (version == "2.0.0" && !root["layout"].isObject())
        fail(tr("大爆炸项目必须包含布局对象"));
    if (!QDateTime::fromString(root["exportedAt"].toString(), Qt::ISODateWithMs).isValid())
        fail(tr("导出日期不正确"));
    if (!root["annotations"].isArray() || root["annotations"].toArray().size() > MaxNotes)
        fail(tr("批注列表格式或数量不正确"));
    const auto c = root["capture"].toObject();
    QStringList captureFields{"id", "createdAt", "source", "title", "imageFile", "width", "height", "coordinateSpace", "origin", "rectangleConvention", "screenBounds", "sha256", "pngBase64"};
    if (current) for (const auto &field : {"fileName", "windowTitle", "appName", "page", "pageSource"}) if (c.contains(field)) captureFields.append(field);
    exactKeys(c, captureFields);
    if (c["coordinateSpace"] != "image-pixels" || c["origin"] != "top-left" ||
        c["rectangleConvention"] != "top-left-inclusive-bottom-right-exclusive")
        fail(tr("项目坐标约定不兼容"));
    if (!c["title"].isString())
        fail(tr("项目标题格式不正确"));
    const int w = integer(c["width"]), h = integer(c["height"]);
    if (w <= 0 || h <= 0 || w > 32767 || h > 32767 || qint64(w) * h > MaxPixels)
        fail(tr("项目图片尺寸不正确"));
    const QString name = c["imageFile"].toString();
    if (QFileInfo(name).fileName() != name || name.contains('\\') || name.contains('/') ||
        !name.endsWith(".png", Qt::CaseInsensitive))
        fail(tr("原图文件名不正确"));
    QByteArray png;
    if (c["pngBase64"].isString()) {
        auto result = QByteArray::fromBase64Encoding(c["pngBase64"].toString().toLatin1(),
                                                     QByteArray::AbortOnBase64DecodingErrors);
        if (!result)
            fail(tr("原图 Base64 不正确"));
        png = result.decoded;
    } else if (c["pngBase64"].isNull()) {
        QFile original(QFileInfo(path).dir().filePath(name));
        if (!original.open(QIODevice::ReadOnly) || original.size() > MaxImageFileBytes)
            fail(tr("请将 JSON 与原图 %1 放在同一目录").arg(name));
        png = original.readAll();
    } else
        fail(tr("原图数据字段不正确"));
    if (!png.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ||
        QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha256).toHex()) !=
            c["sha256"].toString())
        fail(tr("原图校验不一致，无法保证标注位置"));
    QBuffer pngBuffer(&png);
    pngBuffer.open(QIODevice::ReadOnly);
    QImageReader pngReader(&pngBuffer, "PNG");
    if (pngReader.size() != QSize(w, h))
        fail(tr("原图尺寸与项目不一致"));
    QImage image = pngReader.read();
    if (image.size() != QSize(w, h))
        fail(tr("原图尺寸与项目不一致"));
    Document d = documentForImage(image, c["source"].toString(), c["title"].toString());
    if (withEmbeddedImages) d.embeddedImages = readEmbeddedImages(root.value("embeddedImages"), image.size());
    d.favorite = current && root["favorite"].toBool();
    d.png = png;
    d.id = c["id"].toString();
    d.createdAt = c["createdAt"].toString();
    d.imageFile = name;
    d.capture = {{"source", d.source}, {"capturedAt", d.createdAt}};
    for (const auto &field : {"fileName", "windowTitle", "appName", "page", "pageSource"}) if (c.contains(field)) d.capture.insert(field, c[field]);

    if (!c["screenBounds"].isNull())
        d.screenBounds = jsonRect(c["screenBounds"].toObject());
    if (!root["annotations"].isArray())
        fail(tr("批注列表格式不正确"));
    int number = 0;
    for (const auto &value : root["annotations"].toArray()) {
        auto o = value.toObject();
        QStringList noteFields{"id", "number", "kind", "point", "rectangle", "comment", "target",
                                "createdAt", "updatedAt"};
        if (current && o.contains("recognizedText"))
            noteFields.append("recognizedText");
        if (current && o.contains("movementSource"))
            noteFields.append("movementSource");
        if (withEmbeddedImages && o.contains("embeddedImageId"))
            noteFields.append("embeddedImageId");
        if (current && o.contains("parent"))
            noteFields.append("parent");
        exactKeys(o, noteFields);
        if (integer(o["number"]) != ++number)
            fail(tr("批注编号必须连续"));
        if (o["kind"] != "point" && o["kind"] != "rectangle" && !(current && o["kind"] == "global"))
            fail(tr("批注类型不正确"));
        Note n;
        n.id = o["id"].toString();
        n.isGlobal = o["kind"] == "global";
        n.isPoint = n.isGlobal || o["kind"] == "point";
        if (o.contains("embeddedImageId")) {
            n.embeddedImageId = o["embeddedImageId"].toString();
            if (n.embeddedImageId.trimmed().isEmpty()) fail(tr("嵌入图片的格式、位置或大小无效。"));
        }
        if (o.contains("movementSource")) {
            if (!o["movementSource"].isObject())
                fail(tr("关联移动区域格式不正确"));
            n.movementSource = floatingJsonRect(o["movementSource"].toObject());
        }
        if (o.contains("parent")) {
            if (!o["parent"].isObject()) fail(tr("所属组件格式不正确"));
            const auto parent = o["parent"].toObject();
            exactKeys(parent, {"source", "state"});
            ParentLink link{floatingJsonRect(parent["source"].toObject())};
            const auto state = parent["state"].toString();
            if (state == "child") link.state = ParentState::Child;
            else if (state == "unknown") link.state = ParentState::Unknown;
            else fail(tr("所属组件状态不正确"));
            n.parent = link;
        }
        if (o.contains("recognizedText")) {
            if (!o["recognizedText"].isObject()) fail(tr("识别文字格式不正确"));
            n.recognizedText = o["recognizedText"].toObject();
            validateRecognizedText(n.recognizedText, true);
        }
        n.comment = o["comment"].toString();
        n.createdAt = o["createdAt"].toString();
        n.updatedAt = o["updatedAt"].toString();
        n.target = o["target"].toObject();
        if (root["schemaVersion"] == "1.0.0" && n.target["source"] == "accessibility")
            fail(tr("辅助功能元素需要 1.1.0 格式"));
        exactKeys(n.target, {"source", "label", "controlType", "automationId", "method",
                             "originalScreenBounds", "clipped"});
        if (n.isGlobal) {
            if (!o["rectangle"].isNull() || !o["point"].isNull())
                fail(tr("全局批注不能包含坐标"));
        } else if (n.isPoint) {
            if (!o["rectangle"].isNull())
                fail(tr("点标注不能带框坐标"));
            auto p = o["point"].toObject();
            exactKeys(p, {"x", "y"});
            n.point = {integer(p["x"]), integer(p["y"])};
        } else {
            if (!o["point"].isNull())
                fail(tr("框标注不能带点坐标"));
            auto r = o["rectangle"].toObject();
            exactKeys(r, {"x1", "y1", "x2", "y2"});
            n.rect = jsonRect(r);
        }
        d.notes.append(n);
    }
    if (version == "2.0.0" || (current && root["layout"].isObject()))
        d.layout = importLayout(root["layout"].toObject(), d.image.size());
    synchronizeEmbeddedImageNotes(d);
    validateDocument(d);
    if (d.layout && !current)
        d.notes = remapNotes(d.notes, createLayout(d.image.size(), {}), *d.layout);
    normalizeNoteParents(d);
    validateDocument(d);
    return d;
}
void saveBytes(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        fail(tr("文件保存失败（%1：%2），请检查目录权限和剩余空间")
                 .arg(path, file.errorString().isEmpty() ? tr("未知原因") : file.errorString()));
}
void CandidatePicker::reset() {
    levels_.clear();
    index_ = 0;
    anchor_.reset();
}
void CandidatePicker::forget() {
    reset();
    chosen_.reset();
}
std::optional<Candidate> CandidatePicker::current() const {
    return levels_.isEmpty() ? std::nullopt : std::optional<Candidate>(levels_[index_]);
}
void CandidatePicker::update(const QVector<Candidate> &all, QPoint p, bool keep, bool preferWindow) {
    const auto previous = current();
    const bool nearby = anchor_ && (p - *anchor_).manhattanLength() <= 8;
    QVector<Candidate> candidates;
    for (const auto &candidate : all) {
        if (!containsPixel(candidate.bounds, p))
            continue;
        const bool duplicate =
            std::any_of(candidates.cbegin(), candidates.cend(),
                        [&](const Candidate &other) { return other.bounds == candidate.bounds; });
        if (!duplicate)
            candidates.append(candidate);
    }
    auto area = [](const QRect &r) { return qint64(r.width()) * r.height(); };
    // Containment of the pointer is the only hierarchy requirement. Overlapping
    // regions may describe different useful selections without containing each other.
    std::stable_sort(candidates.begin(), candidates.end(),
                     [&](const Candidate &a, const Candidate &b) { return area(a.bounds) < area(b.bounds); });
    levels_ = std::move(candidates);
    // The level the wheel left it at, when it left it at one; otherwise prefer the OS window
    // container when hovering window chrome/unprobed surfaces, or the smallest block under pointer.
    int initialIndex = 0;
    if (preferWindow && !levels_.isEmpty()) {
        for (int i = 0; i < levels_.size(); ++i) {
            if (levels_.at(i).target.value("source").toString() == QLatin1String("window")) {
                initialIndex = i;
                break;
            }
        }
    }
    index_ = chosen_ && !levels_.isEmpty()
                 ? std::clamp(*chosen_, 0, int(levels_.size()) - 1)
                 : initialIndex;
    // Staying with the block: the pointer is still inside the one on offer, so a
    // smaller one turning up underneath it is not a request to have that instead.
    // Nearby covers a hand that trembles; `keep` covers the arrow keys, which are how
    // a block already settled is fine-tuned, and a block that changes while it is being
    // fine-tuned is a block that has to be found all over again.
    if (previous && (nearby || (keep && previous->bounds.contains(p))))
        for (int i = 0; i < levels_.size(); i++)
            if (levels_[i].bounds == previous->bounds) {
                index_ = i;
                break;
            }
    if (!nearby)
        anchor_ = p;
}
void CandidatePicker::step(int d) {
    if (d == 0 || levels_.isEmpty())
        return;
    index_ = std::clamp(index_ + (d > 0 ? 1 : -1), 0, int(levels_.size()) - 1);
    // Asked for once is asked for everywhere after: the pointer moving to another part
    // of the screen is not a request for a different level.
    chosen_ = index_;
}
void CandidatePicker::toggleWindow() {
    if (levels_.size() < 2)
        return;
    int winIdx = -1;
    for (int i = 0; i < levels_.size(); ++i) {
        if (levels_.at(i).target.value("source").toString() == QLatin1String("window")) {
            winIdx = i;
            break;
        }
    }
    if (winIdx < 0)
        return;
    index_ = (index_ == winIdx) ? 0 : winIdx;
    chosen_ = index_;
}
void History::push(const QVector<Note> &n) {
    undo_.append(n);
    if (undo_.size() > 100)
        undo_.removeFirst();
    redo_.clear();
}
QVector<Note> History::undo(const QVector<Note> &n) {
    if (undo_.isEmpty())
        return n;
    redo_.append(n);
    return undo_.takeLast();
}
QVector<Note> History::redo(const QVector<Note> &n) {
    if (redo_.isEmpty())
        return n;
    undo_.append(n);
    return redo_.takeLast();
}
void History::clear() {
    undo_.clear();
    redo_.clear();
}
QImage exampleImage() {
    QImage image(1120, 720, QImage::Format_ARGB32);
    image.fill(QColor("#f4f3ee"));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(0, 0, 1120, 80, Qt::white);
    p.setPen(QColor("#35453c"));
    p.setFont(QFont(h2d::latinFontFamily(), 14));
    p.drawText(44, 48, "FIELDNOTES");
    p.setFont(QFont(h2d::latinFontFamily(), 11));
    p.drawText(878, 48, tr("探索     收藏     关于"));
    p.setFont(QFont(h2d::cjkFontFamily(), 28, QFont::DemiBold));
    p.drawText(48, 164, tr("为日常，留一点空白。"));
    p.setFont(QFont(h2d::cjkFontFamily(), 11));
    p.setPen(QColor("#788278"));
    p.drawText(48, 203, tr("点选这里，写下你希望改变的细节。"));
    p.setBrush(QColor("#456b51"));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(870, 124, 200, 48), 9, 9);
    p.setPen(Qt::white);
    p.drawText(QRect(870, 124, 200, 48), Qt::AlignCenter, tr("发现灵感  →"));
    QStringList titles{tr("林间的光"), tr("山的轮廓"), tr("慢一点的午后")};
    for (int i = 0; i < 3; i++) {
        int x = 48 + i * 348;
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(x, 268, 328, 366), 12, 12);
        p.fillRect(x + 16, 284, 296, 218, QColor("#e0e7dc"));
        p.setBrush(QColor("#456b51"));
        if (i == 0) {
            p.drawEllipse(QRectF(x + 80, 316, 160, 134));
            p.fillRect(x + 148, 421, 24, 81, QColor("#456b51"));
        } else if (i == 1)
            p.drawPolygon(QPolygonF{{qreal(x + 42), 472}, {qreal(x + 156), 310}, {qreal(x + 284), 472}});
        else {
            p.setBrush(QColor("#fcfcf9"));
            p.setPen(QPen(QColor("#97ab90"), 3));
            p.drawEllipse(QRectF(x + 63, 330, 203, 116));
        }
        p.setPen(QColor("#35453c"));
        p.setFont(QFont(h2d::cjkFontFamily(), 13));
        p.drawText(x + 22, 551, titles[i]);
        p.setPen(QColor("#929c91"));
        p.setFont(QFont(h2d::latinFontFamily(), 10));
        p.drawText(x + 22, 594, QString(tr("生活观察   /   VOL. 0%1")).arg(i + 1));
    }
    p.setPen(QColor("#8b948a"));
    p.drawText(48, 680, tr("© FIELDNOTES · 示例图片，仅用于体验批注"));
    return image;
}
QImage previewImage(const Document &input, bool canvasOnly) {
    auto doc = input;
    synchronizeEmbeddedImageNotes(doc);
    // Keep original pixels and scale the entire annotation design with the
    // source width. Paint the image before the UI transform so fractional
    // scale factors never shift its pixel grid.
    const int imageWidth = canvasOnly ? doc.image.width() : std::max(960, doc.image.width());
    const double imageScale = double(imageWidth) / doc.image.width();
    const double uiScale = double(std::max(960, imageWidth)) / 960;
    const int margin = canvasOnly ? 0 : qRound(24 * uiScale);
    const double scaledHeight = doc.image.height() * imageScale;
    if (scaledHeight > 32767 - margin * 2) fail(tr("预览图片过大，请保存项目"));
    const int imageHeight = std::max(1, qRound(scaledHeight));
    QFont font(h2d::cjkFontFamily(), 11);
    QFontMetrics fm(font);
    QVector<int> heights;
    int total = 76;
    if (!canvasOnly) for (const auto &n : doc.notes) {
        int h = std::max(
            110, fm.boundingRect(QRect(0, 0, 282, 100000), Qt::TextWordWrap, n.comment).height() + 72);
        heights.append(h);
        total += h + 12;
    }
    const double notesHeight = (total + 24) * uiScale;
    if (notesHeight > 32767) fail(tr("预览图片过大，请保存项目"));
    int width = canvasOnly ? imageWidth : imageWidth + qRound(408 * uiScale),
        height = canvasOnly ? imageHeight : std::max(imageHeight + margin * 2, qCeil(notesHeight));
    if (qint64(width) * height > MaxPixels || width > 32767 || height > 32767)
        fail(tr("预览图片过大，请保存项目"));
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(QColor("#f5f5f7"));
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRectF(margin, margin, imageWidth, imageHeight), renderDocumentResult(doc));
    p.scale(uiScale, uiScale);
    const double markerScale = imageScale / uiScale;
    const QPointF imageOrigin(double(margin) / uiScale, double(margin) / uiScale);
    const auto markers = doc.layout ? movementMarkers(*doc.layout, doc.notes) : QVector<MovementMarker>{};
    for (const auto &marker : markers) {
        const auto trajectory = movementMarkerLine(marker);
        const auto from = trajectory.p1() * markerScale + imageOrigin;
        const auto to = trajectory.p2() * markerScale + imageOrigin;
        const QLineF line(from, to);
        if (line.length() <= 1e-7)
            continue;
        const auto direction = (to - from) / line.length();
        const QPointF normal(-direction.y(), direction.x());
        const double head = std::min(8.0, line.length() * 0.4);
        const QColor arrow(0, 122, 255, 95);
        p.setPen(QPen(arrow, 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(arrow);
        p.drawLine(from, to);
        p.drawEllipse(from, 2, 2);
        p.drawLine(to, to - direction * head + normal * head * 0.5);
        p.drawLine(to, to - direction * head - normal * head * 0.5);
    }
    auto badge = [&](QPointF c, int n) {
        if (canvasOnly) {
            const auto w = imageWidth / uiScale, h = imageHeight / uiScale;
            const auto inset = std::min({14.0, w / 2, h / 2});
            c = {std::clamp(c.x(), inset, w - inset), std::clamp(c.y(), inset, h - inset)};
        }
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(QColor("#007aff"));
        p.drawEllipse(c, 14, 14);
        p.setPen(Qt::white);
        p.setFont(QFont(h2d::latinFontFamily(), 10, QFont::DemiBold));
        p.drawText(QRectF(c.x() - 14, c.y() - 14, 28, 28), Qt::AlignCenter, QString::number(n));
    };
    QHash<int, QPointF> movementAnchors;
    for (const auto &marker : markers)
        if (marker.noteIndex >= 0)
            movementAnchors.insert(marker.noteIndex,
                                   movementMarkerAnchor(marker, markerScale, QSizeF(imageWidth / uiScale, imageHeight / uiScale)) + imageOrigin);
    int y = 72, i = 0;
    const double x = (imageWidth + qRound(60 * uiScale)) / uiScale;
    p.setFont(QFont(h2d::cjkFontFamily(), 13, QFont::DemiBold));
    p.setPen(QColor("#242426"));
    p.drawText(x, 44, QString(tr("批注 %1 条")).arg(doc.notes.size()));
    for (const auto &n : doc.notes) {
        const auto layer = std::find_if(doc.embeddedImages.cbegin(), doc.embeddedImages.cend(),
            [&n](const EmbeddedImage &image) { return image.id == n.embeddedImageId; });
        const bool embedded = layer != doc.embeddedImages.cend();
        if (!n.isGlobal && !n.isPoint && !embedded) {
            p.setPen(QPen(QColor("#007aff"), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(QPointF(n.rect.topLeft()) * markerScale + imageOrigin,
                             QSizeF(n.rect.size()) * markerScale));
        }
        if (embedded) {
            auto corner = embeddedImageTransform(*layer).map(layer->rect.topLeft());
            corner.setX(std::clamp(corner.x(), 0.0, double(doc.image.width() - 1)));
            corner.setY(std::clamp(corner.y(), 0.0, double(doc.image.height() - 1)));
            badge(corner * markerScale + imageOrigin, i + 1);
        } else if (!n.isGlobal)
            badge(movementAnchors.value(i, QPointF(n.isPoint ? n.point : n.rect.topLeft()) * markerScale + imageOrigin),
                  i + 1);
        if (canvasOnly) {
            ++i;
            continue;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(x, y, 324, heights[i]), 12, 12);
        badge(QPointF(x + 28, y + 26), i + 1);
        p.setPen(QColor("#85858b"));
        p.setFont(QFont(h2d::latinFontFamily(), 9));
        QString coords = n.isGlobal ? QString(tr("整体意见")) : n.isPoint ? QString("(%1, %2)").arg(n.point.x()).arg(n.point.y())
                                   : QString("(%1, %2) → (%3, %4)")
                                         .arg(n.rect.x())
                                         .arg(n.rect.y())
                                         .arg(n.rect.x() + n.rect.width())
                                         .arg(n.rect.y() + n.rect.height());
        p.drawText(x + 52, y + 31, embedded ? QFontMetrics(p.font()).elidedText(layer->name, Qt::ElideRight, 254) : coords);
        p.setPen(QColor("#242426"));
        p.setFont(font);
        p.drawText(QRectF(x + 18, y + 50, 288, heights[i] - 56), Qt::TextWordWrap, n.comment);
        y += heights[i++] + 12;
    }
    return image;
}
} // namespace h2d
