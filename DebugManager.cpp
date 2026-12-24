#include "DebugManager.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <csignal>

namespace {
int coreRegisterOrder(const QString &name)
{
    static const QStringList kOrder = {
        QStringLiteral("r0"),  QStringLiteral("r1"),  QStringLiteral("r2"),  QStringLiteral("r3"),
        QStringLiteral("r4"),  QStringLiteral("r5"),  QStringLiteral("r6"),  QStringLiteral("r7"),
        QStringLiteral("r8"),  QStringLiteral("r9"),  QStringLiteral("r10"), QStringLiteral("r11"),
        QStringLiteral("r12"), QStringLiteral("sp"),  QStringLiteral("lr"),  QStringLiteral("pc"),
        QStringLiteral("xpsr"), QStringLiteral("cpsr"),
        QStringLiteral("msp"), QStringLiteral("psp"),
        QStringLiteral("primask"), QStringLiteral("basepri"),
        QStringLiteral("faultmask"), QStringLiteral("control")
    };
    const int idx = kOrder.indexOf(name.toLower());
    return idx >= 0 ? idx : 1000;
}

bool isRelevantRegister(const QString &name)
{
    if (name.isEmpty())
        return false;
    if (coreRegisterOrder(name) < 1000)
        return true;
    const QString lower = name.toLower();
    if (lower == QStringLiteral("fpscr"))
        return true;
    return false;
}

QString formatHexValue(const QString &rawHex, QString *decOut = nullptr)
{
    QString cleaned = rawHex.trimmed();
    if (cleaned.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
        cleaned = cleaned.mid(2);

    bool ok = false;
    const quint64 val = cleaned.toULongLong(&ok, 16);
    if (!ok) {
        if (decOut)
            *decOut = rawHex;
        return rawHex;
    }

    if (decOut)
        *decOut = QString::number(val);
    return QStringLiteral("0x%1").arg(val, 8, 16, QLatin1Char('0')).toUpper();
}
} // namespace

DebugManager::DebugManager(QObject *parent)
    : QObject(parent)
{
    m_openocdReadyTimer = new QTimer(this);
    m_openocdReadyTimer->setSingleShot(true);
    connect(m_openocdReadyTimer, &QTimer::timeout, this, [this]() {
        if (m_active && m_starting && !m_gdbLaunched) {
            appendLog(QStringLiteral("[Debug] OpenOCD 启动等待超时，尝试直接连接 GDB 端口 3333..."));
            launchGdb();
        }
    });
}

DebugManager::~DebugManager()
{
    cleanupProcesses();
}

ToolchainManager *DebugManager::toolchainManager() const { return m_toolchain; }

void DebugManager::setToolchainManager(ToolchainManager *manager)
{
    if (m_toolchain == manager)
        return;
    m_toolchain = manager;
    emit toolchainManagerChanged();
}

bool DebugManager::active() const { return m_active; }
bool DebugManager::running() const { return m_running; }
bool DebugManager::paused() const { return m_paused; }
bool DebugManager::starting() const { return m_starting; }
QString DebugManager::statusText() const { return m_statusText; }
QString DebugManager::currentFile() const { return m_currentFile; }
int DebugManager::currentLine() const { return m_currentLine; }
QString DebugManager::currentFunction() const { return m_currentFunction; }
QVariantList DebugManager::registers() const { return m_registers; }
QVariantList DebugManager::variables() const { return m_variables; }
QVariantList DebugManager::callStack() const { return m_callStack; }
QString DebugManager::debugLog() const { return m_debugLog; }
QString DebugManager::watchResult() const { return m_watchResult; }

QVariantList DebugManager::breakpoints() const
{
    QVariantList list;
    for (const BreakpointItem &bp : m_breakpoints) {
        QVariantMap m;
        m[QStringLiteral("filePath")] = bp.filePath;
        m[QStringLiteral("fileName")] = bp.fileName;
        m[QStringLiteral("line")] = bp.line;
        m[QStringLiteral("gdbNumber")] = bp.gdbNumber;
        list.append(m);
    }
    return list;
}

QVariantList DebugManager::breakpointsForFile(const QString &filePath) const
{
    QVariantList lines;
    const QString canonical = QFileInfo(filePath).canonicalFilePath();
    const QString target = canonical.isEmpty() ? filePath : canonical;
    for (const BreakpointItem &bp : m_breakpoints) {
        if (bp.filePath == target)
            lines.append(bp.line);
    }
    return lines;
}

void DebugManager::appendLog(const QString &text)
{
    if (text.isEmpty())
        return;
    if (!m_debugLog.isEmpty() && !m_debugLog.endsWith(QLatin1Char('\n')))
        m_debugLog.append(QLatin1Char('\n'));
    m_debugLog.append(text);
    // Cap debug log size to keep UI snappy
    if (m_debugLog.length() > 60000)
        m_debugLog = m_debugLog.right(45000);
    emit debugLogChanged();
}

void DebugManager::clearDebugLog()
{
    m_debugLog.clear();
    emit debugLogChanged();
}

void DebugManager::cleanupProcesses()
{
    if (m_openocdReadyTimer)
        m_openocdReadyTimer->stop();

    m_pendingCallbacks.clear();
    m_gdbBuffer.clear();

    if (m_gdbProcess) {
        QProcess *p = m_gdbProcess;
        m_gdbProcess = nullptr;
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) {
            p->write("-gdb-exit\n");
            if (!p->waitForFinished(400)) {
                p->kill();
                p->waitForFinished(400);
            }
        }
        p->deleteLater();
    }

