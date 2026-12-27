pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic

Item {
    id: root

    property string filePath: ""
    property string fileName: ""
    property string projectRoot: ""
    property string monoFont: AppSettings.editorFontFamily
    property int fontSize: AppSettings.editorFontSize
    property int tabSize: AppSettings.tabSize
    property bool wordWrap: AppSettings.editorWordWrap
    property bool autoCloseBrackets: AppSettings.autoCloseBrackets
    property bool autoCompleteEnabled: AppSettings.autoComplete
    property bool showLineNumbers: AppSettings.showLineNumbers
    property bool highlightCurrentLine: AppSettings.highlightCurrentLine
    property var breakpointLines: []
    property int debugCurrentLine: -1
    property var diagnostics: []

    readonly property string languageLabel: engine.languageLabel
    readonly property int cursorLine: cursorMeta.line
    readonly property int cursorColumn: cursorMeta.column
    readonly property int lineCount: codeArea.lineCount

    signal documentEdited(string path, string content, int lineCount)
    signal saveRequested()
    signal breakpointToggled(string path, int line)
    signal navigateToDefinition(string filePath, int line)
    signal disassembleSymbolRequested(string symbolName)
    signal statusHint(string message)

    property bool _loading: false
    property string _lastKnownText: ""
    property int _loadSeq: 0
    property int _pendingJumpLine: -1
    property bool _hasPendingViewState: false
    property real _pendingScrollX: 0
    property real _pendingScrollY: 0
    property int _pendingCursorPos: 0
    property bool _needsVisualRefresh: false
    property int caretActivityTick: 0
    property bool linkModifierDown: false
    property int contextPos: 0
    property int contextLine: 1
    property var cursorMeta: ({ line: 1, column: 1, lineStart: 0, lineEnd: 0 })
    property var bracketMatch: ({ found: false, matched: false, pos1: -1, pos2: -1 })
    property var completionItems: []
    property int completionIndex: 0
    property bool completionOpen: false
    property var signatureInfo: ({ found: false, name: "", returnType: "", parameters: [], activeParameter: 0, openParenPos: -1, brief: "", sourceLocation: "", isMacro: false })
    property bool signatureOpen: false
    property int _sigDismissedOpenPos: -1
    property var hoveredDiagnostics: []
    property rect hoverDiagRect: Qt.rect(0, 0, 0, 0)

    onDiagnosticsChanged: {
        hoveredDiagnostics = []
    }

    function updateHoveredDiagnostics(mouseX, mouseY) {
        if (!diagnostics || diagnostics.length === 0 || filePath.length === 0 || completionOpen) {
            if (hoveredDiagnostics.length > 0)
                hoveredDiagnostics = []
            return
        }
        let pos = codeArea.positionAt(mouseX, mouseY)
        let lineInfo = engine.lineColumnAt(codeArea.text, pos)
        let lineNum = lineInfo.line
        let hits = []
        let firstRect = Qt.rect(0, 0, 0, 0)

        for (let i = 0; i < diagnostics.length; ++i) {
            let d = diagnostics[i]
            if (d.line !== lineNum)
                continue
            let s = d.startOffset
            let e = Math.max(d.endOffset, s + 1)
            if (pos >= Math.max(0, s - 1) && pos <= e + 2) {
                if (hits.length === 0)
                    firstRect = codeArea.positionToRectangle(s)
                hits.push(d)
            }
        }
        // Fallback: if cursor is on the same line right over an EOL squiggle
        if (hits.length === 0) {
            for (let j = 0; j < diagnostics.length; ++j) {
                let d2 = diagnostics[j]
                if (d2.line === lineNum && d2.endOffset <= d2.startOffset) {
                    let rEnd = codeArea.positionToRectangle(d2.startOffset)
                    if (mouseX >= rEnd.x - 6 && mouseX <= rEnd.x + 22 && mouseY >= rEnd.y && mouseY <= rEnd.y + Math.max(18, rEnd.height)) {
                        if (hits.length === 0)
                            firstRect = rEnd
                        hits.push(d2)
                    }
                }
            }
        }

        if (hits.length > 0) {
            hoverDiagRect = firstRect
            hoveredDiagnostics = hits
        } else if (hoveredDiagnostics.length > 0) {
            hoveredDiagnostics = []
        }
    }

    onFileNameChanged: {
        if (!_loading && engine.fileName !== fileName) {
            engine.fileName = fileName
        }
    }

    onVisibleChanged: {
        if (visible && filePath.length > 0 && _needsVisualRefresh) {
            scheduleVisualRefresh(_loadSeq)
        }
    }

    function scheduleVisualRefresh(seq) {
        Qt.callLater(function() {
            flushVisualRefresh(seq)
        })
    }

    function currentViewState() {
        if (filePath.length === 0)
            return ({ valid: false, path: "", scrollX: 0, scrollY: 0, cursorPos: 0 })
        if (_hasPendingViewState) {
            return ({
                valid: true,
                path: filePath,
                scrollX: _pendingScrollX,
                scrollY: _pendingScrollY,
                cursorPos: _pendingCursorPos
            })
        }
        return ({
            valid: true,
            path: filePath,
            scrollX: Math.max(0, flick.contentX),
            scrollY: Math.max(0, flick.contentY),
            cursorPos: Math.max(0, codeArea.cursorPosition)
        })
    }

    function flushVisualRefresh(seq) {
        if (seq !== _loadSeq || filePath.length === 0)
            return
        if (!root.visible || flick.width <= 0 || flick.height <= 0) {
            _needsVisualRefresh = true
            return
        }
        _needsVisualRefresh = false

        let prevLoading = _loading
        _loading = true
        engine.refreshDocumentView()
        codeArea.update()
        flick.cancelFlick()
        if (_pendingJumpLine > 0) {
            let lineToJump = _pendingJumpLine
            _pendingJumpLine = -1
            _hasPendingViewState = false
            let offset = lineStartOffset(lineToJump)
            codeArea.cursorPosition = offset
            let r = codeArea.positionToRectangle(offset)
            let maxY = Math.max(0, flick.contentHeight - flick.height)
            flick.contentY = Math.max(0, Math.min(maxY, r.y - flick.height * 0.35))
            flick.contentX = 0
        } else if (_hasPendingViewState) {
            let targetCursor = Math.max(0, Math.min(codeArea.text.length, _pendingCursorPos))
            let targetX = _pendingScrollX
            let targetY = _pendingScrollY
            _hasPendingViewState = false
            codeArea.cursorPosition = targetCursor
            let maxX = Math.max(0, flick.contentWidth - flick.width)
            let maxY = Math.max(0, flick.contentHeight - flick.height)
            flick.contentX = Math.max(0, Math.min(maxX, targetX))
            flick.contentY = Math.max(0, Math.min(maxY, targetY))
        } else {
            flick.contentX = 0
            flick.contentY = 0
        }
        _loading = prevLoading
        refreshCursorState(false)
        codeArea.forceActiveFocus()
    }

    function loadDocument(path, name, content, viewState) {
        _loading = true
        _loadSeq += 1
        let seq = _loadSeq
        _pendingJumpLine = -1
        _needsVisualRefresh = true
        completionOpen = false
        signatureOpen = false
        _sigDismissedOpenPos = -1

        let hasSaved = Boolean(viewState && viewState.hasViewState)
        _hasPendingViewState = hasSaved
        _pendingScrollX = hasSaved ? Math.max(0, Number(viewState.scrollX) || 0) : 0
        _pendingScrollY = hasSaved ? Math.max(0, Number(viewState.scrollY) || 0) : 0
        _pendingCursorPos = hasSaved ? Math.max(0, Number(viewState.cursorPos) || 0) : 0

        flick.cancelFlick()
        flick.contentX = 0
        flick.contentY = 0

        filePath = path
        fileName = name
        engine.prepareForFile(name)

        _lastKnownText = content
        codeArea.text = content
        let targetCursor = Math.max(0, Math.min(codeArea.text.length, _pendingCursorPos))
        codeArea.cursorPosition = targetCursor
        if (hasSaved) {
            let maxX = Math.max(0, flick.contentWidth - flick.width)
            let maxY = Math.max(0, flick.contentHeight - flick.height)
            flick.contentX = Math.max(0, Math.min(maxX, _pendingScrollX))
            flick.contentY = Math.max(0, Math.min(maxY, _pendingScrollY))
        } else {
            flick.contentX = 0
            flick.contentY = 0
        }

        _loading = false
        refreshCursorState(false)
        if (root.visible)
            codeArea.forceActiveFocus()
        scheduleVisualRefresh(seq)
    }

    function clearDocument() {
        _loading = true
        _loadSeq += 1
        _pendingJumpLine = -1
        _hasPendingViewState = false
        _pendingScrollX = 0
        _pendingScrollY = 0
        _pendingCursorPos = 0
        _needsVisualRefresh = false
        completionOpen = false
        signatureOpen = false
        _sigDismissedOpenPos = -1
        flick.cancelFlick()
        filePath = ""
        fileName = ""
        _lastKnownText = ""
        engine.prepareForFile("")
        codeArea.text = ""
        flick.contentX = 0
        flick.contentY = 0
        _loading = false
        refreshCursorState(false)
    }

    function focusEditor() {
        codeArea.forceActiveFocus()
    }

    function invalidateProjectCaches() {
        engine.invalidateProjectCaches()
    }

    function syncOpenBuffer(path, content) {
        engine.updateOpenBuffer(path, content)
    }

    function removeOpenBuffer(path) {
        engine.removeOpenBuffer(path)
    }

    function clearOpenBuffers() {
        engine.clearOpenBuffers()
    }

    function lineStartOffset(lineNumber) {
        if (lineNumber <= 1)
            return 0
        let txt = codeArea.text
        let line = 1
        for (let i = 0; i < txt.length; ++i) {
            if (txt[i] === '\n') {
                line++
                if (line === lineNumber)
                    return i + 1
            }
        }
        return txt.length
    }

    function lineRect(lineNumber) {
        if (lineNumber <= 0)
            return Qt.rect(0, -100, 0, 0)
        let offset = lineStartOffset(lineNumber)
        return codeArea.positionToRectangle(offset)
    }

    function jumpToLine(lineNumber) {
        if (lineNumber <= 0 || filePath.length === 0)
            return
        _hasPendingViewState = false
        _pendingJumpLine = lineNumber
        let seq = _loadSeq
        let offset = lineStartOffset(lineNumber)
        codeArea.cursorPosition = offset
        let r = codeArea.positionToRectangle(offset)
        let maxY = Math.max(0, flick.contentHeight - flick.height)
        flick.contentY = Math.max(0, Math.min(maxY, r.y - flick.height * 0.35))
        refreshCursorState()
        scheduleVisualRefresh(seq)
    }

    function identifierAt(pos) {
        let txt = codeArea.text
        if (!txt || txt.length === 0)
            return ""
        let idx = Math.max(0, Math.min(pos, txt.length - 1))
        if (idx > 0 && !/[A-Za-z0-9_]/.test(txt[idx]) && /[A-Za-z0-9_]/.test(txt[idx - 1]))
            idx -= 1
        if (!/[A-Za-z0-9_]/.test(txt[idx]))
            return ""
        let start = idx
        while (start > 0 && /[A-Za-z0-9_]/.test(txt[start - 1]))
            start--
        let end = idx + 1
        while (end < txt.length && /[A-Za-z0-9_]/.test(txt[end]))
            end++
        return txt.substring(start, end)
    }

    function goToDefinitionAt(pos) {
        if (filePath.length === 0)
            return
        let res = engine.resolveSymbolAt(codeArea.text, pos, root.filePath, root.projectRoot)
        if (res.found) {
            if (res.filePath === root.filePath) {
                jumpToLine(res.line)
                codeArea.forceActiveFocus()
            } else {
                root.navigateToDefinition(res.filePath, res.line)
            }
        } else if (res.error && res.error.length > 0) {
            root.statusHint(res.error)
        }
    }

    function buildLineNumbers(count) {
        let total = Math.max(1, count)
        let lines = []
        for (let i = 1; i <= total; ++i)
            lines.push(i)
        return lines.join("\n")
    }

    function escapeHtml(s) {
        if (!s)
            return ""
        return String(s)
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;")
    }

    function formattedSignatureHtml() {
        if (!signatureInfo || !signatureInfo.found)
            return ""
        let retColor = Theme.isDark ? "#569CD6" : "#0000FF"
        let fnColor = Theme.isDark ? "#DCDCAA" : "#795E26"
        let activeColor = Theme.isDark ? "#4FC1FF" : "#0066CC"
        let paramColor = Theme.isDark ? "#CCCCCC" : "#57606A"
        let punctColor = Theme.isDark ? "#8A8A8A" : "#6E7781"

        let html = ""
        if (signatureInfo.returnType && signatureInfo.returnType.length > 0) {
            html += "<span style='color:" + retColor + "'>" + escapeHtml(signatureInfo.returnType) + "</span> "
        }
        html += "<span style='color:" + fnColor + ";font-weight:600'>" + escapeHtml(signatureInfo.name) + "</span>"
        html += "<span style='color:" + punctColor + "'>(</span>"

        let params = signatureInfo.parameters ? signatureInfo.parameters : []
        let activeIdx = signatureInfo.activeParameter >= 0 ? signatureInfo.activeParameter : 0
        if (params.length > 0) {
            let effectiveIdx = activeIdx
            if (effectiveIdx >= params.length && params[params.length - 1].indexOf("...") >= 0) {
                effectiveIdx = params.length - 1
            }
            for (let i = 0; i < params.length; ++i) {
                if (i > 0)
                    html += "<span style='color:" + punctColor + "'>, </span>"
                let isVoidOnly = (params.length === 1 && params[0] === "void")
                if (!isVoidOnly && i === effectiveIdx) {
                    html += "<span style='color:" + activeColor + ";font-weight:700;text-decoration:underline'>"
                            + escapeHtml(params[i]) + "</span>"
                } else {
                    html += "<span style='color:" + paramColor + "'>" + escapeHtml(params[i]) + "</span>"
                }
            }
        }
        html += "<span style='color:" + punctColor + "'>)</span>"
        return html
    }

    function updateSignatureHelp(forceTrigger) {
        if (_loading || filePath.length === 0 || !codeArea.activeFocus) {
            signatureOpen = false
            return
        }
        let info = engine.signatureHelpAt(codeArea.text, codeArea.cursorPosition, root.filePath, root.projectRoot)
        if (info && info.found) {
            if (!forceTrigger && info.openParenPos === _sigDismissedOpenPos) {
                signatureOpen = false
                return
            }
            if (forceTrigger)
                _sigDismissedOpenPos = -1
            signatureInfo = info
            signatureOpen = true
        } else {
            signatureOpen = false
            _sigDismissedOpenPos = -1
        }
    }

    function refreshCursorState(scrollToCursor) {
        if (_loading)
            return
        cursorMeta = engine.lineColumnAt(codeArea.text, codeArea.cursorPosition)
        bracketMatch = engine.findMatchingBracket(codeArea.text, codeArea.cursorPosition)
        caretActivityTick += 1
        if (scrollToCursor !== false)
            ensureCursorVisible()
        updateSignatureHelp(false)
    }

    function ensureCursorVisible() {
        if (!codeArea.activeFocus)
            return
        let r = codeArea.positionToRectangle(codeArea.cursorPosition)
        let topPad = 24
        let bottomPad = 36
        if (r.y < flick.contentY + topPad) {
            flick.contentY = Math.max(0, r.y - topPad)
        } else if (r.y + r.height > flick.contentY + flick.height - bottomPad) {
            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, r.y + r.height - flick.height + bottomPad))
        }
        let caretX = lineGutter.width + r.x
        if (caretX < flick.contentX + lineGutter.width + 20) {
            flick.contentX = Math.max(0, r.x - 20)
        } else if (caretX > flick.contentX + flick.width - 40) {
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, caretX - flick.width + 40))
        }
    }

    function triggerCompletions(forceTrigger) {
        if (_loading || filePath.length === 0) {
            completionOpen = false
            return
        }
        let list = engine.completionsFor(codeArea.text, codeArea.cursorPosition, root.projectRoot, forceTrigger, root.filePath)
        if (list.length > 0) {
            completionItems = list
            completionIndex = 0
            completionOpen = true
        } else {
            completionOpen = false
        }
    }

    function acceptCompletion(index) {
        if (!completionOpen || index < 0 || index >= completionItems.length)
            return
        let item = completionItems[index]
        let info = engine.prefixInfo(codeArea.text, codeArea.cursorPosition)
        let start = info.start
        let end = info.end
        let insertText = item.insertText
        let offset = item.cursorOffset ? item.cursorOffset : 0

        codeArea.remove(start, end)
        codeArea.insert(start, insertText)
        codeArea.cursorPosition = Math.max(0, Math.min(codeArea.text.length, start + insertText.length + offset))
        completionOpen = false
        codeArea.forceActiveFocus()
        if (insertText === "#include \"\"" || insertText === "#include <>") {
            if (root.autoCompleteEnabled)
                triggerCompletions(false)
        } else {
            updateSignatureHelp(true)
        }
    }

    function toggleLineComment() {
        let info = engine.lineColumnAt(codeArea.text, codeArea.cursorPosition)
        let lineText = codeArea.text.substring(info.lineStart, info.lineEnd)
        let prefix = (engine.language === "cmake") ? "# " : "// "
        let trimPrefix = (engine.language === "cmake") ? "#" : "//"

        let leadingLen = 0
        while (leadingLen < lineText.length && (lineText[leadingLen] === ' ' || lineText[leadingLen] === '\t'))
            leadingLen++

        let indent = lineText.substring(0, leadingLen)
        let rest = lineText.substring(leadingLen)
        let newLine = ""
        let delta = 0

        if (rest.startsWith(prefix)) {
            newLine = indent + rest.substring(prefix.length)
            delta = -prefix.length
        } else if (rest.startsWith(trimPrefix)) {
            newLine = indent + rest.substring(trimPrefix.length)
            delta = -trimPrefix.length
        } else {
            newLine = indent + prefix + rest
            delta = prefix.length
        }

        let oldPos = codeArea.cursorPosition
        codeArea.remove(info.lineStart, info.lineEnd)
        codeArea.insert(info.lineStart, newLine)
        codeArea.cursorPosition = Math.max(info.lineStart, oldPos + delta)
    }

    function handleSmartEnter() {
        if (codeArea.selectionStart !== codeArea.selectionEnd) {
            codeArea.remove(codeArea.selectionStart, codeArea.selectionEnd)
        }
        let pos = codeArea.cursorPosition
        let txt = codeArea.text
        let info = engine.lineColumnAt(txt, pos)
        let lineText = txt.substring(info.lineStart, pos)

        let indent = ""
        for (let i = 0; i < lineText.length; ++i) {
            if (lineText[i] === ' ' || lineText[i] === '\t')
                indent += lineText[i]
            else
                break
        }

        let prevChar = pos > 0 ? txt[pos - 1] : ""
        let nextChar = pos < txt.length ? txt[pos] : ""

        let spaces = " ".repeat(Math.max(2, root.tabSize))
        if (prevChar === '{' && nextChar === '}') {
            let inserted = "\n" + indent + spaces + "\n" + indent
            codeArea.insert(pos, inserted)
            codeArea.cursorPosition = pos + 1 + indent.length + spaces.length
            return
        }

        let trimmedLine = lineText.trim()
        let extra = (trimmedLine.endsWith("{") || trimmedLine.endsWith("(")) ? spaces : ""
        let inserted = "\n" + indent + extra
        codeArea.insert(pos, inserted)
        codeArea.cursorPosition = pos + inserted.length
    }

    function handleSmartTab(unindent) {
        let pos = codeArea.cursorPosition
        let txt = codeArea.text
        let spaces = " ".repeat(Math.max(2, root.tabSize))
        if (!unindent) {
            if (codeArea.selectionStart !== codeArea.selectionEnd) {
                codeArea.remove(codeArea.selectionStart, codeArea.selectionEnd)
                pos = codeArea.cursorPosition
            }
            codeArea.insert(pos, spaces)
            return
        }
        let info = engine.lineColumnAt(txt, pos)
        let lineText = txt.substring(info.lineStart, info.lineEnd)
        let removeCount = 0
        while (removeCount < root.tabSize && removeCount < lineText.length && lineText[removeCount] === ' ')
            removeCount++
        if (removeCount === 0 && lineText.length > 0 && lineText[0] === '\t')
            removeCount = 1
        if (removeCount > 0) {
            codeArea.remove(info.lineStart, info.lineStart + removeCount)
            codeArea.cursorPosition = Math.max(info.lineStart, pos - removeCount)
        }
    }

    function handleSmartBackspace() {
        if (codeArea.selectionStart !== codeArea.selectionEnd)
            return false
        let pos = codeArea.cursorPosition
        let txt = codeArea.text
        if (pos <= 0 || pos >= txt.length)
            return false
        let prev = txt[pos - 1]
        let next = txt[pos]
        if ((prev === '(' && next === ')')
            || (prev === '{' && next === '}')
            || (prev === '[' && next === ']')
            || (prev === '"' && next === '"')
            || (prev === '\'' && next === '\'')) {
            codeArea.remove(pos - 1, pos + 1)
            codeArea.cursorPosition = pos - 1
            return true
        }
        return false
    }

    function handleAutoPair(ch) {
        if (!root.autoCloseBrackets)
            return false
        let pairs = { "(": ")", "{": "}", "[": "]", "\"": "\"", "'": "'" }
        let closers = ")]}\""
        let pos = codeArea.cursorPosition
        let txt = codeArea.text
        let next = pos < txt.length ? txt[pos] : ""

        // Wrap selected text in brackets/quotes if there is a selection
        if (codeArea.selectionStart !== codeArea.selectionEnd && pairs[ch]) {
            let s = codeArea.selectionStart
            let e = codeArea.selectionEnd
            let selected = txt.substring(s, e)
            codeArea.remove(s, e)
            codeArea.insert(s, ch + selected + pairs[ch])
            codeArea.select(s + 1, e + 1)
            return true
        }

        // Skip over already-present closing character
        if ((closers.indexOf(ch) >= 0 || ch === '\'') && next === ch) {
            codeArea.cursorPosition = pos + 1
            return true
        }

        if (pairs[ch]) {
            // Avoid auto-pairing quotes right after an identifier character
            let prev = pos > 0 ? txt[pos - 1] : ""
            if ((ch === '"' || ch === '\'') && /[A-Za-z0-9_]/.test(prev))
                return false
            codeArea.insert(pos, ch + pairs[ch])
            codeArea.cursorPosition = pos + 1
            return true
        }
        return false
    }

    function kindBadgeColor(kind) {
        if (Theme.isDark) {
            if (kind === "F") return "#DCDCAA"
            if (kind === "H") return "#C586C0"
            if (kind === "K") return "#C586C0"
            if (kind === "T") return "#4EC9B0"
            if (kind === "M") return "#4FC1FF"
            if (kind === "C") return "#E3B341"
            if (kind === "S") return "#3FB950"
            return "#9D9D9D"
        }
        if (kind === "F") return "#795E26"
        if (kind === "H") return "#8250DF"
        if (kind === "K") return "#AF00DB"
        if (kind === "T") return "#267F99"
        if (kind === "M") return "#0070C1"
        if (kind === "C") return "#B45309"
        if (kind === "S") return "#1A7F37"
        return "#57606A"
    }

    function kindBadgeBg(kind) {
        if (Theme.isDark) {
            if (kind === "F") return "#33301D"
            if (kind === "H") return "#332238"
            if (kind === "K") return "#332238"
            if (kind === "T") return "#1A3336"
            if (kind === "M") return "#1A334D"
            if (kind === "C") return "#3D2F10"
            if (kind === "S") return "#173322"
            return "#2D2D2D"
        }
        if (kind === "F") return "#FEF7E6"
        if (kind === "H") return "#F3ECFC"
        if (kind === "K") return "#F6EBFA"
        if (kind === "T") return "#E6F4F7"
        if (kind === "M") return "#E8F1FC"
        if (kind === "C") return "#FEF3C7"
        if (kind === "S") return "#E6F4EA"
        return "#F3F4F6"
    }

    CodeEditorEngine {
        id: engine
        document: codeArea.textDocument
        darkMode: Theme.isDark
    }

    component EditorMenuItem: MenuItem {
        id: emItem
        implicitHeight: 28
        height: visible ? implicitHeight : 0

        contentItem: Text {
            leftPadding: 10
            rightPadding: 10
            verticalAlignment: Text.AlignVCenter
            text: emItem.text
            font.pixelSize: 12
            color: !emItem.enabled
                   ? Theme.textMuted
                   : (emItem.highlighted && Theme.isDark ? "#FFFFFF" : Theme.textPrimary)
        }

        background: Rectangle {
            radius: 5
            color: emItem.highlighted && emItem.enabled
                   ? Theme.activeItemBg
                   : "transparent"
        }
    }

    // 代码编辑区右键菜单（深浅色主题自适应）
    Menu {
        id: editorContextMenu
        width: 228
        padding: 4

        background: Rectangle {
            color: Theme.popupBg
            radius: 8
            border.width: 1
            border.color: Theme.borderStrong
        }

        EditorMenuItem {
            text: qsTr("转到定义 / 打开头文件    F12")
            onTriggered: root.goToDefinitionAt(root.contextPos)
        }

        EditorMenuItem {
            text: qsTr("查看此函数反汇编")
            onTriggered: root.disassembleSymbolRequested(root.identifierAt(root.contextPos))
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle }
        }

        EditorMenuItem {
            text: qsTr("撤销                      ⌘Z")
            enabled: codeArea.canUndo
            onTriggered: codeArea.undo()
        }

        EditorMenuItem {
            text: qsTr("重做                     ⇧⌘Z")
            enabled: codeArea.canRedo
            onTriggered: codeArea.redo()
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle }
        }

        EditorMenuItem {
            text: qsTr("剪切                      ⌘X")
            enabled: codeArea.selectionStart !== codeArea.selectionEnd
            onTriggered: codeArea.cut()
        }

        EditorMenuItem {
            text: qsTr("复制                      ⌘C")
            enabled: codeArea.selectionStart !== codeArea.selectionEnd
            onTriggered: codeArea.copy()
        }

        EditorMenuItem {
            text: qsTr("粘贴                      ⌘V")
            enabled: codeArea.canPaste
            onTriggered: codeArea.paste()
        }

        EditorMenuItem {
            text: qsTr("删除")
            enabled: codeArea.selectionStart !== codeArea.selectionEnd
            onTriggered: codeArea.remove(codeArea.selectionStart, codeArea.selectionEnd)
        }

        EditorMenuItem {
            text: qsTr("全选                      ⌘A")
            onTriggered: codeArea.selectAll()
        }

        MenuSeparator {
            padding: 4
            contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle }
        }

        EditorMenuItem {
            text: qsTr("切换行注释                ⌘/")
            onTriggered: root.toggleLineComment()
        }

        EditorMenuItem {
            text: qsTr("触发代码补全           ⌃Space")
            onTriggered: root.triggerCompletions(true)
        }

        EditorMenuItem {
            text: qsTr("在此行切换断点")
            onTriggered: {
                if (root.filePath.length > 0 && root.contextLine > 0)
                    root.breakpointToggled(root.filePath, root.contextLine)
            }
        }
    }

    // 编辑器主滚动容器
    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: root.wordWrap ? width : Math.max(width, lineGutter.width + codeArea.width)
        contentHeight: Math.max(height, codeArea.height)

        onWidthChanged: {
            if (width > 0 && height > 0 && root.visible && root._needsVisualRefresh)
                root.scheduleVisualRefresh(root._loadSeq)
        }
        onHeightChanged: {
            if (width > 0 && height > 0 && root.visible && root._needsVisualRefresh)
                root.scheduleVisualRefresh(root._loadSeq)
        }

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }
        ScrollBar.horizontal: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        // 确保在文本区域上默认显示 I-Beam，按住 Ctrl / Cmd 时显示手型跳转指针
        HoverHandler {
            cursorShape: root.linkModifierDown ? Qt.PointingHandCursor : Qt.IBeamCursor
        }

        // 左侧行号栏 + 断点槽（横向滚动时保持固定，点击行号左侧即可切换断点）
        Rectangle {
            id: lineGutter
            x: flick.contentX
            y: 0
            z: 5
            width: root.showLineNumbers ? Math.max(66, String(codeArea.lineCount).length * Math.ceil(root.fontSize * 0.68) + 38) : 24
            height: flick.contentHeight
            color: Theme.gutterBg

            property int hoveredLine: -1

            // 当前调试执行行行号背景
            Rectangle {
                property rect r: root.debugCurrentLine > 0 ? root.lineRect(root.debugCurrentLine) : Qt.rect(0, -100, 0, 0)
                visible: root.debugCurrentLine > 0 && root.filePath.length > 0
                x: 0
                y: r.y
                width: parent.width - 1
                height: Math.max(18, r.height)
                color: Theme.debugLineBg
            }

            // 当前光标行号背景提示条
            Rectangle {
                visible: (codeArea.activeFocus || root.filePath.length > 0) && root.debugCurrentLine !== root.cursorLine
                x: 0
                y: codeArea.cursorRectangle.y
                width: parent.width - 1
                height: Math.max(18, codeArea.cursorRectangle.height)
                color: Theme.gutterActiveBg
            }

            // 鼠标悬停时的半透明断点预览红点
            Rectangle {
                property rect r: lineGutter.hoveredLine > 0 ? root.lineRect(lineGutter.hoveredLine) : Qt.rect(0, -100, 0, 0)
                visible: lineGutter.hoveredLine > 0
                         && root.filePath.length > 0
                         && root.breakpointLines.indexOf(lineGutter.hoveredLine) < 0
                x: 7
                y: r.y + (Math.max(18, r.height) - 10) / 2
                width: 10
                height: 10
                radius: 5
                color: "#E51400"
                opacity: 0.32
            }

            // 已设置的红色断点圆点
            Repeater {
                model: root.breakpointLines

                delegate: Rectangle {
                    id: bpDot
                    required property int modelData
                    property rect r: root.lineRect(modelData)
                    visible: modelData > 0 && modelData <= codeArea.lineCount
                    x: 7
                    y: r.y + (Math.max(18, r.height) - 10) / 2
                    width: 10
                    height: 10
                    radius: 5
                    color: "#E51400"
                    border.width: 1
                    border.color: "#B91C1C"
                }
            }

            // 当前调试停止位置指示箭头
            Text {
                property rect r: root.debugCurrentLine > 0 ? root.lineRect(root.debugCurrentLine) : Qt.rect(0, -100, 0, 0)
                visible: root.debugCurrentLine > 0 && root.filePath.length > 0
                x: 6
                y: r.y + (Math.max(18, r.height) - height) / 2
                text: "▶"
                font.pixelSize: 10
                color: "#D97706"
            }

            TextEdit {
                visible: root.showLineNumbers
                anchors.fill: parent
                readOnly: true
                selectByMouse: false
                wrapMode: TextEdit.NoWrap
                horizontalAlignment: TextEdit.AlignRight
                topPadding: 12
                bottomPadding: 12
                rightPadding: 10
                font.family: root.monoFont
                font.pixelSize: root.fontSize
                color: Theme.textMuted
                text: root.buildLineNumbers(codeArea.lineCount)
            }

            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onPositionChanged: function(mouse) {
                    if (root.filePath.length === 0) {
                        lineGutter.hoveredLine = -1
                        return
                    }
                    let pos = codeArea.positionAt(16, mouse.y)
                    let line = engine.lineColumnAt(codeArea.text, pos).line
                    lineGutter.hoveredLine = (line >= 1 && line <= codeArea.lineCount) ? line : -1
                }
                onExited: lineGutter.hoveredLine = -1
                onClicked: function(mouse) {
                    if (root.filePath.length === 0)
                        return
                    let pos = codeArea.positionAt(16, mouse.y)
                    let line = engine.lineColumnAt(codeArea.text, pos).line
                    if (line >= 1 && line <= codeArea.lineCount) {
                        root.breakpointToggled(root.filePath, line)
                    }
                }
            }

            // 行号栏右侧边缘的错误/警告指示条
            Repeater {
                model: root.diagnostics

                delegate: Rectangle {
                    id: gutterDiagMark
                    required property var modelData
                    property rect r: modelData.line > 0 ? root.lineRect(modelData.line) : Qt.rect(0, -100, 0, 0)
                    visible: modelData.line > 0 && modelData.line <= codeArea.lineCount
                    x: parent.width - 4
                    y: r.y + 2
                    width: 3
                    height: Math.max(12, r.height - 4)
                    radius: 1.5
                    color: modelData.severity === "warning"
                           ? (Theme.isDark ? "#CCA700" : "#BF8803")
                           : (Theme.isDark ? "#F14C4C" : "#E51400")
                }
            }

            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 1
                color: Theme.borderSubtle
            }
        }

        // 代码编辑背景层：当前行高亮 + 调试执行行高亮 + 括号匹配高亮框
        Item {
            x: lineGutter.width
            y: 0
            z: 1
            width: codeArea.width
            height: codeArea.height

            // 当前光标行高亮背景（VS Code 风格）
            Rectangle {
                visible: root.highlightCurrentLine && root.filePath.length > 0 && root.debugCurrentLine !== root.cursorLine
                x: 0
                y: codeArea.cursorRectangle.y
                width: parent.width
                height: Math.max(18, codeArea.cursorRectangle.height)
                color: Theme.currentLineBg
            }

            // 当前调试执行行高亮条
            Rectangle {
                property rect r: root.debugCurrentLine > 0 ? root.lineRect(root.debugCurrentLine) : Qt.rect(0, -100, 0, 0)
                visible: root.debugCurrentLine > 0 && root.filePath.length > 0
                x: 0
                y: r.y
                width: parent.width
                height: Math.max(18, r.height)
                color: Theme.debugLineBg
            }

            // 括号匹配高亮 1
            Rectangle {
                property rect r: (root.bracketMatch.found && root.bracketMatch.pos1 >= 0)
                                 ? codeArea.positionToRectangle(root.bracketMatch.pos1)
                                 : Qt.rect(0, 0, 0, 0)
                visible: root.bracketMatch.found && root.bracketMatch.pos1 >= 0
                x: r.x
                y: r.y
                width: Math.max(8, r.width > 0 ? r.width : 8)
                height: Math.max(16, r.height)
                radius: 2
                color: root.bracketMatch.matched ? Theme.bracketMatchBg : Theme.bracketMismatchBg
                border.width: 1
                border.color: root.bracketMatch.matched ? Theme.bracketMatchBorder : Theme.bracketMismatchBorder
            }

            // 括号匹配高亮 2
            Rectangle {
                property rect r: (root.bracketMatch.matched && root.bracketMatch.pos2 >= 0)
                                 ? codeArea.positionToRectangle(root.bracketMatch.pos2)
                                 : Qt.rect(0, 0, 0, 0)
                visible: root.bracketMatch.matched && root.bracketMatch.pos2 >= 0
                x: r.x
                y: r.y
                width: Math.max(8, r.width > 0 ? r.width : 8)
                height: Math.max(16, r.height)
                radius: 2
                color: Theme.bracketMatchBg
                border.width: 1
                border.color: Theme.bracketMatchBorder
            }
        }

        // 主代码编辑区（TextArea + 清晰可见的闪烁光标）
        TextArea {
            id: codeArea
            x: lineGutter.width
            y: 0
            z: 2
            width: root.wordWrap
                   ? Math.max(100, flick.width - lineGutter.width)
                   : Math.max(flick.width - lineGutter.width, contentWidth + leftPadding + rightPadding + 48)
            height: Math.max(flick.height, contentHeight + topPadding + bottomPadding + 60)
            wrapMode: root.wordWrap ? TextEdit.Wrap : TextEdit.NoWrap
            textFormat: TextEdit.PlainText
            selectByMouse: true
            persistentSelection: true
            focus: true
            background: null
            topPadding: 12
            bottomPadding: 12
            leftPadding: 16
            rightPadding: 24
            font.family: root.monoFont
            font.pixelSize: root.fontSize
            color: Theme.textPrimary
            selectionColor: Theme.selectionBg
            selectedTextColor: Theme.textPrimary

            // 自定义醒目 2px 光标
            cursorDelegate: Rectangle {
                id: caretBar
                width: 2
                color: Theme.caretColor
                visible: codeArea.cursorVisible && codeArea.activeFocus

                Connections {
                    target: root
                    function onCaretActivityTickChanged() {
                        caretBlink.restart()
                    }
                }

                SequentialAnimation {
                    id: caretBlink
                    running: caretBar.visible
                    loops: Animation.Infinite
                    PropertyAction { target: caretBar; property: "opacity"; value: 1.0 }
                    PauseAnimation { duration: 520 }
                    PropertyAction { target: caretBar; property: "opacity"; value: 0.0 }
                    PauseAnimation { duration: 480 }
                }
            }

            onCursorPositionChanged: {
                if (!root._loading)
                    root.refreshCursorState()
            }

            onTextChanged: {
                if (root._loading || root.filePath.length === 0)
                    return
                if (text === root._lastKnownText)
                    return
                root._lastKnownText = text
                root.refreshCursorState()
                root.documentEdited(root.filePath, text, lineCount)
            }

            onActiveFocusChanged: {
                if (!activeFocus) {
                    root.completionOpen = false
                    root.signatureOpen = false
                    root.linkModifierDown = false
                }
            }

            // 右键菜单 + Ctrl/Cmd+点击跳转定义（普通左键透传给 TextArea 保持原生选区与双击选词）
            MouseArea {
                id: editorPointerArea
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                propagateComposedEvents: true
                cursorShape: root.linkModifierDown ? Qt.PointingHandCursor : Qt.IBeamCursor

                onPositionChanged: function(mouse) {
                    let modDown = ((mouse.modifiers & Qt.ControlModifier) !== 0)
                                  || ((mouse.modifiers & Qt.MetaModifier) !== 0)
                    if (root.linkModifierDown !== modDown)
                        root.linkModifierDown = modDown
                    root.updateHoveredDiagnostics(mouse.x, mouse.y)
                }

                onExited: {
                    root.linkModifierDown = false
                    root.hoveredDiagnostics = []
                }

                onPressed: function(mouse) {
                    root.hoveredDiagnostics = []
                    if (mouse.button === Qt.RightButton) {
                        mouse.accepted = true
                        codeArea.forceActiveFocus()
                        let clickPos = codeArea.positionAt(mouse.x, mouse.y)
                        let hasSel = (codeArea.selectionStart !== codeArea.selectionEnd)
                        if (!hasSel || clickPos < codeArea.selectionStart || clickPos > codeArea.selectionEnd) {
                            codeArea.cursorPosition = clickPos
                        }
                        root.contextPos = clickPos
                        root.contextLine = engine.lineColumnAt(codeArea.text, clickPos).line
                        editorContextMenu.popup()
                        return
                    }

                    let modDown = ((mouse.modifiers & Qt.ControlModifier) !== 0)
                                  || ((mouse.modifiers & Qt.MetaModifier) !== 0)
                    if (mouse.button === Qt.LeftButton && modDown) {
                        mouse.accepted = true
                        codeArea.forceActiveFocus()
                        let clickPos = codeArea.positionAt(mouse.x, mouse.y)
                        codeArea.cursorPosition = clickPos
                        root.goToDefinitionAt(clickPos)
                        return
                    }

                    // 普通左键交还给 TextArea 处理点击、拖动选中与双击选词
                    mouse.accepted = false
                }
            }

            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Control || event.key === Qt.Key_Meta) {
                    root.linkModifierDown = true
                }

                // F12 转到定义 / 打开头文件
                if (event.key === Qt.Key_F12) {
                    root.goToDefinitionAt(codeArea.cursorPosition)
                    event.accepted = true
                    return
                }

                // Cmd+S 保存
                if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_S) {
                    root.saveRequested()
                    event.accepted = true
                    return
                }

                // Cmd+/ 切换行注释
                if ((event.modifiers & Qt.ControlModifier) && event.key === Qt.Key_Slash) {
                    root.toggleLineComment()
                    event.accepted = true
                    return
                }

                // Shift+Cmd+Space / Shift+Ctrl+Space 手动触发函数参数提示
                if (((event.modifiers & Qt.MetaModifier) || (event.modifiers & Qt.ControlModifier))
                    && (event.modifiers & Qt.ShiftModifier)
                    && event.key === Qt.Key_Space) {
                    root.updateSignatureHelp(true)
                    event.accepted = true
                    return
                }

                // Ctrl+Space / Meta+Space 手动触发补全
                if (((event.modifiers & Qt.MetaModifier) || (event.modifiers & Qt.ControlModifier)) && event.key === Qt.Key_Space) {
                    root.triggerCompletions(true)
                    event.accepted = true
                    return
                }

                // 补全弹窗打开时的键盘导航
                if (root.completionOpen) {
                    if (event.key === Qt.Key_Down) {
                        root.completionIndex = (root.completionIndex + 1) % root.completionItems.length
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_Up) {
                        root.completionIndex = (root.completionIndex - 1 + root.completionItems.length) % root.completionItems.length
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) {
                        root.acceptCompletion(root.completionIndex)
                        event.accepted = true
                        return
                    }
                    if (event.key === Qt.Key_Escape) {
                        root.completionOpen = false
                        event.accepted = true
                        return
                    }
                } else if (root.signatureOpen && event.key === Qt.Key_Escape) {
                    root._sigDismissedOpenPos = root.signatureInfo.openParenPos
                    root.signatureOpen = false
                    event.accepted = true
                    return
                }

                // 智能回车缩进
                if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    root.handleSmartEnter()
                    event.accepted = true
                    return
                }

                // 智能 Tab / Shift+Tab 缩进
                if (event.key === Qt.Key_Tab) {
                    root.handleSmartTab(false)
                    event.accepted = true
                    return
                }
                if (event.key === Qt.Key_Backtab) {
                    root.handleSmartTab(true)
                    event.accepted = true
                    return
                }

                // 成对括号回退删除
                if (event.key === Qt.Key_Backspace) {
                    if (root.handleSmartBackspace()) {
                        event.accepted = true
                        return
                    }
                }

                // 自动补全成对括号与引号
                if (event.text.length === 1 && !(event.modifiers & Qt.ControlModifier) && !(event.modifiers & Qt.MetaModifier)) {
                    root.hoveredDiagnostics = []
                    if (root.handleAutoPair(event.text)) {
                        if (event.text === "\"" && root.autoCompleteEnabled)
                            root.triggerCompletions(false)
                        event.accepted = true
                        return
                    }
                }
            }

            Keys.onReleased: function(event) {
                if (event.key === Qt.Key_Control || event.key === Qt.Key_Meta) {
                    root.linkModifierDown = false
                    return
                }
                if (event.key === Qt.Key_Up || event.key === Qt.Key_Down
                    || event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                    || event.key === Qt.Key_Tab || event.key === Qt.Key_Escape) {
                    return
                }
                if (event.key === Qt.Key_Left || event.key === Qt.Key_Right
                    || event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                    root.completionOpen = false
                    return
                }
                if (event.text === "(" || event.text === ",") {
                    root._sigDismissedOpenPos = -1
                    root.updateSignatureHelp(true)
                    root.completionOpen = false
                } else if (event.text === ")") {
                    root.updateSignatureHelp(false)
                    root.completionOpen = false
                } else if (event.text.length === 1 && (/[A-Za-z0-9_#"<./-]/.test(event.text))) {
                    if (root.autoCompleteEnabled)
                        root.triggerCompletions(false)
                } else if (event.key === Qt.Key_Backspace) {
                    if (root.completionOpen && root.autoCompleteEnabled)
                        root.triggerCompletions(false)
                    root.updateSignatureHelp(false)
                } else if (event.text.length === 1) {
                    root.completionOpen = false
                }
            }
        }
    }

    // 浮动函数形参列表提示气泡（VS Code Signature Help 风格，置于当前行上方不遮挡补全弹窗）
    Rectangle {
        id: signaturePopup
        visible: root.signatureOpen && root.signatureInfo.found
        z: 22
        width: Math.min(Math.max(260, root.width - lineGutter.width - 24), Math.min(580, sigCol.implicitWidth + 24))
        height: sigCol.implicitHeight + 16
        radius: 8
        color: Theme.popupBg
        border.width: 1
        border.color: Theme.borderStrong

        readonly property rect anchorRect: root.signatureInfo.openParenPos >= 0
                                           ? codeArea.positionToRectangle(root.signatureInfo.openParenPos)
                                           : codeArea.cursorRectangle
        readonly property real desiredX: lineGutter.width + anchorRect.x - flick.contentX - 12
        readonly property real aboveY: codeArea.cursorRectangle.y - flick.contentY - height - 6
        readonly property real belowY: codeArea.cursorRectangle.y + Math.max(18, codeArea.cursorRectangle.height) - flick.contentY + 6

        x: Math.max(lineGutter.width + 6, Math.min(root.width - width - 12, desiredX))
        y: (aboveY >= 6)
           ? aboveY
           : (root.completionOpen ? Math.max(6, aboveY) : Math.min(root.height - height - 8, belowY))

        ColumnLayout {
            id: sigCol
            anchors.fill: parent
            anchors.margins: 8
            spacing: 4

            Text {
                Layout.fillWidth: true
                Layout.maximumWidth: 556
                textFormat: Text.RichText
                text: root.formattedSignatureHtml()
                font.family: root.monoFont
                font.pixelSize: 12
                wrapMode: Text.Wrap
                lineHeight: 1.35
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    visible: root.signatureInfo.parameters && root.signatureInfo.parameters.length > 0
                             && !(root.signatureInfo.parameters.length === 1 && root.signatureInfo.parameters[0] === "void")
                    Layout.preferredWidth: paramIdxTxt.implicitWidth + 10
                    Layout.preferredHeight: 16
                    radius: 3
                    color: Theme.accentSoft

                    Text {
                        id: paramIdxTxt
                        anchors.centerIn: parent
                        text: {
                            let total = root.signatureInfo.parameters ? root.signatureInfo.parameters.length : 0
                            let cur = Math.min(total, (root.signatureInfo.activeParameter >= 0 ? root.signatureInfo.activeParameter : 0) + 1)
                            return qsTr("参数 ") + cur + "/" + total
                        }
                        font.pixelSize: 10
                        font.weight: Font.Medium
                        color: Theme.accent
                    }
                }

                Text {
                    visible: root.signatureInfo.brief && root.signatureInfo.brief.length > 0
                    Layout.fillWidth: true
                    text: root.signatureInfo.brief ? root.signatureInfo.brief : ""
                    font.pixelSize: 11
                    color: Theme.textSecondary
                    elide: Text.ElideRight
                }

                Item {
                    visible: !(root.signatureInfo.brief && root.signatureInfo.brief.length > 0)
                    Layout.fillWidth: true
                }

                Text {
                    visible: root.signatureInfo.sourceLocation && root.signatureInfo.sourceLocation.length > 0
                    text: root.signatureInfo.sourceLocation ? root.signatureInfo.sourceLocation : ""
                    font.family: root.monoFont
                    font.pixelSize: 10
                    color: Theme.textMuted
                }
            }
        }
    }

    // 浮动自动补全弹窗（VS Code 风格）
    Rectangle {
        id: completionPopup
        visible: root.completionOpen && root.completionItems.length > 0
        z: 20
        width: 390
        height: Math.min(240, root.completionItems.length * 28 + 8)
        radius: 8
        color: Theme.popupBg
        border.width: 1
        border.color: Theme.borderStrong

        property real desiredX: lineGutter.width + codeArea.cursorRectangle.x - flick.contentX
        property real desiredY: codeArea.cursorRectangle.y + codeArea.cursorRectangle.height - flick.contentY + 4

        x: Math.max(lineGutter.width + 4, Math.min(root.width - width - 12, desiredX))
        y: (desiredY + height > root.height - 8)
           ? Math.max(8, codeArea.cursorRectangle.y - flick.contentY - height - 4)
           : Math.max(8, desiredY)

        ListView {
            id: completionList
            anchors.fill: parent
            anchors.margins: 4
            clip: true
            model: root.completionItems
            currentIndex: root.completionIndex

            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

            delegate: Rectangle {
                id: compRow
                required property int index
                required property var modelData
                readonly property bool isCurrent: index === root.completionIndex

                width: completionList.width
                height: 28
                radius: 5
                color: isCurrent ? Theme.activeItemBg : (compMouse.containsMouse ? Theme.hoverBg : "transparent")

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 10
                    spacing: 8

                    // 类型角标
                    Rectangle {
                        Layout.preferredWidth: 18
                        Layout.preferredHeight: 18
                        radius: 4
                        color: root.kindBadgeBg(compRow.modelData.kind)

                        Text {
                            anchors.centerIn: parent
                            text: compRow.modelData.kind
                            font.family: root.monoFont
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            color: root.kindBadgeColor(compRow.modelData.kind)
                        }
                    }

                    Text {
                        text: compRow.modelData.label
                        font.family: root.monoFont
                        font.pixelSize: 12
                        font.weight: compRow.isCurrent ? Font.Medium : Font.Normal
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }

                    Text {
                        text: compRow.modelData.detail
                        font.pixelSize: 11
                        color: Theme.textMuted
                        elide: Text.ElideRight
                        Layout.maximumWidth: 168
                    }
                }

                MouseArea {
                    id: compMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.acceptCompletion(compRow.index)
                }
            }
        }
    }

    // 实时编译诊断红色/黄色波浪线层（置于文本上方，裁剪在代码区视口内，不拦截鼠标）
    Item {
        id: squiggleViewportClip
        anchors.left: parent.left
        anchors.leftMargin: lineGutter.width
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        clip: true
        z: 10
        visible: root.filePath.length > 0 && root.diagnostics.length > 0

        Item {
            x: -flick.contentX
            y: -flick.contentY
            width: codeArea.width
            height: codeArea.height

            Repeater {
                model: root.diagnostics

                delegate: Canvas {
                    id: squiggleCanvas
                    required property var modelData
                    readonly property rect r1: codeArea.positionToRectangle(modelData.startOffset)
                    readonly property rect r2: (modelData.endOffset > modelData.startOffset)
                                               ? codeArea.positionToRectangle(modelData.endOffset)
                                               : r1
                    readonly property bool sameLine: Math.abs(r2.y - r1.y) < 4
                    readonly property real spanW: sameLine && (r2.x - r1.x) > 4
                                                  ? (r2.x - r1.x)
                                                  : Math.max(12, Math.ceil(root.fontSize * 0.95))
                    readonly property color waveColor: modelData.severity === "warning"
                                                       ? (Theme.isDark ? "#CCA700" : "#BF8803")
                                                       : (Theme.isDark ? "#F14C4C" : "#E51400")

                    x: r1.x
                    y: r1.y + Math.max(12, r1.height) - 2
                    width: Math.max(10, spanW)
                    height: 5

                    onWidthChanged: requestPaint()
                    onWaveColorChanged: requestPaint()
                    Component.onCompleted: requestPaint()

                    onPaint: {
                        let ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.strokeStyle = waveColor
                        ctx.lineWidth = 1.25
                        ctx.beginPath()
                        let step = 3.2
                        let midY = 2.5
                        let amp = 1.4
                        let xPos = 0
                        let up = true
                        ctx.moveTo(0, midY)
                        while (xPos < width) {
                            let nextX = Math.min(width, xPos + step)
                            let peakY = up ? (midY - amp) : (midY + amp)
                            ctx.lineTo((xPos + nextX) / 2, peakY)
                            ctx.lineTo(nextX, midY)
                            xPos = nextX
                            up = !up
                        }
                        ctx.stroke()
                    }
                }
            }
        }
    }

    // 悬停错误/警告诊断详情气泡（VS Code 风格）
    Rectangle {
        id: diagHoverPopup
        visible: root.hoveredDiagnostics.length > 0 && !root.completionOpen
        z: 25
        width: Math.min(460, Math.max(240, diagHoverCol.implicitWidth + 24))
        height: diagHoverCol.implicitHeight + 18
        radius: 8
        color: Theme.popupBg
        border.width: 1
        border.color: Theme.borderStrong

        property real desiredX: lineGutter.width + root.hoverDiagRect.x - flick.contentX
        property real aboveY: root.hoverDiagRect.y - flick.contentY - height - 6
        property real belowY: root.hoverDiagRect.y + Math.max(18, root.hoverDiagRect.height) - flick.contentY + 6

        x: Math.max(lineGutter.width + 6, Math.min(root.width - width - 12, desiredX))
        y: (aboveY >= 8) ? aboveY : Math.min(root.height - height - 8, Math.max(8, belowY))

        ColumnLayout {
            id: diagHoverCol
            anchors.fill: parent
            anchors.margins: 10
            spacing: 8

            Repeater {
                model: root.hoveredDiagnostics

                delegate: RowLayout {
                    id: diagRow
                    required property var modelData
                    readonly property bool isWarn: modelData.severity === "warning"
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        Layout.preferredWidth: 3
                        Layout.fillHeight: true
                        Layout.minimumHeight: 20
                        radius: 1.5
                        color: diagRow.isWarn
                               ? (Theme.isDark ? "#CCA700" : "#BF8803")
                               : (Theme.isDark ? "#F14C4C" : "#E51400")
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Rectangle {
                                Layout.preferredWidth: sevTxt.implicitWidth + 10
                                Layout.preferredHeight: 16
                                radius: 3
                                color: diagRow.isWarn ? Theme.warningSoft : Theme.dangerSoft

                                Text {
                                    id: sevTxt
                                    anchors.centerIn: parent
                                    text: diagRow.isWarn ? qsTr("警告") : qsTr("错误")
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    color: diagRow.isWarn ? Theme.warning : Theme.danger
                                }
                            }

                            Text {
                                text: qsTr("第 ") + diagRow.modelData.line + qsTr(" 行，第 ") + diagRow.modelData.column + qsTr(" 列")
                                font.pixelSize: 10
                                color: Theme.textMuted
                            }

                            Item { Layout.fillWidth: true }
                        }

                        Text {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 416
                            text: diagRow.modelData.message
                            font.family: root.monoFont
                            font.pixelSize: 11
                            color: Theme.textPrimary
                            wrapMode: Text.WordWrap
                            lineHeight: 1.35
                        }
                    }
                }
            }
        }
    }
}
