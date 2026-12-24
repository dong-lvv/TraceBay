#include "BuildManager.h"
#include "ToolchainManager.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

BuildManager::BuildManager(QObject *parent)
    : QObject(parent)
{
}

BuildManager::~BuildManager()
{
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
}

ToolchainManager *BuildManager::toolchainManager() const { return m_toolchain; }

void BuildManager::setToolchainManager(ToolchainManager *manager)
{
    if (m_toolchain == manager)
        return;
    m_toolchain = manager;
    emit toolchainManagerChanged();
}

bool BuildManager::busy() const { return m_busy; }
QString BuildManager::currentAction() const { return m_currentAction; }
QString BuildManager::statusText() const { return m_statusText; }
QString BuildManager::buildLog() const { return m_buildLog; }
QString BuildManager::openocdLog() const { return m_openocdLog; }
QString BuildManager::problemsLog() const { return m_problemsLog; }
int BuildManager::problemCount() const { return m_problemCount; }

bool BuildManager::isCubeMxProject() const { return m_isCubeMxProject; }
QStringList BuildManager::availablePresets() const { return m_availablePresets; }
QString BuildManager::activePreset() const { return m_activePreset; }
QString BuildManager::targetCfg() const { return m_targetCfg; }
QString BuildManager::targetLabel() const { return m_targetLabel; }
QString BuildManager::mcuName() const { return m_mcuName; }
QString BuildManager::elfRelativePath() const { return m_elfRelativePath; }
QString BuildManager::memorySummary() const { return m_memorySummary; }

void BuildManager::setActivePreset(const QString &preset)
{
    if (preset.isEmpty() || m_activePreset == preset)
        return;
    m_activePreset = preset;
    if (!m_projectRoot.isEmpty()) {
        m_elfRelativePath = findElfRelativePath(m_projectRoot);
    }
    emit projectInfoChanged();
}

void BuildManager::cyclePreset()
{
    if (m_busy || m_availablePresets.size() < 2)
        return;
    const int cur = m_availablePresets.indexOf(m_activePreset);
    const int next = (cur < 0) ? 0 : ((cur + 1) % m_availablePresets.size());
    setActivePreset(m_availablePresets.at(next));
    appendBuildLog(QStringLiteral("[CMake] 已切换构建配置：%1").arg(m_activePreset));
}

QProcessEnvironment BuildManager::buildEnvironment() const
{
    if (m_toolchain)
        return m_toolchain->toolchainEnvironment();
    return QProcessEnvironment::systemEnvironment();
}

void BuildManager::parsePresetsFile(const QString &projectRoot)
{
    m_hasPresetsFile = false;
    m_presetUsesNinja = false;
    m_availablePresets.clear();
    m_presetBinaryDirTemplate.clear();
    m_presetToolchainTemplate.clear();

    QFile f(QDir(projectRoot).filePath(QStringLiteral("CMakePresets.json")));
    if (!f.exists() || !f.open(QIODevice::ReadOnly))
        return;

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject())
        return;

    const QJsonArray arr = doc.object().value(QStringLiteral("configurePresets")).toArray();
    if (arr.isEmpty())
        return;

    QHash<QString, QJsonObject> byName;
    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        const QJsonObject obj = v.toObject();
        const QString name = obj.value(QStringLiteral("name")).toString();
        if (!name.isEmpty())
            byName.insert(name, obj);
    }

    auto resolveStringField = [&](const QJsonObject &presetObj, const QString &field) -> QString {
        QJsonObject cur = presetObj;
        for (int depth = 0; depth < 6; ++depth) {
            const QString val = cur.value(field).toString();
            if (!val.isEmpty())
                return val;
            QString parentName;
            const QJsonValue inh = cur.value(QStringLiteral("inherits"));
            if (inh.isString())
                parentName = inh.toString();
            else if (inh.isArray() && !inh.toArray().isEmpty())
                parentName = inh.toArray().first().toString();
            if (parentName.isEmpty() || !byName.contains(parentName))
                break;
            cur = byName.value(parentName);
        }
        return {};
    };

    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        const QJsonObject obj = v.toObject();
        if (obj.value(QStringLiteral("hidden")).toBool(false))
            continue;
        const QString name = obj.value(QStringLiteral("name")).toString();
        if (name.isEmpty())
            continue;
        m_availablePresets.append(name);

        if (m_presetBinaryDirTemplate.isEmpty())
            m_presetBinaryDirTemplate = resolveStringField(obj, QStringLiteral("binaryDir"));
        if (m_presetToolchainTemplate.isEmpty())
            m_presetToolchainTemplate = resolveStringField(obj, QStringLiteral("toolchainFile"));
        const QString gen = resolveStringField(obj, QStringLiteral("generator"));
        if (gen.contains(QStringLiteral("Ninja"), Qt::CaseInsensitive))
            m_presetUsesNinja = true;
    }

    if (!m_availablePresets.isEmpty()) {
        m_hasPresetsFile = true;
        if (!m_availablePresets.contains(m_activePreset)) {
            m_activePreset = m_availablePresets.contains(QStringLiteral("Debug"))
                ? QStringLiteral("Debug")
                : m_availablePresets.first();
        }
    }
}

