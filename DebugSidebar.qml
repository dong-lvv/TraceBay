pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

Item {
    id: root
    required property var debugManager
    property bool hasProject: false
    property string monoFont: "Menlo"

    signal startDebugRequested()
    signal jumpToLocation(string filePath, int line)

    property bool showHex: true
    property bool regExpanded: true
    property bool varExpanded: true
    property bool stackExpanded: true
    property bool bpExpanded: true

    component SectionHeader: Rectangle {
        id: secHdr
        property string title: ""
        property string badge: ""
        property bool expanded: true
        property string actionText: ""
        signal toggled()
        signal actionClicked()

        Layout.fillWidth: true
        Layout.preferredHeight: 28
        color: Theme.sidebarSectionBg

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 8
            spacing: 6

            Text {
                text: secHdr.expanded ? "▾" : "▸"
                font.pixelSize: 11
                color: Theme.textSecondary
            }

            Text {
                text: secHdr.title
                font.pixelSize: 11
                font.weight: Font.Bold
                color: Theme.textPrimary
            }

            Rectangle {
                visible: secHdr.badge.length > 0
                Layout.preferredHeight: 16
                Layout.preferredWidth: secBadgeTxt.implicitWidth + 10
                radius: 8
                color: Theme.buttonBg

                Text {
                    id: secBadgeTxt
                    anchors.centerIn: parent
                    text: secHdr.badge
                    font.pixelSize: 10
                    color: Theme.textSecondary
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                visible: secHdr.actionText.length > 0
                Layout.preferredHeight: 20
                Layout.preferredWidth: secActTxt.implicitWidth + 10
                radius: 4
                color: secActMouse.containsMouse ? Theme.hoverBg : "transparent"

                Text {
                    id: secActTxt
                    anchors.centerIn: parent
                    text: secHdr.actionText
                    font.pixelSize: 10
                    font.weight: Font.Medium
                    color: Theme.accent
                }

                MouseArea {
                    id: secActMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: secHdr.actionClicked()
                }
            }
        }

        MouseArea {
            anchors.fill: parent
            anchors.rightMargin: secHdr.actionText.length > 0 ? 54 : 0
            cursorShape: Qt.PointingHandCursor
            onClicked: secHdr.toggled()
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Theme.border
        }
    }

    component MiniActionBtn: Rectangle {
        id: miniBtn
        property string label: ""
        property string tip: ""
        property bool enabledState: true
        property bool danger: false
        property bool primary: false
        signal clicked()

        Layout.preferredHeight: 26
        Layout.fillWidth: true
        radius: 5
        opacity: enabledState ? 1.0 : 0.45
        color: {
            if (danger)
                return (enabledState && miniMouse.containsMouse) ? Theme.dangerHover : Theme.danger
            if (primary)
                return (enabledState && miniMouse.containsMouse) ? Theme.accentHover : Theme.accent
            return (enabledState && miniMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg
        }
        border.width: (danger || primary) ? 0 : 1
        border.color: Theme.borderStrong

        Text {
            anchors.centerIn: parent
            text: miniBtn.label
            font.pixelSize: 11
            font.weight: Font.Medium
            color: (miniBtn.danger || miniBtn.primary) ? "#FFFFFF" : Theme.textPrimary
        }

        ToolTip.visible: miniMouse.containsMouse && miniBtn.tip.length > 0
        ToolTip.delay: 300
        ToolTip.text: miniBtn.tip

        MouseArea {
            id: miniMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: miniBtn.enabledState
            cursorShape: miniBtn.enabledState ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: miniBtn.clicked()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // 调试状态与控制操作栏
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: root.debugManager.active ? 98 : 74
            color: Theme.surfaceCard

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                // 状态行
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: {
                            if (!root.debugManager.active) return Theme.textMuted
                            if (root.debugManager.paused) return Theme.warning
                            return Theme.success
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: Theme.textPrimary
                        text: root.debugManager.statusText
                    }
                }

                // 未调试时：启动按钮
                MiniActionBtn {
                    visible: !root.debugManager.active
                    label: qsTr("启动调试 (OpenOCD + GDB)")
                    primary: true
                    enabledState: root.hasProject
                    onClicked: root.startDebugRequested()
                }

                // 调试中：单步控制按钮（两行紧凑排列）
                RowLayout {
                    visible: root.debugManager.active
                    Layout.fillWidth: true
                    spacing: 5

                    MiniActionBtn {
                        label: root.debugManager.paused ? qsTr("继续") : qsTr("暂停")
                        tip: root.debugManager.paused ? qsTr("继续运行 (F5)") : qsTr("暂停目标芯片")
                        primary: root.debugManager.paused
                        enabledState: root.debugManager.paused || root.debugManager.running
                        onClicked: {
                            if (root.debugManager.paused)
                                root.debugManager.continueExecution()
                            else
                                root.debugManager.pauseExecution()
                        }
                    }

                    MiniActionBtn {
                        label: qsTr("复位")
                        tip: qsTr("复位芯片并停在 main()")
                        enabledState: !root.debugManager.starting
                        onClicked: root.debugManager.resetTarget()
                    }

                    MiniActionBtn {
                        label: qsTr("停止")
                        tip: qsTr("停止调试 (Shift+F5)")
                        danger: true
                        onClicked: root.debugManager.stopDebug()
                    }
                }

                RowLayout {
                    visible: root.debugManager.active
                    Layout.fillWidth: true
                    spacing: 5

                    MiniActionBtn {
                        label: qsTr("跳过")
                        tip: qsTr("单步跳过 Step Over (F10)")
                        enabledState: root.debugManager.paused
                        onClicked: root.debugManager.stepOver()
                    }

                    MiniActionBtn {
                        label: qsTr("进入")
                        tip: qsTr("单步进入 Step Into (F11)")
                        enabledState: root.debugManager.paused
                        onClicked: root.debugManager.stepInto()
                    }

                    MiniActionBtn {
                        label: qsTr("跳出")
                        tip: qsTr("单步跳出 Step Out (Shift+F11)")
                        enabledState: root.debugManager.paused
                        onClicked: root.debugManager.stepOut()
                    }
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

        // 可滚动调试信息区：寄存器 / 表达式监视 / 局部变量 / 调用栈 / 断点
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth

            ColumnLayout {
                width: parent.width
                spacing: 0

                // -------------------------------------------------------------
                // 1. CPU 寄存器 (REGISTERS)
                // -------------------------------------------------------------
                SectionHeader {
                    title: qsTr("CPU 寄存器")
                    badge: root.debugManager.registers.length > 0 ? String(root.debugManager.registers.length) : ""
                    expanded: root.regExpanded
                    actionText: root.showHex ? "HEX" : "DEC"
                    onToggled: root.regExpanded = !root.regExpanded
                    onActionClicked: root.showHex = !root.showHex
                }

                ColumnLayout {
                    visible: root.regExpanded
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        visible: root.debugManager.registers.length === 0
                        Layout.fillWidth: true
                        Layout.margins: 10
                        font.pixelSize: 11
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        text: root.debugManager.active
                              ? qsTr("目标暂停后将自动读取 r0–r12、sp、lr、pc、xpsr 等寄存器值。")
                              : qsTr("启动调试并暂停在断点处即可查看实时寄存器值。")
                    }

                    Repeater {
                        model: root.debugManager.registers

                        delegate: Rectangle {
                            id: regRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 23
                            color: modelData.changed ? Theme.warningSoft : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 10
                                spacing: 8

                                Text {
                                    Layout.preferredWidth: 68
                                    text: regRow.modelData.name
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: regRow.modelData.changed ? Theme.warning : (Theme.isDark ? "#4FC1FF" : "#0066CC")
                                }

                                Text {
                                    Layout.fillWidth: true
                                    horizontalAlignment: Text.AlignRight
                                    text: root.showHex ? regRow.modelData.hex : regRow.modelData.dec
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    font.weight: regRow.modelData.changed ? Font.Bold : Font.Normal
                                    color: regRow.modelData.changed ? Theme.warning : Theme.textPrimary
                                    elide: Text.ElideRight
                                }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: Theme.borderSubtle
                            }
                        }
                    }
                }

                // -------------------------------------------------------------
                // 2. 表达式 / 外设寄存器求值
                // -------------------------------------------------------------
                Rectangle {
                    visible: root.debugManager.active
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.debugManager.watchResult.length > 0 ? 74 : 48
                    color: Theme.surfaceCard

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            TextField {
                                id: watchField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 26
                                font.family: root.monoFont
                                font.pixelSize: 11
                                color: Theme.textPrimary
                                placeholderTextColor: Theme.textMuted
                                placeholderText: qsTr("查看变量或寄存器，如 GPIOC->ODR")
                                leftPadding: 8
                                rightPadding: 8
                                selectByMouse: true
                                background: Rectangle {
                                    radius: 5
                                    color: Theme.inputBg
                                    border.width: 1
                                    border.color: watchField.activeFocus ? Theme.accent : Theme.borderStrong
                                }
                                onAccepted: root.debugManager.evaluateExpression(text)
                            }

                            Rectangle {
                                Layout.preferredHeight: 26
                                Layout.preferredWidth: 44
                                radius: 5
                                color: evalMouse.containsMouse ? Theme.accentHover : Theme.accent

                                Text {
                                    anchors.centerIn: parent
                                    text: qsTr("查看")
                                    font.pixelSize: 11
                                    color: "#FFFFFF"
                                }

                                MouseArea {
                                    id: evalMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.debugManager.evaluateExpression(watchField.text)
                                }
                            }
                        }

                        Text {
                            visible: root.debugManager.watchResult.length > 0
                            Layout.fillWidth: true
                            font.family: root.monoFont
                            font.pixelSize: 11
                            color: Theme.isDark ? "#4FC1FF" : Theme.accent
                            elide: Text.ElideRight
                            text: root.debugManager.watchResult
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

                // -------------------------------------------------------------
                // 3. 局部变量 (VARIABLES)
                // -------------------------------------------------------------
                SectionHeader {
                    title: qsTr("局部变量")
                    badge: root.debugManager.variables.length > 0 ? String(root.debugManager.variables.length) : ""
                    expanded: root.varExpanded
                    onToggled: root.varExpanded = !root.varExpanded
                }

                ColumnLayout {
                    visible: root.varExpanded
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        visible: root.debugManager.variables.length === 0
                        Layout.fillWidth: true
                        Layout.margins: 10
                        font.pixelSize: 11
                        color: Theme.textMuted
                        text: qsTr("当前作用域暂无局部变量")
                    }

                    Repeater {
                        model: root.debugManager.variables

                        delegate: Rectangle {
                            id: varRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 24
                            color: "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 10
                                spacing: 6

                                Text {
                                    text: varRow.modelData.name
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    color: Theme.isDark ? "#4EC9B0" : "#267F99"
                                }

                                Text {
                                    text: "="
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textMuted
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: varRow.modelData.value
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textPrimary
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }

                // -------------------------------------------------------------
                // 4. 调用栈 (CALL STACK)
                // -------------------------------------------------------------
                SectionHeader {
                    title: qsTr("调用栈")
                    badge: root.debugManager.callStack.length > 0 ? String(root.debugManager.callStack.length) : ""
                    expanded: root.stackExpanded
                    onToggled: root.stackExpanded = !root.stackExpanded
                }

                ColumnLayout {
                    visible: root.stackExpanded
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        visible: root.debugManager.callStack.length === 0
                        Layout.fillWidth: true
                        Layout.margins: 10
                        font.pixelSize: 11
                        color: Theme.textMuted
                        text: qsTr("暂无调用栈信息")
                    }

                    Repeater {
                        model: root.debugManager.callStack

                        delegate: Rectangle {
                            id: frameRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 25
                            color: frameMouse.containsMouse ? Theme.hoverBg : "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 10
                                spacing: 6

                                Text {
                                    text: frameRow.modelData.func + "()"
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    font.weight: frameRow.modelData.level === 0 ? Font.DemiBold : Font.Normal
                                    color: frameRow.modelData.level === 0 ? (Theme.isDark ? "#4FC1FF" : Theme.accent) : Theme.textPrimary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    visible: frameRow.modelData.fileName.length > 0
                                    text: frameRow.modelData.fileName + ":" + frameRow.modelData.line
                                    font.family: root.monoFont
                                    font.pixelSize: 10
                                    color: Theme.textMuted
                                }
                            }

                            MouseArea {
                                id: frameMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    if (frameRow.modelData.filePath.length > 0 && frameRow.modelData.line > 0) {
                                        root.jumpToLocation(frameRow.modelData.filePath, frameRow.modelData.line)
                                    }
                                }
                            }
                        }
                    }
                }

                // -------------------------------------------------------------
                // 5. 断点列表 (BREAKPOINTS)
                // -------------------------------------------------------------
                SectionHeader {
                    title: qsTr("断点")
                    badge: root.debugManager.breakpoints.length > 0 ? String(root.debugManager.breakpoints.length) : ""
                    expanded: root.bpExpanded
                    actionText: root.debugManager.breakpoints.length > 0 ? qsTr("清除") : ""
                    onToggled: root.bpExpanded = !root.bpExpanded
                    onActionClicked: root.debugManager.clearAllBreakpoints()
                }

                ColumnLayout {
                    visible: root.bpExpanded
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        visible: root.debugManager.breakpoints.length === 0
                        Layout.fillWidth: true
                        Layout.margins: 10
                        font.pixelSize: 11
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                        text: qsTr("点击代码编辑器行号左侧空白处即可添加红色断点。")
                    }

                    Repeater {
                        model: root.debugManager.breakpoints

                        delegate: Rectangle {
                            id: bpRow
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 26
                            color: bpMouse.containsMouse ? Theme.hoverBg : "transparent"

                            MouseArea {
                                id: bpMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.jumpToLocation(bpRow.modelData.filePath, bpRow.modelData.line)
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 8
                                spacing: 7

                                Rectangle {
                                    Layout.preferredWidth: 8
                                    Layout.preferredHeight: 8
                                    radius: 4
                                    color: "#E51400"
                                }

                                Text {
                                    text: bpRow.modelData.fileName
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textPrimary
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }

                                Text {
                                    text: ":" + bpRow.modelData.line
                                    font.family: root.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textSecondary
                                }

                                Rectangle {
                                    Layout.preferredWidth: 18
                                    Layout.preferredHeight: 18
                                    radius: 4
                                    color: bpDelMouse.containsMouse ? Theme.buttonHoverBg : "transparent"

                                    Text {
                                        anchors.centerIn: parent
                                        text: "×"
                                        font.pixelSize: 12
                                        color: Theme.textSecondary
                                    }

                                    MouseArea {
                                        id: bpDelMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.debugManager.removeBreakpoint(bpRow.modelData.filePath, bpRow.modelData.line)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
