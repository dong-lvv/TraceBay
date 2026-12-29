pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs

Window {
    id: win
    width: 980
    height: 660
    minimumWidth: 780
    minimumHeight: 540
    title: qsTr("串口调试助手 — TraceBay")
    color: Theme.windowBg
    visible: false

    property bool autoScroll: true
    property bool wordWrap: true
    property bool hexSend: false
    property string lineEnding: "CRLF"   // "NONE" | "CRLF" | "LF" | "CR"
    property string saveNotice: ""

    readonly property var baudPresets: [
        "1200", "2400", "4800", "9600", "19200", "38400",
        "57600", "115200", "230400", "460800", "921600", "1000000", "2000000"
    ]
    readonly property var dataBitsList: ["8", "7", "6", "5"]
    readonly property var parityList: ["None", "Odd", "Even"]
    readonly property var stopBitsList: ["1", "2"]
    readonly property var flowControlList: ["None", "RTS/CTS", "XON/XOFF"]
    readonly property var lineEndingLabels: ["\\r\\n (CRLF)", "\\n (LF)", "\\r (CR)", "无"]
    readonly property var lineEndingCodes: ["CRLF", "LF", "CR", "NONE"]

    function showAssistant() {
        serial.refreshPorts()
        show()
        Theme.syncNativeAppearance()
        raise()
        requestActivate()
    }

    function selectedPortPath() {
        if (portCombo.currentIndex >= 0 && portCombo.currentIndex < serial.availablePorts.length) {
            return serial.availablePorts[portCombo.currentIndex].path
        }
        return ""
    }

    function toggleConnection() {
        saveNotice = ""
        if (serial.connected) {
            serial.closePort()
            return
        }
        let portPath = selectedPortPath()
        let baud = parseInt(baudCombo.editText.trim())
        let dataBits = parseInt(dataBitsCombo.currentText)
        let parity = parityCombo.currentText
        let stopBits = parseInt(stopBitsCombo.currentText)
        let flow = flowCombo.currentText
        serial.openPort(portPath, baud, dataBits, parity, stopBits, flow)
    }

    function triggerSend() {
        saveNotice = ""
        serial.sendData(txInput.text, win.hexSend, win.lineEnding)
    }

    SerialManager {
        id: serial
    }

    FileDialog {
        id: saveLogDialog
        title: qsTr("保存串口接收日志")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("日志文件 (*.log *.txt)"), qsTr("所有文件 (*)")]
        onAccepted: {
            let res = serial.saveReceiveLog(selectedFile)
            win.saveNotice = res.ok
                             ? (qsTr("日志已保存至 ") + res.path)
                             : (res.error ? res.error : qsTr("保存失败"))
        }
    }

    FileDialog {
        id: sendFileDialog
        title: qsTr("选择要通过串口发送的文件")
        fileMode: FileDialog.OpenFile
        onAccepted: serial.sendFile(selectedFile)
    }

    // -------------------------------------------------------------------------
    // 复用轻量白色风格组件
    // -------------------------------------------------------------------------
    component SoftButton: Rectangle {
        id: sBtn
        property string text: ""
        property bool primary: false
        property bool danger: false
        property bool active: false
        property bool disabled: false
        signal clicked()

        implicitHeight: 28
        implicitWidth: sBtnLabel.implicitWidth + 20
        radius: 6
        opacity: disabled ? 0.48 : 1.0
        color: {
            if (danger)
                return (!disabled && sBtnMouse.containsMouse) ? Theme.dangerHover : Theme.danger
            if (primary)
                return (!disabled && sBtnMouse.containsMouse) ? Theme.accentHover : Theme.accent
            if (active)
                return Theme.accentSoft
            return (!disabled && sBtnMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg
        }
        border.width: (primary || danger) ? 0 : 1
        border.color: active ? Theme.accentBorder : Theme.borderStrong

        Text {
            id: sBtnLabel
            anchors.centerIn: parent
            text: sBtn.text
            font.pixelSize: 12
            font.weight: (sBtn.primary || sBtn.danger) ? Font.Medium : Font.Normal
            color: (sBtn.primary || sBtn.danger) ? "#FFFFFF" : (sBtn.active ? Theme.accent : Theme.textPrimary)
        }

        MouseArea {
            id: sBtnMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !sBtn.disabled
            cursorShape: sBtn.disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: sBtn.clicked()
        }
    }

    component CheckToggle: RowLayout {
        id: chk
        property bool checked: false
        property string label: ""
        property bool enabledState: true
        signal toggled()

        spacing: 6
        opacity: enabledState ? 1.0 : 0.5

        Rectangle {
            Layout.preferredWidth: 15
            Layout.preferredHeight: 15
            radius: 4
            color: chk.checked ? Theme.accent : Theme.inputBg
            border.width: 1
            border.color: chk.checked ? Theme.accent : Theme.borderStrong

            Text {
                visible: chk.checked
                anchors.centerIn: parent
                text: "✓"
                font.pixelSize: 10
                font.weight: Font.Bold
                color: "#FFFFFF"
            }

            MouseArea {
                anchors.fill: parent
                enabled: chk.enabledState
                cursorShape: chk.enabledState ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: chk.toggled()
            }
        }

        Text {
            text: chk.label
            font.pixelSize: 12
            color: Theme.textPrimary

            MouseArea {
                anchors.fill: parent
                enabled: chk.enabledState
                cursorShape: chk.enabledState ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: chk.toggled()
            }
        }
    }

    component LightCombo: ComboBox {
        id: lCombo
        implicitHeight: 32
        font.pixelSize: 12
        hoverEnabled: true

        HoverHandler {
            enabled: lCombo.enabled && !lCombo.editable
            cursorShape: Qt.PointingHandCursor
        }

        background: Rectangle {
            radius: 6
            color: !lCombo.enabled
                   ? Theme.buttonBg
                   : (lCombo.hovered && !lCombo.editable ? Theme.hoverBg : Theme.inputBg)
            border.width: 1
            border.color: (lCombo.activeFocus || lCombo.popup.visible)
                          ? Theme.accent
                          : (lCombo.hovered && lCombo.enabled ? Theme.accentBorder : Theme.borderStrong)
        }

        contentItem: TextInput {
            leftPadding: 10
            rightPadding: 32
            text: lCombo.editable ? lCombo.editText : lCombo.displayText
            font: lCombo.font
            color: lCombo.enabled ? Theme.textPrimary : Theme.textMuted
            verticalAlignment: Text.AlignVCenter
            readOnly: !lCombo.editable
            enabled: lCombo.editable
            selectByMouse: lCombo.editable
            clip: true
            onTextEdited: {
                if (lCombo.editable)
                    lCombo.editText = text
            }
        }

        indicator: Rectangle {
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.margins: 1
            width: 30
            radius: 5
            color: lCombo.enabled && (lCombo.hovered || lCombo.popup.visible) ? Theme.hoverBg : "transparent"

            Rectangle {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.topMargin: 5
                anchors.bottomMargin: 5
                width: 1
                color: Theme.borderSubtle
            }

            Text {
                anchors.centerIn: parent
                text: "▾"
                font.pixelSize: 14
                color: lCombo.enabled ? Theme.textSecondary : Theme.textMuted
            }
        }

        delegate: ItemDelegate {
            id: comboDel
            required property var modelData
            required property int index
            width: lCombo.popup.availableWidth
            height: 30
            highlighted: lCombo.highlightedIndex === index

            contentItem: Text {
                leftPadding: 10
                rightPadding: 10
                text: lCombo.textRole ? (comboDel.modelData[lCombo.textRole] !== undefined ? comboDel.modelData[lCombo.textRole] : "") : comboDel.modelData
                font.pixelSize: 12
                color: comboDel.highlighted ? (Theme.isDark ? "#FFFFFF" : Theme.accent) : Theme.textPrimary
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            background: Rectangle {
                radius: 4
                color: comboDel.highlighted ? Theme.activeItemBg : "transparent"
            }
        }

        popup: Popup {
            y: lCombo.height + 2
            width: Math.max(lCombo.width, 160)
            implicitHeight: Math.min(260, contentItem.implicitHeight + 8)
            padding: 4

            background: Rectangle {
                color: Theme.popupBg
                radius: 8
                border.width: 1
                border.color: Theme.borderStrong
            }

            contentItem: ListView {
                clip: true
                implicitHeight: contentHeight
                model: lCombo.popup.visible ? lCombo.delegateModel : null
                currentIndex: lCombo.highlightedIndex
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
            }
        }
    }

    // 添加快捷指令弹窗
    Popup {
        id: addCmdPopup
        modal: true
        focus: true
        width: 380
        padding: 0
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        anchors.centerIn: Overlay.overlay
        property bool newCmdHex: false

        Overlay.modal: Rectangle { color: Theme.overlayScrim }
        background: Rectangle {
            color: Theme.popupBg
            radius: 10
            border.width: 1
            border.color: Theme.borderStrong
        }

        contentItem: ColumnLayout {
            spacing: 0

            ColumnLayout {
                Layout.fillWidth: true
                Layout.margins: 18
                spacing: 10

                Text {
                    text: qsTr("添加快捷发送指令")
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                TextField {
                    id: cmdNameInput
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: qsTr("指令名称（例如：查询版本）")
                    leftPadding: 10
                    rightPadding: 10
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: cmdNameInput.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                }

                TextField {
                    id: cmdPayloadInput
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    font.family: Theme.monoFont
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: addCmdPopup.newCmdHex ? qsTr("HEX 内容，如 AA 55 01 0D 0A") : qsTr("发送内容，如 AT+GMR")
                    leftPadding: 10
                    rightPadding: 10
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: cmdPayloadInput.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                }

                CheckToggle {
                    checked: addCmdPopup.newCmdHex
                    label: qsTr("以 HEX 十六进制格式发送")
                    onToggled: addCmdPopup.newCmdHex = !addCmdPopup.newCmdHex
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8

                    Item { Layout.fillWidth: true }

                    SoftButton {
                        text: qsTr("取消")
                        onClicked: addCmdPopup.close()
                    }

                    SoftButton {
                        text: qsTr("添加")
                        primary: true
                        disabled: cmdPayloadInput.text.trim().length === 0
                        onClicked: {
                            serial.addQuickCommand(cmdNameInput.text, cmdPayloadInput.text, addCmdPopup.newCmdHex)
                            cmdNameInput.text = ""
                            cmdPayloadInput.text = ""
                            addCmdPopup.newCmdHex = false
                            addCmdPopup.close()
                        }
                    }
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // 主体左右布局：左侧串口参数与设置 | 右侧收发数据区
    // -------------------------------------------------------------------------
    RowLayout {
        anchors.fill: parent
        spacing: 0

        // =====================================================================
        // 左侧配置面板
        // =====================================================================
        Rectangle {
            Layout.preferredWidth: 256
            Layout.fillHeight: true
            color: Theme.sidebarBg

            ScrollView {
                anchors.fill: parent
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.margins: 14
                        spacing: 12

                        // 1. 串口选择
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true

                                Text {
                                    text: qsTr("串口设备")
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: Theme.textPrimary
                                    Layout.fillWidth: true
                                }

                                SoftButton {
                                    text: qsTr("刷新")
                                    implicitHeight: 22
                                    disabled: serial.connected
                                    onClicked: serial.refreshPorts()
                                }
                            }

                            LightCombo {
                                id: portCombo
                                Layout.fillWidth: true
                                Layout.preferredHeight: 36
                                enabled: !serial.connected
                                model: serial.availablePorts
                                textRole: "display"
                            }

                            Text {
                                visible: serial.availablePorts.length === 0
                                text: qsTr("未扫描到可用串口，请插入 USB-TTL / ST-Link 后点击刷新。")
                                font.pixelSize: 11
                                color: Theme.textMuted
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }
                        }

                        // 2. 串口通信参数
                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 10
                            rowSpacing: 8

                            Text { text: qsTr("波特率"); font.pixelSize: 12; color: Theme.textSecondary }
                            LightCombo {
                                id: baudCombo
                                Layout.fillWidth: true
                                enabled: !serial.connected
                                editable: true
                                model: win.baudPresets
                                currentIndex: 7 // 115200
                            }

                            Text { text: qsTr("数据位"); font.pixelSize: 12; color: Theme.textSecondary }
                            LightCombo {
                                id: dataBitsCombo
                                Layout.fillWidth: true
                                enabled: !serial.connected
                                model: win.dataBitsList
                                currentIndex: 0
                            }

                            Text { text: qsTr("校验位"); font.pixelSize: 12; color: Theme.textSecondary }
                            LightCombo {
                                id: parityCombo
                                Layout.fillWidth: true
                                enabled: !serial.connected
                                model: win.parityList
                                currentIndex: 0
                            }

                            Text { text: qsTr("停止位"); font.pixelSize: 12; color: Theme.textSecondary }
                            LightCombo {
                                id: stopBitsCombo
                                Layout.fillWidth: true
                                enabled: !serial.connected
                                model: win.stopBitsList
                                currentIndex: 0
                            }

                            Text { text: qsTr("流控制"); font.pixelSize: 12; color: Theme.textSecondary }
                            LightCombo {
                                id: flowCombo
                                Layout.fillWidth: true
                                enabled: !serial.connected
                                model: win.flowControlList
                                currentIndex: 0
                            }
                        }

                        // 3. 打开 / 关闭主按钮
                        SoftButton {
                            Layout.fillWidth: true
                            implicitHeight: 34
                            text: serial.connected ? qsTr("关闭串口") : qsTr("打开串口")
                            primary: !serial.connected
                            danger: serial.connected
                            disabled: !serial.connected && serial.availablePorts.length === 0
                            onClicked: win.toggleConnection()
                        }

                        // 硬件引脚控制（DTR / RTS）
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16

                            CheckToggle {
                                checked: serial.dtrEnabled
                                label: "DTR"
                                onToggled: serial.dtrEnabled = !serial.dtrEnabled
                            }

                            CheckToggle {
                                checked: serial.rtsEnabled
                                label: "RTS"
                                onToggled: serial.rtsEnabled = !serial.rtsEnabled
                            }

                            Item { Layout.fillWidth: true }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Theme.border
                        }

                        // 4. 接收显示设置
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: qsTr("接收设置")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: Theme.textPrimary
                            }

                            CheckToggle {
                                checked: serial.hexDisplay
                                label: qsTr("HEX 十六进制显示")
                                onToggled: serial.hexDisplay = !serial.hexDisplay
                            }

                            CheckToggle {
                                checked: serial.showTimestamp
                                label: qsTr("显示接收时间戳")
                                onToggled: serial.showTimestamp = !serial.showTimestamp
                            }

                            CheckToggle {
                                checked: serial.showTxEcho
                                label: qsTr("回显发送数据 [TX]")
                                onToggled: serial.showTxEcho = !serial.showTxEcho
                            }

                            CheckToggle {
                                checked: win.autoScroll
                                label: qsTr("自动滚动到底部")
                                onToggled: win.autoScroll = !win.autoScroll
                            }

                            CheckToggle {
                                checked: win.wordWrap
                                label: qsTr("长行自动换行")
                                onToggled: win.wordWrap = !win.wordWrap
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Theme.border
                        }

                        // 5. 日志导出
                        SoftButton {
                            Layout.fillWidth: true
                            text: qsTr("保存接收日志...")
                            disabled: serial.receiveText.length === 0
                            onClicked: saveLogDialog.open()
                        }
                    }
                }
            }

            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 1
                color: Theme.border
            }
        }

        // =====================================================================
        // 右侧主工作区：状态栏 + 接收窗口 + 快捷指令 + 发送窗口
        // =====================================================================
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // 顶部状态与统计栏
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                color: Theme.panelHeaderBg

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: serial.connected ? Theme.success : Theme.danger
                    }

                    Text {
                        text: serial.connected ? (qsTr("已连接  ") + serial.connectionSummary) : qsTr("未连接")
                        font.family: Theme.monoFont
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: serial.connected ? Theme.textPrimary : Theme.textSecondary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: "RX: " + serial.rxBytes + " B   TX: " + serial.txBytes + " B"
                        font.family: Theme.monoFont
                        font.pixelSize: 11
                        color: Theme.textSecondary
                    }

                    SoftButton {
                        text: qsTr("清零")
                        implicitHeight: 24
                        onClicked: serial.resetCounters()
                    }

                    SoftButton {
                        text: serial.displayPaused ? qsTr("继续显示") : qsTr("暂停显示")
                        implicitHeight: 24
                        active: serial.displayPaused
                        onClicked: serial.displayPaused = !serial.displayPaused
                    }

                    SoftButton {
                        text: qsTr("清空接收")
                        implicitHeight: 24
                        onClicked: serial.clearReceive()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: Theme.border
                }
            }

            // 错误 / 保存提示条
            Rectangle {
                visible: serial.lastError.length > 0 || win.saveNotice.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                color: serial.lastError.length > 0 ? Theme.dangerSoft : Theme.successSoft

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10

                    Text {
                        Layout.fillWidth: true
                        text: serial.lastError.length > 0 ? serial.lastError : win.saveNotice
                        font.pixelSize: 11
                        color: serial.lastError.length > 0 ? Theme.danger : Theme.success
                        elide: Text.ElideRight
                    }
                }
            }

            // 接收数据显示区
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.editorBg

                ScrollView {
                    anchors.fill: parent
                    clip: true

                    TextArea {
                        id: rxDisplay
                        readOnly: true
                        selectByMouse: true
                        wrapMode: win.wordWrap ? TextEdit.Wrap : TextEdit.NoWrap
                        background: null
                        leftPadding: 14
                        rightPadding: 14
                        topPadding: 10
                        bottomPadding: 10
                        font.family: Theme.monoFont
                        font.pixelSize: 12
                        color: Theme.textPrimary
                        selectionColor: Theme.selectionBg
                        selectedTextColor: Theme.textPrimary
                        text: serial.receiveText
                        onTextChanged: {
                            if (win.autoScroll)
                                cursorPosition = length
                        }
                    }
                }
            }

            // 快捷指令条
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 38
                color: Theme.surfaceCard

                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 1
                    color: Theme.border
                }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 6

                    Text {
                        text: qsTr("快捷指令:")
                        font.pixelSize: 11
                        color: Theme.textSecondary
                    }

                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: quickCmdRow.implicitWidth
                        contentHeight: height

                        RowLayout {
                            id: quickCmdRow
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6

                            Repeater {
                                model: serial.quickCommands

                                delegate: Rectangle {
                                    id: qChip
                                    required property int index
                                    required property var modelData
                                    Layout.preferredHeight: 24
                                    Layout.preferredWidth: qChipRow.implicitWidth + 14
                                    radius: 12
                                    color: qChipMouse.containsMouse ? Theme.accentSoft : Theme.buttonBg
                                    border.width: 1
                                    border.color: qChipMouse.containsMouse ? Theme.accent : Theme.borderStrong

                                    MouseArea {
                                        id: qChipMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (serial.connected) {
                                                serial.sendData(qChip.modelData.payload, Boolean(qChip.modelData.asHex), win.lineEnding)
                                            } else {
                                                txInput.text = qChip.modelData.payload
                                                win.hexSend = Boolean(qChip.modelData.asHex)
                                            }
                                        }
                                    }

                                    RowLayout {
                                        id: qChipRow
                                        anchors.centerIn: parent
                                        spacing: 4

                                        Text {
                                            text: qChip.modelData.name
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            color: Theme.textPrimary
                                        }

                                        Text {
                                            visible: Boolean(qChip.modelData.asHex)
                                            text: "HEX"
                                            font.pixelSize: 9
                                            font.weight: Font.Bold
                                            color: Theme.isDark ? "#4FC1FF" : Theme.accent
                                        }

                                        Text {
                                            text: "×"
                                            font.pixelSize: 11
                                            color: delCmdMouse.containsMouse ? Theme.danger : Theme.textMuted

                                            MouseArea {
                                                id: delCmdMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: serial.removeQuickCommand(qChip.index)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SoftButton {
                        text: qsTr("+ 添加")
                        implicitHeight: 24
                        onClicked: addCmdPopup.open()
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: Theme.border
                }
            }

            // 发送输入与控制区
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 162
                color: Theme.editorBg

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // 发送文本输入框
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true

                        TextArea {
                            id: txInput
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            background: null
                            leftPadding: 14
                            rightPadding: 14
                            topPadding: 10
                            bottomPadding: 10
                            font.family: Theme.monoFont
                            font.pixelSize: 12
                            color: Theme.textPrimary
                            placeholderTextColor: Theme.textMuted
                            placeholderText: win.hexSend
                                             ? qsTr("输入 HEX 字节，例如：AA 55 01 02 0D 0A（⌘+回车 快速发送）")
                                             : qsTr("输入要发送的串口文本数据（⌘+回车 快速发送）")
                            selectionColor: Theme.selectionBg
                            selectedTextColor: Theme.textPrimary

                            Keys.onPressed: function(event) {
                                if ((event.modifiers & Qt.ControlModifier)
                                    && (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)) {
                                    win.triggerSend()
                                    event.accepted = true
                                }
                            }
                        }
                    }

                    // 发送控制底栏
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        color: Theme.surfaceCard

                        Rectangle {
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: 1
                            color: Theme.borderSubtle
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            spacing: 10

                            CheckToggle {
                                checked: win.hexSend
                                label: qsTr("HEX 发送")
                                onToggled: win.hexSend = !win.hexSend
                            }

                            RowLayout {
                                visible: !win.hexSend
                                spacing: 4

                                Text {
                                    text: qsTr("结尾:")
                                    font.pixelSize: 11
                                    color: Theme.textSecondary
                                }

                                LightCombo {
                                    id: eolCombo
                                    Layout.preferredWidth: 108
                                    implicitHeight: 26
                                    model: win.lineEndingLabels
                                    currentIndex: 0
                                    onCurrentIndexChanged: {
                                        if (currentIndex >= 0 && currentIndex < win.lineEndingCodes.length)
                                            win.lineEnding = win.lineEndingCodes[currentIndex]
                                    }
                                }
                            }

                            // 定时循环发送
                            RowLayout {
                                spacing: 5

                                CheckToggle {
                                    checked: serial.autoRepeatActive
                                    label: qsTr("定时")
                                    enabledState: serial.connected
                                    onToggled: {
                                        if (serial.autoRepeatActive) {
                                            serial.stopAutoRepeat()
                                        } else {
                                            let ms = parseInt(intervalField.text)
                                            if (isNaN(ms) || ms < 20)
                                                ms = 1000
                                            intervalField.text = String(ms)
                                            serial.startAutoRepeat(txInput.text, win.hexSend, win.lineEnding, ms)
                                        }
                                    }
                                }

                                TextField {
                                    id: intervalField
                                    Layout.preferredWidth: 56
                                    Layout.preferredHeight: 24
                                    enabled: !serial.autoRepeatActive
                                    text: "1000"
                                    font.family: Theme.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textPrimary
                                    horizontalAlignment: Text.AlignHCenter
                                    selectByMouse: true
                                    background: Rectangle {
                                        radius: 5
                                        color: intervalField.enabled ? Theme.inputBg : Theme.buttonBg
                                        border.width: 1
                                        border.color: intervalField.activeFocus ? Theme.accent : Theme.borderStrong
                                    }
                                }

                                Text {
                                    text: "ms"
                                    font.pixelSize: 11
                                    color: Theme.textSecondary
                                }
                            }

                            Item { Layout.fillWidth: true }

                            SoftButton {
                                text: qsTr("发送文件")
                                disabled: !serial.connected
                                onClicked: sendFileDialog.open()
                            }

                            SoftButton {
                                text: qsTr("清空")
                                onClicked: txInput.text = ""
                            }

                            SoftButton {
                                text: qsTr("发送")
                                primary: true
                                disabled: !serial.connected || txInput.text.length === 0
                                onClicked: win.triggerSend()
                            }
                        }
                    }
                }
            }
        }
    }
}
