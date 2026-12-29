// SPDX-License-Identifier: MIT
// Status bar under a serial pane: connection state, line settings and the
// break / disconnect / reconnect actions.
import QtQuick
import Prism 1.0

Rectangle {
    id: bar
    property var session
    readonly property bool connected: !!session && session.running
    readonly property bool waiting: !!session && session.waiting
    height: 28
    color: app.themeChromeBg
    Accessible.role: Accessible.StatusBar
    Accessible.name: label.text

    component Action: Rectangle {
        id: action
        property string text
        signal triggered()
        width: actionLabel.implicitWidth + 16
        height: 20
        radius: 6
        color: actionMouse.containsMouse ? app.themeSurfaceHover : "transparent"
        border.color: app.themeUiBorder
        Accessible.role: Accessible.Button
        Accessible.name: text
        Text {
            id: actionLabel
            anchors.centerIn: parent
            text: action.text
            color: app.themeUiFg
            font.pixelSize: 11
        }
        MouseArea {
            id: actionMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: action.triggered()
        }
    }

    Rectangle {
        id: dot
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 7
        height: 7
        radius: 4
        color: bar.connected ? app.themeUiSuccess : (bar.waiting ? app.themeUiWarning : app.themeUiError)
    }
    Text {
        id: label
        objectName: "serialStatus"
        anchors.left: dot.right
        anchors.leftMargin: 8
        anchors.right: actions.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        text: (bar.connected ? "Connected" : (bar.waiting ? "Waiting for device" : "Disconnected"))
              + "  \u00b7  " + (bar.session ? bar.session.serialSummary : "")
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: app.themeUiMuted
        font.pixelSize: 11
    }
    Row {
        id: actions
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        Action {
            objectName: "serialBreak"
            visible: bar.connected
            text: "Send break"
            onTriggered: bar.session.sendBreak()
        }
        Action {
            objectName: "serialToggle"
            text: bar.connected ? "Disconnect" : (bar.waiting ? "Stop" : "Reconnect")
            onTriggered: bar.session.toggleConnection()
        }
    }
}
