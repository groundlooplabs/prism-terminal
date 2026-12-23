// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_terminal"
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
    implicitHeight: 640

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Label { text: "Terminal"; font.pixelSize: 18; font.bold: true; color: page.cFg }
        Label {
            text: "Behavior settings — every change applies immediately to open terminals."
            color: page.cMuted; font.pixelSize: 12
            Layout.fillWidth: true
        }

        Item {
            objectName: "setting_terminal.scrollback_lines"
            property string configKey: "terminal.scrollback_lines"
            Layout.fillWidth: true
            implicitHeight: 72
            ColumnLayout {
                anchors.fill: parent
                Label { text: "Scrollback lines (0 - 1000000)"; color: page.cMuted; font.pixelSize: 12 }
                PField {
                    objectName: "control_terminal.scrollback_lines"
                    Accessible.name: "Scrollback lines"
                    Accessible.description: "Number of lines kept in scrollback, from 0 to 1000000"
                    Layout.preferredWidth: 220
                    text: page.settings ? page.settings.values["terminal.scrollback_lines"] : "10000"
                    validator: IntValidator { bottom: 0; top: 1000000 }
                    onEditingFinished: if (page.settings) page.settings.setValue("terminal.scrollback_lines", text)
                }
                Label { text: "History kept per terminal; applies right away, trim included. 0 disables scrollback."; color: page.cMuted; font.pixelSize: 11 }
            }
        }

        Item {
            objectName: "setting_terminal.cursor_shape"
            property string configKey: "terminal.cursor_shape"
            Layout.fillWidth: true
            implicitHeight: 72
            ColumnLayout {
                anchors.fill: parent
                Label { text: "Cursor shape"; color: page.cMuted; font.pixelSize: 12 }
                PCombo {
                    objectName: "control_terminal.cursor_shape"
                    Accessible.name: "Cursor shape"
                    Accessible.description: "Block, underline or bar cursor"
                    Layout.preferredWidth: 220
                    model: ["block", "underline", "bar"]
                    currentIndex: page.settings ? Math.max(0, model.indexOf(page.settings.values["terminal.cursor_shape"])) : 0
                    onActivated: function (index) { if (page.settings) page.settings.setValue("terminal.cursor_shape", currentText) }
                }
                Label { text: "Default shape; applications like nvim override it while they run."; color: page.cMuted; font.pixelSize: 11 }
            }
        }

        Item {
            objectName: "setting_terminal.cursor_blink"
            property string configKey: "terminal.cursor_blink"
            Layout.fillWidth: true
            implicitHeight: 52
            ColumnLayout {
                anchors.fill: parent
                PCheck {
                    objectName: "control_terminal.cursor_blink"
                    Accessible.name: "Cursor blink"
                    Accessible.description: "Blink the terminal cursor"
                    text: "Blinking cursor"
                    checked: page.settings ? page.settings.values["terminal.cursor_blink"] === "true" : true
                    onToggled: if (page.settings) page.settings.setValue("terminal.cursor_blink", checked)
                }
                Label { text: "The cursor pulses on and off while a terminal is focused."; color: page.cMuted; font.pixelSize: 11 }
            }
        }
        Item {
            objectName: "setting_terminal.copy_on_select"
            property string configKey: "terminal.copy_on_select"
            Layout.fillWidth: true
            implicitHeight: 52
            ColumnLayout {
                anchors.fill: parent
                PCheck {
                    objectName: "control_terminal.copy_on_select"
                    Accessible.name: "Copy on select"
                    Accessible.description: "Copy selected text to the clipboard immediately"
                    text: "Copy selection immediately"
                    checked: page.settings ? page.settings.values["terminal.copy_on_select"] === "true" : false
                    onToggled: if (page.settings) page.settings.setValue("terminal.copy_on_select", checked)
                }
                Label { text: "Highlighted text lands on the clipboard as soon as the selection completes."; color: page.cMuted; font.pixelSize: 11 }
            }
        }
        Item {
            objectName: "setting_terminal.confirm_multiline_paste"
            property string configKey: "terminal.confirm_multiline_paste"
            Layout.fillWidth: true
            implicitHeight: 52
            ColumnLayout {
                anchors.fill: parent
                PCheck {
                    objectName: "control_terminal.confirm_multiline_paste"
                    Accessible.name: "Confirm multi-line paste"
                    Accessible.description: "Ask before pasting text containing newlines"
                    text: "Confirm multi-line paste"
                    checked: page.settings ? page.settings.values["terminal.confirm_multiline_paste"] === "true" : true
                    onToggled: if (page.settings) page.settings.setValue("terminal.confirm_multiline_paste", checked)
                }
                Label { text: "Ask before pasting text containing line breaks (it may run shell commands)."; color: page.cMuted; font.pixelSize: 11 }
            }
        }
        Item {
            objectName: "setting_terminal.bell"
            property string configKey: "terminal.bell"
            Layout.fillWidth: true
            implicitHeight: 52
            ColumnLayout {
                anchors.fill: parent
                PCheck {
                    objectName: "control_terminal.bell"
                    Accessible.name: "Terminal bell"
                    Accessible.description: "Show visual bell feedback for terminal bell characters"
                    text: "Visual bell"
                    checked: page.settings ? page.settings.values["terminal.bell"] === "true" : true
                    onToggled: if (page.settings) page.settings.setValue("terminal.bell", checked)
                }
                Label { text: "Flash the pane briefly when a program rings the terminal bell."; color: page.cMuted; font.pixelSize: 11 }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
