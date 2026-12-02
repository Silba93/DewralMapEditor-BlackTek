import QtQuick
import QtTest
import "../../editor/qml/components" as Components
Item {
    width: 320; height: 320
    MouseArea {
        id: mapInput
        anchors.fill: parent
        property int strokeStarts: 0
        onPressed: strokeStarts++
    }
    QtObject {
        id: map
        property real ox: 100
        property real oy: 100
        property int tileSize: 32
        property int activeZone: 0
        property int numberedZoneId: 42
        property bool numbered: false
        property bool editing: false
        property bool showBlackTekZones: false
        property int floor: 7
        property int rebuilds: 0
        signal contentUpdated()
        signal viewFlagsChanged()
        function renderOriginX() { return ox }
        function renderOriginY() { return oy }
        function zoneLabelEditInProgress() { return editing }
        function visibleZoneLabels() { ++rebuilds; return numbered ? [{worldX:105.5,worldY:105.5,name:"Zone 7, 42",color:"#c6dc70",flags:0,zoneIds:"7,42"}] : [{worldX:105.5,worldY:105.5,name:"PvP",color:"#d46b79",flags:16}] }
    }
    QtObject {
        id: blackTekReader
        property bool blackTekSpawnMode: true
        property bool loaded: true
        property bool forestExists: true
        property string forestRangeStart: '"104:104:7"'
        property var editTarget: []
        signal blackTekZonesChanged()
        function blackTekZoneSettings(file, name) {
            if (file !== "world-zones/forest.toml" || name !== "Forest" || !forestExists)
                return {};
            return {type: "world", flags: ["protection"], rangeOnly: true,
                    values: {"range.start": forestRangeStart, "range.end": '"108:108:7"'}};
        }
        function blackTekZoneFileText(file) { return forestRangeStart; }
        function replaceBlackTekZoneField(text, name, key, value, insert) {
            editTarget = [name, key];
            return text === forestRangeStart && !insert ? value : "";
        }
        function editBlackTekZoneFile(file, text) {
            editTarget = [file, ...editTarget];
            forestRangeStart = text;
            blackTekZonesChanged();
            return "";
        }
        function blackTekZoneLabels(floor) {
            return floor === 7 ? [{
                worldX: 104.5, worldY: 104.5, name: "Forest", zoneName: "Forest",
                color: "#a5ecff", flags: 0, description: "World Zone",
                sourceFile: "world-zones/forest.toml"
            }] : [];
        }
    }
    Components.ZoneLabels {
        id: labels
        anchors.fill: parent
        mapView: map
        blackTekReader: blackTekReader
    }
    SignalSpy { id: paintRequests; target: labels; signalName: "blackTekPaintRequested" }
    QtObject {
        id: testZoneEditor
        readonly property var creationTypes: [{label: "World zone", value: "world"}]
        readonly property var worldFlagChoices: [{label: "Protection", key: "protection"}]
        function fieldChoices(key) { return []; }
    }
    Component {
        id: settingsPanel
        Components.BlackTekZonePainterSettings {
            width: 310; height: 300
            reader: blackTekReader
            zoneEditor: testZoneEditor
            sourceFile: "world-zones/forest.toml"
            zoneName: "Forest"
        }
    }
    TestCase {
        name: "ZoneLabelAnchoring"; when: windowShown
        function test_painterSettingsFollowTheClickedZone() {
            const panel = createTemporaryObject(settingsPanel, labels.parent);
            verify(panel);
            compare(panel.zoneType, "world");
            verify(panel.rangeOnly);
            compare(panel.flags[0], "protection");
            const value = findChild(panel, "zonePainterParameterValue");
            tryCompare(value, "text", '"104:104:7"');
            blackTekReader.forestRangeStart = '"105:105:7"';
            blackTekReader.blackTekZonesChanged();
            compare(value.text, '"105:105:7"');
            value.text = '"106:106:7"';
            const apply = findChild(panel, "applyZonePainterParameter");
            apply.clicked();
            compare(blackTekReader.editTarget, ["world-zones/forest.toml", "Forest", "range.start"]);
            compare(blackTekReader.forestRangeStart, '"106:106:7"');
            value.forceActiveFocus();
            const finishSpy = signalSpy.createObject(panel, {target: panel, signalName: "finishRequested"});
            keyClick(Qt.Key_Escape);
            compare(finishSpy.count, 1);
            const missingSpy = signalSpy.createObject(panel, {target: panel, signalName: "zoneUnavailable"});
            blackTekReader.forestExists = false;
            blackTekReader.blackTekZonesChanged();
            compare(missingSpy.count, 1);
            blackTekReader.forestExists = true;
            blackTekReader.forestRangeStart = '"104:104:7"';
        }
        function test_blackTekLabelOpensPainterOnlyWhenEnabled() {
            map.showBlackTekZones = true;
            labels.refreshRegions();
            const label = findChild(labels, "zoneLabel0");
            verify(label.blackTek);
            verify(labels.clickBlackTekLabelsToPaint);
            mouseClick(label);
            compare(paintRequests.count, 1);
            compare(paintRequests.signalArguments[0][0], "world-zones/forest.toml");
            compare(paintRequests.signalArguments[0][1], "Forest");
            const earlierStrokes = mapInput.strokeStarts;
            labels.paintingSourceFile = "world-zones/forest.toml";
            labels.paintingZoneName = "Forest";
            mouseClick(label);
            compare(paintRequests.count, 1);
            compare(mapInput.strokeStarts, earlierStrokes + 1, "The active label must pass strokes through to the map");
            labels.paintingSourceFile = "";
            labels.paintingZoneName = "";
            labels.clickBlackTekLabelsToPaint = false;
            mouseClick(label);
            compare(paintRequests.count, 1);
            labels.clickBlackTekLabelsToPaint = true;
            map.showBlackTekZones = false;
            labels.refreshRegions();
            paintRequests.clear();
        }
        function test_numberedZoneHighlight() {
            map.numbered=true; map.activeZone=64; map.numberedZoneId=42;
            labels.refreshRegions();
            const label=findChild(labels,"zoneLabel0");
            verify(label.activeNumberedZone);
            compare(label.border.width,2);
            map.numberedZoneId=1;
            compare(label.activeNumberedZone,false);
            compare(label.border.width,1);
            map.numbered=false; map.activeZone=0; labels.refreshRegions();
        }
        function test_panImmediatelyTracksWorldPosition() {
            tryVerify(() => findChild(labels,"zoneLabel0") !== null);
            const label = findChild(labels,"zoneLabel0");
            const initial = label.x;
            map.ox += 0.25; map.contentUpdated();
            compare(label.x,initial - 8);
            map.ox = 120; map.contentUpdated();
            verify(label.x + label.width < 0,"Offscreen labels must not stick to the viewport edge");
            map.ox = 100; map.contentUpdated();
            compare(label.x,initial);
        }
        function test_pointerAndCameraUpdatesRetainLabelInstance() {
            tryVerify(() => findChild(labels,"zoneLabel0") !== null);
            const label = findChild(labels,"zoneLabel0");
            map.contentUpdated();
            wait(220);
            compare(findChild(labels,"zoneLabel0"),label);
            map.ox += 0.25; map.contentUpdated();
            wait(220);
            compare(findChild(labels,"zoneLabel0"),label);
            map.ox -= 0.25; map.contentUpdated();
        }
        function test_editStrokeDefersRegionRebuild() {
            labels.refreshRegions();
            const before = map.rebuilds;
            map.editing = true;
            for (let i = 0; i < 3; ++i) { map.contentUpdated(); wait(180); }
            compare(map.rebuilds,before,"Painting must not recompute region centers during a stroke");
            map.editing = false; map.contentUpdated();
            tryVerify(() => map.rebuilds > before);
            compare(map.rebuilds,before + 1);
        }
    }
    Component { id: signalSpy; SignalSpy {} }
}
