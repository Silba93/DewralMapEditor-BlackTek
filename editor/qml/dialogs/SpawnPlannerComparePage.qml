pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"
import "../themes/fluent/Colors.js" as Colors

ColumnLayout {
    id: root
    required property var planner
    signal returnRequested()
    property string currentKey: ""
    property bool returnToGroup: false
    property bool adding: false
    property bool showAllMetrics: false
    property bool showKillTimes: false
    spacing: 10

    readonly property var columns: planner.comparison?.columns || []
    readonly property string referenceKey: planner.comparison?.benchmarkKey || ""
    readonly property var reference: columns.find(column => column.key === referenceKey) || null
    readonly property var otherColumns: columns.filter(column => column.key !== referenceKey)
    readonly property var movableKeys: otherColumns.filter(column => column.key !== "painted").map(column => column.key)
    readonly property var metrics: planner.comparison?.fields || []
    readonly property bool hasKeyMetrics: metrics.some(metric => metric.prominent === true)
    readonly property var keyMetrics: hasKeyMetrics
        ? metrics.filter(root.isKeyMetric) : []
    readonly property bool hasMetricModes: keyMetrics.length > 0 && keyMetrics.length < metrics.length
    readonly property var visibleMetrics: hasMetricModes && !showAllMetrics ? keyMetrics
        : hasKeyMetrics ? keyMetrics.concat(metrics.filter(metric => !isKeyMetric(metric))) : metrics

    readonly property var candidates: {
        const result = [];
        const added = new Set(columns.map(column => column.key));
        if (currentKey === "painted" && !added.has("painted"))
            result.push({key: "painted", name: "Painted area", kind: "Current selection", terms: "painted area current selection"});
        if (!planner.canSavePlans)
            return result;
        const zones = planner.zones || [];
        const byKey = new Map(zones.map(zone => [zone.key, zone]));
        for (const zone of zones) {
            if (!added.has(zone.key))
                result.push({key: zone.key, name: zone.name, kind: "Spawn",
                    terms: [zone.name, (zone.creatureNames || []).join(" ")].join(" ").toLocaleLowerCase()});
        }
        for (const group of planner.groups || []) {
            const key = "group:" + group.id;
            if (added.has(key))
                continue;
            const terms = [group.name];
            for (const member of group.members || [])
                terms.push((byKey.get(member.key)?.creatureNames || []).join(" "));
            result.push({key: key, name: group.name, kind: "Group", terms: terms.join(" ").toLocaleLowerCase()});
        }
        return result;
    }
    readonly property var matches: {
        const query = search.text.trim().toLocaleLowerCase();
        return query ? candidates.filter(candidate => candidate.terms.includes(query)) : candidates;
    }

    readonly property int metricWidth: Math.max(112, Math.min(254, Math.round(table.width * 0.28)))
    readonly property int columnWidth: Math.max(136, Math.floor((table.width - metricWidth - 2)
        / Math.max(1, Math.min(columns.length, table.width > 850 ? 3 : 2))))
    readonly property int rowHeight: 58
    readonly property color accent: Colors.c("accent")
    readonly property color referenceTint: Qt.tint(Colors.c("surface"), Qt.rgba(accent.r, accent.g, accent.b, 0.10))

    function focusSearch() {
        if (visible && adding)
            search.focusEditor();
    }
    function prepareComparison() {
        if (visible && columns.length === 1 && candidates.length)
            openPicker();
    }
    function openPicker() {
        adding = true;
        search.text = "";
        results.currentIndex = 0;
        Qt.callLater(root.focusSearch);
    }
    function addColumn(key) {
        planner.addComparisonColumn(key);
        if (columns.some(column => column.key === key)) {
            adding = false;
            search.text = "";
            addButton.forceActiveFocus();
            Qt.callLater(revealColumn, key);
        }
    }
    function revealColumn(key) {
        const index = otherColumns.findIndex(column => column.key === key);
        if (index < 0)
            return;
        const left = index * columnWidth;
        const right = left + columnWidth;
        if (left < body.contentX || right > body.contentX + body.width)
            body.contentX = Math.max(0, Math.min(left, body.contentWidth - body.width));
    }
    function reorder(key, offset) {
        const index = movableKeys.indexOf(key) + offset;
        if (index >= 0 && index < movableKeys.length) {
            planner.moveComparisonColumn(key, index);
            Qt.callLater(revealColumn, key);
        }
    }
    function number(value, metric) {
        return Number(value).toLocaleString(Qt.locale(), "f", metric.decimals ?? 0);
    }
    function isKeyMetric(metric) {
        return metric.prominent || metric.pacePair || metric.paceEstimate;
    }
    function present(value) {
        return value !== undefined && value !== null && value !== "";
    }
    function scrollRows(event) {
        const step = event.pixelDelta.y || event.angleDelta.y / 120 * rowHeight;
        body.contentY = Math.max(0, Math.min(body.contentY - step, body.contentHeight - body.height));
    }

    component Copy: Label {
        textFormat: Text.PlainText
        color: Colors.c("text")
        font.family: Colors.family()
        font.pixelSize: Colors.size(13)
    }
    component Note: Copy {
        color: Colors.c("muted")
        font.pixelSize: Colors.size(12)
    }
    component ActionButton: Button {
        id: action
        property bool primary: false
        implicitHeight: 31
        padding: 7
        font.family: Colors.family()
        font.pixelSize: Colors.size(12)
        palette.buttonText: action.primary ? Colors.c("heading") : Colors.c("text")
        background: Rectangle {
            color: action.down ? Colors.c("pressed") : action.hovered ? Colors.c("hover")
                : action.primary ? Colors.c("selected") : Colors.c("surface")
            border.color: action.primary || action.activeFocus ? Colors.c("selectedBorder") : Colors.c("border")
            radius: Colors.isTibia() ? 0 : 4
        }
    }
    component ValueCell: Rectangle {
        id: cell
        required property var metric
        required property var column
        required property int metricIndex
        property bool isReference: false
        readonly property var value: column.values?.[metric.id]
        readonly property var difference: column.deltas?.[metric.id]
        readonly property bool hasValue: root.present(value)
        readonly property bool partial: hasValue && (column.incompleteFields || []).includes(metric.id)
        readonly property string valueText: !hasValue
            ? (metric.paceEstimate && !column.secondsPerKill ? "Set kill time" : "No data")
            : metric.type === "number" ? root.number(value, metric) + (metric.unit ? " " + metric.unit : "")
            : String(value)
        readonly property string differenceText: isReference || !root.present(difference) ? ""
            : Number(difference) === 0 ? "Same" : (Number(difference) > 0 ? "+" : "") + root.number(difference, metric)
        color: isReference ? root.referenceTint : metricIndex % 2 ? Colors.c("surface") : Colors.c("base")
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Colors.c("separator")
        }
        Column {
            width: Math.max(0, parent.width - 22)
            anchors.left: parent.left
            anchors.leftMargin: 11
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3
            Copy {
                objectName: "spawnCompareValue:" + cell.column.key + ":" + cell.metric.id
                width: parent.width
                text: cell.valueText
                color: cell.hasValue ? Colors.c("heading") : Colors.c("muted")
                font.bold: cell.hasValue && cell.metric.type === "number"
                font.pixelSize: Colors.size(15)
                elide: Text.ElideRight
                HoverHandler { id: valueHover }
                ToolTip.visible: valueHover.hovered && truncated
                ToolTip.text: text
            }
            Note {
                objectName: "spawnCompareDifference:" + cell.column.key + ":" + cell.metric.id
                width: parent.width
                visible: !!text
                text: cell.partial ? "Partial data" : cell.differenceText
                elide: Text.ElideRight
            }
        }
    }
    component KillTimeField: TextField {
        id: timeField
        required property var column
        property string editingKey: ""
        readonly property string savedText: column.secondsPerKill > 0
            ? String(column.secondsPerKill).replace(".", Qt.locale().decimalPoint) : ""
        placeholderText: "e.g. 10"
        color: Colors.c("text")
        placeholderTextColor: Colors.c("placeholder")
        font.family: Colors.family()
        font.pixelSize: Colors.size(12)
        selectByMouse: true
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        Accessible.name: "Seconds per kill for " + (column.label || "")
        validator: DoubleValidator {
            bottom: 0
            top: 3600
            decimals: 2
            notation: DoubleValidator.StandardNotation
            locale: Qt.locale().name
        }
        background: Rectangle {
            color: Colors.c("field")
            border.color: timeField.activeFocus ? Colors.c("selectedBorder") : Colors.c("border")
            radius: Colors.isTibia() ? 0 : 4
        }
        ToolTip.visible: hovered || (activeFocus && !!editingKey && !!text && !acceptableInput)
        ToolTip.text: text && !acceptableInput ? "Enter a time from 0 to 3600 seconds."
            : "Average seconds for one kill. Clear the field to use the maximum rates only."

        function commit() {
            if (!editingKey)
                return;
            const key = editingKey;
            editingKey = "";
            if (key === column.key) {
                if (!text.trim()) {
                    root.planner.setComparisonSecondsPerKill(key, 0);
                } else if (acceptableInput) {
                    const seconds = Number.fromLocaleString(Qt.locale(), text);
                    root.planner.setComparisonSecondsPerKill(key, seconds);
                }
            }
            text = savedText;
        }
        Component.onCompleted: text = savedText
        onSavedTextChanged: if (!editingKey) text = savedText
        onTextEdited: editingKey = column.key
        onEditingFinished: commit()
        onActiveFocusChanged: if (!activeFocus) commit()
        Keys.onReturnPressed: commit()
        Keys.onEnterPressed: commit()
        Keys.onEscapePressed: event => {
            if (editingKey) {
                editingKey = "";
                text = savedText;
            } else {
                event.accepted = false;
            }
        }
    }
    component ColumnHeading: Rectangle {
        id: heading
        required property var column
        property bool isReference: false
        readonly property int position: root.movableKeys.indexOf(column.key)
        color: isReference ? root.referenceTint : Colors.c("surface")

        Rectangle {
            visible: heading.isReference
            width: parent.width
            height: 2
            color: root.accent
        }
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 4
            Copy {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 40
                text: heading.column.label || ""
                color: Colors.c("heading")
                font.pixelSize: Colors.size(15)
                font.bold: true
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                HoverHandler { id: nameHover }
                ToolTip.visible: nameHover.hovered && truncated
                ToolTip.text: text
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 4
                Note {
                    Layout.fillWidth: true
                    visible: heading.isReference || heading.column.key === "painted"
                    text: heading.isReference ? "Reference" : "Temporary"
                    elide: Text.ElideRight
                }
                ActionButton {
                    objectName: "spawnPlannerPin:" + heading.column.key
                    visible: !heading.isReference && heading.column.key !== "painted"
                    enabled: root.planner.canSavePlans
                    text: "Compare to this"
                    implicitHeight: 25
                    horizontalPadding: 5
                    verticalPadding: 2
                    ToolTip.visible: hovered
                    ToolTip.text: "Show differences from " + (heading.column.label || "")
                    onClicked: root.planner.setBenchmark(heading.column.key)
                }
                Item {
                    Layout.fillWidth: true
                    visible: !heading.isReference && heading.column.key !== "painted"
                }
                ActionButton {
                    objectName: "spawnCompareColumnMenu:" + heading.column.key
                    implicitHeight: 25
                    implicitWidth: 25
                    padding: 1
                    text: "\u22ef"
                    Accessible.name: "Options for " + (heading.column.label || "")
                    ToolTip.visible: hovered && !options.opened
                    ToolTip.text: Accessible.name
                    onClicked: options.open()
                    DmeMenu {
                        id: options
                        objectName: "spawnCompareOptions:" + heading.column.key
                        y: parent.height
                        DmeMenuItem {
                            objectName: "spawnCompareClearReference"
                            text: "Clear reference"
                            visible: heading.isReference
                            enabled: root.planner.canSavePlans
                            onTriggered: root.planner.setBenchmark("")
                        }
                        DmeMenuItem {
                            text: "Move left"
                            visible: root.movableKeys.length > 1 && heading.position >= 0
                            enabled: root.planner.canSavePlans && heading.position > 0
                            onTriggered: root.reorder(heading.column.key, -1)
                        }
                        DmeMenuItem {
                            text: "Move right"
                            visible: root.movableKeys.length > 1 && heading.position >= 0
                            enabled: root.planner.canSavePlans && heading.position >= 0
                                && heading.position < root.movableKeys.length - 1
                            onTriggered: root.reorder(heading.column.key, 1)
                        }
                        DmeMenuItem {
                            text: "Remove column"
                            enabled: root.planner.canSavePlans || heading.column.key === "painted"
                            onTriggered: root.planner.removeComparisonColumn(heading.column.key)
                        }
                    }
                }
            }
            KillTimeField {
                objectName: "spawnCompareKillTime:" + heading.column.key
                visible: root.showKillTimes
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: 30
                column: heading.column
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        ActionButton {
            objectName: "spawnPlannerCompareBack"
            text: root.returnToGroup ? "\u2039  Groups" : "\u2039  Map spawns"
            onClicked: root.returnRequested()
        }
        Item { Layout.fillWidth: true }
        ActionButton {
            objectName: "spawnCompareToggleKillTimes"
            visible: root.columns.length > 0
            text: root.showKillTimes ? "Hide kill times" : "Set kill times"
            onClicked: root.showKillTimes = !root.showKillTimes
        }
        ActionButton {
            objectName: "spawnCompareMetricsMode"
            visible: root.hasMetricModes && root.columns.length > 0
            text: root.showAllMetrics ? "Key metrics" : "All metrics (" + root.metrics.length + ")"
            onClicked: {
                root.showAllMetrics = !root.showAllMetrics;
                body.contentY = 0;
            }
        }
        ActionButton {
            id: addButton
            objectName: "spawnPlannerCompareAdd"
            text: root.adding ? "Done" : root.columns.length === 1 ? "Add another spawn" : "Add spawn or group"
            primary: true
            enabled: root.adding || root.candidates.length > 0
            onClicked: {
                if (root.adding)
                    root.adding = false;
                else
                    root.openPicker();
            }
        }
    }

    Note {
        visible: root.showKillTimes && root.columns.length > 0
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        text: "Enter the average for each spawn. Estimates assume one kill at a time and exclude travel and downtime."
    }

    Rectangle {
        visible: root.adding
        Layout.fillWidth: true
        implicitHeight: picker.implicitHeight + 16
        color: Colors.c("surface")
        border.color: Colors.c("border")
        radius: Colors.isTibia() ? 0 : 5
        ColumnLayout {
            id: picker
            anchors.fill: parent
            anchors.margins: 8
            spacing: 6
            DmeTextField {
                id: search
                objectName: "spawnPlannerCompareSearch"
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                placeholderText: "Search by zone, group or creature"
                onTextChanged: results.currentIndex = 0
                Keys.onDownPressed: results.currentItem?.forceActiveFocus()
                Keys.onEscapePressed: {
                    root.adding = false;
                    addButton.forceActiveFocus();
                }
                onAccepted: {
                    const choice = root.matches[results.currentIndex];
                    if (choice)
                        root.addColumn(choice.key);
                }
            }
            ListView {
                id: results
                objectName: "spawnPlannerCompareCandidate"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(3, count) * 31
                clip: true
                model: root.matches
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationEnabled: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: ItemDelegate {
                    id: match
                    required property var modelData
                    required property int index
                    objectName: "spawnCompareAdd:" + modelData.key
                    width: results.width
                    height: 31
                    focusPolicy: Qt.StrongFocus
                    highlighted: ListView.isCurrentItem
                    onClicked: root.addColumn(modelData.key)
                    Keys.onReturnPressed: root.addColumn(modelData.key)
                    background: Rectangle {
                        radius: Colors.isTibia() ? 0 : 3
                        color: match.hovered || match.activeFocus || match.highlighted
                            ? Colors.c("selected") : "transparent"
                    }
                    contentItem: RowLayout {
                        Copy {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: match.modelData.name
                            elide: Text.ElideRight
                        }
                        Note { text: match.modelData.kind }
                        Copy { text: " + " }
                    }
                }
            }
            Note {
                visible: !root.matches.length
                text: search.text.trim() ? "No matches." : "All available spawns and groups are in the comparison."
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: !!comparisonStatus.text || scrollHint.visible
        Note {
            id: comparisonStatus
            objectName: "spawnPlannerCompareStatus"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: root.reference
                ? (root.columns.length < 2 ? "Add another spawn or group to compare with " + root.reference.label + "."
                    : "+ higher, \u2212 lower than the reference")
                : root.columns.length >= 2 ? "Choose Compare to this on a column to show the differences."
                : !root.planner.canSavePlans ? "Save the map to compare named spawns and groups." : ""
        }
        Note {
            id: scrollHint
            visible: table.visible && body.contentWidth > body.width
            Layout.minimumWidth: 0
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
            text: "Scroll sideways for all " + root.columns.length + " columns"
        }
    }

    Rectangle {
        id: table
        visible: root.columns.length > 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 120
        color: Colors.c("surface")
        border.color: Colors.c("border")
        radius: Colors.isTibia() ? 0 : 5
        clip: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: root.showKillTimes ? 124 : 90
                Layout.maximumHeight: Layout.preferredHeight
                spacing: 0
                Item {
                    Layout.preferredWidth: root.metricWidth
                    Layout.fillHeight: true
                    Copy {
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        anchors.margins: 11
                        text: root.showKillTimes ? "Seconds per kill" : "Metric"
                        font.bold: true
                    }
                }
                ColumnHeading {
                    objectName: "spawnPlannerBenchmarkHeading"
                    visible: !!root.reference
                    Layout.preferredWidth: visible ? root.columnWidth : 0
                    Layout.fillHeight: true
                    isReference: true
                    column: root.reference || ({})
                }
                Flickable {
                    objectName: "spawnPlannerCompareHeaders"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    interactive: false
                    contentWidth: body.contentWidth
                    contentHeight: height
                    contentX: body.contentX
                    Row {
                        Repeater {
                            model: root.otherColumns.length
                            delegate: ColumnHeading {
                                required property int index
                                width: root.columnWidth
                                height: parent.height
                                column: root.otherColumns[index] || ({})
                            }
                        }
                        height: parent.height
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: Colors.c("border")
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0
                Flickable {
                    id: labels
                    objectName: "spawnPlannerCompareLabels"
                    Layout.preferredWidth: root.metricWidth
                    Layout.fillHeight: true
                    interactive: false
                    clip: true
                    contentY: body.contentY
                    contentHeight: body.contentHeight
                    WheelHandler {
                        target: null
                        onWheel: event => root.scrollRows(event)
                    }
                    Column {
                        width: labels.width
                        Repeater {
                            model: root.visibleMetrics
                            delegate: Rectangle {
                                id: labelCell
                                required property var modelData
                                required property int index
                                width: labels.width
                                height: root.rowHeight
                                color: index % 2 ? Colors.c("surface") : Colors.c("base")
                                Rectangle {
                                    anchors.bottom: parent.bottom
                                    width: parent.width
                                    height: 1
                                    color: Colors.c("separator")
                                }
                                Copy {
                                    objectName: "spawnCompareMetric:" + labelCell.modelData.id
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    verticalAlignment: Text.AlignVCenter
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                    text: labelCell.modelData.label
                                    HoverHandler { id: metricHover }
                                    ToolTip.visible: metricHover.hovered && (truncated || !!labelCell.modelData.description)
                                    ToolTip.text: [text, labelCell.modelData.description].filter(Boolean).join("\n")
                                }
                            }
                        }
                    }
                }
                Flickable {
                    id: referenceValues
                    objectName: "spawnPlannerBenchmarkValues"
                    visible: !!root.reference
                    Layout.preferredWidth: visible ? root.columnWidth : 0
                    Layout.fillHeight: true
                    interactive: false
                    clip: true
                    contentY: body.contentY
                    contentHeight: body.contentHeight
                    WheelHandler {
                        target: null
                        onWheel: event => root.scrollRows(event)
                    }
                    Column {
                        Repeater {
                            model: referenceValues.visible ? root.visibleMetrics : []
                            delegate: ValueCell {
                                required property var modelData
                                required property int index
                                width: root.columnWidth
                                height: root.rowHeight
                                isReference: true
                                column: root.reference || ({})
                                metric: modelData
                                metricIndex: index
                            }
                        }
                    }
                }
                Flickable {
                    id: body
                    objectName: "spawnPlannerCompareRows"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    contentWidth: Math.max(width, root.otherColumns.length * root.columnWidth)
                    contentHeight: root.visibleMetrics.length * root.rowHeight
                    readonly property int firstRow: Math.max(0, Math.floor(contentY / root.rowHeight))
                    readonly property int firstColumn: Math.max(0, Math.floor(contentX / root.columnWidth))
                    readonly property int rowCount: Math.max(0, Math.min(root.visibleMetrics.length - firstRow, Math.ceil(height / root.rowHeight) + 2))
                    readonly property int columnCount: Math.max(0, Math.min(root.otherColumns.length - firstColumn, Math.ceil(width / root.columnWidth) + 2))
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    ScrollBar.horizontal: ScrollBar {
                        policy: body.contentWidth > body.width ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }
                    WheelHandler {
                        target: null
                        acceptedModifiers: Qt.ShiftModifier
                        onWheel: event => {
                            const step = event.pixelDelta.y || event.angleDelta.y / 120 * root.columnWidth;
                            body.contentX = Math.max(0, Math.min(body.contentX - step, body.contentWidth - body.width));
                        }
                    }
                    Repeater {
                        model: body.rowCount
                        delegate: Row {
                            id: row
                            required property int index
                            readonly property int metricIndex: body.firstRow + index
                            x: body.firstColumn * root.columnWidth
                            y: metricIndex * root.rowHeight
                            Repeater {
                                model: body.columnCount
                                delegate: ValueCell {
                                    required property int index
                                    width: root.columnWidth
                                    height: root.rowHeight
                                    column: root.otherColumns[body.firstColumn + index] || ({})
                                    metric: root.visibleMetrics[metricIndex] || ({})
                                    metricIndex: row?.metricIndex ?? 0
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        visible: !table.visible
        Column {
            width: Math.min(360, parent.width)
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 24
            spacing: 6
            Copy {
                width: parent.width
                text: "No spawns selected"
                font.bold: true
                font.pixelSize: Colors.size(16)
                horizontalAlignment: Text.AlignHCenter
            }
            Note {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: "Add two spawns or groups to see their values side by side."
            }
        }
    }
}
