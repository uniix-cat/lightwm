import QtQuick
import QtQuick.Layouts

RowLayout {
    spacing: 4
    visible: Tray.items.length > 0

    Repeater {
        model: Tray.items
        delegate: Rectangle {
            required property var modelData
            Layout.alignment: Qt.AlignVCenter
            width: 20
            height: 20
            radius: 5
            color: mouse.containsMouse ? Theme.surfaceElevated : "transparent"

            Text {
                anchors.centerIn: parent
                text: modelData.title.slice(0, 2).toUpperCase()
                font.family: Theme.fontFamily
                font.pixelSize: 10
                font.weight: Font.Medium
                color: Theme.textPrimary
            }

            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: Tray.activateItem(modelData.service, modelData.path)
            }
        }
    }
}
