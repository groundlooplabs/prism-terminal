// SPDX-License-Identifier: MIT
// Tab strip: floating pill tabs (activate, close by button or middle click,
// rename by double click, drag-to-reorder, bell badge, overflow via horizontal scrolling), a
// new-tab button and quick actions for the command palette and settings.
// Colors come from the active theme via AppController.
import QtQuick
import Prism 1.0

Item {
    id: root
    objectName: "tabBar"
    property var workspace
    property real tabWidth: 168
    height: 38
    signal newTabRequested()
    Accessible.role: Accessible.PageTabList
    Accessible.name: "Tabs"
    Accessible.description: "Terminal tabs"

    Rectangle {
        anchors.fill: parent
        color: app.themeChromeBg
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") }
        }
    }
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Qt.rgba(app.themeUiBorder.r, app.themeUiBorder.g, app.themeUiBorder.b, 0.55)
    }

    ListView {
        id: strip
        objectName: "tabStrip"
        anchors.left: parent.left
        anchors.leftMargin: 8
        // Hugs the tabs so the "+" button sits right after the last one;
        // once they overflow the strip fills the space left of the buttons.
        width: Math.max(0, Math.min(contentWidth, paletteButton.x - 2 - newTabButton.width - 2 - x))
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        orientation: ListView.Horizontal
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: false
        model: root.workspace ? root.workspace.tabsModel : null

        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
        }
        remove: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("exit") }
        }
        displaced: Transition {
            NumberAnimation { property: "x"; duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }

        delegate: Item {
            id: tab
            objectName: "tab_" + model.index
            width: root.tabWidth
            height: root.height
            Accessible.role: Accessible.PageTab
            Accessible.name: model.title.length > 0 ? model.title : "Terminal"
            Accessible.description: (model.active ? "Active tab, " : "Tab, ") + (model.index + 1) + " of " + (root.workspace ? root.workspace.tabCount : 0) + (model.bell ? ", bell" : "")
            Accessible.checkable: true
            Accessible.checked: model.active
            Accessible.focusable: true
            activeFocusOnTab: true
            Keys.onReturnPressed: root.workspace.setActiveTab(model.index)
            Keys.onEnterPressed: root.workspace.setActiveTab(model.index)

            Rectangle {
                id: pill
                anchors.fill: parent
                anchors.leftMargin: 2
                anchors.rightMargin: 2
                anchors.topMargin: 5
                anchors.bottomMargin: 5
                radius: 8
                color: model.active ? app.themeBackground : (tabMouse.containsMouse ? app.themeSurfaceHover : "transparent")
                border.width: model.active || tab.activeFocus ? 1 : 0
                border.color: tab.activeFocus ? app.themeUiAccent : Qt.rgba(app.themeUiBorder.r, app.themeUiBorder.g, app.themeUiBorder.b, 0.7)
                Behavior on color {
                    ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                }

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u203a"
                    color: model.active ? app.themeUiAccent : app.themeUiMuted
                    font.family: "monospace"
                    font.pixelSize: 14
                    font.bold: true
                }

                Text {
                    id: titleText
                    anchors.left: parent.left
                    anchors.leftMargin: 24
                    anchors.right: closeButton.left
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    text: model.title
                    // Titles come from the program (or a remote host over ssh):
                    // never interpret them as rich text.
                    textFormat: Text.PlainText
                    color: model.active ? app.themeUiFg : app.themeUiMuted
                    font.pixelSize: 12
                    font.weight: model.active ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                }

                Rectangle {
                    objectName: "tabBell_" + model.index
                    opacity: model.bell ? 1 : 0
                    Accessible.role: Accessible.Indicator
                    Accessible.name: "New output"
                    Accessible.ignored: !model.bell
                    anchors.right: closeButton.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: 7
                    height: 7
                    radius: 4
                    color: app.themeUiWarning
                    Behavior on opacity {
                        NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                    }
                }

                Rectangle {
                    objectName: "tabIndicator_" + model.index
                    opacity: model.active ? 1 : 0
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 3
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 26
                    height: 3
                    radius: 2
                    color: app.themeUiAccent
                    Behavior on opacity {
                        NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                    }
                }

                MouseArea {
                    id: closeButton
                    objectName: "tabClose_" + model.index
                    Accessible.role: Accessible.Button
                    Accessible.name: "Close tab " + (model.title.length > 0 ? model.title : "Terminal")
                    Accessible.description: "Close this tab"
                    anchors.right: parent.right
                    anchors.rightMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    width: 20
                    height: 20
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    opacity: model.active || containsMouse || tabMouse.containsMouse ? 1 : 0.35
                    onClicked: root.workspace.closeTab(model.index)

                    Rectangle {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        radius: 5
                        color: closeButton.containsMouse ? app.themeSurfaceHover : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "\u00d7"
                            color: closeButton.containsMouse ? app.themeUiFg : app.themeUiMuted
                            font.pixelSize: 13
                        }
                    }
                }

                MouseArea {
                    id: tabMouse
                    anchors.left: parent.left
                    anchors.right: closeButton.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    cursorShape: Qt.PointingHandCursor

                    onPressed: function (mouse) {
                        root.workspace.setActiveTab(model.index)
                    }
                    onReleased: function (mouse) {
                        const p = mapToItem(strip, mouse.x, mouse.y)
                        const dropIndex = Math.max(0, Math.min(root.workspace.tabCount - 1,
                                                                Math.floor(p.x / root.tabWidth)))
                        if (dropIndex !== model.index) {
                            root.workspace.moveTab(model.index, dropIndex)
                        }
                    }
                    onDoubleClicked: function () {
                        renameInput.text = model.title
                        renameInput.visible = true
                        renameInput.forceActiveFocus()
                        renameInput.selectAll()
                    }
                }

                // Middle click anywhere on the tab closes it. Other buttons fall
                // through to the areas underneath.
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.MiddleButton
                    z: 3
                    onClicked: root.workspace.closeTab(model.index)
                }

                Rectangle {
                    visible: renameInput.visible
                    anchors.fill: parent
                    anchors.margins: 2
                    radius: 6
                    color: app.themeBackground
                    border.color: app.themeUiAccent
                    z: 4

                    TextInput {
                        id: renameInput
                        objectName: "tabRename_" + model.index
                        Accessible.role: Accessible.EditableText
                        Accessible.name: "Rename tab"
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        verticalAlignment: TextInput.AlignVCenter
                        color: app.themeUiFg
                        font.pixelSize: 12
                        clip: true
                        visible: false

                        function commit() {
                            if (!visible) return
                            root.workspace.renameTab(model.index, text)
                            visible = false
                            focus = false
                        }

                        onVisibleChanged: {
                            if (!visible) {
                                root.workspace.renameTab(model.index, text)
                                focus = false
                            }
                        }
                        Keys.onReturnPressed: function () {
                            root.workspace.renameTab(model.index, text)
                            visible = false
                            focus = false
                        }
                        Keys.onEnterPressed: function () {
                            root.workspace.renameTab(model.index, text)
                            visible = false
                            focus = false
                        }
                        Keys.onEscapePressed: function () {
                            visible = false
                            focus = false
                        }
                    }
                }
            }
        }
    }

    // New-tab button sits right after the tab strip (anchored cluster).
    Rectangle {
        id: newTabButton
        objectName: "newTabButton"
        Accessible.role: Accessible.Button
        Accessible.name: "New tab"
        Accessible.description: "Create a new terminal tab"
        Accessible.focusable: true
        activeFocusOnTab: true
        x: strip.x + strip.width + 2
        anchors.verticalCenter: parent.verticalCenter
        width: 28
        height: 28
        radius: 8
        color: newTabMouse.containsMouse ? app.themeSurfaceHover : "transparent"
        border.width: activeFocus ? 1 : 0
        border.color: app.themeUiAccent
        Keys.onReturnPressed: root.newTabRequested()
        Keys.onEnterPressed: root.newTabRequested()
        Keys.onSpacePressed: root.newTabRequested()
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }

        Text {
            anchors.centerIn: parent
            text: "+"
            color: newTabButton.activeFocus ? app.themeUiAccent : app.themeUiFg
            font.pixelSize: 17
        }

        MouseArea {
            id: newTabMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.newTabRequested()
        }
    }

    Rectangle {
        id: paletteButton
        objectName: "paletteButton"
        Accessible.role: Accessible.Button
        Accessible.name: "Command palette"
        Accessible.description: "Open the command palette"
        Accessible.focusable: true
        activeFocusOnTab: true
        anchors.right: tabSettingsButton.left
        anchors.rightMargin: 2
        anchors.verticalCenter: parent.verticalCenter
        width: 28
        height: 28
        radius: 8
        color: paletteMouse.containsMouse ? app.themeSurfaceHover : "transparent"
        border.width: activeFocus ? 1 : 0
        border.color: app.themeUiAccent
        Keys.onReturnPressed: app.openPalette()
        Keys.onEnterPressed: app.openPalette()
        Keys.onSpacePressed: app.openPalette()
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }

        Text {
            anchors.centerIn: parent
            text: "\u2315"
            color: paletteButton.activeFocus ? app.themeUiAccent : (paletteMouse.containsMouse ? app.themeUiFg : app.themeUiMuted)
            font.pixelSize: 15
        }

        MouseArea {
            id: paletteMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: app.openPalette()
        }
    }

    Rectangle {
        id: tabSettingsButton
        objectName: "tabSettingsButton"
        Accessible.role: Accessible.Button
        Accessible.name: "Settings"
        Accessible.description: "Open Prism settings"
        Accessible.focusable: true
        activeFocusOnTab: true
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 28
        height: 28
        radius: 8
        color: settingsMouse.containsMouse ? app.themeSurfaceHover : "transparent"
        border.width: activeFocus ? 1 : 0
        border.color: app.themeUiAccent
        Keys.onReturnPressed: app.openSettings()
        Keys.onEnterPressed: app.openSettings()
        Keys.onSpacePressed: app.openSettings()
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }

        Text {
            anchors.centerIn: parent
            text: "\u2699"
            color: tabSettingsButton.activeFocus ? app.themeUiAccent : (settingsMouse.containsMouse ? app.themeUiFg : app.themeUiMuted)
            font.pixelSize: 15
        }

        MouseArea {
            id: settingsMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: app.openSettings()
        }
    }

    MouseArea {
        anchors.left: parent.left
        anchors.right: paletteButton.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        acceptedButtons: Qt.NoButton
        z: -1
        onWheel: function (wheel) {
            const maxX = Math.max(0, strip.contentWidth - strip.width)
            strip.contentX = Math.max(0, Math.min(maxX, strip.contentX - wheel.angleDelta.y / 2))
        }
    }
}