void BuildManager::parseIocMetadata(const QString &projectRoot, QString *cpnOut, QString *familyOut) const
{
    QDir root(projectRoot);
    const QStringList iocs = root.entryList({QStringLiteral("*.ioc")}, QDir::Files);
    if (iocs.isEmpty())
        return;

    QFile f(root.filePath(iocs.first()));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QStringLiteral("Mcu.CPN="))) {
            if (cpnOut)
                *cpnOut = line.mid(8).trimmed();
        } else if (line.startsWith(QStringLiteral("Mcu.Family="))) {
            if (familyOut)
                *familyOut = line.mid(11).trimmed();
        }
    }
    f.close();
}

QString BuildManager::findToolchainFile(const QString &projectRoot) const
{
    QDir dir(projectRoot);

    // 1. From CMakePresets.json if specified
    if (!m_presetToolchainTemplate.isEmpty()) {
        QString resolved = m_presetToolchainTemplate;
        resolved.replace(QStringLiteral("${sourceDir}"), projectRoot);
        if (QFileInfo::exists(resolved))
            return QFileInfo(resolved).absoluteFilePath();
    }

    // 2. STM32CubeMX default gcc toolchain file
    const QString cubemxToolchain = dir.filePath(QStringLiteral("cmake/gcc-arm-none-eabi.cmake"));
    if (QFileInfo::exists(cubemxToolchain))
        return cubemxToolchain;

    // 3. Root-level custom toolchain files
    const QString preferred = dir.filePath(QStringLiteral("toolchain-arm-none-eabi.cmake"));
    if (QFileInfo::exists(preferred))
        return preferred;

    const QStringList candidates = dir.entryList({QStringLiteral("*toolchain*.cmake")}, QDir::Files);
    if (!candidates.isEmpty())
        return dir.filePath(candidates.first());

    return {};
}

QString BuildManager::currentBuildDir(const QString &projectRoot) const
{
    if (m_hasPresetsFile) {
        if (!m_presetBinaryDirTemplate.isEmpty()) {
            QString resolved = m_presetBinaryDirTemplate;
            resolved.replace(QStringLiteral("${sourceDir}"), projectRoot);
            resolved.replace(QStringLiteral("${presetName}"), m_activePreset);
            return resolved;
        }
        return QDir(projectRoot).filePath(QStringLiteral("build/") + m_activePreset);
    }
    return QDir(projectRoot).filePath(QStringLiteral("build"));
}

QString BuildManager::findElfRelativePath(const QString &projectRoot) const
{
    QDir rootDir(projectRoot);
    const QString activeDir = currentBuildDir(projectRoot);

    // 1. Search in active build dir first (e.g., build/Debug/<project>.elf)
    if (QDir(activeDir).exists()) {
        const QStringList topElfs = QDir(activeDir).entryList({QStringLiteral("*.elf")}, QDir::Files);
        if (!topElfs.isEmpty()) {
            const QString projNamed = rootDir.dirName() + QStringLiteral(".elf");
            if (topElfs.contains(projNamed))
                return rootDir.relativeFilePath(QDir(activeDir).filePath(projNamed));
            return rootDir.relativeFilePath(QDir(activeDir).filePath(topElfs.first()));
        }

        QDirIterator it(activeDir, {QStringLiteral("*.elf")}, QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext())
            return rootDir.relativeFilePath(it.next());
    }

    // 2. Fallback: search entire build/ directory
    const QString buildRoot = rootDir.filePath(QStringLiteral("build"));
    if (QDir(buildRoot).exists()) {
        QDirIterator it(buildRoot, {QStringLiteral("*.elf")}, QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext())
            return rootDir.relativeFilePath(it.next());
    }

    if (m_hasPresetsFile)
        return QStringLiteral("build/%1/%2.elf").arg(m_activePreset, rootDir.dirName());
    return QStringLiteral("build/output.elf");
}

