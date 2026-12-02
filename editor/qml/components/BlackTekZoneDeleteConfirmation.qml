import QtQuick
import QtQuick.Controls
import "../style"

DmeConfirmDialog {
    id: confirmation
    required property var reader
    signal operationFinished(string message)

    property var document: null
    property string mapPath: ""
    property string zoneFolder: ""
    property var targets: []
    readonly property string countLabel: targets.length + (targets.length === 1 ? " zone" : " zones")

    parent: Overlay.overlay
    title: "Delete BlackTek zones"
    message: "Remove the full footprint and any spawn entries of " + countLabel + "? You can undo this edit."

    function request(zones) {
        if (!zones.length || !reader || !reader.loaded || !reader.blackTekSpawnMode)
            return;
        document = reader;
        mapPath = reader.filePath;
        zoneFolder = reader.blackTekZoneFolder;
        targets = zones;
        Qt.callLater(confirmation.open);
    }

    onAccepted: {
        if (!document || document !== reader || !document.loaded || !document.blackTekSpawnMode
            || document.filePath !== mapPath || document.blackTekZoneFolder !== zoneFolder) {
            operationFinished("The map or zone folder changed. Select the zones again.");
            return;
        }
        const error = document.removeBlackTekZones(targets);
        operationFinished(error || ("Deleted " + countLabel + ". Undo restores "
            + (targets.length === 1 ? "it." : "them.")));
    }
    onClosed: {
        document = null;
        targets = [];
    }
}