    if (m_openocdProcess) {
        QProcess *p = m_openocdProcess;
        m_openocdProcess = nullptr;
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) {
            p->terminate();
            if (!p->waitForFinished(500)) {
                p->kill();
                p->waitForFinished(400);
            }
        }
        p->deleteLater();
    }
}

void DebugManager::startDebug(const QString &projectRoot, const QString &elfRelPath, const QString &targetCfg)
{
    if (m_active)
        stopDebug();

    if (projectRoot.isEmpty()) {
        appendLog(QStringLiteral("[Debug] 错误：未打开项目目录。"));
        return;
    }

    const QString elfFull = QDir(projectRoot).filePath(elfRelPath);
    if (!QFileInfo::exists(elfFull)) {
        appendLog(QStringLiteral("[Debug] 错误：未找到调试固件 %1，请先编译项目。").arg(elfRelPath));
        return;
    }

    const QString openocdPath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("openocd"))
        : QStandardPaths::findExecutable(QStringLiteral("openocd"));
    if (openocdPath.isEmpty()) {
        appendLog(QStringLiteral("[Debug] 错误：未检测到 openocd，请先在底部状态栏配置或安装 openocd。"));
        return;
    }

    const QString gdbPath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("gdb"))
        : QStandardPaths::findExecutable(QStringLiteral("arm-none-eabi-gdb"));
    if (gdbPath.isEmpty()) {
        appendLog(QStringLiteral("[Debug] 错误：未检测到 arm-none-eabi-gdb，请确认已完整安装 ARM GCC 工具链。"));
        return;
    }

    m_projectRoot = projectRoot;
    m_elfFullPath = QFileInfo(elfFull).absoluteFilePath();
    m_targetCfg = targetCfg.isEmpty() ? QStringLiteral("target/stm32f1x.cfg") : targetCfg;

    m_active = true;
    m_starting = true;
    m_running = false;
    m_paused = false;
    m_gdbLaunched = false;
    m_statusText = QStringLiteral("正在启动 OpenOCD...");
    m_currentFile.clear();
    m_currentLine = -1;
    m_currentFunction.clear();
    m_registerNames.clear();
    m_changedRegisterNums.clear();
    m_registers.clear();
    m_variables.clear();
    m_callStack.clear();
    m_watchResult.clear();
    for (BreakpointItem &bp : m_breakpoints)
        bp.gdbNumber = -1;

    emit stateChanged();
    emit frameChanged();
    emit registersChanged();
    emit variablesChanged();
    emit callStackChanged();
    emit breakpointsChanged();
    emit watchResultChanged();

    QSettings settings;
    QString ifaceCfg = settings.value(QStringLiteral("debug/openocdInterface"), QStringLiteral("interface/stlink.cfg")).toString().trimmed();
    if (ifaceCfg.isEmpty())
        ifaceCfg = QStringLiteral("interface/stlink.cfg");
    const int gdbPort = qBound(1024, settings.value(QStringLiteral("debug/gdbPort"), 3333).toInt(), 65535);
    const QString listenMarker = QStringLiteral("Listening on port %1").arg(gdbPort);

    m_debugLog.clear();
    appendLog(QStringLiteral("[Debug] 固件：%1").arg(elfRelPath));
    appendLog(QStringLiteral("[Debug] 启动 OpenOCD 服务：%1 -f %2 -f %3 (GDB 端口 %4)").arg(openocdPath, ifaceCfg, m_targetCfg).arg(gdbPort));

    auto *ocd = new QProcess(this);
    ocd->setWorkingDirectory(m_projectRoot);
    ocd->setProcessChannelMode(QProcess::MergedChannels);
    if (m_toolchain)
        ocd->setProcessEnvironment(m_toolchain->toolchainEnvironment());
    m_openocdProcess = ocd;

    connect(ocd, &QProcess::readyReadStandardOutput, this, [this, ocd, listenMarker]() {
        const QString chunk = QString::fromUtf8(ocd->readAll());
        if (chunk.isEmpty())
            return;
        appendLog(chunk.trimmed());
        if (m_active && !m_gdbLaunched && chunk.contains(listenMarker)) {
            m_openocdReadyTimer->stop();
            launchGdb();
        }
    });

    connect(ocd, &QProcess::finished, this, [this, ocd](int exitCode, QProcess::ExitStatus) {
        if (m_openocdProcess != ocd)
            return;
        const QString tail = QString::fromUtf8(ocd->readAll()).trimmed();
        if (!tail.isEmpty())
            appendLog(tail);
        if (m_active) {
            appendLog(QStringLiteral("[Debug] OpenOCD 已退出（退出码 %1），调试会话结束。请检查 ST-Link 连接与目标板供电。").arg(exitCode));
            stopDebug();
        }
    });

    connect(ocd, &QProcess::errorOccurred, this, [this, ocd](QProcess::ProcessError) {
        if (m_openocdProcess != ocd)
            return;
        appendLog(QStringLiteral("[Debug] OpenOCD 启动失败：%1").arg(ocd->errorString()));
        stopDebug();
    });

    const QStringList ocdArgs = {
        QStringLiteral("-f"), ifaceCfg,
        QStringLiteral("-f"), m_targetCfg,
        QStringLiteral("-c"), QStringLiteral("gdb_port %1").arg(gdbPort),
        QStringLiteral("-c"), QStringLiteral("tcl_port 6666"),
        QStringLiteral("-c"), QStringLiteral("telnet_port 4444")
    };
    m_openocdReadyTimer->start(2500);
    ocd->start(openocdPath, ocdArgs);
}

