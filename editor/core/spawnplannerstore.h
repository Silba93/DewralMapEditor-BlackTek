#pragma once

#include <QJsonObject>
#include <QString>

// Small sidecar store for planner-only organization. It never edits map data.
class SpawnPlannerStore
{
public:
    static QString pathForMap(const QString &mapPath);
    static bool load(const QString &path, QJsonObject *data, QString *error = nullptr);
    static bool save(const QString &path, const QJsonObject &data, QString *error = nullptr);
};
