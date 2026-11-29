import QtQuick
import QtQuick.Layouts
import org.kde.layershell 1.0 as LayerShell

Window {
    id: barWin
    required property var targetScreen
    signal toggleLauncher()
    signal toggleControlCenter()
    signal requestScreenshot()
    signal requestLock()

    readonly property int zoneHeight: 26
    readonly property int zoneRadius: 7

    screen: targetScreen
    visible: false
    color: "transparent"
    width: targetScreen ? targetScreen.width : 1280
    height: Theme.barFloating ? (Theme.barHeight + 10) : Theme.barHeight

    LayerShell.Window.screen: targetScreen
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.layer: LayerShell.Window.LayerTop
    LayerShell.Window.exclusionZone: Theme.barFloating ? (Theme.barHeight + 8) : Theme.barHeight
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone
    LayerShell.Window.scope: "lightwm-bar"

    Component.onCompleted: visible = true

    Rectangle {
        id: barRoot
        anchors.fill: parent
        anchors.topMargin: Theme.barFloating ? 8 : 0
        anchors.bottomMargin: Theme.barFloating ? 2 : 0
        anchors.leftMargin: Theme.barFloating ? 12 : 0
        anchors.rightMargin: Theme.barFloating ? 12 : 0
        radius: Theme.barFloating ? Math.min(Theme.radius, 12) : 0
        color: Qt.rgba(Theme.background.r, Theme.background.g, Theme.background.b, 0.95)
        border.width: Theme.barFloating ? 1 : 0
        border.color: Theme.outlineVariant

        // Subtle 1px bottom border matching SettingsWindow borders (docked mode)
        Rectangle {
            visible: !Theme.barFloating
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.outlineVariant
        }

        // Left zone: Apps launcher + Workspaces 1-9
        Rectangle {
            id: leftZone
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: Theme.barFloating ? 0 : -0.5
            height: barWin.zoneHeight
            implicitWidth: leftRow.implicitWidth + 8
            radius: barWin.zoneRadius
            color: Theme.surfaceContainer
            border.width: 1
            border.color: Theme.outlineVariant

            RowLayout {
                id: leftRow
                anchors.centerIn: parent
                spacing: 6

                Rectangle {
                    id: appsBtn
                    Layout.alignment: Qt.AlignVCenter
                    implicitWidth: appsRow.implicitWidth + 12
                    height: 20
                    radius: 5
                    color: appsMouse.containsMouse ? Theme.surfaceElevated : "transparent"

                    RowLayout {
                        id: appsRow
                        anchors.centerIn: parent
                        spacing: 5

                        Text {
                            Layout.alignment: Qt.AlignVCenter
                            text: String.fromCodePoint(0xF003B)
                            font.family: Theme.iconFontFamily
                            font.pixelSize: 13
                            color: Theme.accentStrong
                        }

                        Text {
                            Layout.alignment: Qt.AlignVCenter
                            text: "Apps"
                            font.family: Theme.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: Theme.textPrimary
                        }
                    }

                    MouseArea {
                        id: appsMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: barWin.toggleLauncher()
                    }
                }

                Rectangle {
                    Layout.alignment: Qt.AlignVCenter
                    width: 1
                    height: 14
                    color: Theme.borderInactive
                }

                WorkspacesWidget {
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }

        // Center zone: Active window title (clean, no background noise)
        Text {
            id: titleText
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: Theme.barFloating ? 0 : -0.5
            width: Math.min(implicitWidth, Math.max(0, barRoot.width - leftZone.width - rightZone.width - 48))
            visible: width > 24
            text: Wm.activeTitle.length > 0 ? Wm.activeTitle : "LightWM"
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            font.family: Theme.fontFamily
            font.pixelSize: 12
            font.weight: Font.Medium
            color: Wm.activeTitle.length > 0 ? Theme.textPrimary : Theme.textSecondary
        }

        // Right zone: Unified system tray + status capsule
        Rectangle {
            id: rightZone
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: Theme.barFloating ? 0 : -0.5
            height: barWin.zoneHeight
            implicitWidth: rightRow.implicitWidth + 16
            radius: barWin.zoneRadius
            color: Theme.surfaceContainer
            border.width: 1
            border.color: Theme.outlineVariant

            RowLayout {
                id: rightRow
                anchors.centerIn: parent
                spacing: 8

                TrayWidget {
                    Layout.alignment: Qt.AlignVCenter
                }

                Rectangle {
                    Layout.alignment: Qt.AlignVCenter
                    visible: Tray.items.length > 0
                    width: 1
                    height: 14
                    color: Theme.borderInactive
                }

                StatusCluster {
                    Layout.alignment: Qt.AlignVCenter
                    onControlCenterClicked: barWin.toggleControlCenter()
                    onLockClicked: barWin.requestLock()
                }
            }
        }
    }
}