void DebugManager::launchGdb()
{
    if (!m_active || m_gdbLaunched)
        return;
    m_gdbLaunched = true;

    const QString gdbPath = m_toolchain
        ? m_toolchain->executablePathFor(QStringLiteral("gdb"))
        : QStandardPaths::findExecutable(QStringLiteral("arm-none-eabi-gdb"));

    m_statusText = QStringLiteral("正在连接 GDB 并下载固件...");
    emit stateChanged();
    appendLog(QStringLiteral("[Debug] 启动 GDB：%1 --interpreter=mi2 %2").arg(gdbPath, m_elfFullPath));

    auto *gdb = new QProcess(this);
    gdb->setWorkingDirectory(m_projectRoot);
    gdb->setProcessChannelMode(QProcess::SeparateChannels);
    if (m_toolchain)
        gdb->setProcessEnvironment(m_toolchain->toolchainEnvironment());
    m_gdbProcess = gdb;

    connect(gdb, &QProcess::readyReadStandardOutput, this, [this, gdb]() {
        m_gdbBuffer.append(gdb->readAllStandardOutput());
        int nl = m_gdbBuffer.indexOf('\n');
        while (nl >= 0) {
            QByteArray rawLine = m_gdbBuffer.left(nl);
            m_gdbBuffer.remove(0, nl + 1);
            if (rawLine.endsWith('\r'))
                rawLine.chop(1);
            handleGdbOutputLine(QString::fromUtf8(rawLine));
            nl = m_gdbBuffer.indexOf('\n');
        }
    });

    connect(gdb, &QProcess::readyReadStandardError, this, [this, gdb]() {
        const QString err = QString::fromUtf8(gdb->readAllStandardError()).trimmed();
        if (!err.isEmpty())
            appendLog(QStringLiteral("[GDB stderr] ") + err);
    });

    connect(gdb, &QProcess::finished, this, [this, gdb](int exitCode, QProcess::ExitStatus) {
        if (m_gdbProcess != gdb)
            return;
        if (m_active) {
            appendLog(QStringLiteral("[Debug] GDB 已退出（退出码 %1）。").arg(exitCode));
            stopDebug();
        }
    });

    connect(gdb, &QProcess::errorOccurred, this, [this, gdb](QProcess::ProcessError) {
        if (m_gdbProcess != gdb)
            return;
        appendLog(QStringLiteral("[Debug] GDB 启动失败：%1").arg(gdb->errorString()));
        stopDebug();
    });

    gdb->start(gdbPath, {QStringLiteral("--interpreter=mi2"), QStringLiteral("--quiet"), m_elfFullPath});
    if (!gdb->waitForStarted(3000)) {
        appendLog(QStringLiteral("[Debug] 启动 arm-none-eabi-gdb 超时。"));
        stopDebug();
        return;
    }

    QSettings settings;
    const int gdbPort = qBound(1024, settings.value(QStringLiteral("debug/gdbPort"), 3333).toInt(), 65535);
    const bool stopAtMain = settings.value(QStringLiteral("debug/stopAtMain"), true).toBool();

    // GDB initialization sequence
    sendMi(QStringLiteral("-gdb-set pagination off"));
    sendMi(QStringLiteral("-gdb-set confirm off"));
    sendMi(QStringLiteral("-target-select extended-remote localhost:%1").arg(gdbPort),
           [this, gdbPort, stopAtMain](const QString &cls, const QString &payload) {
               if (cls != QStringLiteral("connected") && cls != QStringLiteral("done")) {
                   appendLog(QStringLiteral("[Debug] 连接 OpenOCD 失败：%1").arg(extractMiField(payload, QStringLiteral("msg"))));
                   stopDebug();
                   return;
               }
               appendLog(QStringLiteral("[Debug] 已连接 OpenOCD (localhost:%1)，正在下载固件...").arg(gdbPort));
               sendMi(QStringLiteral("-interpreter-exec console \"monitor reset halt\""));
               sendMi(QStringLiteral("-target-download"), [this, stopAtMain](const QString &dlCls, const QString &dlPayload) {
                   if (dlCls != QStringLiteral("done")) {
                       appendLog(QStringLiteral("[Debug] 固件下载失败：%1").arg(extractMiField(dlPayload, QStringLiteral("msg"))));
                       stopDebug();
                       return;
                   }
                   appendLog(QStringLiteral("[Debug] 固件下载完成。"));
                   sendMi(QStringLiteral("-interpreter-exec console \"monitor reset halt\""));

                   // Query register names once
                   sendMi(QStringLiteral("-data-list-register-names"), [this](const QString &rCls, const QString &rPayload) {
                       if (rCls == QStringLiteral("done")) {
                           m_registerNames = parseMiStringList(rPayload, QStringLiteral("register-names"));
                       }
                   });

                   // Insert all pre-configured user breakpoints
                   for (int i = 0; i < m_breakpoints.size(); ++i)
                       insertBreakpointInGdb(i);

                   if (stopAtMain)
                       sendMi(QStringLiteral("-break-insert -t main"));
                   m_starting = false;
                   m_running = true;
                   m_paused = false;
                   m_statusText = QStringLiteral("运行中...");
                   emit stateChanged();
                   sendMi(QStringLiteral("-exec-continue"));
               });
           });
}

