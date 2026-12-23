// SPDX-License-Identifier: MIT
// In-terminal find bar (T2.6 + T3.2 integration), with literal/regex and
// case-sensitivity toggles wired to Session::search.
import QtQuick
import Prism 1.0

Rectangle {
    id: root
    objectName: "searchBar"
    property var workspace
    property bool regexMode: false
    property bool caseSensitive: false
    // Shrink on narrow windows instead of overflowing the right edge; the
    // query field below absorbs the difference.
    width: Math.min(452, Math.max(340, parent ? parent.width - 24 : 452))
    height: 38
    radius: 10
    color: app.themeSurface
    border.color: app.themeUiBorder
    z: 50

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 4
        radius: 10
        color: Qt.rgba(0, 0, 0, 0.35)
        z: -1
    }
    opacity: 0
    Accessible.role: Accessible.ToolBar
    Accessible.name: "Find in terminal"
    states: State {
        name: "open"
        when: root.visible
        PropertyChanges { target: root; opacity: 1 }
    }
    transitions: Transition {
        NumberAnimation { property: "opacity"; duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("enter") }
    }

    Row {
        anchors.fill: parent
        anchors.margins: 5
        spacing: 4

        Rectangle {
            width: Math.max(130, root.width - 202)
            height: parent.height
            radius: 7
            color: app.themeBackground
            border.width: query.activeFocus ? 2 : 1
            border.color: query.activeFocus ? app.themeUiAccent : app.themeUiBorder
            Behavior on border.color {
                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
            }

            Text {
                visible: query.text.length === 0
                anchors.left: parent.left
                anchors.leftMargin: 9
                anchors.verticalCenter: parent.verticalCenter
                text: "Search terminal"
                color: app.themeUiMuted
                font.pixelSize: 12
            }

            TextInput {
                id: query
                objectName: "searchInput"
                Accessible.role: Accessible.EditableText
                Accessible.name: "Search terminal"
                Accessible.description: "Enter to find next match, Shift+Enter for previous, Escape to close"
                anchors.fill: parent
                anchors.leftMargin: 9
                anchors.rightMargin: 9
                verticalAlignment: TextInput.AlignVCenter
                color: app.themeUiFg
                font.pixelSize: 13
                clip: true
                selectByMouse: true

                onTextChanged: root.runSearch()
                Keys.onReturnPressed: function (event) {
                    if (event && (event.modifiers & Qt.ShiftModifier)) root.step(-1)
                    else root.step(1)
                }
                Keys.onEnterPressed: root.step(1)
                Keys.onEscapePressed: root.closed()
            }
        }

        Rectangle {
            objectName: "searchCaseSensitive"
            Accessible.role: Accessible.Button
            Accessible.name: "Case sensitive"
            Accessible.focusable: true
            activeFocusOnTab: true
            width: 28
            height: 28
            radius: 6
            anchors.verticalCenter: parent.verticalCenter
            color: root.caseSensitive ? app.themeAccentTint : (caseMouse.containsMouse ? app.themeSurfaceHover : "transparent")
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus || root.caseSensitive ? app.themeUiAccent : "transparent"
            Keys.onReturnPressed: { root.caseSensitive = !root.caseSensitive; root.runSearch() }
            Keys.onEnterPressed: { root.caseSensitive = !root.caseSensitive; root.runSearch() }
            Keys.onSpacePressed: { root.caseSensitive = !root.caseSensitive; root.runSearch() }
            Behavior on color {
                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
            }

            Text {
                anchors.centerIn: parent
                text: "Aa"
                color: root.caseSensitive ? app.themeUiAccent : app.themeUiMuted
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
            MouseArea {
                id: caseMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    root.caseSensitive = !root.caseSensitive
                    root.runSearch()
                }
            }
        }

        Rectangle {
            objectName: "searchRegex"
            Accessible.role: Accessible.Button
            Accessible.name: "Regular expression"
            Accessible.focusable: true
            activeFocusOnTab: true
            width: 28
            height: 28
            radius: 6
            anchors.verticalCenter: parent.verticalCenter
            color: root.regexMode ? app.themeAccentTint : (regexMouse.containsMouse ? app.themeSurfaceHover : "transparent")
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus || root.regexMode ? app.themeUiAccent : "transparent"
            Keys.onReturnPressed: { root.regexMode = !root.regexMode; root.runSearch() }
            Keys.onEnterPressed: { root.regexMode = !root.regexMode; root.runSearch() }
            Keys.onSpacePressed: { root.regexMode = !root.regexMode; root.runSearch() }
            Behavior on color {
                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
            }

            Text {
                anchors.centerIn: parent
                text: ".*"
                color: root.regexMode ? app.themeUiAccent : app.themeUiMuted
                font.family: "monospace"
                font.pixelSize: 11
                font.weight: Font.DemiBold
            }
            MouseArea {
                id: regexMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: {
                    root.regexMode = !root.regexMode
                    root.runSearch()
                }
            }
        }

        Text {
            id: countLabel
            objectName: "searchCount"
            Accessible.role: Accessible.StaticText
            Accessible.name: "Match count " + text
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            text: {
                const s = root.workspace ? root.workspace.activeSession : null
                if (!s || s.searchTotal <= 0) return "0/0"
                return (s.searchCurrent + 1) + "/" + s.searchTotal
            }
            color: {
                const s = root.workspace ? root.workspace.activeSession : null
                const a = s && s.searchTotal > 0 ? 1 : 0.55
                return Qt.rgba(app.themeUiMuted.r, app.themeUiMuted.g, app.themeUiMuted.b, a)
            }
            font.pixelSize: 12
        }

        Rectangle {
            objectName: "searchPrev"
            Accessible.role: Accessible.Button
            Accessible.name: "Previous match"
            Accessible.focusable: true
            activeFocusOnTab: true
            width: 26
            height: 26
            radius: 6
            color: prevMouse.containsMouse ? app.themeSurfaceHover : "transparent"
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus ? app.themeUiAccent : "transparent"
            Keys.onReturnPressed: root.step(-1)
            Keys.onEnterPressed: root.step(-1)
            Keys.onSpacePressed: root.step(-1)
            Behavior on color {
                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
            }
            anchors.verticalCenter: parent.verticalCenter
            Text {
                anchors.centerIn: parent
                text: "\u2191"
                color: app.themeUiFg
                font.pixelSize: 12
            }
            MouseArea {
                id: prevMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.step(-1)
            }
        }

        Rectangle {
            objectName: "searchNext"
            Accessible.role: Accessible.Button
            Accessible.name: "Next match"
            Accessible.focusable: true
            activeFocusOnTab: true
            width: 26
            height: 26
            radius: 6
            color: nextMouse.containsMouse ? app.themeSurfaceHover : "transparent"
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus ? app.themeUiAccent : "transparent"
            Keys.onReturnPressed: root.step(1)
            Keys.onEnterPressed: root.step(1)
            Keys.onSpacePressed: root.step(1)
            Behavior on color {
                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
            }
            anchors.verticalCenter: parent.verticalCenter
            Text {
                anchors.centerIn: parent
                text: "\u2193"
                color: app.themeUiFg
                font.pixelSize: 12
            }
            MouseArea {
                id: nextMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.step(1)
            }
        }

        Rectangle {
            objectName: "searchClose"
            Accessible.role: Accessible.Button
            Accessible.name: "Close search"
            Accessible.focusable: true
            activeFocusOnTab: true
            width: 26
            height: 26
            radius: 6
            color: closeMouse.containsMouse ? app.themeSurfaceHover : "transparent"
            border.width: activeFocus ? 2 : 1
            border.color: activeFocus ? app.themeUiAccent : "transparent"
            Keys.onReturnPressed: root.closed()
            Keys.onEnterPressed: root.closed()
            Keys.onSpacePressed: root.closed()
            Behavior on color {
                ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
            }
            anchors.verticalCenter: parent.verticalCenter
            Text {
                anchors.centerIn: parent
                text: "\u00d7"
                color: app.themeUiFg
                font.pixelSize: 14
            }
            MouseArea {
                id: closeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.closed()
            }
        }
    }

    signal closed()

    function runSearch() {
        const s = root.workspace ? root.workspace.activeSession : null
        if (!s) return
        if (query.text.length === 0) {
            s.clearSearch()
            return
        }
        s.search(query.text, root.regexMode, root.caseSensitive)
    }

    function step(delta) {
        const s = root.workspace ? root.workspace.activeSession : null
        if (!s) return
        if (delta > 0) s.searchNext()
        else s.searchPrevious()
    }

    onVisibleChanged: {
        if (visible) {
            query.text = ""
            root.regexMode = false
            root.caseSensitive = false
            query.forceActiveFocus()
        } else {
            query.focus = false
            const s = root.workspace ? root.workspace.activeSession : null
            if (s) s.clearSearch()
        }
    }
}
