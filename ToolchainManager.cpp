#include "ToolchainManager.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace {
QString normalizeInputPath(const QString &rawInput)
{
    QString trimmed = rawInput.trimmed();
    if (trimmed.isEmpty())
        return {};

    if (trimmed.startsWith(QStringLiteral("file://"))) {
        QUrl url(trimmed);
        if (url.isLocalFile())
            return url.toLocalFile();
    }
    return trimmed;
}

QString firstNonEmptyLine(const QString &text)
{
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            return trimmed;
    }
    return {};
}
} // namespace

ToolchainManager::ToolchainManager(QObject *parent)
    : QAbstractListModel(parent)
{
    QSettings settings;

    auto addTool = [&](const QString &id,
                       const QString &label,
                       const QString &displayName,
                       const QString &executable,
                       const QStringList &altExecutables,
                       const QStringList &versionArgs,
                       const QStringList &brewInstallArgs,
                       const QString &installCommand) {
        ToolEntry entry;
        entry.id = id;
        entry.label = label;
        entry.displayName = displayName;
        entry.executable = executable;
        entry.altExecutables = altExecutables;
        entry.versionArgs = versionArgs;
        entry.brewInstallArgs = brewInstallArgs;
        entry.installCommand = installCommand;
        entry.customPath = settings.value(QStringLiteral("toolchain/%1/customPath").arg(id)).toString().trimmed();
        m_tools.append(entry);
    };

    addTool(QStringLiteral("brew"),
            QStringLiteral("brew"),
            QStringLiteral("Homebrew"),
            QStringLiteral("brew"),
            {},
            {QStringLiteral("--version")},
            {},
            QStringLiteral("/bin/bash -c \"$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\""));

    addTool(QStringLiteral("cmake"),
            QStringLiteral("cmake"),
            QStringLiteral("CMake"),
            QStringLiteral("cmake"),
            {},
            {QStringLiteral("--version")},
            {QStringLiteral("install"), QStringLiteral("cmake")},
            QStringLiteral("brew install cmake"));

    addTool(QStringLiteral("ninja"),
            QStringLiteral("ninja"),
            QStringLiteral("Ninja (CubeMX 构建器)"),
            QStringLiteral("ninja"),
            {},
            {QStringLiteral("--version")},
            {QStringLiteral("install"), QStringLiteral("ninja")},
            QStringLiteral("brew install ninja"));

    addTool(QStringLiteral("gcc"),
            QStringLiteral("gcc"),
            QStringLiteral("ARM GCC (arm-none-eabi-gcc)"),
            QStringLiteral("arm-none-eabi-gcc"),
            {},
            {QStringLiteral("--version")},
            {QStringLiteral("install"), QStringLiteral("--cask"), QStringLiteral("gcc-arm-embedded")},
            QStringLiteral("brew install --cask gcc-arm-embedded"));

    addTool(QStringLiteral("openocd"),
            QStringLiteral("openocd"),
            QStringLiteral("OpenOCD"),
            QStringLiteral("openocd"),
            {},
            {QStringLiteral("--version")},
            {QStringLiteral("install"), QStringLiteral("openocd")},
            QStringLiteral("brew install openocd"));

    addTool(QStringLiteral("stlink"),
            QStringLiteral("stlink"),
            QStringLiteral("ST-Link Tools (st-info / st-flash)"),
            QStringLiteral("st-info"),
            {QStringLiteral("st-flash")},
            {QStringLiteral("--version")},
            {QStringLiteral("install"), QStringLiteral("stlink")},
            QStringLiteral("brew install stlink"));

    QTimer::singleShot(100, this, &ToolchainManager::detectAll);
}

