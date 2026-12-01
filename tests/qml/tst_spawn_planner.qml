import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs
import "../../editor/qml/components" as Components

Item {
    id: root
    width: 980
    height: 740

    QtObject {
        id: mockMapView
        property int floor: 7
        property bool spawnAnalysisPainting: false
        property bool spawnPlannerInspecting: false
        property bool spawnAnalysisEraseMode: false
        property bool spawnAnalysisFootprintVisible: false
        property int spawnAnalysisFootprintCount: 0
        property int spawnAnalysisFootprintFloorCount: 0
        property int startCalls: 0
        property int stopCalls: 0
        property int clearCalls: 0
        property string previewSource: ""
        property string previewName: ""
        property var centeredAt: null
        signal spawnPlannerZoneInspected(string key)
        function startSpawnPlannerInspection() { spawnPlannerInspecting = true; }
        function stopSpawnPlannerInspection() { spawnPlannerInspecting = false; }
        function startSpawnAnalysisPainting() { startCalls++; spawnAnalysisPainting = true; }
        function stopSpawnAnalysisPainting() { stopCalls++; spawnAnalysisPainting = false; }
        function clearSpawnAnalysisFootprint() {
            clearCalls++
            spawnAnalysisFootprintCount = 0
            spawnAnalysisFootprintFloorCount = 0
        }
        function setSpawnAnalysisFootprintVisible(value) { spawnAnalysisFootprintVisible = value; }
        function setBlackTekZonePreview(source, name) { previewSource = source; previewName = name; }
        function centerOnPosition(x, y, z) { centeredAt = [x, y, z]; }
    }

    QtObject {
        id: mockZoneEditor
        property var selected: null
        function open() {}
        function selectZone(zone) { selected = zone; }
    }

    Component {
        id: plannerDialogComponent
        Dialogs.SpawnPlannerDialog { mapView: mockMapView; zoneEditor: mockZoneEditor }
    }

    Components.LazyToolHost {
        id: productionHost
        toolSource: Qt.resolvedUrl("../../editor/qml/dialogs/SpawnPlannerDialog.qml")
        initialProperties: ({mapView: mockMapView, zoneEditor: mockZoneEditor})
    }

    TestCase {
        name: "SpawnPlannerDialog"
        when: windowShown
        property var dialog: null

        function init() {
            Backend.spawnPlanner.fields = [
                {id: "power", label: "Power", type: "number", summary: true, sortable: true, coverage: {label: "Power bands", bandSize: 25}},
                {id: "approach", label: "Approach", type: "category", summary: true, sortable: true, coverage: {label: "Approach"}},
                {id: "reward", label: "Reward", type: "number", summary: true, sortable: true, unit: "gold", decimals: 1, hourly: true, hourlyLabel: "Gold per hour"},
                {id: "drops", label: "Drops", type: "table", details: true, detailLabel: "Available drops", columns: [
                    {id: "name", label: "Entry"}, {id: "count", label: "Amount"}, {id: "chance", label: "Rate"}, {id: "value", label: "Value"}
                ]}
            ]
            Backend.spawnPlanner.hasCatalogue = true
            Backend.spawnPlanner.coverageLabel = "Unplaced entries"
            Backend.spawnPlanner.zones = [
                {key: "blacktek:cave", name: "Cave", sourceFile: "cave.toml", identity: "Stronger creatures, less gold", fields: {power: 14, approach: "Close"}},
                {key: "legacy:rat", name: "Rat field", identity: "Lower reward", fields: {power: 4, approach: "Close"}}
            ]
            Backend.spawnPlanner.gaps = [
                {kind: "power", name: "Power 1-25", zoneCount: 2, availableMonsterCount: 5},
                {kind: "approach", name: "Close", zoneCount: 2, availableMonsterCount: 4},
                {kind: "unusedEntry", name: "Unused entry", values: {power: 12, approach: "Close"}}
            ]
            Backend.spawnPlanner.scope = {
                name: "Cave", sourceFile: "cave.toml", x: 100, y: 100, z: 7,
                identity: "Stronger creatures, less gold",
                identityDescription: "These creatures are stronger than usual and drop less gold per kill.",
                fields: {power: 14, approach: "Close", reward: 2},
                hourly: {reward: 480}, mixes: {approach: [{value: "Close", count: 4}]},
                floors: [{z: 7, count: 4}],
                monsters: [{name: "Cave entity", known: true, expectedCount: 4, values: {power: 14, approach: "Close", reward: 2,
                            drops: [{name: "Reward token", count: "1–7", chance: "50%", value: 2}]}}]
            }
            Backend.spawnPlanner.catalogueSize = 10
            Backend.spawnPlanner.cataloguePath = ""
            Backend.spawnPlanner.selectedZoneId = ""
            Backend.spawnPlanner.paintedAreaSelected = false
            Backend.spawnPlanner.groups = []
            Backend.spawnPlanner.groupReport = ({})
            Backend.spawnPlanner.selectedGroupId = ""
            Backend.spawnPlanner.comparison = {benchmarkKey: "", fields: [], columns: []}
            Backend.spawnPlanner.overlayFields = []
            Backend.spawnPlanner.overlayLegend = []
            Backend.spawnPlanner.overlayMatchCount = 0
            Backend.spawnPlanner.overlayFieldId = ""
            Backend.spawnPlanner.overlayRules = []
            mockMapView.spawnAnalysisPainting = false
            mockMapView.spawnPlannerInspecting = false
            mockMapView.spawnAnalysisEraseMode = false
            mockMapView.startCalls = 0
            mockMapView.stopCalls = 0
            mockMapView.clearCalls = 0
            mockMapView.centeredAt = null
            mockMapView.spawnAnalysisFootprintCount = 4
            mockMapView.spawnAnalysisFootprintFloorCount = 2
            dialog = plannerDialogComponent.createObject(root)
            verify(dialog !== null, "Create the spawn planner dialog")
        }

        function cleanup() {
            if (productionHost.item)
                productionHost.item.close()
            productionHost.active = false
            if (dialog) {
                dialog.close()
                dialog.destroy()
                dialog = null
            }
            Backend.spawnPlanner.close()
            Backend.uiTheme.style = "fluent-dark"
            Backend.uiTheme.colorOverrides = ({})
        }

        function test_opensFromZeroSizedToolHost_data() {
            return [
                {tag: "fluent_with_translucent_theme_color", theme: "fluent-dark"},
                {tag: "tibia", theme: "tibia-ui"}
            ]
        }

        function test_opensFromZeroSizedToolHost(data) {
            Backend.uiTheme.style = data.theme
            Backend.uiTheme.colorOverrides = {popup: "#22222222"}
            compare(productionHost.width, 0)
            compare(productionHost.height, 0)
            verify(productionHost.ensureLoaded())
            const tool = productionHost.item
            tool.openPlanner()
            tryVerify(() => tool.opened)
            verify(tool.width >= 600 && tool.height >= 350)
            verify(tool.background.width > 0 && tool.background.color.a === 1)
            compare(Backend.spawnPlanner.openedMap, mockMapView)
            tool.close()
            tryVerify(() => !tool.visible)
            tool.openPlanner()
            tryVerify(() => tool.opened && tool.width >= 600)
        }

        function test_opensWithRightClickedZoneSelected() {
            verify(productionHost.ensureLoaded())
            const tool = productionHost.item
            tool.zoneFilter = "something else"
            tool.page = "coverage"
            Backend.spawnPlanner.selectPaintedArea()
            verify(tool.openForZone({key: "blacktek:cave", name: "Cave", sourceFile: "cave.toml"}))
            tryVerify(() => tool.opened)
            compare(Backend.spawnPlanner.selectedZoneId, "blacktek:cave")
            compare(tool.page, "zones")
            compare(tool.zoneFilter, "")
            verify(!tool.areaSelected)
            compare(mockMapView.previewSource, "cave.toml")
            compare(mockMapView.previewName, "Cave")
            verify(tool.openForZone({key: "legacy:rat", name: "Rat field"}))
            compare(Backend.spawnPlanner.selectedZoneId, "legacy:rat")
            compare(mockMapView.previewSource, "")
        }

        function test_combinedOverlayFiltersAndMapInspection() {
            Backend.spawnPlanner.overlayFields = [
                {id: "power", label: "Power", type: "number"},
                {id: "approach", label: "Approach", type: "category", categories: ["Close", "Ranged"]}
            ]
            Backend.spawnPlanner.overlayLegend = [{label: "Close", color: "#0055ff"}]
            Backend.spawnPlanner.overlayMatchCount = 1
            dialog.openPlanner()
            dialog.page = "overlay"
            tryVerify(() => dialog.opened)
            const picker = findChild(dialog.contentItem, "spawnOverlayField")
            const toggleFilters = findChild(dialog.contentItem, "spawnOverlayToggleFilters")
            const field = findChild(dialog.contentItem, "spawnOverlayFilterField")
            const value = findChild(dialog.contentItem, "spawnOverlayFilterValue")
            const add = findChild(dialog.contentItem, "spawnOverlayAddFilter")
            picker.activated(2)
            verify(!field.visible)
            toggleFilters.clicked()
            verify(field.visible)
            field.activated(1)
            value.text = "12"
            verify(add.enabled)
            add.clicked()
            field.activated(2)
            add.clicked()
            compare(Backend.spawnPlanner.overlayFieldId, "approach")
            compare(Backend.spawnPlanner.overlayRules, [
                {fieldId: "power", op: "gte", value: 12},
                {fieldId: "approach", op: "contains", value: "Close"}
            ])
            const inspect = findChild(dialog.contentItem, "inspectSpawnOverlay")
            inspect.clicked()
            tryVerify(() => dialog.compactInspection)
            keyClick(Qt.Key_Escape)
            tryVerify(() => !dialog.compactInspection)
            compare(dialog.page, "overlay")
            inspect.clicked()
            mockMapView.spawnPlannerZoneInspected("blacktek:cave")
            compare(dialog.page, "overlay")
            compare(Backend.spawnPlanner.selectedZoneId, "blacktek:cave")
            verify(dialog.compactInspection)
            const compactField = findChild(dialog.contentItem, "spawnOverlayCompactField")
            compactField.activated(0)
            compare(Backend.spawnPlanner.overlayFieldId, "power")
            Backend.spawnPlanner.scope = {name: "Rat field", fields: {power: 4}}
            mockMapView.spawnPlannerZoneInspected("legacy:rat")
            compare(Backend.spawnPlanner.selectedZoneId, "legacy:rat")
            verify(dialog.compactInspection)
            const name = findChild(dialog.contentItem, "spawnOverlayInspectedName")
            compare(name.text, "Rat field")
            findChild(dialog.contentItem, "spawnOverlayOpenReport").clicked()
            compare(dialog.page, "zones")
            verify(!dialog.compactInspection)
        }

        function test_zoneReportStartsComparisonAndReturnsToTheSameSearch() {
            Backend.spawnPlanner.zones = [
                {key: "cave:1", name: "Lower cave", creatureNames: ["Rotworm"]},
                {key: "cellar:1", name: "Cellar", creatureNames: ["Rat"]}
            ]
            dialog.openForZone(Backend.spawnPlanner.zones[0])
            dialog.zoneFilter = "lower"
            tryVerify(() => dialog.opened)
            findChild(dialog.contentItem, "spawnCompareSelection").clicked()
            compare(dialog.page, "compare")
            compare(Backend.spawnPlanner.comparison.columns.map(column => column.key), ["cave:1"])
            const search = findChild(dialog.contentItem, "spawnPlannerCompareSearch")
            tryCompare(search, "visible", true)
            search.text = "rat"
            const candidate = findChild(dialog.contentItem, "spawnPlannerCompareCandidate")
            tryCompare(candidate, "count", 1)
            tryVerify(() => candidate.itemAtIndex(0) !== null)
            mouseClick(candidate.itemAtIndex(0))
            compare(Backend.spawnPlanner.comparison.columns.map(column => column.key), ["cave:1", "cellar:1"])
            const pinName = "spawnPlannerPin:cellar:1"
            tryVerify(() => findChild(dialog.contentItem, pinName) !== null)
            findChild(dialog.contentItem, pinName).click()
            compare(Backend.spawnPlanner.comparison.benchmarkKey, "cellar:1")
            findChild(dialog.contentItem, "spawnPlannerCompareBack").click()
            compare(dialog.page, "zones")
            compare(dialog.zoneFilter, "lower")
            compare(Backend.spawnPlanner.selectedZoneId, "cave:1")
        }

        function test_reportReferenceOpensCompareAndExplainsWhatChanged() {
            dialog.openForZone(Backend.spawnPlanner.zones[0])
            tryVerify(() => dialog.opened)
            const reference = findChild(dialog.contentItem, "spawnUseBenchmark")
            verify(waitForRendering(reference))
            mouseClick(reference)
            compare(dialog.page, "compare")
            compare(Backend.spawnPlanner.comparison.benchmarkKey, "blacktek:cave")
            const status = findChild(dialog.contentItem, "spawnPlannerCompareStatus")
            compare(status.text, "Add another spawn or group to compare with Cave.")
            const candidate = findChild(dialog.contentItem, "spawnPlannerCompareCandidate")
            compare(candidate.model[0].key, "legacy:rat")
            const search = findChild(dialog.contentItem, "spawnPlannerCompareSearch")
            tryCompare(search, "visible", true)
            search.accepted()
            verify(status.text.includes("lower than the reference"))
        }

        function test_addToGroupFromReport() {
            Backend.spawnPlanner.zones = [
                {key: "blacktek:cave", name: "Cave", creatureNames: ["Rotworm"]}
            ]
            Backend.spawnPlanner.createGroup("Underground", "")
            dialog.openForZone(Backend.spawnPlanner.zones[0])
            tryVerify(() => dialog.opened)
            const groupAction = findChild(dialog.contentItem, "spawnGroupSelection")
            groupAction.clicked()
            findChild(dialog.contentItem, "spawnReportAddGroup").clicked()
            compare(Backend.spawnPlanner.groups[0].members.map(member => member.key), ["blacktek:cave"])
            compare(dialog.page, "zones")
            groupAction.clicked()
            const add = findChild(dialog.contentItem, "spawnReportAddGroup")
            verify(!add.enabled)
            findChild(dialog.contentItem, "spawnReportNewGroup").clicked()
            compare(dialog.page, "groups")
            const name = findChild(dialog.contentItem, "spawnPlannerNewGroupName")
            name.text = "Caves"
            name.textEdited()
            findChild(dialog.contentItem, "spawnPlannerCreateGroup").click()
            compare(Backend.spawnPlanner.groups[1].members.map(member => member.key), ["blacktek:cave"])
            findChild(dialog.contentItem, "spawnPlannerCompareGroup").click()
            compare(dialog.page, "compare")
            findChild(dialog.contentItem, "spawnPlannerCompareSearch").text = "rotworm"
            const candidate = findChild(dialog.contentItem, "spawnPlannerCompareCandidate")
            tryCompare(candidate, "count", 2)
            compare(candidate.model.map(row => row.key), ["blacktek:cave", "group:group-0"])
            findChild(dialog.contentItem, "spawnPlannerCompareBack").click()
            compare(dialog.page, "groups")
            compare(Backend.spawnPlanner.selectedGroupId, "group-1")
            findChild(dialog.contentItem, "spawnPlannerUseGroupReference").click()
            compare(dialog.page, "compare")
            compare(Backend.spawnPlanner.comparison.benchmarkKey, "group:group-1")
            compare(findChild(dialog.contentItem, "spawnPlannerCompareStatus").text,
                    "Add another spawn or group to compare with Caves.")
        }

        function test_groupSearchAddsCreaturesFromMultipleZones() {
            Backend.spawnPlanner.zones = [
                {key: "cave:1", name: "Lower cave", creatureNames: ["Rotworm"]},
                {key: "cave:2", name: "Upper cave", creatureNames: ["Rotworm", "Rat"]},
                {key: "cellar:1", name: "Cellar", creatureNames: ["Rat"]}
            ]
            dialog.openForZone(Backend.spawnPlanner.zones[0])
            dialog.page = "groups"
            tryVerify(() => dialog.opened)
            findChild(dialog.contentItem, "spawnPlannerCreateGroupToggle").click()
            const name = findChild(dialog.contentItem, "spawnPlannerNewGroupName")
            name.text = "Rotworms"
            name.textEdited()
            findChild(dialog.contentItem, "spawnPlannerCreateGroup").click()
            compare(Backend.spawnPlanner.groups[0].name, "Rotworms")
            compare(Backend.spawnPlanner.selectedZoneId, "cave:1")
            const search = findChild(dialog.contentItem, "spawnPlannerGroupZoneSearch")
            search.text = "rotworm"
            search.textEdited()
            const candidates = findChild(dialog.contentItem, "spawnPlannerGroupZoneList")
            tryCompare(candidates, "count", 2)
            candidates.forceLayout()
            for (let i = 0; i < 2; ++i) {
                candidates.positionViewAtIndex(i, ListView.Contain)
                tryVerify(() => candidates.itemAtIndex(i) !== null)
                const item = candidates.itemAtIndex(i)
                findChild(item, "spawnPlannerGroupZoneCheck").click()
            }
            findChild(dialog.contentItem, "spawnPlannerAddGroupZone").click()
            compare(Backend.spawnPlanner.groups[0].members.map(member => member.key), ["cave:1", "cave:2"])
        }

        function test_comparisonKeepsBenchmarkAndLabelsFixed_data() {
            return [{tag: "fluent", theme: "fluent-dark", width: 950},
                    {tag: "narrow_tibia", theme: "tibia-ui", width: 620}]
        }

        function test_comparisonAcceptsKillTimesPerColumn() {
            dialog.width = 620
            dialog.height = 520
            Backend.spawnPlanner.comparison = {
                benchmarkKey: "blacktek:cave",
                fields: [{id: "maximum", label: "Max kills per hour", type: "number", prominent: true}],
                columns: [
                    {key: "blacktek:cave", label: "Lower cave", values: {maximum: 60}},
                    {key: "legacy:rat", label: "Rat field", values: {maximum: 120}}
                ]
            }
            dialog.openPlanner()
            dialog.page = "compare"
            tryVerify(() => dialog.opened)
            const toggle = findChild(dialog.contentItem, "spawnCompareToggleKillTimes")
            const field = findChild(dialog.contentItem, "spawnCompareKillTime:blacktek:cave")
            verify(!field.visible)
            mouseClick(toggle)
            tryVerify(() => field.visible && field.width > 0)
            verify(waitForRendering(field))
            mouseClick(field)
            tryVerify(() => field.activeFocus)
            keyClick(Qt.Key_1)
            keyClick(Qt.Key_0)
            compare(field.text, "10")
            keyClick(Qt.Key_Return)
            tryCompare(field, "text", "10")
            compare(Backend.spawnPlanner.comparison.columns[0].secondsPerKill, 10)
            compare(findChild(dialog.contentItem, "spawnCompareValue:blacktek:cave:maximum").text, "60")
            compare(findChild(dialog.contentItem, "spawnCompareValue:blacktek:cave:estimatedKills").text,
                    (51.4).toLocaleString(Qt.locale(), "f", 1))
            compare(findChild(dialog.contentItem, "spawnCompareValue:legacy:rat:estimatedKills").text, "Set kill time")

            const second = findChild(dialog.contentItem, "spawnCompareKillTime:legacy:rat")
            mouseClick(second)
            keyClick(Qt.Key_5)
            mouseClick(field)
            compare(Backend.spawnPlanner.comparison.columns[1].secondsPerKill, 5)
            compare(Backend.spawnPlanner.comparison.columns[0].secondsPerKill, 10)
            keyClick(Qt.Key_A, Qt.ControlModifier)
            keyClick(Qt.Key_Backspace)
            keyClick(Qt.Key_Return)
            compare(Backend.spawnPlanner.comparison.columns[0].secondsPerKill, 0)
            compare(findChild(dialog.contentItem, "spawnCompareValue:blacktek:cave:estimatedKills").text, "Set kill time")

            mouseClick(toggle)
            tryCompare(second, "visible", false)
            verify(findChild(dialog.contentItem, "spawnCompareValue:legacy:rat:estimatedKills").visible)
            mouseClick(toggle)
            tryCompare(second, "visible", true)
            compare(second.text, "5")
        }

        function test_comparisonShowsValuesDifferencesAndMissingData() {
            Backend.uiTheme.style = "tibia-ui"
            dialog.width = 620
            Backend.spawnPlanner.comparison = {
                benchmarkKey: "blacktek:cave",
                fields: [
                    {id: "tiles", label: "Walkable tiles", type: "number"},
                    {id: "xp", label: "Experience per kill", type: "number", unit: "XP", prominent: true},
                    {id: "loot", label: "Average loot per kill", type: "number", prominent: true},
                    {id: "health", label: "Creature health", type: "number", prominent: true}
                ],
                columns: [
                    {key: "blacktek:cave", label: "Lower Cave", values: {xp: 90, loot: 10, tiles: 20, health: 300}},
                    {key: "legacy:rat", label: "Rat Field", values: {xp: 110, loot: 0},
                     incompleteFields: ["loot", "health"], deltas: {xp: 20}}
                ]
            }
            dialog.openPlanner()
            dialog.page = "compare"
            tryVerify(() => dialog.opened)
            const body = findChild(dialog.contentItem, "spawnPlannerCompareRows")
            tryVerify(() => body.width > 0)
            compare(body.contentWidth, body.width, "Two comparison columns fit at the narrow width")
            const reference = findChild(dialog.contentItem, "spawnCompareValue:blacktek:cave:xp")
            const comparison = findChild(dialog.contentItem, "spawnCompareValue:legacy:rat:xp")
            compare(reference.text, "90 XP")
            compare(comparison.text, "110 XP")
            compare(findChild(dialog.contentItem, "spawnCompareDifference:legacy:rat:xp").text, "+20")
            compare(findChild(dialog.contentItem, "spawnCompareValue:legacy:rat:loot").text, "0")
            compare(findChild(dialog.contentItem, "spawnCompareDifference:legacy:rat:loot").text, "Partial data")
            compare(findChild(dialog.contentItem, "spawnCompareValue:legacy:rat:health").text, "No data")
            verify(findChild(dialog.contentItem, "spawnCompareMetric:tiles") === null)
            findChild(dialog.contentItem, "spawnCompareMetricsMode").click()
            tryVerify(() => findChild(dialog.contentItem, "spawnCompareMetric:tiles") !== null)
            findChild(dialog.contentItem, "spawnCompareColumnMenu:blacktek:cave").click()
            const menu = findChild(dialog.contentItem, "spawnCompareOptions:blacktek:cave")
            tryVerify(() => menu.opened)
            const clear = findChild(menu.contentItem, "spawnCompareClearReference")
            mouseClick(clear)
            compare(Backend.spawnPlanner.comparison.benchmarkKey, "")
            compare(Backend.spawnPlanner.comparison.columns.length, 2)
        }

        function test_comparisonKeepsBenchmarkAndLabelsFixed(data) {
            Backend.uiTheme.style = data.theme
            Backend.spawnPlanner.comparison = {
                benchmarkKey: "zone0",
                fields: Array.from({length: 30}, (_, i) => ({id: "field" + i, label: "Measure " + i, type: "number"})),
                columns: Array.from({length: 12}, (_, i) => ({key: "zone" + i, label: "Zone " + i, complete: true,
                    values: {field0: i}, deltas: {field0: i}}))
            }
            dialog.width = data.width
            dialog.height = 470
            dialog.openPlanner()
            dialog.page = "compare"
            tryVerify(() => dialog.opened)
            const body = findChild(dialog.contentItem, "spawnPlannerCompareRows")
            const headers = findChild(dialog.contentItem, "spawnPlannerCompareHeaders")
            const labels = findChild(dialog.contentItem, "spawnPlannerCompareLabels")
            const benchmark = findChild(dialog.contentItem, "spawnPlannerBenchmarkHeading")
            const benchmarkValues = findChild(dialog.contentItem, "spawnPlannerBenchmarkValues")
            tryVerify(() => body.contentWidth > body.width && body.contentHeight > body.height)
            const original = benchmark.mapToItem(dialog.contentItem, 0, 0)
            body.contentX = 160
            body.contentY = 110
            tryCompare(headers, "contentX", body.contentX)
            tryCompare(labels, "contentY", body.contentY)
            tryCompare(benchmarkValues, "contentY", body.contentY)
            compare(benchmark.mapToItem(dialog.contentItem, 0, 0), original)
        }

        function test_sortByConfiguredFieldLeavesUnknownValuesLast() {
            Backend.spawnPlanner.zones = [
                {key: "a", name: "A", fields: {}},
                {key: "b", name: "B", fields: {reward: 6}},
                {key: "c", name: "C", fields: {reward: 12}}
            ]
            dialog.zoneSort = 3
            compare(dialog.filteredZones.map(row => row.key), ["c", "b", "a"])
            verify(dialog.zoneSubtitle(dialog.filteredZones[0]).includes("Reward"))
        }

        function test_customCategoryOrderAndDirection() {
            Backend.spawnPlanner.fields = [
                {id: "guild", label: "Guild tier", type: "category", summary: "mix",
                 sortable: true, order: ["Novice", "Specialist", "Veteran"], sortDirection: "asc"}
            ]
            Backend.spawnPlanner.zones = [
                {key: "v", name: "Alpha", fields: {guild: "Veteran"}},
                {key: "s", name: "Beta", fields: {guild: "Specialist"}},
                {key: "n", name: "Charlie", fields: {guild: "Novice"}},
                {key: "x", name: "Delta", fields: {guild: "Other"}},
                {key: "m", name: "Echo", fields: {}}
            ]
            dialog.zoneSort = 1
            compare(dialog.filteredZones.map(row => row.key), ["n", "s", "v", "x", "m"])
        }

        function test_noCatalogueKeepsRoster() {
            Backend.spawnPlanner.hasCatalogue = false
            Backend.spawnPlanner.catalogueSize = 0
            Backend.spawnPlanner.fields = []
            Backend.spawnPlanner.coverageLabel = ""
            Backend.spawnPlanner.scope = {
                name: "Uncatalogued cave",
                respawnsPerHour: 120.5,
                monsters: [{name: "Configured spawn", expectedCount: 2, known: false}]
            }
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            compare(dialog.summaryFields().length, 0)
            verify(!dialog.hasCoverage)
            verify(findChild(dialog.contentItem, "spawnMonsterRow") !== null)
            let rate = findChild(dialog.contentItem, "spawnRespawnsPerHour")
            verify(rate && rate.visible)
            compare(rate.text, (120.5).toLocaleString(Qt.locale(), "f", 1))
            Backend.spawnPlanner.scope = {name: "Disabled spawns", respawnsPerHour: 0}
            tryVerify(() => {
                rate = findChild(dialog.contentItem, "spawnRespawnsPerHour")
                return rate && rate.text === (0).toLocaleString(Qt.locale(), "f", 1)
            })
            Backend.spawnPlanner.scope = {name: "Spawns with no steady schedule"}
            tryVerify(() => !findChild(dialog.contentItem, "spawnRespawnsPerHour"))
        }

        function test_groupShowsMapBasedKillRate() {
            Backend.spawnPlanner.createGroup("Caves", "")
            Backend.spawnPlanner.groupReport = {name: "Caves", respawnsPerHour: 60}
            dialog.openPlanner()
            dialog.page = "groups"
            tryVerify(() => dialog.opened)
            const rate = findChild(dialog.contentItem, "spawnGroupRespawnsPerHour")
            verify(rate && rate.visible)
            compare(rate.text, (60).toLocaleString(Qt.locale(), "f", 1))
        }

        function test_configuredScoreIsProminentAndSortable() {
            Backend.spawnPlanner.fields = [
                {id: "input", label: "Static input", type: "number", details: true,
                 derived: {op: "ratio"}},
                {id: "supplies", label: "Supplies dropped", type: "number", summary: "average", sortable: true},
                {id: "score", label: "Survey potential", type: "number", sortable: true,
                 prominent: true, description: "100 is the reference", derived: {op: "weightedMedianIndex"}}
            ]
            Backend.spawnPlanner.scope = {
                name: "Cave", fields: {input: 35, supplies: 5, score: 120}, walkableTileCount: 8,
                monsters: [{name: "Lookout", expectedCount: 2, known: true}]
            }
            Backend.spawnPlanner.zones = [
                {key: "a", name: "A", fields: {}},
                {key: "b", name: "B", fields: {score: 95}},
                {key: "c", name: "C", fields: {score: 120}}
            ]
            compare(dialog.summaryFields().map(field => field.id), ["score", "supplies"])
            verify(dialog.reportMetrics().some(row => row.label === "Static input" && row.value === "35"))
            verify(dialog.reportMetrics().some(row => row.label === "Walkable tiles" && row.value === "8"))
            dialog.zoneSort = 1
            compare(dialog.filteredZones.map(row => row.key), ["c", "b", "a"])
        }

        function test_genericNestedTablesRetainRows() {
            const rows = dialog.tableRows([
                {name: "Container", children: [{name: "Nested entry"}]}
            ])
            compare(rows[0].row.name, "Container")
            compare(rows[1].row.name, "Nested entry")
            compare(rows[1].depth, 1)
        }

        function test_opensAndFiltersExistingRosters() {
            dialog.openPlanner()
            tryVerify(() => Backend.spawnPlanner.openedMap === mockMapView)
            compare(dialog.filteredZones.length, 2)
            dialog.zoneFilter = "cave"
            dialog.updateZoneFilter()
            compare(dialog.filteredZones.length, 1)
            compare(dialog.filteredZones[0].key, "blacktek:cave")
        }

        function test_hidesCreatureTypesInMixedSpawn_data() {
            return [
                {tag: "fluent", theme: "fluent-dark", width: 956},
                {tag: "narrow_tibia", theme: "tibia-ui", width: 620}
            ]
        }

        function test_hidesCreatureTypesInMixedSpawn(data) {
            Backend.uiTheme.style = data.theme
            dialog.width = data.width
            Backend.spawnPlanner.scope = Object.assign({}, Backend.spawnPlanner.scope, {
                monsters: [{name: "Hero", expectedCount: 8}, {name: "Hunter", expectedCount: 2}]
            })
            dialog.openForZone(Backend.spawnPlanner.zones[0])
            tryVerify(() => dialog.opened)
            const filter = findChild(dialog.contentItem, "spawnCreatureFilter")
            const popup = findChild(dialog.contentItem, "spawnCreatureFilterPopup")
            const hero = findChild(popup.contentItem, "spawnCreatureFilterOption0")
            const hunter = findChild(popup.contentItem, "spawnCreatureFilterOption1")
            const reset = findChild(popup.contentItem, "spawnCreatureFilterReset")
            const done = findChild(popup.contentItem, "spawnCreatureFilterDone")
            verify(filter.visible)
            verify(waitForRendering(filter))

            mouseClick(filter)
            tryVerify(() => popup.opened)
            verify(waitForRendering(hero))
            mouseClick(hero)
            verify(popup.opened)
            compare(dialog.visibleMonsters.map(monster => monster.name), ["Hunter"])
            compare(findChild(dialog.contentItem, "spawnMonsterName").text, "Hunter")
            compare(dialog.report.fields.power, 14)

            hunter.forceActiveFocus()
            tryVerify(() => hunter.activeFocus)
            keyClick(Qt.Key_Space)
            verify(popup.opened)
            compare(dialog.visibleMonsters.length, 0)

            mouseClick(reset)
            verify(popup.opened)
            compare(dialog.visibleMonsters.length, 2)
            verify(hero.checked && hunter.checked)
            mouseClick(done)
            tryCompare(popup, "opened", false)

            filter.forceActiveFocus()
            keyClick(Qt.Key_Space)
            tryVerify(() => popup.opened)
            keyClick(Qt.Key_Escape)
            tryCompare(popup, "opened", false)
            verify(dialog.opened)

            dialog.setCreatureVisible("Hunter", false)
            dialog.selectZone(Backend.spawnPlanner.zones[1])
            compare(dialog.hiddenCreatures.length, 0)
        }

        function test_categoryExplainsComparisonWhenAvailable() {
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            const description = findChild(dialog.contentItem, "spawnCategoryDescription")
            verify(description.visible)
            compare(description.text, Backend.spawnPlanner.scope.identityDescription)
            Backend.spawnPlanner.scope = Object.assign({}, Backend.spawnPlanner.scope, {identityDescription: ""})
            verify(!description.visible)
        }

        function test_paintedAreaControlsStayTransient() {
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            mouseClick(findChild(dialog.contentItem, "paintHuntArea"))
            compare(mockMapView.startCalls, 1)
            verify(mockMapView.spawnAnalysisPainting)
            verify(Backend.spawnPlanner.paintedAreaSelected)
            tryVerify(() => dialog.height < 175)
            tryCompare(dialog, "x", 12)
            tryCompare(dialog, "y", 12)
            mouseClick(findChild(dialog.contentItem, "erasePaintedHunt"))
            verify(mockMapView.spawnAnalysisEraseMode)
            const review = findChild(dialog.contentItem, "finishPaintedHunt")
            verify(waitForRendering(review))
            mouseClick(review)
            compare(mockMapView.stopCalls, 1)
            verify(!mockMapView.spawnAnalysisPainting)
            tryVerify(() => dialog.height > 175)
            compare(mockMapView.spawnAnalysisFootprintCount, 4)
            dialog.mapView.clearSpawnAnalysisFootprint()
            compare(mockMapView.clearCalls, 1)
            compare(mockMapView.spawnAnalysisFootprintFloorCount, 0)
        }

        function test_selectedSpawnConnectsToMapZoneEditor() {
            dialog.selectZone(Backend.spawnPlanner.zones[0])
            compare(Backend.spawnPlanner.selectedZoneId, "blacktek:cave")
            compare(mockMapView.previewSource, "cave.toml")
            compare(mockMapView.previewName, "Cave")
        }

        function test_coverageFilteringAndMapPeek() {
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            verify(dialog.width <= root.width)
            dialog.page = "coverage"
            compare(dialog.visibleGaps[0].name, "Power 1-25")
            dialog.coverageCategory = 2
            dialog.coverageQuery = "close"
            compare(dialog.visibleGaps[0].name, "Unused entry")
            dialog.page = "zones"
            dialog.showOnMap()
            compare(mockMapView.centeredAt, [100, 100, 7])
            tryVerify(() => dialog.height < 130)
            dialog.mapPeek = false
            tryVerify(() => dialog.height > 130)
        }

        function test_configuredTablesExpandOnDemand() {
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            const row = findChild(dialog.contentItem, "spawnMonsterRow")
            verify(dialog.entryHasDetails(dialog.monsters[0]), JSON.stringify(dialog.monsters[0]))
            verify(row !== null, "Create a creature row")
            tryCompare(row, "enabled", true)
            verify(waitForRendering(row))
            mouseClick(row)
            compare(dialog.expandedMonster, "Cave entity")
            mouseClick(row)
            compare(dialog.expandedMonster, "")
        }

        function test_reportAtSmallerSize() {
            dialog.width = 720
            dialog.height = 510
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            const row = findChild(dialog.contentItem, "spawnMonsterRow")
            verify(row !== null && row.width > 250)
            tryVerify(() => row.mapToItem(dialog.contentItem, row.width, 0).x <= dialog.contentItem.width + 1)
            dialog.page = "coverage"
            compare(dialog.visibleGaps.length, 1)
        }

        function test_longReportAndLootStayReadable() {
            const longName = "Creature with a very long name repeated for layout testing ".repeat(6).trim()
            const longItem = "An unusually long loot item name that must wrap within the item column ".repeat(6).trim()
            const longZone = "ContributingZoneWithoutAnySpaces".repeat(14)
            const columns = [
                {id: "name", label: "Item from the creature’s nested drop table"},
                {id: "count", label: "Quantity range"}, {id: "chance", label: "Overall drop chance"},
                {id: "price", label: "Known sell value"}, {id: "source", label: "Price source"}
            ]
            Backend.spawnPlanner.fields = [
                {id: "reward", label: "Expected reward per kill with known sell value", type: "number", summary: "average"},
                {id: "loot", label: "Loot table", type: "table", columns: columns}
            ]
            Backend.spawnPlanner.scope = {
                name: "Long hunt report",
                fields: {reward: 120000000},
                floors: [{z: 7, count: 11}, {z: 8, count: 2}],
                contributingZones: [longZone, "A second zone"],
                monsters: [{name: longName, expectedCount: 13, known: true, values: {
                    reward: 120000000,
                    loot: [{name: longItem, count: "1 to 4", chance: "1.25%", price: "125 gold", source: "Known shop"}]
                }}]
            }
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            verify(dialog.width > 900 && dialog.height > 600)
            dialog.showDetails = true
            dialog.expandedMonster = longName

            const scroll = findChild(dialog.contentItem, "spawnReportScroll")
            const name = findChild(dialog.contentItem, "spawnMonsterName")
            const zones = findChild(dialog.contentItem, "spawnContributingZones")
            const lootRow = findChild(dialog.contentItem, "spawnTableRow")
            verify(lootRow !== null)
            const item = findChild(lootRow, "spawnTableCell")
            tryVerify(() => !lootRow.stacked && item.lineCount > 1)
            compare(item.text, longItem)
            verify(!item.truncated && !name.truncated && !zones.truncated)
            verify(zones.text.endsWith("\nA second zone"))

            dialog.width = 530
            dialog.height = 480
            tryVerify(() => lootRow.stacked && name.lineCount > 1 && zones.lineCount > 2)
            verify(!item.truncated && !name.truncated && !zones.truncated)
            verify(lootRow.width <= scroll.availableWidth)
            verify(scroll.contentHeight > scroll.availableHeight)
            verify(item.mapToItem(lootRow, item.width, 0).x <= lootRow.width + 1)
        }

        function test_escapeReturnsFromPainting() {
            dialog.openPlanner()
            tryVerify(() => dialog.opened)
            dialog.startPainting()
            tryCompare(dialog, "x", 12)
            keyClick(Qt.Key_Escape)
            tryVerify(() => !mockMapView.spawnAnalysisPainting)
            verify(dialog.opened)
        }
    }
}
