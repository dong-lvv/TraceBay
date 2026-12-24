#pragma once

#include "ToolchainManager.h"

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class BuildManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(ToolchainManager *toolchainManager READ toolchainManager WRITE setToolchainManager NOTIFY toolchainManagerChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString currentAction READ currentAction NOTIFY busyChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString buildLog READ buildLog NOTIFY logsChanged)
    Q_PROPERTY(QString openocdLog READ openocdLog NOTIFY logsChanged)
    Q_PROPERTY(QString problemsLog READ problemsLog NOTIFY logsChanged)
    Q_PROPERTY(int problemCount READ problemCount NOTIFY logsChanged)

    Q_PROPERTY(bool isCubeMxProject READ isCubeMxProject NOTIFY projectInfoChanged)
    Q_PROPERTY(QStringList availablePresets READ availablePresets NOTIFY projectInfoChanged)
    Q_PROPERTY(QString activePreset READ activePreset WRITE setActivePreset NOTIFY projectInfoChanged)
    Q_PROPERTY(QString targetCfg READ targetCfg NOTIFY projectInfoChanged)
    Q_PROPERTY(QString targetLabel READ targetLabel NOTIFY projectInfoChanged)
    Q_PROPERTY(QString mcuName READ mcuName NOTIFY projectInfoChanged)
    Q_PROPERTY(QString elfRelativePath READ elfRelativePath NOTIFY projectInfoChanged)
    Q_PROPERTY(QString memorySummary READ memorySummary NOTIFY projectInfoChanged)

public:
    explicit BuildManager(QObject *parent = nullptr);
    ~BuildManager() override;

    ToolchainManager *toolchainManager() const;
    void setToolchainManager(ToolchainManager *manager);

    bool busy() const;
    QString currentAction() const;
    QString statusText() const;
    QString buildLog() const;
    QString openocdLog() const;
    QString problemsLog() const;
    int problemCount() const;

    bool isCubeMxProject() const;
    QStringList availablePresets() const;
    QString activePreset() const;
    void setActivePreset(const QString &preset);
    QString targetCfg() const;
    QString targetLabel() const;
    QString mcuName() const;
    QString elfRelativePath() const;
    QString memorySummary() const;

    Q_INVOKABLE void updateProject(const QString &projectRoot);
    Q_INVOKABLE bool elfExists(const QString &projectRoot) const;
    Q_INVOKABLE void cyclePreset();
    Q_INVOKABLE void buildProject(const QString &projectRoot);
    Q_INVOKABLE void cleanProject(const QString &projectRoot);
    Q_INVOKABLE void flashProject(const QString &projectRoot);
    Q_INVOKABLE void stopProcess();
    Q_INVOKABLE void appendBuildLog(const QString &line);
    Q_INVOKABLE void clearBuildLog();
    Q_INVOKABLE void clearOpenocdLog();

signals:
    void toolchainManagerChanged();
    void busyChanged();
    void statusTextChanged();
    void logsChanged();
    void projectInfoChanged();
    void buildFinished(bool success);
    void flashFinished(bool success);
    void projectFilesChanged();

private:
    void startCmakeBuildStep();
    void startOpenocdFlashStep();
    void parsePresetsFile(const QString &projectRoot);
    void parseIocMetadata(const QString &projectRoot, QString *cpnOut, QString *familyOut) const;
    QString findToolchainFile(const QString &projectRoot) const;
    QString currentBuildDir(const QString &projectRoot) const;
    QString findElfRelativePath(const QString &projectRoot) const;
    QString detectTargetCfg(const QString &projectRoot, const QString &iocFamily, QString *labelOut = nullptr) const;
    void parseProblemsAndMemoryFromBuildLog();
    QProcessEnvironment buildEnvironment() const;
    void finishTask(const QString &status);

    ToolchainManager *m_toolchain = nullptr;
    QProcess *m_process = nullptr;

    QString m_projectRoot;
    bool m_busy = false;
    bool m_flashAfterBuild = false;
    bool m_runningWithPreset = false;
    QString m_currentAction;
    QString m_statusText = QStringLiteral("就绪");

    QString m_buildLog = QStringLiteral("[TraceBay] 就绪。请通过“项目 → 打开项目”打开 STM32CubeMX（CMake）生成的工程目录。");
    QString m_openocdLog = QStringLiteral("[OpenOCD] 点击顶部“烧录”按钮即可通过 ST-Link 下载固件到目标芯片。");
    QString m_problemsLog;
    int m_problemCount = 0;

    bool m_isCubeMxProject = false;
    bool m_hasPresetsFile = false;
    bool m_presetUsesNinja = false;
    QStringList m_availablePresets;
    QString m_activePreset = QStringLiteral("Debug");
    QString m_presetBinaryDirTemplate;
    QString m_presetToolchainTemplate;

    QString m_targetCfg = QStringLiteral("target/stm32f1x.cfg");
    QString m_targetLabel = QStringLiteral("STM32F1x");
    QString m_mcuName = QStringLiteral("STM32");
    QString m_elfRelativePath = QStringLiteral("build/Debug/output.elf");
    QString m_memorySummary;
};