ToolchainManager::~ToolchainManager()
{
    for (QProcess *proc : std::as_const(m_detectProcesses)) {
        if (proc) {
            proc->disconnect(this);
            proc->kill();
            proc->waitForFinished(1000);
        }
    }
    for (QProcess *proc : std::as_const(m_installProcesses)) {
        if (proc) {
            proc->disconnect(this);
            proc->kill();
            proc->waitForFinished(1000);
        }
    }
    if (m_stlinkProbeProcess) {
        m_stlinkProbeProcess->disconnect(this);
        m_stlinkProbeProcess->kill();
        m_stlinkProbeProcess->waitForFinished(1000);
    }
}

int ToolchainManager::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_tools.size();
}

QVariant ToolchainManager::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tools.size())
        return {};

    const ToolEntry &entry = m_tools.at(index.row());
    switch (role) {
    case IdRole:
        return entry.id;
    case LabelRole:
        return entry.label;
    case DisplayNameRole:
        return entry.displayName;
    case ExecutableRole:
        return entry.executable;
    case InstalledRole:
        return entry.installed;
    case CheckingRole:
        return entry.checking;
    case InstallingRole:
        return entry.installing;
    case ResolvedPathRole:
        return entry.resolvedPath;
    case CustomPathRole:
        return entry.customPath;
    case VersionSummaryRole:
        return entry.versionSummary;
    case VersionOutputRole:
        return entry.versionOutput;
    case InstallCommandRole:
        return entry.installCommand;
    case InstallLogRole:
        return entry.installLog;
    default:
        return {};
    }
}

QHash<int, QByteArray> ToolchainManager::roleNames() const
{
    return {
        {IdRole, "toolId"},
        {LabelRole, "label"},
        {DisplayNameRole, "displayName"},
        {ExecutableRole, "executable"},
        {InstalledRole, "installed"},
        {CheckingRole, "checking"},
        {InstallingRole, "installing"},
        {ResolvedPathRole, "resolvedPath"},
        {CustomPathRole, "customPath"},
        {VersionSummaryRole, "versionSummary"},
        {VersionOutputRole, "versionOutput"},
        {InstallCommandRole, "installCommand"},
        {InstallLogRole, "installLog"}
    };
}

int ToolchainManager::findIndex(const QString &toolId) const
{
    for (int i = 0; i < m_tools.size(); ++i) {
        if (m_tools.at(i).id == toolId)
            return i;
    }
    return -1;
}

QProcessEnvironment ToolchainManager::buildProcessEnvironment() const
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString currentPath = env.value(QStringLiteral("PATH"));
    QStringList searchDirs = {
        QStringLiteral("/opt/homebrew/bin"),
        QStringLiteral("/opt/homebrew/sbin"),
        QStringLiteral("/usr/local/bin"),
        QStringLiteral("/usr/local/sbin"),
        QStringLiteral("/Applications/CMake.app/Contents/bin")
    };

    // Include Arm GNU Toolchain default macOS install dirs if present
    QDir armDir(QStringLiteral("/Applications/ArmGNUToolchain"));
    if (armDir.exists()) {
        const QStringList subdirs = armDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const QString &sub : subdirs) {
            const QString binDir = armDir.filePath(sub + QStringLiteral("/arm-none-eabi/bin"));
            if (QDir(binDir).exists())
                searchDirs.append(binDir);
        }
    }

    // Include custom paths' parent directories so dependent tools can find each other
    for (const ToolEntry &t : m_tools) {
        if (!t.customPath.isEmpty()) {
            QFileInfo info(t.customPath);
            if (info.isDir())
                searchDirs.prepend(info.absoluteFilePath());
            else if (info.exists())
                searchDirs.prepend(info.absolutePath());
        }
    }

    if (!currentPath.isEmpty())
        searchDirs.append(currentPath.split(QLatin1Char(':'), Qt::SkipEmptyParts));

    searchDirs.removeDuplicates();
    env.insert(QStringLiteral("PATH"), searchDirs.join(QLatin1Char(':')));
    env.insert(QStringLiteral("HOMEBREW_NO_AUTO_UPDATE"), QStringLiteral("1"));
    return env;
}

