// SPDX-License-Identifier: MIT
// Compact themed text field: same API as TextField (text, validator,
// editingFinished, ...) with a flat 30px box that follows the palette
// inherited from the settings panel instead of the chunky Basic style.
import QtQuick
import QtQuick.Controls
import Prism 1.0

TextField {
    id: control
    implicitHeight: 30
    leftPadding: 9
    rightPadding: 9
    topPadding: 4
    bottomPadding: 4
    font.pixelSize: 12
    color: control.palette.text
    placeholderTextColor: control.palette.mid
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
