#pragma once

#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class ToolchainManager;

class DiagnosticsManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QObject *toolchainManager READ toolchainManager WRITE setToolchainManager NOTIFY toolchainManagerChanged)
    Q_PROPERTY(bool checking READ checking NOTIFY checkingChanged)
    Q_PROPERTY(QString checkedFilePath READ checkedFilePath NOTIFY diagnosticsChanged)
    Q_PROPERTY(QVariantList diagnostics READ diagnostics NOTIFY diagnosticsChanged)
    Q_PROPERTY(int errorCount READ errorCount NOTIFY diagnosticsChanged)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY diagnosticsChanged)

public:
    explicit DiagnosticsManager(QObject *parent = nullptr);
    ~DiagnosticsManager() override;

    QObject *toolchainManager() const;
    void setToolchainManager(QObject *manager);

    bool checking() const;
    QString checkedFilePath() const;
    QVariantList diagnostics() const;
    int errorCount() const;
    int warningCount() const;

    Q_INVOKABLE void scheduleCheck(const QString &filePath,
                                   const QString &content,
                                   const QString &projectRoot,
                                   bool immediate = false);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void invalidateCompileFlagsCache();

signals:
    void toolchainManagerChanged();
    void checkingChanged();
    void diagnosticsChanged();

private:
    bool isSupportedSourceFile(const QString &filePath) const;
    bool isCppFile(const QString &filePath) const;
    QString resolveCompiler(bool isCpp) const;
    QProcessEnvironment buildEnvironment() const;
    QStringList collectCompilerFlags(const QString &filePath, const QString &projectRoot);
    QStringList parseCompileCommandsFlags(const QString &filePath, const QString &projectRoot) const;
    QStringList parseFallbackProjectFlags(const QString &projectRoot) const;
    void runPendingCheck();
    void parseGccDiagnostics(const QString &stderrText,
                             const QString &filePath,
                             const QString &content);
    void setChecking(bool c);

    ToolchainManager *m_toolchain = nullptr;
    QTimer *m_debounceTimer = nullptr;
    QProcess *m_process = nullptr;

    QString m_pendingFilePath;
    QString m_pendingContent;
    QString m_pendingProjectRoot;
    int m_checkSeq = 0;

    bool m_checking = false;
    QString m_checkedFilePath;
    QVariantList m_diagnostics;
    int m_errorCount = 0;
    int m_warningCount = 0;

    // Simple cache for fallback project flags
    QString m_cachedProjectRoot;
    QStringList m_cachedFallbackFlags;
};