QString ToolchainManager::resolveExecutablePath(const ToolEntry &entry) const
{
    QStringList names;
    names.append(entry.executable);
    names.append(entry.altExecutables);

    // 1. Check user-configured custom path first
    if (!entry.customPath.isEmpty()) {
        QFileInfo info(entry.customPath);
        if (info.isFile() && info.isExecutable())
            return info.absoluteFilePath();

        if (info.isDir()) {
            QDir dir(info.absoluteFilePath());
            for (const QString &name : names) {
                const QString direct = dir.filePath(name);
                if (QFileInfo(direct).isExecutable())
                    return direct;
                const QString inBin = dir.filePath(QStringLiteral("bin/") + name);
                if (QFileInfo(inBin).isExecutable())
                    return inBin;
            }
        }
        return {};
    }

    // 2. Search enriched macOS PATH
    const QProcessEnvironment env = buildProcessEnvironment();
    const QStringList searchPaths = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString &name : names) {
        const QString found = QStandardPaths::findExecutable(name, searchPaths);
        if (!found.isEmpty())
            return found;
    }

    return {};
}

void ToolchainManager::notifyToolChanged(int row)
{
    if (row < 0 || row >= m_tools.size())
        return;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx);
    emit toolUpdated(m_tools.at(row).id);
}

void ToolchainManager::detectAll()
{
    for (const ToolEntry &entry : m_tools)
        detectTool(entry.id);
}

void ToolchainManager::detectTool(const QString &toolId)
{
    const int row = findIndex(toolId);
    if (row < 0)
        return;

    // Cancel any existing detection process for this tool
    if (QProcess *oldProc = m_detectProcesses.take(toolId)) {
        oldProc->disconnect(this);
        oldProc->kill();
        oldProc->deleteLater();
    }

    ToolEntry &entry = m_tools[row];
    entry.checking = true;
    notifyToolChanged(row);

    const QString execPath = resolveExecutablePath(entry);
    if (execPath.isEmpty()) {
        entry.checking = false;
        entry.installed = false;
        entry.resolvedPath.clear();
        entry.versionSummary.clear();
        entry.versionOutput = entry.customPath.isEmpty()
            ? QStringLiteral("未在系统路径（/opt/homebrew/bin、/usr/local/bin、PATH）中检测到 %1。").arg(entry.executable)
            : QStringLiteral("在指定路径中未找到可执行文件：%1").arg(entry.customPath);
        notifyToolChanged(row);
        return;
    }

    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->setProcessEnvironment(buildProcessEnvironment());
    m_detectProcesses.insert(toolId, proc);

    auto *timeoutTimer = new QTimer(proc);
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, proc, [proc]() {
        if (proc->state() != QProcess::NotRunning)
            proc->kill();
    });

    connect(proc, &QProcess::finished, this, [this, toolId, execPath, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_detectProcesses.value(toolId) != proc) {
            proc->deleteLater();
            return;
        }
        m_detectProcesses.remove(toolId);

        const int currentRow = findIndex(toolId);
        if (currentRow >= 0) {
            ToolEntry &t = m_tools[currentRow];
            const QString rawOutput = QString::fromUtf8(proc->readAll()).trimmed();
            t.checking = false;
            if (exitStatus == QProcess::NormalExit && (exitCode == 0 || !rawOutput.isEmpty())) {
                t.installed = true;
                t.resolvedPath = execPath;
                t.versionOutput = rawOutput.isEmpty() ? QStringLiteral("已检测到可执行文件：%1").arg(execPath) : rawOutput;
                t.versionSummary = firstNonEmptyLine(t.versionOutput);
            } else {
                t.installed = false;
                t.resolvedPath = execPath;
                t.versionSummary.clear();
                t.versionOutput = rawOutput.isEmpty()
                    ? QStringLiteral("执行 %1 %2 失败（退出码 %3）").arg(execPath, t.versionArgs.join(QLatin1Char(' '))).arg(exitCode)
                    : rawOutput;
            }
            notifyToolChanged(currentRow);
            if (toolId == QStringLiteral("stlink") && t.installed) {
                probeStlinkTarget();
            }
        }
        proc->deleteLater();
    });

    connect(proc, &QProcess::errorOccurred, this, [this, toolId, execPath, proc](QProcess::ProcessError) {
        if (m_detectProcesses.value(toolId) != proc) {
            proc->deleteLater();
            return;
        }
        m_detectProcesses.remove(toolId);

        const int currentRow = findIndex(toolId);
        if (currentRow >= 0) {
            ToolEntry &t = m_tools[currentRow];
            t.checking = false;
            t.installed = false;
            t.resolvedPath = execPath;
            t.versionSummary.clear();
            t.versionOutput = QStringLiteral("无法启动 %1：%2").arg(execPath, proc->errorString());
            notifyToolChanged(currentRow);
            if (toolId == QStringLiteral("stlink") && t.installed) {
                probeStlinkTarget();
            }
        }
        proc->deleteLater();
    });

    timeoutTimer->start(8000);
    proc->start(execPath, entry.versionArgs);
}

