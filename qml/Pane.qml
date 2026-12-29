// SPDX-License-Identifier: MIT
// Pane: the terminal surface for one session. Focus is indicated by a
// hairline accent-tinted ring (not a chunky border), and the visual bell
// flash respects the `terminal.bell` setting.
import QtQuick
import Prism 1.0

Item {
    id: pane
    property var paneSession
    property int sessionId: 0
    property string paneTitle: ""
    property bool paneFocused: false
    signal activated()
    Accessible.role: Accessible.Grouping
    Accessible.name: paneTitle.length > 0 ? paneTitle : "Terminal pane"

    opacity: 0
    scale: 0.99
    transformOrigin: Item.Center
    Behavior on opacity {
        NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
    }
    Behavior on scale {
        NumberAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("emphasized") }
    }
    Component.onCompleted: {
        opacity = 1
        scale = 1
        if (paneFocused) term.forceActiveFocus()
    }
    onPaneFocusedChanged: {
        if (paneFocused && !term.activeFocus) term.forceActiveFocus()
    }

    // Transparent: TerminalView's background quad is the single layer that
    // carries appearance.background_opacity (see Shell.qml).
    Rectangle {
        objectName: "paneBackground_" + pane.sessionId
        Accessible.ignored: true
        anchors.fill: parent
        color: "transparent"
    }

    TerminalView {
        id: term
        objectName: "terminal_" + pane.sessionId
        Accessible.role: Accessible.Terminal
        Accessible.name: "Terminal"
        Accessible.description: pane.paneTitle.length > 0 ? pane.paneTitle : "Terminal session output and input"
        Accessible.focusable: true
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: connectionBar.active ? connectionBar.top : parent.bottom
        session: pane.paneSession
        fontFamily: (typeof app !== "undefined" && app.terminalFontFamily) ? app.terminalFontFamily : "monospace"
        fontSize: (typeof app !== "undefined" && app.terminalFontSize > 0) ? app.terminalFontSize : 14
        lineHeight: (typeof app !== "undefined" && app.terminalLineHeight > 0) ? app.terminalLineHeight : 1.15
        ligatures: (typeof app !== "undefined") ? app.terminalLigatures : true
        padding: (typeof app !== "undefined" && app.terminalPadding >= 0) ? app.terminalPadding : 10.0
        copyOnSelect: (typeof app !== "undefined") ? app.terminalCopyOnSelect : false
        smoothScroll: !Motion.reduceMotion
        foreground: (typeof app !== "undefined" && app.themeForeground) ? app.themeForeground : "#e5e5e5"
        background: (typeof app !== "undefined" && app.themeBackground)
            ? Qt.rgba(app.themeBackground.r, app.themeBackground.g, app.themeBackground.b, app.backgroundOpacity)
            : "#121216"
        cursorColor: (typeof app !== "undefined" && app.themeCursor) ? app.themeCursor : "#ffffff"
        selectionColor: (typeof app !== "undefined" && app.themeSelection) ? app.themeSelection : "#3a4a6ab0"
        ansiPalette: (typeof app !== "undefined" && app.themePalette) ? app.themePalette : []
        confirmMultilinePaste: (typeof app !== "undefined") ? app.confirmMultilinePaste : true
        Behavior on foreground { ColorAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
        Behavior on background { ColorAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
        Behavior on cursorColor { ColorAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
        Behavior on selectionColor { ColorAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
        onActiveFocusChanged: {
            if (activeFocus) pane.activated()
        }
    }

    Loader {
        id: connectionBar
        readonly property bool serial: !!pane.paneSession && pane.paneSession.serial === true
        readonly property bool ssh: !!pane.paneSession && pane.paneSession.ssh === true
        active: serial || ssh
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: active ? 28 : 0
        sourceComponent: ssh ? sshBarComponent : serialBarComponent
    }
    Component { id: serialBarComponent; SerialBar { session: pane.paneSession } }
    Component { id: sshBarComponent; SshBar { session: pane.paneSession } }

    // Visual bell: a brief translucent flash triggered by Session::bell()
    // (suppressed when terminal.bell = false).
    Rectangle {
        id: bellFlash
        objectName: "bellFlash_" + pane.sessionId
        Accessible.ignored: true
        anchors.fill: parent
        color: "#ffffff"
        opacity: 0
        z: 4
        NumberAnimation {
            id: bellFlashAnim
            objectName: "bellFlashAnim_" + pane.sessionId
            target: bellFlash
            property: "opacity"
            from: 0.22
            to: 0
            duration: (Motion.revision, Motion.duration("flash"))
            easing.type: Motion.easingType("exit")
        }
    }
    Connections {
        target: pane.paneSession
        function onBell() {
            if (typeof app === "undefined" || app.terminalVisualBell) bellFlashAnim.restart()
        }
    }

    // Copy confirmation: shown briefly after this pane's session writes the
    // clipboard. It takes no input, so the terminal below stays usable.
    Rectangle {
        id: copyToast
        objectName: "copyToast_" + pane.sessionId
        property bool shown: false
        function show(text) {
            if (text.length === 0) return
            shown = true
            copyToastTimer.restart()
        }
        Accessible.role: Accessible.AlertMessage
        Accessible.name: "Copied to clipboard"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        // Stay clear of the shell's undo-close toast.
        anchors.bottomMargin: (typeof workspace !== "undefined" && workspace && workspace.canUndoClosePane) ? 64 : 18
        width: Math.min(copyToastLabel.implicitWidth + 28, parent.width - 16)
        height: 32
        radius: 10
        z: 7
        color: app.themeSurface
        border.color: app.themeUiBorder
        opacity: shown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
        }

        Text {
            id: copyToastLabel
            anchors.centerIn: parent
            width: Math.min(implicitWidth, parent.width - 16)
            text: "Copied to clipboard"
            color: app.themeUiFg
            font.pixelSize: 12
            elide: Text.ElideRight
        }

        Timer {
            id: copyToastTimer
            interval: 1500
            onTriggered: copyToast.shown = false
        }
    }
    Connections {
        target: pane.paneSession
        function onTextCopied(text) { copyToast.show(text) }
        // OSC 52 writes by programs; "p" and "s" are the primary selection.
        function onClipboardWritten(selection, text) {
            if (selection !== "p" && selection !== "s") copyToast.show(text)
        }
    }

    // Scrollback scrollbar: slim thumb at the right edge, shown while the
    // pane has history (hidden on the alternate screen). Dragging scrolls
    // the session viewport; wheel/highlight behavior is unchanged.
    Item {
        id: scrollbar
        objectName: "scrollbar_" + pane.sessionId
        Accessible.role: Accessible.ScrollBar
        Accessible.name: "Terminal scrollback"
        visible: term.scrollbackActive
        anchors.right: parent.right
        anchors.rightMargin: 3
        anchors.top: parent.top
        anchors.topMargin: 6
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 6
        width: 10
        z: 6
        // At the live bottom the thumb would sit still covering most of the
        // track, so fade it out entirely; it returns on hover/drag/scroll-up.
        opacity: sbArea.containsMouse || sbArea.pressed ? 1 : (term.scrollOffset === 0 ? 0 : 0.45)
        Behavior on opacity {
            NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
        readonly property real totalLines: Math.max(1, term.scrollbackLines + term.rows)
        readonly property real thumbHeight: Math.max(28, height * term.rows / totalLines)
        readonly property real thumbY: term.scrollbackLines > 0
            ? ((term.scrollbackLines - term.scrollOffset) / term.scrollbackLines) * Math.max(0, height - thumbHeight)
            : 0
        property real pressY: 0
        property int pressOffset: 0

        Rectangle {
            anchors.fill: parent
            radius: 5
            visible: sbArea.containsMouse || sbArea.pressed
            color: Qt.rgba(app.themeUiFg.r, app.themeUiFg.g, app.themeUiFg.b, 0.08)
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            y: scrollbar.thumbY
            width: 4
            height: scrollbar.thumbHeight
            radius: 2
            color: sbArea.pressed ? app.themeUiAccent : Qt.rgba(app.themeUiMuted.r, app.themeUiMuted.g, app.themeUiMuted.b, 0.85)
        }

        MouseArea {
            id: sbArea
            anchors.fill: parent
            hoverEnabled: true
            onPressed: function (mouse) {
                scrollbar.pressY = mouse.y
                scrollbar.pressOffset = term.scrollOffset
            }
            onPositionChanged: function (mouse) {
                if (!pressed || !pane.paneSession) return
                const delta = Math.round((scrollbar.pressY - mouse.y) / Math.max(1, height) * scrollbar.totalLines)
                const target = Math.max(0, Math.min(term.scrollbackLines, scrollbar.pressOffset + delta))
                const step = target - term.scrollOffset
                if (step !== 0) pane.paneSession.scrollBy(step)
            }
        }
    }

    // Hairline focus ring: accent-tinted on the focused pane, a faint
    // theme border otherwise, so splits read as one surface.
    Rectangle {
        objectName: "paneFocusRing_" + pane.sessionId
        Accessible.ignored: true
        anchors.fill: parent
        color: "transparent"
        border.width: 1
        border.color: pane.paneFocused
            ? Qt.rgba(app.themeUiAccent.r, app.themeUiAccent.g, app.themeUiAccent.b, 0.65)
            : Qt.rgba(app.themeUiBorder.r, app.themeUiBorder.g, app.themeUiBorder.b, 0.45)
        z: 5
        Behavior on border.color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
    }

    Connections {
        target: typeof app !== "undefined" ? app : null
        function onSettingsOpenChanged() {
            if (!app.settingsOpen && pane.paneFocused) term.forceActiveFocus()
        }
        function onSshDialogOpenChanged() {
            if (!app.sshDialogOpen && pane.paneFocused) term.forceActiveFocus()
        }
        function onSerialDialogOpenChanged() {
            if (!app.serialDialogOpen && pane.paneFocused) term.forceActiveFocus()
        }
    }

    // The shell owns the confirmation dialog: forward the view's multi-line
    // paste request to AppController (which shows Shell's pasteConfirm and
    // pastes into the active session on accept), then drop the view stash.
    Connections {
        target: term
        function onMultiLinePasteRequested(text) {
            if (typeof app !== "undefined" && app) {
                app.pasteText(text)
                term.rejectPendingPaste()
            }
        }
    }
}
