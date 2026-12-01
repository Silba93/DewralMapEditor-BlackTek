#include "spawnplanner.h"
#include "spawnplanneroverlay.h"

#include "mapview.h"
#include "../../libs/otformats/otbreader.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QFutureWatcher>
#include <QSettings>
#include <QUuid>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace {
QString catalogueSetting(const QString &mapPath)
{
    if (mapPath.isEmpty()) return {};
    const auto digest = QCryptographicHash::hash(mapPath.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("spawnPlanner/catalogues/") + QString::fromLatin1(digest);
}

QString catalogueIn(const QDir &folder)
{
    for (const auto &name : {QStringLiteral("spawn_catalogue.json"),
                             QStringLiteral("monster_spawn_catalog.json")}) {
        const QString path = folder.absoluteFilePath(name);
        if (QFileInfo(path).isFile()) return path;
    }
    return {};
}

void addAnchor(QVariantMap &row, const SpawnAnalysisRosters::Roster &roster)
{
    if (roster.key.startsWith(QLatin1String("blacktek:")))
        row.insert(QStringLiteral("sourceFile"), roster.source);
    if (roster.hasAnchor) {
        row.insert(QStringLiteral("x"), roster.anchor.x);
        row.insert(QStringLiteral("y"), roster.anchor.y);
        row.insert(QStringLiteral("z"), roster.anchor.z);
    }
}

qsizetype zoneReferenceDivider(const QString &reference)
{
    const qsizetype toml = reference.indexOf(QLatin1String(".toml:"), 0, Qt::CaseInsensitive);
    return toml < 0 ? reference.lastIndexOf(QLatin1Char(':')) : toml + 5;
}
}

SpawnPlanner::SpawnPlanner(QObject *parent) : QObject(parent)
{
    m_mapTimer.setSingleShot(true);
    m_mapTimer.setInterval(150);
    connect(&m_mapTimer, &QTimer::timeout, this, &SpawnPlanner::refreshOverview);
    m_areaTimer.setSingleShot(true);
    m_areaTimer.setInterval(120);
    connect(&m_areaTimer, &QTimer::timeout, this, &SpawnPlanner::refreshScope);
    m_comparisonTimer.setSingleShot(true);
    m_comparisonTimer.setInterval(120);
    connect(&m_comparisonTimer, &QTimer::timeout, this, &SpawnPlanner::refreshComparison);
}

void SpawnPlanner::open(MapView *view)
{
    if (!view) { close(); return; }
    if (m_view == view) return;
    close();
    m_view = view;
    connect(view, &MapView::readersChanged, this, &SpawnPlanner::attachReader);
    connect(view, &QObject::destroyed, this, &SpawnPlanner::close);
    connect(view, &MapView::spawnAnalysisFootprintChanged, this, [this] {
        if (m_paintedArea) m_areaTimer.start();
        if (m_comparisonColumns.contains(QStringLiteral("painted"))) m_comparisonTimer.start();
    });
    attachReader();
}

void SpawnPlanner::clearDocument()
{
    if (m_view) {
        m_view->stopSpawnPlannerInspection();
        m_view->setSpawnPlannerOverlay({});
    }
    m_mapTimer.stop();
    m_areaTimer.stop();
    m_comparisonTimer.stop();
    if (m_reader) disconnect(m_reader, nullptr, this, nullptr);
    if (m_items) disconnect(m_items, nullptr, this, nullptr);
    m_reader.clear();
    m_items.clear();
    m_mapPath.clear();
    m_index.reset();
    m_zones.clear();
    m_gaps.clear();
    m_mapDiagnostics.clear();
    m_scope.clear();
    m_overlayFieldId.clear();
    m_overlayFilters.clear();
    m_overlayFields.clear();
    m_overlayLegend.clear();
    m_overlayMatchCount = 0;
    m_groups.clear();
    m_groupRows.clear();
    m_comparisonColumns.clear();
    m_secondsPerKill.clear();
    m_benchmarkKey.clear();
    m_selectedGroup.clear();
    m_comparison.clear();
    m_groupReport.clear();
    m_plannerFileError.clear();
    m_sidecarReadFailed = false;
    m_selectedZone.clear();
    m_paintedArea = false;
    clearCatalogue();
    emit overviewChanged();
    emit scopeChanged();
    emit groupsChanged();
    emit comparisonChanged();
    emit overlayChanged();
}

void SpawnPlanner::close()
{
    if (m_view) {
        disconnect(m_view, nullptr, this, nullptr);
        m_view->stopSpawnAnalysisPainting();
        m_view->setSpawnAnalysisFootprintVisible(false);
        m_view->stopSpawnPlannerInspection();
        m_view->setSpawnPlannerOverlay({});
        m_view.clear();
    }
    clearDocument();
}

void SpawnPlanner::attachReader()
{
    OtbmReader *reader = m_view ? m_view->otbm() : nullptr;
    const bool mapChanged = reader != m_reader;
    OtbReader *items = reader ? m_view->otb() : nullptr;
    if (mapChanged) clearDocument();
    if (items != m_items.data()) {
        if (m_items) disconnect(m_items, nullptr, this, nullptr);
        m_items = items;
        if (items) {
            connect(items, &OtbReader::loadedChanged, this, [this] { m_mapTimer.start(); });
            connect(items, &QObject::destroyed, this, [this] {
                m_index.reset();
                m_mapTimer.start();
            });
        }
        if (!mapChanged) refreshOverview();
    }
    if (!mapChanged) return;
    if (!reader) return;
    m_reader = reader;
    connect(reader, &OtbmReader::loadedChanged, this, [this] { m_mapTimer.start(); });
    connect(reader, &OtbmReader::loadingChanged, this, [this] {
        if (m_reader && !m_reader->isLoading()) discoverCatalogue();
        refreshOverview();
    });
    connect(reader, &OtbmReader::filePathChanged, this, [this, reader] {
        if (m_reader.data() != reader || m_reader->isLoading()) return;
        // Save As can relink the zone folder after publishing the new path.
        discoverCatalogue();
        refreshOverview();
    }, Qt::QueuedConnection);
    connect(reader, &OtbmReader::blackTekZonesChanged, this, [this] { m_mapTimer.start(); });
    connect(reader, &OtbmReader::mapChanged, this, [this] {
        // Terrain edits change walkable-area density in either spawn mode.
        m_mapTimer.start();
    });
    connect(reader, &QObject::destroyed, this, &SpawnPlanner::clearDocument);
    discoverCatalogue();
    refreshOverview();
}

