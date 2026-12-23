// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_advanced"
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
    implicitHeight: 640

    function loadRaw() {
        if (page.settings) rawArea.text = page.settings.rawToml()
    }

    Component.onCompleted: loadRaw()
    onSettingsChanged: if (settings) loadRaw()

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Label { text: "Advanced — raw prism.toml"; font.pixelSize: 18; font.bold: true; color: page.cFg }
        Label {
            text: "Edit the TOML directly. Unknown keys produce warnings; invalid values are rejected without changing the active configuration."
            color: page.cMuted; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        PArea {
            id: rawArea
            objectName: "rawToml"
            Accessible.name: "Configuration TOML"
            Accessible.description: "Raw prism.toml editor. Apply validates and saves the configuration."
            Layout.fillWidth: true
            Layout.preferredHeight: 320
            font.family: "monospace"
            font.pixelSize: 12
            color: page.cFg
            background: Rectangle { color: page.cBg; border.color: page.cBorder; radius: 8 }
            selectByMouse: true
        }
        RowLayout {
            spacing: 8
            PButton {
                objectName: "applyRawToml"
                Accessible.name: "Apply configuration"
                Accessible.description: "Validate and save the TOML text above"
                primary: true
                text: "Apply"
                onClicked: if (page.settings) page.settings.applyRawToml(rawArea.text)
            }
            PButton {
                objectName: "reloadRawToml"
                Accessible.name: "Reload configuration from disk"
                Accessible.description: "Discard unsaved edits and load prism.toml from disk"
                text: "Reload from disk"
                onClicked: {
                    if (page.settings) page.settings.reloadFromDisk()
                    page.loadRaw()
                }
            }
            Item { Layout.fillWidth: true }
        }
        Label {
            objectName: "advancedError"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Configuration error: " + text
            visible: page.settings && page.settings.lastError.length > 0
            text: page.settings ? page.settings.lastError : ""
            color: page.cError; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        Label {
            objectName: "advancedInfo"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Configuration status: " + text
            visible: page.settings && page.settings.lastInfo.length > 0
            text: page.settings ? page.settings.lastInfo : ""
            color: page.cSuccess; font.pixelSize: 12; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        Label {
            objectName: "advancedWarnings"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Configuration warnings: " + text
            visible: page.settings && page.settings.store && page.settings.store.warnings.length > 0
            text: page.settings && page.settings.store ? "Warnings:\n" + page.settings.store.warnings.join("\n") : ""
            color: page.cWarning; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        Label {
            objectName: "advancedStoreErrors"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Configuration load errors: " + text
            visible: page.settings && page.settings.store && page.settings.store.errors.length > 0
            text: page.settings && page.settings.store ? "Errors:\n" + page.settings.store.errors.join("\n") : ""
            color: page.cError; font.pixelSize: 11; wrapMode: Text.WordWrap; Layout.fillWidth: true
        }
        Item { Layout.fillHeight: true }
    }
}
