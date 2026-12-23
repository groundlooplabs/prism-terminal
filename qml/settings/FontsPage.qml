// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_fonts"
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

        Label { text: "Fonts"; font.pixelSize: 18; font.bold: true; color: page.cFg }
        Label { text: "Monospace family, size and spacing for every terminal — changes apply live."; color: page.cMuted; font.pixelSize: 12; Layout.fillWidth: true }

        Item {
            objectName: "setting_appearance.font_family"
            property string configKey: "appearance.font_family"
            Layout.fillWidth: true
            implicitHeight: 64
            ColumnLayout {
                anchors.fill: parent
                Label { text: "Font family (monospace fonts only)"; color: page.cMuted; font.pixelSize: 12 }
                PCombo {
                    id: familyBox
                    objectName: "control_appearance.font_family"
                    Accessible.name: "Font family"
                    Accessible.description: "Monospace terminal font family"
                    Layout.fillWidth: true
                    editable: true
                    model: page.settings ? (page.settings.revision, page.settings.fontFamilies()) : []
                    currentIndex: page.settings ? Math.max(0, model.indexOf(page.settings.values["appearance.font_family"])) : 0
                    onActivated: function (index) { if (page.settings) page.settings.setValue("appearance.font_family", currentText) }
                    onAccepted: if (page.settings) page.settings.setValue("appearance.font_family", editText.length > 0 ? editText : currentText)
                }
            }
        }

        Item {
            objectName: "setting_appearance.font_size"
            property string configKey: "appearance.font_size"
            Layout.fillWidth: true
            implicitHeight: 46
            ColumnLayout {
                anchors.fill: parent
                Label {
                    text: "Size: " + (page.settings ? Number(page.settings.values["appearance.font_size"]).toFixed(1) : "14.0") + " px"
                    color: page.cFg2; font.pixelSize: 12
                }
                PSlider {
                    objectName: "control_appearance.font_size"
                    Accessible.name: "Font size"
                    Accessible.description: "Terminal font size in pixels"
                    Layout.fillWidth: true
                    from: 8; to: 32; stepSize: 0.5
                    value: page.settings ? Number(page.settings.values["appearance.font_size"]) : 14
                    onMoved: if (page.settings) page.settings.setValue("appearance.font_size", value)
                }
            }
        }

        Item {
            objectName: "setting_appearance.line_height"
            property string configKey: "appearance.line_height"
            Layout.fillWidth: true
            implicitHeight: 46
            ColumnLayout {
                anchors.fill: parent
                Label {
                    text: "Line height: " + (page.settings ? Number(page.settings.values["appearance.line_height"]).toFixed(2) : "1.15")
                    color: page.cFg2; font.pixelSize: 12
                }
                PSlider {
                    objectName: "control_appearance.line_height"
                    Accessible.name: "Line height"
                    Accessible.description: "Line height multiplier"
                    Layout.fillWidth: true
                    from: 0.8; to: 2.0; stepSize: 0.05
                    value: page.settings ? Number(page.settings.values["appearance.line_height"]) : 1.15
                    onMoved: if (page.settings) page.settings.setValue("appearance.line_height", value)
                }
            }
        }

        Item {
            objectName: "setting_appearance.ligatures"
            property string configKey: "appearance.ligatures"
            implicitWidth: 220
            implicitHeight: 34
            PCheck {
                objectName: "control_appearance.ligatures"
                Accessible.name: "Programming ligatures"
                Accessible.description: "Enable programming ligatures in the terminal font"
                text: "Programming ligatures"
                checked: page.settings ? page.settings.values["appearance.ligatures"] === "true" : true
                onToggled: if (page.settings) page.settings.setValue("appearance.ligatures", checked)
            }
        }

        Rectangle {
            Layout.fillWidth: true
            height: 158
            radius: 8
            color: page.cBg
            border.width: 1
            border.color: page.cBorder
            Column {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                Label {
                    objectName: "fontPreview"
                    Accessible.role: Accessible.StaticText
                    Accessible.name: "Font preview"
                    Accessible.description: "Aa Bb Cc 0 1 2 3 4 5 6 7 8 9, ligatures, CJK and emoji fallback"
                    text: "AaBbCc 0123456789 => != <= >= -> 中 😀"
                    color: page.cFg
                    font.family: page.settings ? page.settings.values["appearance.font_family"] : "monospace"
                    font.pixelSize: page.settings ? Math.round(Number(page.settings.values["appearance.font_size"]) * 1.5) : 21
                }
                Label {
                    text: "The quick brown fox jumps over the lazy dog 0123456789"
                    color: page.cFg2
                    font.family: page.settings ? page.settings.values["appearance.font_family"] : "monospace"
                    font.pixelSize: page.settings ? Math.round(Number(page.settings.values["appearance.font_size"]) * 1.15) : 16
                    wrapMode: Text.WordWrap; width: parent.width
                }
                Label {
                    text: "Fallback glyphs (CJK, emoji) come from the system fallback chain."
                    color: page.cMuted; font.pixelSize: 11; wrapMode: Text.WordWrap; width: parent.width
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
