pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

Popup {
    id: root
    required property var projectManager

    signal beforeCMakeUpdate(string cmakePath)
    signal driverCreated(var result)

    property var driverDirs: []
    property string selectedDirRelPath: "Drivers"
    property bool createHeaderChecked: true
    property bool updateCMakeChecked: true
    property string errorMessage: ""
    property string infoMessage: ""

    readonly property string normalizedBaseName: {
        let raw = fileNameField.text.trim()
        if (raw.length === 0)
            return ""
        let lower = raw.toLowerCase()
        if (lower.endsWith(".c") || lower.endsWith(".h"))
            return raw.substring(0, raw.length - 2)
        if (lower.endsWith(".cpp"))
            return raw.substring(0, raw.length - 4)
        if (lower.endsWith(".cc"))
            return raw.substring(0, raw.length - 3)
        return raw
    }

    readonly property string previewSourceName: {
        let raw = fileNameField.text.trim()
        if (raw.length === 0)
            return ""
        let lower = raw.toLowerCase()
        if (lower.endsWith(".c") || lower.endsWith(".cpp") || lower.endsWith(".cc"))
            return raw
        if (lower.endsWith(".h"))
            return raw.substring(0, raw.length - 2) + ".c"
        return raw + ".c"
    }

    readonly property string previewHeaderName: normalizedBaseName.length > 0 ? (normalizedBaseName + ".h") : ""

    readonly property string effectiveTargetDir: {
        let baseDir = selectedDirRelPath.length > 0 ? selectedDirRelPath : "Drivers"
        let pendingNew = newFolderField.text.trim().replace(/\\/g, "/").replace(/^\/+|\/+$/g, "")
        if (pendingNew.length > 0)
            return baseDir + "/" + pendingNew
        return baseDir
    }

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: 540
    padding: 0
    anchors.centerIn: Overlay.overlay

    function refreshDriversList(selectRelPath) {
        if (!projectManager)
            return
        driverDirs = projectManager.listDriversDirectories()
        let desired = (selectRelPath && selectRelPath.length > 0) ? selectRelPath : selectedDirRelPath
        let foundIdx = -1
        for (let i = 0; i < driverDirs.length; ++i) {
            if (driverDirs[i].relativePath === desired) {
                foundIdx = i
                break
            }
        }
        if (foundIdx >= 0) {
            selectedDirRelPath = desired
            dirListView.positionViewAtIndex(foundIdx, ListView.Contain)
        } else {
            selectedDirRelPath = "Drivers"
        }
    }

    function openDialog() {
        errorMessage = ""
        infoMessage = ""
        fileNameField.text = ""
        newFolderField.text = ""
        createHeaderChecked = true
        updateCMakeChecked = true
        selectedDirRelPath = "Drivers"
        refreshDriversList("Drivers")
        open()
        fileNameField.forceActiveFocus()
    }

    function createSubFolderNow() {
        errorMessage = ""
        infoMessage = ""
        let name = newFolderField.text.trim()
        if (name.length === 0) {
            errorMessage = qsTr("请先输入要在 Drivers 下新建的目录名称，例如 DHT11。")
            newFolderField.forceActiveFocus()
            return
        }
        let parentRel = selectedDirRelPath.length > 0 ? selectedDirRelPath : "Drivers"
        let res = projectManager.createDriverDirectory(parentRel, name)
        if (res.ok) {
            newFolderField.text = ""
            refreshDriversList(res.relativePath)
            infoMessage = res.alreadyExisted
                          ? qsTr("目录已存在，已自动选中：%1").arg(res.relativePath)
                          : qsTr("已新建目录并选中：%1").arg(res.relativePath)
            fileNameField.forceActiveFocus()
        } else {
            errorMessage = res.error ? res.error : qsTr("新建目录失败。")
        }
    }

    function submit() {
        errorMessage = ""
        infoMessage = ""
        if (fileNameField.text.trim().length === 0) {
            errorMessage = qsTr("请输入驱动文件名，例如 dht11 或 dht11.c。")
            fileNameField.forceActiveFocus()
            return
        }

        let targetRel = effectiveTargetDir
        if (updateCMakeChecked && projectManager && projectManager.rootPath.length > 0) {
            root.beforeCMakeUpdate(projectManager.rootPath + "/CMakeLists.txt")
        }

        let res = projectManager.createDriver(
            fileNameField.text,
            createHeaderChecked,
            targetRel,
            updateCMakeChecked
        )
        if (res.ok) {
            close()
            root.driverCreated(res)
        } else {
            errorMessage = res.error ? res.error : qsTr("创建驱动失败。")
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

    component CheckOption: RowLayout {
        id: chk
        property bool checked: true
        property string label: ""
        signal toggled(bool newValue)

        spacing: 7

        Rectangle {
            Layout.preferredWidth: 16
            Layout.preferredHeight: 16
            radius: 4
            color: chk.checked ? Theme.accent : Theme.inputBg
            border.width: 1
            border.color: chk.checked ? Theme.accent : Theme.borderStrong

            Text {
                anchors.centerIn: parent
                visible: chk.checked
                text: "✓"
                font.pixelSize: 11
                font.weight: Font.Bold
                color: "#FFFFFF"
            }

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: chk.toggled(!chk.checked)
            }
        }

        Text {
            text: chk.label
            font.pixelSize: 12
            color: Theme.textPrimary

            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: chk.toggled(!chk.checked)
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 20
            spacing: 14

            // 标题区
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3

                Text {
                    text: qsTr("新建驱动")
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("在 Drivers 目录下创建驱动源文件，并自动将 .c 与头文件路径写入 CMakeLists.txt。")
                    font.pixelSize: 11
                    color: Theme.textMuted
                    wrapMode: Text.WordWrap
                }
            }

            // 1. 驱动文件名 + 是否自动创建 .h
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6

                Text {
                    text: qsTr("驱动文件名")
                    font.pixelSize: 12
                    font.weight: Font.Medium
                    color: Theme.textSecondary
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34

                        TextField {
                            id: fileNameField
                            anchors.fill: parent
                            font.family: Theme.monoFont
                            font.pixelSize: 12
                            color: Theme.textPrimary
                            placeholderTextColor: Theme.textMuted
                            placeholderText: qsTr("例如：dht11 或 dht11.c")
                            leftPadding: 10
                            rightPadding: autoSuffixBadge.visible ? 36 : 10
                            selectByMouse: true
                            background: Rectangle {
                                radius: 6
                                color: Theme.inputBg
                                border.width: 1
                                border.color: fileNameField.activeFocus ? Theme.accent : Theme.borderStrong
                            }
                            onAccepted: root.submit()
                        }

                        Rectangle {
                            id: autoSuffixBadge
                            visible: {
                                let t = fileNameField.text.trim().toLowerCase()
                                return t.length > 0 && !t.endsWith(".c") && !t.endsWith(".cpp") && !t.endsWith(".cc")
                            }
                            anchors.right: parent.right
                            anchors.rightMargin: 7
                            anchors.verticalCenter: parent.verticalCenter
                            width: 24
                            height: 20
                            radius: 4
                            color: Theme.surfaceSubtle

                            Text {
                                anchors.centerIn: parent
                                text: ".c"
                                font.family: Theme.monoFont
                                font.pixelSize: 11
                                color: Theme.textMuted
                            }
                        }
                    }

                    CheckOption {
                        checked: root.createHeaderChecked
                        label: qsTr("自动创建 .h 文件")
                        onToggled: function(v) { root.createHeaderChecked = v }
                    }
                }
            }

            // 2. 选择或新建 Drivers 子目录
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Text {
                        text: qsTr("放置目录（Drivers）")
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        color: Theme.textSecondary
                    }

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        Layout.preferredWidth: selectedDirPillText.implicitWidth + 14
                        Layout.preferredHeight: 20
                        radius: 4
                        color: Theme.accentSoft

                        Text {
                            id: selectedDirPillText
                            anchors.centerIn: parent
                            text: root.effectiveTargetDir
                            font.family: Theme.monoFont
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: Theme.accent
                        }
                    }
                }

                // 在所选 Drivers 目录下新建子目录
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    TextField {
                        id: newFolderField
                        Layout.fillWidth: true
                        Layout.preferredHeight: 30
                        font.family: Theme.monoFont
                        font.pixelSize: 12
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textMuted
                        placeholderText: qsTr("在 %1/ 下新建子目录（如 DHT11）").arg(root.selectedDirRelPath)
                        leftPadding: 10
                        rightPadding: 10
                        selectByMouse: true
                        background: Rectangle {
                            radius: 6
                            color: Theme.inputBg
                            border.width: 1
                            border.color: newFolderField.activeFocus ? Theme.accent : Theme.borderStrong
                        }
                        onAccepted: root.createSubFolderNow()
                    }

                    DialogBtn {
                        text: qsTr("新建目录")
                        disabled: newFolderField.text.trim().length === 0
                        onClicked: root.createSubFolderNow()
                    }
                }

                // Drivers 目录树列表
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 176
                    radius: 8
                    color: Theme.surfaceCard
                    border.width: 1
                    border.color: Theme.border

                    ListView {
                        id: dirListView
                        anchors.fill: parent
                        anchors.margins: 4
                        clip: true
                        model: root.driverDirs

                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }

                        delegate: Rectangle {
                            id: dirRow
                            required property var modelData
                            readonly property bool isSelected: modelData.relativePath === root.selectedDirRelPath

                            width: dirListView.width
                            height: 30
                            radius: 5
                            color: isSelected
                                   ? Theme.activeItemBg
                                   : (dirRowMouse.containsMouse ? Theme.hoverBg : "transparent")
                            border.width: isSelected ? 1 : 0
                            border.color: Theme.accentBorder

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10 + dirRow.modelData.depth * 16
                                anchors.rightMargin: 10
                                spacing: 7

                                Canvas {
                                    Layout.preferredWidth: 14
                                    Layout.preferredHeight: 14
                                    antialiasing: true
                                    property color iconColor: dirRow.isSelected
                                                              ? Theme.accent
                                                              : (dirRow.modelData.isSystem ? Theme.textMuted : Theme.folderColor)
                                    onIconColorChanged: requestPaint()
                                    onPaint: {
                                        let ctx = getContext("2d")
                                        ctx.reset()
                                        ctx.scale(width / 16, height / 16)
                                        ctx.strokeStyle = iconColor.toString()
                                        ctx.lineWidth = 1.4
                                        ctx.lineCap = "round"
                                        ctx.lineJoin = "round"
                                        ctx.beginPath()
                                        ctx.moveTo(2.2, 4.2)
                                        ctx.lineTo(6.2, 4.2)
                                        ctx.lineTo(7.5, 5.7)
                                        ctx.lineTo(13.8, 5.7)
                                        ctx.lineTo(13.8, 12.5)
                                        ctx.lineTo(2.2, 12.5)
                                        ctx.closePath()
                                        ctx.stroke()
                                    }
                                }

                                Text {
                                    text: dirRow.modelData.name
                                    font.family: Theme.monoFont
                                    font.pixelSize: 12
                                    font.weight: dirRow.isSelected ? Font.DemiBold : Font.Normal
                                    color: dirRow.isSelected
                                           ? Theme.accent
                                           : (dirRow.modelData.isSystem ? Theme.textMuted : Theme.textPrimary)
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    visible: dirRow.modelData.depth === 0 || !dirRow.modelData.exists || dirRow.modelData.isSystem
                                    Layout.preferredWidth: tagTxt.implicitWidth + 10
                                    Layout.preferredHeight: 16
                                    radius: 3
                                    color: Theme.surfaceSubtle

                                    Text {
                                        id: tagTxt
                                        anchors.centerIn: parent
                                        text: !dirRow.modelData.exists
                                              ? qsTr("将自动创建")
                                              : (dirRow.modelData.depth === 0
                                                 ? qsTr("根目录")
                                                 : qsTr("官方库"))
                                        font.pixelSize: 10
                                        color: Theme.textMuted
                                    }
                                }

                                Item { Layout.fillWidth: true }

                                Text {
                                    text: dirRow.modelData.relativePath
                                    font.family: Theme.monoFont
                                    font.pixelSize: 10
                                    color: Theme.textMuted
                                    elide: Text.ElideLeft
                                    Layout.maximumWidth: 200
                                }

                                Text {
                                    visible: dirRow.isSelected
                                    text: "✓"
                                    font.pixelSize: 12
                                    font.weight: Font.Bold
                                    color: Theme.accent
                                }
                            }

                            MouseArea {
                                id: dirRowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.selectedDirRelPath = dirRow.modelData.relativePath
                                    root.errorMessage = ""
                                }
                            }
                        }
                    }
                }
            }

            // 3. CMake 自动写入选项 + 预览
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                CheckOption {
                    checked: root.updateCMakeChecked
                    label: qsTr("自动写入 CMakeLists.txt（添加源文件路径与头文件搜索目录）")
                    onToggled: function(v) { root.updateCMakeChecked = v }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: previewCol.implicitHeight + 16
                    radius: 8
                    color: Theme.surfaceSubtle
                    border.width: 1
                    border.color: Theme.borderSubtle

                    ColumnLayout {
                        id: previewCol
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 4

                        Text {
                            Layout.fillWidth: true
                            text: {
                                if (root.previewSourceName.length === 0)
                                    return qsTr("生成文件：请输入驱动名称（例如 dht11）")
                                let files = root.effectiveTargetDir + "/" + root.previewSourceName
                                if (root.createHeaderChecked && root.previewHeaderName.length > 0)
                                    files += "  +  " + root.effectiveTargetDir + "/" + root.previewHeaderName
                                return qsTr("生成文件：") + files
                            }
                            font.family: Theme.monoFont
                            font.pixelSize: 11
                            color: root.previewSourceName.length > 0 ? Theme.textPrimary : Theme.textMuted
                            elide: Text.ElideMiddle
                        }

                        Text {
                            visible: root.updateCMakeChecked
                            Layout.fillWidth: true
                            text: root.previewSourceName.length > 0
                                  ? qsTr("CMake：include → %1   |   source → %2/%3")
                                        .arg(root.effectiveTargetDir)
                                        .arg(root.effectiveTargetDir)
                                        .arg(root.previewSourceName)
                                  : qsTr("CMake：include → %1").arg(root.effectiveTargetDir)
                            font.family: Theme.monoFont
                            font.pixelSize: 11
                            color: Theme.textSecondary
                            elide: Text.ElideMiddle
                        }
                    }
                }
            }

            // 提示 / 错误反馈条
            Rectangle {
                visible: root.infoMessage.length > 0 && root.errorMessage.length === 0
                Layout.fillWidth: true
                Layout.preferredHeight: infoTxt.implicitHeight + 12
                radius: 6
                color: Theme.accentSoft
                border.width: 1
                border.color: Theme.accentBorder

                Text {
                    id: infoTxt
                    anchors.fill: parent
                    anchors.margins: 6
                    text: root.infoMessage
                    font.pixelSize: 11
                    color: Theme.accent
                    wrapMode: Text.WordWrap
                }
            }

            Rectangle {
                visible: root.errorMessage.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: errTxt.implicitHeight + 12
                radius: 6
                color: Theme.dangerSoft
                border.width: 1
                border.color: Theme.danger

                Text {
                    id: errTxt
                    anchors.fill: parent
                    anchors.margins: 6
                    text: root.errorMessage
                    font.pixelSize: 11
                    color: Theme.danger
                    wrapMode: Text.WordWrap
                }
            }
        }

        // 底部按钮栏
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderSubtle
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 14
            spacing: 8

            Item { Layout.fillWidth: true }

            DialogBtn {
                text: qsTr("取消")
                onClicked: root.close()
            }

            DialogBtn {
                text: qsTr("创建驱动")
                primary: true
                disabled: fileNameField.text.trim().length === 0
                onClicked: root.submit()
            }
        }
    }
}