void DebugManager::stopDebug()
{
    const bool wasActive = m_active;
    cleanupProcesses();

    m_active = false;
    m_starting = false;
    m_running = false;
    m_paused = false;
    m_gdbLaunched = false;
    m_statusText = QStringLiteral("未调试");
    m_currentFile.clear();
    m_currentLine = -1;
    m_currentFunction.clear();
    m_registers.clear();
    m_variables.clear();
    m_callStack.clear();
    m_changedRegisterNums.clear();
    for (BreakpointItem &bp : m_breakpoints)
        bp.gdbNumber = -1;

    emit stateChanged();
    emit frameChanged();
    emit registersChanged();
    emit variablesChanged();
    emit callStackChanged();
    emit breakpointsChanged();

    if (wasActive)
        appendLog(QStringLiteral("[Debug] 调试会话已停止。"));
}

int DebugManager::sendMi(const QString &command, MiCallback callback)
{
    if (!m_gdbProcess || m_gdbProcess->state() != QProcess::Running)
        return -1;

    const int token = m_nextToken++;
    if (callback)
        m_pendingCallbacks.insert(token, std::move(callback));

    const QByteArray line = QStringLiteral("%1%2\n").arg(token).arg(command).toUtf8();
    m_gdbProcess->write(line);
    return token;
}

void DebugManager::continueExecution()
{
    if (!m_active || !m_paused)
        return;
    m_running = true;
    m_paused = false;
    m_statusText = QStringLiteral("运行中...");
    emit stateChanged();
    sendMi(QStringLiteral("-exec-continue"));
}