void SpawnPlanner::discoverCatalogue()
{
    if (!m_reader || m_reader->isLoading()) return;
    const QFileInfo map(m_reader->filePath());
    const QString mapPath = map.filePath().isEmpty() ? QString{} : map.absoluteFilePath();
    if (m_mapPath != mapPath) {
        m_mapPath = mapPath;
        m_secondsPerKill.clear();
        clearCatalogue();
        clearOverlay();
        loadPlans();
    }
    if (m_mapPath.isEmpty()) return;

    QString path = QSettings().value(catalogueSetting(m_mapPath)).toString();
    if (path.isEmpty()) {
        const QDir folder = map.absoluteDir();
        path = catalogueIn(folder);
        if (path.isEmpty() && folder.dirName().compare(QLatin1String("world"), Qt::CaseInsensitive) == 0)
            path = catalogueIn(QDir(folder.absoluteFilePath(QStringLiteral(".."))));
    }
    if (!path.isEmpty() && path != m_loadingPath
        && (path != m_cataloguePath || QFileInfo(path).lastModified() != m_catalogueModified))
        requestCatalogue(path, false);
}

void SpawnPlanner::clearCatalogue()
{
    ++m_request;
    const bool changed = hasCatalogue() || catalogueLoading() || !m_error.isEmpty();
    m_report = SpawnCatalogue{};
    m_cataloguePath.clear();
    m_catalogueModified = QDateTime{};
    m_loadingPath.clear();
    m_error.clear();
    m_overlayFieldId.clear();
    m_overlayFilters.clear();
    if (m_view) m_view->setSpawnPlannerOverlay({});
    m_overlayFields.clear(); m_overlayLegend.clear(); m_overlayMatchCount = 0;
    emit overlayChanged();
    if (changed) emit catalogueChanged();
}

void SpawnPlanner::loadCatalogue(const QUrl &file)
{
    if (!file.isLocalFile()) {
        m_error = tr("Choose a server data file from this computer.");
        emit catalogueChanged();
        return;
    }
    requestCatalogue(QFileInfo(file.toLocalFile()).absoluteFilePath(), true);
}

void SpawnPlanner::loadCatalogueFolder(const QUrl &folder)
{
    if (folder.isLocalFile() && !folder.toLocalFile().isEmpty()) {
        const QDir server(folder.toLocalFile());
        auto path = catalogueIn(QDir(server.absoluteFilePath(QStringLiteral("data"))));
        if (path.isEmpty()) path = catalogueIn(server);
        if (!path.isEmpty()) {
            requestCatalogue(path, true);
            return;
        }
    }
    m_error = tr("No spawn data file was found in that folder. Generate it on the server or open the file directly.");
    emit catalogueChanged();
}

void SpawnPlanner::reloadCatalogue()
{
    if (!m_cataloguePath.isEmpty()) requestCatalogue(m_cataloguePath, false);
    else discoverCatalogue();
}

void SpawnPlanner::requestCatalogue(const QString &path, bool remember)
{
    const quint64 request = ++m_request;
    const auto modified = QFileInfo(path).lastModified();
    m_loadingPath = path;
    m_error.clear();
    emit catalogueChanged();

    struct LoadResult { SpawnCatalogue report; QString error; };
    auto *watcher = new QFutureWatcher<LoadResult>(this);
    connect(watcher, &QFutureWatcher<LoadResult>::finished, this, [this, watcher, path, modified, request, remember] {
        watcher->deleteLater();
        if (request != m_request) return;
        auto loaded = watcher->result();
        m_loadingPath.clear();
        m_error = loaded.error;
        if (m_error.isEmpty()) {
            m_report = std::move(loaded.report);
            m_cataloguePath = path;
            m_catalogueModified = modified;
            if (remember && !m_mapPath.isEmpty())
                QSettings().setValue(catalogueSetting(m_mapPath), path);
        }
        emit catalogueChanged();
        if (m_error.isEmpty()) publishOverview();
    });
    watcher->setFuture(QtConcurrent::run([path] {
        LoadResult result;
        if (!result.report.loadFile(path, &result.error) && result.error.isEmpty())
            result.error = tr("Could not read the server data file.");
        return result;
    }));
}

void SpawnPlanner::refreshOverview()
{
    m_mapTimer.stop();
    m_areaTimer.stop();
    if (m_reader && m_reader->isLoaded() && !m_reader->isLoading())
        m_index = std::make_unique<SpawnAnalysisRosters::Index>(
            *m_reader, m_items.data());
    else
        m_index.reset();
    publishOverview();
}

void SpawnPlanner::publishOverview()
{
    m_zones.clear();
    m_gaps.clear();
    m_mapDiagnostics.clear();
    if (m_index) {
        if (m_reader) m_mapDiagnostics = m_reader->blackTekZoneErrors();
        const auto &rosters = m_index->zones().rosters;
        m_report.buildBaseline(rosters);
        m_zones = m_report.zoneSummaries();
        m_gaps = m_report.gaps();
        QHash<QString, const SpawnAnalysisRosters::Roster *> byKey;
        for (const auto &roster : rosters) byKey.insert(roster.key, &roster);
        for (QVariant &entry : m_zones) {
            auto row = entry.toMap();
            const auto *roster = byKey.value(row.value(QStringLiteral("key")).toString());
            if (roster) {
                addAnchor(row, *roster);
                QStringList creatureNames;
                for (const auto &monster : roster->monsters)
                    if (!creatureNames.contains(monster.name, Qt::CaseInsensitive)) creatureNames.append(monster.name);
                row.insert(QStringLiteral("creatureNames"), creatureNames);
                entry = row;
            }
        }
        if (!m_paintedArea && m_selectedGroup.isEmpty() && !byKey.contains(m_selectedZone))
            m_selectedZone = m_zones.isEmpty() ? QString() : m_zones.first().toMap().value(QStringLiteral("key")).toString();
    } else {
        m_selectedZone.clear();
    }
    refreshGroups();
    emit overviewChanged();
    refreshScope();
    refreshComparison();
    refreshOverlay();
}

