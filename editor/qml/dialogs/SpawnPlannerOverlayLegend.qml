pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../themes/fluent/Colors.js" as Colors

ColumnLayout {
    id: legend
    required property var entries
    spacing: 4
    Repeater {
        model: legend.entries
        delegate: RowLayout {
            id: entry
            required property var modelData
            Layout.fillWidth: true
            Rectangle {
                Layout.preferredWidth: 13
                Layout.preferredHeight: 13
                color: entry.modelData.color
                border.color: Colors.c("border")
            }
            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                color: Colors.c("heading")
                font.family: Colors.family()
                font.pixelSize: 12
                textFormat: Text.PlainText
                text: entry.modelData.label
            }
        }
    }
}