void DebugManager::pauseExecution()
{
    if (!m_active || !m_running || !m_gdbProcess)
        return;
    const qint64 pid = m_gdbProcess->processId();
    if (pid > 0) {
        m_statusText = QStringLiteral("正在暂停...");
        emit stateChanged();
        ::kill(static_cast<pid_t>(pid), SIGINT);
    }
}

void DebugManager::stepOver()
{
    if (!m_active || !m_paused)
        return;
    m_running = true;
    m_paused = false;
    m_statusText = QStringLiteral("单步跳过...");
    emit stateChanged();
    sendMi(QStringLiteral("-exec-next"));
}

void DebugManager::stepInto()
{
    if (!m_active || !m_paused)
        return;
    m_running = true;
    m_paused = false;
    m_statusText = QStringLiteral("单步进入...");
    emit stateChanged();
    sendMi(QStringLiteral("-exec-step"));
}

void DebugManager::stepOut()
{
    if (!m_active || !m_paused)
        return;
    m_running = true;
    m_paused = false;
    m_statusText = QStringLiteral("单步跳出...");
    emit stateChanged();
    sendMi(QStringLiteral("-exec-finish"));
}

void DebugManager::resetTarget()
{
    if (!m_active)
        return;
    if (m_running && m_gdbProcess) {
        const qint64 pid = m_gdbProcess->processId();
        if (pid > 0)
            ::kill(static_cast<pid_t>(pid), SIGINT);
    }
    appendLog(QStringLiteral("[Debug] 复位目标芯片并停在 main()..."));
    sendMi(QStringLiteral("-interpreter-exec console \"monitor reset halt\""));
    sendMi(QStringLiteral("-break-insert -t main"));
    sendMi(QStringLiteral("-exec-continue"));
}

void DebugManager::toggleBreakpoint(const QString &filePath, int line)
{
    if (filePath.isEmpty() || line <= 0)
        return;

    const QString canonical = QFileInfo(filePath).canonicalFilePath();
    const QString normalized = canonical.isEmpty() ? QFileInfo(filePath).absoluteFilePath() : canonical;

    for (int i = 0; i < m_breakpoints.size(); ++i) {
        if (m_breakpoints.at(i).filePath == normalized && m_breakpoints.at(i).line == line) {
            const int gdbNum = m_breakpoints.at(i).gdbNumber;
            m_breakpoints.removeAt(i);
            if (m_active && gdbNum > 0)
                deleteBreakpointInGdb(gdbNum);
            emit breakpointsChanged();
            return;
        }
    }

    BreakpointItem item;
    item.filePath = normalized;
    item.fileName = QFileInfo(normalized).fileName();
    item.line = line;
    m_breakpoints.append(item);
    const int newIdx = m_breakpoints.size() - 1;
    if (m_active && !m_starting)
        insertBreakpointInGdb(newIdx);
    emit breakpointsChanged();
}

void DebugManager::removeBreakpoint(const QString &filePath, int line)
{
    const QString canonical = QFileInfo(filePath).canonicalFilePath();
    const QString normalized = canonical.isEmpty() ? filePath : canonical;
    for (int i = 0; i < m_breakpoints.size(); ++i) {
        if (m_breakpoints.at(i).filePath == normalized && m_breakpoints.at(i).line == line) {
            const int gdbNum = m_breakpoints.at(i).gdbNumber;
            m_breakpoints.removeAt(i);
            if (m_active && gdbNum > 0)
                deleteBreakpointInGdb(gdbNum);
            emit breakpointsChanged();
            return;
        }
    }
}

void DebugManager::clearAllBreakpoints()
{
    if (m_active) {
        for (const BreakpointItem &bp : std::as_const(m_breakpoints)) {
            if (bp.gdbNumber > 0)
                deleteBreakpointInGdb(bp.gdbNumber);
        }
    }
    m_breakpoints.clear();
    emit breakpointsChanged();
}

void DebugManager::insertBreakpointInGdb(int bpIndex)
{
    if (bpIndex < 0 || bpIndex >= m_breakpoints.size())
        return;
    const QString path = m_breakpoints.at(bpIndex).filePath;
    const int line = m_breakpoints.at(bpIndex).line;

    QString escaped = path;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));

    const QString cmd = QStringLiteral("-break-insert \"\\\"%1\\\":%2\"").arg(escaped).arg(line);
    sendMi(cmd, [this, path, line](const QString &cls, const QString &payload) {
        if (cls == QStringLiteral("done")) {
            const QString numStr = extractMiField(payload, QStringLiteral("number"));
            const int num = numStr.toInt();
            for (BreakpointItem &bp : m_breakpoints) {
                if (bp.filePath == path && bp.line == line) {
                    bp.gdbNumber = num;
                    break;
                }
            }
            emit breakpointsChanged();
        } else {
            appendLog(QStringLiteral("[Debug] 断点设置提示 (%1:%2): %3")
                          .arg(QFileInfo(path).fileName())
                          .arg(line)
                          .arg(extractMiField(payload, QStringLiteral("msg"))));
        }
    });
}

