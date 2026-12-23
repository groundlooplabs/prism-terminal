// SPDX-License-Identifier: MIT
// Compact themed button: 28px flat button following the inherited palette.
// Set `primary` for the main action of a dialog/page (accent fill); the
// focus ring follows the palette highlight so keyboard focus is visible.
import QtQuick
import QtQuick.Controls
import Prism 1.0

Button {
    id: control
    implicitHeight: 28
    leftPadding: 10
    rightPadding: 10
    topPadding: 4
    bottomPadding: 4
    font.pixelSize: 12
    property bool primary: false
    opacity: enabled ? 1.0 : 0.45

    background: Rectangle {
        radius: 8
        color: control.primary
            ? (control.down ? control.palette.highlight
                            : (control.hovered ? Qt.lighter(control.palette.highlight, 1.12)
                                               : control.palette.highlight))
            : (control.down ? control.palette.highlight
                            : (control.hovered ? control.palette.alternateBase : control.palette.button))
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus || control.primary ? control.palette.highlight
                                                             : control.palette.mid
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
        Behavior on border.color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
    }

    contentItem: Text {
        text: control.text
        font: control.font
        color: (control.primary || control.down) ? control.palette.highlightedText : control.palette.buttonText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
