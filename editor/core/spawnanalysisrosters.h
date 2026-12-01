#ifndef SPAWNANALYSISROSTERS_H
#define SPAWNANALYSISROSTERS_H

#include <QSet>
#include <QVector>
#include <QString>
#include <QStringList>
#include <optional>

class OtbmReader;
class OtbReader;

namespace SpawnAnalysisRosters {

struct Position
{
    int x = 0;
    int y = 0;
    int z = 0;
};

struct Monster
{
    QString name;
    double expectedCount = 1.0;
    bool hasExpectedCount = false;
    int intervalSeconds = 0;
    int chance = 100;
    int weight = 100;
    QString choiceGroup;
    bool weightedChoice = false;
    bool hasPosition = false;
    Position position;
    bool regionPlaced = false;
};

struct Roster
{
    QString key;
    QString name;
    QString source;
    QString type;
    QVector<Monster> monsters;
    int areaTileCount = 0;
    std::optional<qint64> walkableTileCount;
    bool supportsSteadyRateProxy = false;
    bool placementKnown = false;
    bool hasAnchor = false;
    Position anchor;
};

struct Result
{
    QVector<Roster> rosters;
    QStringList diagnostics;
};

quint64 positionKey(int x, int y, int z);

class Index
{
public:
    struct Area
    {
        int minX = 0;
        int minY = 0;
        int maxX = 0;
        int maxY = 0;
        int minZ = 0;
        int maxZ = 0;
    };

    struct IndexedRoster
    {
        Roster roster;
        QVector<Area> areas;
        QStringList diagnostics;
    };

    explicit Index(const OtbmReader &map, const OtbReader *items = nullptr);

    const Result &zones() const { return m_zones; }
    const QVector<IndexedRoster> &indexedRosters() const { return m_indexed; }
    Result collectFootprint(const QSet<quint64> &footprintKeys) const;
    std::optional<qint64> walkableTileCountForFootprint(const QSet<quint64> &footprintKeys) const;
    std::optional<Roster> combine(const QStringList &keys, QStringList *diagnostics = nullptr) const;

private:
    Result m_zones;
    QVector<IndexedRoster> m_indexed;
    const OtbmReader *m_map = nullptr;
    const OtbReader *m_items = nullptr;
};

} // namespace SpawnAnalysisRosters

#endif