QString BuildManager::detectTargetCfg(const QString &projectRoot, const QString &iocFamily, QString *labelOut) const
{
    QString corpus = iocFamily.toUpper();

    // Also inspect CubeMX generated cmake & root CMakeLists.txt
    const QStringList filesToScan = {
        QDir(projectRoot).filePath(QStringLiteral("cmake/stm32cubemx/CMakeLists.txt")),
        QDir(projectRoot).filePath(QStringLiteral("CMakeLists.txt"))
    };
    for (const QString &p : filesToScan) {
        QFile f(p);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            corpus.append(QLatin1Char('\n'));
            corpus.append(QString::fromUtf8(f.readAll()).toUpper());
            f.close();
        }
    }

    struct FamilyRule {
        const char *needle;
        const char *cfg;
        const char *label;
    };
    static const FamilyRule kRules[] = {
        {"STM32F0", "target/stm32f0x.cfg", "STM32F0x"},
        {"STM32F1", "target/stm32f1x.cfg", "STM32F1x"},
        {"STM32F2", "target/stm32f2x.cfg", "STM32F2x"},
        {"STM32F3", "target/stm32f3x.cfg", "STM32F3x"},
        {"STM32F4", "target/stm32f4x.cfg", "STM32F4x"},
        {"STM32F7", "target/stm32f7x.cfg", "STM32F7x"},
        {"STM32G0", "target/stm32g0x.cfg", "STM32G0x"},
        {"STM32G4", "target/stm32g4x.cfg", "STM32G4x"},
        {"STM32H7", "target/stm32h7x.cfg", "STM32H7x"},
        {"STM32L0", "target/stm32l0.cfg",  "STM32L0x"},
        {"STM32L1", "target/stm32l1.cfg",  "STM32L1x"},
        {"STM32L4", "target/stm32l4x.cfg", "STM32L4x"},
        {"STM32U5", "target/stm32u5x.cfg", "STM32U5x"},
        {"STM32WB", "target/stm32wbx.cfg", "STM32WBx"},
        {"STM32WL", "target/stm32wlx.cfg", "STM32WLx"}
    };

    for (const FamilyRule &rule : kRules) {
        if (corpus.contains(QLatin1String(rule.needle))) {
            if (labelOut)
                *labelOut = QString::fromLatin1(rule.label);
            return QString::fromLatin1(rule.cfg);
        }
    }

    if (labelOut)
        *labelOut = QStringLiteral("STM32F1x");
    return QStringLiteral("target/stm32f1x.cfg");
}

