#pragma once

#include "ToolchainManager.h"

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <functional>

class DebugManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(ToolchainManager *toolchainManager READ toolchainManager WRITE setToolchainManager NOTIFY toolchainManagerChanged)
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(bool running READ running NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(bool starting READ starting NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)

    Q_PROPERTY(QString currentFile READ currentFile NOTIFY frameChanged)
    Q_PROPERTY(int currentLine READ currentLine NOTIFY frameChanged)
    Q_PROPERTY(QString currentFunction READ currentFunction NOTIFY frameChanged)

    Q_PROPERTY(QVariantList registers READ registers NOTIFY registersChanged)
    Q_PROPERTY(QVariantList variables READ variables NOTIFY variablesChanged)
    Q_PROPERTY(QVariantList callStack READ callStack NOTIFY callStackChanged)
    Q_PROPERTY(QVariantList breakpoints READ breakpoints NOTIFY breakpointsChanged)
    Q_PROPERTY(QString debugLog READ debugLog NOTIFY debugLogChanged)
    Q_PROPERTY(QString watchResult READ watchResult NOTIFY watchResultChanged)

public:
    explicit DebugManager(QObject *parent = nullptr);
    ~DebugManager() override;

    ToolchainManager *toolchainManager() const;
    void setToolchainManager(ToolchainManager *manager);

    bool active() const;
    bool running() const;
    bool paused() const;
    bool starting() const;
    QString statusText() const;

    QString currentFile() const;
    int currentLine() const;
    QString currentFunction() const;

    QVariantList registers() const;
    QVariantList variables() const;
    QVariantList callStack() const;
    QVariantList breakpoints() const;
    QString debugLog() const;
    QString watchResult() const;

    Q_INVOKABLE void startDebug(const QString &projectRoot, const QString &elfRelPath, const QString &targetCfg);
    Q_INVOKABLE void stopDebug();
    Q_INVOKABLE void continueExecution();
    Q_INVOKABLE void pauseExecution();
    Q_INVOKABLE void stepOver();
    Q_INVOKABLE void stepInto();
    Q_INVOKABLE void stepOut();
    Q_INVOKABLE void resetTarget();

    Q_INVOKABLE void toggleBreakpoint(const QString &filePath, int line);
    Q_INVOKABLE void removeBreakpoint(const QString &filePath, int line);
    Q_INVOKABLE void clearAllBreakpoints();
    Q_INVOKABLE QVariantList breakpointsForFile(const QString &filePath) const;

    Q_INVOKABLE void evaluateExpression(const QString &expression);
    Q_INVOKABLE void sendGdbConsoleCommand(const QString &command);
    Q_INVOKABLE void clearDebugLog();

signals:
    void toolchainManagerChanged();
    void stateChanged();
    void frameChanged();
    void registersChanged();
    void variablesChanged();
    void callStackChanged();
    void breakpointsChanged();
    void debugLogChanged();
    void watchResultChanged();
    void navigateToLocation(const QString &filePath, int line);

private:
    struct BreakpointItem {
        QString filePath;
        QString fileName;
        int line = 0;
        int gdbNumber = -1;
    };

    using MiCallback = std::function<void(const QString &resultClass, const QString &payload)>;

    void launchGdb();
    int sendMi(const QString &command, MiCallback callback = nullptr);
    void handleGdbOutputLine(const QString &line);
    void handleStoppedEvent(const QString &payload);
    void refreshTargetState();
    void insertBreakpointInGdb(int bpIndex);
    void deleteBreakpointInGdb(int gdbNumber);
    void appendLog(const QString &text);
    void cleanupProcesses();

    static QString unescapeMiString(const QString &raw);
    static QString extractMiField(const QString &payload, const QString &key);
    static QStringList parseMiStringList(const QString &payload, const QString &key);

    ToolchainManager *m_toolchain = nullptr;
    QProcess *m_openocdProcess = nullptr;
    QProcess *m_gdbProcess = nullptr;
    QTimer *m_openocdReadyTimer = nullptr;

    QString m_projectRoot;
    QString m_elfFullPath;
    QString m_targetCfg;

    bool m_active = false;
    bool m_starting = false;
    bool m_running = false;
    bool m_paused = false;
    bool m_gdbLaunched = false;
    QString m_statusText = QStringLiteral("未调试");

    QString m_currentFile;
    int m_currentLine = -1;
    QString m_currentFunction;

    QByteArray m_gdbBuffer;
    int m_nextToken = 1;
    QHash<int, MiCallback> m_pendingCallbacks;

    QStringList m_registerNames;
    QSet<int> m_changedRegisterNums;
    QVariantList m_registers;
    QVariantList m_variables;
    QVariantList m_callStack;
    QVector<BreakpointItem> m_breakpoints;

    QString m_debugLog = QStringLiteral("[Debug] 在代码行号左侧点击可添加红色断点，点击顶部“调试”即可通过 OpenOCD + arm-none-eabi-gdb 单步调试。");
    QString m_watchResult;
};
