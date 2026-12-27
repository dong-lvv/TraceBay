pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs

Popup {
    id: root
    required property var toolchainManager

    signal openToolchainDetail(string toolId)

    property int activeCategory: 0 // 0: 外观, 1: 编辑器, 2: 构建与调试, 3: 编译环境

    readonly property var categories: [
        { title: qsTr("外观与主题"), subtitle: qsTr("深色/浅色主题与配色") },
        { title: qsTr("编辑器"),     subtitle: qsTr("字体、字号、缩进与补全") },
        { title: qsTr("项目与构建"), subtitle: qsTr("模板目录、CMake 与调试") },
        { title: qsTr("编译环境"),   subtitle: qsTr("Homebrew 与工具链检测") }
    ]

    readonly property var fontFamilies: ["Menlo", "Monaco", "SF Mono", "Courier New"]
    readonly property var tabSizes: [2, 4, 8]
    readonly property var jobOptions: [0, 2, 4, 8, 12]
    readonly property var interfacePresets: [
        "interface/stlink.cfg",
        "interface/cmsis-dap.cfg",
        "interface/jlink.cfg"
    ]

    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: 780
    height: 540
    padding: 0
    anchors.centerIn: Overlay.overlay

    function openAtCategory(catIndex) {
        activeCategory = catIndex >= 0 ? catIndex : 0
        templatesDirField.text = AppSettings.templatesDir
        ifaceField.text = AppSettings.openocdInterface
        portField.text = String(AppSettings.gdbPort)
        open()
    }

    Connections {
        target: AppSettings
        function onSettingsChanged() {
            if (!templatesDirField.activeFocus)
                templatesDirField.text = AppSettings.templatesDir
        }
    }

    FolderDialog {
        id: templatesFolderDialog
        title: qsTr("选择项目模板保存目录")
        onAccepted: {
            AppSettings.templatesDir = selectedFolder.toString()
            templatesDirField.text = AppSettings.templatesDir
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

    component SettingsBtn: Rectangle {
        id: sBtn
        property string text: ""
        property bool primary: false
        property bool disabled: false
        signal clicked()

        implicitHeight: 28
        implicitWidth: sBtnTxt.implicitWidth + 20
        radius: 6
        opacity: disabled ? 0.5 : 1.0
        color: {
            if (primary)
                return (!disabled && sBtnMouse.containsMouse) ? Theme.accentHover : Theme.accent
            return (!disabled && sBtnMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg
        }
        border.width: primary ? 0 : 1
        border.color: Theme.borderStrong

        Text {
            id: sBtnTxt
            anchors.centerIn: parent
            text: sBtn.text
            font.pixelSize: 12
            font.weight: sBtn.primary ? Font.Medium : Font.Normal
            color: sBtn.primary ? "#FFFFFF" : Theme.textPrimary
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

    component ToggleSwitch: Rectangle {
        id: sw
        property bool checked: false
        signal toggled()

        Layout.preferredWidth: 38
        Layout.preferredHeight: 20
        radius: 10
        color: checked ? Theme.accent : Theme.buttonBg
        border.width: checked ? 0 : 1
        border.color: Theme.borderStrong

        Rectangle {
            width: 16
            height: 16
            radius: 8
            y: 2
            x: sw.checked ? (sw.width - width - 2) : 2
            color: "#FFFFFF"

            Behavior on x {
                NumberAnimation { duration: 120 }
            }
        }

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: sw.toggled()
        }
    }

    component SettingToggleRow: Rectangle {
        id: tRow
        property string title: ""
        property string desc: ""
        property bool checked: false
        signal toggled()

        Layout.fillWidth: true
        Layout.preferredHeight: 52
        radius: 8
        color: Theme.surfaceCard
        border.width: 1
        border.color: Theme.border

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 12

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Text {
                    text: tRow.title
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    color: Theme.textPrimary
                }

                Text {
                    text: tRow.desc
                    font.pixelSize: 11
                    color: Theme.textMuted
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }

            ToggleSwitch {
                checked: tRow.checked
                onToggled: tRow.toggled()
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        // ---------------------------------------------------------------------
        // 顶部标题栏
        // ---------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 52
            color: Theme.surfaceCard
            radius: 12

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

                Text {
                    text: qsTr("设置")
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                Text {
                    text: "·  " + root.categories[root.activeCategory].title
                    font.pixelSize: 13
                    color: Theme.textSecondary
                    Layout.leftMargin: 6
                }

                Item { Layout.fillWidth: true }

                Rectangle {
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 26
                    radius: 6
                    color: closeSetMouse.containsMouse ? Theme.hoverBg : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        font.pixelSize: 16
                        color: Theme.textSecondary
                    }

                    MouseArea {
                        id: closeSetMouse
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
        // 中部主体：左侧分类栏 + 右侧配置内容
        // ---------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // 左侧分类导航
            Rectangle {
                Layout.preferredWidth: 196
                Layout.fillHeight: true
                color: Theme.sidebarBg

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4

                    Repeater {
                        model: root.categories

                        delegate: Rectangle {
                            id: catItem
                            required property int index
                            required property var modelData
                            readonly property bool isSelected: index === root.activeCategory

                            Layout.fillWidth: true
                            Layout.preferredHeight: 46
                            radius: 7
                            color: isSelected
                                   ? Theme.activeItemBg
                                   : (catMouse.containsMouse ? Theme.hoverBg : "transparent")

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 10
                                anchors.topMargin: 7
                                anchors.bottomMargin: 7
                                spacing: 1

                                Text {
                                    text: catItem.modelData.title
                                    font.pixelSize: 12
                                    font.weight: catItem.isSelected ? Font.DemiBold : Font.Normal
                                    color: catItem.isSelected ? (Theme.isDark ? "#FFFFFF" : Theme.accent) : Theme.textPrimary
                                }

                                Text {
                                    text: catItem.modelData.subtitle
                                    font.pixelSize: 10
                                    color: catItem.isSelected ? (Theme.isDark ? "#B8D7F5" : Theme.textSecondary) : Theme.textMuted
                                    elide: Text.ElideRight
                                    Layout.fillWidth: true
                                }
                            }

                            MouseArea {
                                id: catMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.activeCategory = catItem.index
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }

                Rectangle {
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    width: 1
                    color: Theme.border
                }
            }

            // 右侧设置页面区
            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: 0

                    // =========================================================
                    // 0. 外观与主题
                    // =========================================================
                    ColumnLayout {
                        visible: root.activeCategory === 0
                        Layout.fillWidth: true
                        Layout.margins: 20
                        spacing: 14

                        Text {
                            text: qsTr("颜色主题")
                            font.pixelSize: 13
                            font.weight: Font.DemiBold
                            color: Theme.textPrimary
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14

                            // 现代深色卡片
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 118
                                radius: 10
                                color: "#181818"
                                border.width: Theme.isDark ? 2 : 1
                                border.color: Theme.isDark ? Theme.accent : Theme.borderStrong

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 8

                                    // 迷你模拟窗口预览
                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        radius: 5
                                        color: "#1F1F1F"
                                        border.width: 1
                                        border.color: "#2B2B2B"

                                        RowLayout {
                                            anchors.fill: parent
                                            spacing: 0
                                            Rectangle { Layout.preferredWidth: 28; Layout.fillHeight: true; color: "#181818" }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                Layout.margins: 8
                                                spacing: 5
                                                Rectangle { Layout.preferredWidth: 76; Layout.preferredHeight: 5; radius: 2; color: "#569CD6" }
                                                Rectangle { Layout.preferredWidth: 110; Layout.preferredHeight: 5; radius: 2; color: "#DCDCAA" }
                                                Rectangle { Layout.preferredWidth: 64; Layout.preferredHeight: 5; radius: 2; color: "#6A9955" }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: qsTr("现代深色 (Dark Modern)")
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            color: "#CCCCCC"
                                            Layout.fillWidth: true
                                        }
                                        Text {
                                            visible: Theme.isDark
                                            text: "✓"
                                            font.pixelSize: 13
                                            font.weight: Font.Bold
                                            color: "#3794FF"
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Theme.setDark(true)
                                }
                            }

                            // 现代浅色卡片
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 118
                                radius: 10
                                color: "#F6F7F9"
                                border.width: !Theme.isDark ? 2 : 1
                                border.color: !Theme.isDark ? Theme.accent : Theme.borderStrong

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 12
                                    spacing: 8

                                    Rectangle {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        radius: 5
                                        color: "#FFFFFF"
                                        border.width: 1
                                        border.color: "#E5E7EB"

                                        RowLayout {
                                            anchors.fill: parent
                                            spacing: 0
                                            Rectangle { Layout.preferredWidth: 28; Layout.fillHeight: true; color: "#F3F4F6" }
                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                Layout.margins: 8
                                                spacing: 5
                                                Rectangle { Layout.preferredWidth: 76; Layout.preferredHeight: 5; radius: 2; color: "#0000FF" }
                                                Rectangle { Layout.preferredWidth: 110; Layout.preferredHeight: 5; radius: 2; color: "#795E26" }
                                                Rectangle { Layout.preferredWidth: 64; Layout.preferredHeight: 5; radius: 2; color: "#008000" }
                                            }
                                        }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: qsTr("现代浅色 (Light Modern)")
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            color: "#1F2328"
                                            Layout.fillWidth: true
                                        }
                                        Text {
                                            visible: !Theme.isDark
                                            text: "✓"
                                            font.pixelSize: 13
                                            font.weight: Font.Bold
                                            color: "#0066CC"
                                        }
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Theme.setDark(false)
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("切换主题会同步更新 macOS 原生窗口标题栏、所有工具窗口以及 C / CMake 代码语法高亮配色，并自动记住你的偏好。")
                            font.pixelSize: 12
                            color: Theme.textMuted
                            wrapMode: Text.WordWrap
                            lineHeight: 1.4
                        }
                    }

                    // =========================================================
                    // 1. 编辑器设置
                    // =========================================================
                    ColumnLayout {
                        visible: root.activeCategory === 1
                        Layout.fillWidth: true
                        Layout.margins: 20
                        spacing: 10

                        // 字号调节
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 10

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: qsTr("字体大小"); font.pixelSize: 13; font.weight: Font.Medium; color: Theme.textPrimary }
                                    Text { text: qsTr("调整代码编辑器与行号字体像素大小（10 – 24 px）"); font.pixelSize: 11; color: Theme.textMuted }
                                }

                                SettingsBtn {
                                    text: "−"
                                    implicitWidth: 30
                                    disabled: AppSettings.editorFontSize <= 10
                                    onClicked: AppSettings.editorFontSize = AppSettings.editorFontSize - 1
                                }

                                Text {
                                    Layout.preferredWidth: 42
                                    horizontalAlignment: Text.AlignHCenter
                                    text: AppSettings.editorFontSize + " px"
                                    font.family: Theme.monoFont
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: Theme.textPrimary
                                }

                                SettingsBtn {
                                    text: "+"
                                    implicitWidth: 30
                                    disabled: AppSettings.editorFontSize >= 24
                                    onClicked: AppSettings.editorFontSize = AppSettings.editorFontSize + 1
                                }
                            }
                        }

                        // 字体选择
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: qsTr("等宽字体"); font.pixelSize: 13; font.weight: Font.Medium; color: Theme.textPrimary }
                                    Text { text: qsTr("选择代码编辑器使用的等宽编程字体"); font.pixelSize: 11; color: Theme.textMuted }
                                }

                                Repeater {
                                    model: root.fontFamilies
                                    delegate: SettingsBtn {
                                        required property string modelData
                                        text: modelData
                                        primary: AppSettings.editorFontFamily === modelData
                                        onClicked: AppSettings.editorFontFamily = modelData
                                    }
                                }
                            }
                        }

                        // Tab 缩进宽度
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 8

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: qsTr("Tab 缩进空格数"); font.pixelSize: 13; font.weight: Font.Medium; color: Theme.textPrimary }
                                    Text { text: qsTr("按 Tab 键或智能换行时插入的空格宽度"); font.pixelSize: 11; color: Theme.textMuted }
                                }

                                Repeater {
                                    model: root.tabSizes
                                    delegate: SettingsBtn {
                                        required property int modelData
                                        text: modelData + qsTr(" 空格")
                                        primary: AppSettings.tabSize === modelData
                                        onClicked: AppSettings.tabSize = modelData
                                    }
                                }
                            }
                        }

                        SettingToggleRow {
                            title: qsTr("括号与引号自动闭合")
                            desc: qsTr("输入 ( { [ \" ' 时自动补全右半边并支持选中包裹")
                            checked: AppSettings.autoCloseBrackets
                            onToggled: AppSettings.autoCloseBrackets = !AppSettings.autoCloseBrackets
                        }

                        SettingToggleRow {
                            title: qsTr("代码自动补全提示")
                            desc: qsTr("输入 C 关键字、STM32 HAL API 或 CMake 命令时自动弹出补全")
                            checked: AppSettings.autoComplete
                            onToggled: AppSettings.autoComplete = !AppSettings.autoComplete
                        }

                        SettingToggleRow {
                            title: qsTr("长行自动换行 (Word Wrap)")
                            desc: qsTr("超出编辑器可视宽度时自动折行显示")
                            checked: AppSettings.editorWordWrap
                            onToggled: AppSettings.editorWordWrap = !AppSettings.editorWordWrap
                        }

                        SettingToggleRow {
                            title: qsTr("显示行号")
                            desc: qsTr("在代码编辑区左侧显示行号（保留断点点击区域）")
                            checked: AppSettings.showLineNumbers
                            onToggled: AppSettings.showLineNumbers = !AppSettings.showLineNumbers
                        }

                        SettingToggleRow {
                            title: qsTr("高亮当前光标行")
                            desc: qsTr("以柔和背景条突出显示光标所在代码行")
                            checked: AppSettings.highlightCurrentLine
                            onToggled: AppSettings.highlightCurrentLine = !AppSettings.highlightCurrentLine
                        }

                        SettingToggleRow {
                            title: qsTr("实时代码错误检查（红色波浪线）")
                            desc: qsTr("编辑 C/C++ 代码时自动调用 arm-none-eabi-gcc 实时检查语法与类型错误，并用红/黄波浪线标注")
                            checked: AppSettings.liveDiagnostics
                            onToggled: AppSettings.liveDiagnostics = !AppSettings.liveDiagnostics
                        }
                    }

                    // =========================================================
                    // 2. 项目与构建设置
                    // =========================================================
                    ColumnLayout {
                        visible: root.activeCategory === 2
                        Layout.fillWidth: true
                        Layout.margins: 20
                        spacing: 10

                        // 项目模板保存目录
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 96
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text {
                                            text: qsTr("模板保存目录")
                                            font.pixelSize: 13
                                            font.weight: Font.Medium
                                            color: Theme.textPrimary
                                        }
                                        Text {
                                            text: qsTr("按芯片系列子目录（f1、f4、f7 等）管理模板，新建项目将自动遍历此目录")
                                            font.pixelSize: 11
                                            color: Theme.textMuted
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }

                                    SettingsBtn {
                                        text: qsTr("打开目录")
                                        onClicked: AppSettings.openTemplatesDirectory()
                                    }

                                    SettingsBtn {
                                        text: qsTr("恢复默认")
                                        disabled: AppSettings.templatesDir === AppSettings.defaultTemplatesDir
                                        onClicked: {
                                            AppSettings.templatesDir = AppSettings.defaultTemplatesDir
                                            templatesDirField.text = AppSettings.templatesDir
                                        }
                                    }
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8

                                    TextField {
                                        id: templatesDirField
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 30
                                        font.family: Theme.monoFont
                                        font.pixelSize: 11
                                        color: Theme.textPrimary
                                        text: AppSettings.templatesDir
                                        leftPadding: 10
                                        rightPadding: 10
                                        selectByMouse: true
                                        background: Rectangle {
                                            radius: 6
                                            color: Theme.inputBg
                                            border.width: 1
                                            border.color: templatesDirField.activeFocus ? Theme.accent : Theme.borderStrong
                                        }
                                        onEditingFinished: {
                                            if (text.trim().length > 0)
                                                AppSettings.templatesDir = text.trim()
                                            else
                                                text = AppSettings.templatesDir
                                        }
                                    }

                                    SettingsBtn {
                                        text: qsTr("浏览...")
                                        onClicked: templatesFolderDialog.open()
                                    }
                                }
                            }
                        }

                        SettingToggleRow {
                            title: qsTr("编译 / 烧录 / 调试前自动保存")
                            desc: qsTr("触发构建或下载前自动保存所有未保存的打开文件")
                            checked: AppSettings.autoSaveBeforeBuild
                            onToggled: AppSettings.autoSaveBeforeBuild = !AppSettings.autoSaveBeforeBuild
                        }

                        // 并行编译线程数
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 6

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: qsTr("并行编译线程数"); font.pixelSize: 13; font.weight: Font.Medium; color: Theme.textPrimary }
                                    Text { text: qsTr("传递给 cmake --build --parallel 的并发任务数"); font.pixelSize: 11; color: Theme.textMuted }
                                }

                                Repeater {
                                    model: root.jobOptions
                                    delegate: SettingsBtn {
                                        required property int modelData
                                        text: modelData === 0 ? qsTr("自动") : String(modelData)
                                        primary: AppSettings.buildJobs === modelData
                                        onClicked: AppSettings.buildJobs = modelData
                                    }
                                }
                            }
                        }

                        // OpenOCD 调试器接口脚本
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 86
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 8

                                RowLayout {
                                    Layout.fillWidth: true
                                    Text { text: qsTr("OpenOCD 调试器接口 (-f)"); font.pixelSize: 13; font.weight: Font.Medium; color: Theme.textPrimary }
                                    Item { Layout.fillWidth: true }
                                    Repeater {
                                        model: root.interfacePresets
                                        delegate: SettingsBtn {
                                            required property string modelData
                                            implicitHeight: 22
                                            text: modelData.replace("interface/", "").replace(".cfg", "")
                                            primary: AppSettings.openocdInterface === modelData
                                            onClicked: {
                                                AppSettings.openocdInterface = modelData
                                                ifaceField.text = modelData
                                            }
                                        }
                                    }
                                }

                                TextField {
                                    id: ifaceField
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 30
                                    font.family: Theme.monoFont
                                    font.pixelSize: 12
                                    color: Theme.textPrimary
                                    text: AppSettings.openocdInterface
                                    leftPadding: 10
                                    rightPadding: 10
                                    selectByMouse: true
                                    background: Rectangle {
                                        radius: 6
                                        color: Theme.inputBg
                                        border.width: 1
                                        border.color: ifaceField.activeFocus ? Theme.accent : Theme.borderStrong
                                    }
                                    onEditingFinished: {
                                        if (text.trim().length > 0)
                                            AppSettings.openocdInterface = text.trim()
                                    }
                                }
                            }
                        }

                        // OpenOCD GDB 端口
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 14
                                spacing: 10

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text { text: qsTr("OpenOCD GDB 服务端口"); font.pixelSize: 13; font.weight: Font.Medium; color: Theme.textPrimary }
                                    Text { text: qsTr("本地 GDB 远程调试连接端口（默认 3333）"); font.pixelSize: 11; color: Theme.textMuted }
                                }

                                TextField {
                                    id: portField
                                    Layout.preferredWidth: 84
                                    Layout.preferredHeight: 30
                                    font.family: Theme.monoFont
                                    font.pixelSize: 12
                                    color: Theme.textPrimary
                                    horizontalAlignment: Text.AlignHCenter
                                    text: String(AppSettings.gdbPort)
                                    selectByMouse: true
                                    background: Rectangle {
                                        radius: 6
                                        color: Theme.inputBg
                                        border.width: 1
                                        border.color: portField.activeFocus ? Theme.accent : Theme.borderStrong
                                    }
                                    onEditingFinished: {
                                        let p = parseInt(text)
                                        if (!isNaN(p) && p >= 1024 && p <= 65535)
                                            AppSettings.gdbPort = p
                                        else
                                            text = String(AppSettings.gdbPort)
                                    }
                                }
                            }
                        }

                        SettingToggleRow {
                            title: qsTr("启动调试时自动停在 main()")
                            desc: qsTr("进入调试会话时自动设置临时断点停在 main 入口处")
                            checked: AppSettings.stopAtMain
                            onToggled: AppSettings.stopAtMain = !AppSettings.stopAtMain
                        }
                    }

                    // =========================================================
                    // 3. 编译环境（与状态栏工具链同步，支持检测/配置/安装）
                    // =========================================================
                    ColumnLayout {
                        visible: root.activeCategory === 3
                        Layout.fillWidth: true
                        Layout.margins: 20
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text { text: qsTr("STM32 编译与烧录工具链"); font.pixelSize: 13; font.weight: Font.DemiBold; color: Theme.textPrimary }
                                Text { text: qsTr("与状态栏实时同步，可查看版本、设置自定义路径、一键通过 Homebrew 安装"); font.pixelSize: 11; color: Theme.textMuted }
                            }

                            SettingsBtn {
                                text: qsTr("全部重新检测")
                                onClicked: root.toolchainManager.detectAll()
                            }
                        }

                        Repeater {
                            model: root.toolchainManager

                            delegate: Rectangle {
                                id: envCard
                                required property string toolId
                                required property string label
                                required property string displayName
                                required property bool installed
                                required property bool checking
                                required property bool installing
                                required property string resolvedPath
                                required property string versionSummary

                                Layout.fillWidth: true
                                Layout.preferredHeight: 62
                                radius: 8
                                color: Theme.surfaceCard
                                border.width: 1
                                border.color: Theme.border

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 10
                                        Layout.preferredHeight: 10
                                        radius: 5
                                        color: envCard.checking || envCard.installing
                                               ? Theme.warning
                                               : (envCard.installed ? Theme.success : Theme.danger)
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        RowLayout {
                                            spacing: 8
                                            Text {
                                                text: envCard.displayName
                                                font.pixelSize: 12
                                                font.weight: Font.DemiBold
                                                color: Theme.textPrimary
                                            }
                                            Text {
                                                text: envCard.installing
                                                      ? qsTr("安装中...")
                                                      : (envCard.checking
                                                         ? qsTr("检测中...")
                                                         : (envCard.installed ? envCard.versionSummary : qsTr("未检测到")))
                                                font.family: Theme.monoFont
                                                font.pixelSize: 11
                                                color: envCard.installed ? Theme.success : Theme.danger
                                                elide: Text.ElideRight
                                                Layout.fillWidth: true
                                            }
                                        }

                                        Text {
                                            text: envCard.resolvedPath.length > 0 ? envCard.resolvedPath : qsTr("点击右侧“配置”指定路径或一键安装")
                                            font.family: Theme.monoFont
                                            font.pixelSize: 10
                                            color: Theme.textMuted
                                            elide: Text.ElideMiddle
                                            Layout.fillWidth: true
                                        }
                                    }

                                    SettingsBtn {
                                        text: qsTr("检测")
                                        implicitHeight: 26
                                        disabled: envCard.checking || envCard.installing
                                        onClicked: root.toolchainManager.detectTool(envCard.toolId)
                                    }

                                    SettingsBtn {
                                        text: envCard.installed ? qsTr("详情 / 路径") : qsTr("安装 / 配置")
                                        primary: !envCard.installed
                                        implicitHeight: 26
                                        onClicked: root.openToolchainDetail(envCard.toolId)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------------------------
        // 底部栏
        // ---------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 50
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

                SettingsBtn {
                    text: qsTr("恢复默认设置")
                    onClicked: {
                        AppSettings.resetToDefaults()
                        ifaceField.text = AppSettings.openocdInterface
                        portField.text = String(AppSettings.gdbPort)
                    }
                }

                Item { Layout.fillWidth: true }

                SettingsBtn {
                    text: qsTr("完成")
                    primary: true
                    onClicked: root.close()
                }
            }
        }
    }
}
