#include "spawnplannerstore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

QString SpawnPlannerStore::pathForMap(const QString &mapPath)
{
    if (mapPath.isEmpty()) return {};
    return mapPath + QStringLiteral(".spawn-planner.json");
}

bool SpawnPlannerStore::load(const QString &path, QJsonObject *data, QString *error)
{
    if (error) error->clear();
    if (!data || path.isEmpty()) {
        if (error) *error = QStringLiteral("No map sidecar path is available.");
        return false;
    }
    QFile file(path);
    if (!file.exists()) {
        *data = {};
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = parseError.error == QJsonParseError::NoError
            ? QStringLiteral("Planner sidecar must contain a JSON object.") : parseError.errorString();
        return false;
    }
    const QJsonObject object = document.object();
    const auto groups = object.value(QStringLiteral("groups"));
    const auto columns = object.value(QStringLiteral("columns"));
    const auto benchmark = object.value(QStringLiteral("benchmark"));
    if ((!groups.isUndefined() && !groups.isArray())
        || (!columns.isUndefined() && !columns.isArray())
        || (!benchmark.isUndefined() && !benchmark.isObject())) {
        if (error) *error = QStringLiteral("Planner file requires arrays for groups and columns and an object for the benchmark.");
        return false;
    }
    *data = object;
    return true;
}

bool SpawnPlannerStore::save(const QString &path, const QJsonObject &data, QString *error)
{
    if (error) error->clear();
    if (path.isEmpty()) {
        if (error) *error = QStringLiteral("Save the map before saving planner groups.");
        return false;
    }
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error) *error = QStringLiteral("Could not create the planner sidecar folder.");
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray bytes = QJsonDocument(data).toJson(QJsonDocument::Indented);
    if (file.write(bytes) != bytes.size()) {
        if (error) *error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}