void DebugManager::deleteBreakpointInGdb(int gdbNumber)
{
    if (gdbNumber <= 0)
        return;
    sendMi(QStringLiteral("-break-delete %1").arg(gdbNumber));
}

void DebugManager::evaluateExpression(const QString &expression)
{
    const QString trimmed = expression.trimmed();
    if (trimmed.isEmpty())
        return;
    if (!m_active || !m_paused) {
        m_watchResult = QStringLiteral("请先暂停目标芯片后再查看表达式或外设寄存器。");
        emit watchResultChanged();
        return;
    }

    QString escaped = trimmed;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));

    sendMi(QStringLiteral("-data-evaluate-expression \"%1\"").arg(escaped),
           [this, trimmed](const QString &cls, const QString &payload) {
               if (cls == QStringLiteral("done")) {
                   const QString val = extractMiField(payload, QStringLiteral("value"));
                   m_watchResult = QStringLiteral("%1 = %2").arg(trimmed, val);
                   appendLog(QStringLiteral("[Watch] ") + m_watchResult);
               } else {
                   const QString err = extractMiField(payload, QStringLiteral("msg"));
                   m_watchResult = QStringLiteral("求值失败：%1").arg(err);
               }
               emit watchResultChanged();
           });
}

void DebugManager::sendGdbConsoleCommand(const QString &command)
{
    const QString trimmed = command.trimmed();
    if (trimmed.isEmpty() || !m_active)
        return;
    QString escaped = trimmed;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    appendLog(QStringLiteral("(gdb) ") + trimmed);
    sendMi(QStringLiteral("-interpreter-exec console \"%1\"").arg(escaped));
}

void DebugManager::handleGdbOutputLine(const QString &line)
{
    if (line.isEmpty() || line == QStringLiteral("(gdb)"))
        return;

    // Console stream output: ~"..."
    if (line.startsWith(QStringLiteral("~\"")) && line.endsWith(QLatin1Char('"'))) {
        const QString text = unescapeMiString(line.mid(2, line.length() - 3)).trimmed();
        if (!text.isEmpty())
            appendLog(text);
        return;
    }

    // Target stream output: @"..."
    if (line.startsWith(QStringLiteral("@\"")) && line.endsWith(QLatin1Char('"'))) {
        const QString text = unescapeMiString(line.mid(2, line.length() - 3)).trimmed();
        if (!text.isEmpty())
            appendLog(text);
        return;
    }

    // Result record: [token]^resultClass[,payload]
    static const QRegularExpression resultRe(QStringLiteral("^(\\d*)\\^(done|running|connected|error|exit)(?:,(.*))?$"));
    const QRegularExpressionMatch rm = resultRe.match(line);
    if (rm.hasMatch()) {
        const int token = rm.captured(1).toInt();
        const QString cls = rm.captured(2);
        const QString payload = rm.captured(3);
        if (token > 0 && m_pendingCallbacks.contains(token)) {
            MiCallback cb = m_pendingCallbacks.take(token);
            cb(cls, payload);
        }
        return;
    }

    // Async exec records: *running,... or *stopped,...
    if (line.startsWith(QStringLiteral("*running"))) {
        m_running = true;
        m_paused = false;
        m_statusText = QStringLiteral("运行中...");
        emit stateChanged();
        return;
    }

    if (line.startsWith(QStringLiteral("*stopped"))) {
        handleStoppedEvent(line.mid(8));
        return;
    }
}

