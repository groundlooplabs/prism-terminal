// SPDX-License-Identifier: MIT
// Compact themed text area: TextArea API with a flat themed background.
import QtQuick
import QtQuick.Controls
import Prism 1.0

TextArea {
    id: control
    leftPadding: 9
    rightPadding: 9
    topPadding: 7
    bottomPadding: 7
    font.pixelSize: 12
    color: control.palette.text
    selectionColor: control.palette.highlight
    selectedTextColor: control.palette.highlightedText

    background: Rectangle {
        radius: 8
        color: control.hovered && !control.activeFocus ? control.palette.alternateBase : control.palette.base
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? control.palette.highlight : control.palette.mid
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
        Behavior on border.color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
    }
}
