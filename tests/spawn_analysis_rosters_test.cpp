#include "otbreader.h"
#include "otbmreader.h"
#include "spawnanalysisrosters.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdlib>

namespace {

void expect(bool condition, const char *message)
{
    if (!condition) {
        qCritical().noquote() << message;
        std::exit(EXIT_FAILURE);
    }
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(contents) == contents.size();
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir fixture;
    expect(fixture.isValid(), "Create an isolated map and spawn fixture");

    const QString mapPath = fixture.filePath(QStringLiteral("planner.otbm"));
    const QString zoneFolder = fixture.filePath(QStringLiteral("planner-zones"));
    const QString zonePath = zoneFolder + QStringLiteral("/floor-7.toml");
    expect(QDir().mkpath(zoneFolder), "Create the linked BlackTek zone folder");

    OtbmReader source;
    expect(source.newMap(256, 256, 1098, 3, 57)
           && source.setMapProperties(QStringLiteral("Planner fixture"), 256, 256,
                                      QString(), QString())
           && source.saveFile(mapPath),
           "Create a small map for spawn analysis");

    const QByteArray zones = R"toml(
[AcrossFloors]
range = { start = "100:100:7", end = "101:101:8" }
spawn_type = "monster"
policy = "fixed"
monsters = [
  { list = [{ name = "Rat", chance = 75 }, { name = "Mage", chance = 25 }], interval = 20 },
  { name = "Fixed Mage", interval = 30, position = "1:1:1" }
]

[PlayerRelative]
positions = ["110:110:7"]
spawn_type = "monster"
policy = "relative"
monsters = [{ name = "Ghost", interval = 60 }]

[EmptyZone]
positions = ["120:120:7"]
spawn_type = "boss"
policy = "fixed"

[SharedTile]
positions = ["101:101:8"]
spawn_type = "monster"
policy = "fixed"
monsters = [{ name = "Fixed Mage", interval = 30 }]

[ProtectionZone]
positions = ["100:100:7"]
flags = ["protection"]
)toml";
    expect(writeFile(zonePath, zones), "Write multi-floor and player-relative zone fixtures");

    OtbmReader map;
    map.setBlackTekSpawnMode(true);
    expect(map.loadFile(mapPath), "Load the map with its linked BlackTek zone data");
    SpawnAnalysisRosters::Index index(map);
    const auto &all = index.zones();
    expect(all.rosters.size() == 4,
           "List fixed, player-relative, and empty boss zones in the map-wide roster index");
    expect(map.blackTekZoneAt(100, 100, 7).value("name").toString() == QStringLiteral("ProtectionZone")
           && map.blackTekSpawnZoneAt(100, 100, 7, false).value("name").toString() == QStringLiteral("AcrossFloors"),
           "Find the monster zone even under a smaller world zone");

    const SpawnAnalysisRosters::Roster *fixed = nullptr;
    const SpawnAnalysisRosters::Roster *shared = nullptr;
    for (const auto &roster : all.rosters) {
        if (roster.name == QStringLiteral("AcrossFloors")) fixed = &roster;
        if (roster.name == QStringLiteral("SharedTile")) shared = &roster;
    }
    expect(fixed && fixed->areaTileCount == 8 && fixed->placementKnown,
           "Count the full inclusive 2 by 2 area on both floors");
    expect(fixed && !fixed->walkableTileCount.has_value(),
           "Keep walkable area unknown when item metadata is not loaded");
    expect(fixed->monsters.size() == 3,
           "Expand weighted candidate lists into their named monster choices");
    expect(fixed->monsters[0].weight == 75 && fixed->monsters[1].weight == 25,
           "Retain server candidate weights in the zone roster");
    const SpawnAnalysisRosters::Roster *empty = nullptr;
    for (const auto &roster : all.rosters) {
        if (roster.name == QStringLiteral("EmptyZone")) empty = &roster;
    }
    const auto hit = map.blackTekSpawnZoneAt(120, 120, 7, false);
    expect(empty && hit.value("name").toString() == empty->name
           && empty->key == QStringLiteral("blacktek:%1:%2").arg(hit.value("sourceFile").toString(), empty->name)
           && empty->monsters.isEmpty(),
           "Keep empty configured boss zones available as planner targets");
    const auto grouped = index.combine({fixed->key, fixed->key, empty->key});
    expect(grouped && grouped->monsters.size() == 3 && grouped->areaTileCount == 9,
           "Combine distinct raw rosters and deduplicate repeated group membership");
    expect(shared, "Index the spawn that overlaps the multi-floor zone");
    const auto overlapping = index.combine({fixed->key, shared->key});
    expect(overlapping && overlapping->monsters.size() == 4 && overlapping->areaTileCount == 8,
           "Count separate spawn slots on the same tile and count their shared area once");
    const auto unresolvedSafe = index.combine({QStringLiteral("blacktek:missing:file.toml:Gone")});
    expect(unresolvedSafe && unresolvedSafe->monsters.isEmpty(),
           "Keep a group with only unresolved references analyzable as an empty roster");
    expect(fixed->monsters[0].hasPosition && fixed->monsters[0].position.x == 100
           && fixed->monsters[0].position.y == 100 && fixed->monsters[0].position.z == 7,
           "Use the server's default zero offset at the range origin");

