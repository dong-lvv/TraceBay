#include "DisassemblyManager.h"
#include "ToolchainManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

DisassemblyManager::DisassemblyManager(QObject *parent)
    : QObject(parent)
{
}

DisassemblyManager::~DisassemblyManager()
{
    if (m_disasmProcess) {
        m_disasmProcess->kill();
        m_disasmProcess->waitForFinished(300);
    }
}

QObject *DisassemblyManager::toolchainManager() const
{
    return m_toolchain;
}

void DisassemblyManager::setToolchainManager(QObject *manager)
{
    auto *tm = qobject_cast<ToolchainManager *>(manager);
    if (m_toolchain == tm)
        return;
    m_toolchain = tm;
    emit toolchainManagerChanged();
}

QString DisassemblyManager::elfPath() const { return m_elfPath; }
QString DisassemblyManager::elfFileName() const { return m_elfPath.isEmpty() ? QString() : QFileInfo(m_elfPath).fileName(); }
bool DisassemblyManager::busy() const { return m_busy; }
QString DisassemblyManager::statusText() const { return m_statusText; }
QString DisassemblyManager::errorText() const { return m_errorText; }

QVariantList DisassemblyManager::symbols() const { return m_symbols; }
QVariantList DisassemblyManager::sections() const { return m_sections; }
qint64 DisassemblyManager::totalFlashBytes() const { return m_totalFlashBytes; }
qint64 DisassemblyManager::totalRamBytes() const { return m_totalRamBytes; }
int DisassemblyManager::functionCount() const { return m_functionCount; }
int DisassemblyManager::symbolCount() const { return m_symbols.size(); }

QString DisassemblyManager::selectedSymbol() const { return m_selectedSymbol; }
QString DisassemblyManager::selectedSymbolAddress() const { return m_selectedSymbolAddress; }
int DisassemblyManager::selectedSymbolSize() const { return m_selectedSymbolSize; }
QVariantList DisassemblyManager::disassemblyLines() const { return m_disassemblyLines; }
int DisassemblyManager::instructionCount() const { return m_instructionCount; }
QString DisassemblyManager::rawDisassemblyText() const { return m_rawDisassemblyText; }

bool DisassemblyManager::interleaveSource() const { return m_interleaveSource; }
void DisassemblyManager::setInterleaveSource(bool enabled)
{
    if (m_interleaveSource == enabled)
        return;
    m_interleaveSource = enabled;
    emit optionsChanged();
    if (!m_elfPath.isEmpty() && !m_selectedSymbol.isEmpty()) {
        if (m_lastMode == QStringLiteral("section"))
            disassembleSection(m_selectedSymbol);
        else
            disassembleSymbol(m_selectedSymbol);
    }
}

bool DisassemblyManager::showLineInfo() const { return m_showLineInfo; }
void DisassemblyManager::setShowLineInfo(bool enabled)
{
    if (m_showLineInfo == enabled)
        return;
    m_showLineInfo = enabled;
    emit optionsChanged();
    if (!m_elfPath.isEmpty() && !m_selectedSymbol.isEmpty()) {
        if (m_lastMode == QStringLiteral("section"))
            disassembleSection(m_selectedSymbol);
        else
            disassembleSymbol(m_selectedSymbol);
    }
}

bool DisassemblyManager::demangle() const { return m_demangle; }
void DisassemblyManager::setDemangle(bool enabled)
{
    if (m_demangle == enabled)
        return;
    m_demangle = enabled;
    emit optionsChanged();
    if (!m_elfPath.isEmpty()) {
        runSymbolsAndSections(m_selectedSymbol);
    }
}

void DisassemblyManager::setBusy(bool b)
{
    if (m_busy == b)
        return;
    m_busy = b;
    emit busyChanged();
}

void DisassemblyManager::setStatus(const QString &status, const QString &error)
{
    m_statusText = status;
    m_errorText = error;
    emit statusChanged();
}

QString DisassemblyManager::normalizePath(const QString &urlOrPath) const
{
    const QString trimmed = urlOrPath.trimmed();
    if (trimmed.isEmpty())
        return {};
    const QUrl url(trimmed);
    if (url.isLocalFile())
        return QDir::cleanPath(url.toLocalFile());
    return QDir::cleanPath(trimmed);
}

