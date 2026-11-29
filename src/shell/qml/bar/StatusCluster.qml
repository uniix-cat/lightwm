import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: root
    signal controlCenterClicked()
    signal lockClicked()

    spacing: 10

    // Keyboard layout
    RowLayout {
        Layout.alignment: Qt.AlignVCenter
        spacing: 4

        Text {
            Layout.alignment: Qt.AlignVCenter
            text: String.fromCodePoint(0xF030C)
            font.family: Theme.iconFontFamily
            font.pixelSize: 13
            color: Theme.textSecondary
        }

        Text {
            Layout.alignment: Qt.AlignVCenter
            text: Wm.keyboardLayout.slice(0, 2).toUpperCase()
            font.family: Theme.iconFontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
            color: Theme.textPrimary
        }
    }

    // Tiling mode (click toggles float)
    Rectangle {
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: tileText.implicitWidth + 8
        height: 20
        radius: 5
        color: tileMouse.containsMouse ? Theme.surfaceElevated : "transparent"

        Text {
            id: tileText
            anchors.centerIn: parent
            text: Wm.isFloating ? "FLT" : "TILE"
            font.family: Theme.iconFontFamily
            font.pixelSize: 11
            font.weight: Wm.isFloating ? Font.DemiBold : Font.Medium
            color: Wm.isFloating ? Theme.accentStrong : Theme.textSecondary
        }

        MouseArea {
            id: tileMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Wm.toggleFloat()
        }
    }

    // Volume (click toggles mute, scroll wheel adjusts volume)
    Rectangle {
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: volRow.implicitWidth + 6
        height: 20
        radius: 5
        color: volMouse.containsMouse ? Theme.surfaceElevated : "transparent"

        RowLayout {
            id: volRow
            anchors.centerIn: parent
            spacing: 4

            Text {
                Layout.alignment: Qt.AlignVCenter
                text: Audio.muted ? String.fromCodePoint(0xF0581) : String.fromCodePoint(0xF057E)
                font.family: Theme.iconFontFamily
                font.pixelSize: 13
                color: Audio.muted ? Theme.textSecondary : Theme.textPrimary
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                text: Audio.muted ? "Mute" : (Audio.volume + "%")
                font.family: Theme.iconFontFamily
                font.pixelSize: 11
                font.weight: Font.Medium
                color: Audio.muted ? Theme.textSecondary : Theme.textPrimary
            }
        }

        MouseArea {
            id: volMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: Audio.toggleMute()
        }

        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                Audio.stepVolume(event.angleDelta.y > 0 ? 5 : -5)
            }
        }
    }

    // Battery (shown when battery is present)
    Rectangle {
        visible: Battery.available
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: batRow.implicitWidth + 6
        height: 20
        radius: 5
        color: batMouse.containsMouse ? Theme.surfaceElevated : "transparent"

        readonly property bool isLow: !Battery.charging && Battery.percentage <= 15

        RowLayout {
            id: batRow
            anchors.centerIn: parent
            spacing: 4

            Text {
                Layout.alignment: Qt.AlignVCenter
                text: Battery.charging ? String.fromCodePoint(0xF0084) : String.fromCodePoint(0xF0079)
                font.family: Theme.iconFontFamily
                font.pixelSize: 13
                color: parent.parent.isLow ? Theme.danger : (Battery.charging ? Theme.accentStrong : Theme.textPrimary)
            }

            Text {
                Layout.alignment: Qt.AlignVCenter
                text: Battery.percentage + "%"
                font.family: Theme.iconFontFamily
                font.pixelSize: 11
                font.weight: Font.Medium
                color: parent.parent.isLow ? Theme.danger : Theme.textPrimary
            }
        }

        MouseArea {
            id: batMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.controlCenterClicked()
        }
    }

    // Wi-Fi (icon only in bar; SSID shown in tooltip on hover)
    Rectangle {
        Layout.alignment: Qt.AlignVCenter
        width: 22
        height: 20
        radius: 5
        color: wifiMouse.containsMouse ? Theme.surfaceElevated : "transparent"

        Text {
            anchors.centerIn: parent
            text: Network.wifiEnabled ? String.fromCodePoint(0xF05A9) : String.fromCodePoint(0xF05AA)
            font.family: Theme.iconFontFamily
            font.pixelSize: 13
            color: Network.activeSsid.length > 0 ? Theme.textPrimary : Theme.textSecondary
        }

        MouseArea {
            id: wifiMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.controlCenterClicked()
        }

        ToolTip {
            id: wifiTip
            visible: wifiMouse.containsMouse
            delay: 350
            popupType: Popup.Window
            text: Network.activeSsid.length > 0
                ? Network.activeSsid
                : (Network.wifiEnabled ? "Wi-Fi: Not connected" : "Wi-Fi: Off")

            contentItem: Text {
                text: wifiTip.text
                font.family: Theme.fontFamily
                font.pixelSize: 11
                color: Theme.textPrimary
            }

            background: Rectangle {
                radius: 6
                color: Theme.surfaceElevated
                border.width: 1
                border.color: Theme.borderInactive
            }
        }
    }

    Rectangle {
        Layout.alignment: Qt.AlignVCenter
        width: 1
        height: 12
        color: Theme.borderInactive
    }

    // Clock (monospace tabular digits, click locks screen)
    Rectangle {
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: clockText.implicitWidth + 6
        height: 20
        radius: 5
        color: clockMouse.containsMouse ? Theme.surfaceElevated : "transparent"

        Text {
            id: clockText
            anchors.centerIn: parent
            text: Qt.formatDateTime(clockTimer.now, "HH:mm")
            font.family: Theme.iconFontFamily
            font.pixelSize: 12
            font.weight: Font.DemiBold
            color: Theme.textPrimary
        }

        MouseArea {
            id: clockMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.lockClicked()
        }
    }

    Timer {
        id: clockTimer
        property date now: new Date()
        interval: 15000
        running: true
        repeat: true
        onTriggered: now = new Date()
    }
}
