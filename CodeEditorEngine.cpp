#include "CodeEditorEngine.h"

#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QSet>
#include <QStandardPaths>
#include <QTextDocument>
#include <algorithm>

// =============================================================================
// Internal QSyntaxHighlighter supporting C / CMake / Assembly / Linker Script
// Palette: VS Code Light Modern
// =============================================================================
class CodeEditorEngine::SyntaxHighlighter : public QSyntaxHighlighter
{
public:
    explicit SyntaxHighlighter(QTextDocument *doc)
        : QSyntaxHighlighter(doc)
    {
        initFormats();
    }

    void setLanguage(const QString &lang, bool rehighlightNow = true)
    {
        if (m_language == lang)
            return;
        m_language = lang;
        rebuildRules();
        if (rehighlightNow)
            rehighlight();
    }

    void setDarkMode(bool dark)
    {
        if (m_darkMode == dark)
            return;
        m_darkMode = dark;
        initFormats();
        rebuildRules();
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override
    {
        if (m_language == QStringLiteral("plain"))
            return;

        if (m_language == QStringLiteral("c")) {
            highlightCBlock(text);
        } else if (m_language == QStringLiteral("cmake")) {
            highlightCMakeBlock(text);
        } else if (m_language == QStringLiteral("asm")) {
            highlightSimpleRules(text, m_asmRules);
            highlightMultilineCComments(text);
        } else if (m_language == QStringLiteral("ld")) {
            highlightSimpleRules(text, m_ldRules);
            highlightMultilineCComments(text);
        }
    }

private:
    struct HighlightRule {
        QRegularExpression pattern;
        QTextCharFormat format;
        int captureGroup = 0;
    };

    static QTextCharFormat makeFormat(const QString &hexColor, bool bold = false, bool italic = false)
    {
        QTextCharFormat fmt;
        fmt.setForeground(QColor(hexColor));
        if (bold)
            fmt.setFontWeight(QFont::DemiBold);
        if (italic)
            fmt.setFontItalic(true);
        return fmt;
    }

    void initFormats()
    {
        if (m_darkMode) {
            // VS Code Dark Modern (Dark+) syntax palette
            m_fmtControl   = makeFormat(QStringLiteral("#C586C0")); // orchid purple
            m_fmtKeyword   = makeFormat(QStringLiteral("#569CD6")); // sky blue
            m_fmtType      = makeFormat(QStringLiteral("#4EC9B0")); // mint teal
            m_fmtFunction  = makeFormat(QStringLiteral("#DCDCAA")); // soft yellow
            m_fmtMacro     = makeFormat(QStringLiteral("#4FC1FF")); // bright cyan
            m_fmtNumber    = makeFormat(QStringLiteral("#B5CEA8")); // sage green
            m_fmtString    = makeFormat(QStringLiteral("#CE9178")); // terracotta
            m_fmtComment   = makeFormat(QStringLiteral("#6A9955"), false, true); // olive italic
        } else {
            // VS Code Light Modern syntax palette
            m_fmtControl   = makeFormat(QStringLiteral("#AF00DB"));
            m_fmtKeyword   = makeFormat(QStringLiteral("#0000FF"));
            m_fmtType      = makeFormat(QStringLiteral("#267F99"));
            m_fmtFunction  = makeFormat(QStringLiteral("#795E26"));
            m_fmtMacro     = makeFormat(QStringLiteral("#0070C1"));
            m_fmtNumber    = makeFormat(QStringLiteral("#098658"));
            m_fmtString    = makeFormat(QStringLiteral("#A31515"));
            m_fmtComment   = makeFormat(QStringLiteral("#008000"), false, true);
        }
    }

    void rebuildRules()
    {
        m_cRules.clear();
        m_cmakeRules.clear();
        m_asmRules.clear();
        m_ldRules.clear();

        if (m_language == QStringLiteral("c")) {
            // Macros / constants (ALL_CAPS with >=2 chars)
            m_cRules.append({QRegularExpression(QStringLiteral("\\b[A-Z][A-Z0-9_]{2,}\\b")), m_fmtMacro, 0});

            // Function calls / definitions: identifier followed by '('
            m_cRules.append({QRegularExpression(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*(?=\\()")), m_fmtFunction, 1});

            // Standard & STM32 types
            m_cRules.append({QRegularExpression(QStringLiteral("\\b(?:[u]?int(?:8|16|32|64)_t|size_t|ssize_t|ptrdiff_t|uintptr_t|intptr_t|bool|FILE|FlagStatus|ITStatus|FunctionalState|ErrorStatus|BitAction|[A-Za-z0-9_]+_(?:TypeDef|HandleTypeDef|InitTypeDef|t))\\b")), m_fmtType, 0});

            // C storage/type keywords
            m_cRules.append({QRegularExpression(QStringLiteral("\\b(?:void|char|short|int|long|float|double|signed|unsigned|struct|enum|union|typedef|const|static|volatile|extern|inline|auto|register|restrict|sizeof|_Bool|_Static_assert|__IO|__I|__O|__weak|__packed|__attribute__|true|false|NULL)\\b")), m_fmtKeyword, 0});

            // C control flow keywords
            m_cRules.append({QRegularExpression(QStringLiteral("\\b(?:if|else|for|while|do|switch|case|default|break|continue|return|goto)\\b")), m_fmtControl, 0});

            // Preprocessor directives
            m_cRules.append({QRegularExpression(QStringLiteral("^\\s*#\\s*(?:include|define|undef|ifdef|ifndef|if|elif|else|endif|pragma|error|warning|line)\\b")), m_fmtControl, 0});

            // Angle-bracket include paths: #include <...>
            m_cRules.append({QRegularExpression(QStringLiteral("(#\\s*include\\s*)(<[^>]+>)")), m_fmtString, 2});

            // Numbers (hex, binary, float, int with suffixes)
            m_cRules.append({QRegularExpression(QStringLiteral("\\b(?:0[xX][0-9A-Fa-f]+[uUlL]*|0[bB][01]+[uUlL]*|\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?[fFuUlL]*)\\b")), m_fmtNumber, 0});
        } else if (m_language == QStringLiteral("cmake")) {
            // Compiler / linker flags (-mcpu=..., -D..., -O0, -Wall, -Wl,...)
            m_cmakeRules.append({QRegularExpression(QStringLiteral("(?:^|\\s)(-[A-Za-z0-9_.,=+/:-]+)")), m_fmtType, 1});

            // CMake commands: identifier followed by '('
            m_cmakeRules.append({QRegularExpression(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*(?=\\()")), m_fmtFunction, 1});

            // CMake control flow commands
            m_cmakeRules.append({QRegularExpression(QStringLiteral("\\b(if|elseif|else|endif|foreach|endforeach|while|endwhile|function|endfunction|macro|endmacro|return|break|continue)\\s*(?=\\()"), QRegularExpression::CaseInsensitiveOption), m_fmtControl, 1});

            // CMake uppercase keywords & options
            m_cmakeRules.append({QRegularExpression(QStringLiteral("\\b(?:VERSION|LANGUAGES|PRIVATE|PUBLIC|INTERFACE|REQUIRED|COMPONENTS|GLOB|GLOB_RECURSE|FILTER|EXCLUDE|INCLUDE|REGEX|TARGET|PROPERTY|PROPERTIES|POST_BUILD|PRE_BUILD|PRE_LINK|COMMAND|COMMENT|STATIC|SHARED|OBJECT|MODULE|APPEND|CACHE|FORCE|BOOL|STRING|PATH|FILEPATH|ON|OFF|TRUE|FALSE|AND|OR|NOT|EXISTS|STREQUAL|MATCHES|DEFINED|FATAL_ERROR|STATUS|WARNING|AUTHOR_WARNING|C|CXX|ASM|DESTINATION|TARGETS|RUNTIME|LIBRARY|ARCHIVE|BUNDLE)\\b")), m_fmtKeyword, 0});

            // CMake variables ${...} and $ENV{...}
            m_cmakeRules.append({QRegularExpression(QStringLiteral("\\$(?:ENV|CACHE)?\\{[^}]+\\}")), m_fmtMacro, 0});

            // Numbers
            m_cmakeRules.append({QRegularExpression(QStringLiteral("\\b\\d+(?:\\.\\d+)*\\b")), m_fmtNumber, 0});
        } else if (m_language == QStringLiteral("asm")) {
            m_asmRules.append({QRegularExpression(QStringLiteral("\\.[A-Za-z_][A-Za-z0-9_]*\\b")), m_fmtControl, 0});
            m_asmRules.append({QRegularExpression(QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_]*):")), m_fmtFunction, 1});
            m_asmRules.append({QRegularExpression(QStringLiteral("\\b(?:r\\d+|sp|lr|pc|psr|apsr|ipsr|epsr|msp|psp|primask)\\b"), QRegularExpression::CaseInsensitiveOption), m_fmtType, 0});
            m_asmRules.append({QRegularExpression(QStringLiteral("\\b(?:mov|movs|ldr|str|add|adds|sub|subs|cmp|b|bl|bx|blx|beq|bne|bgt|blt|bcc|bcs|push|pop|nop|cpsid|cpsie|dsb|isb|wfi)\\b"), QRegularExpression::CaseInsensitiveOption), m_fmtKeyword, 0});
            m_asmRules.append({QRegularExpression(QStringLiteral("\\b(?:0[xX][0-9A-Fa-f]+|\\d+)\\b")), m_fmtNumber, 0});
            m_asmRules.append({QRegularExpression(QStringLiteral("(?:@|//).*$")), m_fmtComment, 0});
        } else if (m_language == QStringLiteral("ld")) {
            m_ldRules.append({QRegularExpression(QStringLiteral("\\b(?:ENTRY|MEMORY|SECTIONS|ORIGIN|LENGTH|ALIGN|KEEP|PROVIDE|AT|LOADADDR|SIZEOF|ORIGIN|LENGTH)\\b")), m_fmtControl, 0});
            m_ldRules.append({QRegularExpression(QStringLiteral("\\b(?:FLASH|RAM|CCMRAM|RX|RWX|rwx|rx)\\b")), m_fmtType, 0});
            m_ldRules.append({QRegularExpression(QStringLiteral("\\b(?:0[xX][0-9A-Fa-f]+|\\d+[KkMm]?)\\b")), m_fmtNumber, 0});
        }
    }

    void highlightSimpleRules(const QString &text, const QVector<HighlightRule> &rules)
    {
        for (const HighlightRule &rule : rules) {
            QRegularExpressionMatchIterator it = rule.pattern.globalMatch(text);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                const int start = m.capturedStart(rule.captureGroup);
                const int len = m.capturedLength(rule.captureGroup);
                if (start >= 0 && len > 0)
                    setFormat(start, len, rule.format);
            }
        }
    }

    void highlightMultilineCComments(const QString &text)
    {
        setCurrentBlockState(0);
        int startIndex = 0;
        if (previousBlockState() != 1)
            startIndex = text.indexOf(QStringLiteral("/*"));

        while (startIndex >= 0) {
            const int endIndex = text.indexOf(QStringLiteral("*/"), startIndex + 2);
            int commentLength = 0;
            if (endIndex == -1) {
                setCurrentBlockState(1);
                commentLength = text.length() - startIndex;
            } else {
                commentLength = endIndex - startIndex + 2;
            }
            setFormat(startIndex, commentLength, m_fmtComment);
            startIndex = text.indexOf(QStringLiteral("/*"), startIndex + commentLength);
        }
    }

    // Lexical pass for C strings, chars, single-line comments, and multi-line comments
    // so strings/comments always win over keywords cleanly.
    void highlightCBlock(const QString &text)
    {
        highlightSimpleRules(text, m_cRules);

        const int len = text.length();
        int i = 0;
        int state = (previousBlockState() == 1) ? 1 : 0;

        while (i < len) {
            if (state == 1) {
                const int end = text.indexOf(QStringLiteral("*/"), i);
                if (end < 0) {
                    setFormat(i, len - i, m_fmtComment);
                    setCurrentBlockState(1);
                    return;
                }
                setFormat(i, end - i + 2, m_fmtComment);
                i = end + 2;
                state = 0;
                continue;
            }

            const QChar ch = text.at(i);
            const QChar next = (i + 1 < len) ? text.at(i + 1) : QChar();

            if (ch == QLatin1Char('/') && next == QLatin1Char('/')) {
                setFormat(i, len - i, m_fmtComment);
                break;
            }
            if (ch == QLatin1Char('/') && next == QLatin1Char('*')) {
                const int end = text.indexOf(QStringLiteral("*/"), i + 2);
                if (end < 0) {
                    setFormat(i, len - i, m_fmtComment);
                    setCurrentBlockState(1);
                    return;
                }
                setFormat(i, end - i + 2, m_fmtComment);
                i = end + 2;
                continue;
            }
            if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
                const QChar quote = ch;
                const int start = i++;
                while (i < len) {
                    if (text.at(i) == QLatin1Char('\\') && i + 1 < len) {
                        i += 2;
                        continue;
                    }
                    if (text.at(i) == quote) {
                        ++i;
                        break;
                    }
                    ++i;
                }
                setFormat(start, i - start, m_fmtString);
                continue;
            }
            ++i;
        }
        setCurrentBlockState(0);
    }

    // Lexical pass for CMake strings and # / #[[ ... ]] comments
    void highlightCMakeBlock(const QString &text)
    {
        highlightSimpleRules(text, m_cmakeRules);

        const int len = text.length();
        int i = 0;
        int state = (previousBlockState() == 2) ? 2 : 0;

        while (i < len) {
            if (state == 2) {
                const int end = text.indexOf(QStringLiteral("]]"), i);
                if (end < 0) {
                    setFormat(i, len - i, m_fmtComment);
                    setCurrentBlockState(2);
                    return;
                }
                setFormat(i, end - i + 2, m_fmtComment);
                i = end + 2;
                state = 0;
                continue;
            }

            const QChar ch = text.at(i);
            if (ch == QLatin1Char('#')) {
                if (i + 2 < len && text.at(i + 1) == QLatin1Char('[') && text.at(i + 2) == QLatin1Char('[')) {
                    const int end = text.indexOf(QStringLiteral("]]"), i + 3);
                    if (end < 0) {
                        setFormat(i, len - i, m_fmtComment);
                        setCurrentBlockState(2);
                        return;
                    }
                    setFormat(i, end - i + 2, m_fmtComment);
                    i = end + 2;
                    continue;
                }
                setFormat(i, len - i, m_fmtComment);
                break;
            }
            if (ch == QLatin1Char('"')) {
                const int start = i++;
                while (i < len) {
                    if (text.at(i) == QLatin1Char('\\') && i + 1 < len) {
                        i += 2;
                        continue;
                    }
                    if (text.at(i) == QLatin1Char('"')) {
                        ++i;
                        break;
                    }
                    ++i;
                }
                setFormat(start, i - start, m_fmtString);
                // Re-highlight ${VAR} inside CMake quoted strings
                static const QRegularExpression varRe(QStringLiteral("\\$(?:ENV|CACHE)?\\{[^}]+\\}"));
                const QString slice = text.mid(start, i - start);
                QRegularExpressionMatchIterator vit = varRe.globalMatch(slice);
                while (vit.hasNext()) {
                    const QRegularExpressionMatch vm = vit.next();
                    setFormat(start + vm.capturedStart(), vm.capturedLength(), m_fmtMacro);
                }
                continue;
            }
            ++i;
        }
        setCurrentBlockState(0);
    }

    QString m_language = QStringLiteral("plain");
    bool m_darkMode = false;
    QTextCharFormat m_fmtControl;
    QTextCharFormat m_fmtKeyword;
    QTextCharFormat m_fmtType;
    QTextCharFormat m_fmtFunction;
    QTextCharFormat m_fmtMacro;
    QTextCharFormat m_fmtNumber;
    QTextCharFormat m_fmtString;
    QTextCharFormat m_fmtComment;

    QVector<HighlightRule> m_cRules;
    QVector<HighlightRule> m_cmakeRules;
    QVector<HighlightRule> m_asmRules;
    QVector<HighlightRule> m_ldRules;
};

// =============================================================================
// CodeEditorEngine implementation
// =============================================================================
CodeEditorEngine::CodeEditorEngine(QObject *parent)
    : QObject(parent)
{
}

CodeEditorEngine::~CodeEditorEngine()
{
    delete m_highlighter;
}

QQuickTextDocument *CodeEditorEngine::document() const
{
    return m_document;
}

void CodeEditorEngine::setDocument(QQuickTextDocument *doc)
{
    if (m_document == doc)
        return;
    m_document = doc;
    rebuildHighlighter();
    emit documentChanged();
}

QString CodeEditorEngine::fileName() const
{
    return m_fileName;
}

void CodeEditorEngine::setFileName(const QString &name)
{
    if (m_fileName == name)
        return;
    m_fileName = name;
    m_language = detectLanguage(name);
    if (m_highlighter)
        m_highlighter->setLanguage(m_language, true);
    emit fileNameChanged();
}

void CodeEditorEngine::prepareForFile(const QString &name)
{
    const bool changed = (m_fileName != name);
    m_fileName = name;
    m_language = detectLanguage(name);
    if (m_highlighter)
        m_highlighter->setLanguage(m_language, false);
    if (changed)
        emit fileNameChanged();
}

void CodeEditorEngine::refreshDocumentView()
{
    if (!m_document)
        return;
    QTextDocument *doc = m_document->textDocument();
    if (!doc)
        return;
    if (m_highlighter)
        m_highlighter->rehighlight();
    // Force QQuickTextEdit / QTextDocumentLayout to invalidate cached glyph nodes
    // so newly loaded documents always paint cleanly across visibility/layout changes.
    doc->markContentsDirty(0, doc->characterCount());
}

void CodeEditorEngine::invalidateProjectCaches()
{
    m_sigCache.clear();
    m_headerSymbolCache.clear();
}

void CodeEditorEngine::updateOpenBuffer(const QString &filePath, const QString &content)
{
    if (filePath.isEmpty())
        return;
    const QString canon = QFileInfo(filePath).canonicalFilePath();
    const QString key = canon.isEmpty() ? QDir::cleanPath(filePath) : canon;
    m_openBuffers.insert(key, content);
    m_sigCache.clear();
    m_headerSymbolCache.remove(key);
}

void CodeEditorEngine::removeOpenBuffer(const QString &filePath)
{
    if (filePath.isEmpty())
        return;
    const QString canon = QFileInfo(filePath).canonicalFilePath();
    const QString key = canon.isEmpty() ? QDir::cleanPath(filePath) : canon;
    m_openBuffers.remove(key);
    m_headerSymbolCache.remove(key);
}

void CodeEditorEngine::clearOpenBuffers()
{
    m_openBuffers.clear();
    m_sigCache.clear();
    m_headerSymbolCache.clear();
}

bool CodeEditorEngine::darkMode() const
{
    return m_darkMode;
}

void CodeEditorEngine::setDarkMode(bool dark)
{
    if (m_darkMode == dark)
        return;
    m_darkMode = dark;
    if (m_highlighter)
        m_highlighter->setDarkMode(m_darkMode);
    emit darkModeChanged();
}

QString CodeEditorEngine::language() const
{
    return m_language;
}

QString CodeEditorEngine::languageLabel() const
{
    if (m_language == QStringLiteral("c"))
        return QStringLiteral("C / C++");
    if (m_language == QStringLiteral("cmake"))
        return QStringLiteral("CMake");
    if (m_language == QStringLiteral("asm"))
        return QStringLiteral("Assembly");
    if (m_language == QStringLiteral("ld"))
        return QStringLiteral("Linker Script");
    return QStringLiteral("Plain Text");
}

QString CodeEditorEngine::detectLanguage(const QString &name) const
{
    const QString lower = name.toLower();
    if (lower == QStringLiteral("cmakelists.txt") || lower.endsWith(QStringLiteral(".cmake")))
        return QStringLiteral("cmake");
    if (lower.endsWith(QStringLiteral(".c"))
        || lower.endsWith(QStringLiteral(".h"))
        || lower.endsWith(QStringLiteral(".cpp"))
        || lower.endsWith(QStringLiteral(".hpp"))
        || lower.endsWith(QStringLiteral(".cc"))
        || lower.endsWith(QStringLiteral(".cxx"))) {
        return QStringLiteral("c");
    }
    if (lower.endsWith(QStringLiteral(".s")))
        return QStringLiteral("asm");
    if (lower.endsWith(QStringLiteral(".ld")))
        return QStringLiteral("ld");
    return QStringLiteral("plain");
}

void CodeEditorEngine::rebuildHighlighter()
{
    delete m_highlighter;
    m_highlighter = nullptr;

    if (m_document && m_document->textDocument()) {
        m_highlighter = new SyntaxHighlighter(m_document->textDocument());
        m_highlighter->setDarkMode(m_darkMode);
        m_highlighter->setLanguage(m_language);
    }
}

// =============================================================================
// Bracket Matching (skips brackets inside strings & comments)
// =============================================================================
namespace {
bool isOpenBracket(QChar c)
{
    return c == QLatin1Char('(') || c == QLatin1Char('{') || c == QLatin1Char('[');
}

bool isCloseBracket(QChar c)
{
    return c == QLatin1Char(')') || c == QLatin1Char('}') || c == QLatin1Char(']');
}

QChar matchingBracketFor(QChar c)
{
    switch (c.toLatin1()) {
    case '(': return QLatin1Char(')');
    case '{': return QLatin1Char('}');
    case '[': return QLatin1Char(']');
    case ')': return QLatin1Char('(');
    case '}': return QLatin1Char('{');
    case ']': return QLatin1Char('[');
    default:  return QChar();
    }
}

// Build a boolean mask where true = code (not inside string or comment)
QVector<bool> buildCodeMask(const QString &text, bool isCMake)
{
    const int n = text.length();
    QVector<bool> mask(n, true);
    int i = 0;
    while (i < n) {
        const QChar c = text.at(i);
        const QChar next = (i + 1 < n) ? text.at(i + 1) : QChar();

        if (isCMake && c == QLatin1Char('#')) {
            while (i < n && text.at(i) != QLatin1Char('\n')) {
                mask[i] = false;
                ++i;
            }
            continue;
        }
        if (!isCMake && c == QLatin1Char('/') && next == QLatin1Char('/')) {
            while (i < n && text.at(i) != QLatin1Char('\n')) {
                mask[i] = false;
                ++i;
            }
            continue;
        }
        if (!isCMake && c == QLatin1Char('/') && next == QLatin1Char('*')) {
            mask[i] = false;
            mask[i + 1] = false;
            i += 2;
            while (i < n) {
                mask[i] = false;
                if (i + 1 < n && text.at(i) == QLatin1Char('*') && text.at(i + 1) == QLatin1Char('/')) {
                    mask[i + 1] = false;
                    i += 2;
                    break;
                }
                ++i;
            }
            continue;
        }
        if (c == QLatin1Char('"') || (!isCMake && c == QLatin1Char('\''))) {
            const QChar quote = c;
            mask[i++] = false;
            while (i < n) {
                mask[i] = false;
                if (text.at(i) == QLatin1Char('\\') && i + 1 < n) {
                    mask[i + 1] = false;
                    i += 2;
                    continue;
                }
                if (text.at(i) == quote) {
                    ++i;
                    break;
                }
                if (text.at(i) == QLatin1Char('\n')) {
                    ++i;
                    break;
                }
                ++i;
            }
            continue;
        }
        ++i;
    }
    return mask;
}
} // namespace

QVariantMap CodeEditorEngine::findMatchingBracket(const QString &text, int cursorPos) const
{
    QVariantMap res;
    res[QStringLiteral("found")] = false;
    res[QStringLiteral("matched")] = false;
    res[QStringLiteral("pos1")] = -1;
    res[QStringLiteral("pos2")] = -1;

    const int n = text.length();
    if (n == 0 || cursorPos < 0 || cursorPos > n)
        return res;

    // Prefer character immediately before cursor, then character at cursor
    int anchor = -1;
    if (cursorPos > 0 && (isOpenBracket(text.at(cursorPos - 1)) || isCloseBracket(text.at(cursorPos - 1)))) {
        anchor = cursorPos - 1;
    } else if (cursorPos < n && (isOpenBracket(text.at(cursorPos)) || isCloseBracket(text.at(cursorPos)))) {
        anchor = cursorPos;
    }

    if (anchor < 0)
        return res;

    const QVector<bool> mask = buildCodeMask(text, m_language == QStringLiteral("cmake"));
    if (!mask.at(anchor))
        return res;

    const QChar ch = text.at(anchor);
    const QChar target = matchingBracketFor(ch);
    const bool forward = isOpenBracket(ch);

    res[QStringLiteral("found")] = true;
    res[QStringLiteral("pos1")] = anchor;

    int depth = 0;
    if (forward) {
        for (int i = anchor + 1; i < n; ++i) {
            if (!mask.at(i))
                continue;
            if (text.at(i) == ch) {
                ++depth;
            } else if (text.at(i) == target) {
                if (depth == 0) {
                    res[QStringLiteral("matched")] = true;
                    res[QStringLiteral("pos2")] = i;
                    return res;
                }
                --depth;
            }
        }
    } else {
        for (int i = anchor - 1; i >= 0; --i) {
            if (!mask.at(i))
                continue;
            if (text.at(i) == ch) {
                ++depth;
            } else if (text.at(i) == target) {
                if (depth == 0) {
                    res[QStringLiteral("matched")] = true;
                    res[QStringLiteral("pos2")] = i;
                    return res;
                }
                --depth;
            }
        }
    }

    return res;
}

// =============================================================================
// Line / Column & Prefix Helpers
// =============================================================================
QVariantMap CodeEditorEngine::lineColumnAt(const QString &text, int cursorPos) const
{
    const int clamped = qBound(0, cursorPos, text.length());
    int line = 1;
    int lineStart = 0;
    for (int i = 0; i < clamped; ++i) {
        if (text.at(i) == QLatin1Char('\n')) {
            ++line;
            lineStart = i + 1;
        }
    }
    int lineEnd = text.indexOf(QLatin1Char('\n'), clamped);
    if (lineEnd < 0)
        lineEnd = text.length();

    QVariantMap map;
    map[QStringLiteral("line")] = line;
    map[QStringLiteral("column")] = (clamped - lineStart) + 1;
    map[QStringLiteral("lineStart")] = lineStart;
    map[QStringLiteral("lineEnd")] = lineEnd;
    return map;
}

namespace {
struct IncludeCompletionContext {
    bool active = false;
    QChar openDelim;
    QChar closeDelim;
    int start = 0;
    int end = 0;
    QString prefix;
    bool hasClosingDelim = false;
};

IncludeCompletionContext detectIncludeContext(const QString &text, int cursorPos)
{
    IncludeCompletionContext ctx;
    const int clamped = qBound(0, cursorPos, text.length());
    const int lineStart = (clamped > 0) ? (text.lastIndexOf(QLatin1Char('\n'), clamped - 1) + 1) : 0;
    const QString before = text.mid(lineStart, clamped - lineStart);

    static const QRegularExpression incRe(QStringLiteral("^\\s*#\\s*include\\s*([\"<])([^\"<>\\r\\n]*)$"));
    const QRegularExpressionMatch m = incRe.match(before);
    if (!m.hasMatch())
        return ctx;

    ctx.active = true;
    ctx.openDelim = m.captured(1).at(0);
    ctx.closeDelim = (ctx.openDelim == QLatin1Char('"')) ? QLatin1Char('"') : QLatin1Char('>');
    ctx.prefix = m.captured(2);
    ctx.start = clamped - ctx.prefix.length();
    ctx.end = clamped;
    ctx.hasClosingDelim = (clamped < text.length() && text.at(clamped) == ctx.closeDelim);
    return ctx;
}

bool isOfficialStDriverPath(const QString &relPath)
{
    const QString norm = relPath;
    if (norm.startsWith(QStringLiteral("Drivers/CMSIS/"), Qt::CaseInsensitive)
        || norm.compare(QStringLiteral("Drivers/CMSIS"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    static const QRegularExpression halPathRe(
        QStringLiteral("^Drivers/STM32[A-Za-z0-9]+_HAL_Driver(/|$)"),
        QRegularExpression::CaseInsensitiveOption);
    return halPathRe.match(norm).hasMatch();
}

QString stripCCommentsKeepNewlines(const QString &src)
{
    QString out;
    out.reserve(src.size());
    const int n = src.size();
    int i = 0;
    while (i < n) {
        const QChar c = src.at(i);
        const QChar next = (i + 1 < n) ? src.at(i + 1) : QChar();
        if (c == QLatin1Char('/') && next == QLatin1Char('/')) {
            i += 2;
            while (i < n && src.at(i) != QLatin1Char('\n'))
                ++i;
            continue;
        }
        if (c == QLatin1Char('/') && next == QLatin1Char('*')) {
            i += 2;
            while (i < n) {
                if (src.at(i) == QLatin1Char('\n'))
                    out.append(QLatin1Char('\n'));
                if (i + 1 < n && src.at(i) == QLatin1Char('*') && src.at(i + 1) == QLatin1Char('/')) {
                    i += 2;
                    break;
                }
                ++i;
            }
            continue;
        }
        out.append(c);
        ++i;
    }
    return out;
}

bool isCControlKeyword(const QString &w)
{
    static const QSet<QString> kKeywords = {
        QStringLiteral("if"), QStringLiteral("else"), QStringLiteral("for"), QStringLiteral("while"),
        QStringLiteral("do"), QStringLiteral("switch"), QStringLiteral("case"), QStringLiteral("default"),
        QStringLiteral("return"), QStringLiteral("sizeof"), QStringLiteral("typeof"), QStringLiteral("typedef"),
        QStringLiteral("struct"), QStringLiteral("enum"), QStringLiteral("union"), QStringLiteral("extern"),
        QStringLiteral("static"), QStringLiteral("inline"), QStringLiteral("const"), QStringLiteral("volatile"),
        QStringLiteral("defined"), QStringLiteral("__attribute__")
    };
    return kKeywords.contains(w);
}

QVariantList extractHeaderSymbols(const QString &rawContent, const QString &headerFileName)
{
    QVariantList items;
    QSet<QString> localSeen;

    const QString clean = stripCCommentsKeepNewlines(rawContent);

    auto addItem = [&](const QString &label,
                       const QString &insertText,
                       const QString &kind,
                       const QString &detail,
                       int cursorOffset) {
        if (label.length() < 2 || localSeen.contains(label) || isCControlKeyword(label))
            return;
        localSeen.insert(label);
        QVariantMap m;
        m[QStringLiteral("label")] = label;
        m[QStringLiteral("insertText")] = insertText;
        m[QStringLiteral("kind")] = kind;
        m[QStringLiteral("detail")] = detail;
        m[QStringLiteral("cursorOffset")] = cursorOffset;
        items.append(m);
    };

    // 1. Macros (#define NAME or #define NAME(args...)) — skip include guards
    static const QRegularExpression defineRe(
        QStringLiteral("^[ \\t]*#[ \\t]*define[ \\t]+([A-Za-z_][A-Za-z0-9_]*)(\\(([^)\\n]*)\\))?"),
        QRegularExpression::MultilineOption);
    static const QRegularExpression guardRe(QStringLiteral("^_{0,2}[A-Z0-9_]+_H_{0,2}$"));
    QRegularExpressionMatchIterator mit = defineRe.globalMatch(clean);
    while (mit.hasNext()) {
        const QRegularExpressionMatch m = mit.next();
        const QString name = m.captured(1);
        if (guardRe.match(name).hasMatch())
            continue;
        if (!m.captured(2).isEmpty()) {
            const QString params = m.captured(3).simplified();
            const int offset = params.isEmpty() ? 0 : -1;
            addItem(name, name + QStringLiteral("()"), QStringLiteral("M"), headerFileName, offset);
        } else {
            addItem(name, name, QStringLiteral("M"), headerFileName, 0);
        }
    }

    // 2. Typedef names (struct/enum/union typedefs & simple typedefs)
    static const QRegularExpression typedefBraceRe(QStringLiteral("\\}[ \\t]*([A-Za-z_][A-Za-z0-9_]*)[ \\t]*;"));
    QRegularExpressionMatchIterator tbit = typedefBraceRe.globalMatch(clean);
    while (tbit.hasNext()) {
        const QString tName = tbit.next().captured(1);
        addItem(tName, tName, QStringLiteral("T"), headerFileName, 0);
    }

    static const QRegularExpression typedefSimpleRe(
        QStringLiteral("^[ \\t]*typedef\\b[^;{}]+\\b([A-Za-z_][A-Za-z0-9_]*)[ \\t]*;"),
        QRegularExpression::MultilineOption);
    QRegularExpressionMatchIterator tsit = typedefSimpleRe.globalMatch(clean);
    while (tsit.hasNext()) {
        const QString tName = tsit.next().captured(1);
        addItem(tName, tName, QStringLiteral("T"), headerFileName, 0);
    }

    // 3. Remove preprocessor lines & brace bodies so multi-line function prototypes and extern vars parse cleanly
    QString declText;
    declText.reserve(clean.size());
    const QStringList lines = clean.split(QLatin1Char('\n'));
    bool inContinuedMacro = false;
    for (const QString &ln : lines) {
        const QString trimmed = ln.trimmed();
        if (inContinuedMacro) {
            inContinuedMacro = trimmed.endsWith(QLatin1Char('\\'));
            declText.append(QLatin1Char('\n'));
            continue;
        }
        if (trimmed.startsWith(QLatin1Char('#'))) {
            inContinuedMacro = trimmed.endsWith(QLatin1Char('\\'));
            declText.append(QLatin1Char('\n'));
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("extern \"C\""))) {
            declText.append(QLatin1Char('\n'));
            continue;
        }
        declText.append(ln);
        declText.append(QLatin1Char('\n'));
    }

    // Collapse top-level statements separated by ';' (skipping content inside {...})
    int braceDepth = 0;
    QString stmt;
    static const QRegularExpression funcProtoRe(
        QStringLiteral("^(?:extern\\s+)?(?:static\\s+)?(?:inline\\s+)?(?:const\\s+)?"
                       "[A-Za-z_][A-Za-z0-9_\\s\\*]*?\\b([A-Za-z_][A-Za-z0-9_]*)\\s*\\(([^()]*)\\)$"));
    static const QRegularExpression externVarRe(
        QStringLiteral("^extern\\s+(?:const\\s+|volatile\\s+)?[A-Za-z_][A-Za-z0-9_\\s\\*]*?\\b([A-Za-z_][A-Za-z0-9_]*)(?:\\[[^\\]]*\\])?$"));

    for (int i = 0; i < declText.size(); ++i) {
        const QChar c = declText.at(i);
        if (c == QLatin1Char('{')) {
            if (braceDepth == 0)
                stmt.clear();
            ++braceDepth;
            continue;
        }
        if (c == QLatin1Char('}')) {
            if (braceDepth > 0)
                --braceDepth;
            stmt.clear();
            continue;
        }
        if (braceDepth > 0)
            continue;
        if (c == QLatin1Char(';')) {
            const QString s = stmt.simplified();
            stmt.clear();
            if (s.isEmpty() || s.startsWith(QStringLiteral("typedef ")) || s.contains(QLatin1Char('=')))
                continue;
            const QRegularExpressionMatch fm = funcProtoRe.match(s);
            if (fm.hasMatch()) {
                const QString fnName = fm.captured(1);
                const QString params = fm.captured(2).simplified();
                const bool noArgs = params.isEmpty() || params == QStringLiteral("void");
                QString detail = headerFileName;
                if (!noArgs && params.length() <= 34)
                    detail = headerFileName + QStringLiteral(" · (") + params + QLatin1Char(')');
                addItem(fnName, fnName + QStringLiteral("()"), QStringLiteral("F"), detail, noArgs ? 0 : -1);
                continue;
            }
            const QRegularExpressionMatch vm = externVarRe.match(s);
            if (vm.hasMatch()) {
                const QString vName = vm.captured(1);
                addItem(vName, vName, QStringLiteral("V"), headerFileName, 0);
            }
        } else {
            stmt.append(c);
        }
    }

    return items;
}

QString resolveHeaderPathForCompletion(const QString &headerName,
                                       const QString &currentFilePath,
                                       const QString &projectRoot)
{
    if (headerName.isEmpty())
        return {};

    if (!currentFilePath.isEmpty()) {
        const QString sibling = QFileInfo(currentFilePath).dir().filePath(headerName);
        if (QFileInfo::exists(sibling) && QFileInfo(sibling).isFile())
            return QFileInfo(sibling).canonicalFilePath();
    }

    if (!projectRoot.isEmpty()) {
        QDir root(projectRoot);
        const QStringList commonDirs = {
            projectRoot,
            root.filePath(QStringLiteral("Core/Inc")),
            root.filePath(QStringLiteral("User/Inc")),
            root.filePath(QStringLiteral("Inc")),
            root.filePath(QStringLiteral("Drivers"))
        };
        for (const QString &d : commonDirs) {
            const QString cand = QDir(d).filePath(headerName);
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile())
                return QFileInfo(cand).canonicalFilePath();
        }

        const QString targetFileName = QFileInfo(headerName).fileName();
        QDirIterator it(projectRoot, {QStringLiteral("*.h"), QStringLiteral("*.hpp")},
                        QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            if (p.contains(QStringLiteral("/build/")) || p.contains(QStringLiteral("/.git/")) || p.contains(QStringLiteral("/CMakeFiles/")))
                continue;
            if (QFileInfo(p).fileName() == targetFileName) {
                if (p.endsWith(QLatin1Char('/') + headerName) || targetFileName == headerName)
                    return QFileInfo(p).canonicalFilePath();
            }
        }
    }

    return {};
}
} // namespace

QVariantMap CodeEditorEngine::prefixInfo(const QString &text, int cursorPos) const
{
    if (m_language == QStringLiteral("c")) {
        const IncludeCompletionContext incCtx = detectIncludeContext(text, cursorPos);
        if (incCtx.active) {
            QVariantMap res;
            res[QStringLiteral("start")] = incCtx.start;
            res[QStringLiteral("end")] = incCtx.end;
            res[QStringLiteral("prefix")] = incCtx.prefix;
            res[QStringLiteral("isInclude")] = true;
            return res;
        }
    }

    const int clamped = qBound(0, cursorPos, text.length());
    int start = clamped;
    while (start > 0) {
        const QChar c = text.at(start - 1);
        if (c.isLetterOrNumber() || c == QLatin1Char('_'))
            --start;
        else
            break;
    }

    // Include leading '#' for C preprocessor directives (#include, #define, ...)
    if (m_language == QStringLiteral("c") && start > 0 && text.at(start - 1) == QLatin1Char('#')) {
        --start;
    }

    QVariantMap res;
    res[QStringLiteral("start")] = start;
    res[QStringLiteral("end")] = clamped;
    res[QStringLiteral("prefix")] = text.mid(start, clamped - start);
    res[QStringLiteral("isInclude")] = false;
    return res;
}

// =============================================================================
// Intelligent Auto-Completion for C (STM32 HAL) & CMake
// =============================================================================
namespace {
struct CompletionCandidate {
    QString label;
    QString insertText;
    QString kind;      // "K" keyword, "T" type, "F" function, "M" macro, "V" var, "C" cmake, "S" snippet
    QString detail;
    int cursorOffset = 0; // relative to end of insertText (e.g. -1 puts cursor inside "()")
};

QVector<CompletionCandidate> builtinCCompletions()
{
    static const QVector<CompletionCandidate> items = {
        // Preprocessor
        {"#include \"\"", "#include \"\"", "M", "包含本地头文件", -1},
        {"#include <>", "#include <>", "M", "包含系统头文件", -1},
        {"#define", "#define ", "M", "宏定义", 0},
        {"#ifndef", "#ifndef ", "M", "条件编译", 0},
        {"#ifdef", "#ifdef ", "M", "条件编译", 0},
        {"#endif", "#endif", "M", "结束条件编译", 0},
        {"#pragma once", "#pragma once", "M", "防止重复包含", 0},

        // C Keywords & Snippets
        {"if", "if ()", "K", "条件分支", -1},
        {"else", "else", "K", "否则分支", 0},
        {"else if", "else if ()", "K", "条件分支", -1},
        {"for", "for (int i = 0; i < ; i++)", "S", "for 循环模板", -6},
        {"while", "while ()", "K", "while 循环", -1},
        {"while (1)", "while (1)", "S", "主循环", 0},
        {"switch", "switch ()", "K", "分支选择", -1},
        {"case", "case :", "K", "分支标签", -1},
        {"default", "default:", "K", "默认分支", 0},
        {"return", "return ", "K", "返回语句", 0},
        {"break", "break;", "K", "跳出循环", 0},
        {"continue", "continue;", "K", "继续循环", 0},
        {"struct", "struct ", "K", "结构体", 0},
        {"typedef", "typedef ", "K", "类型别名", 0},
        {"enum", "enum ", "K", "枚举", 0},
        {"union", "union ", "K", "联合体", 0},
        {"static", "static ", "K", "静态修饰", 0},
        {"const", "const ", "K", "常量修饰", 0},
        {"volatile", "volatile ", "K", "易变修饰（寄存器）", 0},
        {"extern", "extern ", "K", "外部声明", 0},
        {"inline", "inline ", "K", "内联函数", 0},
        {"sizeof", "sizeof()", "K", "求字节大小", -1},
        {"void", "void", "K", "空类型", 0},
        {"int", "int", "K", "整型", 0},
        {"char", "char", "K", "字符型", 0},
        {"short", "short", "K", "短整型", 0},
        {"long", "long", "K", "长整型", 0},
        {"float", "float", "K", "单精度浮点", 0},
        {"double", "double", "K", "双精度浮点", 0},
        {"unsigned", "unsigned ", "K", "无符号", 0},

        // Standard & Embedded C Types
        {"uint8_t", "uint8_t", "T", "无符号 8 位整数", 0},
        {"uint16_t", "uint16_t", "T", "无符号 16 位整数", 0},
        {"uint32_t", "uint32_t", "T", "无符号 32 位整数", 0},
        {"uint64_t", "uint64_t", "T", "无符号 64 位整数", 0},
        {"int8_t", "int8_t", "T", "有符号 8 位整数", 0},
        {"int16_t", "int16_t", "T", "有符号 16 位整数", 0},
        {"int32_t", "int32_t", "T", "有符号 32 位整数", 0},
        {"int64_t", "int64_t", "T", "有符号 64 位整数", 0},
        {"size_t", "size_t", "T", "大小类型", 0},
        {"bool", "bool", "T", "布尔类型", 0},
        {"NULL", "NULL", "M", "空指针", 0},

        // STM32 HAL Common Functions & Types
        {"HAL_Init", "HAL_Init()", "F", "初始化 HAL 库", 0},
        {"HAL_Delay", "HAL_Delay()", "F", "毫秒延时 (ms)", -1},
        {"HAL_GetTick", "HAL_GetTick()", "F", "获取系统滴答 (ms)", 0},
        {"HAL_IncTick", "HAL_IncTick()", "F", "递增系统滴答", 0},
        {"HAL_GPIO_Init", "HAL_GPIO_Init()", "F", "初始化 GPIO 引脚", -1},
        {"HAL_GPIO_DeInit", "HAL_GPIO_DeInit()", "F", "反初始化 GPIO", -1},
        {"HAL_GPIO_WritePin", "HAL_GPIO_WritePin()", "F", "设置 GPIO 电平", -1},
        {"HAL_GPIO_ReadPin", "HAL_GPIO_ReadPin()", "F", "读取 GPIO 电平", -1},
        {"HAL_GPIO_TogglePin", "HAL_GPIO_TogglePin()", "F", "翻转 GPIO 电平", -1},
        {"HAL_UART_Transmit", "HAL_UART_Transmit()", "F", "串口阻塞发送", -1},
        {"HAL_UART_Receive", "HAL_UART_Receive()", "F", "串口阻塞接收", -1},
        {"HAL_UART_Transmit_IT", "HAL_UART_Transmit_IT()", "F", "串口中断发送", -1},
        {"HAL_UART_Receive_IT", "HAL_UART_Receive_IT()", "F", "串口中断接收", -1},
        {"HAL_TIM_Base_Start", "HAL_TIM_Base_Start()", "F", "启动定时器", -1},
        {"HAL_TIM_Base_Start_IT", "HAL_TIM_Base_Start_IT()", "F", "启动定时器中断", -1},
        {"HAL_TIM_PWM_Start", "HAL_TIM_PWM_Start()", "F", "启动 PWM 输出", -1},
        {"HAL_SPI_Transmit", "HAL_SPI_Transmit()", "F", "SPI 发送数据", -1},
        {"HAL_I2C_Master_Transmit", "HAL_I2C_Master_Transmit()", "F", "I2C 主机发送", -1},
        {"HAL_NVIC_SetPriority", "HAL_NVIC_SetPriority()", "F", "设置中断优先级", -1},
        {"HAL_NVIC_EnableIRQ", "HAL_NVIC_EnableIRQ()", "F", "使能外部中断", -1},
        {"__HAL_RCC_GPIOA_CLK_ENABLE", "__HAL_RCC_GPIOA_CLK_ENABLE()", "M", "开启 GPIOA 时钟", 0},
        {"__HAL_RCC_GPIOB_CLK_ENABLE", "__HAL_RCC_GPIOB_CLK_ENABLE()", "M", "开启 GPIOB 时钟", 0},
        {"__HAL_RCC_GPIOC_CLK_ENABLE", "__HAL_RCC_GPIOC_CLK_ENABLE()", "M", "开启 GPIOC 时钟", 0},
        {"__HAL_RCC_GPIOD_CLK_ENABLE", "__HAL_RCC_GPIOD_CLK_ENABLE()", "M", "开启 GPIOD 时钟", 0},
        {"HAL_StatusTypeDef", "HAL_StatusTypeDef", "T", "HAL 状态返回值", 0},
        {"GPIO_InitTypeDef", "GPIO_InitTypeDef", "T", "GPIO 初始化结构体", 0},
        {"GPIO_TypeDef", "GPIO_TypeDef", "T", "GPIO 端口寄存器结构体", 0},
        {"UART_HandleTypeDef", "UART_HandleTypeDef", "T", "UART 句柄结构体", 0},
        {"TIM_HandleTypeDef", "TIM_HandleTypeDef", "T", "TIM 句柄结构体", 0},
        {"SPI_HandleTypeDef", "SPI_HandleTypeDef", "T", "SPI 句柄结构体", 0},
        {"I2C_HandleTypeDef", "I2C_HandleTypeDef", "T", "I2C 句柄结构体", 0},
        {"GPIO_PIN_SET", "GPIO_PIN_SET", "M", "高电平", 0},
        {"GPIO_PIN_RESET", "GPIO_PIN_RESET", "M", "低电平", 0},
        {"GPIO_MODE_OUTPUT_PP", "GPIO_MODE_OUTPUT_PP", "M", "推挽输出", 0},
        {"GPIO_MODE_OUTPUT_OD", "GPIO_MODE_OUTPUT_OD", "M", "开漏输出", 0},
        {"GPIO_MODE_INPUT", "GPIO_MODE_INPUT", "M", "浮空输入", 0},
        {"GPIO_MODE_AF_PP", "GPIO_MODE_AF_PP", "M", "复用推挽输出", 0},
        {"GPIO_NOPULL", "GPIO_NOPULL", "M", "无上下拉", 0},
        {"GPIO_PULLUP", "GPIO_PULLUP", "M", "上拉", 0},
        {"GPIO_PULLDOWN", "GPIO_PULLDOWN", "M", "下拉", 0},
        {"GPIO_SPEED_FREQ_LOW", "GPIO_SPEED_FREQ_LOW", "M", "低速", 0},
        {"GPIO_SPEED_FREQ_MEDIUM", "GPIO_SPEED_FREQ_MEDIUM", "M", "中速", 0},
        {"GPIO_SPEED_FREQ_HIGH", "GPIO_SPEED_FREQ_HIGH", "M", "高速", 0},
        {"GPIOA", "GPIOA", "M", "GPIO 端口 A", 0},
        {"GPIOB", "GPIOB", "M", "GPIO 端口 B", 0},
        {"GPIOC", "GPIOC", "M", "GPIO 端口 C", 0},
        {"GPIOD", "GPIOD", "M", "GPIO 端口 D", 0},
        {"HAL_OK", "HAL_OK", "M", "HAL 执行成功", 0},
        {"HAL_ERROR", "HAL_ERROR", "M", "HAL 执行错误", 0},
        {"HAL_BUSY", "HAL_BUSY", "M", "HAL 外设忙", 0},
        {"HAL_TIMEOUT", "HAL_TIMEOUT", "M", "HAL 超时", 0}
    };
    return items;
}

QVector<CompletionCandidate> builtinCMakeCompletions()
{
    static const QVector<CompletionCandidate> items = {
        {"cmake_minimum_required", "cmake_minimum_required(VERSION 3.16)", "C", "指定最低 CMake 版本", 0},
        {"project", "project()", "C", "定义工程名称与语言", -1},
        {"set", "set()", "C", "设置变量", -1},
        {"unset", "unset()", "C", "取消变量", -1},
        {"option", "option()", "C", "定义开关选项", -1},
        {"add_executable", "add_executable()", "C", "添加可执行目标 (.elf)", -1},
        {"add_library", "add_library()", "C", "添加静态/动态库", -1},
        {"add_definitions", "add_definitions()", "C", "添加全局编译宏", -1},
        {"add_compile_definitions", "add_compile_definitions()", "C", "添加编译宏定义", -1},
        {"add_compile_options", "add_compile_options()", "C", "添加全局编译选项", -1},
        {"add_custom_command", "add_custom_command()", "C", "添加自定义构建命令", -1},
        {"add_custom_target", "add_custom_target()", "C", "添加自定义目标", -1},
        {"add_subdirectory", "add_subdirectory()", "C", "添加子目录", -1},
        {"include", "include()", "C", "包含 .cmake 脚本", -1},
        {"include_directories", "include_directories()", "C", "添加头文件目录", -1},
        {"target_include_directories", "target_include_directories()", "C", "为目标添加头文件目录", -1},
        {"target_compile_options", "target_compile_options()", "C", "为目标添加编译选项", -1},
        {"target_compile_definitions", "target_compile_definitions()", "C", "为目标添加宏定义", -1},
        {"target_link_options", "target_link_options()", "C", "为目标添加链接选项", -1},
        {"target_link_libraries", "target_link_libraries()", "C", "链接依赖库", -1},
        {"target_sources", "target_sources()", "C", "为目标添加源文件", -1},
        {"set_property", "set_property()", "C", "设置属性", -1},
        {"set_target_properties", "set_target_properties()", "C", "设置目标属性", -1},
        {"file", "file()", "C", "文件通配与操作", -1},
        {"list", "list()", "C", "列表过滤与操作", -1},
        {"string", "string()", "C", "字符串操作", -1},
        {"message", "message(STATUS \"\")", "C", "打印配置日志", -2},
        {"find_package", "find_package()", "C", "查找依赖包", -1},
        {"if", "if()", "K", "条件判断", -1},
        {"elseif", "elseif()", "K", "条件分支", -1},
        {"else", "else()", "K", "否则分支", 0},
        {"endif", "endif()", "K", "结束条件判断", 0},
        {"foreach", "foreach()", "K", "循环遍历", -1},
        {"endforeach", "endforeach()", "K", "结束循环", 0},
        {"function", "function()", "K", "定义函数", -1},
        {"endfunction", "endfunction()", "K", "结束函数", 0},

        // CMake Variables
        {"CMAKE_SOURCE_DIR", "CMAKE_SOURCE_DIR", "V", "顶层源码根目录", 0},
        {"CMAKE_CURRENT_SOURCE_DIR", "CMAKE_CURRENT_SOURCE_DIR", "V", "当前源码目录", 0},
        {"CMAKE_BINARY_DIR", "CMAKE_BINARY_DIR", "V", "构建输出目录", 0},
        {"CMAKE_C_COMPILER", "CMAKE_C_COMPILER", "V", "C 编译器", 0},
        {"CMAKE_ASM_COMPILER", "CMAKE_ASM_COMPILER", "V", "汇编器", 0},
        {"CMAKE_OBJCOPY", "CMAKE_OBJCOPY", "V", "objcopy 工具", 0},
        {"CMAKE_SIZE", "CMAKE_SIZE", "V", "固件大小统计工具", 0},
        {"CMAKE_TOOLCHAIN_FILE", "CMAKE_TOOLCHAIN_FILE", "V", "交叉编译工具链文件", 0},
        {"CMAKE_SYSTEM_NAME", "CMAKE_SYSTEM_NAME", "V", "目标系统名 (Generic)", 0},
        {"CMAKE_SYSTEM_PROCESSOR", "CMAKE_SYSTEM_PROCESSOR", "V", "目标架构 (arm)", 0},

        // CMake Keywords
        {"GLOB_RECURSE", "GLOB_RECURSE ", "K", "递归匹配文件", 0},
        {"PRIVATE", "PRIVATE", "K", "目标私有属性", 0},
        {"PUBLIC", "PUBLIC", "K", "目标公有属性", 0},
        {"INTERFACE", "INTERFACE", "K", "接口传递属性", 0},
        {"POST_BUILD", "POST_BUILD", "K", "构建后执行", 0},
        {"COMMAND", "COMMAND ", "K", "命令子句", 0},
        {"COMMENT", "COMMENT \"\"", "K", "注释输出", -1},
        {"FILTER", "FILTER ", "K", "列表过滤", 0},
        {"EXCLUDE", "EXCLUDE ", "K", "排除匹配项", 0},
        {"REGEX", "REGEX \"\"", "K", "正则表达式", -1},
        {"TARGET", "TARGET ", "K", "目标关键字", 0},
        {"PROPERTY", "PROPERTY ", "K", "属性关键字", 0},
        {"C_STANDARD", "C_STANDARD 11", "K", "C 语言标准", 0}
    };
    return items;
}
} // namespace

QVariantList CodeEditorEngine::completionsFor(const QString &text,
                                              int cursorPos,
                                              const QString &projectRoot,
                                              bool forceTrigger,
                                              const QString &currentFilePath) const
{
    QVariantList out;
    if (m_language != QStringLiteral("c") && m_language != QStringLiteral("cmake"))
        return out;

    // Special mode: #include "..." or #include <...> header path completion
    if (m_language == QStringLiteral("c")) {
        const IncludeCompletionContext incCtx = detectIncludeContext(text, cursorPos);
        if (incCtx.active) {
            struct HeaderCandidate {
                QString label;
                QString insertText;
                QString detail;
                int cursorOffset = 0;
                int score = 0;
                int tier = 0; // 0 = user/driver/stdlib, 1 = HAL, 2 = CMSIS
            };
            QVector<HeaderCandidate> hdrMatches;
            QSet<QString> seenKeys;

            const QString query = incCtx.prefix;
            const QString lowerQuery = query.toLower();
            const bool hasSlash = query.contains(QLatin1Char('/'));
            const QString closingSuffix = incCtx.hasClosingDelim ? QString() : QString(incCtx.closeDelim);
            const int moveAfterClose = incCtx.hasClosingDelim ? 1 : 0;

            auto considerHeader = [&](const QString &displayName,
                                      const QString &relPath,
                                      const QString &detail,
                                      int tier) {
                const QString candidateText = hasSlash ? relPath : displayName;
                const QString dedupKey = candidateText + QLatin1Char('|') + detail;
                if (seenKeys.contains(dedupKey))
                    return;

                const QString lowerName = displayName.toLower();
                const QString lowerRel = relPath.toLower();
                int matchScore = -1;
                if (lowerQuery.isEmpty()) {
                    matchScore = 10;
                } else if (lowerName.startsWith(lowerQuery)) {
                    matchScore = 0;
                } else if (lowerRel.startsWith(lowerQuery)) {
                    matchScore = 1;
                } else if (lowerName.contains(lowerQuery)) {
                    matchScore = 2;
                } else if (lowerRel.contains(lowerQuery)) {
                    matchScore = 3;
                } else {
                    return;
                }

                seenKeys.insert(dedupKey);
                HeaderCandidate hc;
                hc.label = candidateText;
                hc.insertText = candidateText + closingSuffix;
                hc.detail = detail;
                hc.cursorOffset = moveAfterClose;
                hc.score = matchScore * 10 + tier * 3;
                hc.tier = tier;
                hdrMatches.append(hc);
            };

            // Standard C headers for #include <...>
            if (incCtx.openDelim == QLatin1Char('<')) {
                static const QStringList stdHeaders = {
                    QStringLiteral("stdint.h"), QStringLiteral("stdbool.h"), QStringLiteral("stddef.h"),
                    QStringLiteral("stdio.h"),  QStringLiteral("stdlib.h"),  QStringLiteral("string.h"),
                    QStringLiteral("math.h"),   QStringLiteral("ctype.h"),   QStringLiteral("stdarg.h"),
                    QStringLiteral("limits.h"), QStringLiteral("inttypes.h"), QStringLiteral("errno.h"),
                    QStringLiteral("assert.h"), QStringLiteral("time.h")
                };
                for (const QString &sh : stdHeaders)
                    considerHeader(sh, sh, QStringLiteral("C 标准库"), 0);
            }

            if (!projectRoot.isEmpty() && QDir(projectRoot).exists()) {
                const QDir rootDir(projectRoot);
                const QString curCanon = currentFilePath.isEmpty() ? QString() : QFileInfo(currentFilePath).canonicalFilePath();
                QDirIterator it(projectRoot,
                                {QStringLiteral("*.h"), QStringLiteral("*.hpp")},
                                QDir::Files | QDir::NoDotAndDotDot,
                                QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    const QString absPath = it.next();
                    if (absPath.contains(QStringLiteral("/build/"))
                        || absPath.contains(QStringLiteral("/.git/"))
                        || absPath.contains(QStringLiteral("/CMakeFiles/"))) {
                        continue;
                    }
                    const QString canon = QFileInfo(absPath).canonicalFilePath();
                    if (!curCanon.isEmpty() && canon == curCanon)
                        continue;

                    const QString rel = rootDir.relativeFilePath(absPath);
                    const QFileInfo fi(absPath);
                    const QString fileName = fi.fileName();
                    const QString parentRel = QFileInfo(rel).path();
                    const QString displayDir = (parentRel == QStringLiteral(".")) ? QStringLiteral("项目根目录") : parentRel;

                    int tier = 0;
                    if (rel.startsWith(QStringLiteral("Drivers/CMSIS/"), Qt::CaseInsensitive))
                        tier = 2;
                    else if (isOfficialStDriverPath(rel))
                        tier = 1;

                    // When user types a subpath like "DHT11/d", also offer relative-to-Drivers form
                    QString relForSlash = rel;
                    if (hasSlash && rel.startsWith(QStringLiteral("Drivers/"), Qt::CaseInsensitive)
                        && !lowerQuery.startsWith(QStringLiteral("drivers/"))) {
                        relForSlash = rel.mid(8);
                    }
                    considerHeader(fileName, relForSlash, displayDir, tier);
                }
            }

            std::sort(hdrMatches.begin(), hdrMatches.end(), [](const HeaderCandidate &a, const HeaderCandidate &b) {
                if (a.score != b.score)
                    return a.score < b.score;
                if (a.label.length() != b.label.length())
                    return a.label.length() < b.label.length();
                return QString::compare(a.label, b.label, Qt::CaseInsensitive) < 0;
            });

            const int limit = qMin(hdrMatches.size(), 20);
            for (int i = 0; i < limit; ++i) {
                const HeaderCandidate &hc = hdrMatches.at(i);
                QVariantMap m;
                m[QStringLiteral("label")] = hc.label;
                m[QStringLiteral("insertText")] = hc.insertText;
                m[QStringLiteral("kind")] = QStringLiteral("H");
                m[QStringLiteral("detail")] = hc.detail;
                m[QStringLiteral("cursorOffset")] = hc.cursorOffset;
                out.append(m);
            }
            return out;
        }
    }

    const QVariantMap pInfo = prefixInfo(text, cursorPos);
    const QString prefix = pInfo.value(QStringLiteral("prefix")).toString();
    const int prefixStart = pInfo.value(QStringLiteral("start")).toInt();

    // Auto-trigger requires >=2 chars (or '#' for C directives), Ctrl+Space triggers with >=0 chars
    const bool isDirectiveTrigger = (m_language == QStringLiteral("c") && prefix.startsWith(QLatin1Char('#')));
    if (!forceTrigger && !isDirectiveTrigger && prefix.length() < 2)
        return out;

    QVector<CompletionCandidate> pool = (m_language == QStringLiteral("cmake"))
        ? builtinCMakeCompletions()
        : builtinCCompletions();

    QSet<QString> seen;
    for (const CompletionCandidate &c : pool)
        seen.insert(c.label);

    // Collect identifiers from the current document
    static const QRegularExpression identRe(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]{2,})\\b"));
    QRegularExpressionMatchIterator it = identRe.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart(1) == prefixStart)
            continue; // skip the token currently being typed
        const QString word = m.captured(1);
        if (!seen.contains(word)) {
            seen.insert(word);
            const bool isMacroStyle = (word == word.toUpper() && word.contains(QLatin1Char('_')));
            pool.append({word, word, isMacroStyle ? QStringLiteral("M") : QStringLiteral("V"), QStringLiteral("当前文件"), 0});
        }
    }

    // For C files: scan #include'd headers (including unsaved buffers) + all user & custom driver headers across the project
    if (m_language == QStringLiteral("c") && !projectRoot.isEmpty() && !prefix.startsWith(QLatin1Char('#'))) {
        QStringList orderedHeaders;
        QSet<QString> headerSet;

        auto enqueueHeader = [&](const QString &absPath) {
            if (absPath.isEmpty())
                return;
            const QString canon = QFileInfo(absPath).canonicalFilePath();
            const QString key = canon.isEmpty() ? QDir::cleanPath(absPath) : canon;
            if (!headerSet.contains(key)) {
                headerSet.insert(key);
                orderedHeaders.append(key);
            }
        };

        // 1) Directly #include "..." / <...> headers in current file (+ 1 level of nested local includes)
        static const QRegularExpression includeLineRe(
            QStringLiteral("^[ \\t]*#[ \\t]*include[ \\t]*[\"<]([^\">\\r\\n]+)[\">]"),
            QRegularExpression::MultilineOption);
        QStringList firstLevelHeaders;
        QRegularExpressionMatchIterator incIt = includeLineRe.globalMatch(text);
        while (incIt.hasNext()) {
            const QString incName = incIt.next().captured(1).trimmed();
            const QString resolved = resolveHeaderPathForCompletion(incName, currentFilePath, projectRoot);
            if (!resolved.isEmpty()) {
                enqueueHeader(resolved);
                firstLevelHeaders.append(resolved);
            }
        }
        for (const QString &hPath : firstLevelHeaders) {
            QString hText;
            auto openIt = m_openBuffers.constFind(hPath);
            if (openIt != m_openBuffers.constEnd()) {
                hText = openIt.value();
            } else {
                QFile hf(hPath);
                if (hf.size() <= 256 * 1024 && hf.open(QIODevice::ReadOnly))
                    hText = QString::fromUtf8(hf.readAll());
            }
            if (hText.isEmpty())
                continue;
            QRegularExpressionMatchIterator subIt = includeLineRe.globalMatch(hText);
            while (subIt.hasNext()) {
                const QString subName = subIt.next().captured(1).trimmed();
                const QString subResolved = resolveHeaderPathForCompletion(subName, hPath, projectRoot);
                if (!subResolved.isEmpty())
                    enqueueHeader(subResolved);
            }
        }

        // 2) All project user & custom driver headers (including all Drivers/<CustomDriver> folders)
        if (QDir(projectRoot).exists()) {
            const QDir rootDir(projectRoot);
            QDirIterator dit(projectRoot,
                             {QStringLiteral("*.h"), QStringLiteral("*.hpp")},
                             QDir::Files | QDir::NoDotAndDotDot,
                             QDirIterator::Subdirectories);
            int userHeaderCount = 0;
            while (dit.hasNext() && userHeaderCount < 120) {
                const QString hPath = dit.next();
                if (hPath.contains(QStringLiteral("/build/"))
                    || hPath.contains(QStringLiteral("/.git/"))
                    || hPath.contains(QStringLiteral("/CMakeFiles/"))) {
                    continue;
                }
                const QString rel = rootDir.relativeFilePath(hPath);
                if (isOfficialStDriverPath(rel))
                    continue;
                enqueueHeader(hPath);
                ++userHeaderCount;
            }
        }

        // Parse (or load from mtime cache / unsaved open buffer) and merge symbols
        for (const QString &hPath : orderedHeaders) {
            const QString hName = QFileInfo(hPath).fileName();
            QVariantList symbols;

            auto openIt = m_openBuffers.constFind(hPath);
            if (openIt != m_openBuffers.constEnd()) {
                symbols = extractHeaderSymbols(openIt.value(), hName);
            } else {
                const QFileInfo fi(hPath);
                if (!fi.exists() || fi.size() > 256 * 1024)
                    continue;
                const qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
                const qint64 sz = fi.size();
                auto cacheIt = m_headerSymbolCache.constFind(hPath);
                if (cacheIt != m_headerSymbolCache.constEnd()
                    && cacheIt->mtimeMs == mtime
                    && cacheIt->fileSize == sz) {
                    symbols = cacheIt->symbols;
                } else {
                    QFile hf(hPath);
                    if (!hf.open(QIODevice::ReadOnly))
                        continue;
                    symbols = extractHeaderSymbols(QString::fromUtf8(hf.readAll()), hName);
                    if (m_headerSymbolCache.size() > 256)
                        m_headerSymbolCache.clear();
                    m_headerSymbolCache.insert(hPath, {mtime, sz, symbols});
                }
            }

            for (const QVariant &v : symbols) {
                const QVariantMap sm = v.toMap();
                const QString label = sm.value(QStringLiteral("label")).toString();
                if (!seen.contains(label)) {
                    seen.insert(label);
                    pool.append({
                        label,
                        sm.value(QStringLiteral("insertText")).toString(),
                        sm.value(QStringLiteral("kind")).toString(),
                        sm.value(QStringLiteral("detail")).toString(),
                        sm.value(QStringLiteral("cursorOffset")).toInt()
                    });
                }
            }
        }
    }

    // Score and filter candidates
    struct Scored {
        CompletionCandidate item;
        int score = 0;
    };
    QVector<Scored> matches;
    const QString lowerPrefix = prefix.toLower();

    for (const CompletionCandidate &cand : pool) {
        if (prefix.isEmpty()) {
            matches.append({cand, 10});
            continue;
        }
        if (cand.label == prefix)
            continue; // already complete

        const QString lowerLabel = cand.label.toLower();
        if (cand.label.startsWith(prefix)) {
            matches.append({cand, 0});
        } else if (lowerLabel.startsWith(lowerPrefix)) {
            matches.append({cand, 1});
        } else if (lowerLabel.contains(lowerPrefix)) {
            matches.append({cand, 2});
        }
    }

    std::sort(matches.begin(), matches.end(), [](const Scored &a, const Scored &b) {
        if (a.score != b.score)
            return a.score < b.score;
        if (a.item.label.length() != b.item.label.length())
            return a.item.label.length() < b.item.label.length();
        return QString::compare(a.item.label, b.item.label, Qt::CaseInsensitive) < 0;
    });

    const int limit = qMin(matches.size(), 16);
    for (int i = 0; i < limit; ++i) {
        const CompletionCandidate &c = matches.at(i).item;
        QVariantMap m;
        m[QStringLiteral("label")] = c.label;
        m[QStringLiteral("insertText")] = c.insertText;
        m[QStringLiteral("kind")] = c.kind;
        m[QStringLiteral("detail")] = c.detail;
        m[QStringLiteral("cursorOffset")] = c.cursorOffset;
        out.append(m);
    }

    return out;
}

// =============================================================================
// Go to Definition / Open Header (Ctrl+Click / Cmd+Click / F12)
// =============================================================================
namespace {
QString findHeaderInProject(const QString &headerName, const QString &currentFilePath, const QString &projectRoot)
{
    if (headerName.isEmpty())
        return {};

    // 1. Relative to current file's directory
    if (!currentFilePath.isEmpty()) {
        const QString sibling = QFileInfo(currentFilePath).dir().filePath(headerName);
        if (QFileInfo::exists(sibling) && QFileInfo(sibling).isFile())
            return QFileInfo(sibling).canonicalFilePath();
    }

    // 2. Relative to project root & common STM32/CubeMX include folders
    if (!projectRoot.isEmpty()) {
        QDir root(projectRoot);
        const QStringList commonDirs = {
            projectRoot,
            root.filePath(QStringLiteral("Core/Inc")),
            root.filePath(QStringLiteral("User/Inc")),
            root.filePath(QStringLiteral("Inc")),
            root.filePath(QStringLiteral("Drivers/CMSIS/Include"))
        };
        for (const QString &d : commonDirs) {
            const QString cand = QDir(d).filePath(headerName);
            if (QFileInfo::exists(cand) && QFileInfo(cand).isFile())
                return QFileInfo(cand).canonicalFilePath();
        }

        // Fast recursive search inside project (skip build/ and hidden dirs)
        const QString targetFileName = QFileInfo(headerName).fileName();
        QDirIterator it(projectRoot, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString p = it.next();
            if (p.contains(QStringLiteral("/build/")) || p.contains(QStringLiteral("/.git/")))
                continue;
            if (QFileInfo(p).fileName() == targetFileName) {
                if (p.endsWith(QLatin1Char('/') + headerName) || targetFileName == headerName)
                    return QFileInfo(p).canonicalFilePath();
            }
        }
    }

    // 3. ARM GCC sysroot standard headers (e.g., <stdint.h>, <stdio.h>)
    const QStringList searchPaths = {
        QStringLiteral("/opt/homebrew/bin"),
        QStringLiteral("/usr/local/bin")
    };
    const QString gccPath = QStandardPaths::findExecutable(QStringLiteral("arm-none-eabi-gcc"), searchPaths);
    if (!gccPath.isEmpty()) {
        const QString realGcc = QFileInfo(gccPath).canonicalFilePath();
        const QDir gccBinDir = QFileInfo(realGcc.isEmpty() ? gccPath : realGcc).dir();
        const QStringList sysIncludeDirs = {
            gccBinDir.filePath(QStringLiteral("../arm-none-eabi/include")),
            gccBinDir.filePath(QStringLiteral("../lib/gcc/arm-none-eabi"))
        };
        for (const QString &incDir : sysIncludeDirs) {
            const QString direct = QDir(incDir).filePath(headerName);
            if (QFileInfo::exists(direct) && QFileInfo(direct).isFile())
                return QFileInfo(direct).canonicalFilePath();
        }
    }

    return {};
}

struct SymbolHit {
    QString filePath;
    int line = 0;
    int priority = 99; // lower is better: 1=func def, 2=macro, 3=typedef/struct, 4=func decl, 5=var
    QString kind;
};

void scanFileForSymbol(const QString &filePath,
                       const QString &content,
                       const QString &symbol,
                       bool isHeader,
                       bool isCurrentFile,
                       int currentLine,
                       SymbolHit &bestHit)
{
    if (bestHit.priority == 1 && !isCurrentFile)
        return;

    const QString esc = QRegularExpression::escape(symbol);
    const QRegularExpression wordRe(QStringLiteral("\\b") + esc + QStringLiteral("\\b"));
    const QRegularExpression macroRe(QStringLiteral("^\\s*#\\s*define\\s+") + esc + QStringLiteral("\\b"));
    const QRegularExpression structRe(QStringLiteral("^\\s*(?:typedef\\s+)?(?:struct|enum|union)\\s+") + esc + QStringLiteral("\\b"));
    const QRegularExpression typedefEndRe(QStringLiteral("\\}\\s*") + esc + QStringLiteral("\\s*;"));
    const QRegularExpression typedefSingleRe(QStringLiteral("^\\s*typedef\\b[^;]*\\b") + esc + QStringLiteral("\\s*;"));
    const QRegularExpression funcSigRe(QStringLiteral("^\\s*(?:[A-Za-z_][A-Za-z0-9_*\\s]+\\s+)?\\*?\\b") + esc + QStringLiteral("\\s*\\("));
    const QRegularExpression controlKeywordRe(QStringLiteral("^\\s*(?:if|else\\s+if|for|while|switch|return|sizeof|case)\\b"));

    const QStringList lines = content.split(QLatin1Char('\n'));
    const int n = lines.size();

    for (int i = 0; i < n; ++i) {
        const QString &line = lines.at(i);
        if (!line.contains(symbol))
            continue;
        if (!wordRe.match(line).hasMatch())
            continue;

        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QStringLiteral("//")) || trimmed.startsWith(QStringLiteral("*")) || trimmed.startsWith(QStringLiteral("/*")))
            continue;

        const int lineNo = i + 1;

        // 1. Macro definition: #define SYMBOL ...
        if (macroRe.match(line).hasMatch()) {
            const int prio = (isCurrentFile && lineNo == currentLine) ? 8 : 2;
            if (prio < bestHit.priority)
                bestHit = {filePath, lineNo, prio, QStringLiteral("macro")};
            continue;
        }

        // 2. Typedef / struct / enum definition
        if (typedefEndRe.match(line).hasMatch() || structRe.match(line).hasMatch() || typedefSingleRe.match(line).hasMatch()) {
            const int prio = (isCurrentFile && lineNo == currentLine) ? 8 : 3;
            if (prio < bestHit.priority)
                bestHit = {filePath, lineNo, prio, QStringLiteral("type")};
            continue;
        }

        // 3. Function definition or prototype declaration
        if (!controlKeywordRe.match(trimmed).hasMatch() && funcSigRe.match(line).hasMatch()) {
            // Skip plain function calls like "    HAL_Delay(100);" (no return type before name, or has '=' before name)
            const int symIdx = line.indexOf(symbol);
            const QString beforeSym = line.left(symIdx).trimmed();
            if (beforeSym.contains(QLatin1Char('=')) || beforeSym.contains(QLatin1Char('(')) || beforeSym.contains(QLatin1Char(',')))
                continue;

            // Gather multi-line signature up to '{' or ';' (up to 6 lines ahead)
            QString sig = trimmed;
            int j = i;
            while (j + 1 < n && j < i + 6 && !sig.contains(QLatin1Char('{')) && !sig.contains(QLatin1Char(';'))) {
                ++j;
                sig.append(QLatin1Char(' '));
                sig.append(lines.at(j).trimmed());
            }

            if (sig.contains(QLatin1Char('{')) && !sig.section(QLatin1Char('{'), 0, 0).contains(QLatin1Char(';'))) {
                // Real function definition!
                // If cursor is already on this definition line, skip so we can jump to its header declaration instead.
                if (isCurrentFile && lineNo == currentLine)
                    continue;
                const int prio = isHeader ? 2 : 1;
                if (prio < bestHit.priority) {
                    bestHit = {filePath, lineNo, prio, QStringLiteral("definition")};
                    if (prio == 1)
                        return;
                }
            } else if (sig.contains(QLatin1Char(';')) && !beforeSym.isEmpty()) {
                // Function declaration in header or forward declaration
                if (isCurrentFile && lineNo == currentLine)
                    continue;
                const int prio = isHeader ? 4 : 5;
                if (prio < bestHit.priority)
                    bestHit = {filePath, lineNo, prio, QStringLiteral("declaration")};
            }
        }
    }
}
} // namespace

QVariantMap CodeEditorEngine::resolveSymbolAt(const QString &text,
                                              int cursorPos,
                                              const QString &currentFilePath,
                                              const QString &projectRoot) const
{
    QVariantMap res;
    res[QStringLiteral("found")] = false;

    if (text.isEmpty() || cursorPos < 0 || cursorPos > text.length())
        return res;

    const QVariantMap lc = lineColumnAt(text, cursorPos);
    const int curLine = lc.value(QStringLiteral("line")).toInt();
    const int lineStart = lc.value(QStringLiteral("lineStart")).toInt();
    const int lineEnd = lc.value(QStringLiteral("lineEnd")).toInt();
    const QString lineText = text.mid(lineStart, lineEnd - lineStart);

    // -------------------------------------------------------------------------
    // Case 1: C/C++ #include "file.h" or #include <file.h>
    // -------------------------------------------------------------------------
    if (m_language == QStringLiteral("c")) {
        static const QRegularExpression incRe(QStringLiteral("^\\s*#\\s*include\\s*[\"<]([^\">]+)[\">]"));
        const QRegularExpressionMatch incMatch = incRe.match(lineText);
        if (incMatch.hasMatch()) {
            const QString headerName = incMatch.captured(1).trimmed();
            const QString resolved = findHeaderInProject(headerName, currentFilePath, projectRoot);
            if (!resolved.isEmpty()) {
                res[QStringLiteral("found")] = true;
                res[QStringLiteral("filePath")] = resolved;
                res[QStringLiteral("line")] = 1;
                res[QStringLiteral("symbol")] = headerName;
                res[QStringLiteral("kind")] = QStringLiteral("header");
                return res;
            }
            res[QStringLiteral("symbol")] = headerName;
            res[QStringLiteral("error")] = QStringLiteral("未找到头文件：%1").arg(headerName);
            return res;
        }
    }

    // -------------------------------------------------------------------------
    // Case 2: CMake paths (add_subdirectory, include, source file paths)
    // -------------------------------------------------------------------------
    if (m_language == QStringLiteral("cmake") && !projectRoot.isEmpty()) {
        int s = cursorPos;
        int e = cursorPos;
        auto isPathChar = [](QChar c) {
            return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('-')
                   || c == QLatin1Char('.') || c == QLatin1Char('/');
        };
        while (s > lineStart && isPathChar(text.at(s - 1)))
            --s;
        while (e < lineEnd && isPathChar(text.at(e)))
            ++e;
        const QString token = text.mid(s, e - s);
        if (!token.isEmpty()) {
            QDir baseDir = currentFilePath.isEmpty() ? QDir(projectRoot) : QFileInfo(currentFilePath).dir();
            QStringList candidates = {
                baseDir.filePath(token),
                QDir(projectRoot).filePath(token),
                baseDir.filePath(token + QStringLiteral("/CMakeLists.txt")),
                QDir(projectRoot).filePath(token + QStringLiteral("/CMakeLists.txt"))
            };
            for (const QString &cand : candidates) {
                QFileInfo fi(cand);
                if (fi.exists() && fi.isFile()) {
                    res[QStringLiteral("found")] = true;
                    res[QStringLiteral("filePath")] = fi.canonicalFilePath();
                    res[QStringLiteral("line")] = 1;
                    res[QStringLiteral("symbol")] = token;
                    res[QStringLiteral("kind")] = QStringLiteral("file");
                    return res;
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // Case 3: Extract identifier under cursor & locate definition in project
    // -------------------------------------------------------------------------
    int start = qBound(0, cursorPos, text.length());
    int end = start;
    auto isIdentChar = [](QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); };

    if (start > 0 && (start == text.length() || !isIdentChar(text.at(start))) && isIdentChar(text.at(start - 1))) {
        --start;
        end = start;
    }
    if (start >= text.length() || !isIdentChar(text.at(start)))
        return res;

    while (start > 0 && isIdentChar(text.at(start - 1)))
        --start;
    while (end < text.length() && isIdentChar(text.at(end)))
        ++end;

    const QString symbol = text.mid(start, end - start);
    if (symbol.length() < 2)
        return res;

    // Skip plain C keywords
    static const QSet<QString> kSkipKeywords = {
        QStringLiteral("if"), QStringLiteral("else"), QStringLiteral("for"), QStringLiteral("while"),
        QStringLiteral("do"), QStringLiteral("switch"), QStringLiteral("case"), QStringLiteral("break"),
        QStringLiteral("continue"), QStringLiteral("return"), QStringLiteral("void"), QStringLiteral("int"),
        QStringLiteral("char"), QStringLiteral("short"), QStringLiteral("long"), QStringLiteral("float"),
        QStringLiteral("double"), QStringLiteral("const"), QStringLiteral("static"), QStringLiteral("extern"),
        QStringLiteral("volatile"), QStringLiteral("struct"), QStringLiteral("enum"), QStringLiteral("typedef"),
        QStringLiteral("sizeof"), QStringLiteral("unsigned"), QStringLiteral("signed")
    };
    if (kSkipKeywords.contains(symbol))
        return res;

    const QString curCanon = currentFilePath.isEmpty() ? QString() : QFileInfo(currentFilePath).canonicalFilePath();
    const bool curIsHeader = curCanon.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
                             || curCanon.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive);

    SymbolHit bestHit;

    // 3a. Scan current file first
    if (!curCanon.isEmpty()) {
        scanFileForSymbol(curCanon, text, symbol, curIsHeader, true, curLine, bestHit);
    }

    // 3b. Scan project C/H files (User/Core first, then Drivers/HAL/CMSIS)
    if (!projectRoot.isEmpty() && bestHit.priority > 1) {
        QStringList userFiles;
        QStringList driverFiles;

        QDirIterator it(projectRoot,
                        {QStringLiteral("*.c"), QStringLiteral("*.h"), QStringLiteral("*.cpp"), QStringLiteral("*.hpp")},
                        QDir::Files | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);

        while (it.hasNext()) {
            const QString p = it.next();
            if (p.contains(QStringLiteral("/build/")) || p.contains(QStringLiteral("/.git/")))
                continue;
            const QString canon = QFileInfo(p).canonicalFilePath();
            if (canon == curCanon)
                continue;
            if (p.contains(QStringLiteral("/Drivers/")))
                driverFiles.append(canon);
            else
                userFiles.append(canon);
        }

        // Prefer .c files before .h files within each bucket so definitions win immediately
        auto sortSourcesFirst = [](QStringList &list) {
            std::sort(list.begin(), list.end(), [](const QString &a, const QString &b) {
                const bool aIsC = a.endsWith(QStringLiteral(".c"), Qt::CaseInsensitive) || a.endsWith(QStringLiteral(".cpp"), Qt::CaseInsensitive);
                const bool bIsC = b.endsWith(QStringLiteral(".c"), Qt::CaseInsensitive) || b.endsWith(QStringLiteral(".cpp"), Qt::CaseInsensitive);
                if (aIsC != bIsC)
                    return aIsC > bIsC;
                return a < b;
            });
        };
        sortSourcesFirst(userFiles);
        sortSourcesFirst(driverFiles);

        const QByteArray symBytes = symbol.toUtf8();
        auto scanBucket = [&](const QStringList &files) {
            for (const QString &fp : files) {
                QFile f(fp);
                if (f.size() > 2 * 1024 * 1024 || !f.open(QIODevice::ReadOnly))
                    continue;
                const QByteArray raw = f.readAll();
                f.close();
                if (!raw.contains(symBytes))
                    continue;

                const bool isH = fp.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
                                 || fp.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive);
                scanFileForSymbol(fp, QString::fromUtf8(raw), symbol, isH, false, -1, bestHit);
                if (bestHit.priority == 1)
                    return;
            }
        };

        scanBucket(userFiles);
        if (bestHit.priority > 1)
            scanBucket(driverFiles);
    }

    if (bestHit.line > 0 && !bestHit.filePath.isEmpty()) {
        res[QStringLiteral("found")] = true;
        res[QStringLiteral("filePath")] = bestHit.filePath;
        res[QStringLiteral("line")] = bestHit.line;
        res[QStringLiteral("symbol")] = symbol;
        res[QStringLiteral("kind")] = bestHit.kind;
        return res;
    }

    res[QStringLiteral("symbol")] = symbol;
    res[QStringLiteral("error")] = QStringLiteral("未在项目中找到 \"%1\" 的定义或声明").arg(symbol);
    return res;
}

// =============================================================================
// Function Parameter Signature Help (e.g. HAL_GPIO_WritePin(GPIOx, Pin, State))
// =============================================================================
namespace {

struct CallContext {
    bool found = false;
    QString funcName;
    int openParenPos = -1;
    int activeParam = 0;
};

CallContext findEnclosingCall(const QString &text, int cursorPos)
{
    CallContext ctx;
    if (text.isEmpty() || cursorPos <= 0 || cursorPos > text.length())
        return ctx;

    const int scanFloor = qMax(0, cursorPos - 2500);
    int parenDepth = 0;
    int bracketDepth = 0;
    int braceDepth = 0;
    int commaCount = 0;

    // Walk backward from cursorPos - 1, skipping string/char literals & comments
    int i = cursorPos - 1;
    while (i >= scanFloor) {
        const QChar ch = text.at(i);

        // Skip single-line comment if we happen to start inside one? (Rarely needed when scanning backwards across lines)
        // Skip string/char literals backwards
        if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
            const QChar quote = ch;
            --i;
            while (i >= scanFloor) {
                if (text.at(i) == quote) {
                    int bs = 0;
                    int k = i - 1;
                    while (k >= scanFloor && text.at(k) == QLatin1Char('\\')) {
                        ++bs;
                        --k;
                    }
                    if ((bs % 2) == 0)
                        break;
                }
                --i;
            }
            --i;
            continue;
        }

        // Skip block comments backwards: /* ... */
        if (ch == QLatin1Char('/') && i > scanFloor && text.at(i - 1) == QLatin1Char('*')) {
            i -= 2;
            while (i > scanFloor) {
                if (text.at(i) == QLatin1Char('*') && text.at(i - 1) == QLatin1Char('/')) {
                    i -= 2;
                    break;
                }
                --i;
            }
            continue;
        }

        if (ch == QLatin1Char(')')) {
            ++parenDepth;
        } else if (ch == QLatin1Char('(')) {
            if (parenDepth > 0) {
                --parenDepth;
            } else {
                // Found enclosing '('! Extract identifier before '('
                int nameEnd = i;
                while (nameEnd > scanFloor && text.at(nameEnd - 1).isSpace())
                    --nameEnd;
                int nameStart = nameEnd;
                while (nameStart > scanFloor) {
                    const QChar nc = text.at(nameStart - 1);
                    if (nc.isLetterOrNumber() || nc == QLatin1Char('_'))
                        --nameStart;
                    else
                        break;
                }
                const QString name = text.mid(nameStart, nameEnd - nameStart);
                static const QSet<QString> kNonCallKeywords = {
                    QStringLiteral("if"), QStringLiteral("else"), QStringLiteral("for"),
                    QStringLiteral("while"), QStringLiteral("switch"), QStringLiteral("return"),
                    QStringLiteral("sizeof"), QStringLiteral("typeof"), QStringLiteral("defined"),
                    QStringLiteral("__attribute__"), QStringLiteral("alignof"), QStringLiteral("_Static_assert")
                };
                if (!name.isEmpty() && !name.at(0).isDigit() && !kNonCallKeywords.contains(name)) {
                    ctx.found = true;
                    ctx.funcName = name;
                    ctx.openParenPos = i;
                    ctx.activeParam = commaCount;
                    return ctx;
                }
                // Grouping paren like "(a + b)" -> keep scanning outward in case it's inside foo((a + b), |)
                commaCount = 0;
            }
        } else if (ch == QLatin1Char(']')) {
            ++bracketDepth;
        } else if (ch == QLatin1Char('[')) {
            if (bracketDepth > 0)
                --bracketDepth;
        } else if (ch == QLatin1Char('}')) {
            ++braceDepth;
        } else if (ch == QLatin1Char('{')) {
            if (braceDepth > 0)
                --braceDepth;
            else
                return ctx; // Hit enclosing block start
        } else if (ch == QLatin1Char(';')) {
            if (parenDepth == 0 && bracketDepth == 0 && braceDepth == 0)
                return ctx; // Hit previous statement terminator
        } else if (ch == QLatin1Char(',')) {
            if (parenDepth == 0 && bracketDepth == 0 && braceDepth == 0)
                ++commaCount;
        }

        --i;
    }
    return ctx;
}

QStringList splitParameterList(const QString &rawParams)
{
    QString cleaned = rawParams;
    // Strip /* ... */ and // ... comments inside parameter list
    static const QRegularExpression blockCommentRe(QStringLiteral("/\\*.*?\\*/"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression lineCommentRe(QStringLiteral("//[^\\n]*"));
    cleaned.remove(blockCommentRe);
    cleaned.remove(lineCommentRe);
    cleaned.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    cleaned = cleaned.trimmed();

    if (cleaned.isEmpty())
        return {};
    if (cleaned == QStringLiteral("void"))
        return {QStringLiteral("void")};

    QStringList params;
    QString cur;
    int depth = 0;
    for (int i = 0; i < cleaned.size(); ++i) {
        const QChar c = cleaned.at(i);
        if (c == QLatin1Char('(') || c == QLatin1Char('[') || c == QLatin1Char('<')) {
            ++depth;
            cur.append(c);
        } else if (c == QLatin1Char(')') || c == QLatin1Char(']') || c == QLatin1Char('>')) {
            if (depth > 0)
                --depth;
            cur.append(c);
        } else if (c == QLatin1Char(',') && depth == 0) {
            const QString t = cur.trimmed();
            if (!t.isEmpty())
                params.append(t);
            cur.clear();
        } else {
            cur.append(c);
        }
    }
    const QString tail = cur.trimmed();
    if (!tail.isEmpty())
        params.append(tail);
    return params;
}

QString extractBriefCommentAbove(const QStringList &lines, int declLineIndex)
{
    const int floor = qMax(0, declLineIndex - 16);
    static const QRegularExpression briefRe(QStringLiteral("@brief\\s+(.+)$"));
    for (int k = declLineIndex - 1; k >= floor; --k) {
        const QString l = lines.at(k).trimmed();
        if (l.isEmpty())
            continue;
        if (l.endsWith(QLatin1Char(';')) || l.endsWith(QLatin1Char('}')))
            break;
        const QRegularExpressionMatch m = briefRe.match(l);
        if (m.hasMatch()) {
            QString b = m.captured(1).trimmed();
            if (b.endsWith(QStringLiteral("*/")))
                b.chop(2);
            return b.trimmed();
        }
    }
    return {};
}

struct SignatureHit {
    bool found = false;
    int priority = 999; // 1 = header prototype, 2 = definition, 3 = macro
    QString returnType;
    QStringList parameters;
    QString brief;
    QString filePath;
    int line = 0;
    bool isMacro = false;
};

void scanTextForSignature(const QString &filePath,
                          const QString &content,
                          const QString &funcName,
                          bool isHeader,
                          bool isCurrentFile,
                          int cursorLine,
                          SignatureHit &best)
{
    const QString esc = QRegularExpression::escape(funcName);
    const QRegularExpression macroRe(QStringLiteral("^\\s*#\\s*define\\s+") + esc + QStringLiteral("\\s*\\(([^\\)]*)\\)"));
    const QRegularExpression callDeclRe(QStringLiteral("\\b") + esc + QStringLiteral("\\s*\\("));
    static const QRegularExpression controlRe(QStringLiteral("^\\s*(?:if|else|for|while|switch|return|case|goto)\\b"));

    const QStringList lines = content.split(QLatin1Char('\n'));
    const int n = lines.size();
    bool inBlockComment = false;

    for (int i = 0; i < n; ++i) {
        const QString &rawLine = lines.at(i);
        const QString trimmed = rawLine.trimmed();

        if (inBlockComment) {
            if (trimmed.contains(QStringLiteral("*/")))
                inBlockComment = false;
            continue;
        }
        if (trimmed.startsWith(QStringLiteral("/*"))) {
            if (!trimmed.contains(QStringLiteral("*/")))
                inBlockComment = true;
            continue;
        }
        if (trimmed.isEmpty() || trimmed.startsWith(QStringLiteral("//")))
            continue;

        if (!rawLine.contains(funcName))
            continue;

        const int lineNo = i + 1;

        // 1) Function-like macro: #define FOO(a, b) ...
        const QRegularExpressionMatch mm = macroRe.match(rawLine);
        if (mm.hasMatch()) {
            if (isCurrentFile && lineNo == cursorLine)
                continue;
            const int prio = 3;
            if (prio < best.priority) {
                best.found = true;
                best.priority = prio;
                best.returnType = QStringLiteral("#define");
                best.parameters = splitParameterList(mm.captured(1));
                best.brief = extractBriefCommentAbove(lines, i);
                best.filePath = filePath;
                best.line = lineNo;
                best.isMacro = true;
            }
            continue;
        }

        if (trimmed.startsWith(QLatin1Char('#')))
            continue;
        if (controlRe.match(trimmed).hasMatch())
            continue;

        const QRegularExpressionMatch cm = callDeclRe.match(rawLine);
        if (!cm.hasMatch())
            continue;

        const int namePosInLine = cm.capturedStart();
        const QString beforeName = rawLine.left(namePosInLine).trimmed();
        // Function declarations/definitions MUST have a return type (non-empty) and cannot have '=' / '(' / ',' / '->' / '.' before the name
        if (beforeName.isEmpty()
            || beforeName.contains(QLatin1Char('='))
            || beforeName.contains(QLatin1Char('('))
            || beforeName.contains(QLatin1Char(','))
            || beforeName.endsWith(QStringLiteral("->"))
            || beforeName.endsWith(QLatin1Char('.'))) {
            continue;
        }

        // Gather multi-line signature up to matching ')' plus following token (';' or '{')
        QString combined = rawLine.mid(namePosInLine);
        int j = i;
        while (j + 1 < n && j < i + 10) {
            const int openIdx = combined.indexOf(QLatin1Char('('));
            if (openIdx >= 0) {
                int depth = 0;
                int closeIdx = -1;
                for (int k = openIdx; k < combined.size(); ++k) {
                    if (combined.at(k) == QLatin1Char('('))
                        ++depth;
                    else if (combined.at(k) == QLatin1Char(')')) {
                        --depth;
                        if (depth == 0) {
                            closeIdx = k;
                            break;
                        }
                    }
                }
                if (closeIdx >= 0) {
                    const QString afterParen = combined.mid(closeIdx + 1).trimmed();
                    if (!afterParen.isEmpty())
                        break;
                }
            }
            ++j;
            combined.append(QLatin1Char('\n'));
            combined.append(lines.at(j));
        }

        const int openIdx = combined.indexOf(QLatin1Char('('));
        if (openIdx < 0)
            continue;
        int depth = 0;
        int closeIdx = -1;
        for (int k = openIdx; k < combined.size(); ++k) {
            if (combined.at(k) == QLatin1Char('('))
                ++depth;
            else if (combined.at(k) == QLatin1Char(')')) {
                --depth;
                if (depth == 0) {
                    closeIdx = k;
                    break;
                }
            }
        }
        if (closeIdx < 0)
            continue;

        const QString afterParen = combined.mid(closeIdx + 1).trimmed();
        const bool isDecl = afterParen.startsWith(QLatin1Char(';'))
                            || afterParen.startsWith(QStringLiteral("__attribute__"));
        const bool isDef = afterParen.startsWith(QLatin1Char('{'));
        if (!isDecl && !isDef)
            continue;

        // Avoid showing signature help on the exact declaration line being authored
        if (isCurrentFile && cursorLine >= lineNo && cursorLine <= j + 1)
            continue;

        QString retType = beforeName;
        retType.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
        const QString rawParams = combined.mid(openIdx + 1, closeIdx - openIdx - 1);
        const QStringList params = splitParameterList(rawParams);

        const int prio = isHeader ? 1 : 2;
        if (prio < best.priority) {
            best.found = true;
            best.priority = prio;
            best.returnType = retType;
            best.parameters = params;
            best.brief = extractBriefCommentAbove(lines, i);
            best.filePath = filePath;
            best.line = lineNo;
            best.isMacro = false;
            if (prio == 1)
                return;
        }
    }
}

QVariantMap builtinStdlibSignature(const QString &name)
{
    struct StdSig {
        const char *name;
        const char *ret;
        const char *params;
        const char *brief;
    };
    static const StdSig kStdSigs[] = {
        {"printf",   "int",     "const char *format, ...",                                        "格式化输出到标准输出"},
        {"snprintf", "int",     "char *str, size_t size, const char *format, ...",                "按最大长度安全格式化字符串"},
        {"sprintf",  "int",     "char *str, const char *format, ...",                             "格式化写入字符串缓冲区"},
        {"sscanf",   "int",     "const char *str, const char *format, ...",                       "从字符串按格式解析数据"},
        {"memcpy",   "void *",  "void *dest, const void *src, size_t n",                          "复制指定字节数的内存区域"},
        {"memmove",  "void *",  "void *dest, const void *src, size_t n",                          "安全复制可重叠的内存区域"},
        {"memset",   "void *",  "void *s, int c, size_t n",                                       "用指定字节值填充内存区域"},
        {"memcmp",   "int",     "const void *s1, const void *s2, size_t n",                       "比较两段内存区域内容"},
        {"strlen",   "size_t",  "const char *s",                                                  "计算以空字符结尾的字符串长度"},
        {"strcpy",   "char *",  "char *dest, const char *src",                                    "复制字符串"},
        {"strncpy",  "char *",  "char *dest, const char *src, size_t n",                          "最多复制 n 个字符到目标字符串"},
        {"strcat",   "char *",  "char *dest, const char *src",                                    "拼接字符串"},
        {"strncat",  "char *",  "char *dest, const char *src, size_t n",                          "最多拼接 n 个字符"},
        {"strcmp",   "int",     "const char *s1, const char *s2",                                 "比较两个字符串"},
        {"strncmp",  "int",     "const char *s1, const char *s2, size_t n",                       "比较两个字符串的前 n 个字符"},
        {"strchr",   "char *",  "const char *s, int c",                                           "查找字符在字符串中首次出现的位置"},
        {"strstr",   "char *",  "const char *haystack, const char *needle",                       "查找子串首次出现的位置"},
        {"malloc",   "void *",  "size_t size",                                                    "分配指定字节数的堆内存"},
        {"calloc",   "void *",  "size_t nmemb, size_t size",                                      "分配并清零数组堆内存"},
        {"realloc",  "void *",  "void *ptr, size_t size",                                         "调整已分配堆内存大小"},
        {"free",     "void",    "void *ptr",                                                      "释放堆内存"},
        {"atoi",     "int",     "const char *nptr",                                               "将字符串转换为整数"},
        {"strtol",   "long",    "const char *nptr, char **endptr, int base",                      "按进制将字符串转换为长整型"},
        {"strtoul",  "unsigned long", "const char *nptr, char **endptr, int base",                "按进制将字符串转换为无符号长整型"}
    };

    for (const StdSig &s : kStdSigs) {
        if (name == QLatin1String(s.name)) {
            QVariantMap m;
            m[QStringLiteral("found")] = true;
            m[QStringLiteral("name")] = name;
            m[QStringLiteral("returnType")] = QString::fromLatin1(s.ret);
            m[QStringLiteral("parameters")] = splitParameterList(QString::fromLatin1(s.params));
            m[QStringLiteral("brief")] = QString::fromUtf8(s.brief);
            m[QStringLiteral("sourceLocation")] = QStringLiteral("C 标准库");
            m[QStringLiteral("isMacro")] = false;
            return m;
        }
    }
    return {};
}

} // namespace

QVariantMap CodeEditorEngine::signatureHelpAt(const QString &text,
                                              int cursorPos,
                                              const QString &currentFilePath,
                                              const QString &projectRoot) const
{
    QVariantMap res;
    res[QStringLiteral("found")] = false;

    if (m_language != QStringLiteral("c") || text.isEmpty() || cursorPos <= 0 || cursorPos > text.length())
        return res;

    const CallContext ctx = findEnclosingCall(text, cursorPos);
    if (!ctx.found || ctx.funcName.isEmpty())
        return res;

    const QVariantMap lc = lineColumnAt(text, cursorPos);
    const int curLine = lc.value(QStringLiteral("line")).toInt();
    const QString curCanon = currentFilePath.isEmpty() ? QString() : QFileInfo(currentFilePath).canonicalFilePath();
    const bool curIsHeader = curCanon.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
                             || curCanon.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive);

    // 1) Always scan current file live so local functions reflect unsaved edits immediately
    SignatureHit localHit;
    scanTextForSignature(curCanon, text, ctx.funcName, curIsHeader, true, curLine, localHit);
    if (localHit.found) {
        res[QStringLiteral("found")] = true;
        res[QStringLiteral("name")] = ctx.funcName;
        res[QStringLiteral("returnType")] = localHit.returnType;
        res[QStringLiteral("parameters")] = localHit.parameters;
        res[QStringLiteral("activeParameter")] = ctx.activeParam;
        res[QStringLiteral("openParenPos")] = ctx.openParenPos;
        res[QStringLiteral("brief")] = localHit.brief;
        res[QStringLiteral("sourceLocation")] = QFileInfo(currentFilePath).fileName() + QLatin1Char(':') + QString::number(localHit.line);
        res[QStringLiteral("isMacro")] = localHit.isMacro;
        return res;
    }

    // 2) Check per-project signature cache
    if (m_sigCacheRoot != projectRoot) {
        m_sigCacheRoot = projectRoot;
        m_sigCache.clear();
    }
    auto cacheIt = m_sigCache.constFind(ctx.funcName);
    if (cacheIt != m_sigCache.constEnd()) {
        QVariantMap cached = cacheIt.value();
        if (!cached.value(QStringLiteral("found")).toBool())
            return res;
        cached[QStringLiteral("activeParameter")] = ctx.activeParam;
        cached[QStringLiteral("openParenPos")] = ctx.openParenPos;
        return cached;
    }

    // 3) Scan project files (headers first for clean prototypes, User/Core before Drivers)
    SignatureHit projHit;
    if (!projectRoot.isEmpty() && QDir(projectRoot).exists()) {
        QStringList userFiles;
        QStringList driverFiles;

        QDirIterator it(projectRoot,
                        {QStringLiteral("*.h"), QStringLiteral("*.hpp"), QStringLiteral("*.c"), QStringLiteral("*.cpp")},
                        QDir::Files | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);

        while (it.hasNext()) {
            const QString p = it.next();
            if (p.contains(QStringLiteral("/build/")) || p.contains(QStringLiteral("/.git/")))
                continue;
            const QString canon = QFileInfo(p).canonicalFilePath();
            if (canon == curCanon)
                continue;
            if (p.contains(QStringLiteral("/Drivers/")))
                driverFiles.append(canon);
            else
                userFiles.append(canon);
        }

        auto sortHeadersFirst = [](QStringList &list) {
            std::sort(list.begin(), list.end(), [](const QString &a, const QString &b) {
                const bool aIsH = a.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
                                  || a.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive);
                const bool bIsH = b.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
                                  || b.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive);
                if (aIsH != bIsH)
                    return aIsH > bIsH;
                return a < b;
            });
        };
        sortHeadersFirst(userFiles);
        sortHeadersFirst(driverFiles);

        const QByteArray symBytes = ctx.funcName.toUtf8();
        auto scanBucket = [&](const QStringList &files) {
            for (const QString &fp : files) {
                QString content;
                auto openIt = m_openBuffers.constFind(fp);
                if (openIt != m_openBuffers.constEnd()) {
                    if (!openIt.value().contains(ctx.funcName))
                        continue;
                    content = openIt.value();
                } else {
                    QFile f(fp);
                    if (f.size() > 2 * 1024 * 1024 || !f.open(QIODevice::ReadOnly))
                        continue;
                    const QByteArray raw = f.readAll();
                    f.close();
                    if (!raw.contains(symBytes))
                        continue;
                    content = QString::fromUtf8(raw);
                }

                const bool isH = fp.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
                                 || fp.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive);
                scanTextForSignature(fp, content, ctx.funcName, isH, false, -1, projHit);
                if (projHit.priority == 1)
                    return;
            }
        };

        scanBucket(userFiles);
        if (projHit.priority > 1)
            scanBucket(driverFiles);
    }

    if (projHit.found) {
        QVariantMap cached;
        cached[QStringLiteral("found")] = true;
        cached[QStringLiteral("name")] = ctx.funcName;
        cached[QStringLiteral("returnType")] = projHit.returnType;
        cached[QStringLiteral("parameters")] = projHit.parameters;
        cached[QStringLiteral("brief")] = projHit.brief;
        cached[QStringLiteral("sourceLocation")] = QFileInfo(projHit.filePath).fileName() + QLatin1Char(':') + QString::number(projHit.line);
        cached[QStringLiteral("isMacro")] = projHit.isMacro;
        if (m_sigCache.size() > 256)
            m_sigCache.clear();
        m_sigCache.insert(ctx.funcName, cached);

        cached[QStringLiteral("activeParameter")] = ctx.activeParam;
        cached[QStringLiteral("openParenPos")] = ctx.openParenPos;
        return cached;
    }

    // 4) Fallback to common C standard library functions
    QVariantMap stdHit = builtinStdlibSignature(ctx.funcName);
    if (!stdHit.isEmpty()) {
        stdHit[QStringLiteral("activeParameter")] = ctx.activeParam;
        stdHit[QStringLiteral("openParenPos")] = ctx.openParenPos;
        return stdHit;
    }

    // Cache negative project lookup so moving cursor inside unknown macro/call doesn't re-scan disk
    if (m_sigCache.size() > 256)
        m_sigCache.clear();
    m_sigCache.insert(ctx.funcName, res);
    return res;
}
