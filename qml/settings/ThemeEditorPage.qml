// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_themeeditor"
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
    property string themeName: "prism-dark"
    property string fg: "#e5e5e5"
    property string bg: "#121216"
    property string cursor: "#ffffff"
    property string selFg: "#ffffff"
    property string selBg: "#3a4a6a"
    property var swatches: []

    implicitWidth: 780
    implicitHeight: 1100

    function norm(c) { return /^#[0-9a-fA-F]{6}$/.test(c) ? c : "#808080" }
    function fields() {
        return {
            name: themeName,
            foreground: fg,
            background: bg,
            cursor: cursor,
            selection_fg: selFg,
            selection_bg: selBg,
            swatches: swatches.slice()
        }
    }
    function loadTheme() {
        if (!page.settings) return
        const f = page.settings.themeFields(page.settings.values["appearance.theme"] || "prism-dark")
        themeName = f.name || "custom"
        fg = f.foreground || "#e5e5e5"
        bg = f.background || "#121216"
        cursor = f.cursor || "#ffffff"
        selFg = f.selection_fg || "#ffffff"
        selBg = f.selection_bg || "#3a4a6a"
        swatches = (f.swatches || []).slice()
    }
    function setSwatch(i, text) {
        const a = swatches.slice()
        a[i] = text
        swatches = a
    }
    function colorField(label, prop, objectName, value) {
        return { label: label, prop: prop, objectName: objectName, value: value }
    }

    Component.onCompleted: loadTheme()
    onSettingsChanged: if (settings) loadTheme()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Label { text: "Theme Editor"; font.pixelSize: 18; font.bold: true; color: page.cFg }
        Label {
            text: "Edit colors (hex or rgb:r/g/b), preview live, export TOML or save into " +
                  "$XDG_CONFIG_HOME/prism/themes/ and apply."
            color: page.cMuted; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }

        RowLayout {
            spacing: 8
            Label { text: "Theme name"; color: page.cMuted; font.pixelSize: 12 }
            PField {
                id: nameField
                objectName: "themeName"
                Accessible.name: "Theme name"
                Accessible.description: "Name used when saving the custom theme"
                Layout.preferredWidth: 240
                text: page.themeName
                onEditingFinished: page.themeName = text
            }
            PButton { objectName: "themeReload"; Accessible.name: "Reload current theme"; text: "Reload current"; onClicked: page.loadTheme() }
        }

        GridLayout {
            columns: 2
            columnSpacing: 12
            rowSpacing: 6
            Layout.fillWidth: true

            RowLayout {
                spacing: 6
                Label { text: "Foreground"; color: page.cMuted; font.pixelSize: 12; Layout.preferredWidth: 86 }
                Rectangle { width: 18; height: 18; radius: 3; color: page.norm(page.fg); border.color: page.cBorder }
                PField { objectName: "themeFg"; Accessible.name: "Foreground color"; text: page.fg; Layout.preferredWidth: 130; font.family: "monospace"; onEditingFinished: page.fg = text }
            }
            RowLayout {
                spacing: 6
                Label { text: "Background"; color: page.cMuted; font.pixelSize: 12; Layout.preferredWidth: 86 }
                Rectangle { width: 18; height: 18; radius: 3; color: page.norm(page.bg); border.color: page.cBorder }
                PField { objectName: "themeBg"; Accessible.name: "Background color"; text: page.bg; Layout.preferredWidth: 130; font.family: "monospace"; onEditingFinished: page.bg = text }
            }
            RowLayout {
                spacing: 6
                Label { text: "Cursor"; color: page.cMuted; font.pixelSize: 12; Layout.preferredWidth: 86 }
                Rectangle { width: 18; height: 18; radius: 3; color: page.norm(page.cursor); border.color: page.cBorder }
                PField { objectName: "themeCursor"; Accessible.name: "Cursor color"; text: page.cursor; Layout.preferredWidth: 130; font.family: "monospace"; onEditingFinished: page.cursor = text }
            }
            RowLayout {
                spacing: 6
                Label { text: "Selection bg"; color: page.cMuted; font.pixelSize: 12; Layout.preferredWidth: 86 }
                Rectangle { width: 18; height: 18; radius: 3; color: page.norm(page.selBg); border.color: page.cBorder }
                PField { objectName: "themeSelBg"; Accessible.name: "Selection background color"; text: page.selBg; Layout.preferredWidth: 130; font.family: "monospace"; onEditingFinished: page.selBg = text }
            }
            RowLayout {
                spacing: 6
                Label { text: "Selection fg"; color: page.cMuted; font.pixelSize: 12; Layout.preferredWidth: 86 }
                Rectangle { width: 18; height: 18; radius: 3; color: page.norm(page.selFg); border.color: page.cBorder }
                PField { objectName: "themeSelFg"; Accessible.name: "Selection foreground color"; text: page.selFg; Layout.preferredWidth: 130; font.family: "monospace"; onEditingFinished: page.selFg = text }
            }
            Item { width: 1; height: 1 }
        }

        Label { text: "ANSI palette (0-15)"; color: page.cMuted; font.pixelSize: 12 }
        GridLayout {
            columns: 4
            columnSpacing: 10
            rowSpacing: 6
            Repeater {
                model: 16
                delegate: RowLayout {
                    spacing: 5
                    Label { text: "c" + index; color: page.cMuted; font.pixelSize: 11; Layout.preferredWidth: 22 }
                    Rectangle { width: 16; height: 16; radius: 2; color: page.norm(page.swatches[index]); border.color: page.cBorder }
                    PField {
                        objectName: "themePalette" + index
                        Accessible.name: "ANSI color " + index
                        text: page.swatches[index] || "#000000"
                        Layout.preferredWidth: 92
                        font.family: "monospace"
                        font.pixelSize: 11
                        onEditingFinished: page.setSwatch(index, text)
                    }
                }
            }
        }

        Rectangle {
            objectName: "themePreview"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Theme preview"
            Accessible.description: "Preview of the edited palette, foreground, background, selection and cursor"
            Layout.fillWidth: true
            height: 122
            radius: 8
            color: page.norm(page.bg)
            border.color: page.cBorder

            Column {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6
                Label {
                    text: "user@prism:~$ ls --color"
                    color: page.norm(page.fg)
                    font.family: "monospace"
                    font.pixelSize: 14
                }
                Row {
                    spacing: 4
                    Repeater {
                        model: 16
                        Rectangle { width: 15; height: 15; radius: 2; color: page.norm(page.swatches[index]) }
                    }
                }
                Rectangle {
                    width: 180
                    height: 22
                    radius: 3
                    color: page.norm(page.selBg)
                    Rectangle { width: 2; height: 18; anchors.left: parent.left; anchors.leftMargin: 4; anchors.verticalCenter: parent.verticalCenter; color: page.norm(page.cursor) }
                    Label { anchors.left: parent.left; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: "selected text"; color: page.norm(page.selFg); font.family: "monospace"; font.pixelSize: 12 }
                }
            }
        }

        RowLayout {
            spacing: 8
            PButton {
                objectName: "themeExport"
                Accessible.name: "Export theme TOML"
                Accessible.description: "Generate TOML text for the edited theme"
                text: "Export TOML"
                onClicked: exportArea.text = page.settings ? page.settings.themeToToml(page.fields()) : ""
            }
            PButton {
                objectName: "themeSave"
                Accessible.name: "Save theme"
                Accessible.description: "Save the edited theme to the custom themes folder"
                text: "Save theme"
                onClicked: if (page.settings) page.settings.saveTheme(page.fields())
            }
            PButton {
                objectName: "themeSaveApply"
                Accessible.name: "Save and apply theme"
                Accessible.description: "Save the edited theme and make it the active theme"
                primary: true
                text: "Save & Apply"
                onClicked: {
                    if (!page.settings) return
                    if (page.settings.saveTheme(page.fields())) {
                        page.settings.setValue("appearance.theme", page.themeName)
                    }
                }
            }
            Label { objectName: "themeError"; Accessible.role: Accessible.AlertMessage; Accessible.name: "Theme error: " + text; visible: page.settings && page.settings.lastError.length > 0; text: page.settings ? page.settings.lastError : ""; color: page.cError; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
            Label { objectName: "themeInfo"; Accessible.role: Accessible.StaticText; Accessible.name: text; visible: page.settings && page.settings.lastInfo.length > 0 && page.settings.lastError.length === 0; text: page.settings ? page.settings.lastInfo : ""; color: page.cSuccess; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
        }

        PArea {
            id: exportArea
            objectName: "themeToml"
            Accessible.name: "Exported theme TOML"
            Layout.fillWidth: true
            Layout.preferredHeight: 150
            font.family: "monospace"
            font.pixelSize: 11
            color: page.cFg2
            background: Rectangle { color: page.cBg; border.color: page.cBorder; radius: 8 }
            selectByMouse: true
        }
        Item { Layout.fillHeight: true }
    }
}
