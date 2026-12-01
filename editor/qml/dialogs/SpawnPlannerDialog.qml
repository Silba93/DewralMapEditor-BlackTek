pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Tibia 1.0
import "../style"
import "../themes/fluent/Colors.js" as Colors

DmeDialog {
    id: dialog
    required property var mapView
    property var zoneEditor
    property var planner: Backend.spawnPlanner
    property string page: "zones"
    readonly property bool compactPainting: mapView.spawnAnalysisPainting
    readonly property bool compactInspection: mapView.spawnPlannerInspecting === true
    property bool mapPeek: false
    readonly property bool compactMode: compactPainting || compactInspection || mapPeek
    readonly property bool hasCatalogue: planner.hasCatalogue
    readonly property bool areaSelected: planner.paintedAreaSelected
    readonly property bool hasPaint: mapView.spawnAnalysisFootprintCount > 0
    readonly property var report: planner.scope || ({})
    readonly property bool hasReport: !!report.name
    readonly property string comparisonKey: areaSelected ? (hasPaint ? "painted" : "")
                                                          : planner.selectedZoneId || ""
    readonly property var monsters: report.monsters || []
    readonly property var creatureNames: Array.from(new Set(monsters.map(monster => monster.name)))
    property list<string> hiddenCreatures: []
    readonly property var visibleMonsters: hiddenCreatures.length
        ? monsters.filter(monster => !hiddenCreatures.includes(monster.name)) : monsters
    readonly property bool creaturesFiltered: visibleMonsters.length < monsters.length
    readonly property string creatureFilterScope: areaSelected ? "area" : "zone:" + planner.selectedZoneId
    readonly property color panelColor: Colors.c("popup")
    readonly property bool mapIncomplete: (planner.mapDiagnostics || []).length > 0
    readonly property var fields: planner.fields || []
    readonly property var sortableFields: prominentFirst(fields.filter(field => field.sortable))
    readonly property var coverageFields: fields.filter(field => !!field.coverage)
    readonly property string unplacedLabel: planner.coverageLabel || ""
    readonly property bool hasCoverage: coverageFields.length > 0 || !!unplacedLabel
    property string zoneFilter: ""
    property int zoneSort: 0
    property var filteredZones: []
    property int coverageCategory: 0
    property string coverageQuery: ""
    property string expandedMonster: ""
    property bool showDetails: false
    property bool showCatalogue: false
    property bool choosingGroup: false
    property string groupFeedback: ""
    property bool hasInspectedZone: false
    property bool comparisonFromGroup: false
    readonly property var availableGroups: (planner.groups || []).filter(group =>
        !(group.members || []).some(member => member.key === comparisonKey))
    property point reportPosition: Qt.point(0, 0)
    readonly property var visibleGaps: {
        const category = coverageCategory < coverageFields.length ? coverageFields[coverageCategory].id : "unusedEntry";
        const query = coverageQuery.trim().toLocaleLowerCase();
        return (planner.gaps || []).filter(row => row.kind === category && (!query || matches(query, row.name, JSON.stringify(row.values || {}), row.value)));
    }

    // The lazy loader has no geometry. Use the editor overlay as the popup's visual parent.
    parent: Overlay.overlay
    title: compactPainting ? "Paint an area" : compactInspection ? "Inspect spawns"
                          : mapPeek ? "Spawn location" : "Spawn Planner"
    width: Math.min(compactMode ? 380 : 1240, parent ? Math.max(0, parent.width - 24) : 1240)
    height: compactMode ? compactControls.implicitHeight + topPadding + bottomPadding + header.implicitHeight
                        : Math.min(840, parent ? Math.max(0, parent.height - 24) : 840)
    padding: tibiaTheme ? 8 : 12
    modal: false
    dim: false
    closePolicy: compactMode ? Popup.NoAutoClose : Popup.CloseOnEscape
    background: Rectangle {
        color: Qt.rgba(dialog.panelColor.r, dialog.panelColor.g, dialog.panelColor.b, 1)
        border.color: Colors.c("border")
        radius: dialog.tibiaTheme ? 0 : 6
    }

    component Caption: Label {
        textFormat: Text.PlainText
        color: Colors.c("muted")
        font.family: Colors.family()
        font.pixelSize: 12
    }
    component Heading: Label {
        textFormat: Text.PlainText
        color: Colors.c("heading")
        font.family: Colors.family()
        font.pixelSize: 15
        font.bold: true
    }
    component Panel: Rectangle {
        color: Colors.c("surface")
        border.color: Colors.c("border")
        radius: Colors.isTibia() ? 0 : 5
    }
    component MetricGrid: GridLayout {
        id: metrics
        required property var rows
        property int valueSize: 14
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        columns: Math.max(1, Math.min(4, Math.floor(width / 175)))
        uniformCellWidths: true
        columnSpacing: 14
        rowSpacing: 10
        Repeater {
            model: metrics.rows
            delegate: ColumnLayout {
                id: metric
                required property var modelData
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                spacing: 2
                ToolTip.visible: !!modelData.description && metricHover.hovered
                ToolTip.text: modelData.description || ""
                ToolTip.delay: 600
                HoverHandler { id: metricHover }
                Caption {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: metric.modelData.label
                }
                Heading {
                    objectName: metric.modelData.id === "respawnsPerHour" ? "spawnRespawnsPerHour" : "spawnMetricValue"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    text: metric.modelData.value
                    font.pixelSize: metrics.valueSize
                }
            }
        }
    }
    component CatalogueTableLine: GridLayout {
        id: tableLine
        required property var tableColumns
        property var values: null
        property bool stacked: false
        property int depth: 0
        readonly property bool headerRow: values === null
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        columns: stacked ? (width >= 230 ? 2 : 1) : Math.max(1, tableColumns.length)
        uniformCellWidths: stacked
        columnSpacing: 10
        rowSpacing: 5
        Repeater {
            model: tableLine.tableColumns
            delegate: ColumnLayout {
                id: cell
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: index === 0 && !tableLine.stacked ? 2 : 1
                Layout.columnSpan: index === 0 && tableLine.stacked ? tableLine.columns : 1
                Layout.alignment: Qt.AlignTop
                spacing: 1
                Caption {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: tableLine.stacked && cell.index > 0
                    wrapMode: Text.Wrap
                    text: cell.modelData.label
                }
                Caption {
                    objectName: "spawnTableCell"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    wrapMode: Text.Wrap
                    font.bold: tableLine.headerRow || cell.index === 0
                    color: tableLine.headerRow ? Colors.c("muted") : Colors.c("heading")
                    leftPadding: cell.index === 0 ? Math.min(tableLine.depth, 4) * 9 : 0
                    text: tableLine.headerRow ? cell.modelData.label
                                             : dialog.fieldFormat(tableLine.values[cell.modelData.id], null)
                }
            }
        }
    }
    component PlannerRow: ItemDelegate {
        id: control
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        padding: 8
        background: Rectangle {
            color: control.highlighted ? Colors.c("selected") : control.hovered ? Colors.c("hover") : "transparent"
            border.color: control.activeFocus || control.highlighted ? Colors.c("selectedBorder") : "transparent"
            radius: Colors.isTibia() ? 0 : 3
        }
    }

    function openPlanner() {
        open();
    }
    function inspectOverlay() {
        mapPeek = false;
        hasInspectedZone = false;
        mapView.startSpawnPlannerInspection();
    }
    function inspectOverlayZone(key) {
        const zone = (planner.zones || []).find(entry => entry.key === key);
        if (!zone)
            return;
        hasInspectedZone = selectZone(zone, false);
    }
    function openComparison(key = comparisonKey, asReference = false) {
        if (!key)
            return;
        if (asReference)
            planner.setBenchmark(key);
        else if (!(planner.comparison?.columns || []).some(column => column.key === key))
            planner.addComparisonColumn(key);
        comparisonFromGroup = page === "groups";
        page = "compare";
        Qt.callLater(() => comparePage.prepareComparison());
    }
    function addCurrentToGroup(group) {
        if (!group || !planner.addGroupZones(group.id, [comparisonKey]))
            return;
        choosingGroup = false;
        groupFeedback = planner.plannerFileError ? "" : "Added to " + group.name;
    }
    function setCreatureVisible(name, visible) {
        hiddenCreatures = visible ? hiddenCreatures.filter(hidden => hidden !== name)
                                 : Array.from(hiddenCreatures).concat(name);
        if (!visible && expandedMonster === name)
            expandedMonster = "";
    }
    function openForZone(zone) {
        if (!zone || !zone.key)
            return false;
        openPlanner();
        zoneFilter = "";
        mapPeek = false;
        if (!selectZone(zone))
            return false;
        Qt.callLater(revealSelectedRow);
        return true;
    }
    function revealSelectedRow() {
        if (!visible)
            return;
        const index = filteredZones.findIndex(row => row.key === planner.selectedZoneId);
        if (index >= 0) {
            zoneList.forceLayout();
            zoneList.positionViewAtIndex(index, ListView.Contain);
        }
        const reportView = reportScroll.contentItem;
        reportView.contentY = reportView.originY;
    }
    function matches(query, ...values) {
        return values.join(" ").toLocaleLowerCase().includes(query);
    }
    function number(value, digits = 0) {
        return value === undefined || value === null || !Number.isFinite(Number(value)) ? "\u2014" : Number(value).toLocaleString(Qt.locale(), "f", digits);
    }
    function fieldValue(row, field) {
        if (!row || !field)
            return undefined;
        const values = row.fields || row.values || {};
        return Object.prototype.hasOwnProperty.call(values, field.id) ? values[field.id] : undefined;
    }
    function fieldLabel(field) { return field && field.label ? field.label : ""; }
    function prominentFirst(list) {
        return list.filter(field => field.prominent === true)
            .concat(list.filter(field => field.prominent !== true));
    }
    function isList(value) {
        return value !== null && typeof value === "object" && typeof value.length === "number";
    }
    function fieldFormat(value, field) {
        if (value === undefined || value === null || value === "")
            return "\u2014";
        if (isList(value))
            return Array.from(value, entry => String(entry)).join(", ");
        if (typeof value === "object")
            return JSON.stringify(value);
        if (field && field.type === "number" && Number.isFinite(Number(value)))
            return number(value, field.decimals === undefined ? 0 : Number(field.decimals)) + (field.unit ? " " + field.unit : "");
        return String(value);
    }
    function summaryFields() {
        return prominentFirst(fields.filter(field => (field.summary || field.derived)
            && !field.details && fieldValue(report, field) !== undefined));
    }
    function reportSummaryRows() {
        const rows = [];
        if (report.respawnsPerHour !== undefined && report.respawnsPerHour !== null)
            rows.push({id: "respawnsPerHour", label: "Max kills per hour",
                value: number(report.respawnsPerHour, 1),
                description: "Assumes every enabled spawn attempt succeeds and each creature is killed immediately."});
        return rows.concat(summaryFields().map(field => metricRow(report, field)));
    }
    function metricRow(row, field, label) {
        return {label: label || field.label, value: fieldDisplay(row, field), description: field.description};
    }
    function fieldDisplay(row, field) {
        let value = fieldValue(row, field);
        if (row && row.mixes && row.mixes[field.id]) {
            value = row.mixes[field.id].map(entry => entry.value + " (" + number(entry.count, Number.isInteger(entry.count) ? 0 : 2) + ")").join(", ");
        }
        return fieldFormat(value, field);
    }
    function tableRows(rows, depth = 0) {
        const result = [];
        for (const row of rows || []) {
            result.push({row: row, depth: depth});
            result.push(...tableRows(row.children || [], depth + 1));
        }
        return result;
    }
    function tableColumns(field) { return field && field.columns ? field.columns : []; }
    function entryHasDetails(monster) {
        return fields.some(field => field.type === "table" ? rowDetail(monster, field).length > 0
            : field.details && fieldValue(monster, field) !== undefined);
    }
    function updateZoneFilter() {
        const query = zoneFilter.trim().toLocaleLowerCase();
        const rows = (planner.zones || []).filter(row => !query || matches(query, row.name, row.identity, JSON.stringify(row.fields || {})));
        const field = zoneSort > 0 ? sortableFields[zoneSort - 1] : null;
        rows.sort((a, b) => {
            if (!field)
                return a.name.localeCompare(b.name);
            const first = fieldValue(a, field);
            const second = fieldValue(b, field);
            if (first === undefined || first === null) return second === undefined || second === null ? a.name.localeCompare(b.name) : 1;
            if (second === undefined || second === null) return -1;
            let comparison;
            if (field.type === "category" && field.order && field.order.length) {
                const firstIndex = field.order.indexOf(String(first));
                const secondIndex = field.order.indexOf(String(second));
                if ((firstIndex < 0) !== (secondIndex < 0))
                    return firstIndex < 0 ? 1 : -1;
                comparison = secondIndex - firstIndex;
            } else {
                comparison = typeof first === "number" && typeof second === "number" ? second - first : String(second).localeCompare(String(first));
            }
            if (field.sortDirection === "asc") comparison = -comparison;
            return comparison || a.name.localeCompare(b.name);
        });
        filteredZones = rows;
    }
    function zoneSubtitle(row) {
        const field = zoneSort > 0 ? sortableFields[zoneSort - 1] : null;
        const summary = field && fieldValue(row, field) !== undefined
            ? fieldLabel(field) + ": " + fieldFormat(fieldValue(row, field), field) : "";
        return [summary, row.identity || ""].filter(Boolean).join("\n");
    }
    function selectZone(row, openReport = true) {
        if (openReport)
            page = "zones";
        if (planner.selectedZoneId !== row.key)
            expandedMonster = "";
        planner.selectZone(row.key);
        if (planner.selectedZoneId !== row.key)
            return false;
        mapView.setBlackTekZonePreview(row.sourceFile || "", row.sourceFile ? row.name : "");
        return true;
    }
    function selectAdjacentZone(offset) {
        if (!filteredZones.length)
            return;
        const index = filteredZones.findIndex(row => row.key === planner.selectedZoneId);
        const next = index < 0 || areaSelected ? 0 : Math.max(0, Math.min(filteredZones.length - 1, index + offset));
        selectZone(filteredZones[next]);
        zoneList.positionViewAtIndex(next, ListView.Contain);
    }
    function selectPaintedArea() {
        page = "zones";
        if (!areaSelected)
            expandedMonster = "";
        mapView.setBlackTekZonePreview("", "");
        planner.selectPaintedArea();
    }
    function startPainting() {
        selectPaintedArea();
        mapView.spawnAnalysisEraseMode = false;
        mapView.startSpawnAnalysisPainting();
    }
    function finishPainting() {
        mapView.stopSpawnAnalysisPainting();
    }
    function showOnMap() {
        mapView.centerOnPosition(report.x, report.y, report.z);
        if (report.sourceFile)
            mapView.setBlackTekZonePreview(report.sourceFile, report.name);
        mapPeek = true;
    }
    function reportMetrics() {
        const rows = [];
        if (report.walkableTileCount !== undefined && fields.some(field => field.derived))
            rows.push({label: "Walkable tiles", value: number(report.walkableTileCount)});
        const hourly = report.hourly || {};
        for (const field of fields) {
            if (field.details && (field.summary || field.derived) && fieldValue(report, field) !== undefined)
                rows.push(metricRow(report, field));
            if (Object.prototype.hasOwnProperty.call(hourly, field.id)) {
                const label = field.hourlyLabel || field.label + " per hour";
                rows.push({label: label, value: fieldFormat(hourly[field.id], field)});
            }
        }
        return rows;
    }
    function reportNotes() {
        const notes = Array.from(report.metricNotes || []).concat(
            Array.from(report.diagnostics || []), Array.from(planner.mapDiagnostics || []));
        return Array.from(new Set(notes));
    }
    function creatureMetrics(creature, details) {
        return fields.filter(field => field.type !== "table" && !!field.details === details
            && fieldValue(creature, field) !== undefined)
            .map(field => metricRow(creature, field, field.detailLabel || field.label));
    }
    function rowDetail(row, field) {
        const value = fieldValue(row, field);
        return isList(value) ? value : [];
    }
    function reposition() {
        if (!parent)
            return;
        const pos = compactMode ? Qt.point(12, 12) : reportPosition;
        x = Math.max(0, Math.min(pos.x, parent.width - width));
        y = Math.max(0, Math.min(pos.y, parent.height - height));
    }
    onOpened: reportPosition = Qt.point(x, y)
    onAboutToShow: {
        planner.open(mapView);
        updateZoneFilter();
    }
    onClosed: {
        hiddenCreatures = [];
        mapView.setBlackTekZonePreview("", "");
        planner.close();
        mapPeek = false;
    }
    onCreatureFilterScopeChanged: hiddenCreatures = []
    onComparisonKeyChanged: {
        choosingGroup = false;
        groupFeedback = "";
    }
    onZoneFilterChanged: updateZoneFilter()
    onZoneSortChanged: updateZoneFilter()
    onFieldsChanged: {
        zoneSort = 0
        coverageCategory = 0
        updateZoneFilter()
    }
    onHasCoverageChanged: if (!hasCoverage && page === "coverage")
        page = "zones"
    onCompactModeChanged: {
        if (!visible)
            return;
        if (compactMode)
            reportPosition = Qt.point(x, y);
        Qt.callLater(reposition);
    }
    onWidthChanged: if (visible && parent)
        x = Math.max(0, Math.min(x, parent.width - width))
    onHeightChanged: if (visible && parent)
        y = Math.max(0, Math.min(y, parent.height - height))

    Connections {
        target: dialog.planner
        function onOverviewChanged() {
            dialog.updateZoneFilter();
        }
    }
    Connections {
        target: dialog.mapView
        ignoreUnknownSignals: true
        function onSpawnPlannerZoneInspected(key) { dialog.inspectOverlayZone(key); }
    }
    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && dialog.compactMode
        onActivated: {
            if (dialog.compactPainting)
                dialog.finishPainting();
            else if (dialog.compactInspection)
                dialog.mapView.stopSpawnPlannerInspection();
            else
                dialog.mapPeek = false;
        }
    }
    FileDialog {
        id: cataloguePicker
        title: "Load server data"
        nameFilters: ["Server export (*.json)"]
        onAccepted: dialog.planner.loadCatalogue(selectedFile)
    }
    FolderDialog {
        id: serverFolderPicker
        title: "Choose the server folder"
        onAccepted: dialog.planner.loadCatalogueFolder(selectedFolder)
    }

    contentItem: Item {
        ColumnLayout {
            anchors.fill: parent
            visible: !dialog.compactMode
            spacing: 10
            Flow {
                Layout.fillWidth: true
                spacing: 6
                DmeButton {
                    text: "Map spawns"
                    checked: dialog.page === "zones"
                    onClicked: dialog.page = "zones"
                }
                DmeButton {
                    text: "Planning groups"
                    checked: dialog.page === "groups"
                    onClicked: dialog.page = "groups"
                }
                DmeButton {
                    text: "Compare"
                    checked: dialog.page === "compare"
                    onClicked: {
                        if (dialog.page !== "compare") {
                            dialog.comparisonFromGroup = dialog.page === "groups";
                            dialog.page = "compare";
                        }
                    }
                }
                DmeButton {
                    text: "Map overlay"
                    checked: dialog.page === "overlay"
                    onClicked: dialog.page = "overlay"
                }
                DmeButton {
                    text: "Spawn gaps"
                    visible: dialog.hasCoverage
                    checked: dialog.page === "coverage"
                    onClicked: dialog.page = "coverage"
                }
                DmeButton {
                    visible: dialog.hasCatalogue
                    text: "Server data"
                    checked: dialog.showCatalogue
                    onClicked: dialog.showCatalogue = !dialog.showCatalogue
                }
                DmeButton {
                    visible: !dialog.hasCatalogue
                    text: "Server folder..."
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: serverFolderPicker.open()
                }
                DmeButton {
                    visible: !dialog.hasCatalogue
                    variant: "primary"
                    text: "Open data file..."
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: cataloguePicker.open()
                }
                DmeButton {
                    text: "Close"
                    onClicked: dialog.close()
                }
                Caption {
                    visible: !!text
                    topPadding: 5
                    text: dialog.planner.catalogueLoading ? "Loading server data..."
                          : !dialog.hasCatalogue ? ""
                          : dialog.number(dialog.planner.catalogueSize)
                            + (dialog.planner.catalogueSize === 1 ? " creature loaded" : " creatures loaded")
                }
            }
            Caption {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                visible: dialog.showCatalogue && !!text
                wrapMode: Text.Wrap
                text: dialog.planner.cataloguePath
            }
            Flow {
                visible: dialog.showCatalogue
                Layout.fillWidth: true
                spacing: 6
                DmeButton {
                    text: "Choose another file..."
                    onClicked: cataloguePicker.open()
                }
                DmeButton {
                    text: "Server folder..."
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: serverFolderPicker.open()
                }
                DmeButton {
                    text: "Reload data"
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: dialog.planner.reloadCatalogue()
                }
            }
            ScrollView {
                id: catalogueStatus
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(90, catalogueMessage.implicitHeight)
                visible: !!catalogueMessage.text
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                clip: true
                Caption {
                    id: catalogueMessage
                    width: catalogueStatus.availableWidth
                    wrapMode: Text.Wrap
                    text: dialog.planner.errorString || (!dialog.hasCatalogue && !dialog.planner.catalogueLoading
                        ? "Load server data to see creature stats and loot." : "")
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !!dialog.planner.plannerFileError

                Caption {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: dialog.planner.plannerFileError || ""
                }
                DmeButton {
                    text: "Retry save"
                    visible: dialog.planner.canSavePlans
                    onClicked: dialog.planner.savePlans()
                }
            }

            SpawnPlannerMapOverlay {
                id: overlayPage
                visible: dialog.page === "overlay"
                Layout.fillWidth: true
                Layout.fillHeight: true
                planner: dialog.planner
                mapView: dialog.mapView
                onInspectRequested: dialog.inspectOverlay()
            }
            SpawnPlannerGroupsPage {
                id: groupsPage
                visible: dialog.page === "groups"
                Layout.fillWidth: true
                Layout.fillHeight: true
                planner: dialog.planner
                onOpenZoneRequested: zone => dialog.openForZone(zone)
                onCompareRequested: key => dialog.openComparison(key)
                onCompareAgainstRequested: key => dialog.openComparison(key, true)
            }
            SpawnPlannerComparePage {
                id: comparePage
                visible: dialog.page === "compare"
                Layout.fillWidth: true
                Layout.fillHeight: true
                planner: dialog.planner
                currentKey: dialog.comparisonFromGroup
                    ? (dialog.planner.selectedGroupId ? "group:" + dialog.planner.selectedGroupId : "")
                    : dialog.comparisonKey
                returnToGroup: dialog.comparisonFromGroup
                onReturnRequested: dialog.page = dialog.comparisonFromGroup ? "groups" : "zones"
            }

            GridLayout {
                id: huntsLayout
                visible: dialog.page === "zones"
                Layout.fillWidth: true
                Layout.fillHeight: true
                columns: width >= 650 ? 2 : 1
                columnSpacing: 14
                rowSpacing: 9
                Panel {
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: Math.min(300, dialog.availableWidth * 0.30)
                    Layout.fillWidth: huntsLayout.columns === 1
                    Layout.fillHeight: huntsLayout.columns > 1
                    Layout.preferredHeight: huntsLayout.columns === 1 ? Math.min(230, dialog.height * 0.43) : -1
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 9
                        spacing: 7
                        RowLayout {
                            Layout.fillWidth: true
                            Heading {
                                Layout.fillWidth: true
                                text: "Spawn zones"
                                elide: Text.ElideRight
                            }
                            Caption {
                                text: dialog.number(dialog.filteredZones.length)
                            }
                        }
                        DmeTextField {
                            objectName: "spawnZoneSearch"
                            Layout.fillWidth: true
                            placeholderText: "Search zones"
                            text: dialog.zoneFilter
                            onTextChanged: dialog.zoneFilter = text
                            onAccepted: dialog.selectAdjacentZone(0)
                        }
                        DmeComboBox {
                            Layout.fillWidth: true
                            model: ["Name"].concat(dialog.sortableFields.map(field => field.label))
                            currentIndex: dialog.zoneSort
                            onActivated: index => dialog.zoneSort = index
                            ToolTip.visible: sortHover.hovered && !open
                            ToolTip.delay: 600
                            ToolTip.text: currentText
                            HoverHandler { id: sortHover }
                        }
                        ListView {
                            id: zoneList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 2
                            model: dialog.filteredZones
                            keyNavigationEnabled: false
                            Keys.onUpPressed: dialog.selectAdjacentZone(-1)
                            Keys.onDownPressed: dialog.selectAdjacentZone(1)
                            ScrollBar.vertical: ScrollBar {}
                            delegate: PlannerRow {
                                id: zoneRow
                                required property var modelData
                                width: ListView.view.width - 9
                                highlighted: dialog.planner.selectedZoneId === modelData.key && !dialog.areaSelected
                                onClicked: dialog.selectZone(modelData)
                                contentItem: ColumnLayout {
                                    spacing: 3
                                    Heading {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        wrapMode: Text.Wrap
                                        text: zoneRow.modelData.name
                                        font.pixelSize: 13
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        wrapMode: Text.Wrap
                                        visible: !!text
                                        text: dialog.zoneSubtitle(zoneRow.modelData)
                                    }
                                }
                            }
                            Caption {
                                anchors.centerIn: parent
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                visible: zoneList.count === 0
                                text: dialog.zoneFilter ? "No matching zones" : "No spawn zones in this map"
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: Colors.c("border")
                        }
                        DmeButton {
                            Layout.fillWidth: true
                            visible: dialog.hasPaint || dialog.areaSelected
                            checked: dialog.areaSelected
                            text: dialog.hasPaint ? "Painted area (" + dialog.number(dialog.mapView.spawnAnalysisFootprintCount) + " tiles)" : "Painted area"
                            onClicked: dialog.selectPaintedArea()
                        }
                        DmeButton {
                            objectName: "paintHuntArea"
                            Layout.fillWidth: true
                            variant: "primary"
                            enabled: Backend.otbmReader.loaded
                            text: dialog.hasPaint ? "Keep painting" : "Paint an area"
                            onClicked: dialog.startPainting()
                        }
                    }
                }
                ScrollView {
                    id: reportScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    Layout.minimumHeight: 0
                    objectName: "spawnReportScroll"
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    rightPadding: 10
                    ColumnLayout {
                        width: reportScroll.availableWidth
                        spacing: 10

                        Heading {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: 19
                            text: dialog.report.name || (dialog.areaSelected ? "Painted area" : "Choose a spawn")
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: dialog.hasReport || dialog.areaSelected || dialog.mapIncomplete
                            DmeButton {
                                visible: !dialog.areaSelected && dialog.report.x !== undefined
                                text: "Show on map"
                                onClicked: dialog.showOnMap()
                            }
                            DmeButton {
                                visible: !dialog.areaSelected && !!dialog.zoneEditor && !!dialog.report.sourceFile
                                text: "Edit zone"
                                onClicked: {
                                    dialog.zoneEditor.open();
                                    dialog.zoneEditor.selectZone({
                                        sourceFile: dialog.report.sourceFile,
                                        name: dialog.report.name
                                    });
                                }
                            }
                            DmeButton {
                                visible: dialog.areaSelected && dialog.hasPaint
                                text: "Clear area"
                                onClicked: dialog.mapView.clearSpawnAnalysisFootprint()
                            }
                            DmeButton {
                                objectName: "spawnUseBenchmark"
                                visible: dialog.hasReport && !!dialog.comparisonKey && !dialog.areaSelected
                                text: checked ? "Comparison reference" : "Compare others to this"
                                checked: dialog.planner.comparison?.benchmarkKey === dialog.comparisonKey
                                enabled: dialog.planner.canSavePlans && !checked
                                onClicked: dialog.openComparison(dialog.comparisonKey, true)
                            }
                            DmeButton {
                                objectName: "spawnCompareSelection"
                                visible: dialog.hasReport && !!dialog.comparisonKey
                                text: "Compare…"
                                enabled: dialog.areaSelected || dialog.planner.canSavePlans
                                onClicked: dialog.openComparison()
                            }
                            DmeButton {
                                objectName: "spawnGroupSelection"
                                visible: dialog.hasReport && !!dialog.comparisonKey && !dialog.areaSelected
                                text: "Add to group…"
                                enabled: dialog.planner.canSavePlans
                                onClicked: dialog.choosingGroup = !dialog.choosingGroup
                            }
                            DmeButton {
                                id: creatureFilterButton
                                objectName: "spawnCreatureFilter"
                                visible: dialog.creatureNames.length > 1 || dialog.creaturesFiltered
                                text: "Filter creatures"
                                checked: dialog.creaturesFiltered
                                activeFocusOnTab: true
                                Keys.onSpacePressed: creatureFilterPopup.open()
                                Keys.onReturnPressed: creatureFilterPopup.open()
                                onClicked: creatureFilterPopup.open()
                                Popup {
                                    id: creatureFilterPopup
                                    objectName: "spawnCreatureFilterPopup"
                                    parent: creatureFilterButton
                                    y: creatureFilterButton.height
                                    width: Math.min(320, dialog.availableWidth)
                                    padding: 8
                                    margins: 8
                                    focus: true
                                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                                    background: Panel {
                                        color: Qt.rgba(dialog.panelColor.r, dialog.panelColor.g, dialog.panelColor.b, 1)
                                    }
                                    contentItem: ColumnLayout {
                                        spacing: 6
                                        ScrollView {
                                            id: creatureFilterScroll
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: Math.min(creatureChoices.implicitHeight, 240,
                                                Math.max(60, dialog.availableHeight - 58))
                                            contentWidth: availableWidth
                                            clip: true
                                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                                            ColumnLayout {
                                                id: creatureChoices
                                                width: creatureFilterScroll.availableWidth
                                                spacing: 0
                                                Repeater {
                                                    model: dialog.creatureNames
                                                    delegate: CheckDelegate {
                                                        id: creatureChoice
                                                        required property string modelData
                                                        required property int index
                                                        objectName: "spawnCreatureFilterOption" + index
                                                        Layout.fillWidth: true
                                                        padding: 6
                                                        text: modelData
                                                        checked: !dialog.hiddenCreatures.includes(modelData)
                                                        onToggled: dialog.setCreatureVisible(modelData, checked)
                                                        contentItem: Caption {
                                                            rightPadding: creatureChoice.indicator.width + creatureChoice.spacing
                                                            text: creatureChoice.text
                                                            color: Colors.c("heading")
                                                            wrapMode: Text.Wrap
                                                        }
                                                        background: Rectangle {
                                                            color: creatureChoice.hovered || creatureChoice.activeFocus
                                                                   ? Colors.c("hover") : "transparent"
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                        RowLayout {
                                            Layout.fillWidth: true
                                            DmeButton {
                                                objectName: "spawnCreatureFilterReset"
                                                text: "Show all"
                                                enabled: dialog.creaturesFiltered
                                                onClicked: dialog.hiddenCreatures = []
                                            }
                                            Item { Layout.fillWidth: true }
                                            DmeButton {
                                                objectName: "spawnCreatureFilterDone"
                                                text: "Done"
                                                activeFocusOnTab: true
                                                Keys.onReturnPressed: creatureFilterPopup.close()
                                                Keys.onSpacePressed: creatureFilterPopup.close()
                                                onClicked: creatureFilterPopup.close()
                                            }
                                        }
                                    }
                                }
                            }
                            DmeButton {
                                visible: dialog.hasReport || dialog.mapIncomplete
                                text: dialog.showDetails ? "Hide details" : "Details"
                                checked: dialog.showDetails
                                onClicked: dialog.showDetails = !dialog.showDetails
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: dialog.choosingGroup
                            DmeComboBox {
                                id: reportGroupPicker
                                objectName: "spawnReportGroupPicker"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                model: dialog.availableGroups.length
                                    ? dialog.availableGroups.map(group => group.name) : ["No eligible groups"]
                                onModelChanged: currentIndex = 0
                                Component.onCompleted: currentIndex = 0
                            }
                            DmeButton {
                                objectName: "spawnReportAddGroup"
                                text: "Add"
                                enabled: dialog.availableGroups.length > 0
                                onClicked: dialog.addCurrentToGroup(dialog.availableGroups[reportGroupPicker.currentIndex])
                            }
                            DmeButton {
                                objectName: "spawnReportNewGroup"
                                text: "New group…"
                                onClicked: {
                                    groupsPage.createForZone(dialog.comparisonKey, dialog.report.name);
                                    dialog.choosingGroup = false;
                                    dialog.page = "groups";
                                }
                            }
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: !!dialog.groupFeedback
                            wrapMode: Text.Wrap
                            text: dialog.groupFeedback
                        }
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            visible: dialog.areaSelected && dialog.hasPaint
                            text: dialog.number(dialog.mapView.spawnAnalysisFootprintCount) + " tiles  \u00b7  " + dialog.mapView.spawnAnalysisFootprintFloorCount + " floors"
                        }
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            visible: !dialog.hasReport || (dialog.areaSelected && !dialog.hasPaint)
                            text: dialog.areaSelected ? "Paint the tiles you want to check. You can paint on more than one floor."
                                  : "Pick a spawn zone from the list or paint your own area."
                        }
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            visible: dialog.mapIncomplete
                            text: "Some zones could not be read."
                        }
                        Caption {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            visible: dialog.creaturesFiltered
                            text: "Summary and totals include all creatures in this area."
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 9
                            visible: dialog.showDetails || (dialog.hasReport && (!dialog.areaSelected || dialog.hasPaint))
                            Panel {
                                Layout.fillWidth: true
                                implicitHeight: stats.implicitHeight + 16
                                visible: dialog.reportSummaryRows().length > 0 || (dialog.monsters.length > 0
                                         && (!!dialog.report.identity || !!dialog.report.summaryNotice))
                                ColumnLayout {
                                    id: stats
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 5
                                    Heading {
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: dialog.report.identity || ""
                                        visible: !!text
                                    }
                                    Caption {
                                        objectName: "spawnCategoryDescription"
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        text: dialog.report.identityDescription || ""
                                        visible: !!text
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        wrapMode: Text.Wrap
                                        visible: !!dialog.report.summaryNotice || !!dialog.report.uncertain
                                        text: dialog.report.summaryNotice || dialog.report.uncertainty || "Some spawn details are missing."
                                    }
                                    MetricGrid {
                                        valueSize: 18
                                        rows: dialog.reportSummaryRows()
                                    }
                                }
                            }
                            Panel {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                implicitHeight: detailLayout.implicitHeight + 20
                                visible: dialog.showDetails
                                ColumnLayout {
                                    id: detailLayout
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 10
                                    MetricGrid {
                                        rows: dialog.showDetails ? dialog.reportMetrics() : []
                                        visible: rows.length > 0
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        spacing: 3
                                        visible: (dialog.report.floors || []).length > 0
                                        Heading { text: "Spawns by floor" }
                                        Caption {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            wrapMode: Text.Wrap
                                            text: (dialog.report.floors || []).map(floor => "Floor " + floor.z + "  ·  " + floor.count).join("\n")
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        spacing: 3
                                        visible: (dialog.report.contributingZones || []).length > 0
                                        Heading { text: "Zones in this area" }
                                        Caption {
                                            objectName: "spawnContributingZones"
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            wrapMode: Text.Wrap
                                            text: (dialog.report.contributingZones || []).join("\n")
                                        }
                                    }
                                    Repeater {
                                        model: dialog.showDetails ? dialog.reportNotes() : []
                                        delegate: Caption {
                                            required property string modelData
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            wrapMode: Text.Wrap
                                            text: modelData
                                        }
                                    }
                                }
                            }
                            Heading {
                                visible: dialog.hasReport
                                text: dialog.creaturesFiltered
                                    ? "Creatures (" + dialog.visibleMonsters.length + " of " + dialog.monsters.length + ")"
                                    : "Creatures (" + dialog.monsters.length + ")"
                            }
                            Caption {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                visible: dialog.hasReport && !dialog.visibleMonsters.length
                                text: dialog.creaturesFiltered ? "All creatures are hidden." : "No spawns found here."
                            }
                            Repeater {
                                model: dialog.visibleMonsters
                                delegate: Panel {
                                    id: monster
                                    required property var modelData
                                    readonly property bool expanded: dialog.expandedMonster === modelData.name
                                    Layout.fillWidth: true
                                    implicitHeight: monsterLayout.implicitHeight + 2
                                    ColumnLayout {
                                        id: monsterLayout
                                        anchors.top: parent.top
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.margins: 1
                                        spacing: 0
                                        PlannerRow {
                                            Layout.fillWidth: true
                                            objectName: "spawnMonsterRow"
                                            enabled: dialog.entryHasDetails(monster.modelData)
                                            highlighted: monster.expanded
                                            onClicked: dialog.expandedMonster = monster.expanded ? "" : monster.modelData.name
                                            contentItem: ColumnLayout {
                                                spacing: 6
                                                RowLayout {
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    Heading {
                                                        objectName: "spawnMonsterName"
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        wrapMode: Text.Wrap
                                                        text: monster.modelData.name
                                                        font.pixelSize: 14
                                                    }
                                                    Caption {
                                                        Layout.alignment: Qt.AlignTop
                                                        text: monster.modelData.uncertain && !monster.modelData.expectedCount
                                                              ? "May spawn here"
                                                              : Number.isInteger(monster.modelData.expectedCount)
                                                                ? "\u00d7 " + dialog.number(monster.modelData.expectedCount)
                                                                : "Expected count: " + dialog.number(monster.modelData.expectedCount, 2)
                                                    }
                                                }
                                                Caption {
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    visible: dialog.hasCatalogue && monster.modelData.known === false
                                                    wrapMode: Text.Wrap
                                                    text: "No stats for this creature in the server data."
                                                }
                                                MetricGrid {
                                                    rows: dialog.creatureMetrics(monster.modelData, false)
                                                    visible: rows.length > 0
                                                    valueSize: 12
                                                }
                                                Caption {
                                                    visible: dialog.entryHasDetails(monster.modelData)
                                                    text: monster.expanded ? "Hide details" : "View details"
                                                    color: Colors.c("accent")
                                                }
                                            }
                                        }
                                        Loader {
                                            Layout.fillWidth: true
                                            active: monster.expanded
                                            visible: active
                                            sourceComponent: ColumnLayout {
                                                spacing: 9
                                                MetricGrid {
                                                    Layout.leftMargin: 8
                                                    Layout.rightMargin: 8
                                                    rows: dialog.creatureMetrics(monster.modelData, true)
                                                    visible: rows.length > 0
                                                }
                                                Repeater {
                                                    model: dialog.fields.filter(field => field.type === "table" && dialog.rowDetail(monster.modelData, field).length)
                                                    delegate: ColumnLayout {
                                                        id: tableSection
                                                        required property var modelData
                                                        readonly property var columns: dialog.tableColumns(modelData)
                                                        readonly property bool stacked: width < columns.length * 105
                                                        Layout.fillWidth: true
                                                        Layout.minimumWidth: 0
                                                        Layout.leftMargin: 8
                                                        Layout.rightMargin: 8
                                                        spacing: 5
                                                        Heading {
                                                            Layout.fillWidth: true
                                                            Layout.minimumWidth: 0
                                                            wrapMode: Text.Wrap
                                                            text: tableSection.modelData.detailLabel || tableSection.modelData.label
                                                            font.pixelSize: 13
                                                        }
                                                        CatalogueTableLine {
                                                            visible: !tableSection.stacked
                                                            tableColumns: tableSection.columns
                                                        }
                                                        Repeater {
                                                            model: dialog.tableRows(dialog.rowDetail(monster.modelData, tableSection.modelData))
                                                            delegate: ColumnLayout {
                                                                id: tableRow
                                                                required property var modelData
                                                                Layout.fillWidth: true
                                                                Layout.minimumWidth: 0
                                                                spacing: 5
                                                                Rectangle {
                                                                    Layout.fillWidth: true
                                                                    implicitHeight: 1
                                                                    color: Colors.c("border")
                                                                }
                                                                CatalogueTableLine {
                                                                    objectName: "spawnTableRow"
                                                                    tableColumns: tableSection.columns
                                                                    values: tableRow.modelData.row
                                                                    depth: tableRow.modelData.depth
                                                                    stacked: tableSection.stacked
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                                Item { implicitHeight: 4 }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
            ColumnLayout {
                visible: dialog.page === "coverage"
                Layout.fillWidth: true
                Layout.fillHeight: true
                GridLayout {
                    Layout.fillWidth: true
                    columns: width >= 540 ? 2 : 1
                    DmeComboBox {
                        Layout.fillWidth: true
                        model: dialog.coverageFields.map(field => field.coverage.label || field.label)
                            .concat(dialog.unplacedLabel ? [dialog.unplacedLabel] : [])
                        currentIndex: dialog.coverageCategory
                        onActivated: index => dialog.coverageCategory = index
                        ToolTip.visible: coverageHover.hovered && !open
                        ToolTip.delay: 600
                        ToolTip.text: currentText
                        HoverHandler { id: coverageHover }
                    }
                    DmeTextField {
                        Layout.fillWidth: true
                        placeholderText: "Search this category"
                        text: dialog.coverageQuery
                        onTextChanged: dialog.coverageQuery = text
                    }
                }
                ListView {
                    id: coverageList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 5
                    model: dialog.visibleGaps
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Panel {
                        id: gap
                        required property var modelData
                        width: ListView.view.width - 9
                        implicitHeight: gapLayout.implicitHeight + 12
                        ColumnLayout {
                            id: gapLayout
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 8
                            Heading {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                wrapMode: Text.Wrap
                                text: gap.modelData.name
                            }
                            MetricGrid {
                                visible: gap.modelData.kind === "unusedEntry" && rows.length > 0
                                rows: gap.modelData.kind === "unusedEntry" ? dialog.creatureMetrics(gap.modelData, false) : []
                                valueSize: 12
                            }
                            Caption {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                visible: gap.modelData.kind !== "unusedEntry"
                                wrapMode: Text.Wrap
                                text: dialog.number(gap.modelData.zoneCount)
                                      + (gap.modelData.zoneCount === 1 ? " zone uses this group\n" : " zones use this group\n")
                                      + dialog.number(gap.modelData.availableMonsterCount)
                                      + (gap.modelData.availableMonsterCount === 1 ? " creature matches" : " creatures match")
                            }
                        }
                    }
                    Caption {
                        anchors.centerIn: parent
                        text: dialog.coverageQuery ? "No matches for this search" : "Nothing to show for this group"
                        visible: dialog.hasCatalogue && coverageList.count === 0
                    }
                }
            }
        }

        ColumnLayout {
            id: compactControls
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            visible: dialog.compactMode
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                visible: dialog.compactInspection
                Caption {
                    text: "Color by"
                }
                DmeComboBox {
                    objectName: "spawnOverlayCompactField"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: overlayPage.fields.map(field => field.label)
                    currentIndex: overlayPage.fields.findIndex(field => field.id === overlayPage.colourFieldId)
                    onActivated: index => overlayPage.chooseColour(index + 1)
                }
                DmeButton {
                    text: "Done"
                    onClicked: dialog.mapView.stopSpawnPlannerInspection()
                }
            }
            Caption {
                Layout.fillWidth: true
                visible: dialog.compactInspection
                wrapMode: Text.Wrap
                text: "Floor " + dialog.mapView.floor + (dialog.hasInspectedZone ? "" : " · Click a coloured zone")
            }
            ScrollView {
                id: compactLegend
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(108, overlayLegend.implicitHeight)
                visible: dialog.compactInspection && overlayLegend.entries.length > 0
                contentWidth: availableWidth
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                SpawnPlannerOverlayLegend {
                    id: overlayLegend
                    width: compactLegend.availableWidth
                    entries: dialog.planner.overlayLegend || []
                }
            }
            ColumnLayout {
                visible: dialog.compactInspection && dialog.hasInspectedZone
                Layout.fillWidth: true
                Heading {
                    objectName: "spawnOverlayInspectedName"
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: dialog.report.name || ""
                }
                Caption {
                    Layout.fillWidth: true
                    visible: !!text
                    elide: Text.ElideRight
                    text: dialog.report.identity || ""
                }
                MetricGrid {
                    rows: dialog.reportSummaryRows().slice(0, 4)
                    visible: rows.length > 0
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    DmeButton {
                        objectName: "spawnOverlayOpenReport"
                        text: "Full report"
                        onClicked: {
                            dialog.mapView.stopSpawnPlannerInspection();
                            dialog.page = "zones";
                            Qt.callLater(dialog.revealSelectedRow);
                        }
                    }
                    DmeButton {
                        text: "Compare…"
                        enabled: dialog.planner.canSavePlans
                        onClicked: {
                            dialog.mapView.stopSpawnPlannerInspection();
                            dialog.openComparison();
                        }
                    }
                }
            }
            RowLayout {
                visible: dialog.compactPainting
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: dialog.number(dialog.mapView.spawnAnalysisFootprintCount) + " tiles  \u00b7  " + dialog.mapView.spawnAnalysisFootprintFloorCount + " floors"
                }
                DmeButton {
                    objectName: "finishPaintedHunt"
                    text: "See area report"
                    variant: "primary"
                    onClicked: dialog.finishPainting()
                }
            }
            RowLayout {
                visible: dialog.compactPainting
                Layout.fillWidth: true
                DmeButton {
                    text: "Up"
                    enabled: dialog.mapView.floor > 0
                    onClicked: dialog.mapView.floor--
                }
                Caption {
                    text: "Floor " + dialog.mapView.floor
                }
                DmeButton {
                    text: "Down"
                    enabled: dialog.mapView.floor < 15
                    onClicked: dialog.mapView.floor++
                }
                DmeButton {
                    objectName: "erasePaintedHunt"
                    text: "Erase"
                    checked: dialog.mapView.spawnAnalysisEraseMode
                    onClicked: dialog.mapView.spawnAnalysisEraseMode = !dialog.mapView.spawnAnalysisEraseMode
                }
                Item {
                    Layout.fillWidth: true
                }
            }
            Caption {
                Layout.fillWidth: true
                visible: dialog.compactPainting
                wrapMode: Text.WordWrap
                text: dialog.mapView.spawnAnalysisEraseMode ? "Drag to erase." : "Drag to paint. Drag with the right mouse button to erase."
            }
            RowLayout {
                visible: dialog.mapPeek
                Layout.fillWidth: true
                Heading {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: dialog.report.name || "Spawn location"
                }
                DmeButton {
                    text: "Back to report"
                    variant: "primary"
                    onClicked: dialog.mapPeek = false
                }
                DmeButton {
                    text: "Close"
                    onClicked: dialog.close()
                }
            }
        }
    }
}
