#include "DiagnosticsManager.h"
#include "ToolchainManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

namespace {

QStringList splitCommandArgs(const QString &cmd)
{
    QStringList out;
    QString current;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (int i = 0; i < cmd.size(); ++i) {
        const QChar ch = cmd.at(i);
        if (escaped) {
            current.append(ch);
            escaped = false;
            continue;
        }
        if (ch == QLatin1Char('\\') && !inSingle) {
            escaped = true;
            continue;
        }
        if (ch == QLatin1Char('\'') && !inDouble) {
            inSingle = !inSingle;
            continue;
        }
        if (ch == QLatin1Char('"') && !inSingle) {
            inDouble = !inDouble;
            continue;
        }
        if (ch.isSpace() && !inSingle && !inDouble) {
            if (!current.isEmpty()) {
                out.append(current);
                current.clear();
            }
            continue;
        }
        current.append(ch);
    }
    if (!current.isEmpty())
        out.append(current);
    return out;
}

bool isIdentChar(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}

void computeTokenSpan(const QString &content,
                      const QVector<int> &lineStarts,
                      int line1Based,
                      int col1Based,
                      int *startOut,
                      int *endOut)
{
    const int totalLen = content.size();
    if (lineStarts.isEmpty() || totalLen == 0) {
        *startOut = 0;
        *endOut = 0;
        return;
    }

    const int lineIdx = qBound(0, line1Based - 1, lineStarts.size() - 1);
    const int lineStart = lineStarts.at(lineIdx);
    int lineEnd = (lineIdx + 1 < lineStarts.size()) ? (lineStarts.at(lineIdx + 1) - 1) : totalLen;
    if (lineEnd > lineStart && content.at(lineEnd - 1) == QLatin1Char('\r'))
        lineEnd--;

    const int colOffset = qMax(0, col1Based - 1);
    int start = qBound(lineStart, lineStart + colOffset, lineEnd);
    int end = start;

    if (start < lineEnd) {
        const QChar ch = content.at(start);
        if (isIdentChar(ch)) {
            while (start > lineStart && isIdentChar(content.at(start - 1)))
                start--;
            end = start;
            while (end < lineEnd && isIdentChar(content.at(end)))
                end++;
        } else if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
            end = start + 1;
            while (end < lineEnd) {
                if (content.at(end) == QLatin1Char('\\') && end + 1 < lineEnd) {
                    end += 2;
                    continue;
                }
                if (content.at(end) == ch) {
                    end++;
                    break;
                }
                end++;
            }
        } else {
            end = qMin(lineEnd, start + 1);
            // Expand common 2-char operators
            if (end < lineEnd) {
                const QString two = content.mid(start, 2);
                if (two == QStringLiteral("->") || two == QStringLiteral("==")
                    || two == QStringLiteral("!=") || two == QStringLiteral("<=")
                    || two == QStringLiteral(">=") || two == QStringLiteral("&&")
                    || two == QStringLiteral("||") || two == QStringLiteral("<<")
                    || two == QStringLiteral(">>")) {
                    end = start + 2;
                }
            }
        }
    } else if (lineEnd > lineStart) {
        // Error points right at EOL (e.g. missing ';'): mark the final character / end position
        start = lineEnd;
        end = lineEnd;
    }

    *startOut = start;
    *endOut = end;
}

} // namespace

DiagnosticsManager::DiagnosticsManager(QObject *parent)
    : QObject(parent)
    , m_debounceTimer(new QTimer(this))
{
    m_debounceTimer->setSingleShot(true);
    connect(m_debounceTimer, &QTimer::timeout, this, &DiagnosticsManager::runPendingCheck);
}

DiagnosticsManager::~DiagnosticsManager()
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(300);
    }
}

QObject *DiagnosticsManager::toolchainManager() const { return m_toolchain; }

void DiagnosticsManager::setToolchainManager(QObject *manager)
{
    auto *tm = qobject_cast<ToolchainManager *>(manager);
    if (m_toolchain == tm)
        return;
    m_toolchain = tm;
    emit toolchainManagerChanged();
}

bool DiagnosticsManager::checking() const { return m_checking; }
QString DiagnosticsManager::checkedFilePath() const { return m_checkedFilePath; }
QVariantList DiagnosticsManager::diagnostics() const { return m_diagnostics; }
int DiagnosticsManager::errorCount() const { return m_errorCount; }
int DiagnosticsManager::warningCount() const { return m_warningCount; }