void ToolchainManager::setCustomPath(const QString &toolId, const QString &pathOrUrl)
{
    const int row = findIndex(toolId);
    if (row < 0)
        return;

    const QString cleaned = normalizeInputPath(pathOrUrl);
    m_tools[row].customPath = cleaned;

    QSettings settings;
    if (cleaned.isEmpty())
        settings.remove(QStringLiteral("toolchain/%1/customPath").arg(toolId));
    else
        settings.setValue(QStringLiteral("toolchain/%1/customPath").arg(toolId), cleaned);

    notifyToolChanged(row);
    detectTool(toolId);
}

void ToolchainManager::clearCustomPath(const QString &toolId)
{
    setCustomPath(toolId, QString());
}

void ToolchainManager::installTool(const QString &toolId)
{
    const int row = findIndex(toolId);
    if (row < 0)
        return;

    if (m_installProcesses.contains(toolId))
        return;

    ToolEntry &entry = m_tools[row];

    // Special case: Homebrew installation requires interactive sudo in macOS Terminal
    if (toolId == QStringLiteral("brew")) {
        entry.installLog = QStringLiteral("正在打开 macOS 终端运行 Homebrew 官方安装脚本...\n命令：\n%1\n\n请在弹出的终端窗口中按提示输入密码完成安装，安装完成后点击下方“手动检测”。")
                               .arg(entry.installCommand);
        notifyToolChanged(row);

        const QString appleScript = QStringLiteral(
            "tell application \"Terminal\"\n"
            "  activate\n"
            "  do script \"/bin/bash -c \\\"$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\\\"\"\n"
            "end tell"
        );
        QProcess::startDetached(QStringLiteral("/usr/bin/osascript"), {QStringLiteral("-e"), appleScript});
        emit logMessage(QStringLiteral("[Toolchain] 已在终端启动 Homebrew 安装脚本。"));
        return;
    }

    // Locate brew for Homebrew-based packages
    const int brewRow = findIndex(QStringLiteral("brew"));
    QString brewPath;
    if (brewRow >= 0) {
        brewPath = m_tools.at(brewRow).resolvedPath;
        if (brewPath.isEmpty())
            brewPath = resolveExecutablePath(m_tools.at(brewRow));
    }

    if (brewPath.isEmpty()) {
        entry.installLog = QStringLiteral("未检测到 Homebrew（brew），无法执行自动安装。\n请先点击状态栏中的 brew 进行安装，或手动设置 %1 的本地路径。")
                               .arg(entry.executable);
        notifyToolChanged(row);
        emit logMessage(QStringLiteral("[Toolchain] 安装 %1 失败：未检测到 Homebrew。").arg(entry.label));
        return;
    }

    entry.installing = true;
    entry.installLog = QStringLiteral("$ %1 %2\n").arg(brewPath, entry.brewInstallArgs.join(QLatin1Char(' ')));
    notifyToolChanged(row);
    emit logMessage(QStringLiteral("[Toolchain] 开始通过 Homebrew 安装 %1 ...").arg(entry.displayName));

    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->setProcessEnvironment(buildProcessEnvironment());
    m_installProcesses.insert(toolId, proc);

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, toolId, proc]() {
        const int currentRow = findIndex(toolId);
        if (currentRow < 0)
            return;
        const QString chunk = QString::fromUtf8(proc->readAll());
        if (!chunk.isEmpty()) {
            m_tools[currentRow].installLog.append(chunk);
            notifyToolChanged(currentRow);
        }
    });

    connect(proc, &QProcess::finished, this, [this, toolId, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_installProcesses.value(toolId) != proc) {
            proc->deleteLater();
            return;
        }
        m_installProcesses.remove(toolId);

        const int currentRow = findIndex(toolId);
        if (currentRow >= 0) {
            ToolEntry &t = m_tools[currentRow];
            const QString tail = QString::fromUtf8(proc->readAll());
            if (!tail.isEmpty())
                t.installLog.append(tail);

            t.installing = false;
            if (exitStatus == QProcess::NormalExit && exitCode == 0) {
                t.installLog.append(QStringLiteral("\n[完成] %1 安装完成，正在重新检测环境...\n").arg(t.displayName));
                emit logMessage(QStringLiteral("[Toolchain] %1 安装成功。").arg(t.displayName));
            } else {
                t.installLog.append(QStringLiteral("\n[失败] 安装进程退出（退出码 %1）。如提示需要管理员密码，请在系统终端中手动运行：\n%2\n")
                                        .arg(exitCode)
                                        .arg(t.installCommand));
                emit logMessage(QStringLiteral("[Toolchain] %1 安装失败（退出码 %2）。").arg(t.displayName).arg(exitCode));
            }
            notifyToolChanged(currentRow);
            detectTool(toolId);
        }
        proc->deleteLater();
    });

    connect(proc, &QProcess::errorOccurred, this, [this, toolId, proc](QProcess::ProcessError) {
        if (m_installProcesses.value(toolId) != proc) {
            proc->deleteLater();
            return;
        }
        m_installProcesses.remove(toolId);

        const int currentRow = findIndex(toolId);
        if (currentRow >= 0) {
            ToolEntry &t = m_tools[currentRow];
            t.installing = false;
            t.installLog.append(QStringLiteral("\n[错误] 无法启动 Homebrew：%1\n").arg(proc->errorString()));
            notifyToolChanged(currentRow);
            if (toolId == QStringLiteral("stlink") && t.installed) {
                probeStlinkTarget();
            }
        }
        proc->deleteLater();
    });

    proc->start(brewPath, entry.brewInstallArgs);
}