QProcessEnvironment DisassemblyManager::buildEnvironment() const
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

QString DisassemblyManager::resolveBinutil(const QString &toolName) const
{
    if (m_toolchain) {
        const QString gccPath = m_toolchain->executablePathFor(QStringLiteral("gcc"));
        if (!gccPath.isEmpty()) {
            const QString sibling = QFileInfo(gccPath).dir().filePath(toolName);
            if (QFileInfo::exists(sibling) && QFileInfo(sibling).isExecutable())
                return sibling;
        }
    }

    const QProcessEnvironment env = buildEnvironment();
    const QStringList searchPaths = env.value(QStringLiteral("PATH")).split(QDir::listSeparator(), Qt::SkipEmptyParts);
    const QString found = QStandardPaths::findExecutable(toolName, searchPaths);
    if (!found.isEmpty())
        return found;
    return QStandardPaths::findExecutable(toolName);
}

QString DisassemblyManager::formatBytes(qint64 bytes) const
{
    if (bytes < 0)
        return QStringLiteral("0 B");
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 2));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}

bool DisassemblyManager::hasSymbol(const QString &name) const
{
    for (const QVariant &v : m_symbols) {
        if (v.toMap().value(QStringLiteral("name")).toString() == name)
            return true;
    }
    return false;
}

void DisassemblyManager::loadElf(const QString &elfPathOrUrl, const QString &initialSymbol)
{
    const QString path = normalizePath(elfPathOrUrl);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        m_elfPath = path;
        m_symbols.clear();
        m_sections.clear();
        m_disassemblyLines.clear();
        m_rawDisassemblyText.clear();
        m_selectedSymbol.clear();
        m_selectedSymbolAddress.clear();
        m_selectedSymbolSize = 0;
        m_instructionCount = 0;
        m_totalFlashBytes = 0;
        m_totalRamBytes = 0;
        m_functionCount = 0;
        emit elfChanged();
        emit analysisChanged();
        emit disassemblyChanged();
        setStatus(QStringLiteral("未找到 ELF 固件文件"),
                  path.isEmpty()
                      ? QStringLiteral("请先编译当前项目，或点击右上角“打开 ELF...”选择要分析的固件文件。")
                      : QStringLiteral("固件文件不存在：%1（请先点击工具栏“编译”生成 ELF）").arg(path));
        return;
    }

    m_elfPath = path;
    emit elfChanged();
    runSymbolsAndSections(initialSymbol);
}

void DisassemblyManager::runSymbolsAndSections(const QString &pendingSymbol)
{
    const QString nmPath = resolveBinutil(QStringLiteral("arm-none-eabi-nm"));
    const QString objdumpPath = resolveBinutil(QStringLiteral("arm-none-eabi-objdump"));

    if (objdumpPath.isEmpty() || nmPath.isEmpty()) {
        setStatus(QStringLiteral("缺少 ARM GCC 反汇编工具"),
                  QStringLiteral("未检测到 arm-none-eabi-objdump / arm-none-eabi-nm，请先在底部状态栏检查 gcc 工具链。"));
        return;
    }

    setBusy(true);
    setStatus(QStringLiteral("正在解析符号表与段分布..."));

    // 1. Run arm-none-eabi-nm to extract symbols & sizes
    QProcess nmProc;
    nmProc.setProcessEnvironment(buildEnvironment());
    QStringList nmArgs = { QStringLiteral("-S"), QStringLiteral("--size-sort"), QStringLiteral("-n") };
    if (m_demangle)
        nmArgs.append(QStringLiteral("-C"));
    nmArgs.append(m_elfPath);
    nmProc.start(nmPath, nmArgs);
    if (!nmProc.waitForFinished(8000)) {
        nmProc.kill();
        setBusy(false);
        setStatus(QStringLiteral("解析超时"), QStringLiteral("arm-none-eabi-nm 执行超时。"));
        return;
    }
    parseSymbolsOutput(QString::fromUtf8(nmProc.readAllStandardOutput()));

    // 2. Run arm-none-eabi-objdump -h to extract sections
    QProcess secProc;
    secProc.setProcessEnvironment(buildEnvironment());
    secProc.start(objdumpPath, { QStringLiteral("-h"), m_elfPath });
    if (secProc.waitForFinished(8000)) {
        parseSectionsOutput(QString::fromUtf8(secProc.readAllStandardOutput()));
    } else {
        secProc.kill();
    }

    emit analysisChanged();
    setBusy(false);

    // Choose initial symbol to disassemble
    QString targetSym = pendingSymbol.trimmed();
    if (!targetSym.isEmpty() && !hasSymbol(targetSym)) {
        // Fallback: case-insensitive or prefix match
        for (const QVariant &v : m_symbols) {
            const QVariantMap m = v.toMap();
            const QString n = m.value(QStringLiteral("name")).toString();
            if (n.compare(targetSym, Qt::CaseInsensitive) == 0) {
                targetSym = n;
                break;
            }
        }
    }
    if (targetSym.isEmpty() || !hasSymbol(targetSym)) {
        if (hasSymbol(QStringLiteral("main"))) {
            targetSym = QStringLiteral("main");
        } else {
            // Pick first function symbol
            for (const QVariant &v : m_symbols) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("category")).toString() == QStringLiteral("code")) {
                    targetSym = m.value(QStringLiteral("name")).toString();
                    break;
                }
            }
        }
    }

    if (!targetSym.isEmpty()) {
        disassembleSymbol(targetSym);
    } else {
        m_disassemblyLines.clear();
        m_rawDisassemblyText.clear();
        m_selectedSymbol.clear();
        m_instructionCount = 0;
        emit disassemblyChanged();
        setStatus(QStringLiteral("已解析 %1 个符号，未检测到可执行函数符号").arg(m_symbols.size()));
    }
}

