// SPDX-License-Identifier: MIT
// Root shell UI: tab bar, tiled panes, search bar, command palette, paste
// confirmation, undo-close toast and empty state. All chrome colors come
// from the active theme (AppController theme* properties), so the whole
// window re-skins when the theme (or Omarchy) changes.
import QtQuick
import Prism 1.0

Item {
    id: root
    objectName: "prismShell"
    Accessible.role: Accessible.Application
    Accessible.name: "Prism terminal"
    property var ws: workspace
    // Dialogs and overlays appear only in the window they were opened from.
    readonly property bool ownsOverlay: app.overlayWorkspace === ws
    onOwnsOverlayChanged: searchBar.visible = app.searchOpen && ownsOverlay
    signal closeSearchRequested()

    // Whole-UI scale (appearance.ui_scale): every child is hosted in a
    // container laid out at window-size / scale and then scaled up, so
    // layout, text and hit-testing all follow the factor.
    default property alias content: scaler.data
    property Item scaler: Item {
        id: scaler
        parent: root
        x: 0
        y: 0
        width: root.width / scale
        height: root.height / scale
        scale: app.uiScale
        transformOrigin: Item.TopLeft
    }

    // Window opacity: applied here on platforms without native support
    // (Wayland's QWindow::setOpacity is unsupported and only warns); on
    // X11 the compositor applies it and this stays 1.0 to avoid squaring.
    opacity: app.windowOpacityNative ? 1.0 : app.windowOpacity
    Behavior on opacity {
        NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
    }

    // No opaque fill here: TerminalView paints the (possibly translucent)
    // terminal background, so appearance.background_opacity can show the
    // desktop through with a single alpha layer (no double-blending).
    Rectangle {
        anchors.fill: parent
        color: "transparent"
    }

    Column {
        anchors.fill: parent
        spacing: 0

        TabBar {
            id: tabBar
            objectName: "tabBar"
            width: parent.width
            height: 38
            workspace: root.ws
            onNewTabRequested: root.ws.newTab()
        }

        Item {
            id: contentArea
            width: parent.width
            height: parent.height - tabBar.height
            clip: true

            SplitView {
                id: splitView
                anchors.fill: parent
                workspace: root.ws
            }

            // With no tabs there is no TerminalView to paint the background,
            // and the window itself is transparent.
            Rectangle {
                objectName: "emptyStateBackground"
                anchors.fill: parent
                visible: root.ws ? root.ws.tabCount === 0 : true
                color: Qt.rgba(app.themeBackground.r, app.themeBackground.g,
                               app.themeBackground.b, app.backgroundOpacity)
            }

            // Empty state: shown when the workspace has no tabs at all.
            Item {
                visible: root.ws ? root.ws.tabCount === 0 : true
                anchors.centerIn: parent
                width: 360
                height: 170

                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: -56
                    width: 64
                    height: 64
                    radius: 16
                    color: app.themeSurface
                    border.width: 1
                    border.color: app.themeUiBorder

                    Image {
                        anchors.centerIn: parent
                        width: 40
                        height: 40
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        source: {
                            const bg = app.themeBackground
                            const lum = bg ? (bg.r * 0.2126 + bg.g * 0.7152 + bg.b * 0.0722) : 0
                            return lum > 0.5 ? "qrc:/assets/prism-mark-on-light.png"
                                             : "qrc:/assets/prism-mark-on-dark.png"
                        }
                    }
                }

                Text {
                    objectName: "emptyStateTitle"
                    anchors.top: parent.top
                    anchors.topMargin: 24
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "No terminal open"
                    color: app.themeUiFg
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                }

                Text {
                    objectName: "emptyState"
                    id: emptyHint
                    anchors.top: parent.top
                    anchors.topMargin: 52
                    anchors.horizontalCenter: parent.horizontalCenter
                    color: app.themeUiMuted
                    font.pixelSize: 13
                    text: "Press Ctrl+Shift+T or the + button to open one"
                }

                Row {
                    anchors.top: emptyHint.bottom
                    anchors.topMargin: 16
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8

                    Rectangle {
                        width: shortcutChipLabel.implicitWidth + 16
                        height: 24
                        radius: 6
                        color: app.themeSurface
                        border.width: 1
                        border.color: app.themeUiBorder
                        Text {
                            id: shortcutChipLabel
                            anchors.centerIn: parent
                            text: "Ctrl+Shift+T"
                            color: app.themeUiFg
                            font.family: "monospace"
                            font.pixelSize: 11
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "new tab"
                        color: app.themeUiMuted
                        font.pixelSize: 12
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "\u00b7"
                        color: app.themeUiMuted
                        font.pixelSize: 12
                    }
                    Rectangle {
                        width: paletteChipLabel.implicitWidth + 16
                        height: 24
                        radius: 6
                        color: app.themeSurface
                        border.width: 1
                        border.color: app.themeUiBorder
                        Text {
                            id: paletteChipLabel
                            anchors.centerIn: parent
                            text: "Ctrl+Shift+P"
                            color: app.themeUiFg
                            font.family: "monospace"
                            font.pixelSize: 11
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "commands"
                        color: app.themeUiMuted
                        font.pixelSize: 12
                    }
                }
            }

            // Undo-close toast (grace period managed by Workspace).
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 18
                width: 264
                height: 38
                z: 20
                visible: root.ws ? root.ws.canUndoClosePane : false

                Rectangle {
                    anchors.fill: parent
                    anchors.topMargin: 4
                    radius: 11
                    color: Qt.rgba(0, 0, 0, 0.35)
                }

                Rectangle {
                    id: undoToast
                    objectName: "undoToast"
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: "Pane closed"
                    Accessible.description: "Press Undo to restore the closed pane"
                    anchors.fill: parent
                    opacity: parent.visible ? 1 : 0
                    Behavior on opacity {
                        NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
                    }
                    radius: 11
                    color: app.themeSurface
                    border.color: app.themeUiBorder

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Pane closed"
                        color: app.themeUiFg
                        font.pixelSize: 12
                    }

                    Rectangle {
                        objectName: "undoButton"
                        Accessible.role: Accessible.Button
                        Accessible.name: "Undo close pane"
                        Accessible.focusable: true
                        activeFocusOnTab: true
                        anchors.right: parent.right
                        anchors.rightMargin: 7
                        anchors.verticalCenter: parent.verticalCenter
                        width: 62
                        height: 26
                        radius: 7
                        color: undoMouse.containsMouse ? app.themeAccentTint : app.themeSurfaceHover
                        border.width: activeFocus ? 2 : 1
                        border.color: activeFocus ? app.themeUiAccent : app.themeUiBorder
                        Keys.onReturnPressed: root.ws.undoClosePane()
                        Keys.onEnterPressed: root.ws.undoClosePane()
                        Keys.onSpacePressed: root.ws.undoClosePane()
                        Behavior on color {
                            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "Undo"
                            color: app.themeUiAccent
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }

                        MouseArea {
                            id: undoMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.ws.undoClosePane()
                        }
                    }
                }
            }
        }
    }

    SearchBar {
        id: searchBar
        objectName: "searchBar"
        visible: false
        x: Math.max(8, scaler.width - width - 14)
        y: 48
        workspace: root.ws
        onClosed: app.closeSearch()
    }

    CommandPalette {
        id: palette
        anchors.fill: parent
        appController: app
        visible: app.paletteOpen && root.ownsOverlay
        onCloseRequested: app.closePalette()
    }

    // Dim the terminal behind the paste confirmation so it reads as modal.
    Rectangle {
        anchors.fill: parent
        visible: app.hasPendingPaste && root.ownsOverlay
        color: "#000000"
        opacity: 0.35
        z: 119

        MouseArea { anchors.fill: parent }
    }

    // Multi-line paste confirmation.
    Item {
        anchors.centerIn: parent
        width: 440
        height: 236
        z: 120
        visible: app.hasPendingPaste && root.ownsOverlay

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 6
            radius: 14
            color: Qt.rgba(0, 0, 0, 0.4)
        }

        Rectangle {
            objectName: "pasteConfirm"
            Accessible.role: Accessible.AlertMessage
            Accessible.name: "Paste multiple lines into the terminal?"
            anchors.fill: parent
            opacity: parent.visible ? 1 : 0
            Behavior on opacity {
                NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
            }
            radius: 14
            color: app.themeSurface
            border.color: app.themeUiBorder

            Text {
                anchors.top: parent.top
                anchors.topMargin: 18
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                text: "Paste multiple lines into the terminal?"
                color: app.themeUiFg
                font.pixelSize: 14
                font.weight: Font.DemiBold
            }

            Text {
                anchors.top: parent.top
                anchors.topMargin: 46
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                text: {
                    const n = app.pendingPasteText.split("\n").length
                    return "The clipboard contains " + n + " lines. Pasting may run shell commands."
                }
                textFormat: Text.PlainText
                color: app.themeUiMuted
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }

            // Preview of exactly what is about to be typed into the shell.
            Rectangle {
                objectName: "pastePreview"
                anchors.top: parent.top
                anchors.topMargin: 82
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                height: 90
                radius: 8
                color: Qt.rgba(0, 0, 0, 0.25)
                border.color: app.themeUiBorder
                clip: true

                Text {
                    anchors.fill: parent
                    anchors.margins: 8
                    text: app.pendingPasteText
                    textFormat: Text.PlainText
                    color: app.themeUiFg
                    font.family: "monospace"
                    font.pixelSize: 11
                    maximumLineCount: 5
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                }
            }

            Row {
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                anchors.right: parent.right
                anchors.rightMargin: 18
                spacing: 8

                Rectangle {
                    objectName: "pasteCancel"
                    Accessible.role: Accessible.Button
                    Accessible.name: "Cancel paste"
                    Accessible.focusable: true
                    activeFocusOnTab: true
                    width: 78
                    height: 30
                    radius: 8
                    color: pasteCancelMouse.containsMouse ? app.themeSurfaceHover : "transparent"
                    border.width: activeFocus ? 2 : 1
                    border.color: activeFocus ? app.themeUiAccent : app.themeUiBorder
                    Keys.onReturnPressed: app.rejectPendingPaste()
                    Keys.onEnterPressed: app.rejectPendingPaste()
                    Keys.onSpacePressed: app.rejectPendingPaste()
                    Behavior on color {
                        ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                    }

                    Text {
                        anchors.centerIn: parent
                        text: "Cancel"
                        color: app.themeUiFg
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: pasteCancelMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: app.rejectPendingPaste()
                    }
                }

                Rectangle {
                    objectName: "pasteAccept"
                    Accessible.role: Accessible.Button
                    Accessible.name: "Paste multiple lines"
                    Accessible.focusable: true
                    activeFocusOnTab: true
                    width: 78
                    height: 30
                    radius: 8
                    color: pasteAcceptMouse.containsMouse ? Qt.lighter(app.themeUiAccent, 1.15) : app.themeUiAccent
                    border.width: activeFocus ? 2 : 1
                    border.color: activeFocus ? app.themeUiFg : app.themeUiAccent
                    Keys.onReturnPressed: app.acceptPendingPaste()
                    Keys.onEnterPressed: app.acceptPendingPaste()
                    Keys.onSpacePressed: app.acceptPendingPaste()
                    Behavior on color {
                        ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                    }

                    Text {
                        anchors.centerIn: parent
                        text: "Paste"
                        color: app.themeBackground
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        id: pasteAcceptMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: app.acceptPendingPaste()
                    }
                }
            }
        }
    }

    SerialDialog {
        id: serialDialog
        anchors.fill: parent
        appController: app
        visible: app.serialDialogOpen && root.ownsOverlay
    }

    SshDialog {
        anchors.fill: parent
        appController: app
        visible: app.sshDialogOpen && root.ownsOverlay
    }

    SettingsPanel {
        id: settingsPanel
        anchors.fill: parent
        visible: app.settingsOpen && root.ownsOverlay
        settingsController: app.settings
        onCloseRequested: app.closeSettings()
    }

    Connections {
        target: app
        function onSearchOpenChanged() {
            searchBar.visible = app.searchOpen && root.ownsOverlay
        }
    }

    Connections {
        target: app
        function onWindowCloseRequested() {
            if (app.currentWorkspace === root.ws && root.Window.window) root.Window.window.close()
        }
    }
}