QVariantMap ToolchainManager::getToolInfo(const QString &toolId) const
{
    QVariantMap map;
    const int row = findIndex(toolId);
    if (row < 0)
        return map;

    const ToolEntry &e = m_tools.at(row);
    map[QStringLiteral("toolId")] = e.id;
    map[QStringLiteral("label")] = e.label;
    map[QStringLiteral("displayName")] = e.displayName;
    map[QStringLiteral("executable")] = e.executable;
    map[QStringLiteral("installed")] = e.installed;
    map[QStringLiteral("checking")] = e.checking;
    map[QStringLiteral("installing")] = e.installing;
    map[QStringLiteral("resolvedPath")] = e.resolvedPath;
    map[QStringLiteral("customPath")] = e.customPath;
    map[QStringLiteral("versionSummary")] = e.versionSummary;
    map[QStringLiteral("versionOutput")] = e.versionOutput;
    map[QStringLiteral("installCommand")] = e.installCommand;
    map[QStringLiteral("installLog")] = e.installLog;
    return map;
}

QString ToolchainManager::executablePathFor(const QString &toolId) const
{
    if (toolId == QStringLiteral("gdb")) {
        const QString gccPath = executablePathFor(QStringLiteral("gcc"));
        if (!gccPath.isEmpty()) {
            const QString sibling = QFileInfo(gccPath).dir().filePath(QStringLiteral("arm-none-eabi-gdb"));
            if (QFileInfo(sibling).isExecutable())
                return sibling;
        }
        const QProcessEnvironment env = buildProcessEnvironment();
        const QStringList searchPaths = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        const QString found = QStandardPaths::findExecutable(QStringLiteral("arm-none-eabi-gdb"), searchPaths);
        if (!found.isEmpty())
            return found;
        return QStandardPaths::findExecutable(QStringLiteral("gdb-multiarch"), searchPaths);
    }

    const int row = findIndex(toolId);
    if (row < 0)
        return {};
    const ToolEntry &entry = m_tools.at(row);
    if (!entry.resolvedPath.isEmpty())
        return entry.resolvedPath;
    return resolveExecutablePath(entry);
}