void DebugManager::handleStoppedEvent(const QString &payload)
{
    m_starting = false;
    m_running = false;
    m_paused = true;

    const QString reason = extractMiField(payload, QStringLiteral("reason"));
    QString func = extractMiField(payload, QStringLiteral("func"));
    QString fullname = extractMiField(payload, QStringLiteral("fullname"));
    const QString file = extractMiField(payload, QStringLiteral("file"));
    const int lineNum = extractMiField(payload, QStringLiteral("line")).toInt();

    if (fullname.isEmpty() && !file.isEmpty())
        fullname = QDir(m_projectRoot).filePath(file);
    if (!fullname.isEmpty()) {
        const QString canon = QFileInfo(fullname).canonicalFilePath();
        if (!canon.isEmpty())
            fullname = canon;
    }

    m_currentFile = fullname;
    m_currentLine = lineNum > 0 ? lineNum : -1;
    m_currentFunction = func;

    if (reason == QStringLiteral("breakpoint-hit"))
        m_statusText = QStringLiteral("命中断点 · %1:%2").arg(QFileInfo(fullname).fileName()).arg(lineNum);
    else if (reason == QStringLiteral("end-stepping-range") || reason == QStringLiteral("function-finished"))
        m_statusText = QStringLiteral("已暂停 · %1:%2").arg(QFileInfo(fullname).fileName()).arg(lineNum);
    else if (reason == QStringLiteral("signal-received"))
        m_statusText = QStringLiteral("已暂停 (%1)").arg(extractMiField(payload, QStringLiteral("signal-name")));
    else
        m_statusText = func.isEmpty() ? QStringLiteral("已暂停") : QStringLiteral("已暂停 · %1()").arg(func);

    emit stateChanged();
    emit frameChanged();

    if (!m_currentFile.isEmpty() && m_currentLine > 0)
        emit navigateToLocation(m_currentFile, m_currentLine);

    refreshTargetState();
}

void DebugManager::refreshTargetState()
{
    if (!m_active || !m_paused)
        return;

    // 1. Changed registers + all register values (hex + dec)
    sendMi(QStringLiteral("-data-list-changed-registers"), [this](const QString &cls, const QString &payload) {
        m_changedRegisterNums.clear();
        if (cls == QStringLiteral("done")) {
            const QStringList nums = parseMiStringList(payload, QStringLiteral("changed-registers"));
            for (const QString &s : nums)
                m_changedRegisterNums.insert(s.toInt());
        }

        sendMi(QStringLiteral("-data-list-register-values x"), [this](const QString &vCls, const QString &vPayload) {
            if (vCls != QStringLiteral("done"))
                return;

            struct RegRow {
                int order = 1000;
                int regNum = 0;
                QString name;
                QString hexVal;
                QString decVal;
                bool changed = false;
            };
            QVector<RegRow> rows;

            static const QRegularExpression regValRe(QStringLiteral("\\{number=\"(\\d+)\",value=\"([^\"]*)\"\\}"));
            QRegularExpressionMatchIterator it = regValRe.globalMatch(vPayload);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                const int num = m.captured(1).toInt();
                const QString rawVal = unescapeMiString(m.captured(2));
                if (num < 0 || num >= m_registerNames.size())
                    continue;
                const QString name = m_registerNames.at(num);
                if (!isRelevantRegister(name))
                    continue;

                QString dec;
                const QString hex = formatHexValue(rawVal, &dec);
                rows.append({coreRegisterOrder(name), num, name, hex, dec, m_changedRegisterNums.contains(num)});
            }

            std::sort(rows.begin(), rows.end(), [](const RegRow &a, const RegRow &b) {
                if (a.order != b.order)
                    return a.order < b.order;
                return a.regNum < b.regNum;
            });

            QVariantList out;
            for (const RegRow &r : rows) {
                QVariantMap item;
                item[QStringLiteral("name")] = r.name;
                item[QStringLiteral("hex")] = r.hexVal;
                item[QStringLiteral("dec")] = r.decVal;
                item[QStringLiteral("changed")] = r.changed;
                out.append(item);
            }
            m_registers = out;
            emit registersChanged();
        });
    });

    // 2. Local variables
    sendMi(QStringLiteral("-stack-list-variables --simple-values"), [this](const QString &cls, const QString &payload) {
        QVariantList vars;
        if (cls == QStringLiteral("done")) {
            static const QRegularExpression varBlockRe(QStringLiteral("\\{([^\\}]+)\\}"));
            QRegularExpressionMatchIterator it = varBlockRe.globalMatch(payload);
            while (it.hasNext()) {
                const QString block = it.next().captured(1);
                const QString name = extractMiField(block, QStringLiteral("name"));
                if (name.isEmpty())
                    continue;
                const QString type = extractMiField(block, QStringLiteral("type"));
                QString value = extractMiField(block, QStringLiteral("value"));
                if (value.isEmpty())
                    value = QStringLiteral("{...}");

                QVariantMap item;
                item[QStringLiteral("name")] = name;
                item[QStringLiteral("type")] = type;
                item[QStringLiteral("value")] = value;
                vars.append(item);
            }
        }
        m_variables = vars;
        emit variablesChanged();
    });

    // 3. Call stack frames
    sendMi(QStringLiteral("-stack-list-frames 0 15"), [this](const QString &cls, const QString &payload) {
        QVariantList frames;
        if (cls == QStringLiteral("done")) {
            static const QRegularExpression frameRe(QStringLiteral("frame=\\{([^\\}]+)\\}"));
            QRegularExpressionMatchIterator it = frameRe.globalMatch(payload);
            while (it.hasNext()) {
                const QString block = it.next().captured(1);
                const QString level = extractMiField(block, QStringLiteral("level"));
                const QString func = extractMiField(block, QStringLiteral("func"));
                const QString addr = extractMiField(block, QStringLiteral("addr"));
                QString fullname = extractMiField(block, QStringLiteral("fullname"));
                const QString file = extractMiField(block, QStringLiteral("file"));
                const int line = extractMiField(block, QStringLiteral("line")).toInt();

                if (fullname.isEmpty() && !file.isEmpty())
                    fullname = QDir(m_projectRoot).filePath(file);
                if (!fullname.isEmpty()) {
                    const QString canon = QFileInfo(fullname).canonicalFilePath();
                    if (!canon.isEmpty())
                        fullname = canon;
                }

                QVariantMap item;
                item[QStringLiteral("level")] = level.toInt();
                item[QStringLiteral("func")] = func.isEmpty() ? addr : func;
                item[QStringLiteral("fileName")] = fullname.isEmpty() ? file : QFileInfo(fullname).fileName();
                item[QStringLiteral("filePath")] = fullname;
                item[QStringLiteral("line")] = line;
                item[QStringLiteral("addr")] = addr;
                frames.append(item);
            }
        }
        m_callStack = frames;
        emit callStackChanged();
    });
}

