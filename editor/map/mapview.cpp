
#include "mapview.h"
#include "mapview_p.h"
#include "loadprofile.h"
#include "doodadimage.h"

#include <QBuffer>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QWheelEvent>
#include <QCursor>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QTimer>
#include <QPointer>
#include <QThread>
#include <QGuiApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <algorithm>
#include <bitset>
#include <climits>
#include <cmath>
#include <cstring>
#include <vector>
#include <QtConcurrent/QtConcurrentRun>

OtbmItemTypes MapView::mapItemTypes() const
{
    auto types = m_otb ? m_otb->otbmItemTypes() : OtbmItemTypes{};
    if (const auto *brushes = m_brushController.store()) {
        types.houseGeometryKnown = true;
        for (int id = 1; id <= 65535; ++id) {
            types.walls.set(id, brushes->isWallBrushItem(id));
            types.tables.set(id, brushes->isTableBrushItem(id));
            types.doors.set(id, brushes->isDoorItem(id));
        }
    }
    return types;
}

namespace {
QString mapViewSettingsKey(const QString &path)
{
    if (path.isEmpty()) return {};
    const QFileInfo file(path);
    QString identity = file.canonicalFilePath();
    if (identity.isEmpty()) identity = file.absoluteFilePath();
    identity = QDir::cleanPath(identity);
#ifdef Q_OS_WIN
    identity = identity.toCaseFolded();
#endif
    return QStringLiteral("mapViews/") + QString::fromLatin1(
        QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex());
}
}

