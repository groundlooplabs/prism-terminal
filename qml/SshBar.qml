// SPDX-License-Identifier: MIT
// Status bar under an ssh pane. It states where the pane really leads (the
// server controls the title, not this) and whether the agent is forwarded.
import QtQuick
import Prism 1.0
import "settings/controls"

Rectangle {
    id: bar
    property var session
    readonly property bool connected: !!session && session.running
    height: 28
    color: app.themeChromeBg
    palette.button: app.themeSurface
    palette.buttonText: app.themeUiFg
    palette.alternateBase: app.themeSurfaceHover
    palette.highlight: app.themeUiAccent
    palette.mid: app.themeUiBorder
    Accessible.role: Accessible.StatusBar
    Accessible.name: label.text

    Rectangle {
        id: dot
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 7
        height: 7
        radius: 4
        color: bar.connected ? app.themeUiSuccess : app.themeUiError
    }
    Text {
        id: label
        objectName: "sshStatus"
        anchors.left: dot.right
        anchors.leftMargin: 8
        anchors.right: agent.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        // ssh may still be authenticating, so this does not claim "connected".
        text: (bar.connected ? "SSH" : "SSH closed") + "  \u00b7  "
              + (bar.session ? bar.session.sshSummary : "")
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        color: app.themeUiMuted
        font.pixelSize: 11
    }
    Text {
        id: agent
        objectName: "sshAgentNotice"
        anchors.right: toggle.left
        anchors.rightMargin: visible ? 10 : 0
        anchors.verticalCenter: parent.verticalCenter
        visible: !!bar.session && bar.session.agentForwarded
        width: visible ? implicitWidth : 0
        text: "Agent forwarded"
        color: app.themeUiWarning
        font.pixelSize: 11
    }
    PButton {
        id: toggle
        objectName: "sshToggle"
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        implicitHeight: 20
        topPadding: 0
        bottomPadding: 0
        font.pixelSize: 11
        focusPolicy: Qt.NoFocus
        text: bar.connected ? "Disconnect" : "Reconnect"
        onClicked: bar.session.toggleConnection()
    }
}
