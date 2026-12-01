#include "spawnanalysisrosters.h"

#include "../../libs/otformats/otbmreader.h"
#include "../../libs/otformats/otbreader.h"

#include <QHash>

#include <algorithm>
#include <limits>
#include <map>

namespace SpawnAnalysisRosters {
namespace {

using Area = Index::Area;
using IndexedRoster = Index::IndexedRoster;

bool areaContains(const Area &area, int x, int y, int z)
{
    return x >= area.minX && x <= area.maxX && y >= area.minY && y <= area.maxY
        && z >= area.minZ && z <= area.maxZ;
}

bool footprintIntersects(const Area &area, const QSet<quint64> &footprint)
{
    for (quint64 key : footprint) {
        const int x = static_cast<int>(key & 0xFFFFFFu);
        const int y = static_cast<int>((key >> 24) & 0xFFFFFFu);
        const int z = static_cast<int>((key >> 48) & 0xFFu);
        if (areaContains(area, x, y, z))
            return true;
    }
    return false;
}

int areaTileCount(const Area &area)
{
    const qint64 width = qint64(area.maxX) - area.minX + 1;
    const qint64 height = qint64(area.maxY) - area.minY + 1;
    const qint64 floors = qint64(area.maxZ) - area.minZ + 1;
    const qint64 count = width * height * floors;
    return static_cast<int>(std::min<qint64>(count, std::numeric_limits<int>::max()));
}

bool walkableTile(const OtbmTile &tile, const OtbReader &items)
{
    bool hasGround = false;
    for (const OtbmMapItem &item : tile.items) {
        if (items.rowForServerId(item.server_id) < 0)
            return false;
        hasGround = hasGround || items.isClientGroundForServerId(item.server_id);
        if (items.isUnpassableForServerId(item.server_id)
            || items.isClientUnpassableForServerId(item.server_id))
            return false;
    }
    return hasGround;
}

qint64 walkableTilesInArea(const OtbmReader &map, const OtbReader &items, const Area &area)
{
    qint64 count = 0;
    for (int z = area.minZ; z <= area.maxZ; ++z) {
        map.forEachTileInRegion(area.minX, area.minY, area.maxX, area.maxY, z,
                                [&](const OtbmTile &tile) {
            if (walkableTile(tile, items))
                ++count;
        });
    }
    return count;
}

qint64 walkableTilesAtPositions(const OtbmReader &map, const OtbReader &items,
                                const QSet<quint64> &positions)
{
    qint64 count = 0;
    for (quint64 key : positions) {
        const int x = static_cast<int>(key & 0xFFFFFFu);
        const int y = static_cast<int>((key >> 24) & 0xFFFFFFu);
        const int z = static_cast<int>((key >> 48) & 0xFFu);
        const OtbmTile *tile = map.tileAt(x, y, z);
        if (tile && walkableTile(*tile, items))
            ++count;
    }
    return count;
}

Area rangeArea(const BlackTekZone &zone)
{
    return {zone.minX, zone.minY, zone.maxX, zone.maxY,
            std::min(zone.rangeStart.z, zone.rangeEnd.z),
            std::max(zone.rangeStart.z, zone.rangeEnd.z)};
}

Area pointArea(const BlackTekZone::Position3D &position)
{
    return {position.x, position.y, position.x, position.y, position.z, position.z};
}

void appendBlackTekIndex(Result &zones, QVector<IndexedRoster> &indexedRosters,
                         const OtbmReader &map, const OtbReader *items)
{
    for (const BlackTekZone &zone : map.blackTekZones()) {
        if (zone.spawnType.isEmpty())
            continue;

        Index::IndexedRoster indexed;
        Roster &roster = indexed.roster;
        roster.key = QStringLiteral("blacktek:%1:%2").arg(zone.sourceFile, zone.name);
        roster.name = zone.name;
        roster.source = zone.sourceFile;
        roster.type = zone.spawnType;
        roster.supportsSteadyRateProxy = zone.spawnType == QLatin1String("monster")
            && zone.policy == QLatin1String("fixed");

        if (zone.playerRelative) {
            if (zone.hasRange) {
                indexed.areas.append(rangeArea(zone));
            } else {
                for (const BlackTekZone::Position3D &position : zone.worldPositions)
                    indexed.areas.append(pointArea(position));
            }
            indexed.diagnostics.append(
                QStringLiteral("Where creatures appear in %1 depends on the player's location.")
                    .arg(zone.name));
        } else if (zone.hasRange) {
            roster.areaTileCount = areaTileCount(rangeArea(zone));
            if (items && items->isLoaded())
                roster.walkableTileCount = walkableTilesInArea(map, *items, rangeArea(zone));
            roster.anchor = {zone.rangeStart.x, zone.rangeStart.y, zone.rangeStart.z};
            roster.hasAnchor = true;
        } else {
            QSet<quint64> uniquePositions;
            for (const BlackTekZone::Position3D &position : zone.worldPositions) {
                const quint64 key = positionKey(position.x, position.y, position.z);
                if (uniquePositions.contains(key))
                    continue;
                uniquePositions.insert(key);
                ++roster.areaTileCount;
            }
            if (items && items->isLoaded())
                roster.walkableTileCount = walkableTilesAtPositions(map, *items, uniquePositions);
            if (!zone.worldPositions.isEmpty()) {
                const auto &anchor = zone.worldPositions.constFirst();
                roster.anchor = {anchor.x, anchor.y, anchor.z};
                roster.hasAnchor = true;
            }
        }

        for (const BlackTekZone::CreatureEntry &entry : zone.creatures) {
            if (entry.category == QLatin1String("npcs"))
                continue;
            if (entry.names.isEmpty()) {
                indexed.diagnostics.append(
                    QStringLiteral("A spawn in %1 has no creature name (%2).").arg(zone.name, entry.category));
                continue;
            }

            for (qsizetype nameIndex = 0; nameIndex < entry.names.size(); ++nameIndex) {
                Monster monster;
                monster.name = entry.names.at(nameIndex);
                monster.intervalSeconds = static_cast<int>(entry.intervalSeconds);
                monster.chance = static_cast<int>(entry.chance);
                monster.weight = nameIndex < entry.weights.size()
                    ? static_cast<int>(entry.weights.at(nameIndex)) : 100;
                monster.regionPlaced = zone.playerRelative;
                monster.hasPosition = !zone.playerRelative;
                monster.choiceGroup = QStringLiteral("%1:%2:%3")
                                          .arg(roster.key, entry.category).arg(entry.index);
                monster.weightedChoice = entry.names.size() > 1;
                if (!monster.weightedChoice) {
                    monster.expectedCount = 1.0;
                    monster.hasExpectedCount = true;
                }
                if (entry.hasPosition && !zone.playerRelative) {
                    monster.position = {entry.position.x, entry.position.y, entry.position.z};
                } else if (!zone.playerRelative) {
                    const BlackTekZone::Position3D origin = zone.hasRange
                        ? zone.rangeStart
                        : BlackTekZone::Position3D{zone.minX, zone.minY, zone.floor};
                    monster.position = {origin.x, origin.y, origin.z};
                }
                if (monster.hasPosition) {
                    if (!roster.hasAnchor) {
                        roster.anchor = monster.position;
                        roster.hasAnchor = true;
                    }
                }
                roster.monsters.append(std::move(monster));
            }
        }

        roster.placementKnown = !zone.playerRelative;
        if (zone.playerRelative) {
            roster.areaTileCount = 0;
        } else if (zone.hasRange && std::any_of(zone.creatures.cbegin(), zone.creatures.cend(),
                                                [](const BlackTekZone::CreatureEntry &entry) {
                    return !entry.hasPosition;
                })) {
            indexed.diagnostics.append(
                QStringLiteral("Creatures in %1 without a set tile spawn at the start of the zone's range.")
                    .arg(zone.name));
        }
        // Keep configured monster and boss zones even when they currently have
        // no creature entries. The planner can then open the zone as an empty
        // roster and use it as a planning target.
        if (!roster.monsters.isEmpty() || zone.spawnType == QLatin1String("monster")
            || zone.spawnType == QLatin1String("boss")) {
            zones.diagnostics.append(indexed.diagnostics);
            zones.rosters.append(roster);
            indexedRosters.append(std::move(indexed));
        }
    }
}

void appendLegacyIndex(Result &zones, QVector<IndexedRoster> &indexedRosters,
                       const OtbmReader &map, const OtbReader *items)
{
    if (map.blackTekSpawnMode())
        return;

    QHash<quint64, Area> centerAreas;
    QHash<quint64, Position> centerPositions;
    QSet<quint64> assignedPositions;
    for (const OtbmTile &tile : map.tiles()) {
        if (tile.spawn_radius > 0) {
            const quint64 centerKey = positionKey(tile.x, tile.y, tile.z);
            centerPositions.insert(centerKey, {tile.x, tile.y, tile.z});
            centerAreas.insert(centerKey,
                               {std::max(0, int(tile.x) - tile.spawn_radius),
                                std::max(0, int(tile.y) - tile.spawn_radius),
                                std::min(65535, int(tile.x) + tile.spawn_radius),
                                std::min(65535, int(tile.y) + tile.spawn_radius),
                                tile.z, tile.z});
        }
    }

    QVector<quint64> orderedCenters = centerAreas.keys().toVector();
    std::sort(orderedCenters.begin(), orderedCenters.end(), [&](quint64 left, quint64 right) {
        const Position a = centerPositions.value(left);
        const Position b = centerPositions.value(right);
        if (a.z != b.z) return a.z < b.z;
        if (a.y != b.y) return a.y < b.y;
        return a.x < b.x;
    });

    for (quint64 centerKey : orderedCenters) {
        const Area area = centerAreas.value(centerKey);
        const Position center = centerPositions.value(centerKey);
        const QString rosterKey = QStringLiteral("legacy:%1:%2:%3")
                                      .arg(center.x).arg(center.y).arg(center.z);
        IndexedRoster indexed;
        indexed.roster.key = rosterKey;
        indexed.roster.name = QStringLiteral("Legacy spawn at %1, %2, floor %3")
                                  .arg(center.x).arg(center.y).arg(center.z);
        indexed.roster.source = map.spawnFile();
        indexed.roster.type = QStringLiteral("legacy");
        indexed.roster.supportsSteadyRateProxy = true;
        indexed.roster.areaTileCount = areaTileCount(area);
        if (items && items->isLoaded())
            indexed.roster.walkableTileCount = walkableTilesInArea(map, *items, area);
        indexed.roster.placementKnown = true;
        indexed.roster.hasAnchor = true;
        indexed.roster.anchor = center;
        indexed.areas.append(area);

        map.forEachTileInRegion(area.minX, area.minY, area.maxX, area.maxY, center.z,
                                [&](const OtbmTile &tile) {
            const quint64 tileKey = positionKey(tile.x, tile.y, tile.z);
            if (assignedPositions.contains(tileKey))
                return;
            bool hasRosterEntry = false;
            const QVector<OtbmSpawnAlternative> alternatives =
                map.monsterChoicesAt(tile.x, tile.y, tile.z);
            if (alternatives.isEmpty() && !tile.creature_name.isEmpty() && !tile.creature_is_npc) {
                Monster monster;
                monster.name = tile.creature_name;
                monster.intervalSeconds = tile.creature_spawntime;
                monster.expectedCount = 1.0;
                monster.hasExpectedCount = true;
                monster.hasPosition = true;
                monster.position = {tile.x, tile.y, tile.z};
                indexed.roster.monsters.append(std::move(monster));
                hasRosterEntry = true;
            }
            for (const OtbmSpawnAlternative &alternative : alternatives) {
                Monster choice;
                choice.name = alternative.name;
                choice.intervalSeconds = alternative.spawnTime;
                choice.weight = static_cast<int>(alternative.weight);
                choice.choiceGroup = QStringLiteral("canary:%1").arg(tileKey);
                choice.weightedChoice = true;
                choice.hasExpectedCount = alternatives.size() == 1;
                choice.hasPosition = true;
                choice.position = {tile.x, tile.y, tile.z};
                indexed.roster.monsters.append(std::move(choice));
                indexed.roster.supportsSteadyRateProxy = false;
                hasRosterEntry = true;
            }
            if (hasRosterEntry)
                assignedPositions.insert(tileKey);
        });

        if (!indexed.roster.monsters.isEmpty()) {
            zones.rosters.append(indexed.roster);
            indexedRosters.append(std::move(indexed));
        }
    }

    for (const OtbmTile &tile : map.tiles()) {
        if ((tile.creature_name.isEmpty() || tile.creature_is_npc)
            && map.monsterChoicesAt(tile.x, tile.y, tile.z).isEmpty())
            continue;
        const quint64 key = positionKey(tile.x, tile.y, tile.z);
        if (assignedPositions.contains(key))
            continue;
        IndexedRoster indexed;
        indexed.roster.key = QStringLiteral("legacy:%1:%2:%3").arg(tile.x).arg(tile.y).arg(tile.z);
        indexed.roster.name = QStringLiteral("Legacy spawn at %1, %2, floor %3")
                                  .arg(tile.x).arg(tile.y).arg(tile.z);
        indexed.roster.source = map.spawnFile();
        indexed.roster.type = QStringLiteral("legacy");
        indexed.roster.supportsSteadyRateProxy = true;
        indexed.roster.areaTileCount = 1;
        if (items && items->isLoaded()) {
            const OtbmTile *mapTile = map.tileAt(tile.x, tile.y, tile.z);
            indexed.roster.walkableTileCount = mapTile && walkableTile(*mapTile, *items) ? 1 : 0;
        }
        indexed.roster.placementKnown = true;
        indexed.roster.hasAnchor = true;
        indexed.roster.anchor = {tile.x, tile.y, tile.z};
        const QVector<OtbmSpawnAlternative> alternatives =
            map.monsterChoicesAt(tile.x, tile.y, tile.z);
        if (alternatives.isEmpty() && !tile.creature_name.isEmpty() && !tile.creature_is_npc) {
            Monster monster;
            monster.name = tile.creature_name;
            monster.intervalSeconds = tile.creature_spawntime;
            monster.expectedCount = 1.0;
            monster.hasExpectedCount = true;
            monster.hasPosition = true;
            monster.position = {tile.x, tile.y, tile.z};
            indexed.roster.monsters.append(std::move(monster));
        }
        for (const OtbmSpawnAlternative &alternative : alternatives) {
            Monster choice;
            choice.name = alternative.name;
            choice.intervalSeconds = alternative.spawnTime;
            choice.weight = static_cast<int>(alternative.weight);
            choice.choiceGroup = QStringLiteral("canary:%1").arg(key);
            choice.weightedChoice = true;
            choice.hasExpectedCount = alternatives.size() == 1;
            choice.hasPosition = true;
            choice.position = {tile.x, tile.y, tile.z};
            indexed.roster.monsters.append(std::move(choice));
            indexed.roster.supportsSteadyRateProxy = false;
        }
        if (indexed.roster.monsters.isEmpty())
            continue;
        indexed.areas.append({tile.x, tile.y, tile.x, tile.y, tile.z, tile.z});
        zones.rosters.append(indexed.roster);
        indexedRosters.append(std::move(indexed));
    }
}

} // namespace

quint64 positionKey(int x, int y, int z)
{
    if (x < 0 || x > 65535 || y < 0 || y > 65535 || z < 0 || z > 15)
        return ~quint64(0);
    return (static_cast<quint64>(static_cast<uint32_t>(z)) << 48)
         | (static_cast<quint64>(static_cast<uint32_t>(y)) << 24)
         | static_cast<uint32_t>(x);
}

Index::Index(const OtbmReader &map, const OtbReader *items)
    : m_map(&map), m_items(items)
{
    appendBlackTekIndex(m_zones, m_indexed, map, items);
    appendLegacyIndex(m_zones, m_indexed, map, items);
}

std::optional<qint64> Index::walkableTileCountForFootprint(
    const QSet<quint64> &footprintKeys) const
{
    if (!m_map || !m_items || !m_items->isLoaded())
        return std::nullopt;
    return walkableTilesAtPositions(*m_map, *m_items, footprintKeys);
}

std::optional<Roster> Index::combine(const QStringList &keys, QStringList *diagnostics) const
{
    QSet<QString> wanted;
    for (const QString &key : keys) wanted.insert(key);
    Roster combined;
    combined.type = QStringLiteral("group");
    combined.name = QStringLiteral("Spawn group");
    combined.placementKnown = true;
    combined.supportsSteadyRateProxy = true;
    QVector<Area> areas;
    for (const IndexedRoster &indexed : m_indexed) {
        if (!wanted.contains(indexed.roster.key)) continue;
        combined.name = combined.name == QLatin1String("Spawn group")
            ? indexed.roster.name : combined.name;
        combined.placementKnown &= indexed.roster.placementKnown;
        combined.supportsSteadyRateProxy &= indexed.roster.supportsSteadyRateProxy;
        areas += indexed.areas;
        if (diagnostics) diagnostics->append(indexed.diagnostics);
        for (const Monster &monster : indexed.roster.monsters) {
            combined.monsters.append(monster);
        }
    }
    // Count the union of the rectangular areas by sweeping x intervals per floor.
    qint64 unionTiles = 0;
    for (int z = 0; z <= 15; ++z) {
        struct Event { int y1; int y2; int delta; };
        std::map<int, QVector<Event>> events;
        for (const Area &area : areas) {
            if (z < area.minZ || z > area.maxZ) continue;
            events[area.minX].append({area.minY, area.maxY, 1});
            events[area.maxX + 1].append({area.minY, area.maxY, -1});
        }
        QVector<Event> active;
        for (auto it = events.cbegin(); it != events.cend(); ++it) {
            for (const Event &event : it->second) {
                if (event.delta > 0) active.append(event);
                else {
                    for (int i = 0; i < active.size(); ++i) {
                        if (active.at(i).y1 == event.y1 && active.at(i).y2 == event.y2) {
                            active.removeAt(i); break;
                        }
                    }
                }
            }
            auto next = std::next(it);
            if (next == events.cend() || active.isEmpty()) continue;
            QVector<QPair<int, int>> ys;
            ys.reserve(active.size());
            for (const Event &event : active) ys.append({event.y1, event.y2});
            std::sort(ys.begin(), ys.end());
            qint64 height = 0;
            int low = ys.first().first, high = ys.first().second;
            for (qsizetype i = 1; i < ys.size(); ++i) {
                if (ys.at(i).first > high + 1) {
                    height += qint64(high) - low + 1;
                    low = ys.at(i).first; high = ys.at(i).second;
                } else high = qMax(high, ys.at(i).second);
            }
            height += qint64(high) - low + 1;
            unionTiles += (qint64(next->first) - it->first) * height;
        }
    }
    combined.areaTileCount = static_cast<int>(qMin<qint64>(unionTiles, std::numeric_limits<int>::max()));

    if (m_map && m_items && m_items->isLoaded()) {
        QSet<quint64> considered;
        for (const Area &area : areas) {
            for (int z = area.minZ; z <= area.maxZ; ++z) {
                m_map->forEachTileInRegion(area.minX, area.minY, area.maxX, area.maxY, z,
                                           [&](const OtbmTile &tile) {
                    const quint64 key = positionKey(tile.x, tile.y, tile.z);
                    if (considered.contains(key)) return;
                    considered.insert(key);
                });
            }
        }
        combined.walkableTileCount = walkableTilesAtPositions(*m_map, *m_items, considered);
    }
    return combined;
}

Result Index::collectFootprint(const QSet<quint64> &footprintKeys) const
{
    Result result;
    for (const IndexedRoster &indexed : m_indexed) {
        Roster roster = indexed.roster;
        roster.monsters.clear();
        bool intersects = false;
        const bool relativeAreaTouched = std::any_of(indexed.areas.cbegin(), indexed.areas.cend(),
                                                      [&](const Area &area) {
            return footprintIntersects(area, footprintKeys);
        });
        for (const Monster &monster : indexed.roster.monsters) {
            if (monster.hasPosition) {
                if (footprintKeys.contains(positionKey(monster.position.x,
                                                       monster.position.y,
                                                       monster.position.z))) {
                    roster.monsters.append(monster);
                    intersects = true;
                }
            } else if (monster.regionPlaced) {
                if (relativeAreaTouched) {
                    roster.monsters.append(monster);
                    intersects = true;
                }
            }
        }
        if (!intersects || roster.monsters.isEmpty())
            continue;

        result.diagnostics.append(indexed.diagnostics);
        roster.areaTileCount = 0;
        result.rosters.append(std::move(roster));
    }
    return result;
}

} // namespace SpawnAnalysisRosters
