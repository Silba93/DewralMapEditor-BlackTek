pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import "../style"

DmeMenu {
    id: menu
    required property var zones
    property var clickedZone: ({})
    signal deletionRequested(var targets)

    title: "Delete zones"
    enabled: options.length > 0

    readonly property var options: {
        const choices = [];
        if (clickedZone.name && clickedZone.sourceFile) {
            const target = {name: clickedZone.name, sourceFile: clickedZone.sourceFile,
                type: clickedZone.type || "world"};
            choices.push({label: "Delete this zone", targets: [target], tip: target.name, showCount: false});
        }
        if (!zones.length)
            return choices;
        choices.push({label: "Delete all zones", targets: zones,
            tip: "Deletes all zones touched by the selection or at the clicked tile."});
        const world = zones.filter(zone => zone.type === "world");
        const spawns = zones.filter(zone => zone.type !== "world");
        const byType = new Map();
        for (const spawn of spawns) {
            if (!byType.has(spawn.type))
                byType.set(spawn.type, []);
            byType.get(spawn.type).push(spawn);
        }
        choices.push(
            {label: "Delete all spawn zones", targets: spawns,
                tip: "Includes NPC, monster, boss, and item spawn zones."},
            {label: "Delete NPC spawn zones", targets: byType.get("npc") || []},
            {label: "Delete monster spawn zones", targets: byType.get("monster") || []},
            {label: "Delete world zones", targets: world}
        );
        for (const type of Array.from(byType.keys()).sort()) {
            if (type === "npc" || type === "monster")
                continue;
            const targets = byType.get(type);
            if (targets.length < spawns.length)
                choices.push({label: "Delete " + type + " spawn zones", targets: targets});
        }
        return choices;
    }

    Instantiator {
        model: menu.options
        delegate: DmeMenuItem {
            required property var modelData
            text: modelData.label + (modelData.showCount === false ? "" : " (" + modelData.targets.length + ")")
            enabled: modelData.targets.length > 0
            ToolTip.visible: hovered && !!modelData.tip
            ToolTip.text: modelData.tip || ""
            onTriggered: menu.deletionRequested(modelData.targets)
        }
        onObjectAdded: (index, item) => menu.insertItem(index, item)
        onObjectRemoved: (index, item) => menu.removeItem(item)
    }
}
