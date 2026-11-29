import QtQuick
import QtQuick.Layouts

Rectangle {
    id: root
    property string iconGlyph: ""
    property string text: ""
    property bool active: false
    property bool danger: false
    signal clicked()

    implicitWidth: contentRow.implicitWidth + 18
    implicitHeight: 30
    radius: mouse.pressed ? 8 : (active ? 15 : Math.min(Theme.radius, 12))
    color: {
        if (danger) return mouse.pressed ? Qt.darker(Theme.danger, 1.15) : Theme.danger
        if (active) return mouse.containsMouse ? Theme.accentStrong : Theme.primary
        return mouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
    }
    border.width: 1
    border.color: active ? Theme.primary : Theme.outlineVariant

    Behavior on radius { SpringAnimation { spring: 5.0; damping: 0.34 } }
    Behavior on color { ColorAnimation { duration: 130 } }

    RowLayout {
        id: contentRow
        anchors.centerIn: parent
        spacing: 5

        Text {
            visible: root.iconGlyph.length > 0
            text: root.iconGlyph
            font.family: Theme.iconFontFamily
            font.pixelSize: 13
            color: (root.active || root.danger) ? Theme.onPrimary : Theme.textPrimary
        }

        Text {
            visible: root.text.length > 0
            text: root.text
            font.family: Theme.fontFamily
            font.pixelSize: 12
            font.weight: root.active ? Font.DemiBold : Font.Normal
            color: (root.active || root.danger) ? Theme.onPrimary : Theme.textPrimary
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