void DisassemblyManager::parseSymbolsOutput(const QString &output)
{
    m_symbols.clear();
    m_functionCount = 0;

    // Formats:
    //   08000bea 00000014 T main
    //   08000d94 T Reset_Handler
    static const QRegularExpression sizedRe(QStringLiteral("^([0-9a-fA-F]+)\\s+([0-9a-fA-F]+)\\s+([A-Za-z?])\\s+(.+)$"));
    static const QRegularExpression unsizedRe(QStringLiteral("^([0-9a-fA-F]+)\\s+([A-Za-z?])\\s+(.+)$"));

    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        QString addrHex;
        qint64 sizeVal = 0;
        QString typeChar;
        QString name;

        const QRegularExpressionMatch m1 = sizedRe.match(line);
        if (m1.hasMatch()) {
            addrHex = m1.captured(1);
            sizeVal = m1.captured(2).toLongLong(nullptr, 16);
            typeChar = m1.captured(3);
            name = m1.captured(4).trimmed();
        } else {
            const QRegularExpressionMatch m2 = unsizedRe.match(line);
            if (!m2.hasMatch())
                continue;
            addrHex = m2.captured(1);
            typeChar = m2.captured(2);
            name = m2.captured(3).trimmed();
        }

        // Skip internal ARM mapping symbols ($t, $d, $a) and linker absolute symbols with 0 address
        if (name.startsWith(QLatin1Char('$')) || name.startsWith(QStringLiteral(".L")))
            continue;
        if (typeChar == QStringLiteral("A") || typeChar == QStringLiteral("a") || typeChar == QStringLiteral("N"))
            continue;

        QString category = QStringLiteral("other");
        QString kindLabel = QStringLiteral("符号");
        const QChar tc = typeChar.at(0);
        if (tc == QLatin1Char('T') || tc == QLatin1Char('t') || tc == QLatin1Char('W') || tc == QLatin1Char('w')) {
            category = QStringLiteral("code");
            kindLabel = (tc == QLatin1Char('W') || tc == QLatin1Char('w')) ? QStringLiteral("弱函数") : QStringLiteral("函数");
            m_functionCount++;
        } else if (tc == QLatin1Char('R') || tc == QLatin1Char('r')) {
            category = QStringLiteral("data");
            kindLabel = QStringLiteral("只读常量");
        } else if (tc == QLatin1Char('D') || tc == QLatin1Char('d')) {
            category = QStringLiteral("data");
            kindLabel = QStringLiteral("已初始化数据");
        } else if (tc == QLatin1Char('B') || tc == QLatin1Char('b')) {
            category = QStringLiteral("data");
            kindLabel = QStringLiteral("BSS 变量");
        }

        bool okAddr = false;
        const qulonglong addrInt = addrHex.toULongLong(&okAddr, 16);

        QVariantMap sym;
        sym[QStringLiteral("name")] = name;
        sym[QStringLiteral("address")] = QStringLiteral("0x") + addrHex.toUpper().rightJustified(8, QLatin1Char('0'));
        sym[QStringLiteral("addressInt")] = okAddr ? static_cast<qint64>(addrInt) : 0;
        sym[QStringLiteral("size")] = sizeVal;
        sym[QStringLiteral("sizeText")] = sizeVal > 0 ? formatBytes(sizeVal) : QStringLiteral("—");
        sym[QStringLiteral("typeChar")] = typeChar;
        sym[QStringLiteral("kind")] = kindLabel;
        sym[QStringLiteral("category")] = category;
        m_symbols.append(sym);
    }

    // Default sort: code functions first, then largest size descending
    std::sort(m_symbols.begin(), m_symbols.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap ma = a.toMap();
        const QVariantMap mb = b.toMap();
        const bool aCode = (ma.value(QStringLiteral("category")).toString() == QStringLiteral("code"));
        const bool bCode = (mb.value(QStringLiteral("category")).toString() == QStringLiteral("code"));
        if (aCode != bCode)
            return aCode > bCode;
        const qint64 sa = ma.value(QStringLiteral("size")).toLongLong();
        const qint64 sb = mb.value(QStringLiteral("size")).toLongLong();
        if (sa != sb)
            return sa > sb;
        return QString::compare(ma.value(QStringLiteral("name")).toString(),
                                mb.value(QStringLiteral("name")).toString(),
                                Qt::CaseInsensitive) < 0;
    });
}

