// SPDX-License-Identifier: MIT
// Tiled pane layout: panes from Workspace.panesModel plus draggable dividers
// from Workspace.dividersModel (normalized rectangles). Dividers render as
// a hairline centered in a generous hit area.
import QtQuick
import Prism 1.0

Item {
    id: root
    property var workspace
    property bool draggingDivider: false
    objectName: "paneSplitView"

    Repeater {
        model: root.workspace ? root.workspace.panesModel : null
        delegate: Pane {
            objectName: "pane_" + model.sessionId
            x: model.x * root.width
            y: model.y * root.height
            width: model.w * root.width
            height: model.h * root.height
            Behavior on x { enabled: !root.draggingDivider; NumberAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
            Behavior on y { enabled: !root.draggingDivider; NumberAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
            Behavior on width { enabled: !root.draggingDivider; NumberAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
            Behavior on height { enabled: !root.draggingDivider; NumberAnimation { duration: (Motion.revision, Motion.duration("normal")); easing.type: Motion.easingType("standard") } }
            paneSession: model.session
            sessionId: model.sessionId
            paneTitle: model.title
            paneFocused: model.focused
            onActivated: root.workspace.focusPane(model.sessionId)
        }
    }

    Repeater {
        model: root.workspace ? root.workspace.dividersModel : null
        delegate: Item {
            id: handle
            objectName: "divider_" + model.nodeId
            property bool horizontalSplit: model.dir === "h"
            x: horizontalSplit ? (model.x + model.w * model.ratio) * root.width - 4 : model.x * root.width
            y: horizontalSplit ? model.y * root.height : (model.y + model.h * model.ratio) * root.height - 4
            width: horizontalSplit ? 8 : model.w * root.width
            height: horizontalSplit ? model.h * root.height : 8
            z: 10

            Rectangle {
                anchors.centerIn: parent
                width: handle.horizontalSplit ? (drag.containsMouse || drag.pressed ? 2 : 1) : parent.width
                height: handle.horizontalSplit ? parent.height : (drag.containsMouse || drag.pressed ? 2 : 1)
                color: drag.pressed ? app.themeUiAccent
                                     : (drag.containsMouse
                                            ? Qt.rgba(app.themeUiAccent.r, app.themeUiAccent.g, app.themeUiAccent.b, 0.7)
                                            : Qt.rgba(app.themeUiBorder.r, app.themeUiBorder.g, app.themeUiBorder.b, 0.8))
                Behavior on color {
                    ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                }
                Behavior on width {
                    NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                }
                Behavior on height {
                    NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
                }
            }

            // Grab grip: a short accent pill centered on the divider,
            // visible only while hovered/dragging so the split stays clean.
            Rectangle {
                visible: drag.containsMouse || drag.pressed
                anchors.centerIn: parent
                width: handle.horizontalSplit ? 3 : 24
                height: handle.horizontalSplit ? 24 : 3
                radius: 2
                color: app.themeUiAccent
            }

            MouseArea {
                id: drag
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: handle.horizontalSplit ? Qt.SplitHCursor : Qt.SplitVCursor

                onPressed: root.draggingDivider = true
                onReleased: root.draggingDivider = false
                onCanceled: root.draggingDivider = false

                onPositionChanged: function (mouse) {
                    if (!pressed) return
                    const p = mapToItem(root, mouse.x, mouse.y)
                    if (p.x < 0 || p.y < 0 || p.x > root.width || p.y > root.height) return
                    let ratio
                    if (handle.horizontalSplit) {
                        ratio = (p.x / root.width - model.x) / model.w
                    } else {
                        ratio = (p.y / root.height - model.y) / model.h
                    }
                    root.workspace.setDivider(model.nodeId, ratio)
                }
            }
        }
    }
}
