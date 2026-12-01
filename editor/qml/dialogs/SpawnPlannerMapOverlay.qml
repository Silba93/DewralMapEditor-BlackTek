pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"
import "../themes/fluent/Colors.js" as Colors

ColumnLayout {
    id: page
    required property var planner
    required property var mapView
    signal inspectRequested()
    readonly property var reader: mapView.otbm || null
    readonly property string mapPath: reader ? reader.filePath : ""
    property string colourFieldId: ""
    property string filterFieldId: ""
    property var rules: []
    property bool showFilters: false
    readonly property var fields: planner.overlayFields || []
    readonly property var filterField: fields.find(field => field.id === filterFieldId) || null
    readonly property var categoryValues: filterField?.categories || []
    readonly property var activeRules: rules.filter(rule => fields.some(field => field.id === rule.fieldId))

    function fieldName(id) {
        const field = fields.find(entry => entry.id === id);
        return field ? field.label : id;
    }
    function applyOverlay() {
        planner.setOverlay(colourFieldId, activeRules);
    }
    function chooseColour(index) {
        colourFieldId = index > 0 ? fields[index - 1].id : "";
        applyOverlay();
    }
    function reset() {
        colourFieldId = "";
        filterFieldId = "";
        rules = [];
        showFilters = false;
        if (filterValue) filterValue.text = "";
        if (operatorChoice) operatorChoice.currentIndex = 0;
        if (categoryChoice) categoryChoice.currentIndex = 0;
    }
    function addFilter() {
        if (!filterField) return;
        const category = filterField.type === "category";
        const value = category ? categoryValues[categoryChoice.currentIndex] : Number(filterValue.text.trim());
        if (category ? !value : (!filterValue.text.trim() || !Number.isFinite(value))) return;
        const op = category ? "contains" : operatorChoice.currentIndex === 1 ? "lte" : "gte";
        rules = rules.concat({fieldId: filterField.id, op: op, value: value});
        applyOverlay();
    }

    onFieldsChanged: {
        const lostColour = colourFieldId && !fields.some(field => field.id === colourFieldId);
        const lostRule = activeRules.length !== rules.length;
        if (lostColour)
            colourFieldId = "";
        if (filterFieldId && !fields.some(field => field.id === filterFieldId))
            filterFieldId = "";
        if (lostRule) rules = activeRules;
        if (lostColour || lostRule) applyOverlay();
    }
    onCategoryValuesChanged: if (categoryChoice) categoryChoice.currentIndex = 0
    onReaderChanged: reset()
    onMapPathChanged: reset()

    spacing: 10
    Caption {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        visible: page.fields.length === 0
        text: "Load server data with a numeric or category field that can be shown for each spawn."
    }
    RowLayout {
        Layout.fillWidth: true
        Caption {
            text: "Color by"
        }
        DmeComboBox {
            objectName: "spawnOverlayField"
            Layout.fillWidth: true
            model: ["Overlay off"].concat(page.fields.map(field => field.label))
            currentIndex: Math.max(0, page.fields.findIndex(field => field.id === page.colourFieldId) + 1)
            onActivated: index => page.chooseColour(index)
        }
        DmeButton {
            objectName: "spawnOverlayToggleFilters"
            visible: page.fields.length > 0
            text: page.rules.length ? "Filters (" + page.rules.length + ")" : "Filters"
            checked: page.showFilters
            onClicked: page.showFilters = !page.showFilters
        }
        DmeButton {
            objectName: "inspectSpawnOverlay"
            text: "Inspect on map"
            variant: "primary"
            enabled: !!page.colourFieldId && page.planner.overlayMatchCount > 0
            onClicked: page.inspectRequested()
        }
    }
    GridLayout {
        visible: page.showFilters && page.fields.length > 0
        Layout.fillWidth: true
        columns: width >= 650 ? 4 : 2
        DmeComboBox {
            objectName: "spawnOverlayFilterField"
            Layout.fillWidth: true
            model: ["Filter by…"].concat(page.fields.map(field => field.label))
            currentIndex: Math.max(0, page.fields.findIndex(field => field.id === page.filterFieldId) + 1)
            onActivated: index => {
                page.filterFieldId = index > 0 ? page.fields[index - 1].id : "";
                filterValue.text = "";
                operatorChoice.currentIndex = 0;
            }
        }
        DmeComboBox {
            id: operatorChoice
            objectName: "spawnOverlayFilterOperator"
            Layout.fillWidth: true
            visible: page.filterField?.type === "number"
            model: ["At least", "At most"]
            currentIndex: 0
        }
        DmeTextField {
            id: filterValue
            objectName: "spawnOverlayFilterValue"
            Layout.fillWidth: true
            visible: page.filterField?.type === "number"
            placeholderText: "Number"
            onAccepted: page.addFilter()
        }
        DmeComboBox {
            id: categoryChoice
            objectName: "spawnOverlayFilterCategory"
            Layout.fillWidth: true
            visible: page.filterField?.type === "category"
            model: page.categoryValues
            currentIndex: 0
        }
        DmeButton {
            objectName: "spawnOverlayAddFilter"
            text: "Add filter"
            enabled: !!page.filterField && (page.filterField.type === "category"
                     ? page.categoryValues.length > 0 : !!filterValue.text.trim() && Number.isFinite(Number(filterValue.text)))
            onClicked: page.addFilter()
        }
    }
    ScrollView {
        id: overlayDetails
        Layout.fillWidth: true
        Layout.fillHeight: true
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            width: overlayDetails.availableWidth
            spacing: 8
            Repeater {
                model: page.rules
                delegate: RowLayout {
                    id: ruleRow
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    Caption {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.Wrap
                        text: page.fieldName(ruleRow.modelData.fieldId)
                              + (ruleRow.modelData.op === "gte" ? " ≥ " : ruleRow.modelData.op === "lte" ? " ≤ " : " includes ")
                              + ruleRow.modelData.value
                    }
                    DmeButton {
                        text: "Remove"
                        onClicked: {
                            page.rules = page.rules.filter((rule, index) => index !== ruleRow.index);
                            page.applyOverlay();
                        }
                    }
                }
            }
            SpawnPlannerOverlayLegend {
                Layout.fillWidth: true
                visible: !!page.colourFieldId
                entries: page.planner.overlayLegend || []
            }
            Caption {
                Layout.fillWidth: true
                visible: !!page.colourFieldId
                text: page.planner.overlayMatchCount === 1 ? "1 matching zone"
                      : (page.planner.overlayMatchCount || 0) + " matching zones"
            }
        }
    }

    component Caption: Label {
        textFormat: Text.PlainText
        color: Colors.c("heading")
        font.family: Colors.family()
        font.pixelSize: 12
    }
}