void SpawnPlanner::selectZone(const QString &id)
{
    // Map and linked zone edits are debounced. If the user opens a zone before
    // that timer fires, rebuild the roster now so a newly created zone can be
    // selected immediately.
    if (m_mapTimer.isActive()) refreshOverview();
    if (!m_index || id.isEmpty()) return;
    const auto &rosters = m_index->zones().rosters;
    if (std::none_of(rosters.cbegin(), rosters.cend(), [&](const auto &r) { return r.key == id; })) return;
    if (m_view) {
        m_view->stopSpawnAnalysisPainting();
        m_view->setSpawnAnalysisFootprintVisible(false);
    }
    m_paintedArea = false;
    m_selectedZone = id;
    refreshScope();
}

void SpawnPlanner::selectBlackTekZone(const QString &sourceFile, const QString &name)
{
    if (!m_index) return;
    for (const auto &roster : m_index->zones().rosters) {
        if (roster.source == sourceFile && roster.name == name) {
            selectZone(roster.key);
            return;
        }
    }
}

void SpawnPlanner::selectPaintedArea()
{
    if (m_view) m_view->setSpawnAnalysisFootprintVisible(true);
    m_paintedArea = true;
    m_selectedZone.clear();
    refreshScope();
}

void SpawnPlanner::refreshScope()
{
    m_areaTimer.stop();
    m_scope.clear();
    if (m_view && m_index && m_paintedArea) {
        const auto &tiles = m_view->spawnAnalysisFootprint();
        const auto selected = m_index->collectFootprint(tiles);
        SpawnAnalysisRosters::Roster area;
        area.name = tr("Painted area");
        area.type = QStringLiteral("area");
        area.areaTileCount = tiles.size();
        area.walkableTileCount = m_index->walkableTileCountForFootprint(tiles);
        area.placementKnown = true;
        area.supportsSteadyRateProxy = !selected.rosters.isEmpty();
        QStringList zones;
        for (const auto &part : selected.rosters) {
            area.monsters += part.monsters;
            area.placementKnown &= part.placementKnown;
            area.supportsSteadyRateProxy &= part.supportsSteadyRateProxy;
            zones.append(part.name);
        }
        m_scope = m_report.analyzeRoster(area, true);
        m_scope.insert(QStringLiteral("diagnostics"), selected.diagnostics);
        m_scope.insert(QStringLiteral("contributingZones"), zones);
    } else if (m_index) {
        for (const auto &roster : m_index->zones().rosters) {
            if (roster.key == m_selectedZone) {
                m_scope = m_report.analyzeRoster(roster);
                addAnchor(m_scope, roster);
                break;
            }
        }
    }
    emit scopeChanged();
}

QVariantList SpawnPlanner::groups() const { return m_groupRows; }

void SpawnPlanner::loadPlans()
{
    m_groups.clear();
    m_comparisonColumns.clear();
    m_benchmarkKey.clear();
    m_selectedGroup.clear();
    m_groupRows.clear();
    m_plannerFileError.clear();
    m_sidecarReadFailed = false;
    if (m_mapPath.isEmpty()) { emit groupsChanged(); emit comparisonChanged(); return; }
    QJsonObject root;
    if (!SpawnPlannerStore::load(SpawnPlannerStore::pathForMap(m_mapPath), &root, &m_plannerFileError)) {
        m_sidecarReadFailed = true;
        emit groupsChanged(); return;
    }
    const QDir sourceFolder(m_reader ? m_reader->blackTekZoneFolder() : QString());
    const auto decodeRef = [&](const QJsonObject &ref) {
        const QString kind = ref.value(QStringLiteral("kind")).toString();
        if (kind == QLatin1String("blacktek")) {
            QString source = ref.value(QStringLiteral("source")).toString();
            if (QDir::isRelativePath(source) && !sourceFolder.path().isEmpty())
                source = QDir::cleanPath(sourceFolder.filePath(source));
            return QStringLiteral("blacktek:%1:%2").arg(source, ref.value(QStringLiteral("name")).toString());
        }
        if (kind == QLatin1String("legacy")) return ref.value(QStringLiteral("key")).toString();
        if (kind == QLatin1String("group")) return QStringLiteral("group:") + ref.value(QStringLiteral("id")).toString();
        return QString{};
    };
    for (const QJsonValue &value : root.value(QStringLiteral("groups")).toArray()) {
        const QJsonObject row = value.toObject();
        Group group;
        group.id = row.value(QStringLiteral("id")).toString();
        group.name = row.value(QStringLiteral("name")).toString();
        group.purpose = row.value(QStringLiteral("purpose")).toString();
        for (const QJsonValue &memberValue : row.value(QStringLiteral("members")).toArray()) {
            const QString key = decodeRef(memberValue.toObject());
            if (!key.isEmpty() && !group.members.contains(key)) group.members.append(key);
        }
        if (!group.id.isEmpty() && !group.name.isEmpty()) m_groups.append(std::move(group));
    }
    m_benchmarkKey = decodeRef(root.value(QStringLiteral("benchmark")).toObject());
    for (const QJsonValue &value : root.value(QStringLiteral("columns")).toArray()) {
        const QString key = decodeRef(value.toObject());
        if (!key.isEmpty() && key != QLatin1String("painted") && !m_comparisonColumns.contains(key))
            m_comparisonColumns.append(key);
    }
    emit groupsChanged();
    emit comparisonChanged();
}

