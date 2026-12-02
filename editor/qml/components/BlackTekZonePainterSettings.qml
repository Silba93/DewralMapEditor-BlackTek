pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"
import "../themes/fluent/Colors.js" as Colors

Rectangle {
    id: panel
    objectName: "blackTekZonePainterSettings"
    required property var reader
    required property var zoneEditor
    required property string sourceFile
    required property string zoneName
    signal zoneUnavailable()
    signal finishRequested()

    property var fields: ({})
    property var flags: []
    property string zoneType: ""
    property bool rangeOnly: false
    property bool splitRange: false
    property string status: ""
    readonly property var parameters: {
        const type = zoneType
        const rangeKeys = splitRange ? ["range.start", "range.end"] : ["range"]
        const keys = (rangeOnly || splitRange || fields.range)
            ? rangeKeys.concat(["positions"]) : ["positions"].concat(rangeKeys)
        if (type === "monster" || type === "npc" || type === "boss") {
            keys.push("policy", "trigger", "cooldown", "weekdays", "passive", "forced",
                      "rebootable", "resumable", "degradable", "timed")
            if (type === "boss") keys.push("minion_behavior")
        }
        return keys
    }

    radius: Colors.isTibia() ? 0 : 5
    color: {
        const background = Colors.c("popup")
        return Qt.rgba(background.r, background.g, background.b, 1)
    }
    border.color: Colors.c("border")
    implicitHeight: controls.implicitHeight + 20
    Component.onCompleted: reload()
    Keys.onEscapePressed: event => {
        panel.finishRequested()
        event.accepted = true
    }

    function reload() {
        const entry = reader.blackTekZoneSettings(sourceFile, zoneName)
        if (!entry.type) {
            zoneUnavailable()
            return
        }
        const previousValue = fields[parameter.currentText]
        fields = entry.values
        flags = entry.flags || []
        zoneType = entry.type
        rangeOnly = entry.rangeOnly
        splitRange = !!fields["range.start"] || !!fields["range.end"]
        typeSelector.currentIndex = Math.max(0, zoneEditor.creationTypes.findIndex(
            type => type.value === entry.type))
        if (previousValue !== fields[parameter.currentText])
            parameterValue.text = fields[parameter.currentText] || ""
    }

    function apply(text) {
        const error = text ? reader.editBlackTekZoneFile(sourceFile, text)
                           : "Could not update this zone. Check the TOML value."
        status = error
        if (error) reload()
    }

    function setField(key, value) {
        apply(reader.replaceBlackTekZoneField(reader.blackTekZoneFileText(sourceFile),
                                              zoneName, key, value, false))
    }

    Connections {
        target: panel.reader
        function onBlackTekZonesChanged() { panel.reload() }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => { wheel.accepted = true }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.margins: 10
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            id: controls
            width: scroll.availableWidth
            Label {
                Layout.fillWidth: true
                text: panel.zoneName
                elide: Text.ElideRight
                textFormat: Text.PlainText
                color: Colors.c("heading")
                font.family: Colors.family()
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                text: "Drag on the map to add tiles. Hold Ctrl while dragging to erase."
                color: Colors.c("muted")
                wrapMode: Text.Wrap
            }
            RowLayout {
                ComboBox {
                    id: typeSelector
                    Layout.fillWidth: true
                    model: panel.zoneEditor.creationTypes
                    textRole: "label"
                    valueRole: "value"
                }
                DmeButton {
                    text: "Apply type"
                    enabled: panel.zoneType !== typeSelector.currentValue
                    onClicked: panel.apply(panel.reader.changeBlackTekZoneType(
                        panel.reader.blackTekZoneFileText(panel.sourceFile),
                        panel.zoneName, typeSelector.currentValue))
                }
            }
            Label {
                text: "Changing type resets existing spawn entries."
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
            }
            Label {
                text: "World rules"
            }
            Flow {
                Layout.fillWidth: true
                spacing: 4
                Repeater {
                    model: panel.zoneEditor.worldFlagChoices
                    DmeCheckBox {
                        required property var modelData
                        text: modelData.label
                        checked: panel.flags.includes(modelData.key)
                        onClicked: panel.setField("flags", JSON.stringify(
                            panel.zoneEditor.updatedWorldFlags(panel.flags, modelData.key, !checked)))
                    }
                }
            }
            Label { text: "Parameter" }
            ComboBox {
                id: parameter
                objectName: "zonePainterParameter"
                Layout.fillWidth: true
                model: panel.parameters
                onCurrentTextChanged: {
                    if (parameterValue)
                        parameterValue.text = panel.fields[currentText] || ""
                    if (parameterPreset)
                        parameterPreset.currentIndex = -1
                }
            }
            ComboBox {
                id: parameterPreset
                Layout.fillWidth: true
                visible: count > 0
                model: panel.zoneEditor.fieldChoices(parameter.currentText)
                currentIndex: -1
                displayText: currentIndex < 0 ? "Choose a value" : currentText
                onActivated: {
                    parameterValue.text = currentText === "true" || currentText === "false"
                        ? currentText : parameter.currentText === "weekdays"
                        ? JSON.stringify([currentText]) : JSON.stringify(currentText)
                }
            }
            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 72
                contentWidth: availableWidth
                clip: true
                TextArea {
                    id: parameterValue
                    objectName: "zonePainterParameterValue"
                    placeholderText: "TOML value"
                    wrapMode: TextEdit.Wrap
                    Keys.onEscapePressed: panel.finishRequested()
                }
            }
            DmeButton {
                objectName: "applyZonePainterParameter"
                text: "Apply parameter"
                enabled: parameter.currentText.length > 0 && parameterValue.text.trim().length > 0
                onClicked: panel.setField(parameter.currentText, parameterValue.text)
            }
            Label {
                Layout.fillWidth: true
                visible: panel.status.length > 0
                text: panel.status
                wrapMode: Text.WordWrap
            }
        }
    }
}