void DisassemblyManager::parseSectionsOutput(const QString &output)
{
    m_sections.clear();
    m_totalFlashBytes = 0;
    m_totalRamBytes = 0;

    // Example:
    //   1 .text         00000d44  0800010c  0800010c  0000110c  2**2
    //                   CONTENTS, ALLOC, LOAD, READONLY, CODE
    static const QRegularExpression secRe(
        QStringLiteral("^\\s*\\d+\\s+(\\S+)\\s+([0-9a-fA-F]+)\\s+([0-9a-fA-F]+)\\s+([0-9a-fA-F]+)\\s+([0-9a-fA-F]+)\\s+(\\S+)"));

    const QStringList lines = output.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch m = secRe.match(lines.at(i));
        if (!m.hasMatch())
            continue;

        const QString name = m.captured(1);
        const qint64 sizeVal = m.captured(2).toLongLong(nullptr, 16);
        const qulonglong vmaVal = m.captured(3).toULongLong(nullptr, 16);
        const qulonglong lmaVal = m.captured(4).toULongLong(nullptr, 16);
        const QString flags = (i + 1 < lines.size()) ? lines.at(i + 1).trimmed() : QString();

        const bool isAlloc = flags.contains(QStringLiteral("ALLOC"));
        const bool isLoad = flags.contains(QStringLiteral("LOAD"));
        const bool isDebug = flags.contains(QStringLiteral("DEBUGGING")) || name.startsWith(QStringLiteral(".debug"));

        QString region = QStringLiteral("OTHER");
        if (isDebug) {
            region = QStringLiteral("DEBUG");
        } else if (isAlloc) {
            const bool inRam = (vmaVal >= 0x20000000ULL && vmaVal < 0x30000000ULL)
                               || (vmaVal >= 0x10000000ULL && vmaVal < 0x10100000ULL);
            const bool lmaInFlash = (lmaVal >= 0x08000000ULL && lmaVal < 0x10000000ULL);
            if (inRam) {
                m_totalRamBytes += sizeVal;
                if (isLoad && lmaInFlash) {
                    m_totalFlashBytes += sizeVal; // .data occupies both Flash LMA & RAM VMA
                    region = QStringLiteral("FLASH+RAM");
                } else {
                    region = QStringLiteral("RAM");
                }
            } else if (vmaVal >= 0x08000000ULL && vmaVal < 0x10000000ULL) {
                if (isLoad)
                    m_totalFlashBytes += sizeVal;
                region = QStringLiteral("FLASH");
            }
        }

        // Skip empty non-alloc metadata noise unless size > 0
        if (sizeVal == 0 && !isAlloc)
            continue;

        QVariantMap sec;
        sec[QStringLiteral("name")] = name;
        sec[QStringLiteral("size")] = sizeVal;
        sec[QStringLiteral("sizeText")] = formatBytes(sizeVal);
        sec[QStringLiteral("vma")] = QStringLiteral("0x") + m.captured(3).toUpper();
        sec[QStringLiteral("lma")] = QStringLiteral("0x") + m.captured(4).toUpper();
        sec[QStringLiteral("flags")] = flags;
        sec[QStringLiteral("region")] = region;
        sec[QStringLiteral("isCode")] = flags.contains(QStringLiteral("CODE"));
        m_sections.append(sec);
    }
}

