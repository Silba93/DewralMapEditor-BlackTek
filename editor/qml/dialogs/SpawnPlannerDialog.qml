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
    property bool mapPeek: false
    readonly property bool compactMode: compactPainting || mapPeek
    readonly property bool hasCatalogue: planner.hasCatalogue
    readonly property bool areaSelected: planner.paintedAreaSelected
    readonly property bool hasPaint: mapView.spawnAnalysisFootprintCount > 0
    readonly property var report: planner.scope || ({})
    readonly property bool hasReport: !!report.name
    readonly property var monsters: report.monsters || []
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
    property point reportPosition: Qt.point(0, 0)
    readonly property var visibleGaps: {
        const category = coverageCategory < coverageFields.length ? coverageFields[coverageCategory].id : "unusedEntry";
        const query = coverageQuery.trim().toLocaleLowerCase();
        return (planner.gaps || []).filter(row => row.kind === category && (!query || matches(query, row.name, JSON.stringify(row.values || {}), row.value)));
    }

    // The lazy loader has no geometry. Use the editor overlay as the popup's visual parent.
    parent: Overlay.overlay
    title: compactPainting ? "Paint hunt area" : mapPeek ? "Hunt location" : "Spawn Planner"
    width: Math.min(compactMode ? 380 : 900, parent ? Math.max(0, parent.width - 24) : 900)
    height: compactMode ? compactControls.implicitHeight + topPadding + bottomPadding + header.implicitHeight
                        : Math.min(600, parent ? Math.max(0, parent.height - 24) : 600)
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
    function summaryValue(field) {
        return fieldDisplay(report, field);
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
        return [summary, row.identity || ""].filter(Boolean).join("  \u00b7  ");
    }
    function selectZone(row) {
        page = "zones";
        if (planner.selectedZoneId !== row.key)
            expandedMonster = "";
        planner.selectZone(row.key);
        mapView.setBlackTekZonePreview(row.sourceFile || "", row.sourceFile ? row.name : "");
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
    function reportDetails() {
        const lines = [];
        if (report.walkableTileCount !== undefined && fields.some(field => field.derived))
            lines.push("Walkable tiles: " + number(report.walkableTileCount));
        const hourly = report.hourly || {};
        for (const field of fields) {
            if (field.details && (field.summary || field.derived) && fieldValue(report, field) !== undefined)
                lines.push(field.label + ": " + fieldDisplay(report, field));
            if (Object.prototype.hasOwnProperty.call(hourly, field.id)) {
                const label = field.hourlyLabel || field.label + " per hour";
                lines.push(label + ": " + fieldFormat(hourly[field.id], field));
            }
        }
        if ((report.floors || []).length)
            lines.push(report.floors.map(floor => "Floor " + floor.z + " (" + floor.count + ")").join("  \u00b7  "));
        if ((report.contributingZones || []).length)
            lines.push("Zones: " + report.contributingZones.join(", "));
        if (report.uncertain && report.uncertainty)
            lines.push(report.uncertainty);
        return lines.concat(report.metricNotes || [], report.diagnostics || [], planner.mapDiagnostics || []).join("\n");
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
        mapView.setBlackTekZonePreview("", "");
        planner.close();
        mapPeek = false;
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
    Shortcut {
        sequence: "Escape"
        enabled: dialog.visible && dialog.compactMode
        onActivated: {
            if (dialog.compactPainting)
                dialog.finishPainting();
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
            RowLayout {
                Layout.fillWidth: true
                DmeButton {
                    text: "Hunts"
                    checked: dialog.page === "zones"
                    onClicked: dialog.page = "zones"
                }
                DmeButton {
                    text: "Coverage"
                    visible: dialog.hasCoverage
                    checked: dialog.page === "coverage"
                    onClicked: dialog.page = "coverage"
                }
                Caption {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    text: dialog.planner.catalogueLoading ? "Loading..." : dialog.hasCatalogue ? dialog.number(dialog.planner.catalogueSize) + " entries" : ""
                }
                DmeButton {
                    visible: dialog.hasCatalogue
                    text: "Catalogue"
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
                    text: "Load export..."
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: cataloguePicker.open()
                }
                DmeButton {
                    text: "Close"
                    onClicked: dialog.close()
                }
            }
            RowLayout {
                visible: dialog.showCatalogue
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    elide: Text.ElideMiddle
                    text: dialog.planner.cataloguePath
                }
                DmeButton {
                    text: "Change file..."
                    onClicked: cataloguePicker.open()
                }
                DmeButton {
                    text: "Server folder..."
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: serverFolderPicker.open()
                }
                DmeButton {
                    text: "Reload"
                    enabled: !dialog.planner.catalogueLoading
                    onClicked: dialog.planner.reloadCatalogue()
                }
            }
            Caption {
                Layout.fillWidth: true
                visible: !!text
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                text: dialog.planner.errorString || (!dialog.hasCatalogue && !dialog.planner.catalogueLoading ? "Choose a server folder or load its JSON export." : "")
            }

            RowLayout {
                visible: dialog.page === "zones"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12
                Panel {
                    Layout.preferredWidth: Math.min(230, dialog.availableWidth * 0.34)
                    Layout.fillHeight: true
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
                                        elide: Text.ElideRight
                                        text: zoneRow.modelData.name
                                        font.pixelSize: 13
                                    }
                                    Caption {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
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
                            text: dialog.hasPaint ? "Continue painting" : "Paint a hunt area"
                            onClicked: dialog.startPainting()
                        }
                    }
                }
                ScrollView {
                    id: reportScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ColumnLayout {
                        width: reportScroll.availableWidth
                        spacing: 10

                        Heading {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font.pixelSize: 19
                            text: dialog.report.name || (dialog.areaSelected ? "Painted area" : "Inspect a hunt")
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: dialog.hasReport || dialog.areaSelected || dialog.mapIncomplete
                            DmeButton {
                                visible: !dialog.areaSelected && dialog.report.x !== undefined
                                text: "Locate"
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
                                visible: dialog.hasReport || dialog.mapIncomplete
                                text: dialog.showDetails ? "Hide details" : "Details"
                                checked: dialog.showDetails
                                onClicked: dialog.showDetails = !dialog.showDetails
                            }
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
                            text: dialog.areaSelected ? "Paint the tiles you want to include across any floors." : "Choose a spawn zone or paint an area on the map."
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
                            visible: dialog.showDetails && !dialog.hasReport
                            text: visible ? dialog.reportDetails() : ""
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 9
                            visible: dialog.hasReport && (!dialog.areaSelected || dialog.hasPaint)
                            Panel {
                                Layout.fillWidth: true
                                implicitHeight: stats.implicitHeight + 16
                                visible: dialog.monsters.length > 0 && (dialog.summaryFields().length > 0
                                         || !!dialog.report.identity || !!dialog.report.summaryNotice)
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
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        visible: !!dialog.report.summaryNotice || !!dialog.report.uncertain
                                        text: dialog.report.summaryNotice || dialog.report.uncertainty || "Some entries are uncertain"
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: reportScroll.availableWidth >= 360 ? 3 : 2
                                        columnSpacing: 10
                                        rowSpacing: 8
                                        uniformCellWidths: true
                                        Repeater {
                                            model: dialog.summaryFields()
                                            delegate: ColumnLayout {
                                                id: metric
                                                required property var modelData
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                Layout.preferredWidth: 1
                                                Layout.maximumWidth: Infinity
                                                spacing: 1
                                                ToolTip.visible: !!metric.modelData.description && metricHover.hovered
                                                ToolTip.text: metric.modelData.description || ""
                                                ToolTip.delay: 600
                                                HoverHandler { id: metricHover }
                                                Heading {
                                                    Layout.fillWidth: true
                                                    elide: Text.ElideRight
                                                    text: dialog.summaryValue(metric.modelData)
                                                    font.pixelSize: 18
                                                }
                                                Caption {
                                                    Layout.fillWidth: true
                                                    wrapMode: Text.WordWrap
                                                    text: metric.modelData.label
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                            Caption {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                visible: dialog.showDetails
                                text: visible ? dialog.reportDetails() : ""
                            }
                            Heading {
                                    text: "Entries (" + dialog.monsters.length + ")"
                            }
                            Caption {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                visible: !dialog.monsters.length
                                text: "No entries in this selection."
                            }
                            Repeater {
                                model: dialog.monsters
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
                                            contentItem: RowLayout {
                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 3
                                                    Heading {
                                                        Layout.fillWidth: true
                                                        elide: Text.ElideRight
                                                        text: monster.modelData.name
                                                        font.pixelSize: 13
                                                    }
                                                    Caption {
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.WordWrap
                                                        text: {
                                                            const parts = [];
                                                            for (const field of dialog.fields) {
                                                                if (field.type === "table" || field.details) continue;
                                                                const value = dialog.fieldDisplay(monster.modelData, field);
                                                                if (value !== "\u2014") parts.push((field.detailLabel || field.label) + ": " + value);
                                                            }
                                                            if (dialog.hasCatalogue && monster.modelData.known === false) parts.unshift("Not found in export");
                                                            return parts.join("  \u00b7  ");
                                                        }
                                                    }
                                                }
                                                Caption {
                                                    text: monster.modelData.uncertain && !monster.modelData.expectedCount ? "Possible" : "\u00d7 " + dialog.number(monster.modelData.expectedCount, Number.isInteger(monster.modelData.expectedCount) ? 0 : 2)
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
                                                spacing: 5
                                                Repeater {
                                                    model: dialog.fields.filter(field => field.details && field.type !== "table"
                                                        && dialog.fieldValue(monster.modelData, field) !== undefined)
                                                    delegate: Caption {
                                                        required property var modelData
                                                        Layout.fillWidth: true
                                                        Layout.leftMargin: 8
                                                        wrapMode: Text.WordWrap
                                                        text: (modelData.detailLabel || modelData.label) + ": "
                                                            + dialog.fieldDisplay(monster.modelData, modelData)
                                                    }
                                                }
                                                Repeater {
                                                    model: dialog.fields.filter(field => field.type === "table" && dialog.rowDetail(monster.modelData, field).length)
                                                    delegate: ColumnLayout {
                                                        id: tableSection
                                                        required property var modelData
                                                        Layout.fillWidth: true
                                                        spacing: 2
                                                        Heading {
                                                            Layout.fillWidth: true
                                                            Layout.leftMargin: 8
                                                            text: tableSection.modelData.detailLabel || tableSection.modelData.label
                                                            font.pixelSize: 12
                                                        }
                                                        RowLayout {
                                                            Layout.fillWidth: true
                                                            Layout.leftMargin: 8
                                                            Layout.rightMargin: 8
                                                            Repeater {
                                                                model: dialog.tableColumns(tableSection.modelData)
                                                                delegate: Caption {
                                                                    required property var modelData
                                                                    Layout.fillWidth: true
                                                                    required property int index
                                                                    Layout.preferredWidth: index === 0 ? 2 : 1
                                                                    text: modelData.label
                                                                }
                                                            }
                                                        }
                                                        Repeater {
                                                            model: dialog.tableRows(dialog.rowDetail(monster.modelData, tableSection.modelData))
                                                            delegate: RowLayout {
                                                                id: tableRow
                                                                required property var modelData
                                                                Layout.fillWidth: true
                                                                Layout.leftMargin: 8
                                                                Layout.rightMargin: 8
                                                                Repeater {
                                                                    model: dialog.tableColumns(tableSection.modelData)
                                                                    delegate: Caption {
                                                                        required property var modelData
                                                                        Layout.fillWidth: true
                                                                        required property int index
                                                                        Layout.preferredWidth: index === 0 ? 2 : 1
                                                                        leftPadding: index === 0 ? Math.min(tableRow.modelData.depth, 4) * 10 : 0
                                                                        elide: Text.ElideRight
                                                                        text: dialog.fieldFormat(tableRow.modelData.row[modelData.id], null)
                                                                    }
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                                Item {
                                                    implicitHeight: 7
                                                }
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
                RowLayout {
                    Layout.fillWidth: true
                    DmeComboBox {
                        model: dialog.coverageFields.map(field => field.coverage.label || field.label)
                            .concat(dialog.unplacedLabel ? [dialog.unplacedLabel] : [])
                        currentIndex: dialog.coverageCategory
                        onActivated: index => dialog.coverageCategory = index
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
                        RowLayout {
                            id: gapLayout
                            anchors.fill: parent
                            anchors.margins: 6
                            spacing: 8
                            Heading {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                text: gap.modelData.name
                            }
                            Caption {
                                Layout.maximumWidth: gap.width * 0.54
                                elide: Text.ElideRight
                                text: gap.modelData.kind === "unusedEntry"
                                      ? dialog.fields.filter(field => !field.details && field.type !== "table")
                                        .map(field => field.label + ": " + dialog.fieldDisplay(gap.modelData, field)).filter(value => !value.endsWith("\u2014")).join("  \u00b7  ")
                                      : gap.modelData.zoneCount + " zones  \u00b7  " + gap.modelData.availableMonsterCount + " entries"
                            }
                        }
                    }
                    Caption {
                        anchors.centerIn: parent
                        text: dialog.coverageQuery ? "No matching results" : "No results in this category"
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
                visible: dialog.compactPainting
                Layout.fillWidth: true
                Caption {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: dialog.number(dialog.mapView.spawnAnalysisFootprintCount) + " tiles  \u00b7  " + dialog.mapView.spawnAnalysisFootprintFloorCount + " floors"
                }
                DmeButton {
                    objectName: "finishPaintedHunt"
                    text: "Review area"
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
                text: dialog.mapView.spawnAnalysisEraseMode ? "Drag to erase" : "Drag to paint  \u00b7  Right-drag to erase"
            }
            RowLayout {
                visible: dialog.mapPeek
                Layout.fillWidth: true
                Heading {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: dialog.report.name || "Hunt location"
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
