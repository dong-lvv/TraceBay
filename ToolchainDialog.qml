pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs

Popup {
    id: root
    required property var manager
    property string toolId: ""

    property string displayName: ""
    property string executable: ""
    property bool installed: false
    property bool checking: false
    property bool installing: false
    property string resolvedPath: ""
    property string customPath: ""
    property string versionOutput: ""
    property string installCommand: ""
    property string installLog: ""

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: 600
    padding: 0
    anchors.centerIn: Overlay.overlay

    function openForTool(id) {
        toolId = id
        refreshFromManager()
        pathInput.text = customPath
        open()
        if (id === "stlink" && installed && manager && !manager.stlinkProbing) {
            manager.probeStlinkTarget()
        }
    }

    function refreshFromManager() {
        if (!manager || toolId.length === 0)
            return
        let info = manager.getToolInfo(toolId)
        if (!info || !info.toolId)
            return
        displayName = info.displayName
        executable = info.executable
        installed = Boolean(info.installed)
        checking = Boolean(info.checking)
        installing = Boolean(info.installing)
        resolvedPath = info.resolvedPath
        customPath = info.customPath
        versionOutput = info.versionOutput
        installCommand = info.installCommand
        installLog = info.installLog
    }

    Connections {
        target: root.manager
        function onToolUpdated(updatedId) {
            if (updatedId === root.toolId) {
                let prevCustom = root.customPath
                root.refreshFromManager()
                if (prevCustom !== root.customPath && !pathInput.activeFocus) {
                    pathInput.text = root.customPath
                }
            }
        }
    }

    FileDialog {
        id: binaryPicker
        title: qsTr("选择可执行文件: ") + root.executable
        onAccepted: {
            pathInput.text = selectedFile.toString()
            root.manager.setCustomPath(root.toolId, selectedFile.toString())
        }
    }

    Overlay.modal: Rectangle {
        color: Theme.overlayScrim
    }

    background: Rectangle {
        color: Theme.popupBg
        radius: 12
        border.width: 1
        border.color: Theme.borderStrong
    }

    component DialogButton: Rectangle {
        id: dBtn
        property string text: ""
        property bool primary: false
        property bool disabled: false
        signal clicked()

        implicitHeight: 30
        implicitWidth: dBtnLabel.implicitWidth + 24
        radius: 6
        opacity: disabled ? 0.55 : 1.0
        color: {
            if (primary)
                return (!disabled && dBtnMouse.containsMouse) ? Theme.accentHover : Theme.accent
            return (!disabled && dBtnMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg
        }
        border.width: primary ? 0 : 1
        border.color: Theme.borderStrong

        Text {
            id: dBtnLabel
            anchors.centerIn: parent
            text: dBtn.text
            font.pixelSize: 12
            font.weight: dBtn.primary ? Font.Medium : Font.Normal
            color: dBtn.primary ? "#FFFFFF" : Theme.textPrimary
        }

        MouseArea {
            id: dBtnMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !dBtn.disabled
            cursorShape: dBtn.disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: dBtn.clicked()
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        // ---------------------------------------------------------------------
        // 弹窗标题栏
        // ---------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            color: Theme.surfaceCard
            radius: 12

            // 覆盖底部圆角使其与主体齐平
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 12
                color: Theme.surfaceCard
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 16
                spacing: 10

                // 状态灯
                Rectangle {
                    Layout.preferredWidth: 10
                    Layout.preferredHeight: 10
                    radius: 5
                    color: root.checking || root.installing
                           ? Theme.warning
                           : (root.installed ? Theme.success : Theme.danger)
                }

                Text {
                    text: root.displayName
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                // 状态胶囊标签
                Rectangle {
                    Layout.preferredHeight: 22
                    Layout.preferredWidth: statusChipText.implicitWidth + 16
                    radius: 11
                    color: root.checking || root.installing
                           ? Theme.warningSoft
                           : (root.installed ? Theme.successSoft : Theme.dangerSoft)

                    Text {
                        id: statusChipText
                        anchors.centerIn: parent
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: root.checking || root.installing
                               ? Theme.warning
                               : (root.installed ? Theme.success : Theme.danger)
                        text: root.installing
                              ? qsTr("正在安装...")
                              : (root.checking
                                 ? qsTr("检测中...")
                                 : (root.installed ? qsTr("已安装") : qsTr("未检测到")))
                    }
                }

                Item { Layout.fillWidth: true }

                // 关闭按钮
                Rectangle {
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: 6
                    color: closeDlgMouse.containsMouse ? Theme.hoverBg : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        font.pixelSize: 16
                        color: Theme.textSecondary
                    }

                    MouseArea {
                        id: closeDlgMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.close()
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

        // ---------------------------------------------------------------------
        // 主体内容
        // ---------------------------------------------------------------------
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            spacing: 16

            // 1. 环境路径设置区
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: qsTr("环境路径设置")
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        text: root.resolvedPath.length > 0
                              ? (qsTr("当前生效: ") + root.resolvedPath)
                              : qsTr("当前未找到可执行文件")
                        font.pixelSize: 11
                        color: root.installed ? Theme.success : Theme.textMuted
                        elide: Text.ElideMiddle
                        Layout.maximumWidth: 340
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: pathInput
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        font.family: Theme.monoFont
                        font.pixelSize: 12
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textMuted
                        placeholderText: root.resolvedPath.length > 0
                                         ? root.resolvedPath
                                         : (qsTr("留空自动检测，或输入 ") + root.executable + qsTr(" 完整路径 / 所在目录"))
                        leftPadding: 10
                        rightPadding: 10
                        selectByMouse: true
                        background: Rectangle {
                            radius: 6
                            color: Theme.inputBg
                            border.width: 1
                            border.color: pathInput.activeFocus ? Theme.accent : Theme.borderStrong
                        }
                        onAccepted: root.manager.setCustomPath(root.toolId, text)
                    }

                    DialogButton {
                        text: qsTr("浏览...")
                        onClicked: binaryPicker.open()
                    }

                    DialogButton {
                        text: qsTr("应用")
                        onClicked: root.manager.setCustomPath(root.toolId, pathInput.text)
                    }

                    DialogButton {
                        visible: root.customPath.length > 0
                        text: qsTr("自动")
                        onClicked: {
                            pathInput.text = ""
                            root.manager.clearCustomPath(root.toolId)
                        }
                    }
                }
            }

            // 2. 工具版本与检测信息输出
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true

                    Text {
                        text: qsTr("工具信息（") + root.executable + " --version" + qsTr("）")
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                    }

                    Item { Layout.fillWidth: true }

                    Text {
                        visible: !root.installed
                        text: qsTr("安装命令: ") + root.installCommand
                        font.family: Theme.monoFont
                        font.pixelSize: 11
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                        Layout.maximumWidth: 300
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.toolId === "stlink" ? 64 : 124
                    radius: 8
                    color: Theme.surfaceSubtle
                    border.width: 1
                    border.color: Theme.border

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 2
                        clip: true

                        TextArea {
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            background: null
                            leftPadding: 10
                            rightPadding: 10
                            topPadding: 8
                            bottomPadding: 8
                            font.family: Theme.monoFont
                            font.pixelSize: 12
                            color: root.installed ? Theme.textPrimary : Theme.textSecondary
                            text: root.checking
                                  ? qsTr("正在检测系统环境...")
                                  : (root.versionOutput.length > 0
                                     ? root.versionOutput
                                     : qsTr("暂无检测信息，请点击下方“手动检测”。"))
                        }
                    }
                }
            }

            // 2.5 ST-Link Target 硬件连接检测（仅 stlink 弹窗显示）
            ColumnLayout {
                visible: root.toolId === "stlink"
                Layout.fillWidth: true
                spacing: 6

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: qsTr("Target 检测（st-info --probe）")
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                    }

                    // Target 状态胶囊
                    Rectangle {
                        Layout.preferredHeight: 20
                        Layout.preferredWidth: targetStatusText.implicitWidth + 14
                        radius: 10
                        color: root.manager && root.manager.stlinkProbing
                               ? Theme.warningSoft
                               : (root.manager && root.manager.stlinkTargetConnected ? Theme.successSoft : Theme.buttonBg)

                        Text {
                            id: targetStatusText
                            anchors.centerIn: parent
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: root.manager && root.manager.stlinkProbing
                                   ? Theme.warning
                                   : (root.manager && root.manager.stlinkTargetConnected ? Theme.success : Theme.textSecondary)
                            text: root.manager && root.manager.stlinkTargetStatus.length > 0
                                  ? root.manager.stlinkTargetStatus
                                  : qsTr("未检测")
                        }
                    }

                    Item { Layout.fillWidth: true }

                    DialogButton {
                        text: root.manager && root.manager.stlinkProbing ? qsTr("检测中...") : qsTr("检测 Target")
                        disabled: !root.installed || (root.manager && root.manager.stlinkProbing) || root.installing
                        onClicked: {
                            if (root.manager)
                                root.manager.probeStlinkTarget()
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 138
                    radius: 8
                    color: Theme.surfaceSubtle
                    border.width: 1
                    border.color: Theme.border

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 2
                        clip: true

                        TextArea {
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            background: null
                            leftPadding: 10
                            rightPadding: 10
                            topPadding: 8
                            bottomPadding: 8
                            font.family: Theme.monoFont
                            font.pixelSize: 12
                            color: root.manager && root.manager.stlinkTargetConnected ? Theme.textPrimary : Theme.textSecondary
                            text: {
                                if (!root.installed)
                                    return qsTr("请先安装或配置 stlink 工具链。")
                                if (root.manager && root.manager.stlinkProbing)
                                    return qsTr("正在执行 st-info --probe 检测已连接的 ST-Link 与目标芯片...")
                                if (root.manager && root.manager.stlinkTargetOutput.length > 0)
                                    return root.manager.stlinkTargetOutput
                                return qsTr("点击右上角“检测 Target”扫描已连接的 STM32 目标板。")
                            }
                        }
                    }
                }
            }

            // 3. 安装日志输出区（点击安装后自动展示）
            ColumnLayout {
                visible: root.installing || root.installLog.length > 0
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: root.installing ? qsTr("安装进度日志（运行中...）") : qsTr("安装日志")
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 112
                    radius: 8
                    color: Theme.surfaceSubtle
                    border.width: 1
                    border.color: Theme.border

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 2
                        clip: true

                        TextArea {
                            id: installLogArea
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.Wrap
                            background: null
                            leftPadding: 10
                            rightPadding: 10
                            topPadding: 8
                            bottomPadding: 8
                            font.family: Theme.monoFont
                            font.pixelSize: 11
                            color: Theme.textSecondary
                            text: root.installLog
                            onTextChanged: cursorPosition = length
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------------------------
        // 底部按钮栏
        // ---------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            color: Theme.surfaceCard
            radius: 12

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 12
                color: Theme.surfaceCard
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.border
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 20
                spacing: 10

                DialogButton {
                    text: root.checking ? qsTr("检测中...") : qsTr("手动检测")
                    disabled: root.checking || root.installing
                    onClicked: root.manager.detectTool(root.toolId)
                }

                Item { Layout.fillWidth: true }

                DialogButton {
                    text: root.installing
                          ? qsTr("正在安装...")
                          : (root.installed ? qsTr("重新安装") : qsTr("安装环境"))
                    primary: !root.installed
                    disabled: root.installing || root.checking
                    onClicked: root.manager.installTool(root.toolId)
                }

                DialogButton {
                    text: qsTr("关闭")
                    onClicked: root.close()
                }
            }
        }
    }
}