    const QSet<quint64> footprint{
        SpawnAnalysisRosters::positionKey(100, 100, 7),
        SpawnAnalysisRosters::positionKey(101, 101, 8)
    };
    const auto selected = index.collectFootprint(footprint);
    const SpawnAnalysisRosters::Roster *selectedFixed = nullptr;
    for (const auto &roster : selected.rosters) {
        if (roster.name == QStringLiteral("AcrossFloors")) selectedFixed = &roster;
    }
    expect(selectedFixed != nullptr,
           "Intersect the painted area on each selected floor independently");
    expect(selectedFixed->monsters.size() == 3,
           "Return only monsters whose fixed spawn positions touch the painted floors");
    bool hasHigherFloorPosition = false;
    for (const auto &monster : selectedFixed->monsters) {
        if (monster.name == QStringLiteral("Fixed Mage"))
            hasHigherFloorPosition = monster.hasPosition && monster.position.z == 8;
    }
    expect(hasHigherFloorPosition,
           "Resolve relative-to-zone creature offsets into the correct absolute floor");

    const auto emptyIntersection = index.collectFootprint({
        SpawnAnalysisRosters::positionKey(101, 100, 7)
    });
    for (const auto &roster : emptyIntersection.rosters)
        expect(roster.name != QStringLiteral("AcrossFloors"),
               "A tile inside zone geometry does not imply a fixed spawn is on that tile");

    const auto relativeIntersection = index.collectFootprint({
        SpawnAnalysisRosters::positionKey(110, 110, 7)
    });
    const SpawnAnalysisRosters::Roster *possibleRelative = nullptr;
    for (const auto &roster : relativeIntersection.rosters) {
        if (roster.name == QStringLiteral("PlayerRelative")) possibleRelative = &roster;
    }
    expect(possibleRelative && !possibleRelative->placementKnown
           && possibleRelative->monsters.size() == 1
           && possibleRelative->monsters.front().name == QStringLiteral("Ghost")
           && possibleRelative->monsters.front().regionPlaced,
           "Show possible relative encounters only when their configured scope intersects the area");

    bool relativeReported = false;
    for (const QString &diagnostic : all.diagnostics)
        relativeReported = relativeReported || diagnostic.contains(QStringLiteral("depends on the player's location"));
    expect(relativeReported, "Explain why player-relative placements cannot be mapped to a footprint");
    for (const auto &roster : selected.rosters)
        expect(roster.name != QStringLiteral("PlayerRelative"),
               "Do not assign player-relative encounters outside their configured scope");

    expect(SpawnAnalysisRosters::positionKey(100, 100, 7)
               != SpawnAnalysisRosters::positionKey(100, 100, 8),
           "Keep floor in the footprint tile identity");

    // Root version followed by a ground, a solid item and a loose item.
    const QByteArray itemDefinitions = QByteArray::fromHex(
        "4f544249 fe00 00000000 010c00 01000000 03000000 00000000"
        "fe01 00000000 1002006400 1102006400 ff"
        "fe00 01000000 1002006500 1102006500 ff"
        "fe00 00000000 1002006600 1102006600 ff ff");
    const QString itemsPath = fixture.filePath(QStringLiteral("items.otb"));
    OtbReader items;
    expect(writeFile(itemsPath, itemDefinitions) && items.loadFile(itemsPath),
           "Load isolated ground and collision metadata");
    expect(map.addItem(100, 100, 7, 100) && map.addItem(101, 101, 8, 100)
           && map.addItem(101, 100, 7, 100) && map.addItem(101, 100, 7, 101)
           && map.addItem(100, 101, 8, 102),
           "Place clear and blocked ground plus a loose item without ground");
    SpawnAnalysisRosters::Index walkableIndex(map, &items);
    const auto walkableGroup = walkableIndex.combine({fixed->key, shared->key});
    expect(walkableGroup && walkableGroup->walkableTileCount == 2,
           "Count walkable area once across overlapping group members");
    for (const auto &roster : walkableIndex.zones().rosters) {
        if (roster.name == QStringLiteral("AcrossFloors"))
            expect(roster.walkableTileCount == 2, "Count only clear ground across both floors");
    }
    expect(walkableIndex.walkableTileCountForFootprint(footprint) == 2,
           "Count both selected walkable tiles on different floors");
    expect(walkableIndex.walkableTileCountForFootprint({
               SpawnAnalysisRosters::positionKey(101, 100, 7),
               SpawnAnalysisRosters::positionKey(100, 101, 8)
           }) == 0, "Exclude selected blocked tiles and tiles without ground");

    expect(map.paintBlackTekZonePositions(zonePath, QStringLiteral("AcrossFloors"),
               {QVariantMap{{"x", 104}, {"y", 104}, {"z", 9}}}, false).isEmpty(),
           "Extend the range-based spawn onto a new floor");
    const SpawnAnalysisRosters::Index expandedIndex(map, &items);
    const auto expandedGroup = expandedIndex.combine({fixed->key, shared->key});
    expect(expandedGroup && expandedGroup->areaTileCount == 9 && expandedGroup->walkableTileCount == 2,
           "Use the painted footprint for the group while preserving the original range tiles");
    return EXIT_SUCCESS;
}
