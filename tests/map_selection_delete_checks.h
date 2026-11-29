#pragma once

#include <QKeyEvent>
#include <QMouseEvent>

static bool testSelectionDelete(OtbReader &otb, DatReader &dat, SprReader &spr)
{
    OtbmReader map;
    if (!map.newMap(1024, 1024, 860, 2, 22)) return false;
    for (int x = 100; x <= 102; ++x) {
        if (!map.placeItem(x, 100, 7, 1000, 0, false, true)
            || !map.placeItem(x, 100, 7, 1001, 1, false, false)
            || !map.placeItem(x, 100, 7, 1002, 2, false, false)) return false;
    }
    if (!map.setCreatureAt(100, 100, 7, QStringLiteral("Rat"), 30, false)
        || !map.setSpawnAt(100, 100, 7, 4)
        || !map.placeItem(100, 100, 8, 1003, 0, false, true)) return false;

    class SelectionView : public MapView {
    public:
        using MapView::keyPressEvent;
        using MapView::mousePressEvent;
        using MapView::mouseReleaseEvent;
    } view;
    view.setOtb(&otb);
    view.setDat(&dat);
    view.setSpr(&spr);
    view.setOtbm(&map);
    view.setSize({320, 320});
    view.setTileSize(32);
    view.centerOnPosition(100, 100, 7);
    view.setSelectionMode(true);

    const auto pointer = [&](QEvent::Type type, int x, Qt::KeyboardModifiers modifiers) {
        const QPointF point((x + 0.5 - view.renderOriginX()) * view.tileSize(),
                            (100.5 - view.renderOriginY()) * view.tileSize());
        QMouseEvent event(type, point, point, Qt::LeftButton,
            type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, modifiers);
        if (type == QEvent::MouseButtonPress) view.mousePressEvent(&event);
        else view.mouseReleaseEvent(&event);
    };
    const auto tilePoint = [&](int x, int y) {
        return QPointF((x + 0.5 - view.renderOriginX()) * view.tileSize(),
                       (y + 0.5 - view.renderOriginY()) * view.tileSize());
    };
    const auto pressDelete = [&] {
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
        view.keyPressEvent(&event);
    };
    const auto outsideIntact = [&] {
        const auto *neighbor = map.tileAt(102, 100, 7);
        const auto *lowerFloor = map.tileAt(100, 100, 8);
        return neighbor && neighbor->items.size() == 3
            && lowerFloor && lowerFloor->items.size() == 1;
    };
    const auto areaEmpty = [&] {
        for (int x = 100; x <= 101; ++x) {
            const auto *tile = map.tileAt(x, 100, 7);
            if (tile && (!tile->items.empty() || !tile->creature_name.isEmpty()
                         || tile->spawn_radius != 0)) return false;
        }
        return true;
    };
    const auto areaRestored = [&] {
        for (int x = 100; x <= 101; ++x) {
            const auto *tile = map.tileAt(x, 100, 7);
            if (!tile || tile->items.size() != 3 || !tile->items[0].is_ground
                || tile->items[0].server_id != 1000 || tile->items[1].server_id != 1001
                || tile->items[2].server_id != 1002) return false;
        }
        const auto *tile = map.tileAt(100, 100, 7);
        return tile->creature_name == QStringLiteral("Rat")
            && tile->creature_spawntime == 30 && !tile->creature_is_npc
            && tile->spawn_radius == 4;
    };

    // Releasing at the far corner must finish the rectangle even if Shift is released first.
    pointer(QEvent::MouseButtonPress, 100, Qt::ShiftModifier);
    pointer(QEvent::MouseButtonRelease, 101, Qt::NoModifier);
    if (!require(view.selectionCount() == 2, "Shift-drag did not select both tiles")) return false;
    // Cut uses the same selection mode, proving this is a whole-stack selection.
    view.cutSelection();
    if (!require(areaEmpty(), "Shift-drag did not select complete tile stacks")) return false;
    view.undo();
    if (!require(areaRestored(), "Undo did not restore the whole-stack selection fixture")) return false;

    pressDelete();
    if (!require(areaEmpty() && outsideIntact(),
                 "Delete must clear selected stacks, ground, creatures and spawns only")) return false;
    view.undo();
    if (!require(areaRestored() && outsideIntact(),
                 "One undo must restore the entire deleted area")) return false;
    view.redo();
    if (!require(areaEmpty() && outsideIntact(),
                 "One redo must delete the entire selected area again")) return false;
    view.undo();

    // Dragging a creature from a populated tile must move only the creature,
    // including when the selection entity is carried into later transforms.
    view.clearSelection();
    const QPointF creatureStart = tilePoint(100, 100);
    const QPointF occupiedTile = tilePoint(101, 100);
    QMouseEvent creaturePress(QEvent::MouseButtonPress, creatureStart, creatureStart,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent creatureRelease(QEvent::MouseButtonRelease, occupiedTile, occupiedTile,
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    view.mousePressEvent(&creaturePress);
    view.mouseReleaseEvent(&creatureRelease);
    const auto *creatureSource = map.tileAt(100, 100, 7);
    const auto *creatureDestination = map.tileAt(101, 100, 7);
    if (!require(creatureSource && creatureSource->creature_name.isEmpty()
                     && creatureSource->items.size() == 3
                     && creatureDestination && creatureDestination->creature_name == QStringLiteral("Rat")
                     && creatureDestination->items.size() == 3,
                 "Dragging a creature moved or replaced its source or destination tile stack")) return false;
    view.moveSelection(0, 1);
    const auto *secondDestination = map.tileAt(101, 101, 7);
    creatureDestination = map.tileAt(101, 100, 7);
    if (!require(creatureDestination && creatureDestination->creature_name.isEmpty()
                     && creatureDestination->items.size() == 3
                     && secondDestination && secondDestination->creature_name == QStringLiteral("Rat"),
                 "A moved creature lost its creature-only selection marker")) return false;
    view.undo();
    view.undo();
    if (!require(areaRestored(), "Undo did not restore the creature-only drag sequence")) return false;

    // A creature drag must replace an existing mixed selection with the one
    // creature before a subsequent delete or copy action.
    view.clearSelection();
    pointer(QEvent::MouseButtonPress, 101, Qt::NoModifier);
    pointer(QEvent::MouseButtonRelease, 101, Qt::NoModifier);
    pointer(QEvent::MouseButtonPress, 100, Qt::ControlModifier);
    pointer(QEvent::MouseButtonRelease, 100, Qt::ControlModifier);
    if (!require(view.selectionCount() == 2,
                 "Could not establish a mixed creature and item selection")) return false;
    pointer(QEvent::MouseButtonPress, 100, Qt::NoModifier);
    pointer(QEvent::MouseButtonRelease, 100, Qt::NoModifier);
    view.deleteSelectedTop();
    creatureSource = map.tileAt(100, 100, 7);
    if (!require(creatureSource && creatureSource->creature_name.isEmpty()
                     && creatureSource->items.size() == 3,
                 "Starting a creature drag did not isolate it from an existing mixed selection")) return false;
    view.undo();

    // Moving onto an existing creature must not silently overwrite it.
    if (!map.setCreatureAt(102, 100, 7, QStringLiteral("Guide"), 30, true)) return false;
    view.clearSelection();
    pointer(QEvent::MouseButtonPress, 100, Qt::NoModifier);
    pointer(QEvent::MouseButtonRelease, 100, Qt::NoModifier);
    view.moveSelection(2, 0);
    if (!require(map.tileAt(100, 100, 7)->creature_name == QStringLiteral("Rat")
                     && map.tileAt(102, 100, 7)->creature_name == QStringLiteral("Guide"),
                 "Moving onto an occupied creature tile overwrote one of the creatures")) return false;
    map.clearCreatureAt(102, 100, 7);

    // Right-click targets the creature for the context menu's copy action.
    view.clearSelection();
    const QPointF rightClickPoint = tilePoint(100, 100);
    const auto rightClickCreature = [&] {
        QMouseEvent press(QEvent::MouseButtonPress, rightClickPoint, rightClickPoint,
                          Qt::RightButton, Qt::RightButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, rightClickPoint, rightClickPoint,
                            Qt::RightButton, Qt::NoButton, Qt::NoModifier);
        view.mousePressEvent(&press);
        view.mouseReleaseEvent(&release);
    };
    rightClickCreature();
    if (!require(view.contextInfo().value("targetCreature").toBool(),
                 "Right-click did not target the native creature")) return false;
    view.copySelection();
    view.startPasting();
    const QPointF pastePoint = tilePoint(110, 100);
    QMouseEvent pastePress(QEvent::MouseButtonPress, pastePoint, pastePoint,
                           Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent pasteRelease(QEvent::MouseButtonRelease, pastePoint, pastePoint,
                             Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    view.mousePressEvent(&pastePress);
    view.mouseReleaseEvent(&pasteRelease);
    const auto *pastedCreature = map.tileAt(110, 100, 7);
    if (!require(pastedCreature && pastedCreature->creature_name == QStringLiteral("Rat")
                     && pastedCreature->items.empty(),
                 "Copying a right-clicked creature also copied its tile stack")) return false;
    view.undo();
    view.clearSelection();
    rightClickCreature();
    view.cutSelection();
    creatureSource = map.tileAt(100, 100, 7);
    if (!require(creatureSource && creatureSource->creature_name.isEmpty()
                     && creatureSource->items.size() == 3,
                 "Cutting a right-clicked creature removed its tile stack or left the creature behind")) return false;
    view.undo();

    // A normal click still selects only the top item rather than the entire tile.
    view.clearSelection();
    pointer(QEvent::MouseButtonPress, 101, Qt::NoModifier);
    pointer(QEvent::MouseButtonRelease, 101, Qt::NoModifier);
    pressDelete();
    const auto *single = map.tileAt(101, 100, 7);
    if (!require(single && single->items.size() == 2 && single->items[0].is_ground
                 && single->items[1].server_id == 1001 && outsideIntact(),
                 "Single-item deletion must preserve the ground and lower items")) return false;
    view.undo();

    view.clearSelection();
    pointer(QEvent::MouseButtonPress, 100, Qt::NoModifier);
    pointer(QEvent::MouseButtonRelease, 100, Qt::NoModifier);
    pressDelete();
    const auto *creatureTile = map.tileAt(100, 100, 7);
    if (!require(creatureTile && creatureTile->creature_name.isEmpty()
                 && creatureTile->spawn_radius == 4 && creatureTile->items.size() == 3,
                 "Single selection must delete a creature before the spawn and items")) return false;
    pressDelete();
    creatureTile = map.tileAt(100, 100, 7);
    if (!require(creatureTile && creatureTile->spawn_radius == 4
                     && creatureTile->items.size() == 3,
                 "Deleting a creature also removed its spawn")) return false;
    if (!map.setSpawnAt(110, 100, 7, 4)) return false;
    view.clearSelection();
    pointer(QEvent::MouseButtonPress, 110, Qt::NoModifier);
    pointer(QEvent::MouseButtonRelease, 110, Qt::NoModifier);
    pressDelete();
    const auto *spawnTile = map.tileAt(110, 100, 7);
    return require(spawnTile && spawnTile->spawn_radius == 0
                   && spawnTile->creature_name.isEmpty()
                   && spawnTile->items.empty(),
                   "Explicit spawn selection did not delete the spawn independently");
}
