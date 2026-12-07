import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs
import "../../editor/qml/components" as Components
import "../../editor/qml/style" as Styles

Item {
    id: root
    width: 980
    height: 720

    QtObject {
        id: mockReader
        property bool loaded: true
        property bool blackTekSpawnMode: true
        property string filePath: "fixture.otbm"
        property var deletedZones: []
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
        function removeBlackTekZones(zones) {
            deletedZones = zones
            return ""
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
    Component {
        id: deletionMenu
        Components.BlackTekZoneDeleteMenu { zones: [] }
    }
    Component {
        id: deletionConfirmation
        Components.BlackTekZoneDeleteConfirmation { reader: mockReader }
    }
    Component {
        id: contextMenu
        Styles.DmeMenu {
            property var zones: []
            property var clickedZone: ({})
            Styles.DmeMenuItem { text: "Edit zone" }
            Instantiator {
                model: 1
                delegate: Components.BlackTekZoneDeleteMenu {
                    zones: parentMenu.zones
                    clickedZone: parentMenu.clickedZone
                }
                onObjectAdded: (index, menu) => parentMenu.insertMenu(1, menu)
                onObjectRemoved: (index, menu) => parentMenu.removeMenu(menu)
            }
            id: parentMenu
        }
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
            mockReader.filePath = "fixture.otbm"
            mockReader.deletedZones = []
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

        function selectedZones() {
            return [
                {name: "Town", type: "world", sourceFile: "world.toml"},
                {name: "Cave", type: "monster", sourceFile: "caves.toml"},
                {name: "Dragon", type: "boss", sourceFile: "caves.toml"},
                {name: "Merchant", type: "npc", sourceFile: "world.toml"},
                {name: "Supply crate", type: "item", sourceFile: "world.toml"}
            ]
        }

        function test_zoneDeletionFilters_data() {
            return [
                {tag: "this", title: "Delete this zone", names: ["Town"]},
                {tag: "all", title: "Delete all zones (5)", names: ["Town", "Cave", "Dragon", "Merchant", "Supply crate"]},
                {tag: "world", title: "Delete world zones (1)", names: ["Town"]},
                {tag: "spawns", title: "Delete all spawn zones (4)", names: ["Cave", "Dragon", "Merchant", "Supply crate"]},
                {tag: "npcs", title: "Delete NPC spawn zones (1)", names: ["Merchant"]},
                {tag: "monsters", title: "Delete monster spawn zones (1)", names: ["Cave"]},
                {tag: "boss", title: "Delete boss spawn zones (1)", names: ["Dragon"]},
                {tag: "items", title: "Delete item spawn zones (1)", names: ["Supply crate"]}
            ]
        }

        function test_zoneDeletionFilters(data) {
            const menu = createTemporaryObject(deletionMenu, root, {
                zones: selectedZones(), clickedZone: {name: "Town", type: "", sourceFile: "world.toml"}
            })
            const confirmation = createTemporaryObject(deletionConfirmation, root)
            verify(menu && confirmation)
            menu.deletionRequested.connect(confirmation.request)
            tryCompare(menu, "count", 8)
            const items = Array.from({length: menu.count}, (_, index) => menu.itemAt(index))
            verify(items.every(item => !!item))
            const option = items.find(item => item.text === data.title)
            verify(option)
            option.triggered()
            tryVerify(() => confirmation.opened)
            compare(mockReader.deletedZones.length, 0)
            confirmation.accept()
            compare(mockReader.deletedZones.map(zone => zone.name), data.names)
            compare(mockReader.deletedZones[0].sourceFile,
                    selectedZones().find(zone => zone.name === data.names[0]).sourceFile)
            compare(mockReader.deletedZones[0].type,
                    selectedZones().find(zone => zone.name === data.names[0]).type)
        }

        function test_zoneDeletionCancelsAfterMapChanges() {
            const menu = createTemporaryObject(deletionMenu, root, {zones: selectedZones()})
            const confirmation = createTemporaryObject(deletionConfirmation, root)
            verify(menu && confirmation)
            menu.deletionRequested.connect(confirmation.request)
            tryCompare(menu, "count", 7)
            menu.itemAt(0).triggered()
            tryVerify(() => confirmation.opened)
            mockReader.filePath = "other.otbm"
            confirmation.accept()
            compare(mockReader.deletedZones.length, 0)
        }

        function test_zoneDeletionNamesSpawnTypesInSingleTypeSelections() {
            const world = selectedZones()[0]
            const monster = selectedZones()[1]
            const npc = selectedZones()[3]
            const menu = createTemporaryObject(deletionMenu, root, {zones: [npc, world], clickedZone: npc})
            verify(menu)
            tryCompare(menu, "count", 6)
            compare(menu.itemAt(2).text, "Delete all spawn zones (1)")
            compare(menu.options[2].targets.map(zone => zone.name), ["Merchant"])
            compare(menu.itemAt(3).text, "Delete NPC spawn zones (1)")
            verify(menu.itemAt(3).enabled)
            compare(menu.itemAt(4).text, "Delete monster spawn zones (0)")
            verify(!menu.itemAt(4).enabled)
            compare(menu.itemAt(5).text, "Delete world zones (1)")
            verify(menu.itemAt(5).enabled)

            menu.zones = [monster]
            tryCompare(menu.itemAt(3), "text", "Delete NPC spawn zones (0)")
            verify(!menu.itemAt(3).enabled)
            compare(menu.itemAt(4).text, "Delete monster spawn zones (1)")
            verify(menu.itemAt(4).enabled)
            compare(menu.itemAt(5).text, "Delete world zones (0)")
            verify(!menu.itemAt(5).enabled)
        }

        function test_deleteZonesSubmenuOpensFromContextMenu() {
            const parentMenu = createTemporaryObject(contextMenu, root, {
                zones: selectedZones(), clickedZone: selectedZones()[1]
            })
            verify(parentMenu)
            tryCompare(parentMenu, "count", 2)
            compare(parentMenu.itemAt(1).text, "Delete zones")
            const menu = parentMenu.menuAt(1)
            const confirmation = createTemporaryObject(deletionConfirmation, root)
            verify(menu && confirmation)
            menu.deletionRequested.connect(confirmation.request)
            parentMenu.popup(40, 40)
            tryVerify(() => parentMenu.opened)
            verify(waitForRendering(parentMenu.itemAt(1)))
            mouseClick(parentMenu.itemAt(1))
            tryVerify(() => menu.opened)
            compare(menu.itemAt(0).text, "Delete this zone")
            verify(waitForRendering(menu.itemAt(0)))
            mouseClick(menu.itemAt(0))
            tryVerify(() => confirmation.opened)
            compare(confirmation.targets.map(zone => zone.name), ["Cave"])
            confirmation.reject()
            compare(mockReader.deletedZones.length, 0)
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