void BuildManager::updateProject(const QString &projectRoot)
{
    m_projectRoot = projectRoot;
    m_memorySummary.clear();

    if (projectRoot.isEmpty()) {
        m_isCubeMxProject = false;
        m_hasPresetsFile = false;
        m_presetUsesNinja = false;
        m_availablePresets.clear();
        m_activePreset = QStringLiteral("Debug");
        m_targetCfg = QStringLiteral("target/stm32f1x.cfg");
        m_targetLabel = QStringLiteral("STM32F1x");
        m_mcuName = QStringLiteral("STM32");
        m_elfRelativePath = QStringLiteral("build/Debug/output.elf");
        emit projectInfoChanged();
        return;
    }

    parsePresetsFile(projectRoot);

    QString iocCpn;
    QString iocFamily;
    parseIocMetadata(projectRoot, &iocCpn, &iocFamily);

    m_isCubeMxProject = m_hasPresetsFile
                        || !iocCpn.isEmpty()
                        || QFileInfo::exists(QDir(projectRoot).filePath(QStringLiteral("cmake/stm32cubemx/CMakeLists.txt")));

    QString familyLabel;
    m_targetCfg = detectTargetCfg(projectRoot, iocFamily, &familyLabel);
    m_targetLabel = familyLabel;
    if (!iocCpn.isEmpty()) {
        m_mcuName = iocCpn;
    } else {
        QString cmakeMcu;
        QFile cmf(QDir(projectRoot).filePath(QStringLiteral("CMakeLists.txt")));
        if (cmf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString txt = QString::fromUtf8(cmf.readAll());
            cmf.close();
            static const QRegularExpression mcuTagRe(
                QStringLiteral("#\\s*TraceBay-MCU\\s*:\\s*([A-Za-z0-9_-]+)"),
                QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch mm = mcuTagRe.match(txt);
            if (mm.hasMatch())
                cmakeMcu = mm.captured(1).trimmed();
        }
        m_mcuName = cmakeMcu.isEmpty() ? familyLabel : cmakeMcu;
    }
    m_elfRelativePath = findElfRelativePath(projectRoot);

    emit projectInfoChanged();
}

bool BuildManager::elfExists(const QString &projectRoot) const
{
    if (projectRoot.isEmpty())
        return false;
    const QString rel = findElfRelativePath(projectRoot);
    return QFileInfo::exists(QDir(projectRoot).filePath(rel));
}

void BuildManager::appendBuildLog(const QString &line)
{
    if (!m_buildLog.isEmpty() && !m_buildLog.endsWith(QLatin1Char('\n')))
        m_buildLog.append(QLatin1Char('\n'));
    m_buildLog.append(line);
    emit logsChanged();
}

void BuildManager::clearBuildLog()
{
    m_buildLog.clear();
    m_problemsLog.clear();
    m_problemCount = 0;
    emit logsChanged();
}

void BuildManager::clearOpenocdLog()
{
    m_openocdLog.clear();
    emit logsChanged();
}

void BuildManager::parseProblemsAndMemoryFromBuildLog()
{
    static const QRegularExpression diagRe(
        QStringLiteral("(:\\d+:\\d+:\\s*(?:fatal\\s+)?(?:error|warning):|undefined reference to|CMake Error)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression flashRe(
        QStringLiteral("^\\s*FLASH:\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+([0-9.]+%)"));
    static const QRegularExpression ramRe(
        QStringLiteral("^\\s*RAM:\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+([0-9.]+%)"));

    QStringList issues;
    QString flashPct;
    QString ramPct;

    const QStringList lines = m_buildLog.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (diagRe.match(trimmed).hasMatch())
            issues.append(trimmed);

        const QRegularExpressionMatch fm = flashRe.match(line);
        if (fm.hasMatch())
            flashPct = fm.captured(1);
        const QRegularExpressionMatch rm = ramRe.match(line);
        if (rm.hasMatch())
            ramPct = rm.captured(1);
    }

    m_problemCount = issues.size();
    m_problemsLog = issues.join(QLatin1Char('\n'));

    if (!flashPct.isEmpty() || !ramPct.isEmpty()) {
        QStringList parts;
        if (!flashPct.isEmpty())
            parts.append(QStringLiteral("Flash ") + flashPct);
        if (!ramPct.isEmpty())
            parts.append(QStringLiteral("RAM ") + ramPct);
        m_memorySummary = parts.join(QStringLiteral(" · "));
    }
}

void BuildManager::finishTask(const QString &status)
{
    m_busy = false;
    m_currentAction.clear();
    m_statusText = status;
    emit busyChanged();
    emit statusTextChanged();
}

void BuildManager::buildProject(const QString &projectRoot)
{
    if (m_busy)
        return;

    if (projectRoot.isEmpty()) {
        appendBuildLog(QStringLiteral("[Build] 未打开项目目录，请先通过“项目 → 打开项目”选择 STM32CubeMX 工程。"));
        return;
    }

    if (!QFileInfo::exists(QDir(projectRoot).filePath(QStringLiteral("CMakeLists.txt")))) {
        appendBuildLog(QStringLiteral("[Build] 错误：当前项目根目录未找到 CMakeLists.txt。请确认在 STM32CubeMX 中选择了 Toolchain/IDE = CMake。"));
        return;
    }

    const QString cmakePath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("cmake"))
        : QStandardPaths::findExecutable(QStringLiteral("cmake"));

    if (cmakePath.isEmpty()) {
        appendBuildLog(QStringLiteral("[Build] 错误：未检测到 cmake，请先点击底部状态栏 cmake 安装或设置路径。"));
        return;
    }

    const QString savedPreset = m_activePreset;
    updateProject(projectRoot);
    if (m_availablePresets.contains(savedPreset))
        m_activePreset = savedPreset;

    m_busy = true;
    m_currentAction = QStringLiteral("build");
    m_statusText = QStringLiteral("正在配置 CMake (%1)...").arg(m_activePreset);
    m_buildLog.clear();
    m_problemsLog.clear();
    m_problemCount = 0;
    m_memorySummary.clear();
    emit busyChanged();
    emit statusTextChanged();
    emit projectInfoChanged();
    emit logsChanged();

    const QString ninjaPath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("ninja"))
        : QStandardPaths::findExecutable(QStringLiteral("ninja"));

    QStringList configArgs;
    m_runningWithPreset = false;

    if (m_hasPresetsFile && (!m_presetUsesNinja || !ninjaPath.isEmpty())) {
        // Native STM32CubeMX CMakePresets.json workflow (Debug / Release + Ninja)
        m_runningWithPreset = true;
        configArgs = { QStringLiteral("--preset"), m_activePreset };
    } else {
        // Fallback: Unix Makefiles (either non-preset project or Ninja not installed)
        const QString buildDir = currentBuildDir(projectRoot);
        const QString toolchainFile = findToolchainFile(projectRoot);
        configArgs = {
            QStringLiteral("-S"), projectRoot,
            QStringLiteral("-B"), buildDir,
            QStringLiteral("-DCMAKE_EXPORT_COMPILE_COMMANDS=ON")
        };
        if (m_hasPresetsFile && m_presetUsesNinja && ninjaPath.isEmpty()) {
            appendBuildLog(QStringLiteral("[Build] 提示：未检测到 ninja，自动使用 Unix Makefiles 配置（建议点击底部状态栏 ninja 安装）。"));
            configArgs.append({QStringLiteral("-G"), QStringLiteral("Unix Makefiles")});
            configArgs.append(QStringLiteral("-DCMAKE_BUILD_TYPE=%1").arg(m_activePreset));
        }
        if (!toolchainFile.isEmpty()) {
            configArgs.append(QStringLiteral("-DCMAKE_TOOLCHAIN_FILE=%1").arg(toolchainFile));
        }
    }

    appendBuildLog(QStringLiteral("$ %1 %2\n").arg(cmakePath, configArgs.join(QLatin1Char(' '))));

    auto *proc = new QProcess(this);
    proc->setWorkingDirectory(projectRoot);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->setProcessEnvironment(buildEnvironment());
    m_process = proc;

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QString chunk = QString::fromUtf8(proc->readAll());
        if (!chunk.isEmpty()) {
            m_buildLog.append(chunk);
            emit logsChanged();
        }
    });

    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_process != proc) {
            proc->deleteLater();
            return;
        }
        const QString tail = QString::fromUtf8(proc->readAll());
        if (!tail.isEmpty())
            m_buildLog.append(tail);

        m_process = nullptr;
        proc->deleteLater();

        if (exitStatus == QProcess::NormalExit && exitCode == 0) {
            startCmakeBuildStep();
        } else {
            m_flashAfterBuild = false;
            parseProblemsAndMemoryFromBuildLog();
            appendBuildLog(QStringLiteral("\n[Build] CMake 配置失败（退出码 %1）。").arg(exitCode));
            finishTask(QStringLiteral("配置失败"));
            emit projectFilesChanged();
            emit buildFinished(false);
        }
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        if (m_process != proc) {
            proc->deleteLater();
            return;
        }
        m_process = nullptr;
        m_flashAfterBuild = false;
        appendBuildLog(QStringLiteral("\n[Build] 启动 CMake 失败：%1").arg(proc->errorString()));
        proc->deleteLater();
        finishTask(QStringLiteral("配置失败"));
        emit buildFinished(false);
    });

    proc->start(cmakePath, configArgs);
}

