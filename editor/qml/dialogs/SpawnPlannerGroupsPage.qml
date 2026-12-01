pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes/fluent/Colors.js" as Colors

ScrollView {
    id: root
    required property var planner
    signal openZoneRequested(var zone)
    signal compareRequested(string key)
    signal compareAgainstRequested(string key)

    property string zoneQuery: ""
    property var selectedZoneKeys: []
    property string newName: ""
    property string newPurpose: ""
    property string editName: ""
    property string editPurpose: ""
    property bool creating: false
    property string initialZoneKey: ""
    property string initialZoneName: ""
    property bool showCreatures: false
    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    readonly property var groups: planner.groups || []
    readonly property var zones: planner.zones || []
    readonly property string activeGroupId: planner.selectedGroupId || ""
    readonly property var selectedGroup: {
        const rows = groups;
        return rows.find(row => row.id === activeGroupId) || null;
    }
    readonly property var groupReport: planner.groupReport || ({})
    readonly property var filteredZones: {
        const query = zoneQuery.trim().toLocaleLowerCase();
        const memberKeys = new Set((selectedGroup?.members || []).map(member => member.key));
        return zones.filter(row => !memberKeys.has(row.key) && (!query || [row.name, row.identity, row.sourceFile, (row.creatureNames || []).join(" "), JSON.stringify(row.fields || {})].join(" ").toLocaleLowerCase().includes(query)));
    }

    component SmallLabel: Label {
        textFormat: Text.PlainText
        color: Colors.c("muted")
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
    component ActionButton: Button {
        id: action
        implicitHeight: 30
        padding: 8
        palette.buttonText: Colors.c("heading")
        background: Rectangle {
            color: action.hovered || action.activeFocus ? Colors.c("hover") : Colors.c("surface")
            border.color: Colors.c("border")
            radius: Colors.isTibia() ? 0 : 4
        }
    }
    component TextEntry: TextField {
        implicitHeight: 32
        selectByMouse: true
    }

    function syncEditor() {
        editName = selectedGroup ? selectedGroup.name : "";
        editPurpose = selectedGroup ? selectedGroup.purpose : "";
    }
    function createGroup() {
        const name = newName.trim();
        if (!name)
            return;
        const id = planner.createGroup(name, newPurpose.trim());
        if (!id)
            return;
        if (initialZoneKey)
            planner.addGroupZones(id, [initialZoneKey]);
        finishCreating();
    }
    function createForZone(key, name) {
        initialZoneKey = key;
        initialZoneName = name;
        creating = true;
        Qt.callLater(() => newGroupName.forceActiveFocus());
    }
    function finishCreating() {
        newName = "";
        newPurpose = "";
        initialZoneKey = "";
        initialZoneName = "";
        creating = false;
    }
    function addSelectedZone() {
        if (!selectedGroup || !selectedZoneKeys.length)
            return;
        if (planner.addGroupZones(selectedGroup.id, selectedZoneKeys))
            selectedZoneKeys = [];
    }
    function toggleZone(key, checked) {
        selectedZoneKeys = checked ? selectedZoneKeys.concat([key]) : selectedZoneKeys.filter(candidate => candidate !== key);
    }
    function saveGroup() {
        if (selectedGroup && editName.trim())
            planner.renameGroup(selectedGroup.id, editName.trim(), editPurpose.trim());
    }
    function reportValue(value, field) {
        if (value === undefined || value === null || value === "")
            return "—";
        if (Array.isArray(value))
            return value.join(", ");
        if (field.type === "number" && Number.isFinite(Number(value)))
            return Number(value).toLocaleString(Qt.locale(), "f", field.decimals === undefined ? 0 : Number(field.decimals)) + (field.unit ? " " + field.unit : "");
        return String(value);
    }
    function summaryRows() {
        const rows = [];
        const values = groupReport.fields || {};
        const hourly = groupReport.hourly || {};
        if (groupReport.respawnsPerHour !== undefined && groupReport.respawnsPerHour !== null)
            rows.push({id: "respawnsPerHour", label: "Max kills per hour",
                value: reportValue(groupReport.respawnsPerHour, {type: "number", decimals: 1}),
                description: "Assumes every enabled spawn attempt succeeds and each creature is killed immediately."});
        if (groupReport.monsterCount !== undefined)
            rows.push({
                label: "Spawn entries",
                value: groupReport.monsterCount
            });
        if (groupReport.walkableTileCount !== undefined)
            rows.push({
                label: "Walkable tiles",
                value: groupReport.walkableTileCount
            });
        for (const field of planner.fields || []) {
            if ((field.summary || field.derived) && values[field.id] !== undefined)
                rows.push({
                    label: field.label,
                    value: reportValue(values[field.id], field)
                });
            if (hourly[field.id] !== undefined)
                rows.push({
                    label: field.hourlyLabel || field.label + " per hour",
                    value: reportValue(hourly[field.id], field)
                });
        }
        return rows;
    }

    ColumnLayout {
        width: root.availableWidth
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ComboBox {
                id: groupPicker
                objectName: "spawnPlannerGroupPicker"
                Layout.fillWidth: true
                textRole: "name"
                valueRole: "id"
                model: root.groups
                currentIndex: Math.max(0, root.groups.findIndex(row => row.id === root.planner.selectedGroupId))
                onActivated: index => {
                    root.planner.selectGroup(root.groups[index].id);
                    root.syncEditor();
                }
            }
            ActionButton {
                objectName: "spawnPlannerCreateGroupToggle"
                text: root.creating ? "Cancel" : "New group"
                enabled: root.planner.canSavePlans
                onClicked: {
                    if (root.creating)
                        root.finishCreating();
                    else
                        root.creating = true;
                }
            }
            ActionButton {
                text: "Delete group"
                enabled: root.planner.canSavePlans && !!root.selectedGroup
                onClicked: {
                    root.planner.removeGroup(root.selectedGroup.id);
                    root.editName = "";
                    root.editPurpose = "";
                }
            }
        }

        Rectangle {
            visible: root.creating
            Layout.fillWidth: true
            implicitHeight: createLayout.implicitHeight + 18
            color: Colors.c("surface")
            border.color: Colors.c("border")
            radius: Colors.isTibia() ? 0 : 5
            ColumnLayout {
                id: createLayout
                anchors.fill: parent
                anchors.margins: 9
                spacing: 7
                SmallLabel {
                    Layout.fillWidth: true
                    visible: !!root.initialZoneKey
                    text: "Includes " + root.initialZoneName
                }
                TextEntry {
                    id: newGroupName
                    objectName: "spawnPlannerNewGroupName"
                    Layout.fillWidth: true
                    placeholderText: "Group name"
                    text: root.newName
                    onTextEdited: root.newName = text
                    onAccepted: root.createGroup()
                }
                TextEntry {
                    placeholderText: "Purpose (optional)"
                    text: root.newPurpose
                    onTextEdited: root.newPurpose = text
                    onAccepted: root.createGroup()
                }
                ActionButton {
                    objectName: "spawnPlannerCreateGroup"
                    text: "Create group"
                    enabled: !!root.newName.trim()
                    onClicked: root.createGroup()
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: !root.selectedGroup
            text: !root.planner.canSavePlans ? "Save the map before creating a planning group." : root.groups.length ? "Choose a group to review its zones." : "Create a group to collect related spawn zones."
            color: Colors.c("muted")
            wrapMode: Text.Wrap
        }

        RowLayout {
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            spacing: 8
            TextEntry {
                Layout.fillWidth: true
                placeholderText: "Group name"
                text: root.editName
                onTextEdited: root.editName = text
            }
            ActionButton {
                text: "Save group"
                enabled: !!root.editName.trim() && (root.editName !== root.selectedGroup?.name || root.editPurpose !== root.selectedGroup?.purpose)
                onClicked: root.saveGroup()
            }
        }
        TextEntry {
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            placeholderText: "Purpose (optional)"
            text: root.editPurpose
            onTextEdited: root.editPurpose = text
            onAccepted: root.saveGroup()
        }

        Rectangle {
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            implicitHeight: overviewColumn.implicitHeight + 14
            color: Colors.c("surface")
            border.color: Colors.c("border")
            radius: Colors.isTibia() ? 0 : 5
            ColumnLayout {
                id: overviewColumn
                anchors.fill: parent
                anchors.margins: 7
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    SmallLabel {
                        text: "Group report"
                        Layout.fillWidth: true
                    }
                    ActionButton {
                        objectName: "spawnPlannerUseGroupReference"
                        readonly property bool isReference: !!root.selectedGroup
                            && root.planner.comparison?.benchmarkKey === "group:" + root.selectedGroup.id
                        text: isReference ? "Comparison reference" : "Compare others to this"
                        enabled: !!root.selectedGroup && root.planner.canSavePlans && !isReference
                        onClicked: root.compareAgainstRequested("group:" + root.selectedGroup.id)
                    }
                    ActionButton {
                        objectName: "spawnPlannerCompareGroup"
                        text: "Compare…"
                        enabled: !!root.selectedGroup && root.planner.canSavePlans
                        onClicked: root.compareRequested("group:" + root.selectedGroup.id)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.groupReport.name || "Select a group to build its summary"
                    color: Colors.c("heading")
                    font.bold: true
                    wrapMode: Text.Wrap
                }
                SmallLabel {
                    Layout.fillWidth: true
                    visible: !!text
                    text: [root.groupReport.identity, root.groupReport.identityDescription].filter(Boolean).join("\n")
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: width < 450 ? 2 : 3
                    uniformCellWidths: true
                    columnSpacing: 10
                    rowSpacing: 3
                    Repeater {
                        model: root.summaryRows()
                        delegate: ColumnLayout {
                            id: metricSummary
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 1
                            ToolTip.visible: !!modelData.description && groupMetricHover.hovered
                            ToolTip.text: modelData.description || ""
                            ToolTip.delay: 600
                            HoverHandler { id: groupMetricHover }
                            SmallLabel {
                                Layout.fillWidth: true
                                text: metricSummary.modelData.label
                            }
                            Label {
                                objectName: metricSummary.modelData.id === "respawnsPerHour" ? "spawnGroupRespawnsPerHour" : ""
                                Layout.fillWidth: true
                                text: metricSummary.modelData.value
                                color: Colors.c("heading")
                                font.bold: true
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
                SmallLabel {
                    visible: !!root.selectedGroup && root.selectedGroup.missingCount > 0
                    text: root.selectedGroup ? root.selectedGroup.missingCount + " saved zone links need attention. Select a replacement below to relink one." : ""
                    color: Colors.c("accent")
                }
                SmallLabel {
                    Layout.fillWidth: true
                    visible: !!text
                    text: root.groupReport.uncertainty || root.groupReport.summaryNotice || ""
                }
                ActionButton {
                    visible: (root.groupReport.monsters || []).length > 0
                    text: root.showCreatures ? "Hide creatures" : "Show creatures"
                    onClicked: root.showCreatures = !root.showCreatures
                }
                Repeater {
                    model: root.showCreatures ? root.groupReport.monsters || [] : []
                    delegate: SmallLabel {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.name + (modelData.uncertain && !modelData.expectedCount ? " · May spawn here" : " × " + Number(modelData.expectedCount).toLocaleString(Qt.locale(), "f", Number.isInteger(modelData.expectedCount) ? 0 : 2))
                    }
                }
            }
        }

        RowLayout {
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            SmallLabel {
                Layout.fillWidth: true
                text: root.selectedGroup ? root.selectedGroup.memberCount + " zones" + (root.selectedGroup.missingCount ? "  ·  " + root.selectedGroup.missingCount + " need relinking" : "") : ""
            }
        }

        Rectangle {
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            implicitHeight: memberColumn.implicitHeight + 14
            color: Colors.c("surface")
            border.color: Colors.c("border")
            radius: Colors.isTibia() ? 0 : 5
            ColumnLayout {
                id: memberColumn
                anchors.fill: parent
                anchors.margins: 7
                spacing: 3
                SmallLabel {
                    text: "GROUP ZONES"
                }
                ListView {
                    id: memberList
                    model: root.selectedGroup ? root.selectedGroup.members || [] : []
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 170)
                    Layout.minimumHeight: Math.min(contentHeight, 32)
                    clip: true
                    spacing: 1
                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }
                    delegate: RowLayout {
                        id: memberRow
                        required property var modelData
                        width: memberList.width
                        spacing: 5
                        Label {
                            Layout.fillWidth: true
                            text: memberRow.modelData.name + (memberRow.modelData.missing ? "  ·  needs relinking" : "")
                            color: memberRow.modelData.missing ? Colors.c("accent") : Colors.c("heading")
                            elide: Text.ElideRight
                            ToolTip.visible: memberHover.hovered
                            ToolTip.text: memberRow.modelData.sourceFile || memberRow.modelData.key
                            HoverHandler {
                                id: memberHover
                            }
                        }
                        ActionButton {
                            visible: !memberRow.modelData.missing
                            text: "Open"
                            onClicked: root.openZoneRequested({
                                key: memberRow.modelData.key,
                                name: memberRow.modelData.name,
                                sourceFile: memberRow.modelData.sourceFile
                            })
                        }
                        ActionButton {
                            visible: memberRow.modelData.missing
                            text: "Relink to selected"
                            enabled: root.selectedZoneKeys.length === 1
                            onClicked: {
                                if (root.planner.relinkGroupMember(root.selectedGroup.id, memberRow.modelData.key, root.selectedZoneKeys[0]))
                                    root.selectedZoneKeys = [];
                            }
                        }
                        ActionButton {
                            text: "Remove"
                            onClicked: root.planner.removeGroupMember(root.selectedGroup.id, memberRow.modelData.key)
                        }
                    }
                }
                SmallLabel {
                    visible: !!root.selectedGroup && (!root.selectedGroup.members || !root.selectedGroup.members.length)
                    text: "No zones yet. Search below and add zones to this group."
                }
            }
        }

        RowLayout {
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            SmallLabel {
                Layout.fillWidth: true
                text: "Add zones"
            }
            ActionButton {
                objectName: "spawnPlannerAddGroupZone"
                text: "Add " + root.selectedZoneKeys.length + " selected"
                enabled: root.selectedZoneKeys.length > 0
                onClicked: root.addSelectedZone()
            }
        }
        TextEntry {
            objectName: "spawnPlannerGroupZoneSearch"
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            placeholderText: "Find by zone or creature"
            text: root.zoneQuery
            onTextEdited: root.zoneQuery = text
        }
        ListView {
            id: zoneList
            objectName: "spawnPlannerGroupZoneList"
            visible: !!root.selectedGroup
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(260, Math.max(96, contentHeight))
            clip: true
            model: root.filteredZones
            spacing: 2
            delegate: ItemDelegate {
                id: zoneRow
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 46
                highlighted: root.selectedZoneKeys.includes(modelData.key)
                onClicked: root.toggleZone(modelData.key, !highlighted)
                contentItem: RowLayout {
                    spacing: 7
                    CheckBox {
                        objectName: "spawnPlannerGroupZoneCheck"
                        checked: root.selectedZoneKeys.includes(zoneRow.modelData.key)
                        onToggled: root.toggleZone(zoneRow.modelData.key, checked)
                    }
                    Column {
                        Layout.fillWidth: true
                        spacing: 1
                        Label {
                            width: parent.width
                            text: zoneRow.modelData.name
                            color: Colors.c("heading")
                            elide: Text.ElideRight
                        }
                        SmallLabel {
                            width: parent.width
                            text: zoneRow.modelData.identity || (zoneRow.modelData.creatureNames || []).join(", ") || zoneRow.modelData.sourceFile || "Spawn zone"
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    onActiveGroupIdChanged: {
        selectedZoneKeys = [];
        showCreatures = false;
        Qt.callLater(syncEditor);
    }
    Component.onCompleted: syncEditor()
}
