// SPDX-License-Identifier: MIT
// SSH connection manager: saved connections and ~/.ssh/config hosts on the
// left, the details on the right. There is deliberately no password field:
// ssh asks in the terminal, and Prism never stores a secret.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Prism 1.0
import "settings/controls"

Item {
    id: root
    objectName: "sshDialog"
    property var appController
    property var connections: []
    readonly property var shown: {
        const q = filterField.text.trim().toLowerCase()
        return connections.filter(c => q.length === 0
            || c.name.toLowerCase().includes(q) || c.target.toLowerCase().includes(q))
    }
    /// Name of the saved entry being edited; empty for a new connection.
    property string editing: ""
    property bool fromConfig: false
    property string error: ""
    property bool confirmingDelete: false
    visible: false
    z: 110
    Accessible.role: Accessible.Dialog
    Accessible.name: "SSH connections"

    function reload() {
        connections = appController.sshConnections()
    }

    function show(c) {
        editing = c && !c.fromConfig ? c.name : ""
        fromConfig = !!c && c.fromConfig
        nameField.text = c ? c.name : ""
        hostField.text = c ? c.host : ""
        userField.text = c ? c.user : ""
        portField.text = c && c.port > 0 ? String(c.port) : ""
        identityField.text = c ? c.identity : ""
        jumpField.text = c ? c.jump : ""
        agentCheck.checked = !!c && c.forwardAgent
        clipboardCheck.checked = !!c && c.remoteClipboard
        confirmingDelete = false
        error = ""
    }

    function values() {
        return {
            name: nameField.text, host: hostField.text, user: userField.text,
            port: portField.text, identity: identityField.text, jump: jumpField.text,
            forwardAgent: agentCheck.checked, remoteClipboard: clipboardCheck.checked,
            fromConfig: fromConfig
        }
    }

    function select(index) {
        if (index < 0 || index >= shown.length) return
        list.currentIndex = index
        show(shown[index])
    }

    function connectNow() {
        error = appController.connectSsh(values())
    }

    function save() {
        const name = nameField.text.trim() || hostField.text.trim().slice(0, 64)
        const failure = appController.saveSshConnection(values(), editing)
        error = failure
        if (failure.length > 0) return
        filterField.text = ""
        reload()
        select(shown.findIndex(c => !c.fromConfig && c.name === name))
    }

    function remove() {
        if (!confirmingDelete) {
            confirmingDelete = true
            return
        }
        const failure = appController.deleteSshConnection(editing)
        if (failure.length === 0) {
            reload()
            list.currentIndex = -1
            show(null)
        }
        error = failure
    }

    onVisibleChanged: {
        if (visible) {
            filterField.text = ""
            reload()
            show(null)
            if (shown.length > 0) select(0)
            else list.currentIndex = -1
            error = appController.sshStoreError()
            Qt.callLater(() => (shown.length > 0 ? filterField : hostField).forceActiveFocus())
        } else {
            connections = []
            show(null)
        }
    }

    // Enter connects, except on the other buttons, which keep their own action.
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: root.visible
        onActivated: {
            if (cancelButton.activeFocus) root.appController.closeSshDialog()
            else if (saveButton.activeFocus) root.save()
            else if (deleteButton.activeFocus) root.remove()
            else if (newButton.activeFocus) newButton.clicked()
            else root.connectNow()
        }
    }

    Rectangle {
        Accessible.ignored: true
        anchors.fill: parent
        color: "#000000"
        opacity: 0.45
    }
    MouseArea {
        anchors.fill: parent
        onClicked: root.appController.closeSshDialog()
        onWheel: wheel => wheel.accepted = true
    }

    Rectangle {
        objectName: "sshCard"
        anchors.centerIn: parent
        width: Math.min(parent.width - 24, 720)
        height: Math.min(parent.height - 24, form.implicitHeight + 36)
        radius: 14
        color: app.themeSurface
        border.color: app.themeUiBorder
        clip: true

        MouseArea { anchors.fill: parent }

        // Controls inherit their palette from the nearest Control ancestor.
        Control {
            anchors.fill: parent
            padding: 18
            palette.windowText: app.themeUiFg
            palette.text: app.themeUiFg
            palette.base: app.themeBackground
            palette.alternateBase: app.themeSurfaceHover
            palette.window: app.themeSurface
            palette.highlight: app.themeUiAccent
            palette.highlightedText: app.themeBackground
            palette.button: app.themeSurface
            palette.buttonText: app.themeUiFg
            palette.mid: app.themeUiBorder
            palette.dark: app.themeUiBorder

            contentItem: RowLayout {
                spacing: 16

                ColumnLayout {
                    Layout.preferredWidth: 220
                    Layout.maximumWidth: 220
                    Layout.fillHeight: true
                    spacing: 8

                    Text {
                        text: "SSH connections"
                        color: app.themeUiFg
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    PField {
                        id: filterField
                        objectName: "sshFilter"
                        Accessible.name: "Filter connections"
                        Layout.fillWidth: true
                        placeholderText: "Filter"
                        onTextEdited: root.select(0)
                        Keys.onDownPressed: root.select(list.currentIndex + 1)
                        Keys.onUpPressed: root.select(list.currentIndex - 1)
                    }
                    ListView {
                        id: list
                        objectName: "sshList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: root.shown
                        currentIndex: -1
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            width: list.width
                            height: 38
                            radius: 8
                            color: ListView.isCurrentItem ? app.themeAccentTint
                                 : (rowMouse.containsMouse ? app.themeSurfaceHover : "transparent")
                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.name
                            Column {
                                anchors.fill: parent
                                anchors.margins: 5
                                anchors.leftMargin: 9
                                Text {
                                    width: parent.width
                                    text: row.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: app.themeUiFg
                                    font.pixelSize: 12
                                }
                                Text {
                                    width: parent.width
                                    text: row.modelData.fromConfig ? "~/.ssh/config" : row.modelData.target
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    color: app.themeUiMuted
                                    font.pixelSize: 10
                                }
                            }
                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.select(row.index)
                                onDoubleClicked: { root.select(row.index); root.connectNow() }
                            }
                        }
                    }
                    PButton {
                        id: newButton
                        objectName: "sshNew"
                        text: "New connection"
                        Layout.fillWidth: true
                        onClicked: {
                            list.currentIndex = -1
                            root.show(null)
                            hostField.forceActiveFocus()
                        }
                    }
                }

                // Scrolls when the window is too short for the whole form.
                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentHeight: form.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    ColumnLayout {
                        id: form
                        width: parent.width
                        spacing: 8

                        component Caption: Text {
                            color: app.themeUiMuted
                            font.pixelSize: 11
                        }
                        component Field: PField {
                            Layout.fillWidth: true
                            readOnly: root.fromConfig
                            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                        }

                        Caption {
                            Layout.fillWidth: true
                            visible: root.fromConfig
                            text: "Defined in ~/.ssh/config, which sets everything for this host."
                            wrapMode: Text.WordWrap
                        }
                        Caption { text: "Name" }
                        Field { id: nameField; objectName: "sshName"; Accessible.name: "Name"; placeholderText: "Same as host" }
                        Caption { text: "Host" }
                        Field { id: hostField; objectName: "sshHost"; Accessible.name: "Host"; placeholderText: "example.com" }

                        RowLayout {
                            spacing: 10
                            ColumnLayout {
                                Caption { text: "User" }
                                Field { id: userField; objectName: "sshUser"; Accessible.name: "User" }
                            }
                            ColumnLayout {
                                Layout.maximumWidth: 90
                                Caption { text: "Port" }
                                Field {
                                    id: portField
                                    objectName: "sshPort"
                                    Accessible.name: "Port"
                                    placeholderText: "22"
                                    validator: IntValidator { bottom: 1; top: 65535 }
                                }
                            }
                        }
                        Caption { text: "Key file (path)" }
                        Field { id: identityField; objectName: "sshIdentity"; Accessible.name: "Key file path"; placeholderText: "~/.ssh/id_ed25519" }
                        Caption { text: "Jump host" }
                        Field { id: jumpField; objectName: "sshJump"; Accessible.name: "Jump host"; placeholderText: "user@bastion:22" }

                        PCheck {
                            id: agentCheck
                            objectName: "sshForwardAgent"
                            text: "Forward SSH agent"
                            enabled: !root.fromConfig
                        }
                        Caption {
                            Layout.fillWidth: true
                            visible: agentCheck.checked
                            text: "Administrators of this server can use your keys while you are connected."
                            color: app.themeUiWarning
                            wrapMode: Text.WordWrap
                        }
                        PCheck {
                            id: clipboardCheck
                            objectName: "sshRemoteClipboard"
                            text: "Let the server set my clipboard"
                            enabled: !root.fromConfig
                        }

                        Text {
                            objectName: "sshError"
                            Accessible.role: Accessible.AlertMessage
                            Accessible.name: text
                            Layout.fillWidth: true
                            visible: root.error.length > 0
                            text: root.error
                            textFormat: Text.PlainText
                            color: app.themeUiError
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Caption {
                            Layout.fillWidth: true
                            text: "Passwords are never saved; ssh asks for them in the terminal."
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            spacing: 8
                            PButton {
                                id: deleteButton
                                objectName: "sshDelete"
                                visible: root.editing.length > 0
                                text: root.confirmingDelete ? "Confirm delete" : "Delete"
                                onClicked: root.remove()
                            }
                            Item { Layout.fillWidth: true }
                            PButton {
                                id: cancelButton
                                objectName: "sshCancel"
                                text: "Cancel"
                                onClicked: root.appController.closeSshDialog()
                            }
                            PButton {
                                id: saveButton
                                objectName: "sshSave"
                                visible: !root.fromConfig
                                text: "Save"
                                onClicked: root.save()
                            }
                            PButton {
                                objectName: "sshConnect"
                                text: "Connect"
                                primary: true
                                onClicked: root.connectNow()
                            }
                        }
                    }
                }
            }
        }
    }
}
