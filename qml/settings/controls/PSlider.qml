// SPDX-License-Identifier: MIT
// Compact themed slider: 4px track with accent fill and a 12px handle
// (14px while pressed/hovered) instead of the Basic style's oversized knob.
import QtQuick
import QtQuick.Controls
import Prism 1.0

Slider {
    id: control
    implicitHeight: 22

    handle: Rectangle {
        x: control.leftPadding + control.visualPosition * (control.availableWidth - width)
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: control.pressed || control.hovered ? 14 : 12
        implicitHeight: control.pressed || control.hovered ? 14 : 12
        radius: height / 2
        color: control.palette.highlight
        border.width: 1
        border.color: control.palette.mid
        Behavior on implicitWidth {
            NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
        Behavior on implicitHeight {
            NumberAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
    }

    background: Rectangle {
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        implicitWidth: 200
        implicitHeight: 4
        width: control.availableWidth
        height: 4
        radius: 2
        color: control.palette.mid

        Rectangle {
            width: control.visualPosition * parent.width
            height: parent.height
            radius: 2
            color: control.palette.highlight
        }
    }
}
