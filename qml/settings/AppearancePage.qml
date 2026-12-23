// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_appearance"
    property var settings
    property var tokenOwner
    readonly property color cBg: tokenOwner ? tokenOwner.cBg : "#121216"
    readonly property color cChrome: tokenOwner ? tokenOwner.cChrome : "#16161c"
    readonly property color cSurface: tokenOwner ? tokenOwner.cSurface : "#1c1c24"
    readonly property color cHover: tokenOwner ? tokenOwner.cHover : "#24242e"
    readonly property color cAccentTint: tokenOwner ? tokenOwner.cAccentTint : "#2a3550"
    readonly property color cBorder: tokenOwner ? tokenOwner.cBorder : "#3a3a48"
    readonly property color cFg: tokenOwner ? tokenOwner.cFg : "#e5e5e5"
    readonly property color cFg2: tokenOwner ? tokenOwner.cFg2 : "#c8c8d4"
    readonly property color cMuted: tokenOwner ? tokenOwner.cMuted : "#8a8a94"
    readonly property color cAccent: tokenOwner ? tokenOwner.cAccent : "#7aa2f0"
    readonly property color cError: tokenOwner ? tokenOwner.cError : "#e05b5b"
    readonly property color cWarning: tokenOwner ? tokenOwner.cWarning : "#e0b040"
    readonly property color cSuccess: tokenOwner ? tokenOwner.cSuccess : "#5cb85c"
    implicitWidth: 720
    implicitHeight: 760

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Label { text: "Appearance"; font.pixelSize: 18; font.bold: true; color: page.cFg }

        Label { text: "Theme gallery (click to apply live)"; color: page.cMuted; font.pixelSize: 12 }

        Item {
            objectName: "setting_appearance.theme"
            property string configKey: "appearance.theme"
            Layout.fillWidth: true
            implicitHeight: themeGrid.implicitHeight

            GridLayout {
                id: themeGrid
                objectName: "control_appearance.theme"
                columns: 4
                columnSpacing: 8
                rowSpacing: 8
                width: parent.width

                Repeater {
                    model: page.settings ? (page.settings.revision, page.settings.themes()) : []
                    delegate: Rectangle {
                        id: card
                        property bool selected: page.settings && page.settings.values["appearance.theme"] === modelData.name
                        objectName: "themeCard_" + modelData.name
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name
                        Accessible.description: "Theme with background " + modelData.background + (selected ? ", selected" : "")
                        Accessible.checkable: true
                        Accessible.checked: selected
                        Accessible.focusable: true
                        activeFocusOnTab: true
                        Layout.fillWidth: true
                        Layout.preferredHeight: 58
                        radius: 8
                        color: modelData.background
                        border.width: selected || activeFocus ? 2 : 1
                        border.color: selected ? modelData.accent
                                    : (activeFocus ? page.cAccent
                                                   : (cardMouse.containsMouse ? Qt.lighter(page.cBorder, 1.4) : page.cBorder))
                        Keys.onReturnPressed: if (page.settings) page.settings.setValue("appearance.theme", modelData.name)
                        Keys.onEnterPressed: if (page.settings) page.settings.setValue("appearance.theme", modelData.name)
                        Keys.onSpacePressed: if (page.settings) page.settings.setValue("appearance.theme", modelData.name)

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 6
                            radius: 8
                            color: modelData.accent
                        }
                        Label {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.top: parent.top
                            anchors.topMargin: 6
                            anchors.right: parent.right
                            anchors.rightMargin: 22
                            text: modelData.name
                            color: modelData.foreground
                            font.pixelSize: 11
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Text {
                            visible: card.selected
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.top: parent.top
                            anchors.topMargin: 5
                            text: "\u2713"
                            color: modelData.accent
                            font.pixelSize: 12
                            font.bold: true
                        }
                        Row {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 8
                            spacing: 3
                            Repeater {
                                model: modelData.swatches.slice(0, 8)
                                Rectangle { width: 9; height: 9; radius: 2; color: modelData; border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.25) }
                            }
                        }
                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: if (page.settings) page.settings.setValue("appearance.theme", modelData.name)
                        }
                    }
                }
            }
        }

        Rectangle {
            id: themePreviewBox
            objectName: "appearancePreview"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Theme preview"
            Accessible.description: "$ echo Prism theme preview, with the current palette"
            Layout.fillWidth: true
            height: 128
            radius: 8
            border.width: 1
            border.color: page.cBorder
            color: previewTheme ? previewTheme.background : page.cBg
            readonly property var pal: previewTheme ? previewTheme.swatches : []
            property var previewTheme: {
                if (!page.settings) return null
                const rev = page.settings.revision
                const list = page.settings.themes()
                const cur = page.settings.values["appearance.theme"]
                for (let i = 0; i < list.length; ++i) {
                    if (list[i].name === cur) return list[i]
                }
                return list.length > 0 ? list[0] : null
            }

            Column {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 5
                Label {
                    text: "$ echo \"Prism theme preview\""
                    color: themePreviewBox.previewTheme ? themePreviewBox.previewTheme.foreground : page.cFg
                    font.family: "monospace"
                    font.pixelSize: 13
                }
                Row {
                    spacing: 0
                    Label { text: "user@prism:~$"; color: themePreviewBox.pal[12] || themePreviewBox.pal[14] || page.cFg; font.family: "monospace"; font.pixelSize: 12; font.bold: true }
                    Label { text: " ls --color"; color: themePreviewBox.previewTheme ? themePreviewBox.previewTheme.foreground : page.cFg; font.family: "monospace"; font.pixelSize: 12 }
                    Label { text: "  src/"; color: themePreviewBox.pal[12] || page.cFg; font.family: "monospace"; font.pixelSize: 12; font.bold: true }
                    Label { text: " main.qml"; color: themePreviewBox.previewTheme ? themePreviewBox.previewTheme.foreground : page.cFg; font.family: "monospace"; font.pixelSize: 12 }
                    Label { text: "  run.sh"; color: themePreviewBox.pal[10] || page.cFg; font.family: "monospace"; font.pixelSize: 12 }
                }
                Row {
                    spacing: 0
                    Label { text: "$ prism --version"; color: themePreviewBox.previewTheme ? themePreviewBox.previewTheme.foreground : page.cFg; font.family: "monospace"; font.pixelSize: 12 }
                    Label { text: "  # palette updated live"; color: themePreviewBox.pal[8] || page.cMuted; font.family: "monospace"; font.pixelSize: 12 }
                }
                Row {
                    spacing: 4
                    Repeater {
                        model: themePreviewBox.pal
                        Rectangle { width: 15; height: 15; radius: 3; color: modelData; border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.25) }
                    }
                }
            }
        }

        RowLayout {
            spacing: 16
            Item {
                objectName: "setting_appearance.opacity"
                property string configKey: "appearance.opacity"
                Layout.fillWidth: true
                implicitHeight: 46
                ColumnLayout {
                    anchors.fill: parent
                    Label {
                        text: "Window opacity: " + (page.settings ? Number(page.settings.values["appearance.opacity"]).toFixed(2) : "1.00")
                        color: page.cFg2
                        font.pixelSize: 12
                    }
                    PSlider {
                        objectName: "control_appearance.opacity"
                        Accessible.name: "Window opacity"
                        Accessible.description: "Whole-window opacity from 0.1 to 1.0 (text included)"
                        Layout.fillWidth: true
                        from: 0.1; to: 1.0; stepSize: 0.01
                        value: page.settings ? Number(page.settings.values["appearance.opacity"]) : 1.0
                        onMoved: if (page.settings) page.settings.setValue("appearance.opacity", value)
                    }
                }
            }
            Item {
                objectName: "setting_appearance.background_opacity"
                property string configKey: "appearance.background_opacity"
                Layout.fillWidth: true
                implicitHeight: 46
                ColumnLayout {
                    anchors.fill: parent
                    Label {
                        text: "Background: " + (page.settings ? Number(page.settings.values["appearance.background_opacity"]).toFixed(2) : "1.00")
                        color: page.cFg2
                        font.pixelSize: 12
                    }
                    PSlider {
                        objectName: "control_appearance.background_opacity"
                        Accessible.name: "Terminal background opacity"
                        Accessible.description: "Terminal background opacity from 0.1 to 1.0; text stays fully opaque and the desktop shows through the background"
                        Layout.fillWidth: true
                        from: 0.1; to: 1.0; stepSize: 0.01
                        value: page.settings ? Number(page.settings.values["appearance.background_opacity"]) : 1.0
                        onMoved: if (page.settings) page.settings.setValue("appearance.background_opacity", value)
                    }
                }
            }
            Item {
                objectName: "setting_appearance.ui_scale"
                property string configKey: "appearance.ui_scale"
                Layout.fillWidth: true
                implicitHeight: 46
                ColumnLayout {
                    anchors.fill: parent
                    Label {
                        text: "UI scale: " + (page.settings ? Math.round(Number(page.settings.values["appearance.ui_scale"]) * 100) : 100) + "%"
                        color: page.cFg2
                        font.pixelSize: 12
                    }
                    PSlider {
                        objectName: "control_appearance.ui_scale"
                        Accessible.name: "UI scale"
                        Accessible.description: "Scale of the entire interface from 50% to 300%"
                        Layout.fillWidth: true
                        from: 0.5; to: 3.0; stepSize: 0.05
                        value: page.settings ? Number(page.settings.values["appearance.ui_scale"]) : 1.0
                        onMoved: if (page.settings) page.settings.setValue("appearance.ui_scale", value)
                    }
                }
            }
            Item {
                objectName: "setting_appearance.padding"
                property string configKey: "appearance.padding"
                Layout.fillWidth: true
                implicitHeight: 46
                ColumnLayout {
                    anchors.fill: parent
                    Label {
                        text: "Padding: " + (page.settings ? Number(page.settings.values["appearance.padding"]).toFixed(1) : "10.0")
                        color: page.cFg2
                        font.pixelSize: 12
                    }
                    PSlider {
                        objectName: "control_appearance.padding"
                        Accessible.name: "Terminal padding"
                        Accessible.description: "Inner padding of each terminal pane in pixels"
                        Layout.fillWidth: true
                        from: 0; to: 32; stepSize: 0.5
                        value: page.settings ? Number(page.settings.values["appearance.padding"]) : 10.0
                        onMoved: if (page.settings) page.settings.setValue("appearance.padding", value)
                    }
                }
            }
        }

        RowLayout {
            spacing: 24
            Item {
                objectName: "setting_appearance.blur"
                property string configKey: "appearance.blur"
                implicitWidth: 170
                implicitHeight: 34
                PCheck {
                    objectName: "control_appearance.blur"
                    Accessible.name: "Background blur"
                    Accessible.description: "Request compositor background blur behind the window"
                    text: "Background blur"
                    checked: page.settings ? page.settings.values["appearance.blur"] === "true" : false
                    onToggled: if (page.settings) page.settings.setValue("appearance.blur", checked)
                }
            }
            Item {
                objectName: "setting_appearance.reduce_motion"
                property string configKey: "appearance.reduce_motion"
                implicitWidth: 190
                implicitHeight: 34
                PCheck {
                    objectName: "control_appearance.reduce_motion"
                    Accessible.name: "Reduce motion"
                    Accessible.description: "Disable and shorten all animations"
                    text: "Reduce motion"
                    checked: page.settings ? page.settings.values["appearance.reduce_motion"] === "true" : false
                    onToggled: if (page.settings) page.settings.setValue("appearance.reduce_motion", checked)
                }
            }
        }

        Item {
            objectName: "setting_omarchy.enabled"
            property string configKey: "omarchy.enabled"
            Layout.fillWidth: true
            implicitHeight: 34
            PCheck {
                objectName: "control_omarchy.enabled"
                Accessible.name: "Follow Omarchy theme and font"
                Accessible.description: "Follow the active Omarchy colors.toml theme and monospace font live"
                text: "Follow Omarchy theme & font (when installed)"
                checked: page.settings ? page.settings.values["omarchy.enabled"] === "true" : false
                onToggled: if (page.settings) page.settings.setValue("omarchy.enabled", checked)
            }
        }
        Item { Layout.fillHeight: true }
    }
}
