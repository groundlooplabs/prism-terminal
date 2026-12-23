// SPDX-License-Identifier: MIT
// Compact themed checkbox: 16px box with accent fill and checkmark,
// 22px row height, following the inherited palette.
import QtQuick
import QtQuick.Controls
import Prism 1.0

CheckBox {
    id: control
    implicitHeight: 22
    spacing: 8
    font.pixelSize: 12

    indicator: Rectangle {
        x: control.leftPadding
        y: control.topPadding + (control.availableHeight - height) / 2
        width: 16
        height: 16
        radius: 5
        color: control.checked ? control.palette.highlight : control.palette.base
        border.width: control.activeFocus ? 2 : 1
        border.color: control.checked || control.activeFocus ? control.palette.highlight
                    : (control.hovered ? control.palette.windowText : control.palette.mid)
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
        Behavior on border.color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }

        Text {
            anchors.centerIn: parent
            visible: control.checked
            text: "\u2713"
            color: control.palette.highlightedText
            font.pixelSize: 11
            font.bold: true
        }
    }

    contentItem: Text {
        anchors.left: parent.left
        anchors.leftMargin: control.leftPadding + 24
        anchors.right: parent.right
        anchors.rightMargin: control.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        text: control.text
        font: control.font
        color: control.enabled ? control.palette.windowText : control.palette.mid
        verticalAlignment: Text.AlignVCenter
    }
}
