pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import Qt.labs.platform as Platform

ApplicationWindow {
    id: window
    width: 1280
    height: 800
    minimumWidth: 860
    minimumHeight: 540
    visible: true
    title: projectManager.hasProject ? projectManager.projectName + " — TraceBay" : qsTr("TraceBay")
    color: Theme.windowBg

    Component.onCompleted: Theme.syncNativeAppearance()

    onActiveChanged: {
        if (active && projectManager.hasProject)
            projectManager.checkExternalChanges()
    }


    // =========================================================================
    // C++ 项目目录与文件读写后端（默认未打开任何目录）
    // =========================================================================
    ProjectManager {
        id: projectManager
        onExternalTreeChanged: {
            codeEditor.invalidateProjectCaches()
            diagnosticsManager.invalidateCompileFlagsCache()
        }
        onExternalFileChanged: function(filePath, exists) {
            window.handleExternalFileChange(filePath, exists)
        }
    }

    TemplateManager {
        id: templateManager
        templatesRootDir: AppSettings.templatesDir
    }

    ToolchainManager {
        id: toolchainManager
        onLogMessage: function(message) {
            buildManager.appendBuildLog(message)
        }
    }

    BuildManager {
        id: buildManager
        toolchainManager: toolchainManager
        onProjectFilesChanged: projectManager.refresh()
        onCurrentActionChanged: {
            if (currentAction === "flash") {
                window.setBottomPanelVisible(true)
                window.activeBottomTabIndex = 1
            }
        }
        onBuildFinished: function(success) {
            diagnosticsManager.invalidateCompileFlagsCache()
            window.triggerLiveDiagnosticsForActiveTab(true)
            if (window.debugAfterBuild) {
                window.debugAfterBuild = false
                if (success) {
                    window.setBottomPanelVisible(true)
                    window.activeBottomTabIndex = 2
                    debugManager.startDebug(projectManager.rootPath, buildManager.elfRelativePath, buildManager.targetCfg)
                }
            }
        }
    }

    DiagnosticsManager {
        id: diagnosticsManager
        toolchainManager: toolchainManager
    }

    Connections {
        target: AppSettings
        function onSettingsChanged() {
            if (!AppSettings.liveDiagnostics)
                diagnosticsManager.clear()
            else
                window.triggerLiveDiagnosticsForActiveTab(true)
        }
    }

    DebugManager {
        id: debugManager
        toolchainManager: toolchainManager
        onBreakpointsChanged: window.bpRevision += 1
        onNavigateToLocation: function(filePath, line) {
            window.navigateToFileLine(filePath, line)
        }
    }

    ToolchainDialog {
        id: toolchainDialog
        manager: toolchainManager
    }

    SerialAssistantWindow {
        id: serialAssistantWindow
    }

    DisassemblyAnalyzerWindow {
        id: disassemblyWindow
        toolchainManager: toolchainManager
        onNavigateToSource: function(filePath, line) {
            window.navigateToFileLine(filePath, line)
            window.raise()
            window.requestActivate()
        }
        onReloadProjectElfRequested: window.openDisassemblyForProject("")
    }

    SettingsDialog {
        id: settingsDialog
        toolchainManager: toolchainManager
        onOpenToolchainDetail: function(toolId) {
            toolchainDialog.openForTool(toolId)
        }
    }

    NewProjectDialog {
        id: newProjectDialog
        templateManager: templateManager
        onProjectCreated: function(projectPath, entryFilePath, templateName) {
            window.openProjectFolder(projectPath)
            window.appendBuildLog("[Template] 已基于模板“" + templateName + "”创建项目: " + projectPath)
            if (entryFilePath && entryFilePath.length > 0) {
                window.navigateToFileLine(entryFilePath, 1)
            }
        }
    }

    SaveTemplateDialog {
        id: saveTemplateDialog
        templateManager: templateManager
        onTemplateSaved: function(templateName, templatePath) {
            window.appendBuildLog("[Template] 已将当前项目保存为模板“" + templateName + "”: " + templatePath)
        }
    }

    CreateDriverDialog {
        id: createDriverDialog
        projectManager: projectManager
        onBeforeCMakeUpdate: function(cmakePath) {
            window.saveTabByPathIfModified(cmakePath)
        }
        onDriverCreated: function(res) {
            codeEditor.invalidateProjectCaches()
            if (res.cmakeUpdated && res.cmakePath) {
                window.reloadOpenTabFromDisk(res.cmakePath)
                diagnosticsManager.invalidateCompileFlagsCache()
            }
            let createdMsg = "[Driver] 已创建驱动：" + res.sourceRelativePath
            if (res.headerCreated && res.headerRelativePath)
                createdMsg += "、" + res.headerRelativePath
            if (res.cmakeUpdated)
                createdMsg += "（已自动写入 CMakeLists.txt）"
            else if (res.cmakeWarning && res.cmakeWarning.length > 0)
                createdMsg += "（" + res.cmakeWarning + "）"
            window.appendBuildLog(createdMsg)

            if (res.headerCreated && res.headerPath && res.headerPath.length > 0) {
                window.openFileTab(res.headerName, res.headerPath, res.headerRelativePath)
            }
            if (res.sourcePath && res.sourcePath.length > 0) {
                window.openFileTab(res.sourceName, res.sourcePath, res.sourceRelativePath)
            }
        }
    }

    // =========================================================================
    // 界面状态
    // =========================================================================
    property bool sidebarVisible: true
    property bool bottomPanelVisible: true
    readonly property bool isSidebarShown: projectManager.hasProject && sidebarVisible
    readonly property bool isBottomShown: projectManager.hasProject && bottomPanelVisible
    property real sidebarWidth: 260
    property real savedSidebarWidth: 260
    property bool sidebarCollapsePreview: false
    property real bottomPanelHeight: 200
    property real savedBottomHeight: 200
    property bool bottomCollapsePreview: false
    property int activeActivityIndex: 0      // 0: 项目, 1: 全局搜索, 2: 调试
    property int activeTabIndex: -1
    property int activeBottomTabIndex: 0     // 0: 构建输出, 1: OpenOCD, 2: 调试日志, 3: 问题, 4: 终端
    property string selectedTreePath: ""
    property bool syncingEditor: false
    property bool debugAfterBuild: false
    property int bpRevision: 0

    // 项目树右键菜单上下文状态
    property bool ctxOnRoot: true
    property string ctxPath: ""
    property string ctxRelPath: ""
    property string ctxName: ""
    property bool ctxIsDir: true

    readonly property var activityTitles: [
        qsTr("项目资源管理器"),
        qsTr("全局搜索"),
        qsTr("OpenOCD 调试")
    ]

    readonly property var activityTips: [
        qsTr("项目资源管理器"),
        qsTr("全局搜索 (⇧⌘F)"),
        qsTr("OpenOCD 调试")
    ]

    Shortcut {
        sequences: ["Ctrl+Shift+F"]
        onActivated: {
            if (!projectManager.hasProject)
                return
            window.activeActivityIndex = 1
            window.setSidebarVisible(true)
            globalSearchSidebar.focusSearchInput()
        }
    }

    Shortcut {
        sequences: ["Meta+`"]
        onActivated: {
            if (!projectManager.hasProject)
                return
            if (window.isBottomShown && window.activeBottomTabIndex === 4 && terminalWidget.activeFocus) {
                window.setBottomPanelVisible(false)
            } else {
                window.openIntegratedTerminal()
            }
        }
    }

    function setSidebarVisible(show) {
        sidebarCollapsePreview = false
        if (show) {
            sidebarWidth = Math.max(200, Math.min(480, savedSidebarWidth))
            sidebarVisible = true
        } else {
            if (sidebarWidth >= 140)
                savedSidebarWidth = sidebarWidth
            sidebarVisible = false
        }
    }

    function setBottomPanelVisible(show) {
        bottomCollapsePreview = false
        if (show) {
            bottomPanelHeight = Math.max(160, Math.min(460, savedBottomHeight))
            bottomPanelVisible = true
        } else {
            if (bottomPanelHeight >= 100)
                savedBottomHeight = bottomPanelHeight
            bottomPanelVisible = false
        }
    }

    readonly property bool hasActiveTab: activeTabIndex >= 0 && activeTabIndex < openTabsModel.count

    function hasValidActiveTab() {
        return activeTabIndex >= 0 && activeTabIndex < openTabsModel.count
    }

    // 当前活动标签页的响应式快照（避免 ListModel.get() 绑定在标签增删切换时不刷新或晚于 loadDocument 更新）
    property bool activeTabOk: false
    property bool activeTabModified: false
    property string activeTabTitle: ""
    property string activeTabRelativePath: ""
    property string activeTabError: ""
    property string activeTabEncoding: "UTF-8"
    property string activeTabEol: "LF"
    property string activeTabExternalState: ""

    // 已打开的编辑器标签页（默认为空）
    ListModel {
        id: openTabsModel
    }

    onActiveTabIndexChanged: syncEditorFromActiveTab()

    onActiveBottomTabIndexChanged: {
        if (activeBottomTabIndex === 4 && projectManager.hasProject) {
            if (!terminalWidget.running)
                terminalWidget.startShell(projectManager.rootPath)
            Qt.callLater(function() {
                if (window.activeBottomTabIndex === 4 && window.isBottomShown)
                    terminalWidget.forceActiveFocus()
            })
        }
    }

    function openIntegratedTerminal() {
        if (!projectManager.hasProject)
            return
        ensureMainWindowVisible()
        setBottomPanelVisible(true)
        activeBottomTabIndex = 4
        if (!terminalWidget.running)
            terminalWidget.startShell(projectManager.rootPath)
        Qt.callLater(function() {
            terminalWidget.forceActiveFocus()
        })
    }

    function appendBuildLog(line) {
        buildManager.appendBuildLog(line)
    }

    function openProjectFolder(folderUrl) {
        if (debugManager.active)
            debugManager.stopDebug()
        openTabsModel.clear()
        codeEditor.clearOpenBuffers()
        terminalWidget.stopShell()
        activeTabIndex = -1
        selectedTreePath = ""
        projectManager.openProject(folderUrl)
        if (projectManager.hasProject) {
            buildManager.updateProject(projectManager.rootPath)
            setSidebarVisible(true)
            activeActivityIndex = 0
            if (activeBottomTabIndex === 4) {
                terminalWidget.restartShell(projectManager.rootPath)
            }
            appendBuildLog("[Workspace] 已打开项目目录: " + projectManager.rootPath)
        }
    }

    function openDisassemblyForProject(initialSymbol) {
        let elfFullPath = ""
        if (projectManager.hasProject) {
            buildManager.updateProject(projectManager.rootPath)
            if (buildManager.elfRelativePath && buildManager.elfRelativePath.length > 0) {
                elfFullPath = projectManager.rootPath + "/" + buildManager.elfRelativePath
            }
        }
        disassemblyWindow.openForElf(elfFullPath, initialSymbol ? initialSymbol : "")
    }

    function openSaveTemplateDialog() {
        if (!projectManager.hasProject)
            return
        saveTemplateDialog.openForProject(
            projectManager.rootPath,
            projectManager.projectName,
            buildManager.targetLabel,
            buildManager.mcuName,
            buildManager.isCubeMxProject
        )
    }

    function closeCurrentProject() {
        if (debugManager.active)
            debugManager.stopDebug()
        openTabsModel.clear()
        codeEditor.clearOpenBuffers()
        terminalWidget.stopShell()
        activeTabIndex = -1
        selectedTreePath = ""
        projectManager.closeProject()
        buildManager.updateProject("")
        appendBuildLog("[Workspace] 已关闭当前项目。")
    }

    function syncWatchedOpenFiles() {
        let paths = []
        for (let i = 0; i < openTabsModel.count; ++i) {
            let p = openTabsModel.get(i).path
            if (p && p.length > 0)
                paths.push(p)
        }
        projectManager.setWatchedOpenFiles(paths)
    }

    function dismissActiveTabExternalNotice() {
        if (!hasValidActiveTab())
            return
        openTabsModel.setProperty(activeTabIndex, "externalState", "")
        activeTabExternalState = ""
    }

    function reloadActiveTabFromDisk() {
        if (!hasValidActiveTab())
            return
        let tab = openTabsModel.get(activeTabIndex)
        if (tab && tab.path)
            reloadOpenTabFromDisk(tab.path)
    }

    function handleExternalFileChange(filePath, exists) {
        if (!filePath || filePath.length === 0)
            return
        codeEditor.invalidateProjectCaches()
        let lower = filePath.toLowerCase()
        if (lower.endsWith("/cmakelists.txt") || lower.endsWith(".cmake")) {
            diagnosticsManager.invalidateCompileFlagsCache()
        }

        for (let i = 0; i < openTabsModel.count; ++i) {
            let tab = openTabsModel.get(i)
            if (tab.path !== filePath)
                continue

            if (!exists) {
                if (!tab.modified) {
                    let errMsg = qsTr("该文件已在外部被删除或移动")
                    openTabsModel.setProperty(i, "ok", false)
                    openTabsModel.setProperty(i, "error", errMsg)
                    openTabsModel.setProperty(i, "externalState", "deleted")
                    codeEditor.removeOpenBuffer(filePath)
                    if (i === activeTabIndex) {
                        activeTabOk = false
                        activeTabError = errMsg
                        activeTabExternalState = "deleted"
                        codeEditor.clearDocument()
                        diagnosticsManager.clear()
                    }
                } else {
                    openTabsModel.setProperty(i, "externalState", "deleted")
                    if (i === activeTabIndex)
                        activeTabExternalState = "deleted"
                }
                appendBuildLog("[Sync] 检测到文件已在外部被删除: " + tab.relativePath)
                return
            }

            let res = projectManager.readFile(filePath)
            if (res.ok && tab.ok && res.content === tab.content) {
                if (tab.externalState && tab.externalState.length > 0) {
                    openTabsModel.setProperty(i, "externalState", "")
                    if (i === activeTabIndex)
                        activeTabExternalState = ""
                }
                return
            }

            if (!tab.modified) {
                let isOk = Boolean(res.ok)
                openTabsModel.setProperty(i, "content", isOk ? res.content : "")
                openTabsModel.setProperty(i, "ok", isOk)
                openTabsModel.setProperty(i, "error", res.error ? res.error : "")
                openTabsModel.setProperty(i, "encoding", res.encoding ? res.encoding : "UTF-8")
                openTabsModel.setProperty(i, "eol", res.eol ? res.eol : "LF")
                openTabsModel.setProperty(i, "externalState", "")
                if (res.sizeText)
                    openTabsModel.setProperty(i, "sizeText", res.sizeText)
                if (res.lineCount)
                    openTabsModel.setProperty(i, "lineCount", res.lineCount)
                codeEditor.removeOpenBuffer(filePath)

                if (i === activeTabIndex) {
                    saveActiveTabViewState()
                    let refreshed = openTabsModel.get(i)
                    activeTabOk = isOk
                    activeTabError = refreshed.error ? refreshed.error : ""
                    activeTabEncoding = refreshed.encoding ? refreshed.encoding : "UTF-8"
                    activeTabEol = refreshed.eol ? refreshed.eol : "LF"
                    activeTabExternalState = ""
                    if (isOk) {
                        codeEditor.loadDocument(refreshed.path, refreshed.title, refreshed.content, {
                            hasViewState: Boolean(refreshed.hasViewState),
                            scrollX: refreshed.scrollX,
                            scrollY: refreshed.scrollY,
                            cursorPos: refreshed.cursorPos
                        })
                        triggerLiveDiagnosticsForActiveTab(true)
                    } else {
                        codeEditor.clearDocument()
                        diagnosticsManager.clear()
                    }
                }
                appendBuildLog("[Sync] 检测到外部修改，已自动刷新: " + tab.relativePath)
            } else {
                openTabsModel.setProperty(i, "externalState", "modified")
                if (i === activeTabIndex)
                    activeTabExternalState = "modified"
                appendBuildLog("[Sync] 文件已在外部被修改（当前有未保存更改）: " + tab.relativePath)
            }
            return
        }
    }

    function saveAllModifiedTabs() {
        for (let i = 0; i < openTabsModel.count; ++i) {
            let tab = openTabsModel.get(i)
            if (tab.ok && tab.modified) {
                let res = projectManager.saveFile(tab.path, tab.content)
                if (res.ok) {
                    openTabsModel.setProperty(i, "modified", false)
                    openTabsModel.setProperty(i, "externalState", "")
                    codeEditor.removeOpenBuffer(tab.path)
                    if (res.sizeText)
                        openTabsModel.setProperty(i, "sizeText", res.sizeText)
                    if (i === activeTabIndex) {
                        activeTabModified = false
                        activeTabExternalState = ""
                    }
                }
            }
        }
    }

    function saveTabByPathIfModified(filePath) {
        if (!filePath || filePath.length === 0)
            return
        for (let i = 0; i < openTabsModel.count; ++i) {
            let tab = openTabsModel.get(i)
            if (tab.path === filePath && tab.ok && tab.modified) {
                let res = projectManager.saveFile(tab.path, tab.content)
                if (res.ok) {
                    openTabsModel.setProperty(i, "modified", false)
                    if (res.sizeText)
                        openTabsModel.setProperty(i, "sizeText", res.sizeText)
                    if (i === activeTabIndex)
                        activeTabModified = false
                }
                return
            }
        }
    }

    function reloadOpenTabFromDisk(filePath) {
        if (!filePath || filePath.length === 0)
            return
        for (let i = 0; i < openTabsModel.count; ++i) {
            let tab = openTabsModel.get(i)
            if (tab.path === filePath) {
                let res = projectManager.readFile(filePath)
                if (res.ok) {
                    openTabsModel.setProperty(i, "content", res.content)
                    openTabsModel.setProperty(i, "modified", false)
                    openTabsModel.setProperty(i, "ok", true)
                    openTabsModel.setProperty(i, "error", "")
                    openTabsModel.setProperty(i, "externalState", "")
                    codeEditor.removeOpenBuffer(filePath)
                    if (res.sizeText)
                        openTabsModel.setProperty(i, "sizeText", res.sizeText)
                    if (res.lineCount)
                        openTabsModel.setProperty(i, "lineCount", res.lineCount)
                    if (i === activeTabIndex) {
                        saveActiveTabViewState()
                        let refreshed = openTabsModel.get(i)
                        activeTabOk = true
                        activeTabModified = false
                        activeTabError = ""
                        activeTabExternalState = ""
                        codeEditor.loadDocument(refreshed.path, refreshed.title, refreshed.content, {
                            hasViewState: Boolean(refreshed.hasViewState),
                            scrollX: refreshed.scrollX,
                            scrollY: refreshed.scrollY,
                            cursorPos: refreshed.cursorPos
                        })
                        triggerLiveDiagnosticsForActiveTab(true)
                    }
                }
                return
            }
        }
    }

    function triggerBuild() {
        if (!projectManager.hasProject || buildManager.busy)
            return
        if (AppSettings.autoSaveBeforeBuild)
            saveAllModifiedTabs()
        setBottomPanelVisible(true)
        activeBottomTabIndex = 0
        buildManager.buildProject(projectManager.rootPath)
    }

    function triggerFlash() {
        if (!projectManager.hasProject || buildManager.busy)
            return
        if (AppSettings.autoSaveBeforeBuild)
            saveAllModifiedTabs()
        setBottomPanelVisible(true)
        activeBottomTabIndex = 1
        buildManager.flashProject(projectManager.rootPath)
    }

    function triggerClean() {
        if (!projectManager.hasProject || buildManager.busy || debugManager.active)
            return
        setBottomPanelVisible(true)
        activeBottomTabIndex = 0
        buildManager.cleanProject(projectManager.rootPath)
    }

    function triggerStartDebug() {
        if (!projectManager.hasProject || buildManager.busy)
            return
        if (debugManager.active) {
            setSidebarVisible(true)
            activeActivityIndex = 2
            return
        }
        if (AppSettings.autoSaveBeforeBuild)
            saveAllModifiedTabs()
        setSidebarVisible(true)
        activeActivityIndex = 2
        setBottomPanelVisible(true)
        if (!buildManager.elfExists(projectManager.rootPath)) {
            debugAfterBuild = true
            activeBottomTabIndex = 0
            buildManager.buildProject(projectManager.rootPath)
        } else {
            activeBottomTabIndex = 2
            debugManager.startDebug(projectManager.rootPath, buildManager.elfRelativePath, buildManager.targetCfg)
        }
    }

    function navigateToFileLine(filePath, line) {
        if (!filePath || filePath.length === 0)
            return
        let slash = filePath.lastIndexOf("/")
        let name = slash >= 0 ? filePath.substring(slash + 1) : filePath
        let rel = filePath
        if (projectManager.hasProject && filePath.startsWith(projectManager.rootPath + "/")) {
            rel = filePath.substring(projectManager.rootPath.length + 1)
        }
        openFileTab(name, filePath, rel)
        if (line > 0) {
            codeEditor.jumpToLine(line)
        }
    }

    function openTreeContextMenu(onRoot, targetPath, relPath, name, isDir) {
        ctxOnRoot = onRoot
        ctxPath = targetPath
        ctxRelPath = relPath
        ctxName = name
        ctxIsDir = isDir
        treeContextMenu.popup()
    }

    function updateTabsAfterRename(oldPath, newPath, newName, newRelPath, isDir) {
        let prefix = oldPath + "/"
        for (let i = 0; i < openTabsModel.count; ++i) {
            let p = openTabsModel.get(i).path
            if (!isDir && p === oldPath) {
                openTabsModel.setProperty(i, "title", newName)
                openTabsModel.setProperty(i, "path", newPath)
                openTabsModel.setProperty(i, "relativePath", newRelPath)
                if (i === activeTabIndex) {
                    codeEditor.filePath = newPath
                    codeEditor.fileName = newName
                    activeTabTitle = newName
                    activeTabRelativePath = newRelPath
                }
            } else if (isDir && p.startsWith(prefix)) {
                let updatedPath = newPath + p.substring(oldPath.length)
                let rootPrefix = projectManager.rootPath + "/"
                let updatedRel = updatedPath.startsWith(rootPrefix)
                                 ? updatedPath.substring(rootPrefix.length)
                                 : updatedPath
                openTabsModel.setProperty(i, "path", updatedPath)
                openTabsModel.setProperty(i, "relativePath", updatedRel)
                if (i === activeTabIndex) {
                    codeEditor.filePath = updatedPath
                    activeTabRelativePath = updatedRel
                }
            }
        }
        if (selectedTreePath === oldPath) {
            selectedTreePath = newPath
        } else if (isDir && selectedTreePath.startsWith(prefix)) {
            selectedTreePath = newPath + selectedTreePath.substring(oldPath.length)
        }
        syncWatchedOpenFiles()
    }

    function closeTabsUnderPath(deletedPath, isDir) {
        let prefix = deletedPath + "/"
        for (let i = openTabsModel.count - 1; i >= 0; --i) {
            let p = openTabsModel.get(i).path
            if (p === deletedPath || (isDir && p.startsWith(prefix))) {
                closeFileTab(i)
            }
        }
        if (selectedTreePath === deletedPath || (isDir && selectedTreePath.startsWith(prefix))) {
            selectedTreePath = ""
        }
    }

    function openFileTab(fileName, filePath, relPath) {
        for (let i = 0; i < openTabsModel.count; ++i) {
            if (openTabsModel.get(i).path === filePath) {
                let sameIndex = (activeTabIndex === i)
                selectedTreePath = filePath
                activeTabIndex = i
                if (sameIndex && (codeEditor.filePath !== filePath || !activeTabOk)) {
                    syncEditorFromActiveTab()
                }
                return
            }
        }

        let res = projectManager.readFile(filePath)
        openTabsModel.append({
            title: fileName,
            path: filePath,
            relativePath: relPath,
            content: res.ok ? res.content : "",
            modified: false,
            ok: Boolean(res.ok),
            error: res.error ? res.error : "",
            encoding: res.encoding ? res.encoding : "UTF-8",
            eol: res.eol ? res.eol : "LF",
            sizeText: res.sizeText ? res.sizeText : "",
            lineCount: res.lineCount ? res.lineCount : 1,
            scrollX: 0.0,
            scrollY: 0.0,
            cursorPos: 0,
            hasViewState: false,
            externalState: ""
        })
        syncWatchedOpenFiles()
        selectedTreePath = filePath
        activeTabIndex = openTabsModel.count - 1
    }

    function saveActiveTabViewState() {
        let state = codeEditor.currentViewState()
        if (!state || !state.valid || !state.path || state.path.length === 0)
            return
        for (let i = 0; i < openTabsModel.count; ++i) {
            if (openTabsModel.get(i).path === state.path) {
                openTabsModel.setProperty(i, "scrollX", state.scrollX)
                openTabsModel.setProperty(i, "scrollY", state.scrollY)
                openTabsModel.setProperty(i, "cursorPos", state.cursorPos)
                openTabsModel.setProperty(i, "hasViewState", true)
                return
            }
        }
    }

    function closeFileTab(index) {
        if (index < 0 || index >= openTabsModel.count)
            return
        let closingActive = (index === activeTabIndex)
        let closedPath = openTabsModel.get(index).path
        if (!closingActive)
            saveActiveTabViewState()
        openTabsModel.remove(index)
        codeEditor.removeOpenBuffer(closedPath)
        syncWatchedOpenFiles()
        if (openTabsModel.count === 0) {
            activeTabIndex = -1
        } else if (activeTabIndex >= openTabsModel.count) {
            activeTabIndex = openTabsModel.count - 1
        } else if (activeTabIndex > index) {
            activeTabIndex -= 1
        } else if (closingActive) {
            syncEditorFromActiveTab()
        }
    }

    function triggerLiveDiagnosticsForActiveTab(immediate) {
        if (!AppSettings.liveDiagnostics || !hasValidActiveTab()) {
            diagnosticsManager.clear()
            return
        }
        let tab = openTabsModel.get(activeTabIndex)
        if (!tab || !tab.ok) {
            diagnosticsManager.clear()
            return
        }
        diagnosticsManager.scheduleCheck(tab.path, tab.content, projectManager.rootPath, Boolean(immediate))
    }

    function saveCurrentTab() {
        if (!hasValidActiveTab())
            return
        let tab = openTabsModel.get(activeTabIndex)
        if (!tab.ok)
            return
        let res = projectManager.saveFile(tab.path, tab.content)
        if (res.ok) {
            openTabsModel.setProperty(activeTabIndex, "modified", false)
            openTabsModel.setProperty(activeTabIndex, "externalState", "")
            activeTabModified = false
            activeTabExternalState = ""
            codeEditor.removeOpenBuffer(tab.path)
            if (res.sizeText)
                openTabsModel.setProperty(activeTabIndex, "sizeText", res.sizeText)
            codeEditor.invalidateProjectCaches()
            appendBuildLog("[File] 已保存: " + tab.relativePath)
            triggerLiveDiagnosticsForActiveTab(true)
        } else {
            appendBuildLog("[Error] " + (res.error ? res.error : qsTr("保存文件失败")))
        }
    }

    function syncEditorFromActiveTab() {
        saveActiveTabViewState()
        if (hasValidActiveTab()) {
            let tab = openTabsModel.get(activeTabIndex)
            let isOk = Boolean(tab.ok)
            let sameLoadedDoc = isOk && activeTabOk && codeEditor.filePath === tab.path
            activeTabOk = isOk
            activeTabModified = Boolean(tab.modified)
            activeTabTitle = tab.title ? tab.title : ""
            activeTabRelativePath = tab.relativePath ? tab.relativePath : ""
            activeTabError = tab.error ? tab.error : ""
            activeTabEncoding = tab.encoding ? tab.encoding : "UTF-8"
            activeTabEol = tab.eol ? tab.eol : "LF"
            activeTabExternalState = tab.externalState ? tab.externalState : ""
            selectedTreePath = tab.path
            if (isOk) {
                if (!sameLoadedDoc) {
                    codeEditor.loadDocument(tab.path, tab.title, tab.content, {
                        hasViewState: Boolean(tab.hasViewState),
                        scrollX: tab.scrollX,
                        scrollY: tab.scrollY,
                        cursorPos: tab.cursorPos
                    })
                }
                if (AppSettings.liveDiagnostics)
                    diagnosticsManager.scheduleCheck(tab.path, tab.content, projectManager.rootPath, true)
                else
                    diagnosticsManager.clear()
            } else {
                codeEditor.clearDocument()
                diagnosticsManager.clear()
            }
        } else {
            activeTabOk = false
            activeTabModified = false
            activeTabTitle = ""
            activeTabRelativePath = ""
            activeTabError = ""
            activeTabEncoding = "UTF-8"
            activeTabEol = "LF"
            activeTabExternalState = ""
            codeEditor.clearDocument()
            diagnosticsManager.clear()
        }
    }

    function applyEditorEdit(editedPath, newContent, newLineCount) {
        codeEditor.syncOpenBuffer(editedPath, newContent)
        for (let i = 0; i < openTabsModel.count; ++i) {
            if (openTabsModel.get(i).path === editedPath) {
                openTabsModel.setProperty(i, "content", newContent)
                openTabsModel.setProperty(i, "modified", true)
                openTabsModel.setProperty(i, "lineCount", newLineCount)
                if (i === activeTabIndex) {
                    activeTabModified = true
                    if (AppSettings.liveDiagnostics) {
                        diagnosticsManager.scheduleCheck(editedPath, newContent, projectManager.rootPath, false)
                    }
                }
                return
            }
        }
    }

    function fileIconColor(fileName, isActive) {
        if (isActive)
            return Theme.isDark ? "#4FC1FF" : Theme.accent
        let lower = fileName.toLowerCase()
        if (lower.endsWith(".c") || lower.endsWith(".cpp") || lower.endsWith(".cc"))
            return Theme.isDark ? "#569CD6" : "#0969DA"
        if (lower.endsWith(".h") || lower.endsWith(".hpp"))
            return Theme.isDark ? "#C586C0" : "#8250DF"
        if (lower === "cmakelists.txt" || lower.endsWith(".cmake"))
            return Theme.isDark ? "#E3B341" : "#B45309"
        if (lower.endsWith(".cfg") || lower.endsWith(".ld") || lower.endsWith(".s"))
            return Theme.isDark ? "#4EC9B0" : "#0F766E"
        return Theme.textSecondary
    }

    function ensureMainWindowVisible() {
        if (!window.visible)
            window.show()
        window.raise()
        window.requestActivate()
    }

    // =========================================================================
    // macOS 原生系统菜单栏（顶部屏幕菜单栏同样可用）
    // =========================================================================
    Platform.MenuBar {
        Platform.Menu {
            title: qsTr("项目")

            Platform.MenuItem {
                text: qsTr("新建项目...")
                shortcut: StandardKey.New
                onTriggered: {
                    window.ensureMainWindowVisible()
                    newProjectDialog.openWizard()
                }
            }

            Platform.MenuItem {
                text: qsTr("打开项目...")
                shortcut: StandardKey.Open
                onTriggered: {
                    window.ensureMainWindowVisible()
                    folderDialog.open()
                }
            }

            Platform.MenuItem {
                text: qsTr("保存文件")
                shortcut: StandardKey.Save
                enabled: window.hasActiveTab && window.activeTabModified
                onTriggered: window.saveCurrentTab()
            }

            Platform.MenuSeparator {}

            Platform.MenuItem {
                text: qsTr("将当前项目保存为模板...")
                enabled: projectManager.hasProject
                onTriggered: window.openSaveTemplateDialog()
            }

            Platform.MenuItem {
                text: qsTr("关闭项目")
                enabled: projectManager.hasProject
                onTriggered: window.closeCurrentProject()
            }
        }

        Platform.Menu {
            title: qsTr("构建")

            Platform.MenuItem {
                text: qsTr("编译项目")
                shortcut: "Ctrl+B"
                enabled: projectManager.hasProject && !buildManager.busy
                onTriggered: window.triggerBuild()
            }

            Platform.MenuItem {
                text: qsTr("下载固件 (OpenOCD)")
                enabled: projectManager.hasProject && !buildManager.busy
                onTriggered: window.triggerFlash()
            }

            Platform.MenuItem {
                text: qsTr("清理构建 (Clean)")
                enabled: projectManager.hasProject && !buildManager.busy
                onTriggered: window.triggerClean()
            }

            Platform.MenuSeparator {}

            Platform.MenuItem {
                text: qsTr("停止当前任务")
                enabled: buildManager.busy
                onTriggered: buildManager.stopProcess()
            }
        }

        Platform.Menu {
            title: qsTr("调试")

            Platform.MenuItem {
                text: debugManager.active ? qsTr("继续运行") : qsTr("启动调试")
                shortcut: "F5"
                enabled: projectManager.hasProject && (!debugManager.active || debugManager.paused)
                onTriggered: {
                    if (debugManager.active)
                        debugManager.continueExecution()
                    else
                        window.triggerStartDebug()
                }
            }

            Platform.MenuItem {
                text: qsTr("暂停")
                enabled: debugManager.active && debugManager.running
                onTriggered: debugManager.pauseExecution()
            }

            Platform.MenuSeparator {}

            Platform.MenuItem {
                text: qsTr("单步跳过 (Step Over)")
                shortcut: "F10"
                enabled: debugManager.active && debugManager.paused
                onTriggered: debugManager.stepOver()
            }

            Platform.MenuItem {
                text: qsTr("单步进入 (Step Into)")
                shortcut: "F11"
                enabled: debugManager.active && debugManager.paused
                onTriggered: debugManager.stepInto()
            }

            Platform.MenuItem {
                text: qsTr("单步跳出 (Step Out)")
                shortcut: "Shift+F11"
                enabled: debugManager.active && debugManager.paused
                onTriggered: debugManager.stepOut()
            }

            Platform.MenuSeparator {}

            Platform.MenuItem {
                text: qsTr("复位芯片")
                enabled: debugManager.active && !debugManager.starting
                onTriggered: debugManager.resetTarget()
            }

            Platform.MenuItem {
                text: qsTr("停止调试")
                shortcut: "Shift+F5"
                enabled: debugManager.active
                onTriggered: debugManager.stopDebug()
            }
        }

        Platform.Menu {
            title: qsTr("工具")

            Platform.MenuItem {
                text: qsTr("串口调试助手...")
                shortcut: "Ctrl+Shift+M"
                onTriggered: serialAssistantWindow.showAssistant()
            }

            Platform.MenuItem {
                text: qsTr("反汇编与符号分析...")
                shortcut: "Ctrl+Shift+D"
                onTriggered: window.openDisassemblyForProject("")
            }

            Platform.MenuItem {
                text: qsTr("集成终端")
                shortcut: "Meta+`"
                enabled: projectManager.hasProject
                onTriggered: window.openIntegratedTerminal()
            }

            Platform.MenuSeparator {}

            Platform.MenuItem {
                text: Theme.isDark ? qsTr("切换为现代浅色主题") : qsTr("切换为现代深色主题")
                shortcut: "Ctrl+Shift+T"
                onTriggered: Theme.toggleTheme()
            }

            Platform.MenuItem {
                text: qsTr("设置...")
                shortcut: StandardKey.Preferences
                onTriggered: {
                    window.ensureMainWindowVisible()
                    settingsDialog.openAtCategory(0)
                }
            }
        }
    }

    // 系统目录选择对话框
    FolderDialog {
        id: folderDialog
        title: qsTr("选择项目目录")
        onAccepted: window.openProjectFolder(selectedFolder)
    }

    // =========================================================================
    // 轻量矢量线框图标（零外部依赖，高分屏清晰渲染）
    // =========================================================================
    component LineIcon: Canvas {
        id: iconCanvas
        property string name: ""
        property color iconColor: Theme.textSecondary
        property real strokeWidth: 1.4

        implicitWidth: 16
        implicitHeight: 16
        antialiasing: true

        onNameChanged: requestPaint()
        onIconColorChanged: requestPaint()

        onPaint: {
            let ctx = getContext("2d")
            ctx.reset()
            ctx.scale(width / 16, height / 16)
            ctx.strokeStyle = iconColor.toString()
            ctx.fillStyle = iconColor.toString()
            ctx.lineWidth = strokeWidth
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            if (name === "explorer") {
                ctx.beginPath()
                ctx.moveTo(3, 2.5)
                ctx.lineTo(8.5, 2.5)
                ctx.lineTo(11.5, 5.5)
                ctx.lineTo(11.5, 13.5)
                ctx.lineTo(3, 13.5)
                ctx.closePath()
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(8.5, 2.5)
                ctx.lineTo(8.5, 5.5)
                ctx.lineTo(11.5, 5.5)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(13.2, 5.5)
                ctx.lineTo(13.2, 14.5)
                ctx.lineTo(5.5, 14.5)
                ctx.stroke()
            } else if (name === "search") {
                ctx.beginPath()
                ctx.arc(7, 7, 4.3, 0, Math.PI * 2)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(10.3, 10.3)
                ctx.lineTo(13.8, 13.8)
                ctx.stroke()
            } else if (name === "cmake") {
                ctx.beginPath()
                ctx.moveTo(8, 2.2)
                ctx.lineTo(13.8, 13)
                ctx.lineTo(2.2, 13)
                ctx.closePath()
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(8, 2.2)
                ctx.lineTo(9.2, 9.5)
                ctx.lineTo(2.2, 13)
                ctx.stroke()
            } else if (name === "debug") {
                ctx.beginPath()
                ctx.moveTo(4.5, 2.8)
                ctx.lineTo(12.8, 8)
                ctx.lineTo(4.5, 13.2)
                ctx.closePath()
                ctx.stroke()
            } else if (name === "settings") {
                ctx.beginPath()
                ctx.arc(8, 8, 2.3, 0, Math.PI * 2)
                ctx.stroke()
                for (let i = 0; i < 6; ++i) {
                    let a = i * Math.PI / 3
                    ctx.beginPath()
                    ctx.moveTo(8 + Math.cos(a) * 4.4, 8 + Math.sin(a) * 4.4)
                    ctx.lineTo(8 + Math.cos(a) * 6.2, 8 + Math.sin(a) * 6.2)
                    ctx.stroke()
                }
            } else if (name === "build") {
                ctx.beginPath()
                ctx.moveTo(3, 13)
                ctx.lineTo(8.8, 7.2)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(7.2, 4.2)
                ctx.lineTo(10.5, 2.5)
                ctx.lineTo(13.2, 5.2)
                ctx.lineTo(10.2, 8.2)
                ctx.closePath()
                ctx.stroke()
            } else if (name === "flash") {
                ctx.beginPath()
                ctx.moveTo(9.2, 2)
                ctx.lineTo(3.8, 8.8)
                ctx.lineTo(7.8, 8.8)
                ctx.lineTo(6.8, 14)
                ctx.lineTo(12.2, 7.2)
                ctx.lineTo(8.2, 7.2)
                ctx.closePath()
                ctx.stroke()
            } else if (name === "sidebar") {
                ctx.strokeRect(2.2, 3, 11.6, 10)
                ctx.beginPath()
                ctx.moveTo(6.2, 3)
                ctx.lineTo(6.2, 13)
                ctx.stroke()
            } else if (name === "panel") {
                ctx.strokeRect(2.2, 3, 11.6, 10)
                ctx.beginPath()
                ctx.moveTo(2.2, 9.6)
                ctx.lineTo(13.8, 9.6)
                ctx.stroke()
            } else if (name === "folder") {
                ctx.beginPath()
                ctx.moveTo(2.2, 4.2)
                ctx.lineTo(6.2, 4.2)
                ctx.lineTo(7.5, 5.7)
                ctx.lineTo(13.8, 5.7)
                ctx.lineTo(13.8, 12.5)
                ctx.lineTo(2.2, 12.5)
                ctx.closePath()
                ctx.stroke()
            } else if (name === "folderOpen") {
                ctx.beginPath()
                ctx.moveTo(2.2, 4.2)
                ctx.lineTo(6.2, 4.2)
                ctx.lineTo(7.5, 5.7)
                ctx.lineTo(13.2, 5.7)
                ctx.lineTo(13.2, 7.2)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(2.2, 4.2)
                ctx.lineTo(2.2, 12.5)
                ctx.lineTo(12.6, 12.5)
                ctx.lineTo(14.2, 7.5)
                ctx.lineTo(4.0, 7.5)
                ctx.lineTo(2.2, 12.5)
                ctx.stroke()
            } else if (name === "file") {
                ctx.beginPath()
                ctx.moveTo(3.5, 2.4)
                ctx.lineTo(9.5, 2.4)
                ctx.lineTo(12.5, 5.4)
                ctx.lineTo(12.5, 13.6)
                ctx.lineTo(3.5, 13.6)
                ctx.closePath()
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(9.5, 2.4)
                ctx.lineTo(9.5, 5.4)
                ctx.lineTo(12.5, 5.4)
                ctx.stroke()
            } else if (name === "close") {
                ctx.beginPath()
                ctx.moveTo(4.5, 4.5)
                ctx.lineTo(11.5, 11.5)
                ctx.moveTo(11.5, 4.5)
                ctx.lineTo(4.5, 11.5)
                ctx.stroke()
            } else if (name === "chevronDown") {
                ctx.beginPath()
                ctx.moveTo(4.5, 6.2)
                ctx.lineTo(8, 9.8)
                ctx.lineTo(11.5, 6.2)
                ctx.stroke()
            } else if (name === "chevronRight") {
                ctx.beginPath()
                ctx.moveTo(6.2, 4.5)
                ctx.lineTo(9.8, 8)
                ctx.lineTo(6.2, 11.5)
                ctx.stroke()
            } else if (name === "refresh") {
                ctx.beginPath()
                ctx.arc(8, 8, 4.6, 0.4, Math.PI * 1.78)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(10.8, 2.6)
                ctx.lineTo(12.1, 5.2)
                ctx.lineTo(9.4, 5.4)
                ctx.stroke()
            } else if (name === "clean") {
                ctx.beginPath()
                ctx.moveTo(3, 4.5)
                ctx.lineTo(13, 4.5)
                ctx.moveTo(6, 4.5)
                ctx.lineTo(6.5, 2.6)
                ctx.lineTo(9.5, 2.6)
                ctx.lineTo(10, 4.5)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(4.2, 4.5)
                ctx.lineTo(4.8, 13.2)
                ctx.lineTo(11.2, 13.2)
                ctx.lineTo(11.8, 4.5)
                ctx.stroke()
                ctx.beginPath()
                ctx.moveTo(6.8, 7)
                ctx.lineTo(6.8, 11)
                ctx.moveTo(9.2, 7)
                ctx.lineTo(9.2, 11)
                ctx.stroke()
            } else if (name === "stop") {
                ctx.strokeRect(4, 4, 8, 8)
            } else if (name === "plus") {
                ctx.beginPath()
                ctx.moveTo(8, 3.2)
                ctx.lineTo(8, 12.8)
                ctx.moveTo(3.2, 8)
                ctx.lineTo(12.8, 8)
                ctx.stroke()
            } else if (name === "collapseAll") {
                ctx.strokeRect(2.5, 2.5, 8.5, 8.5)
                ctx.beginPath()
                ctx.moveTo(5, 6.8)
                ctx.lineTo(8.5, 6.8)
                ctx.moveTo(5.5, 13.2)
                ctx.lineTo(13.2, 13.2)
                ctx.lineTo(13.2, 5.5)
                ctx.stroke()
            } else if (name === "moon") {
                ctx.beginPath()
                ctx.arc(8.4, 8, 5.2, 0.55 * Math.PI, 1.85 * Math.PI, false)
                ctx.arc(10.6, 6.2, 4.1, 1.6 * Math.PI, 0.72 * Math.PI, true)
                ctx.closePath()
                ctx.stroke()
            } else if (name === "sun") {
                ctx.beginPath()
                ctx.arc(8, 8, 2.8, 0, Math.PI * 2)
                ctx.stroke()
                for (let j = 0; j < 8; ++j) {
                    let ang = j * Math.PI / 4
                    ctx.beginPath()
                    ctx.moveTo(8 + Math.cos(ang) * 4.7, 8 + Math.sin(ang) * 4.7)
                    ctx.lineTo(8 + Math.cos(ang) * 6.3, 8 + Math.sin(ang) * 6.3)
                    ctx.stroke()
                }
            }
        }
    }

    // 轻量工具栏按钮组件
    component ToolbarButton: Rectangle {
        id: tbBtn
        property string iconName: ""
        property string text: ""
        property string tip: ""
        property bool active: false
        property bool primary: false
        property bool danger: false
        property bool disabled: false
        signal clicked()

        implicitHeight: 26
        implicitWidth: text.length > 0 ? btnRow.implicitWidth + 16 : 26
        radius: 6
        opacity: disabled ? 0.48 : 1.0
        color: {
            if (danger) {
                return (!disabled && tbMouse.containsMouse) ? Theme.dangerHover : Theme.danger
            }
            if (primary) {
                return (!disabled && (tbMouse.pressed || tbMouse.containsMouse)) ? Theme.accentHover : Theme.accent
            }
            if (active) {
                return Theme.accentSoft
            }
            return (!disabled && tbMouse.containsMouse) ? Theme.hoverBg : "transparent"
        }

        RowLayout {
            id: btnRow
            anchors.centerIn: parent
            spacing: 5

            LineIcon {
                visible: tbBtn.iconName.length > 0
                name: tbBtn.iconName
                implicitWidth: 14
                implicitHeight: 14
                iconColor: (tbBtn.primary || tbBtn.danger) ? "#FFFFFF" : (tbBtn.active ? Theme.accent : Theme.textSecondary)
            }

            Text {
                visible: tbBtn.text.length > 0
                text: tbBtn.text
                font.pixelSize: 12
                font.weight: (tbBtn.primary || tbBtn.danger) ? Font.Medium : Font.Normal
                color: (tbBtn.primary || tbBtn.danger) ? "#FFFFFF" : (tbBtn.active ? Theme.accent : Theme.textPrimary)
            }
        }

        ToolTip.visible: tbMouse.containsMouse && tbBtn.tip.length > 0
        ToolTip.delay: 350
        ToolTip.text: tbBtn.tip

        MouseArea {
            id: tbMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: !tbBtn.disabled
            cursorShape: tbBtn.disabled ? Qt.ArrowCursor : Qt.PointingHandCursor
            onClicked: tbBtn.clicked()
        }
    }

    // 窗口内弹出式下拉菜单（白色卡片风格）
    // 统一深浅色适配菜单项（避免 Basic 风格默认黑字导致深色模式下不可见）
    component ThemedMenuItem: MenuItem {
        id: tmItem
        implicitHeight: 30
        height: visible ? implicitHeight : 0

        contentItem: Text {
            leftPadding: 10
            rightPadding: 10
            verticalAlignment: Text.AlignVCenter
            text: tmItem.text
            font.pixelSize: 12
            color: !tmItem.enabled
                   ? Theme.textMuted
                   : (tmItem.highlighted && Theme.isDark ? "#FFFFFF" : Theme.textPrimary)
        }

        background: Rectangle {
            radius: 5
            color: tmItem.highlighted && tmItem.enabled
                   ? Theme.activeItemBg
                   : "transparent"
        }
    }

    // 窗口内弹出式下拉菜单
    Menu {
        id: filePopupMenu
        width: 210
        padding: 4

        background: Rectangle {
            color: Theme.popupBg
            radius: 8
            border.width: 1
            border.color: Theme.borderStrong
        }

        ThemedMenuItem {
            text: qsTr("新建项目...    ⌘N")
            onTriggered: newProjectDialog.openWizard()
        }

        ThemedMenuItem {
            text: qsTr("打开项目...    ⌘O")
            onTriggered: folderDialog.open()
        }

        ThemedMenuItem {
            text: qsTr("保存文件       ⌘S")
            enabled: window.hasActiveTab && window.activeTabModified
            onTriggered: window.saveCurrentTab()
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle {
                implicitHeight: 1
                color: Theme.borderSubtle
            }
        }

        ThemedMenuItem {
            text: qsTr("将当前项目保存为模板...")
            enabled: projectManager.hasProject
            onTriggered: window.openSaveTemplateDialog()
        }

        ThemedMenuItem {
            text: qsTr("关闭项目")
            enabled: projectManager.hasProject
            onTriggered: window.closeCurrentProject()
        }
    }

    // 窗口内“工具”下拉菜单
    Menu {
        id: toolsPopupMenu
        width: 224
        padding: 4

        background: Rectangle {
            color: Theme.popupBg
            radius: 8
            border.width: 1
            border.color: Theme.borderStrong
        }

        ThemedMenuItem {
            text: qsTr("串口调试助手...    ⇧⌘M")
            onTriggered: serialAssistantWindow.showAssistant()
        }

        ThemedMenuItem {
            text: qsTr("反汇编与符号分析... ⇧⌘D")
            onTriggered: window.openDisassemblyForProject("")
        }

        ThemedMenuItem {
            text: qsTr("设置...            ⌘,")
            onTriggered: settingsDialog.openAtCategory(0)
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle {
                implicitHeight: 1
                color: Theme.borderSubtle
            }
        }

        ThemedMenuItem {
            text: (Theme.isDark ? "✓  " : "    ") + qsTr("现代深色 (Dark Modern)")
            onTriggered: Theme.setDark(true)
        }

        ThemedMenuItem {
            text: (!Theme.isDark ? "✓  " : "    ") + qsTr("现代浅色 (Light Modern)")
            onTriggered: Theme.setDark(false)
        }
    }

    // 左下角主题切换菜单
    Menu {
        id: themePopupMenu
        width: 220
        padding: 4

        background: Rectangle {
            color: Theme.popupBg
            radius: 8
            border.width: 1
            border.color: Theme.borderStrong
        }

        ThemedMenuItem {
            text: (Theme.isDark ? "✓  " : "    ") + qsTr("现代深色 (Dark Modern)")
            onTriggered: Theme.setDark(true)
        }

        ThemedMenuItem {
            text: (!Theme.isDark ? "✓  " : "    ") + qsTr("现代浅色 (Light Modern)")
            onTriggered: Theme.setDark(false)
        }
    }

    // 项目目录右键菜单（仿 VS Code 资源管理器上下文菜单）
    Menu {
        id: treeContextMenu
        width: 210
        padding: 4

        background: Rectangle {
            color: Theme.popupBg
            radius: 8
            border.width: 1
            border.color: Theme.borderStrong
        }

        ThemedMenuItem {
            text: qsTr("新建文件...")
            onTriggered: fsInputPopup.openForMode("newFile", projectManager.parentDirectory(window.ctxPath), "")
        }

        ThemedMenuItem {
            text: qsTr("新建文件夹...")
            onTriggered: fsInputPopup.openForMode("newFolder", projectManager.parentDirectory(window.ctxPath), "")
        }

        MenuSeparator {
            visible: !window.ctxOnRoot
            height: visible ? implicitHeight : 0
            padding: 4
            contentItem: Rectangle {
                implicitHeight: 1
                color: Theme.borderSubtle
            }
        }

        ThemedMenuItem {
            visible: !window.ctxOnRoot
            text: qsTr("重命名...")
            onTriggered: fsInputPopup.openForMode("rename", window.ctxPath, window.ctxName)
        }

        ThemedMenuItem {
            visible: !window.ctxOnRoot
            text: qsTr("移到废纸篓")
            onTriggered: deleteConfirmPopup.openForTarget(window.ctxPath, window.ctxName, window.ctxIsDir)
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle {
                implicitHeight: 1
                color: Theme.borderSubtle
            }
        }

        ThemedMenuItem {
            text: qsTr("复制路径")
            onTriggered: projectManager.copyToClipboard(window.ctxPath)
        }

        ThemedMenuItem {
            visible: !window.ctxOnRoot
            text: qsTr("复制相对路径")
            onTriggered: projectManager.copyToClipboard(window.ctxRelPath)
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle {
                implicitHeight: 1
                color: Theme.borderSubtle
            }
        }

        ThemedMenuItem {
            text: qsTr("在访达中显示")
            onTriggered: projectManager.revealInFinder(window.ctxPath)
        }

        ThemedMenuItem {
            text: qsTr("在终端中打开")
            onTriggered: projectManager.openInTerminal(window.ctxPath)
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle {
                implicitHeight: 1
                color: Theme.borderSubtle
            }
        }

        ThemedMenuItem {
            text: qsTr("刷新目录")
            onTriggered: projectManager.refresh()
        }

        ThemedMenuItem {
            text: qsTr("全部折叠")
            onTriggered: projectManager.collapseAll()
        }
    }

    // 新建文件 / 新建文件夹 / 重命名 弹窗
    Popup {
        id: fsInputPopup
        property string mode: "newFile" // "newFile" | "newFolder" | "rename"
        property string targetPath: ""
        property string errorMessage: ""

        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: 400
        padding: 0
        anchors.centerIn: Overlay.overlay

        function openForMode(m, path, initialText) {
            mode = m
            targetPath = path
            errorMessage = ""
            fsNameField.text = initialText
            open()
            fsNameField.forceActiveFocus()
            fsNameField.selectAll()
        }

        function submit() {
            let res
            if (mode === "newFile") {
                res = projectManager.createFile(targetPath, fsNameField.text)
                if (res.ok) {
                    close()
                    window.openFileTab(res.name, res.path, res.relativePath)
                    return
                }
            } else if (mode === "newFolder") {
                res = projectManager.createFolder(targetPath, fsNameField.text)
                if (res.ok) {
                    close()
                    return
                }
            } else if (mode === "rename") {
                res = projectManager.renameEntry(targetPath, fsNameField.text)
                if (res.ok) {
                    window.updateTabsAfterRename(res.oldPath, res.newPath, res.newName, res.newRelativePath, Boolean(res.isDir))
                    close()
                    return
                }
            }
            errorMessage = (res && res.error) ? res.error : qsTr("操作失败")
        }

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
                    text: fsInputPopup.mode === "newFile"
                          ? qsTr("新建文件")
                          : (fsInputPopup.mode === "newFolder" ? qsTr("新建文件夹") : qsTr("重命名"))
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    color: Theme.textPrimary
                }

                TextField {
                    id: fsNameField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    font.pixelSize: 13
                    color: Theme.textPrimary
                    placeholderTextColor: Theme.textMuted
                    placeholderText: fsInputPopup.mode === "newFile"
                                     ? qsTr("例如：pwm.c 或 config.h")
                                     : (fsInputPopup.mode === "newFolder" ? qsTr("输入文件夹名称") : qsTr("输入新名称"))
                    leftPadding: 10
                    rightPadding: 10
                    selectByMouse: true
                    background: Rectangle {
                        radius: 6
                        color: Theme.inputBg
                        border.width: 1
                        border.color: fsNameField.activeFocus ? Theme.accent : Theme.borderStrong
                    }
                    onAccepted: fsInputPopup.submit()
                }

                Text {
                    visible: fsInputPopup.errorMessage.length > 0
                    Layout.fillWidth: true
                    text: fsInputPopup.errorMessage
                    font.pixelSize: 12
                    color: Theme.danger
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8

                    Item { Layout.fillWidth: true }

                    ToolbarButton {
                        text: qsTr("取消")
                        onClicked: fsInputPopup.close()
                    }

                    ToolbarButton {
                        text: qsTr("确定")
                        primary: true
                        onClicked: fsInputPopup.submit()
                    }
                }
            }
        }
    }

    // 删除确认弹窗（移到废纸篓）
    Popup {
        id: deleteConfirmPopup
        property string targetPath: ""
        property string targetName: ""
        property bool targetIsDir: false
        property string errorMessage: ""

        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        width: 390
        padding: 0
        anchors.centerIn: Overlay.overlay

        function openForTarget(path, name, isDir) {
            targetPath = path
            targetName = name
            targetIsDir = isDir
            errorMessage = ""
            open()
        }

        Overlay.modal: Rectangle { color: Theme.overlayScrim }
        background: Rectangle {
            color: Theme.popupBg
            radius: 10
            border.width: 1
            border.color: Theme.borderStrong
        }

        contentItem: ColumnLayout {
            spacing: 10

            Text {
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                Layout.topMargin: 18
                text: qsTr("确认移到废纸篓？")
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: Theme.textPrimary
            }

            Text {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                text: (deleteConfirmPopup.targetIsDir ? qsTr("文件夹 ") : qsTr("文件 "))
                      + "“" + deleteConfirmPopup.targetName + "”"
                      + qsTr(" 将被移至 macOS 废纸篓，可随时从废纸篓恢复。")
                font.pixelSize: 12
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
                lineHeight: 1.4
            }

            Text {
                visible: deleteConfirmPopup.errorMessage.length > 0
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                text: deleteConfirmPopup.errorMessage
                font.pixelSize: 12
                color: Theme.danger
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 18
                Layout.rightMargin: 18
                Layout.bottomMargin: 16
                Layout.topMargin: 6
                spacing: 8

                Item { Layout.fillWidth: true }

                ToolbarButton {
                    text: qsTr("取消")
                    onClicked: deleteConfirmPopup.close()
                }

                ToolbarButton {
                    text: qsTr("移到废纸篓")
                    danger: true
                    onClicked: {
                        let res = projectManager.deleteEntry(deleteConfirmPopup.targetPath)
                        if (res.ok) {
                            window.closeTabsUnderPath(res.deletedPath, Boolean(res.isDir))
                            deleteConfirmPopup.close()
                        } else {
                            deleteConfirmPopup.errorMessage = res.error ? res.error : qsTr("删除失败")
                        }
                    }
                }
            }
        }
    }

    // =========================================================================
    // 主窗口垂直骨架：顶部工具栏 + 中部工作区 + 底部状态栏
    // =========================================================================
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---------------------------------------------------------------------
        // 1. 顶部工具栏 (Workbench Header + 窗口内“文件”菜单)
        // ---------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            color: Theme.titleBarBg

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                // 左侧品牌 + 窗口菜单项（文件）
                RowLayout {
                    spacing: 8

                    Image {
                        Layout.preferredWidth: 22
                        Layout.preferredHeight: 22
                        source: "qrc:/qt/qml/TraceBay/assets/AppIconTight.png"
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                    }

                    Text {
                        text: "TraceBay"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: Theme.textPrimary
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 14
                        Layout.leftMargin: 2
                        Layout.rightMargin: 2
                        color: Theme.border
                    }

                    ToolbarButton {
                        id: fileMenuBtn
                        text: qsTr("项目")
                        active: filePopupMenu.visible
                        onClicked: filePopupMenu.popup(fileMenuBtn, 0, fileMenuBtn.height + 4)
                    }

                    ToolbarButton {
                        id: toolsMenuBtn
                        text: qsTr("工具")
                        active: toolsPopupMenu.visible
                        onClicked: toolsPopupMenu.popup(toolsMenuBtn, 0, toolsMenuBtn.height + 4)
                    }
                }

                Item { Layout.fillWidth: true }

                // 中央工作区状态胶囊（仿 VS Code 顶部命令栏）
                Rectangle {
                    Layout.preferredWidth: Math.min(390, window.width * 0.34)
                    Layout.preferredHeight: 26
                    radius: 6
                    color: Theme.inputBg
                    border.width: 1
                    border.color: Theme.borderStrong

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 6

                        Rectangle {
                            Layout.preferredWidth: 7
                            Layout.preferredHeight: 7
                            radius: 3.5
                            color: (buildManager.busy || debugManager.paused || debugManager.starting)
                                   ? Theme.warning
                                   : (projectManager.hasProject ? Theme.success : Theme.textMuted)
                        }

                        Text {
                            Layout.fillWidth: true
                            text: {
                                if (!projectManager.hasProject)
                                    return qsTr("未打开项目  ·  打开 STM32CubeMX (CMake) 工程目录")
                                if (debugManager.active)
                                    return projectManager.projectName + "  ·  " + debugManager.statusText
                                if (buildManager.busy)
                                    return projectManager.projectName + "  ·  " + buildManager.statusText
                                let base = projectManager.projectName + "  ·  " + buildManager.mcuName + "  ·  " + buildManager.activePreset
                                if (buildManager.memorySummary.length > 0)
                                    return base + "  ·  " + buildManager.memorySummary
                                return base
                            }
                            font.pixelSize: 12
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }

                Item { Layout.fillWidth: true }

                // 右侧 STM32 快捷动作 + 调试控制条 + 布局切换
                RowLayout {
                    spacing: 6

                    // 非调试模式：编译 / 烧录 / 调试 / 清理
                    ToolbarButton {
                        visible: !debugManager.active
                        iconName: "build"
                        text: buildManager.currentAction === "build" ? qsTr("编译中...") : qsTr("编译")
                        disabled: !projectManager.hasProject || buildManager.busy
                        onClicked: window.triggerBuild()
                    }

                    ToolbarButton {
                        visible: !debugManager.active
                        iconName: "flash"
                        text: buildManager.currentAction === "flash" ? qsTr("烧录中...") : qsTr("烧录")
                        primary: true
                        disabled: !projectManager.hasProject || buildManager.busy
                        onClicked: window.triggerFlash()
                    }

                    ToolbarButton {
                        visible: !debugManager.active
                        iconName: "debug"
                        text: qsTr("调试")
                        disabled: !projectManager.hasProject || buildManager.busy
                        onClicked: window.triggerStartDebug()
                    }

                    ToolbarButton {
                        visible: !debugManager.active
                        iconName: "clean"
                        text: qsTr("清理")
                        disabled: !projectManager.hasProject || buildManager.busy
                        onClicked: window.triggerClean()
                    }

                    ToolbarButton {
                        visible: !debugManager.active && buildManager.busy
                        iconName: "stop"
                        text: qsTr("停止")
                        danger: true
                        onClicked: buildManager.stopProcess()
                    }

                    // 调试模式：紧凑单步控制栏（继续/暂停 · 跳过 · 进入 · 跳出 · 复位 · 停止）
                    ToolbarButton {
                        visible: debugManager.active
                        text: debugManager.paused ? qsTr("继续") : qsTr("暂停")
                        primary: debugManager.paused
                        disabled: debugManager.starting
                        onClicked: {
                            if (debugManager.paused)
                                debugManager.continueExecution()
                            else
                                debugManager.pauseExecution()
                        }
                    }

                    ToolbarButton {
                        visible: debugManager.active
                        text: qsTr("跳过")
                        disabled: !debugManager.paused
                        onClicked: debugManager.stepOver()
                    }

                    ToolbarButton {
                        visible: debugManager.active
                        text: qsTr("进入")
                        disabled: !debugManager.paused
                        onClicked: debugManager.stepInto()
                    }

                    ToolbarButton {
                        visible: debugManager.active
                        text: qsTr("跳出")
                        disabled: !debugManager.paused
                        onClicked: debugManager.stepOut()
                    }

                    ToolbarButton {
                        visible: debugManager.active
                        text: qsTr("复位")
                        disabled: debugManager.starting
                        onClicked: debugManager.resetTarget()
                    }

                    ToolbarButton {
                        visible: debugManager.active
                        iconName: "stop"
                        text: qsTr("停止")
                        danger: true
                        onClicked: debugManager.stopDebug()
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 16
                        Layout.leftMargin: 4
                        Layout.rightMargin: 4
                        color: Theme.border
                    }

                    ToolbarButton {
                        iconName: "sidebar"
                        tip: qsTr("切换左侧边栏")
                        disabled: !projectManager.hasProject
                        active: window.isSidebarShown
                        onClicked: window.setSidebarVisible(!window.sidebarVisible)
                    }

                    ToolbarButton {
                        iconName: "panel"
                        tip: qsTr("切换底部面板")
                        disabled: !projectManager.hasProject
                        active: window.isBottomShown
                        onClicked: window.setBottomPanelVisible(!window.bottomPanelVisible)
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
        // 2. 中部主体区域：活动栏 + 可拖拽分栏（左项目视图 | 右标签编辑区 + 右下日志区）
        // ---------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // 2.1 最左侧活动栏 (Activity Bar)
            Rectangle {
                Layout.preferredWidth: 48
                Layout.fillHeight: true
                color: Theme.activityBarBg

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 6
                    anchors.bottomMargin: 8
                    spacing: 4

                    Repeater {
                        model: ["explorer", "search", "debug"]

                        delegate: Item {
                            id: actItem
                            required property int index
                            required property string modelData
                            readonly property bool isSelected: window.isSidebarShown && window.activeActivityIndex === index

                            Layout.fillWidth: true
                            Layout.preferredHeight: 42
                            opacity: projectManager.hasProject ? 1.0 : 0.45

                            Rectangle {
                                visible: actItem.isSelected
                                width: 2.5
                                height: 22
                                radius: 1.5
                                anchors.left: parent.left
                                anchors.leftMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                color: Theme.accent
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: 34
                                height: 34
                                radius: 7
                                color: actItem.isSelected
                                       ? Theme.accentSoft
                                       : (projectManager.hasProject && actMouse.containsMouse ? Theme.hoverBg : "transparent")

                                LineIcon {
                                    anchors.centerIn: parent
                                    implicitWidth: 18
                                    implicitHeight: 18
                                    name: actItem.modelData
                                    iconColor: actItem.isSelected ? Theme.accent : Theme.textSecondary
                                }
                            }

                            ToolTip.visible: actMouse.containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: projectManager.hasProject ? window.activityTips[actItem.index] : qsTr("请先打开或新建项目")

                            MouseArea {
                                id: actMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: projectManager.hasProject ? Qt.PointingHandCursor : Qt.ArrowCursor
                                onClicked: {
                                    if (!projectManager.hasProject)
                                        return
                                    if (window.activeActivityIndex === actItem.index && window.sidebarVisible) {
                                        window.setSidebarVisible(false)
                                    } else {
                                        window.activeActivityIndex = actItem.index
                                        window.setSidebarVisible(true)
                                        if (actItem.index === 1) {
                                            globalSearchSidebar.focusSearchInput()
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    // 左下角：主题切换按钮
                    Item {
                        id: themeBtnContainer
                        Layout.fillWidth: true
                        Layout.preferredHeight: 38

                        Rectangle {
                            anchors.centerIn: parent
                            width: 34
                            height: 34
                            radius: 7
                            color: themePopupMenu.visible
                                   ? Theme.accentSoft
                                   : (themeBtnMouse.containsMouse ? Theme.hoverBg : "transparent")

                            Image {
                                anchors.centerIn: parent
                                width: 19
                                height: 19
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                mipmap: true
                                source: {
                                    if (themePopupMenu.visible)
                                        return Theme.isDark
                                               ? "qrc:/qt/qml/TraceBay/assets/icon_theme_accent_dark.png"
                                               : "qrc:/qt/qml/TraceBay/assets/icon_theme_accent_light.png"
                                    return Theme.isDark
                                           ? "qrc:/qt/qml/TraceBay/assets/icon_theme_dark.png"
                                           : "qrc:/qt/qml/TraceBay/assets/icon_theme_light.png"
                                }
                            }
                        }

                        ToolTip.visible: themeBtnMouse.containsMouse && !themePopupMenu.visible
                        ToolTip.delay: 350
                        ToolTip.text: qsTr("切换颜色主题 (⇧⌘T)")

                        MouseArea {
                            id: themeBtnMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: themePopupMenu.popup(themeBtnContainer, themeBtnContainer.width + 4, -24)
                        }
                    }

                    // 左下角：设置按钮（打开设置中心）
                    Item {
                        id: settingsBtnContainer
                        Layout.fillWidth: true
                        Layout.preferredHeight: 38

                        Rectangle {
                            anchors.centerIn: parent
                            width: 34
                            height: 34
                            radius: 7
                            color: settingsDialog.visible
                                   ? Theme.accentSoft
                                   : (settingsMouse.containsMouse ? Theme.hoverBg : "transparent")

                            Image {
                                anchors.centerIn: parent
                                width: 19
                                height: 19
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                                mipmap: true
                                source: {
                                    if (settingsDialog.visible)
                                        return Theme.isDark
                                               ? "qrc:/qt/qml/TraceBay/assets/icon_settings_accent_dark.png"
                                               : "qrc:/qt/qml/TraceBay/assets/icon_settings_accent_light.png"
                                    return Theme.isDark
                                           ? "qrc:/qt/qml/TraceBay/assets/icon_settings_dark.png"
                                           : "qrc:/qt/qml/TraceBay/assets/icon_settings_light.png"
                                }
                            }
                        }

                        ToolTip.visible: settingsMouse.containsMouse
                        ToolTip.delay: 350
                        ToolTip.text: qsTr("设置 (⌘,)")

                        MouseArea {
                            id: settingsMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: settingsDialog.openAtCategory(0)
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

            // 2.2 主工作区：左侧边栏 + 右侧编辑/日志区（自定义高精度可拖拽分割线，拖至过窄/过矮自动隐藏并可由右上角恢复）
            Item {
                id: workspaceArea
                Layout.fillWidth: true
                Layout.fillHeight: true

                readonly property real effectiveSidebarWidth: window.isSidebarShown
                    ? Math.max(1, Math.min(window.sidebarWidth, Math.max(120, width - 260)))
                    : 0

                // -------------------------------------------------------------
                // 左栏：项目视图 / 全局搜索 / 调试面板 (Sidebar)
                // -------------------------------------------------------------
                Rectangle {
                    id: sidebarPane
                    visible: window.isSidebarShown
                    anchors.left: parent.left
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: workspaceArea.effectiveSidebarWidth
                    color: Theme.sidebarBg
                    clip: true
                    opacity: window.sidebarCollapsePreview ? 0.45 : 1.0

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        // 侧边栏标题头
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            color: "transparent"

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 8

                                Text {
                                    text: window.activityTitles[window.activeActivityIndex]
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: Theme.textSecondary
                                    Layout.fillWidth: true
                                }

                                ToolbarButton {
                                    visible: window.activeActivityIndex === 0 && projectManager.hasProject
                                    iconName: "plus"
                                    tip: qsTr("新建驱动 (创建至 Drivers 并自动同步 CMake)")
                                    onClicked: createDriverDialog.openDialog()
                                }

                                ToolbarButton {
                                    visible: window.activeActivityIndex === 0 && projectManager.hasProject
                                    iconName: "collapseAll"
                                    tip: qsTr("折叠所有目录")
                                    onClicked: projectManager.collapseAll()
                                }

                                ToolbarButton {
                                    visible: window.activeActivityIndex === 0 && projectManager.hasProject
                                    iconName: "refresh"
                                    tip: qsTr("刷新项目目录")
                                    onClicked: projectManager.refresh()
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

                        // 已打开项目时的根目录条（仿 VS Code 侧边栏折叠头）
                        Rectangle {
                            visible: window.activeActivityIndex === 0 && projectManager.hasProject
                            Layout.fillWidth: true
                            Layout.preferredHeight: 28
                            color: Theme.sidebarSectionBg

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 12
                                anchors.rightMargin: 10
                                spacing: 6

                                LineIcon {
                                    name: "chevronDown"
                                    implicitWidth: 11
                                    implicitHeight: 11
                                    iconColor: Theme.textSecondary
                                }

                                Text {
                                    text: projectManager.projectName.toUpperCase()
                                    font.pixelSize: 11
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

                        // 情况 B：项目视图 - 真实文件系统目录树（支持右键菜单）
                        Item {
                            visible: window.activeActivityIndex === 0 && projectManager.hasProject
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            // 空白区域右键菜单（作用于项目根目录）
                            MouseArea {
                                anchors.fill: parent
                                acceptedButtons: Qt.RightButton
                                onClicked: window.openTreeContextMenu(true, projectManager.rootPath, "", projectManager.projectName, true)
                            }

                            ListView {
                                id: projectTreeView
                                anchors.fill: parent
                                topMargin: 4
                                bottomMargin: 10
                                clip: true
                                model: projectManager

                                ScrollBar.vertical: ScrollBar {
                                    policy: ScrollBar.AsNeeded
                                }

                                delegate: Item {
                                    id: treeRow
                                    required property int index
                                    required property string name
                                    required property string path
                                    required property string relativePath
                                    required property bool isDir
                                    required property int depth
                                    required property bool expanded

                                    readonly property bool isSelected: window.selectedTreePath === path

                                    width: projectTreeView.width
                                    height: 27

                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.leftMargin: 6
                                        anchors.rightMargin: 6
                                        radius: 5
                                        color: treeRow.isSelected
                                               ? Theme.activeItemBg
                                               : (rowMouse.containsMouse ? Theme.hoverBg : "transparent")
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10 + treeRow.depth * 14
                                        anchors.rightMargin: 10
                                        spacing: 5

                                        Item {
                                            Layout.preferredWidth: 12
                                            Layout.preferredHeight: 12

                                            LineIcon {
                                                visible: treeRow.isDir
                                                anchors.centerIn: parent
                                                name: treeRow.expanded ? "chevronDown" : "chevronRight"
                                                implicitWidth: 11
                                                implicitHeight: 11
                                                iconColor: Theme.textMuted
                                            }
                                        }

                                        LineIcon {
                                            name: treeRow.isDir ? (treeRow.expanded ? "folderOpen" : "folder") : "file"
                                            implicitWidth: 14
                                            implicitHeight: 14
                                            iconColor: treeRow.isDir
                                                       ? Theme.folderColor
                                                       : window.fileIconColor(treeRow.name, treeRow.isSelected)
                                        }

                                        Text {
                                            text: treeRow.name
                                            font.pixelSize: 13
                                            color: treeRow.isSelected ? Theme.accent : Theme.textPrimary
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }

                                    MouseArea {
                                        id: rowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: function(mouse) {
                                            window.selectedTreePath = treeRow.path
                                            if (mouse.button === Qt.RightButton) {
                                                window.openTreeContextMenu(false, treeRow.path, treeRow.relativePath, treeRow.name, treeRow.isDir)
                                                return
                                            }
                                            if (treeRow.isDir) {
                                                projectManager.toggleExpand(treeRow.index)
                                            }
                                        }
                                        onDoubleClicked: function(mouse) {
                                            if (mouse.button === Qt.LeftButton && !treeRow.isDir) {
                                                window.openFileTab(treeRow.name, treeRow.path, treeRow.relativePath)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // 情况 C：全局搜索面板（快速搜索项目文件与代码内容）
                        GlobalSearchSidebar {
                            id: globalSearchSidebar
                            visible: window.activeActivityIndex === 1
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            projectManager: projectManager
                            monoFont: Theme.monoFont
                            onOpenFileRequested: function(name, path, relativePath) {
                                window.openFileTab(name, path, relativePath)
                            }
                            onOpenLocationRequested: function(filePath, line) {
                                window.navigateToFileLine(filePath, line)
                            }
                        }

                        // 情况 D：OpenOCD 调试面板（寄存器 / 局部变量 / 调用栈 / 断点）
                        DebugSidebar {
                            visible: window.activeActivityIndex === 2
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            debugManager: debugManager
                            hasProject: projectManager.hasProject
                            monoFont: Theme.monoFont
                            onStartDebugRequested: window.triggerStartDebug()
                            onJumpToLocation: function(filePath, line) {
                                window.navigateToFileLine(filePath, line)
                            }
                        }
                    }
                }

                // -------------------------------------------------------------
                // 右栏：上下分栏（右上标签编辑区 + 右下日志输出区，自定义高精度拖拽与自动隐藏）
                // -------------------------------------------------------------
                Item {
                    id: rightArea
                    anchors.left: parent.left
                    anchors.leftMargin: window.isSidebarShown ? (workspaceArea.effectiveSidebarWidth + 1) : 0
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom

                    readonly property real effectiveBottomHeight: window.isBottomShown
                        ? Math.max(1, Math.min(window.bottomPanelHeight, Math.max(90, height - 140)))
                        : 0

                    // ---------------------------------------------------------
                    // 右上：标签页与文件内容显示区 (Editor Group)
                    // ---------------------------------------------------------
                    Rectangle {
                        id: editorGroup
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: window.isBottomShown ? (rightArea.effectiveBottomHeight + 1) : 0
                        color: Theme.editorBg

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 0

                            // 标签栏 (Tabs Bar)
                            Rectangle {
                                visible: openTabsModel.count > 0
                                Layout.fillWidth: true
                                Layout.preferredHeight: 36
                                color: Theme.tabBarBg

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: Theme.border
                                }

                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 0

                                    ListView {
                                        id: tabListView
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        orientation: ListView.Horizontal
                                        clip: true
                                        model: openTabsModel

                                        delegate: Rectangle {
                                            id: tabItem
                                            required property int index
                                            required property string title
                                            required property string path
                                            required property bool modified

                                            readonly property bool isCurrent: index === window.activeTabIndex

                                            height: tabListView.height
                                            width: Math.max(124, tabRow.implicitWidth + 24)
                                            color: isCurrent
                                                   ? Theme.tabActiveBg
                                                   : (tabMouse.containsMouse ? Theme.hoverBg : "transparent")

                                            Rectangle {
                                                visible: tabItem.isCurrent
                                                anchors.top: parent.top
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                height: 2
                                                color: Theme.accent
                                            }

                                            Rectangle {
                                                anchors.top: parent.top
                                                anchors.bottom: parent.bottom
                                                anchors.right: parent.right
                                                width: 1
                                                color: Theme.border
                                            }

                                            Rectangle {
                                                visible: !tabItem.isCurrent
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                height: 1
                                                color: Theme.border
                                            }

                                            MouseArea {
                                                id: tabMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: window.activeTabIndex = tabItem.index
                                            }

                                            RowLayout {
                                                id: tabRow
                                                anchors.centerIn: parent
                                                spacing: 7

                                                LineIcon {
                                                    name: "file"
                                                    implicitWidth: 13
                                                    implicitHeight: 13
                                                    iconColor: window.fileIconColor(tabItem.title, tabItem.isCurrent)
                                                }

                                                Text {
                                                    text: tabItem.title
                                                    font.pixelSize: 12
                                                    font.weight: tabItem.isCurrent ? Font.Medium : Font.Normal
                                                    color: tabItem.isCurrent ? Theme.textPrimary : Theme.textSecondary
                                                }

                                                // 未保存圆点 / 关闭按钮
                                                Rectangle {
                                                    Layout.preferredWidth: 18
                                                    Layout.preferredHeight: 18
                                                    radius: 4
                                                    color: closeMouse.containsMouse ? Theme.hoverBg : "transparent"

                                                    Rectangle {
                                                        visible: tabItem.modified && !closeMouse.containsMouse && !tabMouse.containsMouse
                                                        anchors.centerIn: parent
                                                        width: 7
                                                        height: 7
                                                        radius: 3.5
                                                        color: Theme.accent
                                                    }

                                                    LineIcon {
                                                        visible: !tabItem.modified || closeMouse.containsMouse || tabMouse.containsMouse
                                                        anchors.centerIn: parent
                                                        name: "close"
                                                        implicitWidth: 10
                                                        implicitHeight: 10
                                                        iconColor: Theme.textSecondary
                                                        opacity: tabItem.isCurrent || tabMouse.containsMouse || closeMouse.containsMouse ? 1.0 : 0.0
                                                    }

                                                    MouseArea {
                                                        id: closeMouse
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        onClicked: window.closeFileTab(tabItem.index)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // 面包屑路径条 (Breadcrumbs)
                            Rectangle {
                                visible: window.hasActiveTab
                                Layout.fillWidth: true
                                Layout.preferredHeight: 24
                                color: Theme.editorBg

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.leftMargin: 16
                                    anchors.right: parent.right
                                    anchors.rightMargin: 16
                                    elide: Text.ElideMiddle
                                    text: window.hasActiveTab
                                          ? (projectManager.projectName + "  ›  "
                                             + window.activeTabRelativePath.replace(/\//g, "  ›  "))
                                          : ""
                                    font.pixelSize: 11
                                    color: Theme.textMuted
                                }

                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    height: 1
                                    color: Theme.borderSubtle
                                }
                            }

                            // 外部修改冲突提示条（仅当已打开文件存在未保存修改且外部变更时显示）
                            Rectangle {
                                visible: window.hasActiveTab && window.activeTabOk && window.activeTabExternalState.length > 0
                                Layout.fillWidth: true
                                Layout.preferredHeight: 32
                                color: Theme.warningSoft

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 14
                                    anchors.rightMargin: 12
                                    spacing: 10

                                    Text {
                                        text: window.activeTabExternalState === "deleted"
                                              ? qsTr("该文件已在外部被删除或移动，按 ⌘S 可重新保存当前内容。")
                                              : qsTr("该文件已在外部被修改，当前标签页有未保存的更改。")
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                        color: Theme.warning
                                        elide: Text.ElideRight
                                        Layout.fillWidth: true
                                    }

                                    Rectangle {
                                        visible: window.activeTabExternalState === "modified"
                                        Layout.preferredWidth: reloadExtTxt.implicitWidth + 16
                                        Layout.preferredHeight: 22
                                        radius: 4
                                        color: reloadExtMouse.containsMouse ? Theme.accentHover : Theme.accent

                                        Text {
                                            id: reloadExtTxt
                                            anchors.centerIn: parent
                                            text: qsTr("重新加载外部版本")
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            color: "#FFFFFF"
                                        }

                                        MouseArea {
                                            id: reloadExtMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: window.reloadActiveTabFromDisk()
                                        }
                                    }

                                    Rectangle {
                                        Layout.preferredWidth: keepLocalTxt.implicitWidth + 14
                                        Layout.preferredHeight: 22
                                        radius: 4
                                        color: keepLocalMouse.containsMouse ? Theme.buttonHoverBg : Theme.buttonBg
                                        border.width: 1
                                        border.color: Theme.borderStrong

                                        Text {
                                            id: keepLocalTxt
                                            anchors.centerIn: parent
                                            text: window.activeTabExternalState === "deleted" ? qsTr("知道了") : qsTr("保留本地修改")
                                            font.pixelSize: 11
                                            color: Theme.textPrimary
                                        }

                                        MouseArea {
                                            id: keepLocalMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: window.dismissActiveTabExternalNotice()
                                        }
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

                            // 主编辑内容区域：未打开标签页时显示欢迎页，打开文本文件时显示带行号的内容视图
                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true

                                // 1) 空态欢迎页（无打开标签页）
                                Column {
                                    visible: !window.hasActiveTab
                                    anchors.centerIn: parent
                                    spacing: 12

                                    Image {
                                        visible: !projectManager.hasProject
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: 64
                                        height: 64
                                        source: "qrc:/qt/qml/TraceBay/assets/AppIconTight.png"
                                        fillMode: Image.PreserveAspectFit
                                        smooth: true
                                        mipmap: true
                                    }

                                    Rectangle {
                                        visible: projectManager.hasProject
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: 48
                                        height: 48
                                        radius: 12
                                        color: Theme.accentSoft

                                        LineIcon {
                                            anchors.centerIn: parent
                                            name: projectManager.hasProject ? "explorer" : "folderOpen"
                                            implicitWidth: 24
                                            implicitHeight: 24
                                            iconColor: Theme.accent
                                        }
                                    }

                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: projectManager.hasProject ? projectManager.projectName : qsTr("TraceBay")
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                        color: Theme.textPrimary
                                    }

                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: projectManager.hasProject
                                              ? qsTr("双击左侧项目目录中的文件（如 main.c）即可在此查看与编辑")
                                              : qsTr("基于模板新建 STM32 工程（⌘N），或直接打开 STM32CubeMX / CMake 工程（⌘O）")
                                        font.pixelSize: 13
                                        color: Theme.textMuted
                                    }

                                    Row {
                                        visible: !projectManager.hasProject
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        topPadding: 6
                                        spacing: 10

                                        Rectangle {
                                            width: 112
                                            height: 32
                                            radius: 6
                                            color: welcomeNewMouse.containsMouse ? Theme.accentHover : Theme.accent

                                            Text {
                                                anchors.centerIn: parent
                                                text: qsTr("新建项目")
                                                font.pixelSize: 12
                                                font.weight: Font.Medium
                                                color: "#FFFFFF"
                                            }

                                            MouseArea {
                                                id: welcomeNewMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: newProjectDialog.openWizard()
                                            }
                                        }

                                        Rectangle {
                                            width: 112
                                            height: 32
                                            radius: 6
                                            color: welcomeOpenMouse.containsMouse ? Theme.buttonHoverBg : Theme.buttonBg
                                            border.width: 1
                                            border.color: Theme.borderStrong

                                            Text {
                                                anchors.centerIn: parent
                                                text: qsTr("打开项目")
                                                font.pixelSize: 12
                                                font.weight: Font.Medium
                                                color: Theme.textPrimary
                                            }

                                            MouseArea {
                                                id: welcomeOpenMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: folderDialog.open()
                                            }
                                        }
                                    }

                                    // 欢迎页：最近打开的 3 个项目
                                    Column {
                                        visible: !projectManager.hasProject && projectManager.recentProjects.length > 0
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        topPadding: 14
                                        width: 340
                                        spacing: 6

                                        Row {
                                            width: parent.width
                                            spacing: 6

                                            Text {
                                                text: qsTr("最近打开的项目")
                                                font.pixelSize: 11
                                                font.weight: Font.DemiBold
                                                color: Theme.textMuted
                                            }
                                        }

                                        Repeater {
                                            model: projectManager.recentProjects

                                            delegate: Rectangle {
                                                id: welcomeRecentRow
                                                required property var modelData
                                                width: parent ? parent.width : 340
                                                height: 36
                                                radius: 6
                                                color: welcomeRecMouse.containsMouse ? Theme.hoverBg : Theme.surfaceCard
                                                border.width: 1
                                                border.color: welcomeRecMouse.containsMouse ? Theme.accentBorder : Theme.borderSubtle

                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 10
                                                    anchors.rightMargin: 10
                                                    spacing: 8

                                                    LineIcon {
                                                        name: "folder"
                                                        implicitWidth: 14
                                                        implicitHeight: 14
                                                        iconColor: Theme.folderColor
                                                    }

                                                    Text {
                                                        text: welcomeRecentRow.modelData.name
                                                        font.pixelSize: 12
                                                        font.weight: Font.Medium
                                                        color: welcomeRecMouse.containsMouse ? Theme.accent : Theme.textPrimary
                                                        elide: Text.ElideRight
                                                    }

                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: welcomeRecentRow.modelData.displayPath
                                                        font.pixelSize: 11
                                                        color: Theme.textMuted
                                                        elide: Text.ElideMiddle
                                                        horizontalAlignment: Text.AlignRight
                                                    }
                                                }

                                                MouseArea {
                                                    id: welcomeRecMouse
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    onClicked: window.openProjectFolder(welcomeRecentRow.modelData.path)
                                                }
                                            }
                                        }
                                    }
                                }

                                // 2) 文件读取受限 / 二进制文件提示页
                                Column {
                                    visible: window.hasActiveTab && !window.activeTabOk
                                    anchors.centerIn: parent
                                    spacing: 10

                                    Rectangle {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: 44
                                        height: 44
                                        radius: 10
                                        color: Theme.hoverBg

                                        LineIcon {
                                            anchors.centerIn: parent
                                            name: "file"
                                            implicitWidth: 20
                                            implicitHeight: 20
                                            iconColor: Theme.textSecondary
                                        }
                                    }

                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: window.hasActiveTab ? window.activeTabTitle : ""
                                        font.pixelSize: 15
                                        font.weight: Font.DemiBold
                                        color: Theme.textPrimary
                                    }

                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: window.hasActiveTab ? window.activeTabError : ""
                                        font.pixelSize: 13
                                        color: Theme.textSecondary
                                    }
                                }

                                // 3) 真实代码编辑器（语法高亮 + 自动补全 + 括号匹配 + 智能缩进 + 断点与调试执行行）
                                CodeEditor {
                                    id: codeEditor
                                    visible: window.hasActiveTab && window.activeTabOk
                                    anchors.fill: parent
                                    projectRoot: projectManager.rootPath
                                    breakpointLines: (window.bpRevision >= 0 && filePath.length > 0)
                                                     ? debugManager.breakpointsForFile(filePath)
                                                     : []
                                    debugCurrentLine: (debugManager.active && debugManager.paused && debugManager.currentFile === filePath)
                                                      ? debugManager.currentLine
                                                      : -1
                                    diagnostics: (AppSettings.liveDiagnostics && diagnosticsManager.checkedFilePath === filePath)
                                                 ? diagnosticsManager.diagnostics
                                                 : []
                                    onDocumentEdited: function(path, content, lineCount) {
                                        window.applyEditorEdit(path, content, lineCount)
                                    }
                                    onSaveRequested: window.saveCurrentTab()
                                    onBreakpointToggled: function(path, line) {
                                        debugManager.toggleBreakpoint(path, line)
                                    }
                                    onNavigateToDefinition: function(filePath, line) {
                                        window.navigateToFileLine(filePath, line)
                                    }
                                    onDisassembleSymbolRequested: function(symbolName) {
                                        window.openDisassemblyForProject(symbolName)
                                    }
                                    onStatusHint: function(message) {
                                        window.appendBuildLog("[GoTo] " + message)
                                    }
                                }
                            }
                        }
                    }

                    // ---------------------------------------------------------
                    // 右下：日志与终端面板 (Bottom Panel)
                    // ---------------------------------------------------------
                    Rectangle {
                        id: bottomPanel
                        visible: window.isBottomShown
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: rightArea.effectiveBottomHeight
                        color: Theme.panelBg
                        clip: true
                        opacity: window.bottomCollapsePreview ? 0.45 : 1.0

                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 0

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 34
                                color: Theme.panelHeaderBg

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12
                                    anchors.rightMargin: 10
                                    spacing: 18

                                    Repeater {
                                        model: [
                                            qsTr("构建输出"),
                                            qsTr("OpenOCD 日志"),
                                            qsTr("调试控制台"),
                                            qsTr("问题 (") + (diagnosticsManager.diagnostics.length > 0 ? diagnosticsManager.diagnostics.length : buildManager.problemCount) + ")",
                                            qsTr("终端")
                                        ]

                                        delegate: Item {
                                            id: panelTab
                                            required property int index
                                            required property string modelData
                                            readonly property bool isCurrent: index === window.activeBottomTabIndex

                                            Layout.fillHeight: true
                                            implicitWidth: panelTabText.implicitWidth + 4

                                            Text {
                                                id: panelTabText
                                                anchors.centerIn: parent
                                                text: panelTab.modelData
                                                font.pixelSize: 12
                                                font.weight: panelTab.isCurrent ? Font.DemiBold : Font.Normal
                                                color: panelTab.isCurrent ? Theme.textPrimary : Theme.textSecondary
                                            }

                                            Rectangle {
                                                visible: panelTab.isCurrent
                                                anchors.left: parent.left
                                                anchors.right: parent.right
                                                anchors.bottom: parent.bottom
                                                height: 2
                                                color: Theme.accent
                                            }

                                            MouseArea {
                                                anchors.fill: parent
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: window.activeBottomTabIndex = panelTab.index
                                            }
                                        }
                                    }

                                    Item { Layout.fillWidth: true }

                                    Text {
                                        visible: window.activeBottomTabIndex === 4 && terminalWidget.running
                                        text: (terminalWidget.terminalTitle.length > 0 ? terminalWidget.terminalTitle : "zsh")
                                              + "  ·  " + terminalWidget.cols + "×" + terminalWidget.rows
                                        font.family: Theme.monoFont
                                        font.pixelSize: 11
                                        color: Theme.textMuted
                                        elide: Text.ElideMiddle
                                        Layout.maximumWidth: 260
                                    }

                                    ToolbarButton {
                                        visible: window.activeBottomTabIndex === 4
                                        text: qsTr("定位项目")
                                        tip: qsTr("在终端中切换到当前项目根目录")
                                        onClicked: {
                                            terminalWidget.changeDirectory(projectManager.rootPath)
                                            terminalWidget.forceActiveFocus()
                                        }
                                    }

                                    ToolbarButton {
                                        visible: window.activeBottomTabIndex === 4
                                        text: qsTr("清屏")
                                        tip: qsTr("清空终端内容 (⌘K)")
                                        onClicked: {
                                            terminalWidget.clearTerminal()
                                            terminalWidget.forceActiveFocus()
                                        }
                                    }

                                    ToolbarButton {
                                        visible: window.activeBottomTabIndex === 4
                                        text: qsTr("重启")
                                        tip: qsTr("重新启动终端会话")
                                        onClicked: {
                                            terminalWidget.restartShell(projectManager.rootPath)
                                            terminalWidget.forceActiveFocus()
                                        }
                                    }

                                    ToolbarButton {
                                        visible: window.activeBottomTabIndex <= 2
                                        text: qsTr("清空")
                                        onClicked: {
                                            if (window.activeBottomTabIndex === 0)
                                                buildManager.clearBuildLog()
                                            else if (window.activeBottomTabIndex === 1)
                                                buildManager.clearOpenocdLog()
                                            else
                                                debugManager.clearDebugLog()
                                        }
                                    }

                                    ToolbarButton {
                                        iconName: "close"
                                        onClicked: window.setBottomPanelVisible(false)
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

                            // 日志文本视图（构建输出 / OpenOCD / 调试控制台）
                            ScrollView {
                                visible: window.activeBottomTabIndex <= 2
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true

                                TextArea {
                                    id: bottomLogArea
                                    readOnly: true
                                    selectByMouse: true
                                    wrapMode: TextEdit.Wrap
                                    background: null
                                    leftPadding: 14
                                    rightPadding: 14
                                    topPadding: 10
                                    bottomPadding: 10
                                    font.family: Theme.monoFont
                                    font.pixelSize: 12
                                    color: Theme.textSecondary
                                    text: {
                                        if (window.activeBottomTabIndex === 0)
                                            return buildManager.buildLog
                                        if (window.activeBottomTabIndex === 1)
                                            return buildManager.openocdLog
                                        return debugManager.debugLog
                                    }
                                    onTextChanged: cursorPosition = length
                                }
                            }

                            // 实时问题列表视图（支持点击直接跳转定位错误/警告行，同时兼容构建日志问题）
                            Flickable {
                                id: problemsFlick
                                visible: window.activeBottomTabIndex === 3
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                contentWidth: width
                                contentHeight: problemsCol.implicitHeight + 16
                                boundsBehavior: Flickable.StopAtBounds

                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                ColumnLayout {
                                    id: problemsCol
                                    width: problemsFlick.width
                                    spacing: 0

                                    // 无任何问题时的空态提示
                                    Item {
                                        visible: diagnosticsManager.diagnostics.length === 0 && buildManager.problemsLog.length === 0
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 68

                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left
                                            anchors.leftMargin: 16
                                            text: diagnosticsManager.checking
                                                  ? qsTr("正在使用 arm-none-eabi-gcc 实时检查当前文件...")
                                                  : qsTr("当前文件未检测到语法或编译错误。")
                                            font.pixelSize: 12
                                            color: Theme.textMuted
                                        }
                                    }

                                    // 实时编译器诊断行（点击直接跳转到代码行）
                                    Repeater {
                                        model: diagnosticsManager.diagnostics

                                        delegate: Rectangle {
                                            id: probRow
                                            required property var modelData
                                            readonly property bool isWarn: modelData.severity === "warning"
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 28
                                            color: probRowMouse.containsMouse ? Theme.hoverBg : "transparent"

                                            RowLayout {
                                                anchors.fill: parent
                                                anchors.leftMargin: 14
                                                anchors.rightMargin: 14
                                                spacing: 8

                                                Rectangle {
                                                    Layout.preferredWidth: probBadgeTxt.implicitWidth + 10
                                                    Layout.preferredHeight: 16
                                                    radius: 3
                                                    color: probRow.isWarn ? Theme.warningSoft : Theme.dangerSoft

                                                    Text {
                                                        id: probBadgeTxt
                                                        anchors.centerIn: parent
                                                        text: probRow.isWarn ? qsTr("警告") : qsTr("错误")
                                                        font.pixelSize: 10
                                                        font.weight: Font.DemiBold
                                                        color: probRow.isWarn ? Theme.warning : Theme.danger
                                                    }
                                                }

                                                Text {
                                                    Layout.fillWidth: true
                                                    text: probRow.modelData.message
                                                    font.family: Theme.monoFont
                                                    font.pixelSize: 11
                                                    color: Theme.textPrimary
                                                    elide: Text.ElideRight
                                                }

                                                Text {
                                                    text: probRow.modelData.fileName + ":" + probRow.modelData.line + ":" + probRow.modelData.column
                                                    font.family: Theme.monoFont
                                                    font.pixelSize: 11
                                                    color: Theme.textMuted
                                                }
                                            }

                                            MouseArea {
                                                id: probRowMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                onClicked: window.navigateToFileLine(probRow.modelData.filePath, probRow.modelData.line)
                                            }
                                        }
                                    }

                                    // 最近一次完整构建的错误/警告输出（当存在构建诊断时附在下方）
                                    TextArea {
                                        visible: buildManager.problemsLog.length > 0
                                        Layout.fillWidth: true
                                        readOnly: true
                                        selectByMouse: true
                                        wrapMode: TextEdit.Wrap
                                        background: null
                                        leftPadding: 14
                                        rightPadding: 14
                                        topPadding: 8
                                        bottomPadding: 8
                                        font.family: Theme.monoFont
                                        font.pixelSize: 11
                                        color: Theme.textSecondary
                                        text: (diagnosticsManager.diagnostics.length > 0 ? qsTr("── 最近构建诊断 ──\n") : "") + buildManager.problemsLog
                                    }
                                }
                            }

                            // 系统集成终端视图（PTY + libvterm 完整 VT100/xterm 仿真）
                            Item {
                                id: terminalPane
                                visible: window.activeBottomTabIndex === 4
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true

                                TerminalWidget {
                                    id: terminalWidget
                                    anchors.fill: parent
                                    darkMode: Theme.isDark
                                    fontFamily: AppSettings.editorFontFamily
                                    fontSize: Math.max(11, AppSettings.editorFontSize - 1)
                                    toolchainManager: toolchainManager
                                    onContextMenuRequested: function(mx, my) {
                                        terminalContextMenu.popup(mx, my)
                                    }
                                }

                                // 轻量历史回看滚动条指示器
                                Rectangle {
                                    visible: terminalWidget.scrollbackCount > 0
                                    anchors.right: parent.right
                                    anchors.rightMargin: 3
                                    width: 6
                                    radius: 3
                                    color: Theme.isDark ? "#5A5A5A" : "#B8BFC7"
                                    opacity: terminalWidget.scrollOffset > 0 ? 0.85 : 0.45
                                    readonly property int totalLines: terminalWidget.scrollbackCount + terminalWidget.rows
                                    readonly property real trackH: Math.max(20, parent.height - 8)
                                    height: Math.max(24, trackH * (terminalWidget.rows / Math.max(1, totalLines)))
                                    y: 4 + (trackH - height) * (1.0 - terminalWidget.scrollOffset / Math.max(1, terminalWidget.scrollbackCount))
                                }

                                // 向上翻看历史时显示“回到底部”快捷胶囊
                                Rectangle {
                                    visible: terminalWidget.scrollOffset > 0
                                    anchors.right: parent.right
                                    anchors.rightMargin: 16
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 10
                                    width: scrollBottomTxt.implicitWidth + 16
                                    height: 24
                                    radius: 12
                                    color: scrollBottomMouse.containsMouse ? Theme.accentHover : Theme.accent

                                    Text {
                                        id: scrollBottomTxt
                                        anchors.centerIn: parent
                                        text: qsTr("回到底部 ↓")
                                        font.pixelSize: 11
                                        font.weight: Font.Medium
                                        color: "#FFFFFF"
                                    }

                                    MouseArea {
                                        id: scrollBottomMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            terminalWidget.scrollToBottom()
                                            terminalWidget.forceActiveFocus()
                                        }
                                    }
                                }

                                // 终端右键菜单
                                Menu {
                                    id: terminalContextMenu
                                    width: 196
                                    padding: 4

                                    background: Rectangle {
                                        color: Theme.popupBg
                                        radius: 8
                                        border.width: 1
                                        border.color: Theme.borderStrong
                                    }

                                    MenuItem {
                                        id: termCopyItem
                                        text: qsTr("复制                   ⌘C")
                                        enabled: terminalWidget.hasSelection
                                        implicitHeight: 28
                                        onTriggered: {
                                            terminalWidget.copySelection()
                                            terminalWidget.forceActiveFocus()
                                        }
                                        contentItem: Text {
                                            leftPadding: 10; rightPadding: 10
                                            verticalAlignment: Text.AlignVCenter
                                            text: termCopyItem.text
                                            font.pixelSize: 12
                                            color: !termCopyItem.enabled ? Theme.textMuted : Theme.textPrimary
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: termCopyItem.highlighted && termCopyItem.enabled ? Theme.activeItemBg : "transparent"
                                        }
                                    }

                                    MenuItem {
                                        id: termPasteItem
                                        text: qsTr("粘贴                   ⌘V")
                                        implicitHeight: 28
                                        onTriggered: {
                                            terminalWidget.pasteClipboard()
                                            terminalWidget.forceActiveFocus()
                                        }
                                        contentItem: Text {
                                            leftPadding: 10; rightPadding: 10
                                            verticalAlignment: Text.AlignVCenter
                                            text: termPasteItem.text
                                            font.pixelSize: 12
                                            color: Theme.textPrimary
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: termPasteItem.highlighted ? Theme.activeItemBg : "transparent"
                                        }
                                    }

                                    MenuItem {
                                        id: termSelectAllItem
                                        text: qsTr("全选                   ⌘A")
                                        implicitHeight: 28
                                        onTriggered: {
                                            terminalWidget.selectAll()
                                            terminalWidget.forceActiveFocus()
                                        }
                                        contentItem: Text {
                                            leftPadding: 10; rightPadding: 10
                                            verticalAlignment: Text.AlignVCenter
                                            text: termSelectAllItem.text
                                            font.pixelSize: 12
                                            color: Theme.textPrimary
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: termSelectAllItem.highlighted ? Theme.activeItemBg : "transparent"
                                        }
                                    }

                                    MenuSeparator {
                                        padding: 4
                                        contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle }
                                    }

                                    MenuItem {
                                        id: termClearItem
                                        text: qsTr("清屏                   ⌘K")
                                        implicitHeight: 28
                                        onTriggered: {
                                            terminalWidget.clearTerminal()
                                            terminalWidget.forceActiveFocus()
                                        }
                                        contentItem: Text {
                                            leftPadding: 10; rightPadding: 10
                                            verticalAlignment: Text.AlignVCenter
                                            text: termClearItem.text
                                            font.pixelSize: 12
                                            color: Theme.textPrimary
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: termClearItem.highlighted ? Theme.activeItemBg : "transparent"
                                        }
                                    }

                                    MenuItem {
                                        id: termCdItem
                                        text: qsTr("定位到项目目录")
                                        implicitHeight: 28
                                        onTriggered: {
                                            terminalWidget.changeDirectory(projectManager.rootPath)
                                            terminalWidget.forceActiveFocus()
                                        }
                                        contentItem: Text {
                                            leftPadding: 10; rightPadding: 10
                                            verticalAlignment: Text.AlignVCenter
                                            text: termCdItem.text
                                            font.pixelSize: 12
                                            color: Theme.textPrimary
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: termCdItem.highlighted ? Theme.activeItemBg : "transparent"
                                        }
                                    }

                                    MenuItem {
                                        id: termRestartItem
                                        text: qsTr("重启终端")
                                        implicitHeight: 28
                                        onTriggered: {
                                            terminalWidget.restartShell(projectManager.rootPath)
                                            terminalWidget.forceActiveFocus()
                                        }
                                        contentItem: Text {
                                            leftPadding: 10; rightPadding: 10
                                            verticalAlignment: Text.AlignVCenter
                                            text: termRestartItem.text
                                            font.pixelSize: 12
                                            color: Theme.textPrimary
                                        }
                                        background: Rectangle {
                                            radius: 5
                                            color: termRestartItem.highlighted ? Theme.activeItemBg : "transparent"
                                        }
                                    }
                                }
                            }

                            // GDB 控制台命令输入条（仅调试模式下在“调试控制台”页显示）
                            Rectangle {
                                visible: window.activeBottomTabIndex === 2 && debugManager.active
                                Layout.fillWidth: true
                                Layout.preferredHeight: 30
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
                                    anchors.rightMargin: 10
                                    spacing: 6

                                    Text {
                                        text: "(gdb)"
                                        font.family: Theme.monoFont
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        color: Theme.accent
                                    }

                                    TextField {
                                        id: gdbConsoleInput
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        font.family: Theme.monoFont
                                        font.pixelSize: 12
                                        color: Theme.textPrimary
                                        placeholderTextColor: Theme.textMuted
                                        placeholderText: qsTr("输入 GDB 命令，如 info reg / x/8wx 0x20000000 / monitor reset halt")
                                        background: null
                                        selectByMouse: true
                                        onAccepted: {
                                            if (text.trim().length > 0) {
                                                debugManager.sendGdbConsoleCommand(text)
                                                text = ""
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // 上下拖拽分割线（编辑区 ↔ 底部日志区，9px 命中热区，双击重置）
                    Item {
                        id: bottomSash
                        visible: window.isBottomShown
                        z: 50
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: rightArea.height - rightArea.effectiveBottomHeight - 5
                        height: 9

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            height: (bottomSashMouse.containsMouse || bottomSashMouse.pressed) ? 3 : 1
                            color: (bottomSashMouse.containsMouse || bottomSashMouse.pressed) ? Theme.accent : Theme.border
                        }

                        MouseArea {
                            id: bottomSashMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.SplitVCursor
                            preventStealing: true

                            property real startY: 0
                            property real startH: 200
                            property real lastRawH: 200

                            onPressed: function(mouse) {
                                let pt = bottomSashMouse.mapToItem(rightArea, mouse.x, mouse.y)
                                startY = pt.y
                                startH = rightArea.effectiveBottomHeight
                                lastRawH = startH
                                window.bottomCollapsePreview = false
                            }

                            onPositionChanged: function(mouse) {
                                if (!pressed)
                                    return
                                let pt = bottomSashMouse.mapToItem(rightArea, mouse.x, mouse.y)
                                let maxH = Math.max(160, rightArea.height - 140)
                                let rawH = Math.min(maxH, startH + (startY - pt.y))
                                lastRawH = rawH

                                if (rawH < 52) {
                                    window.bottomCollapsePreview = false
                                    window.setBottomPanelVisible(false)
                                    return
                                }
                                if (rawH < 100) {
                                    window.bottomCollapsePreview = true
                                    window.bottomPanelHeight = rawH
                                } else {
                                    window.bottomCollapsePreview = false
                                    window.bottomPanelHeight = rawH
                                    window.savedBottomHeight = rawH
                                }
                            }

                            onReleased: {
                                let shouldCollapse = window.bottomCollapsePreview || lastRawH < 100
                                window.bottomCollapsePreview = false
                                if (shouldCollapse && window.bottomPanelVisible) {
                                    window.setBottomPanelVisible(false)
                                }
                            }

                            onCanceled: window.bottomCollapsePreview = false

                            onDoubleClicked: {
                                window.bottomCollapsePreview = false
                                window.bottomPanelHeight = 200
                                window.savedBottomHeight = 200
                            }
                        }
                    }
                }

                // 左右拖拽分割线（左侧项目栏 ↔ 右侧编辑区，9px 命中热区，双击重置）
                Item {
                    id: sidebarSash
                    visible: window.isSidebarShown
                    z: 50
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    x: workspaceArea.effectiveSidebarWidth - 4
                    width: 9

                    Rectangle {
                        anchors.top: parent.top
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: (sidebarSashMouse.containsMouse || sidebarSashMouse.pressed) ? 3 : 1
                        color: (sidebarSashMouse.containsMouse || sidebarSashMouse.pressed) ? Theme.accent : Theme.border
                    }

                    MouseArea {
                        id: sidebarSashMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.SplitHCursor
                        preventStealing: true

                        property real startX: 0
                        property real startW: 260
                        property real lastRawW: 260

                        onPressed: function(mouse) {
                            let pt = sidebarSashMouse.mapToItem(workspaceArea, mouse.x, mouse.y)
                            startX = pt.x
                            startW = workspaceArea.effectiveSidebarWidth
                            lastRawW = startW
                            window.sidebarCollapsePreview = false
                        }

                        onPositionChanged: function(mouse) {
                            if (!pressed)
                                return
                            let pt = sidebarSashMouse.mapToItem(workspaceArea, mouse.x, mouse.y)
                            let maxW = Math.max(240, workspaceArea.width - 260)
                            let rawW = Math.min(maxW, startW + (pt.x - startX))
                            lastRawW = rawW

                            if (rawW < 70) {
                                window.sidebarCollapsePreview = false
                                window.setSidebarVisible(false)
                                return
                            }
                            if (rawW < 140) {
                                window.sidebarCollapsePreview = true
                                window.sidebarWidth = rawW
                            } else {
                                window.sidebarCollapsePreview = false
                                window.sidebarWidth = rawW
                                window.savedSidebarWidth = rawW
                            }
                        }

                        onReleased: {
                            let shouldCollapse = window.sidebarCollapsePreview || lastRawW < 140
                            window.sidebarCollapsePreview = false
                            if (shouldCollapse && window.sidebarVisible) {
                                window.setSidebarVisible(false)
                            }
                        }

                        onCanceled: window.sidebarCollapsePreview = false

                        onDoubleClicked: {
                            window.sidebarCollapsePreview = false
                            window.sidebarWidth = 260
                            window.savedSidebarWidth = 260
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------------------------
        // 3. 底部状态栏 (Status Bar：项目信息 + 工具链状态灯 + 编辑器元信息)
        // ---------------------------------------------------------------------
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            color: Theme.statusBarBg

            Rectangle {
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1
                color: Theme.border
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 0
                anchors.rightMargin: 10
                spacing: 10

                Rectangle {
                    id: presetBadge
                    Layout.fillHeight: true
                    Layout.preferredWidth: Math.max(106, presetBadgeText.implicitWidth + 18)
                    color: (projectManager.hasProject && buildManager.availablePresets.length > 1 && presetMouse.containsMouse)
                           ? Theme.accentHover
                           : Theme.accent

                    Text {
                        id: presetBadgeText
                        anchors.centerIn: parent
                        text: {
                            if (!projectManager.hasProject)
                                return qsTr("未打开项目")
                            let suffix = buildManager.availablePresets.length > 1 ? " ▾" : ""
                            return "CMake: " + buildManager.activePreset + suffix
                        }
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: "#FFFFFF"
                    }

                    ToolTip.visible: presetMouse.containsMouse && projectManager.hasProject && buildManager.availablePresets.length > 1
                    ToolTip.delay: 300
                    ToolTip.text: qsTr("点击切换构建配置（") + buildManager.availablePresets.join(" / ") + qsTr("）")

                    MouseArea {
                        id: presetMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: projectManager.hasProject && buildManager.availablePresets.length > 1 && !buildManager.busy
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: buildManager.cyclePreset()
                    }
                }

                Text {
                    text: projectManager.hasProject ? projectManager.rootPath : qsTr("等待打开 STM32CubeMX (CMake) 工程目录")
                    font.pixelSize: 11
                    color: Theme.textSecondary
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                    Layout.minimumWidth: 60
                }

                // 工具链状态灯条（brew / cmake / gcc / openocd / stlink，点击弹出详情与配置窗口）
                RowLayout {
                    spacing: 4

                    Repeater {
                        model: toolchainManager

                        delegate: Rectangle {
                            id: toolChip
                            required property string toolId
                            required property string label
                            required property string displayName
                            required property bool installed
                            required property bool checking
                            required property bool installing
                            required property string versionSummary

                            Layout.preferredHeight: 20
                            Layout.preferredWidth: chipRow.implicitWidth + 12
                            radius: 4
                            color: chipMouse.containsMouse ? Theme.hoverBg : "transparent"

                            RowLayout {
                                id: chipRow
                                anchors.centerIn: parent
                                spacing: 5

                                Text {
                                    text: toolChip.label
                                    font.family: Theme.monoFont
                                    font.pixelSize: 11
                                    color: Theme.textPrimary
                                }

                                // 状态灯（绿=已安装，红=未安装，橙=检测/安装中）
                                Rectangle {
                                    Layout.preferredWidth: 8
                                    Layout.preferredHeight: 8
                                    radius: 4
                                    color: toolChip.checking || toolChip.installing
                                           ? Theme.warning
                                           : (toolChip.installed ? Theme.success : Theme.danger)
                                }
                            }

                            ToolTip.visible: chipMouse.containsMouse
                            ToolTip.delay: 350
                            ToolTip.text: {
                                if (toolChip.installing)
                                    return toolChip.displayName + qsTr("：正在安装...")
                                if (toolChip.checking)
                                    return toolChip.displayName + qsTr("：检测中...")
                                if (toolChip.installed)
                                    return toolChip.displayName + qsTr("：已安装（") + toolChip.versionSummary + qsTr("）— 点击查看详情")
                                return toolChip.displayName + qsTr("：未检测到 — 点击配置路径或安装")
                            }

                            MouseArea {
                                id: chipMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: toolchainDialog.openForTool(toolChip.toolId)
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 12
                    color: Theme.border
                }

                // 实时编译检查错误/警告状态徽章（点击直接打开“问题”面板）
                Rectangle {
                    visible: AppSettings.liveDiagnostics && window.hasActiveTab && window.activeTabOk && codeEditor.languageLabel === "C / C++"
                    Layout.preferredHeight: 18
                    Layout.preferredWidth: liveDiagRow.implicitWidth + 10
                    radius: 4
                    color: liveDiagMouse.containsMouse ? Theme.hoverBg : "transparent"

                    RowLayout {
                        id: liveDiagRow
                        anchors.centerIn: parent
                        spacing: 6

                        Text {
                            visible: diagnosticsManager.checking
                            text: qsTr("检查中...")
                            font.pixelSize: 11
                            color: Theme.textMuted
                        }

                        Text {
                            visible: !diagnosticsManager.checking
                            text: "⊗ " + diagnosticsManager.errorCount
                            font.pixelSize: 11
                            font.weight: diagnosticsManager.errorCount > 0 ? Font.DemiBold : Font.Normal
                            color: diagnosticsManager.errorCount > 0 ? Theme.danger : Theme.textMuted
                        }

                        Text {
                            visible: !diagnosticsManager.checking
                            text: "⚠ " + diagnosticsManager.warningCount
                            font.pixelSize: 11
                            font.weight: diagnosticsManager.warningCount > 0 ? Font.DemiBold : Font.Normal
                            color: diagnosticsManager.warningCount > 0 ? Theme.warning : Theme.textMuted
                        }
                    }

                    MouseArea {
                        id: liveDiagMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            window.setBottomPanelVisible(true)
                            window.activeBottomTabIndex = 3
                        }
                    }
                }

                Text {
                    visible: window.hasActiveTab && window.activeTabOk
                    text: qsTr("行 ") + codeEditor.cursorLine + qsTr(", 列 ") + codeEditor.cursorColumn
                    font.pixelSize: 11
                    color: Theme.textSecondary
                }

                Text {
                    visible: window.hasActiveTab && window.activeTabOk
                    text: codeEditor.languageLabel
                    font.pixelSize: 11
                    font.weight: Font.Medium
                    color: Theme.accent
                }

                Text {
                    text: window.hasActiveTab ? window.activeTabEncoding : "UTF-8"
                    font.pixelSize: 11
                    color: Theme.textMuted
                }

                Text {
                    text: window.hasActiveTab ? window.activeTabEol : "LF"
                    font.pixelSize: 11
                    color: Theme.textMuted
                }
            }
        }
    }
}
