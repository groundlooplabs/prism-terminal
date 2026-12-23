// SPDX-License-Identifier: MIT
// Compact themed combo box: 30px field with small chevron and a themed
// popup list. Keeps the ComboBox API (model/currentIndex/currentText,
// editable/editText, activated) from the base type.
import QtQuick
import QtQuick.Controls
import Prism 1.0

ComboBox {
    id: control
    implicitHeight: 30
    leftPadding: 9
    rightPadding: 26
    font.pixelSize: 12

    background: Rectangle {
        radius: 8
        color: control.hovered && !control.activeFocus ? control.palette.alternateBase : control.palette.base
        border.width: control.activeFocus || control.popup.visible ? 2 : 1
        border.color: control.activeFocus || control.popup.visible ? control.palette.highlight : control.palette.mid
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
        Behavior on border.color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
    }

    indicator: Text {
        x: control.width - width - 10
        y: control.topPadding + (control.availableHeight - height) / 2
        text: "\u25be"
        color: control.popup.visible || control.activeFocus ? control.palette.highlight
                                                             : (control.hovered ? control.palette.windowText : control.palette.mid)
        font.pixelSize: 13
        Behavior on color {
            ColorAnimation { duration: (Motion.revision, Motion.duration("fast")); easing.type: Motion.easingType("standard") }
        }
    }

    popup: Popup {
        y: control.height + 2
        width: control.width
        implicitHeight: Math.min(252, contentItem.implicitHeight)
        padding: 4

        background: Rectangle {
            radius: 10
            color: control.palette.window
            border.color: control.palette.mid
        }

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            ScrollIndicator.vertical: ScrollIndicator { }

            delegate: ItemDelegate {
                width: ListView.view.width
                text: control.textAt(index)
                font: control.font
                highlighted: control.highlightedIndex === index
                contentItem: Text {
                    text: control.textAt(index)
                    font: control.font
                    color: parent.highlighted ? control.palette.highlightedText : control.palette.text
                    verticalAlignment: Text.AlignVCenter
                }
                background: Rectangle {
                    radius: 6
                    color: parent.highlighted ? control.palette.highlight : "transparent"
                }
            }
        }
    }
}
