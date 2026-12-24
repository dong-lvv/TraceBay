pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

Item {
    id: root
    required property var projectManager
    property string monoFont: Theme.monoFont

    signal openFileRequested(string name, string path, string relativePath)
    signal openLocationRequested(string filePath, int line)

    property string searchMode: "all" // "all" | "files" | "content"
    property bool caseSensitive: false
    property bool wholeWord: false
    property bool useRegex: false
    property var fileMatches: []
    property var contentMatches: []
    property int matchedFileCount: 0
    property bool truncated: false
    property string searchError: ""
    property bool hasSearched: false

    function focusSearchInput() {
        searchField.forceActiveFocus()
        searchField.selectAll()
    }

    function runSearchNow() {
        searchDebounce.stop()
        if (!projectManager || !projectManager.hasProject) {
            fileMatches = []
            contentMatches = []
            matchedFileCount = 0
            truncated = false
            searchError = ""
            hasSearched = false
            return
        }
        let q = searchField.text
        if (q.trim().length === 0 && searchMode !== "files") {
            fileMatches = []
            contentMatches = []
            matchedFileCount = 0
            truncated = false
            searchError = ""
            hasSearched = false
            return
        }
        let res = projectManager.searchProject(q, searchMode, caseSensitive, wholeWord, useRegex)
        fileMatches = res.fileMatches ? res.fileMatches : []
        contentMatches = res.contentMatches ? res.contentMatches : []
        matchedFileCount = res.matchedFileCount ? res.matchedFileCount : 0
        truncated = Boolean(res.truncated)
        searchError = res.error ? res.error : ""
        hasSearched = true
    }

    Timer {
        id: searchDebounce
        interval: 150
        repeat: false
        onTriggered: root.runSearchNow()
    }

    Connections {
        target: root.projectManager
        function onRootPathChanged() {
            root.runSearchNow()
        }
    }

    onSearchModeChanged: runSearchNow()
    onCaseSensitiveChanged: runSearchNow()
    onWholeWordChanged: runSearchNow()
    onUseRegexChanged: runSearchNow()

    component OptionChip: Rectangle {
        id: chip
        property string label: ""
        property string tipText: ""
        property bool active: false
        signal clicked()

        Layout.preferredWidth: chipTxt.implicitWidth + 10
        Layout.preferredHeight: 22
        radius: 4
        color: active ? Theme.accentSoft : (chipMouse.containsMouse ? Theme.hoverBg : "transparent")
        border.width: active ? 1 : 0
        border.color: Theme.accent

        Text {
            id: chipTxt
            anchors.centerIn: parent
            text: chip.label
            font.family: root.monoFont
            font.pixelSize: 11
            font.weight: chip.active ? Font.Bold : Font.Normal
            color: chip.active ? Theme.accent : Theme.textSecondary
        }

        ToolTip.visible: chipMouse.containsMouse && tipText.length > 0
        ToolTip.delay: 350
        ToolTip.text: tipText

        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: chip.clicked()
        }
    }

    // 未打开项目提示
    Item {
        visible: !root.projectManager.hasProject
        anchors.fill: parent

        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 28, 220)
            spacing: 8

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("尚未打开项目")
                font.pixelSize: 13
                font.weight: Font.Medium
                color: Theme.textPrimary
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("打开或新建 STM32 项目后，可在此快速搜索项目文件与代码内容。")
                font.pixelSize: 12
                color: Theme.textMuted
                lineHeight: 1.4
            }
        }
    }

    // 主搜索界面
    ColumnLayout {
        visible: root.projectManager.hasProject
        anchors.fill: parent
        spacing: 0

        // 搜索输入 + 选项区
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: 10
            spacing: 8

            // 输入框
            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                TextField {
                    id: searchField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    font.pixelSize: 12
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: root.searchMode === "files"
                                     ? qsTr("搜索文件名或路径...")
                                     : qsTr("搜索文件名或代码内容...")
                    leftPadding: 8
                    rightPadding: 26
                    selectByMouse: true
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: searchField.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                    onTextChanged: searchDebounce.restart()
                    onAccepted: root.runSearchNow()

                    // 清空按钮
                    Rectangle {
                        visible: searchField.text.length > 0
                        anchors.right: parent.right
                        anchors.rightMargin: 5
                        anchors.verticalCenter: parent.verticalCenter
                        width: 18
                        height: 18
                        radius: 4
                        color: clearSearchMouse.containsMouse ? Theme.hoverBg : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "✕"
                            font.pixelSize: 10
                            color: Theme.textMuted
                        }

                        MouseArea {
                            id: clearSearchMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                searchField.text = ""
                                root.runSearchNow()
                                searchField.forceActiveFocus()
                            }
                        }
                    }
                }
            }

            // 模式筛选 + 匹配选项行
            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                Repeater {
                    model: [
                        { key: "all",     label: qsTr("全部") },
                        { key: "files",   label: qsTr("文件") },
                        { key: "content", label: qsTr("内容") }
                    ]

                    delegate: Rectangle {
                        id: modeTab
                        required property var modelData
                        readonly property bool active: root.searchMode === modelData.key

                        Layout.preferredWidth: modeTxt.implicitWidth + 12
                        Layout.preferredHeight: 22
                        radius: 4
                        color: active ? Theme.activeItemBg : (modeMouse.containsMouse ? Theme.hoverBg : "transparent")

                        Text {
                            id: modeTxt
                            anchors.centerIn: parent
                            text: modeTab.modelData.label
                            font.pixelSize: 11
                            font.weight: modeTab.active ? Font.DemiBold : Font.Normal
                            color: modeTab.active ? Theme.accent : Theme.textSecondary
                        }

                        MouseArea {
                            id: modeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.searchMode = modeTab.modelData.key
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                OptionChip {
                    label: "Aa"
                    tipText: qsTr("区分大小写")
                    active: root.caseSensitive
                    onClicked: root.caseSensitive = !root.caseSensitive
                }

                OptionChip {
                    label: "ab"
                    tipText: qsTr("全词匹配")
                    active: root.wholeWord
                    onClicked: root.wholeWord = !root.wholeWord
                }

                OptionChip {
                    label: ".*"
                    tipText: qsTr("使用正则表达式")
                    active: root.useRegex
                    onClicked: root.useRegex = !root.useRegex
                }
            }

            // 结果统计或错误提示
            Text {
                visible: root.searchError.length > 0 || root.hasSearched
                Layout.fillWidth: true
                font.pixelSize: 11
                color: root.searchError.length > 0 ? Theme.danger : Theme.textMuted
                elide: Text.ElideRight
                text: {
                    if (root.searchError.length > 0)
                        return root.searchError
                    let parts = []
                    if (root.searchMode !== "content")
                        parts.push(root.fileMatches.length + qsTr(" 个文件"))
                    if (root.searchMode !== "files")
                        parts.push(root.contentMatches.length + qsTr(" 处内容"))
                    return parts.join(" · ") + (root.truncated ? qsTr(" (已截断)") : "")
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderSubtle
        }

        // 结果滚动列表
        Flickable {
            id: resultFlick
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: resultCol.implicitHeight + 16
            boundsBehavior: Flickable.StopAtBounds

            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
            }

            ColumnLayout {
                id: resultCol
                width: resultFlick.width
                spacing: 2

                // 初始空提示
                Item {
                    visible: !root.hasSearched && root.fileMatches.length === 0 && root.contentMatches.length === 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 90

                    Text {
                        anchors.centerIn: parent
                        width: parent.width - 24
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: qsTr("输入关键词实时检索文件名与代码内容（支持 ⇧⌘F 快捷呼出）")
                        font.pixelSize: 11
                        color: Theme.textMuted
                        lineHeight: 1.4
                    }
                }

                // 无匹配提示
                Item {
                    visible: root.hasSearched
                             && root.searchError.length === 0
                             && root.fileMatches.length === 0
                             && root.contentMatches.length === 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 80

                    Text {
                        anchors.centerIn: parent
                        text: qsTr("未找到匹配的文件或代码内容")
                        font.pixelSize: 12
                        color: Theme.textMuted
                    }
                }

                // 1) 匹配文件区块
                Rectangle {
                    visible: root.fileMatches.length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: 26
                    color: Theme.sidebarSectionBg

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        text: qsTr("匹配文件 (") + root.fileMatches.length + ")"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        color: Theme.textSecondary
                    }
                }

                Repeater {
                    model: root.fileMatches

                    delegate: Rectangle {
                        id: fileRow
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 38
                        color: fileRowMouse.containsMouse ? Theme.hoverBg : "transparent"

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            anchors.topMargin: 4
                            anchors.bottomMargin: 4
                            spacing: 1

                            Text {
                                Layout.fillWidth: true
                                text: fileRow.modelData.name
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: fileRowMouse.containsMouse ? Theme.accent : Theme.textPrimary
                                elide: Text.ElideRight
                            }

                            Text {
                                Layout.fillWidth: true
                                text: fileRow.modelData.relativePath
                                font.pixelSize: 10
                                color: Theme.textMuted
                                elide: Text.ElideMiddle
                            }
                        }

                        MouseArea {
                            id: fileRowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.openFileRequested(
                                           fileRow.modelData.name,
                                           fileRow.modelData.path,
                                           fileRow.modelData.relativePath
                                       )
                        }
                    }
                }

                // 2) 匹配内容区块
                Rectangle {
                    visible: root.contentMatches.length > 0
                    Layout.fillWidth: true
                    Layout.topMargin: root.fileMatches.length > 0 ? 4 : 0
                    Layout.preferredHeight: 26
                    color: Theme.sidebarSectionBg

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        text: qsTr("内容匹配 (") + root.contentMatches.length + qsTr(" 处 · ") + root.matchedFileCount + qsTr(" 个文件)")
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        color: Theme.textSecondary
                    }
                }

                Repeater {
                    model: root.contentMatches

                    delegate: Rectangle {
                        id: contentRow
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 42
                        color: contentRowMouse.containsMouse ? Theme.hoverBg : "transparent"

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            anchors.topMargin: 4
                            anchors.bottomMargin: 4
                            spacing: 2

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                Text {
                                    text: contentRow.modelData.name
                                    font.pixelSize: 11
                                    font.weight: Font.Medium
                                    color: contentRowMouse.containsMouse ? Theme.accent : Theme.textPrimary
                                    elide: Text.ElideRight
                                }

                                Rectangle {
                                    Layout.preferredWidth: lineBadgeTxt.implicitWidth + 8
                                    Layout.preferredHeight: 16
                                    radius: 3
                                    color: Theme.accentSoft

                                    Text {
                                        id: lineBadgeTxt
                                        anchors.centerIn: parent
                                        text: ":" + contentRow.modelData.line
                                        font.family: root.monoFont
                                        font.pixelSize: 10
                                        color: Theme.accent
                                    }
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: contentRow.modelData.parentDir
                                    font.pixelSize: 10
                                    color: Theme.textMuted
                                    elide: Text.ElideMiddle
                                    horizontalAlignment: Text.AlignRight
                                }
                            }

                            Text {
                                Layout.fillWidth: true
                                text: contentRow.modelData.preview
                                font.family: root.monoFont
                                font.pixelSize: 11
                                color: Theme.textSecondary
                                elide: Text.ElideRight
                            }
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: Theme.borderSubtle
                            opacity: 0.5
                        }

                        MouseArea {
                            id: contentRowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.openLocationRequested(contentRow.modelData.path, contentRow.modelData.line)
                        }
                    }
                }
            }
        }
    }
}