MapView::MapView(QQuickItem *parent)
    : QQuickItem(parent)
{

    setFlag(ItemHasContents, false);

    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    m_effectClock.start();
    // Throttle status-bar hover updates to avoid flooding QML bindings.
    m_hoverEmitTimer = new QTimer(this);
    m_hoverEmitTimer->setSingleShot(true);
    m_hoverEmitTimer->setInterval(50);
    connect(m_hoverEmitTimer, &QTimer::timeout, this, [this] { emit hoverChanged(); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, &MapView::saveViewPosition);
    connect(this,&MapView::luaPreviewChanged,this,[this]{m_generationPatch.clear();emit generationPreviewChanged();});
    connect(this,&MapView::readersChanged,this,[this]{
        invalidateMapQuery();
        invalidateGeneration();m_generationMask.clear();m_generationPaths.clear();m_generationDrawing=false;
        emit generationMaskChanged();
    });
    startWorker();
}

void MapView::saveViewPosition()
{
    // Do not replace a remembered view with the empty canvas of a pending load.
    if (!m_viewPositionReady || !m_otbm || !m_otbm->isLoaded() || m_otbm->isLoading())
        return;
    const QString key = mapViewSettingsKey(m_otbm->filePath());
    if (key.isEmpty()) return;
    QSettings settings;
    settings.setValue(key, QVariantMap{
        {QStringLiteral("x"), m_navigationController.originX()},
        {QStringLiteral("y"), m_navigationController.originY()},
        {QStringLiteral("z"), floor()},
        {QStringLiteral("tileSize"), tileSize()}});
    settings.sync();
}

bool MapView::restoreViewPosition()
{
    if (!m_otbm || !m_otbm->isLoaded()) return false;
    const QString key = mapViewSettingsKey(m_otbm->filePath());
    if (key.isEmpty()) return false;
    const QVariantMap state = QSettings().value(key).toMap();
    bool validX = false, validY = false, validZ = false, validSize = false;
    const double x = state.value(QStringLiteral("x")).toDouble(&validX);
    const double y = state.value(QStringLiteral("y")).toDouble(&validY);
    const int z = state.value(QStringLiteral("z")).toInt(&validZ);
    const int size = state.value(QStringLiteral("tileSize")).toInt(&validSize);
    if (!validX || !validY || !validZ || !validSize || !std::isfinite(x)
        || !std::isfinite(y) || std::abs(x) > INT_MAX / 2.0
        || std::abs(y) > INT_MAX / 2.0 || z < 0 || z > 15 || size < 1 || size > 256)
        return false;
    setTileSize(size);
    setFloor(z);
    m_navigationController.originX() = x;
    m_navigationController.originY() = y;
    return true;
}

const QImage &MapView::minimapImage()
{
    return m_minimapService.image(m_navigationController.floor(), m_chunkStore.tiles(), m_otb, m_dat);
}

void MapView::minimapUpdateTile(int x, int y, int z)
{
    m_minimapService.updateTile(x, y, z, m_otbm ? m_otbm->tileAt(x, y, z) : nullptr,
                                m_otb, m_dat);
}

void MapView::setShowAnimations(bool on)
{
    if (m_showAnimations == on) return;
    m_showAnimations = on;

    clearChunkQuadCache();
    ++m_dataVersion;
    emit showAnimationsChanged();
    emit contentUpdated(); update();
}

void MapView::animTick()
{
    // Serialize with chunk construction: the worker must use the same phase
    // clock as the dependency index that is about to be invalidated.
    std::lock_guard<std::recursive_mutex> dataLock(m_dataMutex);
    const int frame = static_cast<int>(m_effectClock.elapsed() / 16);
    if (frame == m_animFrame) return;
    m_animFrame = frame;
    if (!m_showAnimations || !m_dat) return;

    QSet<quint16> used = m_luaPreviewAnimationItems;
    {
        std::lock_guard<std::mutex> lock(m_chunkStore.cacheMutex());
        for (const auto &floor : m_chunkStore.animationItems())
            for (const auto &ids : floor) used.unite(ids);
    }
    QSet<quint16> changed;
    for (quint16 id : used) {
        const auto *item = m_dat->itemByClientId(id);
        if (!item) continue;
        const int phase = item->animationFrameAt(quint64(frame) * 16);
        if (m_animationPhases.value(id, -1) != phase) changed.insert(id);
        m_animationPhases[id] = phase;
    }
    if (changed.isEmpty()) return;

    bool invalidated = false;
    {
        std::lock_guard<std::mutex> lock(m_chunkStore.cacheMutex());
        QVector<QPair<int,quint64>> dirty;
        for (auto floor=m_chunkStore.animationItems().cbegin(); floor!=m_chunkStore.animationItems().cend(); ++floor)
            for (auto chunk=floor->cbegin(); chunk!=floor->cend(); ++chunk) {
                for (quint16 id : chunk.value()) if (changed.contains(id)) {
                    dirty.append({floor.key(),chunk.key()});break;
                }
            }
        for (const auto &[z,key] : dirty) {
            if (m_chunkStore.removeChunkLocked(z,key)) {
                m_chunkStore.versions()[z].remove(key);
                m_chunkStore.dirtyChunks().insert({z,key});
                invalidated = true;
            }
        }
    }
    if (invalidated) m_chunkStore.cacheVersion().fetch_add(1,std::memory_order_relaxed);
    // Includes detached previews and Lua previews, even outside the editor view.
    ++m_dataVersion;
    emit contentUpdated();update();
}

void MapView::setShowLowerFloors(bool on)
{
    if (m_showLowerFloors == on) return;
    m_showLowerFloors = on;

    emit showLowerFloorsChanged();
    emit contentUpdated(); update();
}

bool MapView::loadMap(const QString &path, bool blackTek, bool recovery)
{
    if (!m_otbm || path.trimmed().isEmpty() || m_otbm->isLoading()) return false;
    saveViewPosition();
    m_initialViewToken.store(0);
    m_optionalBorderTiles.clear();
    m_optionalBorderOverrides.clear();

    OtbmReader *target = m_otbm;
    const OtbmItemTypes itemTypes = mapItemTypes();
    if (m_mapLoadCancel) m_mapLoadCancel->store(true, std::memory_order_release);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    m_mapLoadCancel = cancel;
    target->beginBackgroundLoad();
    const quint64 generation = m_mapLoadGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
    QPointer<MapView> guard(this);
    QPointer<OtbmReader> targetGuard(target);
    QThread *guiThread = thread();

    struct LoadResult {
        std::unique_ptr<OtbmReader> reader;
        MapFloorTileIndex floorIndex;
        MapFloorBoundsIndex bounds;
        MapSpawnIndexService::FloorCenters spawnCenters;
        std::bitset<65536> serverIdBits;
        QVector<uint16_t> serverIds;
        QString error;
    };
    auto result = std::make_shared<LoadResult>();

    // Qt-managed workers also own Qt thread-local state during teardown.
    (void)QtConcurrent::run([guard, targetGuard, guiThread, generation, path, result, cancel, itemTypes, blackTek, recovery] {
        result->reader = std::make_unique<OtbmReader>();
        result->reader->setItemTypes(itemTypes);
        result->reader->setBlackTekSpawnMode(blackTek, recovery);
        const auto publishProgress = [guard, targetGuard, generation](int value, const QString &stage) {
            if (!guard || !targetGuard) return;
            QMetaObject::invokeMethod(guard, [guard, targetGuard, generation, value, stage] {
                if (!guard || !targetGuard
                    || guard->m_mapLoadGeneration.load(std::memory_order_acquire) != generation)
                    return;
                targetGuard->reportLoadingProgress(value, stage);
            }, Qt::QueuedConnection);
        };
        const auto parserProgress = [publishProgress, lastValue = -1,
                                     lastStage = QString()]
                                    (int value, const QString &stage) mutable {
            const int cappedValue = std::min(value, 70);
            if (cappedValue == lastValue && stage == lastStage) return;
            lastValue = cappedValue;
            lastStage = stage;
            publishProgress(cappedValue, stage);
        };

        if (!result->reader->loadFileDetached(
                path, parserProgress,
                [cancel] { return cancel->load(std::memory_order_acquire); })) {
            result->error = result->reader->errorString();
        } else {
            publishProgress(71, QStringLiteral("Building renderer tile index..."));
            LoadProfile::Scope timing(QStringLiteral("renderer_index"));
            const qsizetype totalTiles = static_cast<qsizetype>(result->reader->tiles().size());
            qsizetype indexedTiles = 0;
            int lastIndexProgress = -1;
            for (const OtbmTile &tile : result->reader->tiles()) {
                if ((indexedTiles++ & 0xFFF) == 0
                    && cancel->load(std::memory_order_acquire)) {
                    result->error = QStringLiteral("Loading cancelled");
                    result->floorIndex.clear();
                    break;
                }
                const int cx = static_cast<int>(tile.x) / 32;
                const int cy = static_cast<int>(tile.y) / 32;
                const quint64 key = (static_cast<quint64>(static_cast<quint32>(cx)) << 32)
                                  | static_cast<quint64>(static_cast<quint32>(cy));
                result->floorIndex[tile.z][key].push_back(&tile);
                result->bounds[tile.z].include(tile.x, tile.y);
                for (const OtbmMapItem &item : tile.items)
                    if (item.server_id != 0) result->serverIdBits.set(item.server_id);
                auto &floorSpawns = result->spawnCenters[tile.z];
                if (tile.spawn_radius > 0)
                    floorSpawns.push_back({tile.x, tile.y, tile.spawn_radius});
                if ((indexedTiles & 0x3FFF) == 0 && totalTiles > 0) {
                    const int progress = 71 + static_cast<int>(4 * indexedTiles / totalTiles);
                    if (progress != lastIndexProgress) {
                        lastIndexProgress = progress;
                        publishProgress(progress,
                            QStringLiteral("Building renderer tile index..."));
                    }
                }
            }
            result->serverIds.reserve(static_cast<qsizetype>(result->serverIdBits.count()));
            for (size_t serverId = 1; serverId < result->serverIdBits.size(); ++serverId)
                if (result->serverIdBits.test(serverId))
                    result->serverIds.push_back(static_cast<uint16_t>(serverId));
            qsizetype totalChunks = 0;
            for (auto floorIt = result->floorIndex.cbegin();
                 floorIt != result->floorIndex.cend(); ++floorIt)
                totalChunks += floorIt->size();
            qsizetype sortedChunks = 0;
            int lastSortProgress = -1;
            publishProgress(75, QStringLiteral("Sorting renderer chunks..."));
            for (auto floorIt = result->floorIndex.begin(); result->error.isEmpty()
                 && floorIt != result->floorIndex.end(); ++floorIt) {
                for (auto chunkIt = floorIt->begin(); chunkIt != floorIt->end(); ++chunkIt) {
                    auto &tiles = chunkIt.value();
                    std::sort(tiles.begin(), tiles.end(),
                              [](const OtbmTile *a, const OtbmTile *b) {
                                  return a->y != b->y ? a->y < b->y : a->x < b->x;
                              });
                    ++sortedChunks;
                    if ((sortedChunks & 0xFF) == 0 && totalChunks > 0) {
                        const int progress = 75 + static_cast<int>(2 * sortedChunks / totalChunks);
                        if (progress != lastSortProgress) {
                            lastSortProgress = progress;
                            publishProgress(progress,
                                QStringLiteral("Sorting renderer chunks..."));
                        }
                    }
                }
            }
            publishProgress(77, QStringLiteral("Attaching map document..."));
        }

        if (!guard) return;
        result->reader->moveToThread(guiThread);
        QMetaObject::invokeMethod(guard, [guard, targetGuard, generation, path, result] {
            if (!guard || !targetGuard
                || guard->m_mapLoadGeneration.load(std::memory_order_acquire) != generation)
                return;
            if (!result->error.isEmpty()) {
                targetGuard->failBackgroundLoad(result->error);
                emit guard->mapLoadFinished(false, path, result->error);
                return;
            }

            bool adopted = false;
            guard->stopSpawnAnalysisPainting();
            guard->clearSpawnAnalysisFootprint();
            guard->m_spawnAnalysisMapPath.clear();
            {
                std::lock_guard<std::recursive_mutex> lock(guard->m_dataMutex);
                guard->m_chunkStore.tiles() = std::move(result->floorIndex);
                guard->m_chunkStore.bounds() = result->bounds;
                guard->m_mapTileBounds = result->bounds;
                guard->m_chunkStore.dirtyBounds().clear();
                guard->m_chunkStore.indexedTileCount() =
                    static_cast<qsizetype>(result->reader->tiles().size());
                guard->m_spawnIndex.setPrebuilt(std::move(result->spawnCenters));
                guard->m_loadedMapServerIds = std::move(result->serverIds);
                guard->m_loadedMapServerIdsReady = true;
                guard->m_asyncFloorIndexReady = true;
                guard->m_viewPositionReady = false;
                adopted = targetGuard->adoptLoadedState(*result->reader);
                if (!adopted) guard->m_asyncFloorIndexReady = false;
            }
            if (!adopted) {
                const QString error = QStringLiteral("Could not attach the loaded map document");
                targetGuard->failBackgroundLoad(error);
                emit guard->mapLoadFinished(false, path, error);
                return;
            }
            emit guard->mapLoadFinished(true, path, QString());
        }, Qt::QueuedConnection);
    });
    return true;
}

void MapView::awaitInitialView()
{
    m_initialViewToken.store(++m_initialViewSequence);
    LoadProfile::record(QStringLiteral("await_initial_view"));
    emit contentUpdated();
    update();
}

void MapView::completeInitialView(quint64 token)
{
    if (!token || m_initialViewToken.load() != token || !m_otbm || !m_otbm->isLoaded()) return;
    m_initialViewToken.store(0);
    LoadProfile::record(QStringLiteral("first_complete_frame"));
    emit initialViewReady();
}

QVariantMap MapView::importMap(const QString &path, int offsetX, int offsetY,
                               int offsetZ,
                               bool importHouses, bool importSpawns,
                               int collisionMode)
{
    QVariantMap result;
    if (!m_otbm) {
        result.insert(QStringLiteral("success"), false);
        result.insert(QStringLiteral("error"), QStringLiteral("No destination map is loaded"));
        return result;
    }

    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        if (m_otb) m_otbm->setItemTypes(mapItemTypes());
        result = m_otbm->importFile(path, offsetX, offsetY, offsetZ,
                                    importHouses, importSpawns, collisionMode);
    }
    if (result.value(QStringLiteral("success")).toBool()) onMapLoaded();
    return result;
}

