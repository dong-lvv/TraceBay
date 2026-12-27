pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs

Popup {
    id: root
    required property var templateManager

    signal projectCreated(string projectPath, string entryFilePath, string templateName)

    property string activeFilter: "all" // "all" | "series:<dir>"
    property string selectedTemplateId: ""
    property string errorMessage: ""
    property string statusMessage: ""
    property var filteredTemplates: []

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: 800
    height: 560
    padding: 0
    anchors.centerIn: Overlay.overlay

    function openWizard() {
        errorMessage = ""
        statusMessage = ""
        templateManager.refresh()
        if (locationField.text.trim().length === 0) {
            locationField.text = templateManager.defaultProjectsDir
        }
        if (projectNameField.text.trim().length === 0) {
            projectNameField.text = "stm32_app"
        }
        rebuildFiltered()
        open()
        projectNameField.forceActiveFocus()
        projectNameField.selectAll()
    }

    function countForFilter(filterKey) {
        let list = templateManager ? templateManager.templates : []
        if (filterKey === "all")
            return list.length
        if (filterKey.startsWith("series:")) {
            let key = filterKey.substring(7)
            let n = 0
            for (let i = 0; i < list.length; ++i) {
                if (list[i].seriesDir === key)
                    n++
            }
            return n
        }
        return 0
    }

    function seriesDisplayName(seriesKey) {
        if (!seriesKey)
            return ""
        let lower = seriesKey.toLowerCase()
        if (/^[fghluw][0-9][a-z0-9]?$/.test(lower))
            return "STM32 " + lower.toUpperCase()
        return seriesKey.toUpperCase()
    }

    function rebuildFiltered() {
        let list = templateManager ? templateManager.templates : []
        let out = []
        for (let i = 0; i < list.length; ++i) {
            let t = list[i]
            if (activeFilter === "all") {
                out.push(t)
            } else if (activeFilter.startsWith("series:")) {
                if (t.seriesDir === activeFilter.substring(7))
                    out.push(t)
            }
        }
        filteredTemplates = out

        let stillExists = false
        for (let j = 0; j < out.length; ++j) {
            if (out[j].id === selectedTemplateId) {
                stillExists = true
                break
            }
        }
        if (!stillExists) {
            selectedTemplateId = out.length > 0 ? out[0].id : ""
        }
    }

    function submitCreate() {
        errorMessage = ""
        statusMessage = ""
        if (selectedTemplateId.length === 0) {
            errorMessage = qsTr("请先在上方选择一个工程模板。")
            return
        }
        let res = templateManager.createProjectFromTemplate(
            selectedTemplateId,
            projectNameField.text,
            locationField.text
        )
        if (res.ok) {
            close()
            root.projectCreated(res.projectPath, res.entryFilePath ? res.entryFilePath : "", res.templateName ? res.templateName : "")
        } else {
            errorMessage = res.error ? res.error : qsTr("创建项目失败。")
        }
    }

    Connections {
        target: root.templateManager
        function onTemplatesChanged() {
            root.rebuildFiltered()
        }
    }

    onActiveFilterChanged: rebuildFiltered()

    FolderDialog {
        id: saveLocationDialog
        title: qsTr("选择项目保存目录")
        onAccepted: {
            let clean = root.templateManager.normalizePath(selectedFolder.toString())
            if (clean.length > 0)
                locationField.text = clean
        }
    }

    FolderDialog {
        id: importTemplateDialog
        title: qsTr("选择要导入的 CMake 工程模板目录")
        onAccepted: {
            root.errorMessage = ""
            root.statusMessage = ""
            let res = root.templateManager.importTemplateFolder(selectedFolder.toString())
            if (res.ok) {
                if (res.seriesDir)
                    root.activeFilter = "series:" + res.seriesDir
                root.rebuildFiltered()
                if (res.templateId)
                    root.selectedTemplateId = res.templateId
                root.statusMessage = qsTr("模板导入成功，已保存到 ") + (res.templatePath ? res.templatePath : root.templateManager.templatesRootDir)
            } else {
                root.errorMessage = res.error ? res.error : qsTr("导入模板失败。")
            }
        }
    }

    FolderDialog {
        id: changeTemplatesRootDialog
        title: qsTr("选择模板保存目录")
        onAccepted: {
            AppSettings.templatesDir = selectedFolder.toString()
            root.activeFilter = "all"
            root.errorMessage = ""
            root.statusMessage = qsTr("模板目录已切换为：") + AppSettings.templatesDir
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

    component WizardBtn: Rectangle {
        id: wBtn
        property string text: ""
        property bool primary: false
        property bool subtle: false
        property bool disabled: false
        signal clicked()

        implicitHeight: 30
        implicitWidth: wBtnTxt.implicitWidth + 22
        radius: 6
        opacity: disabled ? 0.45 : 1.0
        color: {
            if (primary)
                return (!disabled && wBtnMouse.containsMouse) ? Theme.accentHover : Theme.accent
            if (subtle)
                return (!disabled && wBtnMouse.containsMouse) ? Theme.hoverBg : "transparent"
            return (!disabled && wBtnMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg
        }
        border.width: (primary || subtle) ? 0 : 1
        border.color: Theme.borderStrong

        Text {
            id: wBtnTxt
            anchors.centerIn: parent
            text: wBtn.text
            font.pixelSize: 12
            font.weight: wBtn.primary ? Font.Medium : Font.Normal
            color: wBtn.primary ? "#FFFFFF" : Theme.textPrimary
        }

        MouseArea {
            id: wBtnMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !wBtn.disabled
            cursorShape: wBtn.disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: wBtn.clicked()
        }
    }

    component FilterNavRow: Rectangle {
        id: navRow
        property string label: ""
        property string filterKey: ""
        property int badgeCount: 0
        readonly property bool active: root.activeFilter === filterKey

        Layout.fillWidth: true
        Layout.preferredHeight: 32
        radius: 6
        color: active ? Theme.activeItemBg : (navMouse.containsMouse ? Theme.hoverBg : "transparent")

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 8
            spacing: 6

            Text {
                text: navRow.label
                font.pixelSize: 12
                font.weight: navRow.active ? Font.DemiBold : Font.Normal
                color: navRow.active ? Theme.accent : Theme.textPrimary
                elide: Text.ElideRight
                Layout.fillWidth: true
            }

            Rectangle {
                Layout.preferredWidth: Math.max(20, countTxt.implicitWidth + 10)
                Layout.preferredHeight: 18
                radius: 9
                color: navRow.active ? Theme.accentSoft : Theme.surfaceSubtle

                Text {
                    id: countTxt
                    anchors.centerIn: parent
                    text: String(navRow.badgeCount)
                    font.pixelSize: 10
                    font.weight: Font.Medium
                    color: navRow.active ? Theme.accent : Theme.textMuted
                }
            }
        }

        MouseArea {
            id: navMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.activeFilter = navRow.filterKey
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        // 顶部标题栏
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            color: Theme.sidebarBg
            radius: 12

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 12
                color: Theme.sidebarBg
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 20
                anchors.rightMargin: 14
                spacing: 8

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Text {
                        text: qsTr("新建 STM32 项目")
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                    }

                    Text {
                        text: qsTr("模板目录：") + (root.templateManager ? root.templateManager.templatesRootDir : "")
                        font.family: Theme.monoFont
                        font.pixelSize: 11
                        color: Theme.textMuted
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }

                WizardBtn {
                    text: qsTr("导入模板...")
                    onClicked: importTemplateDialog.open()
                }

                WizardBtn {
                    text: qsTr("刷新")
                    onClicked: {
                        root.errorMessage = ""
                        root.statusMessage = ""
                        root.templateManager.refresh()
                        root.rebuildFiltered()
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 28
                    radius: 6
                    color: closeDlgMouse.containsMouse ? Theme.hoverBg : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: "✕"
                        font.pixelSize: 13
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

        // 中部主体：左侧芯片系列筛选 + 右侧模板列表与创建表单
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // 左侧导航栏（按模板目录下的芯片系列子目录分类）
            Rectangle {
                Layout.preferredWidth: 184
                Layout.fillHeight: true
                color: Theme.sidebarBg

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    FilterNavRow {
                        label: qsTr("全部模板")
                        filterKey: "all"
                        badgeCount: root.countForFilter("all")
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        Layout.topMargin: 6
                        Layout.bottomMargin: 6
                        color: Theme.borderSubtle
                    }

                    Text {
                        Layout.leftMargin: 6
                        Layout.bottomMargin: 2
                        text: qsTr("芯片系列目录")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        color: Theme.textMuted
                    }

                    Flickable {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: width
                        contentHeight: familyCol.implicitHeight

                        ColumnLayout {
                            id: familyCol
                            width: parent.width
                            spacing: 4

                            Repeater {
                                model: root.templateManager ? root.templateManager.families : []

                                delegate: FilterNavRow {
                                    id: famRow
                                    required property string modelData
                                    label: root.seriesDisplayName(famRow.modelData) + " (" + famRow.modelData + ")"
                                    filterKey: "series:" + famRow.modelData
                                    badgeCount: root.countForFilter("series:" + famRow.modelData)
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        Layout.topMargin: 4
                        Layout.bottomMargin: 4
                        color: Theme.borderSubtle
                    }

                    WizardBtn {
                        Layout.fillWidth: true
                        text: qsTr("打开模板目录")
                        subtle: true
                        onClicked: root.templateManager.openTemplatesDir()
                    }

                    WizardBtn {
                        Layout.fillWidth: true
                        text: qsTr("更改模板目录...")
                        subtle: true
                        onClicked: changeTemplatesRootDialog.open()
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

            // 右侧模板卡片区 + 底部项目配置表单
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 0

                // 模板列表区
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // 无模板空态
                    Column {
                        visible: root.filteredTemplates.length === 0
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 48, 420)
                        spacing: 8

                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: root.activeFilter.startsWith("series:")
                                  ? (root.seriesDisplayName(root.activeFilter.substring(7)) + qsTr(" 目录下暂无模板"))
                                  : qsTr("模板目录中暂无工程模板")
                            font.pixelSize: 14
                            font.weight: Font.DemiBold
                            color: Theme.textPrimary
                        }

                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: {
                                let base = root.templateManager ? root.templateManager.templatesRootDir : "~/TraceBay/templates"
                                let sub = root.activeFilter.startsWith("series:")
                                          ? ("/" + root.activeFilter.substring(7))
                                          : "/f1"
                                return qsTr("你可以直接把 STM32 CMake 工程放到 ") + base + sub
                                       + qsTr(" 目录中并点击刷新，或点击右上角“导入模板...”，也可以在打开任意工程后通过“项目 → 将当前项目保存为模板...”一键保存。")
                            }
                            font.pixelSize: 12
                            color: Theme.textMuted
                            lineHeight: 1.45
                        }
                    }

                    ListView {
                        id: tplListView
                        visible: root.filteredTemplates.length > 0
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10
                        clip: true
                        model: root.filteredTemplates

                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }

                        delegate: Rectangle {
                            id: tplCard
                            required property var modelData
                            readonly property bool isSelected: root.selectedTemplateId === modelData.id

                            width: tplListView.width
                            height: cardCol.implicitHeight + 24
                            radius: 8
                            color: isSelected
                                   ? Theme.activeItemBg
                                   : (cardMouse.containsMouse ? Theme.hoverBg : Theme.surfaceCard)
                            border.width: isSelected ? 2 : 1
                            border.color: isSelected ? Theme.accent : Theme.border

                            MouseArea {
                                id: cardMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.selectedTemplateId = tplCard.modelData.id
                                    root.errorMessage = ""
                                }
                                onDoubleClicked: {
                                    root.selectedTemplateId = tplCard.modelData.id
                                    root.submitCreate()
                                }
                            }

                            ColumnLayout {
                                id: cardCol
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 12
                                spacing: 6

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    // 系列子目录徽章（如 F1 / F4 / F7）
                                    Rectangle {
                                        Layout.preferredWidth: seriesBadgeTxt.implicitWidth + 12
                                        Layout.preferredHeight: 20
                                        radius: 4
                                        color: Theme.successSoft

                                        Text {
                                            id: seriesBadgeTxt
                                            anchors.centerIn: parent
                                            text: tplCard.modelData.seriesDir.toUpperCase()
                                            font.family: Theme.monoFont
                                            font.pixelSize: 10
                                            font.weight: Font.Bold
                                            color: Theme.success
                                        }
                                    }

                                    Text {
                                        text: tplCard.modelData.name
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        color: Theme.textPrimary
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    // 芯片型号徽章
                                    Rectangle {
                                        Layout.preferredWidth: mcuBadgeTxt.implicitWidth + 14
                                        Layout.preferredHeight: 20
                                        radius: 4
                                        color: Theme.accentSoft

                                        Text {
                                            id: mcuBadgeTxt
                                            anchors.centerIn: parent
                                            text: tplCard.modelData.mcu
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            color: Theme.accent
                                        }
                                    }

                                    // 删除模板按钮
                                    Rectangle {
                                        Layout.preferredWidth: delTxt.implicitWidth + 12
                                        Layout.preferredHeight: 20
                                        radius: 4
                                        color: delMouse.containsMouse ? Theme.dangerSoft : "transparent"

                                        Text {
                                            id: delTxt
                                            anchors.centerIn: parent
                                            text: qsTr("删除")
                                            font.pixelSize: 11
                                            color: Theme.danger
                                        }

                                        MouseArea {
                                            id: delMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: function(mouse) {
                                                mouse.accepted = true
                                                let res = root.templateManager.deleteTemplate(tplCard.modelData.id)
                                                if (!res.ok && res.error)
                                                    root.errorMessage = res.error
                                                else
                                                    root.statusMessage = qsTr("已将模板移至废纸篓。")
                                            }
                                        }
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: tplCard.modelData.description
                                    font.pixelSize: 12
                                    color: Theme.textSecondary
                                    wrapMode: Text.WordWrap
                                    lineHeight: 1.35
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    Text {
                                        text: qsTr("目录: ") + tplCard.modelData.seriesDir
                                              + "  ·  " + qsTr("框架: ") + tplCard.modelData.framework
                                        font.pixelSize: 11
                                        color: Theme.textMuted
                                    }

                                    Item { Layout.fillWidth: true }

                                    Repeater {
                                        model: tplCard.modelData.tags ? tplCard.modelData.tags : []

                                        delegate: Rectangle {
                                            id: tagChip
                                            required property string modelData
                                            Layout.preferredWidth: tagTxt.implicitWidth + 10
                                            Layout.preferredHeight: 18
                                            radius: 4
                                            color: Theme.surfaceSubtle

                                            Text {
                                                id: tagTxt
                                                anchors.centerIn: parent
                                                text: tagChip.modelData
                                                font.pixelSize: 10
                                                color: Theme.textSecondary
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // 分隔线
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: Theme.border
                }

                // 底部项目名称与保存目录配置表单
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: formCol.implicitHeight + 28
                    color: Theme.panelBg

                    ColumnLayout {
                        id: formCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 14
                        spacing: 10

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Text {
                                text: qsTr("项目名称")
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: Theme.textSecondary
                            }

                            TextField {
                                id: projectNameField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 32
                                font.pixelSize: 12
                                color: Theme.textPrimary
                                placeholderTextColor: Theme.textMuted
                                placeholderText: qsTr("例如：stm32_blink 或 motor_ctrl")
                                leftPadding: 10
                                rightPadding: 10
                                selectByMouse: true
                                background: Rectangle {
                                    radius: 6
                                    color: Theme.inputBg
                                    border.width: 1
                                    border.color: projectNameField.activeFocus ? Theme.accent : Theme.borderStrong
                                }
                                onAccepted: root.submitCreate()
                            }

                            Text {
                                text: qsTr("保存位置")
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: Theme.textSecondary
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8

                                TextField {
                                    id: locationField
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 32
                                    font.family: Theme.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textPrimary
                                    placeholderTextColor: Theme.textMuted
                                    placeholderText: qsTr("选择项目父目录")
                                    leftPadding: 10
                                    rightPadding: 10
                                    selectByMouse: true
                                    background: Rectangle {
                                        radius: 6
                                        color: Theme.inputBg
                                        border.width: 1
                                        border.color: locationField.activeFocus ? Theme.accent : Theme.borderStrong
                                    }
                                    onAccepted: root.submitCreate()
                                }

                                WizardBtn {
                                    text: qsTr("浏览...")
                                    onClicked: saveLocationDialog.open()
                                }
                            }
                        }

                        // 目标路径预览
                        Text {
                            Layout.fillWidth: true
                            text: {
                                let base = locationField.text.trim()
                                let name = projectNameField.text.trim()
                                if (base.length === 0) return ""
                                let sep = base.endsWith("/") ? "" : "/"
                                return qsTr("工程目录预览：") + base + sep + (name.length > 0 ? name : "<项目名>")
                            }
                            font.family: Theme.monoFont
                            font.pixelSize: 11
                            color: Theme.textMuted
                            elide: Text.ElideMiddle
                        }

                        // 提示/错误信息
                        Text {
                            visible: root.errorMessage.length > 0 || root.statusMessage.length > 0
                            Layout.fillWidth: true
                            text: root.errorMessage.length > 0 ? root.errorMessage : root.statusMessage
                            font.pixelSize: 12
                            color: root.errorMessage.length > 0 ? Theme.danger : Theme.success
                            wrapMode: Text.WordWrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            spacing: 8

                            Item { Layout.fillWidth: true }

                            WizardBtn {
                                text: qsTr("取消")
                                onClicked: root.close()
                            }

                            WizardBtn {
                                text: qsTr("创建并打开项目")
                                primary: true
                                disabled: root.selectedTemplateId.length === 0
                                          || projectNameField.text.trim().length === 0
                                          || locationField.text.trim().length === 0
                                onClicked: root.submitCreate()
                            }
                        }
                    }
                }
            }
        }
    }
}
