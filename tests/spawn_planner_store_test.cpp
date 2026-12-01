#include "spawnplannerstore.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir folder;
    if (!folder.isValid()) return 1;
    const QString mapPath = folder.filePath(QStringLiteral("world.otbm"));
    QFile map(mapPath);
    const QByteArray mapBytes("map fixture");
    if (!map.open(QIODevice::WriteOnly) || map.write(mapBytes) != mapBytes.size()) return 2;
    map.close();
    const QString sidecar = SpawnPlannerStore::pathForMap(mapPath);
    if (sidecar != mapPath + QStringLiteral(".spawn-planner.json")) return 3;

    const QJsonObject zone{{QStringLiteral("kind"), QStringLiteral("blacktek")},
        {QStringLiteral("source"), QStringLiteral("floor-7.toml")}, {QStringLiteral("name"), QStringLiteral("Cave")}};
    const QJsonObject group{{QStringLiteral("id"), QStringLiteral("stable-id")},
        {QStringLiteral("name"), QStringLiteral("Caves")}, {QStringLiteral("purpose"), QStringLiteral("Easy XP")},
        {QStringLiteral("members"), QJsonArray{zone}}};
    const QJsonObject benchmark{{QStringLiteral("kind"), QStringLiteral("group")},
        {QStringLiteral("id"), QStringLiteral("stable-id")}};
    const QJsonObject expected{{QStringLiteral("groups"), QJsonArray{group}},
        {QStringLiteral("benchmark"), benchmark}, {QStringLiteral("columns"), QJsonArray{zone}}};
    QString error;
    QJsonObject actual;
    if (!SpawnPlannerStore::load(sidecar, &actual, &error) || !actual.isEmpty()) return 4;
    if (!SpawnPlannerStore::save(sidecar, expected, &error)) return 5;
    if (!SpawnPlannerStore::load(sidecar, &actual, &error) || actual != expected) return 6;
    const auto second = SpawnPlannerStore::pathForMap(folder.filePath(QStringLiteral("another.otbm")));
    if (!SpawnPlannerStore::load(second, &actual, &error) || !actual.isEmpty()) return 7;
    if (!map.open(QIODevice::ReadOnly) || map.readAll() != mapBytes) return 8;
    map.close();

    QFile corrupt(sidecar);
    if (!corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 9;
    corrupt.write("not json");
    corrupt.close();
    if (SpawnPlannerStore::load(sidecar, &actual, &error) || error.isEmpty()) return 10;
    if (!corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 11;
    corrupt.write(R"({"groups":{}, "columns":[]})");
    corrupt.close();
    if (SpawnPlannerStore::load(sidecar, &actual, &error) || error.isEmpty()) return 12;
    return 0;
}