QVariantMap MapView::cleanupMap(bool invalidItems, bool emptyTiles,
                                bool invalidHouses, bool duplicateUniqueIds,
                                bool unusedHouses)
{
    QVariantMap result;
    if (!m_otbm || !m_otb) {
        result.insert(QStringLiteral("success"), false);
        result.insert(QStringLiteral("error"), QStringLiteral("Map or OTB data is not loaded"));
        return result;
    }

    QSet<uint16_t> validServerIds;
    if (invalidItems) {
        for (int id = 1; id <= 65535; ++id)
            if (m_otb->rowForServerId(id) >= 0)
                validServerIds.insert(static_cast<uint16_t>(id));
    }

    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        result = m_otbm->cleanupMap(validServerIds, invalidItems,
                                    emptyTiles, invalidHouses,
                                    duplicateUniqueIds, unusedHouses);
    }
    if (result.value(QStringLiteral("success")).toBool()) onMapLoaded();
    return result;
}

void MapView::rebuildAtlas()
{
    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    buildAtlasImage();
}

void MapView::setOtbm(OtbmReader *reader)
{
    if (m_otbm == reader) return;
    m_blackTekContextSelection.clear();
    stopSpawnAnalysisPainting();
    clearSpawnAnalysisFootprint();
    stopSpawnPlannerInspection();
    setSpawnPlannerOverlay({});
    m_spawnAnalysisMapPath.clear();
    if (m_blackTekZonePaintActive) stopBlackTekZonePainting();
    m_blackTekZonePreviewSource.clear();
    m_blackTekZonePreviewName.clear();
    ++m_metadataOverlayVersion;
    saveViewPosition();
    m_viewPositionReady = false;
    m_itemController.menuPending() = false;
    m_itemController.contextTargetsItem() = true;
    m_initialViewToken.store(0);
    if (m_otbm) disconnect(m_otbm, nullptr, this, nullptr);
    if (m_mapLoadCancel) m_mapLoadCancel->store(true, std::memory_order_release);
    m_mapLoadGeneration.fetch_add(1, std::memory_order_acq_rel);
    if (m_otbm && m_otbm->isLoading()) m_otbm->finishLoading(false);
    m_otbm = reader;
    if (m_otbm && m_otb) m_otbm->setItemTypes(mapItemTypes());
    m_optionalBorderTiles.clear();
    m_optionalBorderOverrides.clear();
    if (m_otbm) connect(m_otbm, &OtbmReader::loadedChanged, this, &MapView::onMapLoaded);
    if (m_otbm) connect(m_otbm, &OtbmReader::blackTekZonesChanged, this, [this] {
        if (!m_otbm || !m_otbm->isLoaded() || m_otbm->isLoading()
            || m_asyncFloorIndexReady)
            return;
        QVector<QPair<int, quint64>> changedChunks;
        {
            std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
            changedChunks = indexBlackTekSpawns();
            for (const auto &chunk : changedChunks)
                invalidateChunkQuads(chunk.first, chunk.second);
        }
        if (!changedChunks.isEmpty()) {
            updateCurrentFloor();
            m_chunkStore.cacheVersion().fetch_add(1, std::memory_order_relaxed);
            ++m_dataVersion;
        }
        ++m_metadataOverlayVersion;
        emit contentUpdated();
        update();
    });
    if (m_otbm) connect(m_otbm, &OtbmReader::mapChanged, this, &MapView::invalidateGeneration);
    if (m_otbm) connect(m_otbm, &OtbmReader::mapChanged, this,
        [this, enabled = m_otbm->numberedZonesEnabled()]() mutable {
            if (enabled == m_otbm->numberedZonesEnabled()) return;
            enabled = m_otbm->numberedZonesEnabled();
            if (!enabled && activeZone() == 64) setActiveZone(0);
            ++m_metadataOverlayVersion;
            emit contentUpdated(); update();
        });
    emit readersChanged();
    onMapLoaded();
}