void DiagnosticsManager::setChecking(bool c)
{
    if (m_checking == c)
        return;
    m_checking = c;
    emit checkingChanged();
}

bool DiagnosticsManager::isSupportedSourceFile(const QString &filePath) const
{
    const QString lower = filePath.toLower();
    return lower.endsWith(QStringLiteral(".c"))
           || lower.endsWith(QStringLiteral(".h"))
           || lower.endsWith(QStringLiteral(".cpp"))
           || lower.endsWith(QStringLiteral(".hpp"))
           || lower.endsWith(QStringLiteral(".cc"))
           || lower.endsWith(QStringLiteral(".cxx"));
}

bool DiagnosticsManager::isCppFile(const QString &filePath) const
{
    const QString lower = filePath.toLower();
    return lower.endsWith(QStringLiteral(".cpp"))
           || lower.endsWith(QStringLiteral(".hpp"))
           || lower.endsWith(QStringLiteral(".cc"))
           || lower.endsWith(QStringLiteral(".cxx"));
}

QProcessEnvironment DiagnosticsManager::buildEnvironment() const
{
    if (m_toolchain)
        return m_toolchain->toolchainEnvironment();

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QStringList dirs = {
        QStringLiteral("/opt/homebrew/bin"),
        QStringLiteral("/usr/local/bin"),
        QStringLiteral("/usr/bin"),
        QStringLiteral("/bin")
    };
    const QString cur = env.value(QStringLiteral("PATH"));
    if (!cur.isEmpty())
        dirs.append(cur.split(QDir::listSeparator(), Qt::SkipEmptyParts));
    dirs.removeDuplicates();
    env.insert(QStringLiteral("PATH"), dirs.join(QDir::listSeparator()));
    return env;
}

QString DiagnosticsManager::resolveCompiler(bool isCpp) const
{
    const QString targetExe = isCpp ? QStringLiteral("arm-none-eabi-g++") : QStringLiteral("arm-none-eabi-gcc");

    if (m_toolchain) {
        const QString gccPath = m_toolchain->executablePathFor(QStringLiteral("gcc"));
        if (!gccPath.isEmpty()) {
            if (!isCpp && QFileInfo::exists(gccPath))
                return gccPath;
            const QString sibling = QFileInfo(gccPath).dir().filePath(targetExe);
            if (QFileInfo::exists(sibling) && QFileInfo(sibling).isExecutable())
                return sibling;
            if (QFileInfo::exists(gccPath))
                return gccPath;
        }
    }

    const QProcessEnvironment env = buildEnvironment();
    const QStringList paths = env.value(QStringLiteral("PATH")).split(QDir::listSeparator(), Qt::SkipEmptyParts);
    QString found = QStandardPaths::findExecutable(targetExe, paths);
    if (!found.isEmpty())
        return found;
    found = QStandardPaths::findExecutable(QStringLiteral("arm-none-eabi-gcc"), paths);
    if (!found.isEmpty())
        return found;
    return QStandardPaths::findExecutable(QStringLiteral("arm-none-eabi-gcc"));
}

void DiagnosticsManager::invalidateCompileFlagsCache()
{
    m_cachedProjectRoot.clear();
    m_cachedFallbackFlags.clear();
}

void DiagnosticsManager::clear()
{
    m_debounceTimer->stop();
    m_checkSeq++;
    if (m_process) {
        m_process->kill();
        m_process->deleteLater();
        m_process = nullptr;
    }
    setChecking(false);
    if (!m_diagnostics.isEmpty() || !m_checkedFilePath.isEmpty() || m_errorCount != 0 || m_warningCount != 0) {
        m_checkedFilePath.clear();
        m_diagnostics.clear();
        m_errorCount = 0;
        m_warningCount = 0;
        emit diagnosticsChanged();
    }
}

void DiagnosticsManager::scheduleCheck(const QString &filePath,
                                       const QString &content,
                                       const QString &projectRoot,
                                       bool immediate)
{
    if (filePath.isEmpty() || !isSupportedSourceFile(filePath)) {
        clear();
        return;
    }

    m_pendingFilePath = filePath;
    m_pendingContent = content;
    m_pendingProjectRoot = projectRoot;

    // If switching to a different file, clear stale diagnostics right away
    if (m_checkedFilePath != filePath && !m_diagnostics.isEmpty()) {
        m_diagnostics.clear();
        m_errorCount = 0;
        m_warningCount = 0;
        m_checkedFilePath = filePath;
        emit diagnosticsChanged();
    }

    m_debounceTimer->start(immediate ? 80 : 500);
}

