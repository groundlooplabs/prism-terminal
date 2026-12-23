// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_keybindings"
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
    implicitWidth: 760
    implicitHeight: 1300

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10

        Label { text: "Keybindings"; font.pixelSize: 18; font.bold: true; color: page.cFg }
        Label {
            text: "Click a shortcut field, enter a sequence (e.g. Ctrl+Shift+T or Ctrl+K Ctrl+T) and press Set. Clear the field and press Set to reset to the default."
            color: page.cMuted; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        Label { objectName: "keybindingError"; Accessible.role: Accessible.AlertMessage; Accessible.name: "Keybinding error: " + text; visible: page.settings && page.settings.lastError.length > 0; text: page.settings ? page.settings.lastError : ""; color: page.cError; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true }
        Label { objectName: "keybindingInfo"; Accessible.role: Accessible.StaticText; Accessible.name: text; visible: page.settings && page.settings.lastInfo.length > 0; text: page.settings ? page.settings.lastInfo : ""; color: page.cSuccess; font.pixelSize: 12 }

        Column {
            Layout.fillWidth: true
            spacing: 4
            Repeater {
                model: page.settings ? (page.settings.revision, page.settings.keybindings()) : []
                delegate: RowLayout {
                    width: parent.width
                    spacing: 6
                    Label { text: modelData.category; color: page.cMuted; font.pixelSize: 10; Layout.preferredWidth: 58; elide: Text.ElideRight }
                    Label { text: modelData.title + (modelData.custom ? " *" : ""); color: page.cFg; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
                    PField {
                        id: seqField
                        objectName: "kbField_" + modelData.id
                        Accessible.name: "Shortcut for " + modelData.title
                        Accessible.description: "Enter a sequence such as Ctrl+Shift+T, then press Set. Leave empty and press Set to reset to the default."
                        Layout.preferredWidth: 198
                        text: modelData.sequence
                        font.family: "monospace"
                        font.pixelSize: 11
                        placeholderText: "(unbound)"
                        // The field pre-fills the current (possibly multi-)
                        // binding; select it on focus so typing a new
                        // shortcut replaces it instead of splicing into it
                        // (which produced "invalid key sequence" errors).
                        onActiveFocusChanged: if (activeFocus) selectAll()
                    }
                    PButton {
                        objectName: "kbSet_" + modelData.id
                        Accessible.name: "Set shortcut for " + modelData.title
                        text: "Set"
                        font.pixelSize: 11
                        onClicked: if (page.settings) page.settings.setKeybinding(modelData.id, seqField.text)
                    }
                    PButton {
                        objectName: "kbReset_" + modelData.id
                        Accessible.name: "Reset shortcut for " + modelData.title
                        Accessible.description: "Reset this command to its default shortcut"
                        text: "Reset"
                        font.pixelSize: 11
                        onClicked: if (page.settings) page.settings.setKeybinding(modelData.id, "")
                    }
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