void MapView::setSpawnAnalysisEraseMode(bool erase)
{
    if (m_spawnAnalysisEraseMode == erase) return;
    m_spawnAnalysisEraseMode = erase;
    emit spawnAnalysisPaintingChanged();
}

int MapView::spawnAnalysisFootprintFloorCount() const
{
    QSet<int> floors;
    for (quint64 key : m_spawnAnalysisFootprint)
        floors.insert(selZ(key));
    return floors.size();
}

QVariantList MapView::spawnAnalysisFootprintTiles() const
{
    QVariantList result;
    result.reserve(m_spawnAnalysisFootprint.size());
    for (quint64 key : m_spawnAnalysisFootprint)
        result.append(QVariantMap{{"x", selX(key)}, {"y", selY(key)}, {"z", selZ(key)}});
    return result;
}

void MapView::startSpawnAnalysisPainting()
{
    if (m_spawnAnalysisPainting) return;
    setSpawnAnalysisFootprintVisible(true);
    m_spawnAnalysisPainting = true;
    m_spawnAnalysisDrawing = false;
    emit spawnAnalysisPaintingChanged();
    emit contentUpdated();
    update();
}

void MapView::setSpawnAnalysisFootprintVisible(bool visible)
{
    if (m_spawnAnalysisFootprintVisible == visible) return;
    m_spawnAnalysisFootprintVisible = visible;
    ++m_metadataOverlayVersion;
    emit spawnAnalysisFootprintVisibilityChanged();
    emit contentUpdated();
    update();
}

void MapView::startSpawnPlannerInspection()
{
    if (m_spawnPlannerInspecting) return;
    // A planner click is an inspection action. Finish any in-progress painted
    // analysis stroke before taking ownership of map clicks.
    stopSpawnAnalysisPainting();
    m_spawnPlannerPreviousCursor = cursor();
    m_spawnPlannerInspecting = true;
    setCursor(Qt::CrossCursor);
    emit spawnPlannerInspectingChanged();
    emit contentUpdated();
    update();
}

void MapView::stopSpawnPlannerInspection()
{
    if (!m_spawnPlannerInspecting) return;
    m_spawnPlannerInspecting = false;
    if (m_spawnPlannerPreviousCursor.shape() != Qt::ArrowCursor) setCursor(m_spawnPlannerPreviousCursor);
    else unsetCursor();
    emit spawnPlannerInspectingChanged();
    emit contentUpdated();
    update();
}

void MapView::setSpawnPlannerOverlay(const QVariantList &zones)
{
    QVector<SpawnPlannerOverlayZone> next;
    next.reserve(zones.size());
    for (const QVariant &value : zones) {
        const QVariantMap row = value.toMap();
        SpawnPlannerOverlayZone zone;
        zone.key = row.value(QStringLiteral("key")).toString();
        zone.color = QColor(row.value(QStringLiteral("color")).toString());
        if (zone.key.isEmpty() || !zone.color.isValid()) continue;
        const QVariantList areas = row.value(QStringLiteral("areas")).toList();
        zone.areas.reserve(areas.size());
        for (const QVariant &areaValue : areas) {
            const QVariantMap area = areaValue.toMap();
            SpawnPlannerOverlayArea bounds;
            bounds.minX = area.value(QStringLiteral("minX")).toInt();
            bounds.minY = area.value(QStringLiteral("minY")).toInt();
            bounds.maxX = area.value(QStringLiteral("maxX")).toInt();
            bounds.maxY = area.value(QStringLiteral("maxY")).toInt();
            bounds.minZ = area.value(QStringLiteral("minZ")).toInt();
            bounds.maxZ = area.value(QStringLiteral("maxZ")).toInt();
            if (bounds.maxX < bounds.minX || bounds.maxY < bounds.minY
                || bounds.maxZ < bounds.minZ) continue;
            zone.areas.append(bounds);
        }
        if (!zone.areas.isEmpty()) next.append(std::move(zone));
    }
    m_spawnPlannerOverlay = std::move(next);
    ++m_metadataOverlayVersion;
    emit contentUpdated();
    update();
}

void MapView::stopSpawnAnalysisPainting()
{
    if (!m_spawnAnalysisPainting && !m_spawnAnalysisDrawing) return;
    m_spawnAnalysisPainting = false;
    m_spawnAnalysisDrawing = false;
    emit spawnAnalysisPaintingChanged();
    emit contentUpdated();
    update();
}

void MapView::clearSpawnAnalysisFootprint()
{
    if (m_spawnAnalysisFootprint.isEmpty()) return;
    m_spawnAnalysisFootprint.clear();
    ++m_metadataOverlayVersion;
    emit spawnAnalysisFootprintChanged();
    emit contentUpdated();
    update();
}

