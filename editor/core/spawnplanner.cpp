#include "spawnplanner.h"

#include "mapview.h"
#include "../../libs/otformats/otbreader.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSettings>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>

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
}

SpawnPlanner::SpawnPlanner(QObject *parent) : QObject(parent)
{
    m_mapTimer.setSingleShot(true);
    m_mapTimer.setInterval(150);
    connect(&m_mapTimer, &QTimer::timeout, this, &SpawnPlanner::refreshOverview);
    m_areaTimer.setSingleShot(true);
    m_areaTimer.setInterval(120);
    connect(&m_areaTimer, &QTimer::timeout, this, &SpawnPlanner::refreshScope);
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
    });
    attachReader();
}

void SpawnPlanner::clearDocument()
{
    m_mapTimer.stop();
    m_areaTimer.stop();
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
    m_selectedZone.clear();
    m_paintedArea = false;
    clearCatalogue();
    emit overviewChanged();
    emit scopeChanged();
}

void SpawnPlanner::close()
{
    if (m_view) {
        disconnect(m_view, nullptr, this, nullptr);
        m_view->stopSpawnAnalysisPainting();
        m_view->setSpawnAnalysisFootprintVisible(false);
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
    connect(reader, &OtbmReader::filePathChanged, this, [this] {
        if (!m_reader || m_reader->isLoading()) return;
        discoverCatalogue();
        refreshOverview();
    });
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
        clearCatalogue();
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
                entry = row;
            }
        }
        if (!m_paintedArea && !byKey.contains(m_selectedZone))
            m_selectedZone = m_zones.isEmpty() ? QString() : m_zones.first().toMap().value(QStringLiteral("key")).toString();
    } else {
        m_selectedZone.clear();
    }
    emit overviewChanged();
    refreshScope();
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