QStringList DiagnosticsManager::parseCompileCommandsFlags(const QString &filePath, const QString &projectRoot) const
{
    if (projectRoot.isEmpty())
        return {};

    QDir rootDir(projectRoot);
    const QStringList candidates = {
        rootDir.filePath(QStringLiteral("build/Debug/compile_commands.json")),
        rootDir.filePath(QStringLiteral("build/Release/compile_commands.json")),
        rootDir.filePath(QStringLiteral("build/compile_commands.json")),
        rootDir.filePath(QStringLiteral("compile_commands.json"))
    };

    QString ccPath;
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c)) {
            ccPath = c;
            break;
        }
    }
    if (ccPath.isEmpty())
        return {};

    QFile f(ccPath);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isArray())
        return {};

    const QString canonicalTarget = QFileInfo(filePath).canonicalFilePath();
    const QJsonArray arr = doc.array();
    QJsonObject matchedObj;
    QJsonObject fallbackObj;

    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        const QString entryFile = obj.value(QStringLiteral("file")).toString();
        if (fallbackObj.isEmpty() && entryFile.endsWith(QStringLiteral(".c"), Qt::CaseInsensitive))
            fallbackObj = obj;

        const QString canonEntry = QFileInfo(entryFile).canonicalFilePath();
        if ((!canonicalTarget.isEmpty() && canonEntry == canonicalTarget) || entryFile == filePath) {
            matchedObj = obj;
            break;
        }
    }

    const QJsonObject chosen = matchedObj.isEmpty() ? fallbackObj : matchedObj;
    if (chosen.isEmpty())
        return {};

    const QString workDir = chosen.value(QStringLiteral("directory")).toString();
    QStringList tokens;
    if (chosen.contains(QStringLiteral("arguments")) && chosen.value(QStringLiteral("arguments")).isArray()) {
        const QJsonArray argArr = chosen.value(QStringLiteral("arguments")).toArray();
        for (const QJsonValue &av : argArr)
            tokens.append(av.toString());
    } else {
        tokens = splitCommandArgs(chosen.value(QStringLiteral("command")).toString());
    }

    QStringList flags;
    auto resolveIncPath = [&workDir](const QString &p) -> QString {
        if (p.isEmpty() || QFileInfo(p).isAbsolute() || workDir.isEmpty())
            return p;
        return QDir(workDir).cleanPath(QDir(workDir).filePath(p));
    };

    for (int i = 1; i < tokens.size(); ++i) {
        const QString &tok = tokens.at(i);
        if (tok == QStringLiteral("-I") || tok == QStringLiteral("-isystem") || tok == QStringLiteral("-iquote")
            || tok == QStringLiteral("-include")) {
            if (i + 1 < tokens.size()) {
                flags.append(tok);
                flags.append(resolveIncPath(tokens.at(++i)));
            }
        } else if (tok.startsWith(QStringLiteral("-I")) && tok.size() > 2) {
            flags.append(QStringLiteral("-I") + resolveIncPath(tok.mid(2)));
        } else if (tok.startsWith(QStringLiteral("-D")) || tok.startsWith(QStringLiteral("-U"))) {
            if (tok.size() == 2 && i + 1 < tokens.size()) {
                flags.append(tok);
                flags.append(tokens.at(++i));
            } else {
                flags.append(tok);
            }
        } else if (tok.startsWith(QStringLiteral("-mcpu="))
                   || tok.startsWith(QStringLiteral("-mfpu="))
                   || tok.startsWith(QStringLiteral("-mfloat-abi="))
                   || tok == QStringLiteral("-mthumb")
                   || tok.startsWith(QStringLiteral("-std="))) {
            flags.append(tok);
        }
    }
    return flags;
}