bool MapView::paintSpawnAnalysisAt(int cx, int cy, bool erase)
{
    bool changed = false;
    const int floor = m_spawnAnalysisDrawing
        ? m_spawnAnalysisStrokeFloor : m_navigationController.floor();
    for (int dy = -m_brushController.size(); dy <= m_brushController.size(); ++dy) {
        for (int dx = -m_brushController.size(); dx <= m_brushController.size(); ++dx) {
            if (!brushCovers(dx, dy)) continue;
            const int x = cx + dx;
            const int y = cy + dy;
            if (x < 0 || x > 65535 || y < 0 || y > 65535) continue;
            const quint64 key = selKey(x, y, floor);
            if (erase) {
                changed |= m_spawnAnalysisFootprint.remove(key) != 0;
            } else if (!m_spawnAnalysisFootprint.contains(key)) {
                m_spawnAnalysisFootprint.insert(key);
                changed = true;
            }
        }
    }
    return changed;
}

void MapView::setOtb(OtbReader *reader)
{
    if (m_otb == reader) return;
    if (m_otb) disconnect(m_otb, nullptr, this, nullptr);
    m_otb = reader;
    if (m_otb) {
        const auto updateTypes = [this] {
            invalidateMapQuery();
            invalidateGeneration();
            if (m_otbm) m_otbm->setItemTypes(mapItemTypes());
        };
        connect(m_otb, &OtbReader::loadedChanged, this, updateTypes);
        updateTypes();
    }
    emit readersChanged();
    onMapLoaded();
}

void MapView::setDat(DatReader *reader)
{
    if (m_dat == reader) return;
    m_dat = reader;
    m_animationPhases.clear();
    emit readersChanged();
    onMapLoaded();
}

void MapView::setSpr(SprReader *reader)
{
    if (m_spr == reader) return;
    m_spr = reader;
    emit readersChanged();
    onMapLoaded();
}

void MapView::setCreatureStore(CreatureStore *store)
{
    if (m_creatureStore == store) return;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (m_creatureStore) disconnect(m_creatureStore, nullptr, this, nullptr);
    m_creatureStore = store;
    if (store) {
        // Chunk workers read the creature definitions while building quads.
        // Keep them out of the model's reset/mutation interval.
        connect(store, &QAbstractItemModel::modelAboutToBeReset, this,
                [this] { m_dataMutex.lock(); });
        connect(store, &QAbstractItemModel::modelReset, this,
                [this] { m_dataMutex.unlock(); });
        // Emitted after imports, edits, removals and profile loads, even when
        // only an outfit changed and the number of creatures stayed the same.
        connect(store, &CreatureStore::countChanged,
                this, &MapView::refreshCreatures);
        connect(store, &QObject::destroyed, this, [this] {
            m_creatureStore = nullptr;
            refreshCreatures();
        });
    }
    refreshCreatures();
}

void MapView::refreshCreatures()
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    indexBlackTekSpawns();
    clearChunkQuadCache();
    ++m_dataVersion;
    if (m_creatureStore && m_otbm && m_otbm->isLoaded() && !m_otbm->isLoading()
        && m_otb && m_otb->isLoaded() && m_dat && m_dat->isLoaded()
        && m_spr && m_spr->isLoaded()) {
        queueAtlasSprites(MapAtlasService::collectSpriteIds(
            QVector<uint16_t>{}, m_otb, m_dat, m_creatureStore, 0));
    }
    // Chunks built before new sprites arrive must be refreshed again. Keep
    // this pending across atlas jobs when further edits queue more sprites.
    m_refreshCreaturesAfterAtlas = m_atlasBuilding;
    emit contentUpdated();
    update();
}

void MapView::setFloor(int floor)
{
    floor = std::clamp(floor, 0, 15);
    if (m_navigationController.floor() == floor) return;
    clearTerrainPreview();
    cancelLasso();
    if (m_spawnAnalysisDrawing) {
        m_spawnAnalysisDrawing = false;
        m_pointerMovePending = false;
    }
    m_navigationController.floor() = floor;
    if (m_selectionController.moving())
        m_selectionController.moveChanged() = m_selectionController.moveChanged() || m_navigationController.floor() != m_selectionController.moveSourceZ();
    emit floorChanged();
    if (!m_spawnAnalysisFootprint.isEmpty()) emit spawnAnalysisFootprintChanged();

    emit contentUpdated(); update();
}

void MapView::setTileSize(int size)
{
    size = std::clamp(size, 1, 256);
    if (m_navigationController.tileSize() == size) return;
    m_navigationController.tileSize() = size;
    emit tileSizeChanged();
    emit contentUpdated(); update();
}

QString MapView::doodadPreviewSource(int serverId) const
{
    if (!m_brushController.store() || !m_otb || !m_dat || !m_spr || serverId <= 0) return QString();
    const QString name = m_brushController.store()->doodadBrushForServerId(serverId);
    return doodadPreviewSourceForName(name);
}

QString MapView::doodadPreviewSourceForName(const QString &name) const
{
    if (!m_brushController.store() || !m_otb || !m_dat || !m_spr || name.isEmpty()) return QString();
    const QVector<BrushStore::DoodadTile> tiles = m_brushController.store()->doodadPreviewTiles(name);
    if (tiles.isEmpty()) return QString();

    const auto result = DoodadImage::compose(tiles,
        [this](int id) -> const ClientItem * {
            const int clientId = m_otb->clientIdForServerId(static_cast<uint16_t>(id));
            return clientId > 0 ? m_dat->itemByClientId(static_cast<uint16_t>(clientId)) : nullptr;
        }, [this](quint32 id) {
            const auto sprite = m_spr->loadSprite(id);
            return sprite ? sprite->image : QImage();
        });
    if (result.image.isNull()) return QString();

    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    result.image.save(&buf, "PNG");
    buf.close();
    return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}

