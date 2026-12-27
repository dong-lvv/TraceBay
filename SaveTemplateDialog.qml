pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

Popup {
    id: root
    required property var templateManager

    signal templateSaved(string templateName, string templatePath)

    property string sourceProjectRoot: ""
    property string errorMessage: ""

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: 500
    padding: 0
    anchors.centerIn: Overlay.overlay

    function openForProject(projectRoot, projectName, targetFamily, mcuName, isCubeMx) {
        sourceProjectRoot = projectRoot
        errorMessage = ""
        nameField.text = projectName.length > 0 ? (projectName + " 模板") : qsTr("自定义 STM32 模板")
        let fam = targetFamily ? targetFamily.replace(/x$/i, "") : "STM32F1"
        familyField.text = fam
        mcuField.text = mcuName ? mcuName : fam
        frameworkField.text = isCubeMx ? "CubeMX HAL" : "HAL + CMSIS"
        descField.text = qsTr("基于项目 %1 保存的可复用 STM32 CMake 工程模板。").arg(projectName)
        open()
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    function submit() {
        errorMessage = ""
        let res = templateManager.saveProjectAsTemplate(
            sourceProjectRoot,
            nameField.text,
            familyField.text,
            mcuField.text,
            frameworkField.text,
            descField.text
        )
        if (res.ok) {
            let savedName = nameField.text.trim()
            close()
            root.templateSaved(savedName, res.templatePath ? res.templatePath : "")
        } else {
            errorMessage = res.error ? res.error : qsTr("保存模板失败。")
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

    component DialogBtn: Rectangle {
        id: dBtn
        property string text: ""
        property bool primary: false
        property bool disabled: false
        signal clicked()

        implicitHeight: 30
        implicitWidth: dBtnTxt.implicitWidth + 22
        radius: 6
        opacity: disabled ? 0.45 : 1.0
        color: primary
               ? ((!disabled && dBtnMouse.containsMouse) ? Theme.accentHover : Theme.accent)
               : ((!disabled && dBtnMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg)
        border.width: primary ? 0 : 1
        border.color: Theme.borderStrong

        Text {
            id: dBtnTxt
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

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Text {
                    text: qsTr("将当前项目保存为模板")
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("将自动过滤 build/、.git/ 及 .elf/.bin/.o 等构建产物，按芯片系列子目录（f1/f4/f7 等）保存到设置的模板目录。")
                    font.pixelSize: 11
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                    lineHeight: 1.4
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 12
                rowSpacing: 10

                Text {
                    text: qsTr("模板名称")
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.textSecondary
                }

                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: qsTr("例如：STM32F407 最小工程模板")
                    leftPadding: 10
                    rightPadding: 10
                    selectByMouse: true
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: nameField.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                    onAccepted: root.submit()
                }

                Text {
                    text: qsTr("芯片系列")
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.textSecondary
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Repeater {
                            model: ["f1", "f4", "f7", "g4", "h7"]

                            delegate: Rectangle {
                                id: seriesChip
                                required property string modelData
                                readonly property bool active: root.templateManager
                                    && root.templateManager.seriesFolderFor(familyField.text) === modelData

                                Layout.preferredWidth: chipText.implicitWidth + 14
                                Layout.preferredHeight: 22
                                radius: 4
                                color: active ? Theme.accentSoft : (chipMouse.containsMouse ? Theme.hoverBg : Theme.surfaceSubtle)
                                border.width: active ? 1 : 0
                                border.color: Theme.accent

                                Text {
                                    id: chipText
                                    anchors.centerIn: parent
                                    text: seriesChip.modelData.toUpperCase()
                                    font.family: Theme.monoFont
                                    font.pixelSize: 11
                                    font.weight: seriesChip.active ? Font.DemiBold : Font.Normal
                                    color: seriesChip.active ? Theme.accent : Theme.textSecondary
                                }

                                MouseArea {
                                    id: chipMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: familyField.text = "STM32" + seriesChip.modelData.toUpperCase()
                                }
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    TextField {
                        id: familyField
                        Layout.fillWidth: true
                        Layout.preferredHeight: 32
                        font.family: Theme.monoFont
                        font.pixelSize: 12
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textMuted
                        placeholderText: qsTr("例如：STM32F1 / f1 / f4 / f7 / h7")
                        leftPadding: 10
                        rightPadding: 10
                        selectByMouse: true
                        background: Rectangle {
                            radius: 6
                            color: Theme.inputBg
                            border.width: 1
                            border.color: familyField.activeFocus ? Theme.accent : Theme.borderStrong
                        }
                    }
                }

                Text {
                    text: qsTr("目标芯片")
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.textSecondary
                }

                TextField {
                    id: mcuField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    font.family: Theme.monoFont
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: qsTr("例如：STM32F103C8T6")
                    leftPadding: 10
                    rightPadding: 10
                    selectByMouse: true
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: mcuField.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                }

                Text {
                    text: qsTr("代码框架")
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.textSecondary
                }

                TextField {
                    id: frameworkField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: qsTr("例如：HAL + CMSIS / CubeMX HAL / SPL / 裸机")
                    leftPadding: 10
                    rightPadding: 10
                    selectByMouse: true
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: frameworkField.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                }

                Text {
                    text: qsTr("模板说明")
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.textSecondary
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 6
                }

                TextArea {
                    id: descField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 68
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: qsTr("简述该模板包含的外设驱动、时钟配置或用途...")
                    wrapMode: TextEdit.Wrap
                    padding: 8
                    selectByMouse: true
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: descField.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                text: {
                    if (!root.templateManager)
                        return ""
                    let sub = root.templateManager.seriesFolderFor(familyField.text)
                    return qsTr("保存位置：") + root.templateManager.templatesRootDir + "/" + sub + "/"
                }
                font.family: Theme.monoFont
                font.pixelSize: 11
                color: Theme.textMuted
                elide: Text.ElideMiddle
            }

            Text {
                visible: root.errorMessage.length > 0
                Layout.fillWidth: true
                text: root.errorMessage
                font.pixelSize: 12
                color: Theme.danger
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 4
                spacing: 8

                Item { Layout.fillWidth: true }

                DialogBtn {
                    text: qsTr("取消")
                    onClicked: root.close()
                }

                DialogBtn {
                    text: qsTr("保存为模板")
                    primary: true
                    disabled: nameField.text.trim().length === 0
                    onClicked: root.submit()
                }
            }
        }
    }
}