QJsonObject SpawnPlanner::plansObject() const
{
    QJsonArray groups;
    const QDir sourceFolder(m_reader ? m_reader->blackTekZoneFolder() : QString());
    const auto encodeRef = [&](const QString &key, const QString &knownName = QString{}) {
        if (key.startsWith(QLatin1String("group:")))
            return QJsonObject{{QStringLiteral("kind"), QStringLiteral("group")},
                {QStringLiteral("id"), key.mid(6)}};
        const SpawnAnalysisRosters::Roster *roster = nullptr;
        if (m_index) for (const auto &candidate : m_index->zones().rosters)
            if (candidate.key == key) { roster = &candidate; break; }
        QString source, name = knownName;
        if (roster) { source = roster->source; name = roster->name; }
        else if (key.startsWith(QLatin1String("blacktek:"))) {
            const QString suffix = key.mid(9);
            const qsizetype divider = zoneReferenceDivider(suffix);
            if (divider >= 0) { source = suffix.left(divider); if (name.isEmpty()) name = suffix.mid(divider + 1); }
        }
        if (!source.isEmpty()) {
            if (!sourceFolder.path().isEmpty() && QFileInfo(source).isAbsolute())
                source = sourceFolder.relativeFilePath(source);
            return QJsonObject{{QStringLiteral("kind"), QStringLiteral("blacktek")},
                {QStringLiteral("source"), QDir::cleanPath(source)}, {QStringLiteral("name"), name}};
        }
        return QJsonObject{{QStringLiteral("kind"), QStringLiteral("legacy")},
            {QStringLiteral("key"), key}};
    };
    for (const Group &group : m_groups) {
        QJsonArray members;
        for (const QString &key : group.members) {
            members.append(encodeRef(key));
        }
        groups.append(QJsonObject{{QStringLiteral("id"), group.id},
            {QStringLiteral("name"), group.name}, {QStringLiteral("purpose"), group.purpose},
            {QStringLiteral("members"), members}});
    }
    QJsonArray columns;
    for (const QString &key : m_comparisonColumns)
        if (key != QLatin1String("painted")) columns.append(encodeRef(key));
    return {{QStringLiteral("groups"), groups}, {QStringLiteral("benchmark"),
             m_benchmarkKey.isEmpty() ? QJsonObject{} : encodeRef(m_benchmarkKey)},
            {QStringLiteral("columns"), columns}};
}

bool SpawnPlanner::savePlans()
{
    if (m_sidecarReadFailed) {
        emit groupsChanged(); return false;
    }
    if (m_mapPath.isEmpty()) {
        m_plannerFileError = tr("Save the map before saving planner groups.");
        emit groupsChanged(); return false;
    }
    if (!SpawnPlannerStore::save(SpawnPlannerStore::pathForMap(m_mapPath), plansObject(), &m_plannerFileError)) {
        m_plannerFileError = tr("Could not save planner changes: %1").arg(m_plannerFileError);
        emit groupsChanged(); return false;
    }
    emit groupsChanged();
    return true;
}

void SpawnPlanner::refreshGroupReport()
{
    m_groupReport.clear();
    if (m_index && !m_selectedGroup.isEmpty()) {
        for (const Group &group : m_groups) {
            if (group.id != m_selectedGroup) continue;
            QStringList diagnostics;
            auto roster = m_index->combine(group.members, &diagnostics);
            if (roster) {
                roster->name = group.name;
                const qsizetype resolvedCount = std::count_if(group.members.cbegin(), group.members.cend(), [&](const QString &member) {
                    return std::any_of(m_index->zones().rosters.cbegin(), m_index->zones().rosters.cend(), [&](const auto &candidate) { return candidate.key == member; });
                });
                const bool hasAllZones = resolvedCount == group.members.size();
                roster->supportsSteadyRateProxy &= hasAllZones;
                m_groupReport = m_report.analyzeRoster(*roster);
                m_groupReport.insert(QStringLiteral("purpose"), group.purpose);
                m_groupReport.insert(QStringLiteral("diagnostics"), diagnostics);
                m_groupReport.insert(QStringLiteral("complete"), hasAllZones
                    && !m_groupReport.value(QStringLiteral("uncertain")).toBool());
                m_groupReport.insert(QStringLiteral("missingCount"), group.members.size() - resolvedCount);
            }
            break;
        }
    }
    emit groupsChanged();
}

void SpawnPlanner::refreshGroups()
{
    m_groupRows.clear();
    for (Group &group : m_groups) {
        QVariantList members;
        int missing = 0;
        for (const QString &key : group.members) {
            const SpawnAnalysisRosters::Roster *roster = nullptr;
            if (m_index) for (const auto &candidate : m_index->zones().rosters)
                if (candidate.key == key) { roster = &candidate; break; }
            QString fallbackName = key;
            QString fallbackSource;
            if (key.startsWith(QLatin1String("blacktek:"))) {
                const QString suffix = key.mid(9);
                const qsizetype divider = zoneReferenceDivider(suffix);
                if (divider >= 0) { fallbackSource = suffix.left(divider); fallbackName = suffix.mid(divider + 1); }
            }
            QVariantMap member{{QStringLiteral("key"), key},
                {QStringLiteral("name"), roster ? roster->name : fallbackName},
                {QStringLiteral("missing"), !roster}};
            if (roster) {
                member.insert(QStringLiteral("type"), roster->type);
                member.insert(QStringLiteral("sourceFile"), roster->source);
            } else {
                if (!fallbackSource.isEmpty()) member.insert(QStringLiteral("sourceFile"), fallbackSource);
                ++missing;
            }
            members.append(member);
        }
        m_groupRows.append(QVariantMap{{QStringLiteral("id"), group.id},
            {QStringLiteral("name"), group.name}, {QStringLiteral("purpose"), group.purpose},
            {QStringLiteral("members"), members}, {QStringLiteral("memberCount"), group.members.size()},
            {QStringLiteral("missingCount"), missing}});
    }
    if (!m_selectedGroup.isEmpty() && std::none_of(m_groups.cbegin(), m_groups.cend(), [&](const Group &g) { return g.id == m_selectedGroup; }))
        m_selectedGroup.clear();
    emit groupsChanged();
    refreshGroupReport();
}