void MapView::useDoodadBrush(const QString &name)
{
    BrushStore *store = m_brushController.store();
    if (!store || !store->isDoodadBrush(name)) return;
    if (m_groundClusterStampActive) cancelGroundClusterStamp();
    if (m_pathBuilder.active()) cancelPathBuilder();
    if (m_brushController.optionalBorderBrush()) {
        m_brushController.optionalBorderBrush() = false;
        emit optionalBorderModeChanged();
    }

    if (m_editController.selectionMode()) {
        m_editController.selectionMode() = false;
        emit selectionModeChanged();
    }
    if (m_editController.activeZone() != 0) {
        m_editController.activeZone() = 0;
        emit activeZoneChanged();
    }
    m_brushController.serverId() = store->prefabLookId(name);
    m_brushController.groundBrush().clear();
    m_brushController.wallBrush().clear();
    m_brushController.doodadBrush() = name;
    m_brushController.carpetBrush().clear();
    m_brushController.tableBrush().clear();
    m_brushController.doorBrushId() = 0;
    m_brushController.creatureBrush().clear();
    m_brushController.spawnBrush() = false;
    m_brushController.doodadVariant() = -1;
    m_brushController.doodadRotation() = 0;
    setCursor(Qt::CrossCursor);

    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        for (int id : store->doodadItemIds(name)) {
            int rotated = id;
            for (int turn = 0; turn < 4; ++turn) {
                ensureItemSprites(rotated);
                const int next = m_otb ? m_otb->rotateToForServerId(rotated) : 0;
                if (next <= 0 || next == rotated) break;
                rotated = next;
            }
        }
    }
    emit brushChanged();
    emit contentUpdated();
    update();
}

void MapView::setEraseMode(bool on)
{
    if (on && m_groundClusterStampActive) cancelGroundClusterStamp();
    if (m_editController.eraseMode() == on) return;
    m_editController.eraseMode() = on;
    setCursor((on || m_brushController.serverId() > 0 || m_editController.activeZone() != 0) ? Qt::CrossCursor : Qt::ArrowCursor);
    emit eraseModeChanged();
    emit contentUpdated(); update();
}

void MapView::setDoodadRotation(int quarterTurns)
{
    const int normalized = ((quarterTurns % 4) + 4) % 4;
    if (m_brushController.doodadRotation() == normalized) return;
    m_brushController.doodadRotation() = normalized;
    emit brushChanged();
    emit contentUpdated();
    update();
}

void MapView::rotateDoodadBrush()
{
    if (m_brushController.doodadBrush().isEmpty()) return;
    setDoodadRotation(m_brushController.doodadRotation() + 1);
}

void MapView::setOptionalBorderMode(bool on)
{
    if (on && m_groundClusterStampActive) cancelGroundClusterStamp();
    if (m_brushController.optionalBorderBrush() == on) return;
    if (on && m_pathBuilder.active()) cancelPathBuilder();

    if (on) {
        applyBrushServerId(0, false);
        m_brushController.creatureBrush().clear();
        m_brushController.spawnBrush() = false;
        m_brushController.houseBrush() = 0;
        m_brushController.houseExitMode() = false;
        if (m_editController.activeZone() != 0) {
            m_editController.activeZone() = 0;
            emit activeZoneChanged();
        }
        if (m_editController.selectionMode()) {
            m_editController.selectionMode() = false;
            emit selectionModeChanged();
        }
    }

    m_brushController.optionalBorderBrush() = on;
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    emit optionalBorderModeChanged();
    emit brushChanged();
    emit contentUpdated();
    update();
}

void MapView::setActiveZone(int zone)
{
    if (zone != 0 && m_blackTekZonePaintActive) stopBlackTekZonePainting();
    if (zone == 64 && (!m_otbm || !m_otbm->numberedZonesEnabled())) return;
    const quint32 z = static_cast<quint32>(zone < 0 ? 0 : zone);
    if (z != 0 && m_groundClusterStampActive) cancelGroundClusterStamp();
    if (z != 0 && m_pathBuilder.active()) cancelPathBuilder();
    if (m_editController.activeZone() == z) return;
    m_editController.activeZone() = z;
    if (z != 0) {

        if (m_brushController.optionalBorderBrush()) {
            m_brushController.optionalBorderBrush() = false;
            emit optionalBorderModeChanged();
        }

        if (m_brushController.serverId() != 0) {
            m_brushController.serverId() = 0;
            m_brushController.groundBrush().clear();
            m_brushController.wallBrush().clear();
            m_brushController.doodadBrush().clear();
            m_brushController.carpetBrush().clear();
            m_brushController.tableBrush().clear();
            m_brushController.doorBrushId() = 0;
            emit brushChanged();
        }
        if (m_editController.selectionMode()) { m_editController.selectionMode() = false; emit selectionModeChanged(); }
    }
    setCursor(z != 0 ? Qt::CrossCursor : Qt::ArrowCursor);
    emit activeZoneChanged();
    ++m_metadataOverlayVersion;
    emit contentUpdated(); update();
}

bool MapView::startBlackTekZonePainting(const QString &sourceFile, const QString &name)
{
    if (!m_otbm || !m_otbm->blackTekSpawnMode() || m_brushController.painting()
        || m_blackTekZonePaintActive) return false;
    const QVariantMap geometry = m_otbm->blackTekZoneGeometry(sourceFile, name);
    if (geometry.isEmpty()) return false;
    setEraseMode(false);
    m_blackTekZonePaintSource = sourceFile;
    m_blackTekZonePaintName = name;
    m_blackTekZonePaintOptions.clear();
    m_blackTekZonePaintNew = false;
    m_blackTekZonePaintActive = true;
    m_blackTekZoneStrokePositions.clear();
    forceActiveFocus(Qt::OtherFocusReason);
    if (m_editController.activeZone() != 0) {
        m_editController.activeZone() = 0;
        emit activeZoneChanged();
    }
    if (m_editController.selectionMode()) {
        m_editController.selectionMode() = false;
        emit selectionModeChanged();
    }
    setCursor(Qt::CrossCursor);
    emit blackTekZonePaintChanged();
    emit contentUpdated();
    update();
    return true;
}