QStringList DiagnosticsManager::parseFallbackProjectFlags(const QString &projectRoot) const
{
    if (projectRoot.isEmpty() || !QDir(projectRoot).exists())
        return {};

    QDir rootDir(projectRoot);
    QStringList flags;
    QSet<QString> seenFlags;
    auto addFlag = [&](const QString &f) {
        if (!f.isEmpty() && !seenFlags.contains(f)) {
            seenFlags.insert(f);
            flags.append(f);
        }
    };
    auto addInclude = [&](const QString &dirPath) {
        const QString clean = QDir::cleanPath(dirPath);
        if (QFileInfo::exists(clean) && QFileInfo(clean).isDir()) {
            addFlag(QStringLiteral("-I") + clean);
        }
    };

    // Parse CMakeLists.txt & CubeMX cmake for -D / -mcpu / include dirs
    const QStringList cmakePaths = {
        rootDir.filePath(QStringLiteral("CMakeLists.txt")),
        rootDir.filePath(QStringLiteral("cmake/stm32cubemx/CMakeLists.txt"))
    };

    static const QRegularExpression defineRe(QStringLiteral("(?<![A-Za-z0-9_])-D([A-Za-z_][A-Za-z0-9_]*(?:=[^\\s\\)\"]+)?)"));
    static const QRegularExpression mcuFlagRe(QStringLiteral("(-mcpu=[A-Za-z0-9_.+-]+|-mfpu=[A-Za-z0-9_.+-]+|-mfloat-abi=[A-Za-z0-9_]+|-mthumb)"));
    static const QRegularExpression bareDefBlockRe(QStringLiteral("target_compile_definitions\\s*\\([^\\)]+\\)"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression incBlockRe(QStringLiteral("(?:include_directories|target_include_directories)\\s*\\(([^\\)]+)\\)"), QRegularExpression::DotMatchesEverythingOption);

    for (const QString &cmPath : cmakePaths) {
        QFile f(cmPath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        const QString text = QString::fromUtf8(f.readAll());
        f.close();
        const QDir cmDir = QFileInfo(cmPath).dir();

        // Extract -D... definitions
        QRegularExpressionMatchIterator dit = defineRe.globalMatch(text);
        while (dit.hasNext()) {
            const QRegularExpressionMatch m = dit.next();
            addFlag(QStringLiteral("-D") + m.captured(1));
        }

        // Extract CubeMX style bare defines inside target_compile_definitions(... USE_HAL_DRIVER STM32F103xB ...)
        QRegularExpressionMatchIterator bdit = bareDefBlockRe.globalMatch(text);
        while (bdit.hasNext()) {
            const QString block = bdit.next().captured(0);
            static const QRegularExpression bareTokenRe(QStringLiteral("\\b(USE_HAL_DRIVER|USE_FULL_LL_DRIVER|USE_STDPERIPH_DRIVER|STM32[A-Z0-9_]+|DEBUG)\\b"));
            QRegularExpressionMatchIterator tit = bareTokenRe.globalMatch(block);
            while (tit.hasNext()) {
                addFlag(QStringLiteral("-D") + tit.next().captured(1));
            }
        }

        // Extract -mcpu / -mthumb / -mfpu / -mfloat-abi
        QRegularExpressionMatchIterator mit = mcuFlagRe.globalMatch(text);
        while (mit.hasNext()) {
            addFlag(mit.next().captured(1));
        }

        // Extract include directories
        QRegularExpressionMatchIterator iit = incBlockRe.globalMatch(text);
        while (iit.hasNext()) {
            const QString body = iit.next().captured(1);
            const QStringList lines = body.split(QLatin1Char('\n'));
            for (const QString &rawLine : lines) {
                QString line = rawLine;
                const int hash = line.indexOf(QLatin1Char('#'));
                if (hash >= 0)
                    line = line.left(hash);
                const QStringList toks = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                for (QString tok : toks) {
                    tok.remove(QLatin1Char('"'));
                    if (tok.isEmpty() || tok == QStringLiteral("PRIVATE") || tok == QStringLiteral("PUBLIC")
                        || tok == QStringLiteral("INTERFACE") || tok.startsWith(QLatin1Char('$'))) {
                        if (tok.contains(QStringLiteral("${CMAKE_CURRENT_SOURCE_DIR}")))
                            tok.replace(QStringLiteral("${CMAKE_CURRENT_SOURCE_DIR}"), cmDir.absolutePath());
                        else if (tok.contains(QStringLiteral("${CMAKE_SOURCE_DIR}")))
                            tok.replace(QStringLiteral("${CMAKE_SOURCE_DIR}"), rootDir.absolutePath());
                        else
                            continue;
                    }
                    const QString resolved = QFileInfo(tok).isAbsolute() ? tok : cmDir.filePath(tok);
                    addInclude(resolved);
                }
            }
        }
    }

    // Standard STM32 project include folders (handles both CubeMX and template layouts)
    const QStringList stdDirs = {
        QStringLiteral("Core/Inc"),
        QStringLiteral("User/Inc"),
        QStringLiteral("Inc"),
        QStringLiteral("Drivers/LED"),
        QStringLiteral("Drivers/CMSIS/Core/Include"),
        QStringLiteral("Drivers/CMSIS/Include")
    };
    for (const QString &rel : stdDirs)
        addInclude(rootDir.filePath(rel));

    // Scan Drivers/*_HAL_Driver/Inc and Drivers/CMSIS/Device/ST/*/Include
    QDir driversDir(rootDir.filePath(QStringLiteral("Drivers")));
    if (driversDir.exists()) {
        for (const QString &sub : driversDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (sub.contains(QStringLiteral("HAL_Driver"), Qt::CaseInsensitive)) {
                addInclude(driversDir.filePath(sub + QStringLiteral("/Inc")));
                addInclude(driversDir.filePath(sub + QStringLiteral("/Inc/Legacy")));
            }
        }
    }
    QDir stDevDir(rootDir.filePath(QStringLiteral("Drivers/CMSIS/Device/ST")));
    if (stDevDir.exists()) {
        for (const QString &sub : stDevDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            addInclude(stDevDir.filePath(sub + QStringLiteral("/Include")));
        }
    }

    return flags;
}

QStringList DiagnosticsManager::collectCompilerFlags(const QString &filePath, const QString &projectRoot)
{
    QStringList flags = parseCompileCommandsFlags(filePath, projectRoot);
    if (flags.isEmpty()) {
        if (m_cachedProjectRoot != projectRoot || m_cachedFallbackFlags.isEmpty()) {
            m_cachedProjectRoot = projectRoot;
            m_cachedFallbackFlags = parseFallbackProjectFlags(projectRoot);
        }
        flags = m_cachedFallbackFlags;
    }

    // Ensure current file's own directory is searchable for relative #include "..."
    const QString fileDir = QFileInfo(filePath).absolutePath();
    if (!fileDir.isEmpty()) {
        flags.prepend(QStringLiteral("-I") + fileDir);
        flags.prepend(fileDir);
        flags.prepend(QStringLiteral("-iquote"));
    }

    return flags;
}

void DiagnosticsManager::runPendingCheck()
{
    const QString filePath = m_pendingFilePath;
    const QString content = m_pendingContent;
    const QString projectRoot = m_pendingProjectRoot;

    if (filePath.isEmpty() || !isSupportedSourceFile(filePath)) {
        clear();
        return;
    }

    const bool cpp = isCppFile(filePath);
    const QString compiler = resolveCompiler(cpp);
    if (compiler.isEmpty()) {
        setChecking(false);
        return;
    }

    if (m_process) {
        m_process->kill();
        m_process->deleteLater();
        m_process = nullptr;
    }

    const int seq = ++m_checkSeq;
    setChecking(true);

    QStringList args = collectCompilerFlags(filePath, projectRoot);
    args.append(QStringLiteral("-fsyntax-only"));
    args.append(QStringLiteral("-fdiagnostics-color=never"));
    args.append(QStringLiteral("-fno-diagnostics-show-caret"));
    args.append(QStringLiteral("-Wall"));
    if (filePath.endsWith(QStringLiteral(".h"), Qt::CaseInsensitive)
        || filePath.endsWith(QStringLiteral(".hpp"), Qt::CaseInsensitive)) {
        args.append(QStringLiteral("-Wno-pragma-once-outside-header"));
    }
    args.append(QStringLiteral("-x"));
    args.append(cpp ? QStringLiteral("c++") : QStringLiteral("c"));
    args.append(QStringLiteral("-"));

    auto *proc = new QProcess(this);
    proc->setProcessEnvironment(buildEnvironment());
    if (!projectRoot.isEmpty() && QDir(projectRoot).exists())
        proc->setWorkingDirectory(projectRoot);
    m_process = proc;

    connect(proc, &QProcess::finished, this, [this, proc, seq, filePath, content](int, QProcess::ExitStatus) {
        const QString errOut = QString::fromUtf8(proc->readAllStandardError());
        if (m_process == proc) {
            m_process = nullptr;
            setChecking(false);
        }
        proc->deleteLater();

        if (seq != m_checkSeq)
            return;

        parseGccDiagnostics(errOut, filePath, content);
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc, seq](QProcess::ProcessError) {
        if (m_process == proc) {
            m_process = nullptr;
            setChecking(false);
        }
        proc->deleteLater();
        Q_UNUSED(seq);
    });

    proc->start(compiler, args);
    if (proc->waitForStarted(1500)) {
        proc->write(content.toUtf8());
        proc->closeWriteChannel();
    } else {
        if (m_process == proc) {
            m_process = nullptr;
            setChecking(false);
        }
        proc->deleteLater();
    }
}

void DiagnosticsManager::parseGccDiagnostics(const QString &stderrText,
                                             const QString &filePath,
                                             const QString &content)
{
    // Build line-start offsets for fast (line, col) -> offset conversion
    QVector<int> lineStarts;
    lineStarts.reserve(256);
    lineStarts.append(0);
    for (int i = 0; i < content.size(); ++i) {
        if (content.at(i) == QLatin1Char('\n'))
            lineStarts.append(i + 1);
    }

    // Parse GCC diagnostics:
    //   <stdin>:12:5: error: expected ';' before 'return'
    //   <stdin>:8:9: warning: unused variable 'x' [-Wunused-variable]
    static const QRegularExpression diagRe(
        QStringLiteral("^(.+?):(\\d+):(\\d+):\\s*(fatal error|error|warning):\\s*(.+)$"));
    static const QRegularExpression includedFromRe(
        QStringLiteral("from\\s+<stdin>:(\\d+)(?::\\d+)?[,:]"));

    QVariantList parsed;
    QSet<QString> dedup;
    int errCount = 0;
    int warnCount = 0;
    int lastIncludedStdinLine = -1;
    const QString fileName = QFileInfo(filePath).fileName();
    constexpr int kMaxDiagnostics = 80;

    const QStringList lines = stderrText.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString lineStr = rawLine.trimmed();
        if (lineStr.isEmpty())
            continue;

        // Track include chain pointing back to <stdin>:line
        const QRegularExpressionMatch incM = includedFromRe.match(lineStr);
        if (incM.hasMatch()) {
            lastIncludedStdinLine = incM.captured(1).toInt();
            continue;
        }

        const QRegularExpressionMatch m = diagRe.match(lineStr);
        if (!m.hasMatch())
            continue;

        const QString srcFile = m.captured(1).trimmed();
        int lineNum = m.captured(2).toInt();
        int colNum = m.captured(3).toInt();
        const QString rawSeverity = m.captured(4).trimmed();
        QString message = m.captured(5).trimmed();

        const bool isStdin = (srcFile == QStringLiteral("<stdin>") || srcFile == filePath);
        if (!isStdin) {
            // Only surface fatal/hard errors from included headers onto the #include line
            if (rawSeverity == QStringLiteral("warning") || lastIncludedStdinLine <= 0)
                continue;
            lineNum = lastIncludedStdinLine;
            colNum = 1;
            message = QStringLiteral("[%1:%2] %3").arg(QFileInfo(srcFile).fileName()).arg(m.captured(2), message);
        }

        const QString severity = (rawSeverity == QStringLiteral("warning"))
            ? QStringLiteral("warning")
            : QStringLiteral("error");

        const QString dedupKey = QStringLiteral("%1:%2:%3:%4").arg(lineNum).arg(colNum).arg(severity, message);
        if (dedup.contains(dedupKey))
            continue;
        dedup.insert(dedupKey);

        int startOff = 0;
        int endOff = 0;
        computeTokenSpan(content, lineStarts, lineNum, colNum, &startOff, &endOff);

        QVariantMap item;
        item[QStringLiteral("filePath")] = filePath;
        item[QStringLiteral("fileName")] = fileName;
        item[QStringLiteral("line")] = lineNum;
        item[QStringLiteral("column")] = colNum;
        item[QStringLiteral("startOffset")] = startOff;
        item[QStringLiteral("endOffset")] = endOff;
        item[QStringLiteral("severity")] = severity;
        item[QStringLiteral("message")] = message;
        parsed.append(item);

        if (severity == QStringLiteral("error"))
            errCount++;
        else
            warnCount++;

        if (parsed.size() >= kMaxDiagnostics)
            break;
    }

    // Sort errors before warnings, then by line/column
    std::sort(parsed.begin(), parsed.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap ma = a.toMap();
        const QVariantMap mb = b.toMap();
        const int la = ma.value(QStringLiteral("line")).toInt();
        const int lb = mb.value(QStringLiteral("line")).toInt();
        if (la != lb)
            return la < lb;
        const int ca = ma.value(QStringLiteral("column")).toInt();
        const int cb = mb.value(QStringLiteral("column")).toInt();
        if (ca != cb)
            return ca < cb;
        return ma.value(QStringLiteral("severity")).toString() < mb.value(QStringLiteral("severity")).toString();
    });

    m_checkedFilePath = filePath;
    m_diagnostics = parsed;
    m_errorCount = errCount;
    m_warningCount = warnCount;
    emit diagnosticsChanged();
}
