// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls"

Item {
    id: page
    objectName: "settingsPage_shell"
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
    property int selectedProfile: 0
    implicitWidth: 760
    implicitHeight: 900

    function loadSelected() {
        if (!page.settings) return
        const list = page.settings.profiles()
        const idx = Math.max(0, Math.min(page.selectedProfile, list.length - 1))
        const p = list[idx] || {}
        nameField.text = p.name || ""
        shellField.text = p.shell || ""
        cwdField.text = p.cwd || ""
        argsField.text = p.args || ""
        envArea.text = p.env || ""
        loginBox.checked = !!p.login_shell
        themeField.text = p.theme || ""
        fontFamilyField.text = p.font_family || ""
        fontSizeField.text = String(p.font_size || 0)
    }

    Component.onCompleted: loadSelected()
    onSettingsChanged: if (settings) loadSelected()
    Connections {
        target: page.settings
        function onRevisionChanged() { page.loadSelected() }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12

        Label { text: "Shell & Profiles"; font.pixelSize: 18; font.bold: true; color: page.cFg }
        Label { text: "Shell integration injected into new terminals, plus the profile each one starts with."; color: page.cMuted; font.pixelSize: 12; Layout.fillWidth: true }

        Item {
            objectName: "setting_shell.integration"
            property string configKey: "shell.integration"
            implicitWidth: 320; implicitHeight: 34
            PCheck {
                objectName: "control_shell.integration"
                Accessible.name: "Shell integration"
                Accessible.description: "Inject OSC 7 and OSC 133 prompt markers and live theme files into new shells"
                text: "Inject shell integration scripts (OSC 7 / OSC 133 + live theme)"
                checked: page.settings ? page.settings.values["shell.integration"] === "true" : true
                onToggled: if (page.settings) page.settings.setValue("shell.integration", checked)
            }
        }
        Item {
            objectName: "setting_shell.respect_user_env"
            property string configKey: "shell.respect_user_env"
            implicitWidth: 320; implicitHeight: 34
            PCheck {
                objectName: "control_shell.respect_user_env"
                Accessible.name: "Respect user environment"
                Accessible.description: "Do not override environment variables set by the user"
                text: "Respect environment variables pinned by the user"
                checked: page.settings ? page.settings.values["shell.respect_user_env"] === "true" : true
                onToggled: if (page.settings) page.settings.setValue("shell.respect_user_env", checked)
            }
        }
        Item {
            objectName: "setting_shell.default_profile"
            property string configKey: "shell.default_profile"
            Layout.fillWidth: true
            implicitHeight: 58
            ColumnLayout {
                anchors.fill: parent
                Label { text: "Default profile for new terminals"; color: page.cMuted; font.pixelSize: 12 }
                PCombo {
                    objectName: "control_shell.default_profile"
                    Accessible.name: "Default profile"
                    Accessible.description: "Profile used for new terminal panes and tabs"
                    Layout.preferredWidth: 240
                    model: page.settings ? (page.settings.revision, page.settings.profileNames()) : []
                    currentIndex: page.settings ? Math.max(0, model.indexOf(page.settings.values["shell.default_profile"])) : 0
                    onActivated: function (index) { if (page.settings) page.settings.setValue("shell.default_profile", currentText) }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: page.cBorder }
        Label { text: "Profiles"; color: page.cFg; font.pixelSize: 14; font.bold: true }

        RowLayout {
            spacing: 8
            Label { text: "Edit profile:"; color: page.cMuted; font.pixelSize: 12 }
            PCombo {
                id: profileSelect
                objectName: "profileSelect"
                Accessible.name: "Edit profile"
                Accessible.description: "Select the profile to edit or remove"
                Layout.preferredWidth: 220
                model: page.settings ? (page.settings.revision, page.settings.profileNames()) : []
                currentIndex: page.selectedProfile
                onActivated: function (index) { page.selectedProfile = index; page.loadSelected() }
            }
        }

        GridLayout {
            columns: 2
            columnSpacing: 10
            rowSpacing: 6
            Layout.fillWidth: true

            Label { text: "Name"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: nameField; objectName: "profileName"; Accessible.name: "Name"; Layout.fillWidth: true }
            Label { text: "Shell (empty = auto-detect)"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: shellField; objectName: "profileShell"; Accessible.name: "Shell"; Layout.fillWidth: true }
            Label { text: "Working directory"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: cwdField; objectName: "profileCwd"; Accessible.name: "Working directory"; Layout.fillWidth: true }
            Label { text: "Arguments (space-separated)"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: argsField; objectName: "profileArgs"; Accessible.name: "Arguments"; Layout.fillWidth: true }
            Label { text: "Environment (KEY=VALUE per line)"; color: page.cMuted; font.pixelSize: 12 }
            PArea { id: envArea; objectName: "profileEnv"; Accessible.name: "Environment variables"; Accessible.description: "One KEY=VALUE pair per line"; Layout.fillWidth: true; Layout.preferredHeight: 56; font.family: "monospace" }
            Label { text: "Login shell"; color: page.cMuted; font.pixelSize: 12 }
            PCheck { id: loginBox; objectName: "profileLogin"; Accessible.name: "Login shell"; Accessible.description: "Start this shell as a login shell" }
            Label { text: "Theme override"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: themeField; objectName: "profileTheme"; Accessible.name: "Theme override"; Layout.fillWidth: true; placeholderText: "(use global)" }
            Label { text: "Font override"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: fontFamilyField; objectName: "profileFontFamily"; Accessible.name: "Font family override"; Layout.fillWidth: true; placeholderText: "(use global)" }
            Label { text: "Font size override (0 = global)"; color: page.cMuted; font.pixelSize: 12 }
            PField { id: fontSizeField; objectName: "profileFontSize"; Accessible.name: "Font size override"; Layout.preferredWidth: 100 }
        }

        RowLayout {
            spacing: 8
            PButton {
                objectName: "saveProfileButton"
                Accessible.name: "Save profile"
                Accessible.description: "Save changes to the selected shell profile"
                primary: true
                text: "Save profile"
                onClicked: {
                    if (!page.settings) return
                    const fs = parseFloat(fontSizeField.text)
                    const ok = page.settings.updateProfile(page.selectedProfile, {
                        name: nameField.text,
                        shell: shellField.text,
                        cwd: cwdField.text,
                        args: argsField.text,
                        env: envArea.text,
                        login_shell: loginBox.checked,
                        theme: themeField.text,
                        font_family: fontFamilyField.text,
                        font_size: isNaN(fs) ? 0 : fs
                    })
                    profileInfo.text = ok ? "Profile saved" : page.settings.lastError
                }
            }
            PButton {
                objectName: "removeProfileButton"
                Accessible.name: "Remove profile"
                Accessible.description: "Delete the selected shell profile"
                text: "Remove profile"
                onClicked: {
                    if (!page.settings) return
                    const ok = page.settings.removeProfile(page.selectedProfile)
                    if (ok) {
                        const n = page.settings.profiles().length
                        page.selectedProfile = Math.max(0, Math.min(page.selectedProfile, n - 1))
                    }
                    profileInfo.text = ok ? "Profile removed" : page.settings.lastError
                }
            }
            PField { id: newProfileName; objectName: "newProfileName"; Accessible.name: "New profile name"; Layout.preferredWidth: 150; placeholderText: "New profile name" }
            PButton {
                objectName: "addProfileButton"
                Accessible.name: "Add profile"
                Accessible.description: "Create a new shell profile with the entered name"
                text: "Add profile"
                onClicked: {
                    if (!page.settings) return
                    const ok = page.settings.addProfile(newProfileName.text)
                    if (ok) {
                        page.selectedProfile = page.settings.profiles().length - 1
                        newProfileName.text = ""
                    }
                    profileInfo.text = ok ? "Profile added" : page.settings.lastError
                }
            }
        }
        Label { id: profileInfo; objectName: "profileInfo"; Accessible.role: Accessible.StaticText; Accessible.name: text; color: page.cMuted; font.pixelSize: 12; text: "" }
        Item { Layout.fillHeight: true }
    }
}