bool MapView::startBlackTekZoneTypePainting(const QVariantMap &options)
{
    if (!m_otbm || !m_otbm->isLoaded() || !m_otbm->blackTekSpawnMode()
        || m_otbm->blackTekZoneFolder().isEmpty() || m_brushController.painting()
        || m_blackTekZonePaintActive)
        return false;
    const QString name = options.value(QStringLiteral("name")).toString().trimmed();
    const QString type = options.value(QStringLiteral("type")).toString().trimmed().toLower();
    if (name.isEmpty() || (type != QStringLiteral("world") && type != QStringLiteral("monster")
        && type != QStringLiteral("npc") && type != QStringLiteral("boss")
        && type != QStringLiteral("item")))
        return false;

    m_blackTekZonePaintSource.clear();
    m_blackTekZonePaintName = name;
    m_blackTekZonePaintOptions = options;
    m_blackTekZonePaintNew = true;
    m_blackTekZoneStrokePositions.clear();
    m_blackTekZonePaintActive = true;
    forceActiveFocus(Qt::OtherFocusReason);
    if (m_editController.activeZone() != 0) {
        m_editController.activeZone() = 0;
        emit activeZoneChanged();
    }
    if (m_editController.selectionMode()) {
        m_editController.selectionMode() = false;
        emit selectionModeChanged();
    }
    setCursor(Qt::CrossCursor);
    emit blackTekZonePaintChanged();
    emit contentUpdated();
    update();
    return true;
}

void MapView::advanceBlackTekZonePainting()
{
    if (!m_blackTekZonePaintActive || !blackTekZonePaintCanAdvance() || !m_otbm) return;
    if (m_brushController.painting()) {
        commitBlackTekZoneStroke();
        m_brushController.setPainting(false);
        m_dragDraw = false;
    }

    QSet<QString> names;
    for (const auto &entry : m_otbm->blackTekZoneEntries())
        names.insert(entry.toMap().value(QStringLiteral("name")).toString().toCaseFolded());

    static const QRegularExpression numberedName(QStringLiteral("^(.+?) ([0-9]{1,18})$"));
    const auto match = numberedName.match(m_blackTekZonePaintName);
    const QString base = match.hasMatch() ? match.captured(1) : m_blackTekZonePaintName;
    qulonglong number = match.hasMatch() ? match.captured(2).toULongLong() : 0;
    QString name;
    do {
        name = base + QLatin1Char(' ') + QString::number(++number);
    } while (names.contains(name.toCaseFolded()));

    m_blackTekZonePaintSource.clear();
    m_blackTekZonePaintName = name;
    m_blackTekZonePaintOptions.insert(QStringLiteral("name"), name);
    m_blackTekZonePaintNew = true;
    forceActiveFocus(Qt::OtherFocusReason);
    emit blackTekZonePaintChanged();
    emit contentUpdated();
    update();
}

void MapView::stopBlackTekZonePainting()
{
    if (!m_blackTekZonePaintActive) return;
    if (m_brushController.painting()) {
        commitBlackTekZoneStroke();
        m_brushController.setPainting(false);
        m_dragDraw = false;
    }
    m_blackTekZonePaintActive = false;
    m_blackTekZonePaintSource.clear();
    m_blackTekZonePaintName.clear();
    m_blackTekZonePaintOptions.clear();
    m_blackTekZonePaintNew = false;
    m_blackTekZoneStrokePositions.clear();
    ++m_blackTekPaintVersion;
    emit blackTekZonePaintPreviewChanged();
    setCursor(m_brushController.serverId() > 0 ? Qt::CrossCursor : Qt::ArrowCursor);
    emit blackTekZonePaintChanged();
    emit contentUpdated();
    update();
}

void MapView::setSelectionMode(bool on)
{
    if (on && m_groundClusterStampActive) cancelGroundClusterStamp();
    if (on && m_pathBuilder.active()) cancelPathBuilder();
    if (!on) {
        cancelLasso();
        if (m_selectionController.lassoMode()) {
            m_selectionController.lassoMode() = false;
            emit lassoModeChanged();
        }
    }
    if (m_editController.selectionMode() == on) return;
    m_editController.selectionMode() = on;
    if (on && m_brushController.optionalBorderBrush()) {
        m_brushController.optionalBorderBrush() = false;
        emit optionalBorderModeChanged();
    }

    setCursor(on && m_selectionController.lassoMode()
                  ? Qt::CrossCursor
                  : (on ? Qt::ArrowCursor
                        : (m_brushController.serverId() > 0
                               ? Qt::CrossCursor : Qt::ArrowCursor)));
    emit selectionModeChanged();
    emit contentUpdated(); update();
}

void MapView::setBrushStore(BrushStore *store)
{
    if (m_brushController.store() == store) return;
    if (m_brushController.store())
        disconnect(m_brushController.store(), &BrushStore::advancedBrushRenamed, this, nullptr);
    m_brushController.store() = store;
    if (store) {
        connect(store, &BrushStore::advancedBrushRenamed, this,
                [this](const QString &kind, const QString &oldName, const QString &newName) {
            if (!m_brushController.renameBrush(kind, oldName, newName)) return;
            emit brushChanged();
            emit contentUpdated();
            update();
        });
    }
}

void MapView::applyBrushServerId(int serverId, bool asBrush)
{
    if (serverId < 0) serverId = 0;
    if (serverId > 0 && m_groundClusterStampActive) cancelGroundClusterStamp();
    if (serverId > 0 && m_pathBuilder.active()) cancelPathBuilder();

    if (serverId > 0) {
        if (m_editController.selectionMode()) { m_editController.selectionMode() = false; emit selectionModeChanged(); }
        if (m_editController.activeZone() != 0) { m_editController.activeZone() = 0; emit activeZoneChanged(); }
        m_brushController.creatureBrush().clear();
        m_brushController.spawnBrush() = false;
    }
    m_brushController.serverId() = serverId;

    m_brushController.groundBrush() = (asBrush && m_brushController.store() && serverId > 0)
                              ? m_brushController.store()->groundBrushForServerId(serverId)
                              : QString();

    m_brushController.wallBrush() = (asBrush && m_brushController.store() && serverId > 0)
                            ? m_brushController.store()->wallBrushForServerId(serverId)
                            : QString();

    const QString prevDoodad = m_brushController.doodadBrush();
    m_brushController.doodadBrush() = (asBrush && m_brushController.store() && serverId > 0)
                              ? m_brushController.store()->doodadBrushForServerId(serverId)
                              : QString();
    m_brushController.carpetBrush() = (asBrush && m_brushController.store() && serverId > 0)
                              ? m_brushController.store()->carpetBrushForServerId(serverId)
                              : QString();
    m_brushController.tableBrush() = (asBrush && m_brushController.store() && serverId > 0)
                             ? m_brushController.store()->tableBrushForServerId(serverId)
                             : QString();
    m_brushController.doorBrushId() = (asBrush && m_brushController.store()
                           && m_brushController.store()->isDoorItem(serverId))
                              ? serverId : 0;
    if (m_brushController.doorBrushId() > 0) m_brushController.wallBrush().clear();

    if (m_brushController.doodadBrush() != prevDoodad) {
        m_brushController.doodadVariant() = -1;
        m_brushController.doodadRotation() = 0;
    }
    setCursor(serverId > 0 ? Qt::CrossCursor : Qt::ArrowCursor);
    if (serverId > 0) {
        if (m_brushController.optionalBorderBrush()) {
            m_brushController.optionalBorderBrush() = false;
            emit optionalBorderModeChanged();
        }
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        ensureItemSprites(serverId);

        if (!m_brushController.doodadBrush().isEmpty() && m_brushController.store())
            for (int id : m_brushController.store()->doodadItemIds(m_brushController.doodadBrush()))
                ensureItemSprites(id);
    }
    emit brushChanged();
    emit contentUpdated(); update();
}