// =============================================================================
// Lightweight GDB/MI Parsing Helpers
// =============================================================================
QString DebugManager::unescapeMiString(const QString &raw)
{
    QString out;
    out.reserve(raw.length());
    for (int i = 0; i < raw.length(); ++i) {
        if (raw.at(i) == QLatin1Char('\\') && i + 1 < raw.length()) {
            const QChar next = raw.at(++i);
            switch (next.toLatin1()) {
            case 'n': out.append(QLatin1Char('\n')); break;
            case 'r': out.append(QLatin1Char('\r')); break;
            case 't': out.append(QLatin1Char('\t')); break;
            case '"': out.append(QLatin1Char('"')); break;
            case '\\': out.append(QLatin1Char('\\')); break;
            default: out.append(next); break;
            }
        } else {
            out.append(raw.at(i));
        }
    }
    return out;
}

QString DebugManager::extractMiField(const QString &payload, const QString &key)
{
    const QString needle = key + QStringLiteral("=\"");
    int idx = 0;
    while (idx < payload.length()) {
        idx = payload.indexOf(needle, idx);
        if (idx < 0)
            return {};
        // Ensure key boundary (start of string or preceded by ',' / '{' / ' ')
        if (idx > 0) {
            const QChar prev = payload.at(idx - 1);
            if (prev.isLetterOrNumber() || prev == QLatin1Char('_') || prev == QLatin1Char('-')) {
                idx += needle.length();
                continue;
            }
        }
        int pos = idx + needle.length();
        QString raw;
        while (pos < payload.length()) {
            const QChar c = payload.at(pos);
            if (c == QLatin1Char('\\') && pos + 1 < payload.length()) {
                raw.append(c);
                raw.append(payload.at(pos + 1));
                pos += 2;
                continue;
            }
            if (c == QLatin1Char('"'))
                break;
            raw.append(c);
            ++pos;
        }
        return unescapeMiString(raw);
    }
    return {};
}

QStringList DebugManager::parseMiStringList(const QString &payload, const QString &key)
{
    QStringList out;
    const QString needle = key + QStringLiteral("=[");
    const int start = payload.indexOf(needle);
    if (start < 0)
        return out;

    int pos = start + needle.length();
    const int end = payload.indexOf(QLatin1Char(']'), pos);
    if (end < 0)
        return out;

    const QString slice = payload.mid(pos, end - pos);
    static const QRegularExpression itemRe(QStringLiteral("\"((?:\\\\.|[^\"])*)\""));
    QRegularExpressionMatchIterator it = itemRe.globalMatch(slice);
    while (it.hasNext()) {
        out.append(unescapeMiString(it.next().captured(1)));
    }
    return out;
}
