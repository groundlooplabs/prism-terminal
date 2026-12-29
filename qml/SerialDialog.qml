// SPDX-License-Identifier: MIT
// "New serial connection" dialog: port picker (auto-detected, refreshed while
// open, or typed by hand), the usual line settings and a few terminal options.
// Enter connects, Escape cancels.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Prism 1.0
import "settings/controls"

Item {
    id: root
    objectName: "serialDialog"
    property var appController
    property var ports: []
    property string error: ""
    visible: false
    z: 110
    Accessible.role: Accessible.Dialog
    Accessible.name: "New serial connection"

    readonly property var parities: ["none", "even", "odd"]
    readonly property var flows: ["none", "hardware", "software"]
    readonly property var enters: ["cr", "lf", "crlf"]

    function refreshPorts() {
        const found = appController.serialPorts()
        if (JSON.stringify(found) === JSON.stringify(ports)) return
        const typed = portBox.editText
        ports = found
        portBox.model = found.map(p => p.device)
        const index = portBox.find(typed)
        portBox.currentIndex = index
        // Keep what the user typed; fill in the first port if there is nothing.
        portBox.editText = typed.length > 0 ? typed : (found.length > 0 ? found[0].device : "")
    }

    function load() {
        const d = appController.serialDefaults()
        error = ""
        ports = []
        portBox.model = []
        portBox.editText = d.device
        refreshPorts()
        // A remembered adapter that is gone must not hide one that is present.
        if (ports.length > 0 && !ports.some(p => p.device === portBox.editText) && d.remembered)
            portBox.editText = ports[0].device
        baudBox.editText = String(d.baud)
        dataBox.currentIndex = dataBox.find(String(d.dataBits))
        parityBox.currentIndex = parities.indexOf(d.parity)
        stopBox.currentIndex = stopBox.find(String(d.stopBits))
        flowBox.currentIndex = flows.indexOf(d.flow)
        enterBox.currentIndex = enters.indexOf(d.enter)
        ctrlHCheck.checked = d.backspaceCtrlH
        echoCheck.checked = d.localEcho
        crCheck.checked = d.implicitCr
        reconnectCheck.checked = d.autoReconnect
    }

    // Enter connects from any control, except that it picks the highlighted
    // entry while a list is open and still cancels on the Cancel button.
    Shortcut {
        sequences: ["Return", "Enter"]
        enabled: root.visible && ![portBox, baudBox, dataBox, parityBox, stopBox, flowBox, enterBox]
            .some(box => box.popup.visible)
        onActivated: cancelButton.activeFocus ? root.appController.closeSerialDialog() : root.connectPort()
    }

    function connectPort() {
        error = appController.connectSerial({
            device: portBox.editText.trim(),
            baud: Number(baudBox.editText),
            dataBits: Number(dataBox.currentText),
            parity: parities[parityBox.currentIndex],
            stopBits: Number(stopBox.currentText),
            flow: flows[flowBox.currentIndex],
            enter: enters[enterBox.currentIndex],
            backspaceCtrlH: ctrlHCheck.checked,
            localEcho: echoCheck.checked,
            implicitCr: crCheck.checked,
            autoReconnect: reconnectCheck.checked
        })
    }

    function description(device) {
        const match = ports.find(p => p.device === device)
        if (match) return match.description.length > 0 ? match.description : "Serial port"
        if (ports.length === 0) return "No serial device detected. Plug one in, or type its path."
        return "Not in the detected list; it will be opened as typed."
    }

    onVisibleChanged: {
        if (visible) {
            load()
            Qt.callLater(() => portBox.contentItem.forceActiveFocus())
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.visible
        onTriggered: root.refreshPorts()
    }

    Rectangle {
        Accessible.ignored: true
        anchors.fill: parent
        color: "#000000"
        opacity: 0.45
    }
    MouseArea {
        anchors.fill: parent
        onClicked: root.appController.closeSerialDialog()
        onWheel: wheel => wheel.accepted = true
    }

    Rectangle {
        id: card
        objectName: "serialCard"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(parent.width - 24, 480)
        height: Math.min(parent.height - 24, form.implicitHeight + 36)
        radius: 14
        color: app.themeSurface
        border.color: app.themeUiBorder
        clip: true

        MouseArea { anchors.fill: parent }

        // Controls inherit their palette from the nearest Control ancestor.
        Control {
            anchors.fill: parent
            padding: 18
            palette.windowText: app.themeUiFg
            palette.text: app.themeUiFg
            palette.base: app.themeBackground
            palette.alternateBase: app.themeSurfaceHover
            palette.window: app.themeSurface
            palette.highlight: app.themeUiAccent
            palette.highlightedText: app.themeBackground
            palette.button: app.themeSurface
            palette.buttonText: app.themeUiFg
            palette.mid: app.themeUiBorder
            palette.dark: app.themeUiBorder

            // Scrolls when the window is too short for the whole form.
            contentItem: Flickable {
                contentHeight: form.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                ColumnLayout {
                    id: form
                    width: parent.width
                    spacing: 10

                    Text {
                        text: "New serial connection"
                        color: app.themeUiFg
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    RowLayout {
                        spacing: 8
                        PCombo {
                            id: portBox
                            objectName: "serialPort"
                            Accessible.name: "Serial port"
                            Layout.fillWidth: true
                            editable: true
                            onEditTextChanged: root.error = ""
                        }
                        PButton {
                            objectName: "serialRefresh"
                            text: "Refresh"
                            onClicked: root.refreshPorts()
                        }
                    }
                    Text {
                        objectName: "serialPortHint"
                        Layout.fillWidth: true
                        text: root.description(portBox.editText)
                        textFormat: Text.PlainText
                        color: app.themeUiMuted
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                    }

                    GridLayout {
                        columns: 3
                        columnSpacing: 10
                        rowSpacing: 4
                        Layout.fillWidth: true

                        component Caption: Text {
                            color: app.themeUiMuted
                            font.pixelSize: 11
                        }

                        Caption { text: "Baud rate" }
                        Caption { text: "Data bits" }
                        Caption { text: "Parity" }
                        PCombo {
                            id: baudBox
                            objectName: "serialBaud"
                            Accessible.name: "Baud rate"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 140
                            editable: true
                            validator: IntValidator { bottom: 1; top: 20000000 }
                            model: ["9600", "19200", "38400", "57600", "115200", "230400", "460800", "921600", "1500000"]
                        }
                        PCombo {
                            id: dataBox
                            objectName: "serialDataBits"
                            Accessible.name: "Data bits"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 140
                            model: ["5", "6", "7", "8"]
                        }
                        PCombo {
                            id: parityBox
                            objectName: "serialParity"
                            Accessible.name: "Parity"
                            Layout.fillWidth: true
                            Layout.preferredWidth: 140
                            model: ["None", "Even", "Odd"]
                        }

                        Caption { text: "Stop bits" }
                        Caption { text: "Flow control" }
                        Caption { text: "Enter sends" }
                        PCombo {
                            id: stopBox
                            objectName: "serialStopBits"
                            Accessible.name: "Stop bits"
                            Layout.fillWidth: true
                            model: ["1", "2"]
                        }
                        PCombo {
                            id: flowBox
                            objectName: "serialFlow"
                            Accessible.name: "Flow control"
                            Layout.fillWidth: true
                            model: ["None", "RTS/CTS", "XON/XOFF"]
                        }
                        PCombo {
                            id: enterBox
                            objectName: "serialEnter"
                            Accessible.name: "Enter sends"
                            Layout.fillWidth: true
                            model: ["CR", "LF", "CR LF"]
                        }
                    }

                    GridLayout {
                        columns: 2
                        columnSpacing: 16
                        PCheck { id: reconnectCheck; objectName: "serialReconnect"; text: "Reconnect automatically" }
                        PCheck { id: echoCheck; objectName: "serialEcho"; text: "Local echo" }
                        PCheck { id: crCheck; objectName: "serialImplicitCr"; text: "Return on line feed" }
                        PCheck { id: ctrlHCheck; objectName: "serialCtrlH"; text: "Backspace sends Ctrl+H" }
                    }

                    Text {
                        objectName: "serialError"
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                        Layout.fillWidth: true
                        visible: root.error.length > 0
                        text: root.error
                        textFormat: Text.PlainText
                        color: app.themeUiError
                        font.pixelSize: 12
                        wrapMode: Text.WordWrap
                    }

                    RowLayout {
                        spacing: 8
                        Text {
                            Layout.fillWidth: true
                            text: "\u21b5 connect   esc cancel"
                            color: app.themeUiMuted
                            font.pixelSize: 10
                        }
                        PButton {
                            id: cancelButton
                            objectName: "serialCancel"
                            text: "Cancel"
                            onClicked: root.appController.closeSerialDialog()
                        }
                        PButton {
                            objectName: "serialConnect"
                            text: "Connect"
                            primary: true
                            onClicked: root.connectPort()
                        }
                    }
                }
            }
        }
    }
}