void DisassemblyManager::disassembleSymbol(const QString &symbolName)
{
    if (m_elfPath.isEmpty() || symbolName.trimmed().isEmpty())
        return;

    const QString objdumpPath = resolveBinutil(QStringLiteral("arm-none-eabi-objdump"));
    if (objdumpPath.isEmpty()) {
        setStatus(QStringLiteral("缺少 arm-none-eabi-objdump"),
                  QStringLiteral("请先安装或配置 ARM GCC 工具链。"));
        return;
    }

    if (m_disasmProcess) {
        m_disasmProcess->kill();
        m_disasmProcess->deleteLater();
        m_disasmProcess = nullptr;
    }

    m_lastMode = QStringLiteral("symbol");
    m_selectedSymbol = symbolName.trimmed();
    m_selectedSymbolAddress.clear();
    m_selectedSymbolSize = 0;

    for (const QVariant &v : m_symbols) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("name")).toString() == m_selectedSymbol) {
            m_selectedSymbolAddress = m.value(QStringLiteral("address")).toString();
            m_selectedSymbolSize = m.value(QStringLiteral("size")).toInt();
            break;
        }
    }

    setBusy(true);
    setStatus(QStringLiteral("正在反汇编 %1...").arg(m_selectedSymbol));

    QStringList args = { QStringLiteral("-d") };
    if (m_interleaveSource)
        args.append(QStringLiteral("-S"));
    if (m_showLineInfo)
        args.append(QStringLiteral("-l"));
    if (m_demangle)
        args.append(QStringLiteral("-C"));
    args.append(QStringLiteral("--disassemble=") + m_selectedSymbol);
    args.append(m_elfPath);

    auto *proc = new QProcess(this);
    proc->setProcessEnvironment(buildEnvironment());
    m_disasmProcess = proc;

    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_disasmProcess != proc) {
            proc->deleteLater();
            return;
        }
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        const QString err = QString::fromUtf8(proc->readAllStandardError());
        m_disasmProcess = nullptr;
        proc->deleteLater();
        setBusy(false);

        if (exitStatus == QProcess::NormalExit && exitCode == 0) {
            parseDisassemblyOutput(out);
            setStatus(QStringLiteral("已反汇编 %1（%2 条指令）").arg(m_selectedSymbol).arg(m_instructionCount));
        } else {
            m_disassemblyLines.clear();
            m_rawDisassemblyText = err;
            m_instructionCount = 0;
            emit disassemblyChanged();
            setStatus(QStringLiteral("反汇编失败"), err.isEmpty() ? QStringLiteral("arm-none-eabi-objdump 返回错误码 %1").arg(exitCode) : err.trimmed());
        }
    });

    proc->start(objdumpPath, args);
}