bool SpawnPlanner::resolveScope(const QString &key, SpawnAnalysisRosters::Roster *roster, bool *complete) const
{
    if (complete) *complete = false;
    if (!m_index || !roster || key.isEmpty()) return false;
    if (key == QLatin1String("painted")) {
        if (!m_view || m_view->spawnAnalysisFootprint().isEmpty()) return false;
        const auto &tiles = m_view->spawnAnalysisFootprint();
        const auto selected = m_index->collectFootprint(tiles);
        *roster = {};
        roster->name = tr("Painted area"); roster->type = QStringLiteral("area");
        roster->areaTileCount = tiles.size(); roster->walkableTileCount = m_index->walkableTileCountForFootprint(tiles);
        roster->placementKnown = true; roster->supportsSteadyRateProxy = !selected.rosters.isEmpty();
        for (const auto &part : selected.rosters) {
            roster->monsters += part.monsters;
            roster->placementKnown &= part.placementKnown;
            roster->supportsSteadyRateProxy &= part.supportsSteadyRateProxy;
        }
        if (complete) *complete = true;
        return true;
    }
    if (key.startsWith(QLatin1String("group:"))) {
        const QString id = key.mid(6);
        for (const Group &group : m_groups) if (group.id == id) {
            auto combined = m_index->combine(group.members);
            if (!combined) return false;
            combined->name = group.name;
            *roster = std::move(*combined);
            if (complete) *complete = std::all_of(group.members.cbegin(), group.members.cend(), [&](const QString &member) {
                return std::any_of(m_index->zones().rosters.cbegin(), m_index->zones().rosters.cend(), [&](const auto &candidate) { return candidate.key == member; });
            });
            return true;
        }
        return false;
    }
    for (const auto &candidate : m_index->zones().rosters) if (candidate.key == key) {
        *roster = candidate;
        if (complete) *complete = true;
        return true;
    }
    return false;
}

QVariantMap SpawnPlanner::analyzeForComparison(const QString &key, bool *complete,
                                               double secondsPerKill) const
{
    SpawnAnalysisRosters::Roster roster;
    bool resolved = false;
    if (!resolveScope(key, &roster, &resolved)) { if (complete) *complete = false; return {}; }
    roster.supportsSteadyRateProxy &= resolved;
    auto report = m_report.analyzeRosterForComparison(roster, key == QLatin1String("painted"),
                                                      secondsPerKill);
    if (complete) *complete = resolved && !report.value(QStringLiteral("uncertain")).toBool();
    return report;
}