void BuildManager::startCmakeBuildStep()
{
    const QString cmakePath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("cmake"))
        : QStandardPaths::findExecutable(QStringLiteral("cmake"));

    QSettings settings;
    const int configuredJobs = settings.value(QStringLiteral("build/jobs"), 0).toInt();
    const int jobs = (configuredJobs > 0) ? configuredJobs : qMax(2, QThread::idealThreadCount());
    QStringList buildArgs;
    if (m_runningWithPreset) {
        buildArgs = {
            QStringLiteral("--build"),
            QStringLiteral("--preset"), m_activePreset,
            QStringLiteral("--parallel"), QString::number(jobs)
        };
    } else {
        buildArgs = {
            QStringLiteral("--build"), currentBuildDir(m_projectRoot),
            QStringLiteral("--parallel"), QString::number(jobs)
        };
    }

    m_statusText = QStringLiteral("正在编译 (%1)...").arg(m_activePreset);
    emit statusTextChanged();
    appendBuildLog(QStringLiteral("\n$ %1 %2\n").arg(cmakePath, buildArgs.join(QLatin1Char(' '))));

    auto *proc = new QProcess(this);
    proc->setWorkingDirectory(m_projectRoot);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->setProcessEnvironment(buildEnvironment());
    m_process = proc;

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QString chunk = QString::fromUtf8(proc->readAll());
        if (!chunk.isEmpty()) {
            m_buildLog.append(chunk);
            emit logsChanged();
        }
    });

    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_process != proc) {
            proc->deleteLater();
            return;
        }
        const QString tail = QString::fromUtf8(proc->readAll());
        if (!tail.isEmpty())
            m_buildLog.append(tail);

        m_process = nullptr;
        proc->deleteLater();

        parseProblemsAndMemoryFromBuildLog();
        m_elfRelativePath = findElfRelativePath(m_projectRoot);
        emit projectInfoChanged();
        emit projectFilesChanged();

        const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
        if (ok) {
            appendBuildLog(QStringLiteral("\n[Build] 编译成功！输出固件：%1").arg(m_elfRelativePath));
            if (m_flashAfterBuild) {
                m_flashAfterBuild = false;
                emit buildFinished(true);
                startOpenocdFlashStep();
                return;
            }
            finishTask(QStringLiteral("编译成功"));
            emit buildFinished(true);
        } else {
            m_flashAfterBuild = false;
            appendBuildLog(QStringLiteral("\n[Build] 编译失败（退出码 %1）。").arg(exitCode));
            finishTask(QStringLiteral("编译失败"));
            emit buildFinished(false);
        }
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        if (m_process != proc) {
            proc->deleteLater();
            return;
        }
        m_process = nullptr;
        m_flashAfterBuild = false;
        appendBuildLog(QStringLiteral("\n[Build] 编译进程启动失败：%1").arg(proc->errorString()));
        proc->deleteLater();
        finishTask(QStringLiteral("编译失败"));
        emit buildFinished(false);
    });

    proc->start(cmakePath, buildArgs);
}