void DisassemblyManager::disassembleSection(const QString &sectionName)
{
    if (m_elfPath.isEmpty() || sectionName.trimmed().isEmpty())
        return;

    const QString objdumpPath = resolveBinutil(QStringLiteral("arm-none-eabi-objdump"));
    if (objdumpPath.isEmpty())
        return;

    if (m_disasmProcess) {
        m_disasmProcess->kill();
        m_disasmProcess->deleteLater();
        m_disasmProcess = nullptr;
    }

    m_lastMode = QStringLiteral("section");
    m_selectedSymbol = sectionName.trimmed();
    m_selectedSymbolAddress.clear();
    m_selectedSymbolSize = 0;
    for (const QVariant &v : m_sections) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("name")).toString() == m_selectedSymbol) {
            m_selectedSymbolAddress = m.value(QStringLiteral("vma")).toString();
            m_selectedSymbolSize = m.value(QStringLiteral("size")).toInt();
            break;
        }
    }

    setBusy(true);
    setStatus(QStringLiteral("正在反汇编段 %1...").arg(m_selectedSymbol));

    QStringList args = { QStringLiteral("-d"), QStringLiteral("-j"), m_selectedSymbol };
    if (m_interleaveSource)
        args.append(QStringLiteral("-S"));
    if (m_showLineInfo)
        args.append(QStringLiteral("-l"));
    if (m_demangle)
        args.append(QStringLiteral("-C"));
    args.append(m_elfPath);

    auto *proc = new QProcess(this);
    proc->setProcessEnvironment(buildEnvironment());
    m_disasmProcess = proc;

    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_disasmProcess != proc) {
            proc->deleteLater();
            return;
        }
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        const QString err = QString::fromUtf8(proc->readAllStandardError());
        m_disasmProcess = nullptr;
        proc->deleteLater();
        setBusy(false);

        if (exitStatus == QProcess::NormalExit && exitCode == 0) {
            parseDisassemblyOutput(out);
            setStatus(QStringLiteral("已反汇编段 %1（%2 条指令）").arg(m_selectedSymbol).arg(m_instructionCount));
        } else {
            m_disassemblyLines.clear();
            m_rawDisassemblyText = err;
            m_instructionCount = 0;
            emit disassemblyChanged();
            setStatus(QStringLiteral("反汇编段失败"), err.trimmed());
        }
    });

    proc->start(objdumpPath, args);
}

QString DisassemblyManager::classifyInstruction(const QString &mnemonic) const
{
    const QString m = mnemonic.toLower();
    // Remove Thumb width suffix (.n / .w)
    const int dot = m.indexOf(QLatin1Char('.'));
    const QString base = dot > 0 ? m.left(dot) : m;

    if (base == QStringLiteral("b") || base == QStringLiteral("bl") || base == QStringLiteral("bx")
        || base == QStringLiteral("blx") || base == QStringLiteral("cbz") || base == QStringLiteral("cbnz")
        || base == QStringLiteral("tbb") || base == QStringLiteral("tbh")
        || (base.startsWith(QLatin1Char('b')) && base.length() == 3)
        || base == QStringLiteral("it") || base.startsWith(QStringLiteral("ite")) || base.startsWith(QStringLiteral("itt"))) {
        return QStringLiteral("branch");
    }

    if (base.startsWith(QStringLiteral("ldr")) || base.startsWith(QStringLiteral("str"))
        || base.startsWith(QStringLiteral("ldm")) || base.startsWith(QStringLiteral("stm"))
        || base == QStringLiteral("push") || base == QStringLiteral("pop")
        || base.startsWith(QStringLiteral("vldr")) || base.startsWith(QStringLiteral("vstr"))
        || base.startsWith(QStringLiteral("vpush")) || base.startsWith(QStringLiteral("vpop"))) {
        return QStringLiteral("mem");
    }

    if (base == QStringLiteral("nop") || base == QStringLiteral("wfi") || base == QStringLiteral("wfe")
        || base == QStringLiteral("sev") || base == QStringLiteral("dsb") || base == QStringLiteral("dmb")
        || base == QStringLiteral("isb") || base == QStringLiteral("svc") || base == QStringLiteral("bkpt")
        || base == QStringLiteral("mrs") || base == QStringLiteral("msr")
        || base == QStringLiteral("cpsid") || base == QStringLiteral("cpsie")) {
        return QStringLiteral("sys");
    }

    if (base.startsWith(QStringLiteral("mov")) || base.startsWith(QStringLiteral("add"))
        || base.startsWith(QStringLiteral("sub")) || base.startsWith(QStringLiteral("cmp"))
        || base.startsWith(QStringLiteral("cmn")) || base.startsWith(QStringLiteral("tst"))
        || base.startsWith(QStringLiteral("and")) || base.startsWith(QStringLiteral("orr"))
        || base.startsWith(QStringLiteral("orn")) || base.startsWith(QStringLiteral("eor"))
        || base.startsWith(QStringLiteral("bic")) || base.startsWith(QStringLiteral("mvn"))
        || base.startsWith(QStringLiteral("lsl")) || base.startsWith(QStringLiteral("lsr"))
        || base.startsWith(QStringLiteral("asr")) || base.startsWith(QStringLiteral("ror"))
        || base.startsWith(QStringLiteral("mul")) || base.startsWith(QStringLiteral("mla"))
        || base.startsWith(QStringLiteral("udiv")) || base.startsWith(QStringLiteral("sdiv"))
        || base.startsWith(QStringLiteral("uxt")) || base.startsWith(QStringLiteral("sxt"))
        || base.startsWith(QStringLiteral("bfi")) || base.startsWith(QStringLiteral("ubfx"))
        || base.startsWith(QStringLiteral("adr"))) {
        return QStringLiteral("alu");
    }

    return QStringLiteral("other");
}