void SpawnPlanner::refreshComparison()
{
    m_comparisonTimer.stop();
    const QString prefix(1, QChar(0x1f));
    const QString respawnRateId = prefix + QStringLiteral("respawnsPerHour");
    const QString estimatedRespawnRateId = prefix + QStringLiteral("estimatedRespawnsPerHour");
    const bool hasPaceAssumption = std::any_of(m_secondsPerKill.cbegin(), m_secondsPerKill.cend(),
        [](double seconds) { return seconds > 0.0; });
    QVariantList fields;
    for (const QVariant &value : m_report.fields()) {
        const QVariantMap field = value.toMap();
        if (field.value(QStringLiteral("type")).toString() == QLatin1String("number")) {
            fields.append(field);
            if (field.value(QStringLiteral("hourly")).toBool()) {
                auto hourlyField = field;
                hourlyField.insert(QStringLiteral("id"), prefix + QStringLiteral("hourly:") + field.value(QStringLiteral("id")).toString());
                hourlyField.insert(QStringLiteral("label"), field.value(QStringLiteral("hourlyLabel")).toString().isEmpty()
                    ? field.value(QStringLiteral("label")).toString() + tr(" per hour")
                    : field.value(QStringLiteral("hourlyLabel")).toString());
                hourlyField.insert(QStringLiteral("hourlyMetric"), true);
                if (hasPaceAssumption) {
                    hourlyField.insert(QStringLiteral("pacePair"), true);
                }
                fields.append(hourlyField);
                if (hasPaceAssumption) {
                    auto estimatedField = hourlyField;
                    estimatedField.insert(QStringLiteral("id"),
                        prefix + QStringLiteral("estimatedHourly:") + field.value(QStringLiteral("id")).toString());
                    const QString maxLabel = field.value(QStringLiteral("hourlyLabel")).toString().isEmpty()
                        ? field.value(QStringLiteral("label")).toString() + tr(" per hour")
                        : field.value(QStringLiteral("hourlyLabel")).toString();
                    estimatedField.insert(QStringLiteral("label"),
                        maxLabel.startsWith(QLatin1String("Max "))
                            ? tr("Estimated ") + maxLabel.mid(4)
                            : maxLabel + tr(" (estimated)"));
                    estimatedField.insert(QStringLiteral("paceEstimate"), true);
                    fields.append(estimatedField);
                }
            }
        } else if (field.value(QStringLiteral("type")).toString() == QLatin1String("category")
                   && field.value(QStringLiteral("summary")).toString() == QLatin1String("mix")) {
            fields.append(field);
        }
    }
    const bool hasKeyMetrics = std::any_of(fields.cbegin(), fields.cend(), [](const QVariant &value) {
        return value.toMap().value(QStringLiteral("prominent")).toBool();
    });
    QVariantMap maximumRate{{QStringLiteral("id"), respawnRateId},
        {QStringLiteral("label"), tr("Max kills per hour")},
        {QStringLiteral("description"), tr("Assumes every enabled spawn attempt succeeds and each creature is killed immediately.")},
        {QStringLiteral("type"), QStringLiteral("number")},
        {QStringLiteral("decimals"), 1}, {QStringLiteral("prominent"), hasKeyMetrics}};
    if (hasPaceAssumption) {
        maximumRate.insert(QStringLiteral("pacePair"), true);
        fields.prepend(QVariantMap{{QStringLiteral("id"), estimatedRespawnRateId},
            {QStringLiteral("label"), tr("Estimated kills per hour")},
            {QStringLiteral("description"), tr("Uses the time to kill you entered, including respawn waits.")},
            {QStringLiteral("type"), QStringLiteral("number")}, {QStringLiteral("decimals"), 1},
            {QStringLiteral("prominent"), hasKeyMetrics},
            {QStringLiteral("paceEstimate"), true}, {QStringLiteral("pacePair"), true}});
    }
    fields.prepend(maximumRate);
    fields.append(QVariantMap{{QStringLiteral("id"), prefix + QStringLiteral("spawnCount")},
        {QStringLiteral("label"), tr("Creatures")}, {QStringLiteral("type"), QStringLiteral("number")},
        {QStringLiteral("sortable"), true}});
    fields.append(QVariantMap{{QStringLiteral("id"), prefix + QStringLiteral("areaTiles")},
        {QStringLiteral("label"), tr("Area tiles")}, {QStringLiteral("type"), QStringLiteral("number")},
        {QStringLiteral("sortable"), true}});
    fields.append(QVariantMap{{QStringLiteral("id"), prefix + QStringLiteral("walkableTiles")},
        {QStringLiteral("label"), tr("Walkable tiles")}, {QStringLiteral("type"), QStringLiteral("number")},
        {QStringLiteral("sortable"), true}});
    fields.append(QVariantMap{{QStringLiteral("id"), prefix + QStringLiteral("identity")},
        {QStringLiteral("label"), tr("Category")}, {QStringLiteral("type"), QStringLiteral("category")},
        {QStringLiteral("sortable"), false}});
    QStringList keys;
    for (const QString &key : m_comparisonColumns) if (!keys.contains(key)) keys.append(key);
    if (!m_benchmarkKey.isEmpty() && !keys.contains(m_benchmarkKey)) keys.prepend(m_benchmarkKey);
    QVariantList columns;
    QVariantMap baselineValues, baselineHourly;
    QStringList baselineCompleteFields;
    bool baselineComplete = false;
    QVariantMap baseline;
    if (!m_benchmarkKey.isEmpty()) {
        baseline = analyzeForComparison(m_benchmarkKey, &baselineComplete,
                                        m_secondsPerKill.value(m_benchmarkKey, 0.0));
        baselineValues = baseline.value(QStringLiteral("fields")).toMap();
        baselineHourly = baseline.value(QStringLiteral("hourly")).toMap();
        baselineCompleteFields = baseline.value(QStringLiteral("_completeNumericFields")).toStringList();
        baselineValues.insert(prefix + QStringLiteral("spawnCount"), baseline.value(QStringLiteral("monsterCount")));
        baselineValues.insert(prefix + QStringLiteral("areaTiles"), baseline.value(QStringLiteral("areaTileCount")));
        baselineValues.insert(prefix + QStringLiteral("walkableTiles"), baseline.value(QStringLiteral("walkableTileCount")));
    }
    const auto displayLabel = [&](const QString &key, const QVariantMap &report) {
        const QString reportName = report.value(QStringLiteral("name")).toString();
        if (!reportName.isEmpty()) return reportName;
        if (key == QLatin1String("painted")) return tr("Painted area");
        if (key.startsWith(QLatin1String("group:"))) {
            const QString id = key.mid(6);
            for (const Group &group : m_groups) if (group.id == id) return group.name;
            return tr("Missing group %1").arg(id);
        }
        if (key.startsWith(QLatin1String("blacktek:"))) {
            const QString suffix = key.mid(9);
            const qsizetype divider = zoneReferenceDivider(suffix);
            if (divider >= 0) return suffix.mid(divider + 1);
        }
        if (key.startsWith(QLatin1String("legacy:"))) {
            const auto parts = key.mid(7).split(QLatin1Char(':'));
            if (parts.size() == 3) return tr("Legacy spawn at %1, %2, floor %3").arg(parts.at(0), parts.at(1), parts.at(2));
        }
        return key;
    };
    for (const QString &key : keys) {
        const bool isBenchmark = key == m_benchmarkKey;
        bool complete = isBenchmark && baselineComplete;
        const QVariantMap report = isBenchmark ? baseline : analyzeForComparison(
            key, &complete, m_secondsPerKill.value(key, 0.0));
        const QVariantMap values = report.value(QStringLiteral("fields")).toMap();
        const QStringList completeFields = report.value(QStringLiteral("_completeNumericFields")).toStringList();
        const QVariantMap hourly = report.value(QStringLiteral("hourly")).toMap();
        const QVariant monsterCount = report.value(QStringLiteral("monsterCount"));
        QVariantMap numeric, deltas;
        QStringList incompleteFields;
        for (const QVariant &fieldValue : fields) {
            const QString id = fieldValue.toMap().value(QStringLiteral("id")).toString();
            const QString hourlyPrefix = prefix + QStringLiteral("hourly:");
            const QString estimatedHourlyPrefix = prefix + QStringLiteral("estimatedHourly:");
            if (id == respawnRateId) {
                const QVariant value = report.value(QStringLiteral("respawnsPerHour"));
                const QVariant reference = baseline.value(QStringLiteral("respawnsPerHour"));
                if (value.isValid()) {
                    numeric.insert(id, value);
                    if (reference.isValid()) deltas.insert(id, value.toDouble() - reference.toDouble());
                } else {
                    incompleteFields.append(id);
                }
                continue;
            }
            if (id == estimatedRespawnRateId) {
                const QVariant value = report.value(QStringLiteral("estimatedRespawnsPerHour"));
                const QVariant reference = baseline.value(QStringLiteral("estimatedRespawnsPerHour"));
                if (value.isValid()) {
                    numeric.insert(id, value);
                    if (reference.isValid()) deltas.insert(id, value.toDouble() - reference.toDouble());
                } else {
                    incompleteFields.append(id);
                }
                continue;
            }
            if (id.startsWith(estimatedHourlyPrefix)) {
                const QString sourceId = id.mid(estimatedHourlyPrefix.size());
                const QVariant value = report.value(QStringLiteral("estimatedHourly")).toMap().value(sourceId);
                const QVariant reference = baseline.value(QStringLiteral("estimatedHourly")).toMap().value(sourceId);
                if (value.isValid()) numeric.insert(id, value);
                else incompleteFields.append(id);
                if (value.isValid() && reference.isValid())
                    deltas.insert(id, value.toDouble() - reference.toDouble());
                continue;
            }
            if (id == prefix + QLatin1String("identity")) {
                const QString identity = report.value(QStringLiteral("identity")).toString();
                if (!identity.isEmpty()) numeric.insert(id, identity);
                if (!complete || identity.isEmpty()) incompleteFields.append(id);
                continue;
            }
            const QVariantMap fieldDefinition = fieldValue.toMap();
            if (fieldDefinition.value(QStringLiteral("type")).toString() == QLatin1String("category")) {
                const QVariant value = values.value(id);
                const bool known = report.value(QStringLiteral("mixes")).toMap().contains(id);
                if (value.isValid()) numeric.insert(id, value);
                if (!known || !complete) incompleteFields.append(id);
                continue;
            }
            if (id == prefix + QLatin1String("spawnCount")) {
                if (monsterCount.isValid()) numeric.insert(id, monsterCount);
                if (!monsterCount.isValid() || !complete) incompleteFields.append(id);
                if (monsterCount.isValid() && complete && baselineComplete && baselineValues.value(id).isValid())
                    deltas.insert(id, monsterCount.toLongLong() - baselineValues.value(id).toLongLong());
                continue;
            }
            if (id == prefix + QLatin1String("areaTiles") || id == prefix + QLatin1String("walkableTiles")) {
                const QString property = id == prefix + QLatin1String("areaTiles")
                    ? QStringLiteral("areaTileCount") : QStringLiteral("walkableTileCount");
                const QVariant value = report.value(property);
                if (value.isValid()) numeric.insert(id, value);
                if (!value.isValid() || !complete) incompleteFields.append(id);
                const QVariant baseline = baselineValues.value(id);
                if (value.isValid() && complete && baselineComplete && baseline.isValid())
                    deltas.insert(id, value.toDouble() - baseline.toDouble());
                continue;
            }
            if (id.startsWith(hourlyPrefix)) {
                const QString sourceId = id.mid(hourlyPrefix.size());
                const QVariant value = hourly.value(sourceId);
                const QVariant baseline = baselineHourly.value(sourceId);
                if (value.isValid()) numeric.insert(id, value);
                else incompleteFields.append(id);
                if (!complete && !incompleteFields.contains(id)) incompleteFields.append(id);
                if (complete && baselineComplete && value.isValid() && baseline.isValid())
                    deltas.insert(id, value.toDouble() - baseline.toDouble());
                continue;
            }
            const QVariant value = values.value(id);
            if (!value.isValid() || !value.canConvert<double>()) {
                incompleteFields.append(id);
                continue;
            }
            const double number = value.toDouble();
            if (!std::isfinite(number)) continue;
            numeric.insert(id, number);
            if (!complete || !completeFields.contains(id)) incompleteFields.append(id);
            if (complete && baselineComplete && completeFields.contains(id) && baselineCompleteFields.contains(id)
                && baselineValues.value(id).isValid()
                && baselineValues.value(id).canConvert<double>()) {
                const double base = baselineValues.value(id).toDouble();
                if (std::isfinite(base)) deltas.insert(id, number - base);
            }
        }
        QVariantMap row{{QStringLiteral("key"), key},
            {QStringLiteral("label"), displayLabel(key, report)},
            {QStringLiteral("complete"), complete}, {QStringLiteral("values"), numeric},
            {QStringLiteral("hourly"), hourly}, {QStringLiteral("spawnCount"), monsterCount},
            {QStringLiteral("estimatedHourly"), report.value(QStringLiteral("estimatedHourly"))},
            {QStringLiteral("identity"), report.value(QStringLiteral("identity"))},
            {QStringLiteral("identityDescription"), report.value(QStringLiteral("identityDescription"))},
            {QStringLiteral("categoryMixes"), report.value(QStringLiteral("mixes"))},
            {QStringLiteral("completeFields"), QStringList{}},
            {QStringLiteral("incompleteFields"), incompleteFields}, {QStringLiteral("deltas"), deltas}};
        const double secondsPerKill = m_secondsPerKill.value(key, 0.0);
        if (secondsPerKill > 0.0)
            row.insert(QStringLiteral("secondsPerKill"), secondsPerKill);
        QStringList rowCompleteFields;
        for (const QVariant &field : fields) {
            const QString id = field.toMap().value(QStringLiteral("id")).toString();
            if (numeric.contains(id) && !incompleteFields.contains(id)) rowCompleteFields.append(id);
        }
        row.insert(QStringLiteral("completeFields"), rowCompleteFields);
        QStringList hourlyComplete;
        for (auto it = hourly.cbegin(); it != hourly.cend(); ++it) hourlyComplete.append(it.key());
        row.insert(QStringLiteral("hourlyCompleteFields"), hourlyComplete);
        columns.append(row);
    }
    m_comparison = {{QStringLiteral("benchmarkKey"), m_benchmarkKey},
        {QStringLiteral("fields"), fields}, {QStringLiteral("columns"), columns}};
    emit comparisonChanged();
}