QProcessEnvironment ToolchainManager::toolchainEnvironment() const
{
    return buildProcessEnvironment();
}

bool ToolchainManager::stlinkProbing() const
{
    return m_stlinkProbing;
}

bool ToolchainManager::stlinkTargetConnected() const
{
    return m_stlinkTargetConnected;
}

QString ToolchainManager::stlinkTargetStatus() const
{
    return m_stlinkTargetStatus;
}

QString ToolchainManager::stlinkTargetOutput() const
{
    return m_stlinkTargetOutput;
}

void ToolchainManager::probeStlinkTarget()
{
    if (m_stlinkProbeProcess) {
        m_stlinkProbeProcess->disconnect(this);
        m_stlinkProbeProcess->kill();
        m_stlinkProbeProcess->deleteLater();
        m_stlinkProbeProcess = nullptr;
    }

    const int row = findIndex(QStringLiteral("stlink"));
    QString stInfoPath;
    if (row >= 0) {
        const ToolEntry &entry = m_tools.at(row);
        QString candidate = entry.resolvedPath.isEmpty() ? resolveExecutablePath(entry) : entry.resolvedPath;
        if (!candidate.isEmpty()) {
            QFileInfo info(candidate);
            if (info.fileName() == QStringLiteral("st-info")) {
                stInfoPath = info.absoluteFilePath();
            } else {
                const QString sibling = info.dir().filePath(QStringLiteral("st-info"));
                if (QFileInfo(sibling).isExecutable())
                    stInfoPath = sibling;
            }
        }
    }

    if (stInfoPath.isEmpty()) {
        m_stlinkProbing = false;
        m_stlinkTargetConnected = false;
        m_stlinkTargetStatus = QStringLiteral("未安装 st-info");
        m_stlinkTargetOutput = QStringLiteral("未检测到 st-info 可执行文件，请先安装或配置 stlink 路径。");
        emit stlinkTargetChanged();
        return;
    }

    m_stlinkProbing = true;
    m_stlinkTargetStatus = QStringLiteral("正在检测 Target...");
    emit stlinkTargetChanged();

    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->setProcessEnvironment(buildProcessEnvironment());
    m_stlinkProbeProcess = proc;

    auto *timeoutTimer = new QTimer(proc);
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, proc, [proc]() {
        if (proc->state() != QProcess::NotRunning)
            proc->kill();
    });

    auto parseAndApply = [this](const QString &raw) {
        QStringList infoLines;
        QStringList probeLines;
        QString chipName;
        int foundCount = 0;
        bool hasValidChipId = false;

        static const QRegularExpression foundRe(QStringLiteral("^Found\\s+(\\d+)\\s+stlink\\s+programmers"));
        static const QRegularExpression chipInfoRe(QStringLiteral("INFO\\s+[^:]+:\\s*([^:]+):\\s*.*(?:SRAM|flash)"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression chipIdRe(QStringLiteral("^chipid:\\s*(0x[0-9a-fA-F]+)$"));

        const QStringList lines = raw.split(QLatin1Char('\n'));
        for (const QString &rawLine : lines) {
            QString line = rawLine;
            if (line.endsWith(QLatin1Char('\r')))
                line.chop(1);
            const QString trimmed = line.trimmed();
            if (trimmed.isEmpty())
                continue;

            if (line.contains(QStringLiteral(" INFO "))
                && (line.contains(QStringLiteral("SRAM"), Qt::CaseInsensitive)
                    || line.contains(QStringLiteral("flash"), Qt::CaseInsensitive))) {
                infoLines.append(line);
                const QRegularExpressionMatch m = chipInfoRe.match(line);
                if (m.hasMatch() && chipName.isEmpty())
                    chipName = m.captured(1).trimmed();
                continue;
            }

            const QRegularExpressionMatch foundMatch = foundRe.match(trimmed);
            if (foundMatch.hasMatch()) {
                foundCount = foundMatch.captured(1).toInt();
                probeLines.append(trimmed);
                continue;
            }

            if (trimmed.startsWith(QStringLiteral("version:"))
                || trimmed.startsWith(QStringLiteral("serial:"))
                || trimmed.startsWith(QStringLiteral("flash:"))
                || trimmed.startsWith(QStringLiteral("sram:"))
                || trimmed.startsWith(QStringLiteral("chipid:"))) {
                probeLines.append(line);
                const QRegularExpressionMatch idMatch = chipIdRe.match(trimmed);
                if (idMatch.hasMatch()) {
                    bool ok = false;
                    const uint chipIdVal = idMatch.captured(1).toUInt(&ok, 16);
                    if (ok && chipIdVal != 0)
                        hasValidChipId = true;
                }
            }
        }

        QStringList combined;
        combined.append(infoLines);
        combined.append(probeLines);

        if (combined.isEmpty()) {
            m_stlinkTargetConnected = false;
            m_stlinkTargetStatus = QStringLiteral("未检测到 Target");
            m_stlinkTargetOutput = raw.trimmed().isEmpty()
                ? QStringLiteral("Found 0 stlink programmers")
                : raw.trimmed();
        } else {
            m_stlinkTargetOutput = combined.join(QLatin1Char('\n'));
            if (foundCount > 0 && (hasValidChipId || !chipName.isEmpty())) {
                m_stlinkTargetConnected = true;
                m_stlinkTargetStatus = chipName.isEmpty()
                    ? QStringLiteral("已连接 Target")
                    : QStringLiteral("已连接 · %1").arg(chipName);
            } else if (foundCount > 0) {
                m_stlinkTargetConnected = false;
                m_stlinkTargetStatus = QStringLiteral("已连接 ST-Link，未检测到芯片");
            } else {
                m_stlinkTargetConnected = false;
                m_stlinkTargetStatus = QStringLiteral("未检测到 ST-Link");
            }
        }
    };

    connect(proc, &QProcess::finished, this, [this, proc, parseAndApply](int, QProcess::ExitStatus) {
        if (m_stlinkProbeProcess != proc) {
            proc->deleteLater();
            return;
        }
        m_stlinkProbeProcess = nullptr;
        m_stlinkProbing = false;
        const QString raw = QString::fromUtf8(proc->readAll());
        parseAndApply(raw);
        emit stlinkTargetChanged();
        proc->deleteLater();
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc, stInfoPath](QProcess::ProcessError) {
        if (m_stlinkProbeProcess != proc) {
            proc->deleteLater();
            return;
        }
        m_stlinkProbeProcess = nullptr;
        m_stlinkProbing = false;
        m_stlinkTargetConnected = false;
        m_stlinkTargetStatus = QStringLiteral("检测失败");
        m_stlinkTargetOutput = QStringLiteral("无法执行 %1 --probe：%2").arg(stInfoPath, proc->errorString());
        emit stlinkTargetChanged();
        proc->deleteLater();
    });

    timeoutTimer->start(8000);
    proc->start(stInfoPath, {QStringLiteral("--probe")});
}