void DisassemblyManager::parseDisassemblyOutput(const QString &output)
{
    m_disassemblyLines.clear();
    m_rawDisassemblyText = output;
    m_instructionCount = 0;

    static const QRegularExpression funcHeaderRe(QStringLiteral("^([0-9a-fA-F]+)\\s+<([^>]+)>:$"));
    static const QRegularExpression insnRe(
        QStringLiteral("^\\s*([0-9a-fA-F]+):\\s+([0-9a-fA-F]{4}(?:\\s+[0-9a-fA-F]{4})?)\\s+(\\S+)(?:\\s+(.*))?$"));
    static const QRegularExpression fileLocRe(QStringLiteral("^(/[^:]+|[A-Za-z]:\\\\[^:]+):(\\d+)(?:\\s+\\(discriminator.*\\))?$"));
    static const QRegularExpression targetSymRe(QStringLiteral("<([^+>]+)(?:\\+0x[0-9a-fA-F]+)?>"));

    const QStringList lines = output.split(QLatin1Char('\n'));
    bool seenContent = false;
    constexpr int kMaxRenderedRows = 6000;

    for (const QString &rawLine : lines) {
        if (m_disassemblyLines.size() >= kMaxRenderedRows) {
            QVariantMap trunc;
            trunc[QStringLiteral("kind")] = QStringLiteral("meta");
            trunc[QStringLiteral("text")] = QStringLiteral("……（输出超过 %1 行已截断显示，可点击右上角“导出 .lst”查看完整反汇编）").arg(kMaxRenderedRows);
            m_disassemblyLines.append(trunc);
            break;
        }

        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty())
            continue;

        if (!seenContent && (trimmed.contains(QStringLiteral("file format")) || trimmed.startsWith(QStringLiteral("Disassembly of section")))) {
            continue;
        }

        // 1. Function header: 08000bea <main>:
        const QRegularExpressionMatch fm = funcHeaderRe.match(trimmed);
        if (fm.hasMatch()) {
            seenContent = true;
            QVariantMap row;
            row[QStringLiteral("kind")] = QStringLiteral("func");
            row[QStringLiteral("address")] = QStringLiteral("0x") + fm.captured(1).toUpper().rightJustified(8, QLatin1Char('0'));
            row[QStringLiteral("name")] = fm.captured(2);
            row[QStringLiteral("text")] = trimmed;
            m_disassemblyLines.append(row);
            continue;
        }

        // 2. Instruction line:  8000bee:  f7ff fad9   bl  80001a4 <HAL_Init>
        const QRegularExpressionMatch im = insnRe.match(rawLine);
        if (im.hasMatch()) {
            seenContent = true;
            m_instructionCount++;

            const QString addrHex = im.captured(1).toUpper().rightJustified(8, QLatin1Char('0'));
            const QString bytesStr = im.captured(2).trimmed();
            const QString mnemonic = im.captured(3).trimmed();
            QString rest = im.captured(4).trimmed();

            QString operands = rest;
            QString comment;
            const int semiIdx = rest.indexOf(QLatin1Char(';'));
            if (semiIdx >= 0) {
                operands = rest.left(semiIdx).trimmed();
                comment = rest.mid(semiIdx).trimmed();
            } else {
                const int atIdx = rest.indexOf(QStringLiteral("@ "));
                if (atIdx >= 0) {
                    operands = rest.left(atIdx).trimmed();
                    comment = rest.mid(atIdx).trimmed();
                }
            }

            QString branchTarget;
            const QRegularExpressionMatch tm = targetSymRe.match(operands);
            if (tm.hasMatch()) {
                const QString cand = tm.captured(1).trimmed();
                if (!cand.isEmpty() && cand != m_selectedSymbol && hasSymbol(cand))
                    branchTarget = cand;
            }

            QVariantMap row;
            row[QStringLiteral("kind")] = QStringLiteral("insn");
            row[QStringLiteral("address")] = QStringLiteral("0x") + addrHex;
            row[QStringLiteral("bytes")] = bytesStr;
            row[QStringLiteral("mnemonic")] = mnemonic;
            row[QStringLiteral("operands")] = operands;
            row[QStringLiteral("comment")] = comment;
            row[QStringLiteral("insnClass")] = classifyInstruction(mnemonic);
            row[QStringLiteral("branchTarget")] = branchTarget;
            m_disassemblyLines.append(row);
            continue;
        }

        // 3. Source file:line marker: /path/to/main.c:65
        const QRegularExpressionMatch lm = fileLocRe.match(trimmed);
        if (lm.hasMatch()) {
            seenContent = true;
            const QString filePath = lm.captured(1);
            const int lineNum = lm.captured(2).toInt();
            QVariantMap row;
            row[QStringLiteral("kind")] = QStringLiteral("file");
            row[QStringLiteral("filePath")] = filePath;
            row[QStringLiteral("displayFile")] = QFileInfo(filePath).fileName();
            row[QStringLiteral("lineNumber")] = lineNum;
            row[QStringLiteral("text")] = QStringLiteral("%1:%2").arg(QFileInfo(filePath).fileName()).arg(lineNum);
            m_disassemblyLines.append(row);
            continue;
        }

        // 4. Function label repeat like "main():" -> skip redundant line
        if (trimmed.endsWith(QStringLiteral("():")) && seenContent) {
            continue;
        }

        // 5. Interleaved C source code line
        if (seenContent) {
            QVariantMap row;
            row[QStringLiteral("kind")] = QStringLiteral("source");
            row[QStringLiteral("text")] = rawLine;
            m_disassemblyLines.append(row);
        }
    }

    emit disassemblyChanged();
}

