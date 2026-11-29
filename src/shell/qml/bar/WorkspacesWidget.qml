import QtQuick

Row {
    spacing: 2

    Repeater {
        model: Wm.workspaceCount
        delegate: Rectangle {
            required property int index
            readonly property int ws: index + 1
            readonly property bool isActive: Wm.activeWorkspace === ws
            readonly property bool isOccupied: index < Wm.occupiedWorkspaces.length ? Wm.occupiedWorkspaces[index] : false

            width: isActive ? 26 : 22
            height: 20
            radius: isActive ? 9 : 5
            color: isActive ? Theme.primary : (wsMouse.containsMouse ? Theme.surfaceContainerHighest : "transparent")
            border.width: 0

            Behavior on width { SpringAnimation { spring: 5.5; damping: 0.36 } }
            Behavior on radius { SpringAnimation { spring: 5.5; damping: 0.36 } }
            Behavior on color { ColorAnimation { duration: 120 } }

            Text {
                anchors.centerIn: parent
                text: ws
                font.family: Theme.iconFontFamily
                font.pixelSize: 11
                font.weight: isActive ? Font.Bold : (isOccupied ? Font.Medium : Font.Normal)
                color: {
                    if (isActive) return Theme.onPrimary
                    if (isOccupied) return Theme.textPrimary
                    return Qt.rgba(Theme.textSecondary.r, Theme.textSecondary.g, Theme.textSecondary.b, 0.72)
                }
            }

            MouseArea {
                id: wsMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: Wm.switchWorkspace(ws)
            }
        }
    }
}