void MapView::setLassoMode(bool on)
{
    if (m_selectionController.lassoMode() == on) return;
    cancelLasso();
    m_selectionController.lassoMode() = on;
    if (on && !m_editController.selectionMode())
        setSelectionMode(true);
    setCursor(on ? Qt::CrossCursor
                 : (m_editController.selectionMode() ? Qt::ArrowCursor
                                                     : cursor().shape()));
    emit lassoModeChanged();
    emit contentUpdated();
    update();
}

bool MapView::useGroundBrushName(const QString &name)
{
    if (!m_brushController.store() || name.trimmed().isEmpty()) return false;

    const int serverId = m_brushController.store()->pickGroundItem(name);
    if (serverId <= 0) return false;

    // Select the exact edited brush. Looking it up only by server ID is
    // ambiguous when custom brushes share a ground item.
    applyBrushServerId(serverId, true);
    m_brushController.groundBrush() = name;
    m_brushController.wallBrush().clear();
    m_brushController.doodadBrush().clear();
    m_brushController.carpetBrush().clear();
    m_brushController.tableBrush().clear();
    m_brushController.doorBrushId() = 0;
    emit brushChanged();
    emit contentUpdated();
    update();
    return true;
}

void MapView::onMapLoaded()
{
    if (!m_otbm || !m_otbm->isLoaded()) {
        stopSpawnAnalysisPainting();
        clearSpawnAnalysisFootprint();
        m_spawnAnalysisMapPath.clear();
    }
    if (m_otbm && m_otbm->isLoaded()) {
        const QString path = m_otbm->filePath();
        if (!m_spawnAnalysisMapPath.isEmpty() && m_spawnAnalysisMapPath != path) {
            stopSpawnAnalysisPainting();
            clearSpawnAnalysisFootprint();
        }
        m_spawnAnalysisMapPath = path;
    }
    if (m_blackTekZonePaintActive) stopBlackTekZonePainting();
    invalidateMapQuery();
    if (activeZone() == 64 && (!m_otbm || !m_otbm->numberedZonesEnabled())) setActiveZone(0);
    clearLuaPreview();
    clearTerrainPreview();
    const bool reportProgress = m_otbm && m_otbm->isLoading() && m_otbm->isLoaded();
    const bool preparedAsyncIndex = m_asyncFloorIndexReady;
    if (reportProgress && !preparedAsyncIndex)
        m_otbm->reportLoadingProgress(72, QStringLiteral("Indexing visible floors..."));
    if (m_asyncFloorIndexReady) {
        m_asyncFloorIndexReady = false;
        {
            std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
            indexBlackTekSpawns();
        }
        updateCurrentFloor();
        clearChunkQuadCache();
        ++m_dataVersion;
        m_minimapService.invalidate();
    } else {
        m_loadedMapServerIdsReady = false;
        m_loadedMapServerIds.clear();
        rebuildFloorIndex();
    }
    if (reportProgress)
        m_otbm->reportLoadingProgress(preparedAsyncIndex ? 78 : 75,
                                      QStringLiteral("Preparing map canvas..."));
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        // The controller finalizes the atlas after map adoption. Defer this
        // build so the same map is not queued twice during loading.
        if (reportProgress || !m_otbm || !m_otbm->isLoaded()) {
            // Keep the atlas until the profile identity is checked. Stop jobs
            // for the previous document without discarding reusable sprites.
            m_atlasBuildGeneration.fetch_add(1, std::memory_order_acq_rel);
            m_pendingAtlasSpriteIds.clear();
            if (m_atlasBuilding) {
                m_atlasBuilding = false;
                emit atlasBuildingChanged();
            }
        }
        else buildAtlasImage();
    }
    clearChunkQuadCache();
    m_floorDirty = true;
    emit atlasChanged();
    if (!m_otbm || !m_otbm->isLoaded()) {
        m_viewPositionReady = false;
        centerOnContent();
    } else if (!m_viewPositionReady) {
        if (!restoreViewPosition()) centerOnContent();
        m_viewPositionReady = true;
    }
    emit contentUpdated(); update();
}

void MapView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    emit contentUpdated(); update();
}

void MapView::centerOnContent()
{
    updateCurrentFloor();
    if (m_chunkStore.tiles().isEmpty()) {
        m_navigationController.originX() = 0;
        m_navigationController.originY() = 0;
        emit contentUpdated(); update();
        return;
    }
    const qreal viewTilesW = width() / std::max(1, m_navigationController.tileSize());
    const qreal viewTilesH = height() / std::max(1, m_navigationController.tileSize());
    m_navigationController.originX() = (m_minTileX + m_maxTileX + 1) / 2.0 - viewTilesW / 2.0;
    m_navigationController.originY() = (m_minTileY + m_maxTileY + 1) / 2.0 - viewTilesH / 2.0;
    emit contentUpdated(); update();
}

void MapView::centerOnTile(int x, int y, int z)
{
    if (z >= 0 && z <= 15 && z != m_navigationController.floor()) setFloor(z);
    const qreal viewTilesW = width() / std::max(1, m_navigationController.tileSize());
    const qreal viewTilesH = height() / std::max(1, m_navigationController.tileSize());
    m_navigationController.originX() = x + 0.5 - viewTilesW / 2.0;
    m_navigationController.originY() = y + 0.5 - viewTilesH / 2.0;
    emit contentUpdated(); update();
}