QString SpawnPlanner::createGroup(const QString &name, const QString &purpose)
{
    if (!canSavePlans()) return {};
    const QString cleanName = name.trimmed();
    if (cleanName.isEmpty()) return {};
    Group group{QUuid::createUuid().toString(QUuid::WithoutBraces), cleanName, purpose.trimmed(), {}};
    m_groups.append(group); m_selectedGroup = group.id; refreshGroups(); savePlans(); refreshComparison();
    return group.id;
}

bool SpawnPlanner::renameGroup(const QString &id, const QString &name, const QString &purpose)
{
    if (!canSavePlans()) return false;
    for (Group &group : m_groups) if (group.id == id) {
        if (name.trimmed().isEmpty()) return false;
        group.name = name.trimmed(); group.purpose = purpose.trimmed();
        refreshGroups(); savePlans(); refreshComparison(); return true;
    }
    return false;
}

bool SpawnPlanner::removeGroup(const QString &id)
{
    if (!canSavePlans()) return false;
    const auto oldSize = m_groups.size();
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(), [&](const Group &g) { return g.id == id; }), m_groups.end());
    if (m_groups.size() == oldSize) return false;
    const QString key = QStringLiteral("group:") + id;
    m_comparisonColumns.removeAll(key);
    m_secondsPerKill.remove(key);
    if (m_benchmarkKey == key) m_benchmarkKey.clear();
    if (m_selectedGroup == id) m_selectedGroup.clear();
    refreshGroups(); savePlans(); refreshComparison(); return true;
}

bool SpawnPlanner::addGroupZones(const QString &id, const QStringList &keys)
{
    if (!canSavePlans()) return false;
    if (m_mapTimer.isActive()) refreshOverview();
    for (Group &group : m_groups) if (group.id == id) {
        for (const QString &key : keys) {
            if (key.startsWith(QLatin1String("group:")) || group.members.contains(key) || !m_index) continue;
            if (std::any_of(m_index->zones().rosters.cbegin(), m_index->zones().rosters.cend(),
                            [&](const auto &roster) { return roster.key == key; })) group.members.append(key);
        }
        refreshGroups(); savePlans(); refreshComparison(); return true;
    }
    return false;
}

bool SpawnPlanner::removeGroupMember(const QString &id, const QString &key)
{
    if (!canSavePlans()) return false;
    for (Group &group : m_groups) if (group.id == id && group.members.removeAll(key)) {
        refreshGroups(); savePlans(); refreshComparison(); return true;
    }
    return false;
}