QVariantMap DisassemblyManager::exportDisassembly(const QString &destUrlOrPath, bool fullElf)
{
    QVariantMap res;
    res[QStringLiteral("ok")] = false;

    if (m_elfPath.isEmpty()) {
        res[QStringLiteral("error")] = QStringLiteral("尚未加载 ELF 固件文件。");
        return res;
    }

    const QString destPath = normalizePath(destUrlOrPath);
    if (destPath.isEmpty()) {
        res[QStringLiteral("error")] = QStringLiteral("未指定导出路径。");
        return res;
    }

    QString content;
    if (fullElf) {
        const QString objdumpPath = resolveBinutil(QStringLiteral("arm-none-eabi-objdump"));
        if (objdumpPath.isEmpty()) {
            res[QStringLiteral("error")] = QStringLiteral("未找到 arm-none-eabi-objdump。");
            return res;
        }
        QProcess proc;
        proc.setProcessEnvironment(buildEnvironment());
        QStringList args = { QStringLiteral("-d") };
        if (m_interleaveSource)
            args.append(QStringLiteral("-S"));
        if (m_showLineInfo)
            args.append(QStringLiteral("-l"));
        if (m_demangle)
            args.append(QStringLiteral("-C"));
        args.append(m_elfPath);
        proc.start(objdumpPath, args);
        if (!proc.waitForFinished(15000)) {
            proc.kill();
            res[QStringLiteral("error")] = QStringLiteral("导出整包反汇编超时。");
            return res;
        }
        content = QString::fromUtf8(proc.readAllStandardOutput());
    } else {
        content = m_rawDisassemblyText;
    }

    QFile outFile(destPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        res[QStringLiteral("error")] = QStringLiteral("无法写入文件：%1").arg(outFile.errorString());
        return res;
    }
    outFile.write(content.toUtf8());
    outFile.close();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("path")] = destPath;
    return res;
}