void BuildManager::cleanProject(const QString &projectRoot)
{
    if (m_busy)
        return;

    if (projectRoot.isEmpty()) {
        appendBuildLog(QStringLiteral("[Clean] 未打开项目目录。"));
        return;
    }

    const QString buildDir = QDir(projectRoot).filePath(QStringLiteral("build"));
    if (!QDir(buildDir).exists()) {
        appendBuildLog(QStringLiteral("[Clean] 构建目录 build 不存在，无需清理。"));
        m_statusText = QStringLiteral("已清理");
        emit statusTextChanged();
        return;
    }

    if (QDir(buildDir).removeRecursively()) {
        m_problemsLog.clear();
        m_problemCount = 0;
        m_memorySummary.clear();
        appendBuildLog(QStringLiteral("[Clean] 已清理构建目录：%1").arg(buildDir));
        m_statusText = QStringLiteral("已清理构建");
        emit statusTextChanged();
        emit projectInfoChanged();
        emit projectFilesChanged();
    } else {
        appendBuildLog(QStringLiteral("[Clean] 清理失败，请检查文件占用或目录权限：%1").arg(buildDir));
        m_statusText = QStringLiteral("清理失败");
        emit statusTextChanged();
    }
}

void BuildManager::flashProject(const QString &projectRoot)
{
    if (m_busy)
        return;

    if (projectRoot.isEmpty()) {
        m_openocdLog = QStringLiteral("[OpenOCD] 未打开项目目录，请先打开 STM32CubeMX 工程。");
        emit logsChanged();
        return;
    }

    const QString savedPreset = m_activePreset;
    updateProject(projectRoot);
    if (m_availablePresets.contains(savedPreset)) {
        m_activePreset = savedPreset;
        m_elfRelativePath = findElfRelativePath(projectRoot);
        emit projectInfoChanged();
    }

    const QString elfFullPath = QDir(projectRoot).filePath(m_elfRelativePath);
    if (!QFileInfo::exists(elfFullPath)) {
        m_openocdLog = QStringLiteral("[OpenOCD] 未找到固件文件 %1，正在先自动编译工程...\n").arg(m_elfRelativePath);
        emit logsChanged();
        m_flashAfterBuild = true;
        buildProject(projectRoot);
        return;
    }

    m_busy = true;
    emit busyChanged();
    startOpenocdFlashStep();
}

