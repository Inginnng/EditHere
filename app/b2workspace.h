#pragma once

#include "imageset.h"
#include <variant>

namespace h2d {

struct RenderedPng {
    QImage image;
    QByteArray bytes;
};
QByteArray decodeImageBytes(const QString &encoded);
RenderedPng renderedPng(const QJsonValue &value);

struct B2Page {
    QString id;
    QString name;
    QString routeHint;
    Document document;
    QString mediaUrl;

    QJsonArray blocks() const;
    QJsonObject toJson() const;
    Document withEdits(const QJsonObject &jsPage) const;
};

enum class SnapshotPurpose { Project, Feedback };
using WorkspaceSnapshot = std::variant<Document, ImageSet>;

// The desktop owns page identity, order and original pixels. The web client
// owns the editable annotations, transforms and layers in a snapshot.
struct B2Workspace {
    QVector<B2Page> pages;
    QString activePageId;
    QString setTitle;
    QJsonArray groupNotes;
    bool imageSetProject = false;

    bool hasImageSet() const { return imageSetProject || pages.size() > 1; }
    QJsonArray pagesJson() const;
    WorkspaceSnapshot snapshot(const QJsonObject &payload, SnapshotPurpose purpose) const;
};

} // namespace h2d
