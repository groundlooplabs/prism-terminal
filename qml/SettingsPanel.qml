// SPDX-License-Identifier: MIT
import QtQuick
import Prism 1.0
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    objectName: "settingsPanel"
    property var settingsController
    property string currentPage: "appearance"
    signal closeRequested()
    visible: false
    z: 200
    Accessible.role: Accessible.Dialog
    Accessible.name: "Settings"
    Accessible.description: "Prism settings and theme editor"

    // Theme tokens handed to settings pages (they fall back to the dark
    // palette when loaded standalone). Values follow the active theme.
    readonly property color cBg: (typeof app !== "undefined" && app.themeBackground) ? app.themeBackground : "#121216"
    readonly property color cChrome: (typeof app !== "undefined" && app.themeChromeBg) ? app.themeChromeBg : "#16161c"
    readonly property color cSurface: (typeof app !== "undefined" && app.themeSurface) ? app.themeSurface : "#1c1c24"
    readonly property color cHover: (typeof app !== "undefined" && app.themeSurfaceHover) ? app.themeSurfaceHover : "#24242e"
    readonly property color cAccentTint: (typeof app !== "undefined" && app.themeAccentTint) ? app.themeAccentTint : "#2a3550"
    readonly property color cBorder: (typeof app !== "undefined" && app.themeUiBorder) ? app.themeUiBorder : "#3a3a48"
    readonly property color cFg: (typeof app !== "undefined" && app.themeUiFg) ? app.themeUiFg : "#e5e5e5"
    readonly property color cFg2: Qt.rgba(cFg.r, cFg.g, cFg.b, 0.78)
    readonly property color cMuted: (typeof app !== "undefined" && app.themeUiMuted) ? app.themeUiMuted : "#8a8a94"
    readonly property color cAccent: (typeof app !== "undefined" && app.themeUiAccent) ? app.themeUiAccent : "#7aa2f0"
    readonly property color cError: (typeof app !== "undefined" && app.themeUiError) ? app.themeUiError : "#e05b5b"
    readonly property color cWarning: (typeof app !== "undefined" && app.themeUiWarning) ? app.themeUiWarning : "#e0b040"
    readonly property color cSuccess: (typeof app !== "undefined" && app.themeUiSuccess) ? app.themeUiSuccess : "#5cb85c"

    function focusNav(index) {
        const n = navRepeater.count
        if (n <= 0) return
        const wrapped = ((index % n) + n) % n
        const target = navRepeater.itemAt(wrapped)
        if (target) target.forceActiveFocus()
    }

    function focusCurrentNav() {
        for (let i = 0; i < navRepeater.count; ++i) {
            const target = navRepeater.itemAt(i)
            if (target && target.navKey === root.currentPage) {
                target.forceActiveFocus()
                return
            }
        }
        focusNav(0)
    }

    function loadPage(key, source) {
        currentPage = key
        pageLoader.source = source
        if (Motion.duration("page") > 0) {
            pageLoader.opacity = 0
            pageTransition.restart()
        } else {
            pageTransition.stop()
            pageLoader.opacity = 1
        }
    }

    function wirePage(item) {
        if (!item) return
        item.settings = root.settingsController
        item.tokenOwner = root
    }

    Rectangle {
        Accessible.ignored: true
        anchors.fill: parent
        color: "#000000"
        opacity: 0.5
    }

    Item {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 940)
        height: Math.min(parent.height - 40, 640)

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 6
            radius: 16
            color: Qt.rgba(0, 0, 0, 0.45)
        }

        Rectangle {
            id: card
            anchors.fill: parent
            radius: 16
            clip: true
            color: root.cSurface
            border.color: root.cBorder

            // Swallow clicks so they do not reach the terminal behind.
            MouseArea { anchors.fill: parent; hoverEnabled: true }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 56
                    color: root.cChrome

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 12
                        color: root.cChrome
                    }
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: Qt.rgba(root.cBorder.r, root.cBorder.g, root.cBorder.b, 0.7)
                    }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 20
                        anchors.rightMargin: 14
                        spacing: 10

                        ColumnLayout {
                            spacing: 1
                            Label {
                                text: "Settings"
                                Accessible.role: Accessible.StaticText
                                Accessible.name: "Settings"
                                color: root.cFg; font.pixelSize: 16; font.weight: Font.DemiBold
                            }
                            Label {
                                text: "Edits save to prism.toml and apply live"
                                color: root.cMuted; font.pixelSize: 11
                            }
                        }
                        Label {
                            objectName: "settingsError"
                            visible: root.settingsController && root.settingsController.lastError.length > 0
                            text: root.settingsController ? root.settingsController.lastError : ""
                            color: root.cError
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            objectName: "settingsInfo"
                            visible: root.settingsController && root.settingsController.lastInfo.length > 0 &&
                                     root.settingsController.lastError.length === 0
                            text: root.settingsController ? root.settingsController.lastInfo : ""
                            color: root.cSuccess
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Item { Layout.fillWidth: !(root.settingsController && (root.settingsController.lastError.length > 0 || root.settingsController.lastInfo.length > 0)) }
                        Rectangle {
                            objectName: "settingsClose"
                            Accessible.role: Accessible.Button
                            Accessible.name: "Close settings"
                            Accessible.description: "Close the settings panel and return to the terminal"
                            Accessible.focusable: true
                            Layout.preferredWidth: 76
                            Layout.preferredHeight: 30
                            radius: 8
                            color: closeMouse.containsMouse ? root.cHover : root.cSurface
                            border.color: root.cBorder
                            Behavior on color {
                                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: "Close"
                                color: root.cFg
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: closeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.closeRequested()
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0

                    Rectangle {
                        Layout.preferredWidth: 188
                        Layout.fillHeight: true
                        color: root.cChrome

                        Rectangle {
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.right: parent.right
                            width: 1
                            color: Qt.rgba(root.cBorder.r, root.cBorder.g, root.cBorder.b, 0.6)
                        }

                        Column {
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4

                            Repeater {
                                id: navRepeater
                                model: [
                                    { key: "appearance", title: "Appearance", source: "settings/AppearancePage.qml" },
                                    { key: "fonts", title: "Fonts", source: "settings/FontsPage.qml" },
                                    { key: "terminal", title: "Terminal", source: "settings/TerminalPage.qml" },
                                    { key: "shell", title: "Shell & Profiles", source: "settings/ShellPage.qml" },
                                    { key: "keys", title: "Keybindings", source: "settings/KeybindingsPage.qml" },
                                    { key: "themeeditor", title: "Theme Editor", source: "settings/ThemeEditorPage.qml" },
                                    { key: "advanced", title: "Advanced", source: "settings/AdvancedPage.qml" }
                                ]
                                delegate: Rectangle {
                                    id: navDelegate
                                    property string navKey: modelData.key
                                    width: parent ? parent.width : 0
                                    height: 36
                                    radius: 8
                                    objectName: "settingsNav_" + modelData.key
                                    activeFocusOnTab: root.currentPage === modelData.key
                                    focus: false
                                    border.width: activeFocus ? 1 : 0
                                    border.color: root.cAccent
                                    color: root.currentPage === modelData.key ? root.cAccentTint : (navMouse.containsMouse ? root.cHover : (activeFocus ? root.cHover : "transparent"))
                                    Accessible.role: Accessible.PageTab
                                    Accessible.name: modelData.title
                                    Accessible.description: modelData.key === root.currentPage ? "Current settings page" : "Settings page"
                                    Accessible.checkable: true
                                    Accessible.checked: modelData.key === root.currentPage
                                    Accessible.focusable: true
                                    Accessible.onPressAction: root.loadPage(modelData.key, modelData.source)
                                    Keys.onUpPressed: root.focusNav(index - 1)
                                    Keys.onDownPressed: root.focusNav(index + 1)
                                    Keys.onReturnPressed: root.loadPage(modelData.key, modelData.source)
                                    Keys.onEnterPressed: root.loadPage(modelData.key, modelData.source)
                                    Keys.onSpacePressed: root.loadPage(modelData.key, modelData.source)

                                    Rectangle {
                                        visible: root.currentPage === modelData.key
                                        anchors.left: parent.left
                                        anchors.leftMargin: 1
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 3
                                        height: 18
                                        radius: 2
                                        color: root.cAccent
                                    }

                                    Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 14
                                        text: modelData.title
                                        color: root.currentPage === modelData.key ? root.cFg : root.cMuted
                                        font.pixelSize: 13
                                        font.weight: root.currentPage === modelData.key ? Font.DemiBold : Font.Normal
                                    }
                                    MouseArea {
                                        id: navMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            navDelegate.forceActiveFocus()
                                            root.loadPage(modelData.key, modelData.source)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    ScrollView {
                        id: settingsScroll
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: availableWidth
                        // Basic-style controls inherit their palette from the
                        // nearest Control ancestor (this ScrollView), so
                        // checkboxes/combos/fields follow the active theme
                        // instead of rendering light-on-light on light themes.
                        palette.windowText: root.cFg
                        palette.text: root.cFg
                        palette.base: root.cBg
                        palette.alternateBase: root.cSurface
                        palette.window: root.cSurface
                        palette.highlight: root.cAccent
                        palette.highlightedText: root.cBg
                        palette.button: root.cSurface
                        palette.buttonText: root.cFg
                        palette.mid: root.cBorder
                        palette.dark: root.cBorder

                        Loader {
                            id: pageLoader
                            objectName: "settingsPageLoader"
                            opacity: 1
                            width: settingsScroll.availableWidth
                            height: item ? item.implicitHeight : 0
                            source: "settings/AppearancePage.qml"
                            onLoaded: root.wirePage(item)
                        }
                    }
                }
            }
        }
    }

    NumberAnimation {
        id: pageTransition
        objectName: "settingsPageTransition"
        target: pageLoader
        property: "opacity"
        from: 0
        to: 1
        duration: (Motion.revision, Motion.duration("page"))
        easing.type: Motion.easingType("standard")
    }

    onSettingsControllerChanged: root.wirePage(pageLoader.item)
    onVisibleChanged: {
        if (visible) {
            loadPage("appearance", "settings/AppearancePage.qml")
            root.wirePage(pageLoader.item)
            Qt.callLater(root.focusCurrentNav)
        }
    }
}
