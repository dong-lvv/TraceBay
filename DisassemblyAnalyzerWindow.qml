pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs

Window {
    id: win
    required property var toolchainManager

    signal navigateToSource(string filePath, int line)
    signal reloadProjectElfRequested()

    width: 1120
    height: 700
    minimumWidth: 860
    minimumHeight: 540
    title: disasm.elfFileName.length > 0
           ? (disasm.elfFileName + qsTr(" — 反汇编分析 — TraceBay"))
           : qsTr("反汇编与符号分析 — TraceBay")
    color: Theme.windowBg
    visible: false

    property int leftTab: 0               // 0: 符号表, 1: 内存段
    property string symbolCategory: "all" // "all" | "code" | "data"
    property string sortBy: "size"        // "size" | "address" | "name"
    property string symbolQuery: ""
    property string disasmQuery: ""
    property var filteredSymbols: []
    property var filteredDisasm: []
    property real maxSymbolSize: 1
    property string noticeText: ""
    property bool exportFullMode: false

    // 符号跳转历史栈
    property var navHistory: []
    property int navIndex: -1
    property bool _navigatingHistory: false

    function openForElf(elfPath, initialSymbol) {
        noticeText = ""
        navHistory = []
        navIndex = -1
        show()
        Theme.syncNativeAppearance()
        raise()
        requestActivate()
        disasm.loadElf(elfPath, initialSymbol ? initialSymbol : "")
    }

    function openWindowOnly() {
        noticeText = ""
        show()
        Theme.syncNativeAppearance()
        raise()
        requestActivate()
    }

    function selectSymbol(symName, pushHistory) {
        if (!symName || symName.length === 0)
            return
        if (pushHistory !== false && !_navigatingHistory) {
            let nextHist = navHistory.slice(0, navIndex + 1)
            if (nextHist.length === 0 || nextHist[nextHist.length - 1] !== symName) {
                nextHist.push(symName)
                navHistory = nextHist
                navIndex = nextHist.length - 1
            }
        }
        disasm.disassembleSymbol(symName)
    }

    function goBack() {
        if (navIndex <= 0)
            return
        _navigatingHistory = true
        navIndex -= 1
        disasm.disassembleSymbol(navHistory[navIndex])
        _navigatingHistory = false
    }

    function goForward() {
        if (navIndex < 0 || navIndex >= navHistory.length - 1)
            return
        _navigatingHistory = true
        navIndex += 1
        disasm.disassembleSymbol(navHistory[navIndex])
        _navigatingHistory = false
    }

    function rebuildFilteredSymbols() {
        let all = disasm.symbols
        let q = symbolQuery.trim().toLowerCase()
        let out = []
        let maxSz = 1
        for (let i = 0; i < all.length; ++i) {
            let s = all[i]
            if (symbolCategory !== "all" && s.category !== symbolCategory)
                continue
            if (q.length > 0) {
                let hit = s.name.toLowerCase().indexOf(q) >= 0
                          || s.address.toLowerCase().indexOf(q) >= 0
                if (!hit)
                    continue
            }
            if (s.size > maxSz)
                maxSz = s.size
            out.push(s)
        }

        if (sortBy === "address") {
            out.sort(function(a, b) { return a.addressInt - b.addressInt })
        } else if (sortBy === "name") {
            out.sort(function(a, b) { return a.name.toLowerCase().localeCompare(b.name.toLowerCase()) })
        } else {
            out.sort(function(a, b) {
                if (b.size !== a.size) return b.size - a.size
                return a.name.toLowerCase().localeCompare(b.name.toLowerCase())
            })
        }

        maxSymbolSize = maxSz
        filteredSymbols = out
    }

    function rebuildFilteredDisasm() {
        let rows = disasm.disassemblyLines
        let q = disasmQuery.trim().toLowerCase()
        if (q.length === 0) {
            filteredDisasm = rows
            return
        }
        let out = []
        for (let i = 0; i < rows.length; ++i) {
            let r = rows[i]
            if (r.kind === "func" || r.kind === "meta") {
                out.push(r)
            } else if (r.kind === "insn") {
                if (r.address.toLowerCase().indexOf(q) >= 0
                    || r.mnemonic.toLowerCase().indexOf(q) >= 0
                    || r.operands.toLowerCase().indexOf(q) >= 0
                    || r.bytes.toLowerCase().indexOf(q) >= 0
                    || r.comment.toLowerCase().indexOf(q) >= 0) {
                    out.push(r)
                }
            } else if (r.kind === "file" || r.kind === "source") {
                if (r.text.toLowerCase().indexOf(q) >= 0)
                    out.push(r)
            }
        }
        filteredDisasm = out
    }

    function mnemonicColor(insnClass) {
        if (Theme.isDark) {
            if (insnClass === "branch") return "#C586C0"
            if (insnClass === "mem")    return "#4EC9B0"
            if (insnClass === "alu")    return "#DCDCAA"
            if (insnClass === "sys")    return "#4FC1FF"
            return "#9CDCFE"
        }
        if (insnClass === "branch") return "#AF00DB"
        if (insnClass === "mem")    return "#267F99"
        if (insnClass === "alu")    return "#795E26"
        if (insnClass === "sys")    return "#0070C1"
        return "#0000FF"
    }

    function symbolBadgeColor(typeChar) {
        if (typeChar === "T" || typeChar === "t") return Theme.isDark ? "#DCDCAA" : "#795E26"
        if (typeChar === "W" || typeChar === "w") return Theme.isDark ? "#C586C0" : "#AF00DB"
        if (typeChar === "R" || typeChar === "r") return Theme.isDark ? "#4FC1FF" : "#0070C1"
        if (typeChar === "D" || typeChar === "d") return Theme.isDark ? "#4EC9B0" : "#0F766E"
        if (typeChar === "B" || typeChar === "b") return Theme.isDark ? "#CE9178" : "#B45309"
        return Theme.textSecondary
    }

    function symbolBadgeBg(typeChar) {
        if (typeChar === "T" || typeChar === "t") return Theme.isDark ? "#33301D" : "#FEF7E6"
        if (typeChar === "W" || typeChar === "w") return Theme.isDark ? "#332238" : "#F6EBFA"
        if (typeChar === "R" || typeChar === "r") return Theme.isDark ? "#1A334D" : "#E8F1FC"
        if (typeChar === "D" || typeChar === "d") return Theme.isDark ? "#1A3336" : "#E6F4F7"
        if (typeChar === "B" || typeChar === "b") return Theme.isDark ? "#3D2F10" : "#FEF3C7"
        return Theme.surfaceSubtle
    }

    DisassemblyManager {
        id: disasm
        toolchainManager: win.toolchainManager
        onAnalysisChanged: win.rebuildFilteredSymbols()
        onDisassemblyChanged: {
            win.rebuildFilteredDisasm()
            if (selectedSymbol.length > 0 && win.navHistory.length === 0) {
                win.navHistory = [selectedSymbol]
                win.navIndex = 0
            }
        }
    }

    onSymbolCategoryChanged: rebuildFilteredSymbols()
    onSortByChanged: rebuildFilteredSymbols()
    onSymbolQueryChanged: rebuildFilteredSymbols()
    onDisasmQueryChanged: rebuildFilteredDisasm()

    // 隐藏 TextEdit 辅助复制到系统剪贴板
    TextEdit {
        id: clipHelper
        visible: false
    }

    FileDialog {
        id: openElfDialog
        title: qsTr("选择要分析的 STM32 ELF 固件文件")
        nameFilters: [qsTr("ELF 固件 (*.elf *.axf *.out)"), qsTr("所有文件 (*)")]
        onAccepted: {
            win.navHistory = []
            win.navIndex = -1
            win.noticeText = ""
            disasm.loadElf(selectedFile.toString())
        }
    }

    FileDialog {
        id: exportDialog
        title: win.exportFullMode ? qsTr("导出整包反汇编列表") : qsTr("导出当前反汇编列表")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "lst"
        nameFilters: [qsTr("反汇编列表 (*.lst)"), qsTr("文本文件 (*.txt)")]
        onAccepted: {
            let res = disasm.exportDisassembly(selectedFile.toString(), win.exportFullMode)
            if (res.ok) {
                win.noticeText = qsTr("已导出至：") + res.path
            } else {
                win.noticeText = res.error ? res.error : qsTr("导出失败")
            }
        }
    }

    component ToolBtn: Rectangle {
        id: tBtn
        property string text: ""
        property bool active: false
        property bool primary: false
        property bool disabled: false
        signal clicked()

        Layout.preferredHeight: 26
        Layout.preferredWidth: tBtnTxt.implicitWidth + 18
        radius: 6
        opacity: disabled ? 0.45 : 1.0
        color: {
            if (primary)
                return (!disabled && tBtnMouse.containsMouse) ? Theme.accentHover : Theme.accent
            if (active)
                return Theme.accentSoft
            return (!disabled && tBtnMouse.containsMouse) ? Theme.buttonHoverBg : Theme.buttonBg
        }
        border.width: primary ? 0 : 1
        border.color: active ? Theme.accent : Theme.borderStrong

        Text {
            id: tBtnTxt
            anchors.centerIn: parent
            text: tBtn.text
            font.pixelSize: 11
            font.weight: (tBtn.primary || tBtn.active) ? Font.Medium : Font.Normal
            color: tBtn.primary ? "#FFFFFF" : (tBtn.active ? Theme.accent : Theme.textPrimary)
        }

        MouseArea {
            id: tBtnMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !tBtn.disabled
            cursorShape: tBtn.disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: tBtn.clicked()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // =====================================================================
        // 顶部工具栏
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            color: Theme.titleBarBg

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                // 前进 / 后退导航
                ToolBtn {
                    text: "←"
                    disabled: win.navIndex <= 0
                    onClicked: win.goBack()
                }
                ToolBtn {
                    text: "→"
                    disabled: win.navIndex < 0 || win.navIndex >= win.navHistory.length - 1
                    onClicked: win.goForward()
                }

                // 当前 ELF 与内存摘要徽章
                Rectangle {
                    Layout.preferredHeight: 26
                    Layout.preferredWidth: Math.min(340, elfSummaryRow.implicitWidth + 18)
                    radius: 6
                    color: Theme.surfaceCard
                    border.width: 1
                    border.color: Theme.border

                    RowLayout {
                        id: elfSummaryRow
                        anchors.centerIn: parent
                        spacing: 8

                        Rectangle {
                            Layout.preferredWidth: 7
                            Layout.preferredHeight: 7
                            radius: 4
                            color: disasm.elfPath.length > 0 && disasm.symbolCount > 0 ? Theme.success : Theme.warning
                        }

                        Text {
                            text: disasm.elfFileName.length > 0 ? disasm.elfFileName : qsTr("未加载 ELF")
                            font.family: Theme.monoFont
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            color: Theme.textPrimary
                        }

                        Text {
                            visible: disasm.totalFlashBytes > 0 || disasm.totalRamBytes > 0
                            text: "Flash " + disasm.formatBytes(disasm.totalFlashBytes)
                                  + " · RAM " + disasm.formatBytes(disasm.totalRamBytes)
                            font.pixelSize: 11
                            color: Theme.textSecondary
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                // 反汇编显示选项开关
                ToolBtn {
                    text: qsTr("源码混排 (-S)")
                    active: disasm.interleaveSource
                    onClicked: disasm.interleaveSource = !disasm.interleaveSource
                }
                ToolBtn {
                    text: qsTr("源码行号 (-l)")
                    active: disasm.showLineInfo
                    onClicked: disasm.showLineInfo = !disasm.showLineInfo
                }
                ToolBtn {
                    text: qsTr("符号还原 (-C)")
                    active: disasm.demangle
                    onClicked: disasm.demangle = !disasm.demangle
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 16
                    color: Theme.border
                }

                ToolBtn {
                    text: qsTr("重新加载项目 ELF")
                    onClicked: win.reloadProjectElfRequested()
                }
                ToolBtn {
                    text: qsTr("打开 ELF...")
                    onClicked: openElfDialog.open()
                }
                ToolBtn {
                    text: qsTr("导出整包 .lst")
                    primary: true
                    disabled: disasm.elfPath.length === 0
                    onClicked: {
                        win.exportFullMode = true
                        exportDialog.open()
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

        // =====================================================================
        // 主工作区：左侧符号表/内存段 + 右侧反汇编视图
        // =====================================================================
        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal

            handle: Rectangle {
                implicitWidth: 1
                color: SplitHandle.hovered || SplitHandle.pressed ? Theme.accent : Theme.border
            }

            // -----------------------------------------------------------------
            // 左侧栏：符号表 / 内存段分析
            // -----------------------------------------------------------------
            Rectangle {
                SplitView.preferredWidth: 320
                SplitView.minimumWidth: 240
                SplitView.maximumWidth: 500
                color: Theme.sidebarBg

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // 顶部 Tab 切换栏
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
                        color: Theme.sidebarSectionBg

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 6

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 26
                                radius: 6
                                color: win.leftTab === 0 ? Theme.activeItemBg : (symTabMouse.containsMouse ? Theme.hoverBg : "transparent")

                                Text {
                                    anchors.centerIn: parent
                                    text: qsTr("符号表 (") + disasm.symbolCount + ")"
                                    font.pixelSize: 12
                                    font.weight: win.leftTab === 0 ? Font.DemiBold : Font.Normal
                                    color: win.leftTab === 0 ? Theme.accent : Theme.textSecondary
                                }

                                MouseArea {
                                    id: symTabMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.leftTab = 0
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 26
                                radius: 6
                                color: win.leftTab === 1 ? Theme.activeItemBg : (secTabMouse.containsMouse ? Theme.hoverBg : "transparent")

                                Text {
                                    anchors.centerIn: parent
                                    text: qsTr("内存段 (") + disasm.sections.length + ")"
                                    font.pixelSize: 12
                                    font.weight: win.leftTab === 1 ? Font.DemiBold : Font.Normal
                                    color: win.leftTab === 1 ? Theme.accent : Theme.textSecondary
                                }

                                MouseArea {
                                    id: secTabMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.leftTab = 1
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

                    // 面板 A：符号表
                    ColumnLayout {
                        visible: win.leftTab === 0
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0

                        // 搜索与筛选条
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.margins: 10
                            spacing: 8

                            TextField {
                                id: symSearchField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 30
                                font.pixelSize: 12
                                color: Theme.textPrimary
                                placeholderTextColor: Theme.textMuted
                                placeholderText: qsTr("搜索函数名、变量名或地址...")
                                leftPadding: 10
                                rightPadding: 10
                                selectByMouse: true
                                background: Rectangle {
                                    radius: 6
                                    color: Theme.inputBg
                                    border.width: 1
                                    border.color: symSearchField.activeFocus ? Theme.accent : Theme.borderStrong
                                }
                                onTextChanged: win.symbolQuery = text
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 4

                                Repeater {
                                    model: [
                                        { key: "all",  label: qsTr("全部") },
                                        { key: "code", label: qsTr("函数") },
                                        { key: "data", label: qsTr("数据") }
                                    ]

                                    delegate: Rectangle {
                                        id: catPill
                                        required property var modelData
                                        readonly property bool active: win.symbolCategory === modelData.key

                                        Layout.preferredWidth: catTxt.implicitWidth + 14
                                        Layout.preferredHeight: 22
                                        radius: 5
                                        color: active ? Theme.accentSoft : (catMouse.containsMouse ? Theme.hoverBg : "transparent")
                                        border.width: active ? 1 : 0
                                        border.color: Theme.accent

                                        Text {
                                            id: catTxt
                                            anchors.centerIn: parent
                                            text: catPill.modelData.label
                                            font.pixelSize: 11
                                            font.weight: catPill.active ? Font.Medium : Font.Normal
                                            color: catPill.active ? Theme.accent : Theme.textSecondary
                                        }

                                        MouseArea {
                                            id: catMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: win.symbolCategory = catPill.modelData.key
                                        }
                                    }
                                }

                                Item { Layout.fillWidth: true }

                                // 排序切换
                                Rectangle {
                                    Layout.preferredWidth: sortTxt.implicitWidth + 12
                                    Layout.preferredHeight: 22
                                    radius: 5
                                    color: sortMouse.containsMouse ? Theme.hoverBg : Theme.surfaceSubtle

                                    Text {
                                        id: sortTxt
                                        anchors.centerIn: parent
                                        text: win.sortBy === "size"
                                              ? qsTr("排序: 体积 ↓")
                                              : (win.sortBy === "address" ? qsTr("排序: 地址 ↑") : qsTr("排序: 名称"))
                                        font.pixelSize: 10
                                        color: Theme.textSecondary
                                    }

                                    MouseArea {
                                        id: sortMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (win.sortBy === "size") win.sortBy = "address"
                                            else if (win.sortBy === "address") win.sortBy = "name"
                                            else win.sortBy = "size"
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 1
                            color: Theme.borderSubtle
                        }

                        // 符号列表
                        ListView {
                            id: symbolListView
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: win.filteredSymbols

                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                id: symRow
                                required property var modelData
                                readonly property bool isSelected: disasm.selectedSymbol === modelData.name

                                width: symbolListView.width
                                height: 46
                                color: isSelected
                                       ? Theme.activeItemBg
                                       : (symRowMouse.containsMouse ? Theme.hoverBg : "transparent")

                                // 底部相对体积进度条（快速定位体积最大的函数）
                                Rectangle {
                                    visible: symRow.modelData.size > 0
                                    anchors.left: parent.left
                                    anchors.bottom: parent.bottom
                                    height: 2
                                    width: Math.max(2, parent.width * Math.min(1.0, symRow.modelData.size / win.maxSymbolSize))
                                    color: symRow.isSelected ? Theme.accent : Theme.accentBorder
                                    opacity: symRow.isSelected ? 0.9 : 0.45
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 8

                                    // 符号类型角标
                                    Rectangle {
                                        Layout.preferredWidth: 20
                                        Layout.preferredHeight: 20
                                        radius: 4
                                        color: win.symbolBadgeBg(symRow.modelData.typeChar)

                                        Text {
                                            anchors.centerIn: parent
                                            text: symRow.modelData.typeChar
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            font.weight: Font.Bold
                                            color: win.symbolBadgeColor(symRow.modelData.typeChar)
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Text {
                                            Layout.fillWidth: true
                                            text: symRow.modelData.name
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            font.weight: symRow.isSelected ? Font.DemiBold : Font.Normal
                                            color: symRow.isSelected ? Theme.accent : Theme.textPrimary
                                            elide: Text.ElideRight
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 8

                                            Text {
                                                text: symRow.modelData.address
                                                font.family: Theme.monoFont
                                                font.pixelSize: 10
                                                color: Theme.textMuted
                                            }

                                            Text {
                                                text: symRow.modelData.kind
                                                font.pixelSize: 10
                                                color: Theme.textMuted
                                            }

                                            Item { Layout.fillWidth: true }

                                            Text {
                                                text: symRow.modelData.sizeText
                                                font.family: Theme.monoFont
                                                font.pixelSize: 10
                                                font.weight: Font.Medium
                                                color: Theme.textSecondary
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    id: symRowMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: win.selectSymbol(symRow.modelData.name, true)
                                }
                            }
                        }
                    }

                    // 面板 B：内存段分布
                    ColumnLayout {
                        visible: win.leftTab === 1
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 0

                        // Flash / RAM 总览卡片
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.margins: 10
                            Layout.preferredHeight: 62
                            radius: 8
                            color: Theme.surfaceCard
                            border.width: 1
                            border.color: Theme.border

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        text: qsTr("FLASH 占用")
                                        font.pixelSize: 10
                                        color: Theme.textMuted
                                    }
                                    Text {
                                        text: disasm.formatBytes(disasm.totalFlashBytes)
                                        font.family: Theme.monoFont
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        color: Theme.accent
                                    }
                                }

                                Rectangle {
                                    Layout.preferredWidth: 1
                                    Layout.fillHeight: true
                                    color: Theme.borderSubtle
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Text {
                                        text: qsTr("RAM 占用")
                                        font.pixelSize: 10
                                        color: Theme.textMuted
                                    }
                                    Text {
                                        text: disasm.formatBytes(disasm.totalRamBytes)
                                        font.family: Theme.monoFont
                                        font.pixelSize: 13
                                        font.weight: Font.DemiBold
                                        color: Theme.success
                                    }
                                }
                            }
                        }

                        ListView {
                            id: sectionListView
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: disasm.sections

                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                id: secRow
                                required property var modelData
                                readonly property bool isSelected: disasm.selectedSymbol === modelData.name

                                width: sectionListView.width
                                height: 54
                                color: isSelected
                                       ? Theme.activeItemBg
                                       : (secMouse.containsMouse && modelData.isCode ? Theme.hoverBg : "transparent")

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 12
                                    anchors.topMargin: 7
                                    anchors.bottomMargin: 7
                                    spacing: 3

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Text {
                                            text: secRow.modelData.name
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                            color: secRow.isSelected ? Theme.accent : Theme.textPrimary
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }

                                        Rectangle {
                                            Layout.preferredWidth: regTxt.implicitWidth + 10
                                            Layout.preferredHeight: 16
                                            radius: 4
                                            color: secRow.modelData.region === "FLASH"
                                                   ? Theme.accentSoft
                                                   : (secRow.modelData.region === "RAM" || secRow.modelData.region === "FLASH+RAM"
                                                      ? Theme.successSoft
                                                      : Theme.surfaceSubtle)

                                            Text {
                                                id: regTxt
                                                anchors.centerIn: parent
                                                text: secRow.modelData.region
                                                font.pixelSize: 9
                                                font.weight: Font.DemiBold
                                                color: secRow.modelData.region === "FLASH"
                                                       ? Theme.accent
                                                       : (secRow.modelData.region === "RAM" || secRow.modelData.region === "FLASH+RAM"
                                                          ? Theme.success
                                                          : Theme.textMuted)
                                            }
                                        }

                                        Text {
                                            text: secRow.modelData.sizeText
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            color: Theme.textSecondary
                                        }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: "VMA " + secRow.modelData.vma + "  ·  LMA " + secRow.modelData.lma
                                        font.family: Theme.monoFont
                                        font.pixelSize: 10
                                        color: Theme.textMuted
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

                                MouseArea {
                                    id: secMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: secRow.modelData.isCode ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: {
                                        if (secRow.modelData.isCode)
                                            disasm.disassembleSection(secRow.modelData.name)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // -----------------------------------------------------------------
            // 右侧主区域：结构化 ARM Thumb 反汇编与源码对照视图
            // -----------------------------------------------------------------
            Rectangle {
                SplitView.fillWidth: true
                color: Theme.editorBg

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // 当前函数信息 + 指令过滤栏
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        color: Theme.panelHeaderBg

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 12
                            spacing: 10

                            Text {
                                text: disasm.selectedSymbol.length > 0 ? disasm.selectedSymbol : qsTr("未选择函数")
                                font.family: Theme.monoFont
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: Theme.textPrimary
                                elide: Text.ElideRight
                            }

                            Rectangle {
                                visible: disasm.selectedSymbolAddress.length > 0
                                Layout.preferredWidth: addrPillTxt.implicitWidth + 12
                                Layout.preferredHeight: 20
                                radius: 4
                                color: Theme.accentSoft

                                Text {
                                    id: addrPillTxt
                                    anchors.centerIn: parent
                                    text: disasm.selectedSymbolAddress
                                          + (disasm.selectedSymbolSize > 0 ? ("  ·  " + disasm.formatBytes(disasm.selectedSymbolSize)) : "")
                                    font.family: Theme.monoFont
                                    font.pixelSize: 11
                                    color: Theme.accent
                                }
                            }

                            Text {
                                visible: disasm.instructionCount > 0
                                text: disasm.instructionCount + qsTr(" 条指令")
                                font.pixelSize: 11
                                color: Theme.textMuted
                            }

                            Item { Layout.fillWidth: true }

                            TextField {
                                id: disasmFilterField
                                Layout.preferredWidth: 210
                                Layout.preferredHeight: 26
                                font.pixelSize: 11
                                color: Theme.textPrimary
                                placeholderTextColor: Theme.textMuted
                                placeholderText: qsTr("过滤指令 / 寄存器 / 地址...")
                                leftPadding: 8
                                rightPadding: 8
                                selectByMouse: true
                                background: Rectangle {
                                    radius: 5
                                    color: Theme.inputBg
                                    border.width: 1
                                    border.color: disasmFilterField.activeFocus ? Theme.accent : Theme.borderStrong
                                }
                                onTextChanged: win.disasmQuery = text
                            }

                            ToolBtn {
                                text: qsTr("复制")
                                disabled: disasm.rawDisassemblyText.length === 0
                                onClicked: {
                                    clipHelper.text = disasm.rawDisassemblyText
                                    clipHelper.selectAll()
                                    clipHelper.copy()
                                    win.noticeText = qsTr("已复制当前反汇编内容到剪贴板。")
                                }
                            }

                            ToolBtn {
                                text: qsTr("导出当前")
                                disabled: disasm.rawDisassemblyText.length === 0
                                onClicked: {
                                    win.exportFullMode = false
                                    exportDialog.open()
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

                    // 列标题行
                    Rectangle {
                        visible: win.filteredDisasm.length > 0
                        Layout.fillWidth: true
                        Layout.preferredHeight: 26
                        color: Theme.gutterBg

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 14
                            anchors.rightMargin: 14
                            spacing: 12

                            Text {
                                Layout.preferredWidth: 94
                                text: qsTr("地址")
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                color: Theme.textMuted
                            }
                            Text {
                                Layout.preferredWidth: 96
                                text: qsTr("机器码 (Hex)")
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                color: Theme.textMuted
                            }
                            Text {
                                Layout.preferredWidth: 78
                                text: qsTr("指令")
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                color: Theme.textMuted
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("操作数 / 跳转目标（点击蓝色目标可直接追踪函数）")
                                font.pixelSize: 11
                                font.weight: Font.Medium
                                color: Theme.textMuted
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

                    // 内容列表 / 空态提示
                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        // 错误或空态提示
                        Column {
                            visible: win.filteredDisasm.length === 0
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 64, 460)
                            spacing: 10

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: disasm.busy
                                      ? qsTr("正在分析固件...")
                                      : (disasm.errorText.length > 0 ? qsTr("无法加载反汇编") : qsTr("暂无反汇编内容"))
                                font.pixelSize: 15
                                font.weight: Font.DemiBold
                                color: Theme.textPrimary
                            }

                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                                text: disasm.errorText.length > 0
                                      ? disasm.errorText
                                      : qsTr("请先编译当前 STM32 项目生成 .elf 固件，或点击上方“打开 ELF...”加载任意固件文件。")
                                font.pixelSize: 12
                                color: Theme.textSecondary
                                lineHeight: 1.45
                            }
                        }

                        ListView {
                            id: disasmListView
                            visible: win.filteredDisasm.length > 0
                            anchors.fill: parent
                            clip: true
                            model: win.filteredDisasm

                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Item {
                                id: dRow
                                required property int index
                                required property var modelData
                                readonly property string rowKind: modelData.kind

                                width: disasmListView.width
                                height: rowKind === "func" ? 30 : (rowKind === "file" ? 26 : 22)

                                // 1) 函数头横幅
                                Rectangle {
                                    visible: dRow.rowKind === "func"
                                    anchors.fill: parent
                                    color: Theme.sidebarSectionBg

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 14
                                        spacing: 10

                                        Text {
                                            text: dRow.modelData.address ? dRow.modelData.address : ""
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                            color: Theme.accent
                                        }

                                        Text {
                                            text: "<" + (dRow.modelData.name ? dRow.modelData.name : "") + ">:"
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                            color: Theme.textPrimary
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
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

                                // 2) 源码位置条（点击直接跳回主编辑器对应 C 源码行）
                                Rectangle {
                                    visible: dRow.rowKind === "file"
                                    anchors.fill: parent
                                    color: fileLocMouse.containsMouse ? Theme.hoverBg : Theme.surfaceSubtle

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        width: 3
                                        color: Theme.accent
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 14
                                        spacing: 8

                                        Text {
                                            text: "↗ " + (dRow.modelData.text ? dRow.modelData.text : "")
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            color: Theme.accent
                                        }

                                        Text {
                                            text: qsTr("点击跳转到源码")
                                            visible: fileLocMouse.containsMouse
                                            font.pixelSize: 10
                                            color: Theme.textMuted
                                        }

                                        Item { Layout.fillWidth: true }
                                    }

                                    MouseArea {
                                        id: fileLocMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            if (dRow.modelData.filePath && dRow.modelData.lineNumber > 0) {
                                                win.navigateToSource(dRow.modelData.filePath, dRow.modelData.lineNumber)
                                            }
                                        }
                                    }
                                }

                                // 3) 混排 C 源码行
                                Rectangle {
                                    visible: dRow.rowKind === "source"
                                    anchors.fill: parent
                                    color: Theme.isDark ? "#20252C" : "#F6F8FA"

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        width: 3
                                        color: Theme.borderStrong
                                    }

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 14
                                        anchors.right: parent.right
                                        anchors.rightMargin: 14
                                        text: dRow.modelData.text ? dRow.modelData.text : ""
                                        font.family: Theme.monoFont
                                        font.pixelSize: 12
                                        color: Theme.isDark ? "#8B949E" : "#57606A"
                                        elide: Text.ElideRight
                                    }
                                }

                                // 4) 提示 / 截断元信息行
                                Rectangle {
                                    visible: dRow.rowKind === "meta"
                                    anchors.fill: parent
                                    color: Theme.warningSoft

                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.left: parent.left
                                        anchors.leftMargin: 14
                                        text: dRow.modelData.text ? dRow.modelData.text : ""
                                        font.pixelSize: 11
                                        color: Theme.warning
                                    }
                                }

                                // 5) ARM / Thumb 汇编指令行
                                Rectangle {
                                    visible: dRow.rowKind === "insn"
                                    anchors.fill: parent
                                    color: insnHover.containsMouse
                                           ? Theme.currentLineBg
                                           : (dRow.index % 2 === 1 ? (Theme.isDark ? "#1B1B1B" : "#FCFCFD") : "transparent")

                                    MouseArea {
                                        id: insnHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.NoButton
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 14
                                        anchors.rightMargin: 14
                                        spacing: 12

                                        Text {
                                            Layout.preferredWidth: 94
                                            text: dRow.modelData.address ? dRow.modelData.address : ""
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            color: Theme.textMuted
                                        }

                                        Text {
                                            Layout.preferredWidth: 96
                                            text: dRow.modelData.bytes ? dRow.modelData.bytes : ""
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            color: Theme.textMuted
                                        }

                                        Text {
                                            Layout.preferredWidth: 78
                                            text: dRow.modelData.mnemonic ? dRow.modelData.mnemonic : ""
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            color: win.mnemonicColor(dRow.modelData.insnClass ? dRow.modelData.insnClass : "other")
                                        }

                                        Text {
                                            text: dRow.modelData.operands ? dRow.modelData.operands : ""
                                            font.family: Theme.monoFont
                                            font.pixelSize: 12
                                            color: Theme.textPrimary
                                            elide: Text.ElideRight
                                        }

                                        // 可点击的跳转目标函数按钮（例如 bl 80001a4 <HAL_Init>）
                                        Rectangle {
                                            visible: dRow.modelData.branchTarget && dRow.modelData.branchTarget.length > 0
                                            Layout.preferredWidth: targetBtnTxt.implicitWidth + 12
                                            Layout.preferredHeight: 18
                                            radius: 4
                                            color: targetMouse.containsMouse ? Theme.accent : Theme.accentSoft

                                            Text {
                                                id: targetBtnTxt
                                                anchors.centerIn: parent
                                                text: "→ " + (dRow.modelData.branchTarget ? dRow.modelData.branchTarget : "")
                                                font.family: Theme.monoFont
                                                font.pixelSize: 10
                                                font.weight: Font.Medium
                                                color: targetMouse.containsMouse ? "#FFFFFF" : Theme.accent
                                            }

                                            MouseArea {
                                                id: targetMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: win.selectSymbol(dRow.modelData.branchTarget, true)
                                            }
                                        }

                                        Text {
                                            visible: dRow.modelData.comment && dRow.modelData.comment.length > 0
                                            text: dRow.modelData.comment ? dRow.modelData.comment : ""
                                            font.family: Theme.monoFont
                                            font.pixelSize: 11
                                            font.italic: true
                                            color: Theme.isDark ? "#6A9955" : "#008000"
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }

                                        Item {
                                            visible: !(dRow.modelData.comment && dRow.modelData.comment.length > 0)
                                            Layout.fillWidth: true
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // =====================================================================
        // 底部状态栏
        // =====================================================================
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 24
            color: Theme.statusBarBg

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.border
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 12

                Text {
                    text: win.noticeText.length > 0 ? win.noticeText : disasm.statusText
                    font.pixelSize: 11
                    color: win.noticeText.length > 0 ? Theme.accent : Theme.textSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }

                Text {
                    visible: disasm.elfPath.length > 0
                    text: disasm.elfPath
                    font.family: Theme.monoFont
                    font.pixelSize: 10
                    color: Theme.textMuted
                    elide: Text.ElideMiddle
                    Layout.maximumWidth: 420
                }
            }
        }
    }
}
