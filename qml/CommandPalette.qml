// SPDX-License-Identifier: MIT
// Fuzzy command palette overlay (T3.3): theme-aware floating card with
// search input, keyboard hints and shortcut chips.
import QtQuick
import Prism 1.0

Item {
    id: root
    objectName: "commandPalette"
    property var appController
    signal closeRequested()
    visible: false
    z: 100
    opacity: 0
    Accessible.role: Accessible.Dialog
    Accessible.name: "Command palette"
    Accessible.description: "Search and run Prism commands"

    states: State {
        name: "open"
        when: root.visible
        PropertyChanges { target: root; opacity: 1 }
    }
    transitions: Transition {
        NumberAnimation { property: "opacity"; duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
    }

    Rectangle {
        Accessible.ignored: true
        anchors.fill: parent
        color: "#000000"
        opacity: 0.45
    }

    MouseArea {
        anchors.fill: parent
        onClicked: root.closeRequested()
    }

    Item {
        width: Math.min(parent.width - 40, 580)
        height: Math.min(parent.height - 80, 440)
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 56
        z: 2

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 6
            radius: 14
            color: Qt.rgba(0, 0, 0, 0.45)
        }

        Rectangle {
            id: card
            anchors.fill: parent
            clip: true
            color: app.themeSurface
            border.color: app.themeUiBorder
            radius: 14

            // Swallow clicks inside the card.
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
            }

            Rectangle {
                id: inputBox
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 12
                height: 38
                color: app.themeBackground
                radius: 9
                border.width: input.activeFocus ? 2 : 1
                border.color: input.activeFocus ? app.themeUiAccent : app.themeUiBorder
                Behavior on border.color {
                    ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 11
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u2315"
                    color: app.themeUiMuted
                    font.pixelSize: 16
                }

                Text {
                    visible: input.text.length === 0
                    anchors.left: parent.left
                    anchors.leftMargin: 36
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Type a command\u2026"
                    color: app.themeUiMuted
                    font.pixelSize: 14
                }

                TextInput {
                    id: input
                    objectName: "paletteInput"
                    Accessible.role: Accessible.EditableText
                    Accessible.name: "Search commands"
                    Accessible.description: "Type to filter commands, arrow keys to move, Enter to run, Escape to close"
                    anchors.fill: parent
                    anchors.leftMargin: 36
                    anchors.rightMargin: 10
                    verticalAlignment: TextInput.AlignVCenter
                    color: app.themeUiFg
                    font.pixelSize: 14
                    clip: true
                    selectByMouse: true

                    onTextChanged: root.refresh()
                    Keys.onDownPressed: root.move(1)
                    Keys.onUpPressed: root.move(-1)
                    Keys.onReturnPressed: root.runCurrent()
                    Keys.onEnterPressed: root.runCurrent()
                    Keys.onEscapePressed: root.closeRequested()
                }
            }

            ListView {
                id: results
                objectName: "paletteResults"
                Accessible.role: Accessible.List
                Accessible.name: "Matching commands"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: inputBox.bottom
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 34
                anchors.margins: 8
                clip: true
                model: []
                currentIndex: -1

                delegate: Rectangle {
                    width: results.width
                    height: 36
                    radius: 8
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.title
                    Accessible.description: modelData.category + (modelData.shortcut ? ", shortcut " + modelData.shortcut : "")
                    Accessible.focusable: true
                    color: ListView.isCurrentItem ? app.themeAccentTint : (delegateMouse.containsMouse ? app.themeSurfaceHover : "transparent")
                    border.width: ListView.isCurrentItem ? 1 : 0
                    border.color: Qt.rgba(app.themeUiAccent.r, app.themeUiAccent.g, app.themeUiAccent.b, 0.45)
                    Behavior on color {
                        ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                    }

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: shortcutChip.visible ? shortcutChip.left : parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.title
                        color: ListView.isCurrentItem ? app.themeUiFg : app.themeUiMuted
                        font.pixelSize: 13
                        font.weight: ListView.isCurrentItem ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                    }

                    Text {
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !modelData.shortcut
                        text: modelData.category
                        color: app.themeUiMuted
                        font.pixelSize: 11
                    }

                    Rectangle {
                        id: shortcutChip
                        visible: !!modelData.shortcut
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        width: shortcutLabel.implicitWidth + 14
                        height: 20
                        radius: 5
                        color: app.themeBackground
                        border.color: app.themeUiBorder

                        Text {
                            id: shortcutLabel
                            anchors.centerIn: parent
                            text: modelData.shortcut ? modelData.shortcut : ""
                            color: app.themeUiAccent
                            font.family: "monospace"
                            font.pixelSize: 10
                        }
                    }

                    MouseArea {
                        id: delegateMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            results.currentIndex = index
                            root.runCurrent()
                        }
                    }
                }
            }

            Text {
                visible: results.count === 0
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: inputBox.bottom
                anchors.topMargin: 28
                text: input.text.length > 0 ? "No matching commands" : "Type to search commands"
                color: app.themeUiMuted
                font.pixelSize: 13
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                text: "\u2191\u2193 navigate   \u21b5 run   esc close"
                color: app.themeUiMuted
                font.pixelSize: 10
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 30
                height: 1
                color: Qt.rgba(app.themeUiBorder.r, app.themeUiBorder.g, app.themeUiBorder.b, 0.6)
            }
        }
    }

    onVisibleChanged: {
        if (visible) {
            input.text = ""
            refresh()
            input.forceActiveFocus()
        } else {
            input.focus = false
        }
    }

    function refresh() {
        if (!root.appController) return
        const items = root.appController.filterCommands(input.text)
        results.model = items
        results.currentIndex = items.length > 0 ? 0 : -1
    }

    function move(delta) {
        const n = results.count
        if (n === 0) return
        results.currentIndex = (results.currentIndex + delta + n) % n
    }

    function runCurrent() {
        const items = results.model
        if (results.currentIndex < 0 || results.currentIndex >= items.length) return
        const id = items[results.currentIndex].id
        root.appController.executeCommand(id)
        root.closeRequested()
    }
}