void BuildManager::startOpenocdFlashStep()
{
    const QString openocdPath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("openocd"))
        : QStandardPaths::findExecutable(QStringLiteral("openocd"));

    if (openocdPath.isEmpty()) {
        m_openocdLog = QStringLiteral("[OpenOCD] 错误：未检测到 openocd，请先点击状态栏 openocd 安装或配置路径。");
        emit logsChanged();
        finishTask(QStringLiteral("未找到 OpenOCD"));
        emit flashFinished(false);
        return;
    }

    m_elfRelativePath = findElfRelativePath(m_projectRoot);
    const QString elfFullPath = QDir(m_projectRoot).filePath(m_elfRelativePath);
    if (!QFileInfo::exists(elfFullPath)) {
        m_openocdLog = QStringLiteral("[OpenOCD] 错误：未找到固件文件 %1，请先编译项目。").arg(m_elfRelativePath);
        emit logsChanged();
        finishTask(QStringLiteral("缺少固件文件"));
        emit flashFinished(false);
        return;
    }

    m_currentAction = QStringLiteral("flash");
    m_statusText = QStringLiteral("正在烧录固件...");
    emit busyChanged();
    emit statusTextChanged();

    QSettings settings;
    QString ifaceCfg = settings.value(QStringLiteral("debug/openocdInterface"), QStringLiteral("interface/stlink.cfg")).toString().trimmed();
    if (ifaceCfg.isEmpty())
        ifaceCfg = QStringLiteral("interface/stlink.cfg");

    const QString programCmd = QStringLiteral("program %1 verify reset exit").arg(m_elfRelativePath);
    const QStringList args = {
        QStringLiteral("-f"), ifaceCfg,
        QStringLiteral("-f"), m_targetCfg,
        QStringLiteral("-c"), programCmd
    };

    m_openocdLog = QStringLiteral("$ %1 -f %2 -f %3 -c \"%4\"\n")
                       .arg(openocdPath, ifaceCfg, m_targetCfg, programCmd);
    emit logsChanged();

    auto *proc = new QProcess(this);
    proc->setWorkingDirectory(m_projectRoot);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->setProcessEnvironment(buildEnvironment());
    m_process = proc;

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QString chunk = QString::fromUtf8(proc->readAll());
        if (!chunk.isEmpty()) {
            m_openocdLog.append(chunk);
            emit logsChanged();
        }
    });

    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_process != proc) {
            proc->deleteLater();
            return;
        }
        const QString tail = QString::fromUtf8(proc->readAll());
        if (!tail.isEmpty())
            m_openocdLog.append(tail);

        m_process = nullptr;
        proc->deleteLater();

        const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
        if (ok) {
            m_openocdLog.append(QStringLiteral("\n[OpenOCD] 下载并校验成功（%1），目标芯片已复位运行。\n").arg(m_elfRelativePath));
            finishTask(QStringLiteral("烧录成功"));
        } else {
            m_openocdLog.append(QStringLiteral("\n[OpenOCD] 下载失败（退出码 %1），请检查 ST-Link 连接与供电。\n").arg(exitCode));
            finishTask(QStringLiteral("烧录失败"));
        }
        emit logsChanged();
        emit flashFinished(ok);
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError) {
        if (m_process != proc) {
            proc->deleteLater();
            return;
        }
        m_process = nullptr;
        m_openocdLog.append(QStringLiteral("\n[OpenOCD] 启动失败：%1\n").arg(proc->errorString()));
        proc->deleteLater();
        emit logsChanged();
        finishTask(QStringLiteral("烧录失败"));
        emit flashFinished(false);
    });

    proc->start(openocdPath, args);
}

void BuildManager::stopProcess()
{
    if (!m_process)
        return;

    m_flashAfterBuild = false;
    QProcess *proc = m_process;
    m_process = nullptr;
    proc->disconnect(this);
    proc->kill();
    proc->deleteLater();

    if (m_currentAction == QStringLiteral("flash")) {
        m_openocdLog.append(QStringLiteral("\n[OpenOCD] 已手动停止下载任务。\n"));
        emit logsChanged();
    } else {
        appendBuildLog(QStringLiteral("\n[Build] 已手动停止当前构建任务。"));
    }
    finishTask(QStringLiteral("已停止"));
}
