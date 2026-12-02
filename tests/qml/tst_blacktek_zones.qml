import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs

Item {
    id: root
    width: 980
    height: 720

    QtObject {
        id: mockReader
        property string blackTekZoneFolder: "fixture-zones"
        property var blackTekZoneErrors: ["Could not read another zone file"]
        property var blackTekZoneEntries: [
            {name: "Cave 10", type: "monster", sourceFile: "floor-7.toml", x: 41, y: 42, z: 7},
            {name: "Harbour", type: "world", sourceFile: "floor-6.toml", x: 11, y: 12, z: 6},
            {name: "Cave 2", type: "monster", sourceFile: "floor-8.toml", x: 31, y: 32, z: 8}
        ]
        signal blackTekZonesChanged()
        function blackTekZoneFileText(path) { return "# " + path }
        function blackTekZoneAt(x, y, z) { return blackTekZoneEntries.find(entry => entry.z === z) || ({}) }
        function blackTekZoneGeometry(path, name) {
            const entry = blackTekZoneEntries.find(row => row.sourceFile === path && row.name === name)
            return entry ? {type: entry.type, flags: ["protection"], hasRange: name === "Harbour",
                            tiles: name === "Harbour" ? [] : [1], creatures: []} : ({})
        }
    }

    QtObject {
        id: mockMapView
        property int selectionCount: 3
        property bool blackTekZonePaintActive: false
        property var centeredAt: null
        property var newZone: null
        property var paintTarget: null
        function centerOnTile(x, y, z) { centeredAt = [x, y, z] }
        function startBlackTekZoneTypePainting(options) {
            newZone = options
            blackTekZonePaintActive = true
            return true
        }
        function startBlackTekZonePainting(path, name) {
            paintTarget = [path, name]
            blackTekZonePaintActive = true
            return true
        }
        function stopBlackTekZonePainting() { blackTekZonePaintActive = false }
    }

    Component {
        id: editor
        Dialogs.BlackTekZonesDialog { reader: mockReader; mapView: mockMapView }
    }

    TestCase {
        name: "BlackTekZonesDialog"
        when: windowShown
        property var dialog: null

        function init() {
            mockMapView.centeredAt = null
            mockMapView.newZone = null
            mockMapView.paintTarget = null
            mockMapView.blackTekZonePaintActive = false
            dialog = createTemporaryObject(editor, root)
            verify(dialog)
        }

        function cleanup() {
            dialog.close()
            tryVerify(() => !dialog.visible)
            Backend.uiTheme.colorOverrides = {}
            Backend.uiTheme.style = "fluent-dark"
        }

        function test_browseSearchAndTypeFilter() {
            dialog.open()
            tryVerify(() => dialog.opened)
            compare(dialog.page, 1)
            compare(dialog.filteredZones.map(entry => entry.name), ["Cave 10", "Cave 2", "Harbour"])
            const search = findChild(dialog.contentItem, "blackTekZoneSearch")
            const types = findChild(dialog.contentItem, "blackTekZoneTypeFilter")
            search.text = "cAvE"
            compare(dialog.filteredZones.length, 2)
            types.currentIndex = 1
            compare(dialog.filteredZones.length, 0)
            types.currentIndex = 2
            dialog.stepZone(0)
            compare(dialog.selectedZone, "Cave 10")
            dialog.stepZone(1)
            compare(dialog.selectedZone, "Cave 2")
        }

        function test_compactMapViewAndDraft() {
            verify(dialog.openForZoneAt(31, 32, 8))
            tryVerify(() => dialog.opened)
            const advanced = findChild(dialog.contentItem, "blackTekZoneAdvanced")
            const source = findChild(dialog.contentItem, "blackTekZoneSource")
            advanced.checked = true
            source.text = "[edited]"
            verify(dialog.hasDraft)
            dialog.showOnMap()
            tryVerify(() => dialog.mapPeek && dialog.width <= 380 && dialog.height < 150)
            compare(mockMapView.centeredAt, [31, 32, 8])
            keyClick(Qt.Key_Escape)
            tryVerify(() => !dialog.mapPeek)
            verify(dialog.opened)
            compare(source.text, "[edited]")
            dialog.requestClose()
            verify(dialog.opened && dialog.hasDraft)
            verify(!dialog.openForZoneAt(41, 42, 7))
            compare(dialog.selectedZone, "Cave 2")
        }

        function test_newSpawnStartsPainter() {
            dialog.openForSpawnCreation("npc")
            tryVerify(() => dialog.opened)
            compare(dialog.page, 0)
            compare(dialog.newZoneOptions().type, "npc")
            compare(dialog.newZoneOptions().name, "NPC Spawn 1")
            compare(dialog.newZoneOptions().policy, "fixed")
            dialog.startPaintingNewZone()
            tryVerify(() => !dialog.visible)
            verify(mockMapView.blackTekZonePaintActive)
            compare(mockMapView.newZone.type, "npc")
        }

        function test_rangeZoneCanOpenTilePainter() {
            verify(dialog.openForZoneAt(11, 12, 6))
            tryVerify(() => dialog.opened)
            const paint = findChild(dialog.contentItem, "blackTekPaintZoneTiles")
            verify(paint.visible && paint.enabled)
            paint.clicked()
            compare(mockMapView.paintTarget, ["floor-6.toml", "Harbour"])
            verify(mockMapView.blackTekZonePaintActive)
            tryVerify(() => !dialog.visible)
        }

        function test_newWorldRulesStayExclusive() {
            dialog.openForCreation()
            tryVerify(() => dialog.opened)
            const rules = findChild(dialog.contentItem, "blackTekNewZoneRules")
            mouseClick(rules)
            verify(dialog.showRules)
            const noPvP = findChild(dialog.contentItem, "blackTekNewZoneRule_nopvp")
            const pvp = findChild(dialog.contentItem, "blackTekNewZoneRule_pvp")
            mouseClick(noPvP)
            compare(dialog.newZoneOptions().flags, ["nopvp"])
            pvp.forceActiveFocus()
            tryVerify(() => pvp.activeFocus)
            keyClick(Qt.Key_Space)
            compare(dialog.newZoneOptions().flags, ["pvp"])
        }

        function test_smallOpaqueDialog_data() {
            return [{tag: "fluent", theme: "fluent-dark"}, {tag: "tibia", theme: "tibia-ui"}]
        }

        function test_smallOpaqueDialog(data) {
            Backend.uiTheme.style = data.theme
            Backend.uiTheme.colorOverrides = {popup: "#22222222"}
            verify(dialog.openForZoneAt(31, 32, 8))
            tryVerify(() => dialog.opened)
            tryVerify(() => dialog.background.color.a === 1)
            dialog.width = 535
            dialog.height = 440
            const list = findChild(dialog.contentItem, "blackTekZoneListPanel")
            const detail = findChild(dialog.contentItem, "blackTekZoneDetailPanel")
            tryVerify(() => list.height > 100 && detail.y >= list.y + list.height)
            verify(detail.height > 100)
        }
    }
}