bool SpawnPlanner::relinkGroupMember(const QString &id, const QString &oldKey, const QString &newKey)
{
    if (!canSavePlans() || !m_index || std::none_of(m_index->zones().rosters.cbegin(), m_index->zones().rosters.cend(), [&](const auto &r) { return r.key == newKey; })) return false;
    for (Group &group : m_groups) if (group.id == id && group.members.contains(oldKey)) {
        const int at = group.members.indexOf(oldKey);
        if (!group.members.contains(newKey)) group.members[at] = newKey; else group.members.removeAt(at);
        refreshGroups(); savePlans(); refreshComparison(); return true;
    }
    return false;
}

void SpawnPlanner::selectGroup(const QString &id)
{
    if (!id.isEmpty() && std::none_of(m_groups.cbegin(), m_groups.cend(), [&](const Group &g) { return g.id == id; })) return;
    m_selectedGroup = id;
    refreshGroupReport();
}

void SpawnPlanner::setBenchmark(const QString &key)
{
    if (!canSavePlans()) return;
    if (key == QLatin1String("painted") || key == m_benchmarkKey) return;
    if (m_mapTimer.isActive()) refreshOverview();
    if (!key.isEmpty()) { SpawnAnalysisRosters::Roster roster; if (!resolveScope(key, &roster)) return; }
    // The pinned column can come from a report or an older sidecar without
    // being in the regular columns. Clearing the reference keeps it visible.
    if (!m_benchmarkKey.isEmpty() && !m_comparisonColumns.contains(m_benchmarkKey))
        m_comparisonColumns.prepend(m_benchmarkKey);
    m_benchmarkKey = key;
    savePlans();
    refreshComparison();
}

void SpawnPlanner::addComparisonColumn(const QString &key)
{
    if (key.isEmpty()) return;
    if (key != QLatin1String("painted") && m_mapTimer.isActive()) refreshOverview();
    if (key == QLatin1String("painted")) {
        if (!m_view || m_view->spawnAnalysisFootprint().isEmpty()) return;
    } else { if (!canSavePlans()) return; SpawnAnalysisRosters::Roster roster; if (!resolveScope(key, &roster)) return; }
    if (!m_comparisonColumns.contains(key)) m_comparisonColumns.append(key);
    if (key != QLatin1String("painted")) savePlans();
    refreshComparison();
}

void SpawnPlanner::removeComparisonColumn(const QString &key)
{
    if (key != QLatin1String("painted") && !canSavePlans()) return;
    if (key == m_benchmarkKey) m_benchmarkKey.clear();
    m_comparisonColumns.removeAll(key);
    m_secondsPerKill.remove(key);
    if (key != QLatin1String("painted")) savePlans();
    refreshComparison();
}

bool SpawnPlanner::setComparisonSecondsPerKill(const QString &key, double seconds)
{
    if (key.isEmpty() || !std::isfinite(seconds) || seconds < 0.0 || seconds > 3600.0)
        return false;
    const bool knownColumn = key == m_benchmarkKey || m_comparisonColumns.contains(key);
    if (!knownColumn) return false;
    if (seconds == 0.0) {
        if (!m_secondsPerKill.remove(key)) return true;
    } else if (m_secondsPerKill.value(key, 0.0) == seconds) {
        return true;
    } else {
        m_secondsPerKill.insert(key, seconds);
    }
    refreshComparison();
    return true;
}

void SpawnPlanner::moveComparisonColumn(const QString &key, int index)
{
    if (!canSavePlans()) return;
    const auto movable = [this](const QString &column) {
        return column != m_benchmarkKey && column != QLatin1String("painted");
    };
    QStringList ordered;
    for (const auto &column : m_comparisonColumns) {
        if (movable(column)) ordered.append(column);
    }
    const qsizetype old = ordered.indexOf(key);
    if (old < 0) return;
    const qsizetype target = qBound(qsizetype(0), qsizetype(index), ordered.size() - 1);
    if (target == old) return;
    ordered.move(old, target);
    qsizetype next = 0;
    for (auto &column : m_comparisonColumns) {
        if (movable(column)) column = ordered.at(next++);
    }
    savePlans(); refreshComparison();
}

void SpawnPlanner::setOverlay(const QString &fieldId, const QVariantList &filters)
{
    m_overlayFieldId = fieldId;
    m_overlayFilters = filters;
    refreshOverlay();
}

void SpawnPlanner::clearOverlay()
{
    m_overlayFieldId.clear();
    m_overlayFilters.clear();
    m_overlayFields.clear();
    m_overlayLegend.clear();
    m_overlayMatchCount = 0;
    if (m_view) {
        m_view->stopSpawnPlannerInspection();
        m_view->setSpawnPlannerOverlay({});
    }
    emit overlayChanged();
}

void SpawnPlanner::refreshOverlay()
{
    m_overlayFields.clear();
    m_overlayLegend.clear();
    m_overlayMatchCount = 0;
    QVariantList overlayRows;
    if (m_report.isLoaded()) {
        const auto built = SpawnPlannerOverlay::build(m_report.fields(), m_zones,
                                                       m_overlayFieldId, m_overlayFilters);
        m_overlayFields = built.fields;
        m_overlayLegend = built.legend;
        if (m_index && !m_overlayFieldId.isEmpty()) {
            for (const auto &indexed : m_index->indexedRosters()) {
                const auto color = built.colors.constFind(indexed.roster.key);
                if (color == built.colors.cend()) continue;
                QVariantList areas;
                for (const auto &area : indexed.areas) {
                    areas.append(QVariantMap{{QStringLiteral("minX"), area.minX},
                        {QStringLiteral("minY"), area.minY}, {QStringLiteral("maxX"), area.maxX},
                        {QStringLiteral("maxY"), area.maxY}, {QStringLiteral("minZ"), area.minZ},
                        {QStringLiteral("maxZ"), area.maxZ}});
                }
                overlayRows.append(QVariantMap{{QStringLiteral("key"), indexed.roster.key},
                    {QStringLiteral("color"), color.value()}, {QStringLiteral("areas"), areas}});
            }
        }
        m_overlayMatchCount = built.colors.size();
    }
    if (m_view) m_view->setSpawnPlannerOverlay(overlayRows);
    emit overlayChanged();
}
