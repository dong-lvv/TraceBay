#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class ToolchainManager : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool stlinkProbing READ stlinkProbing NOTIFY stlinkTargetChanged)
    Q_PROPERTY(bool stlinkTargetConnected READ stlinkTargetConnected NOTIFY stlinkTargetChanged)
    Q_PROPERTY(QString stlinkTargetStatus READ stlinkTargetStatus NOTIFY stlinkTargetChanged)
    Q_PROPERTY(QString stlinkTargetOutput READ stlinkTargetOutput NOTIFY stlinkTargetChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        LabelRole,
        DisplayNameRole,
        ExecutableRole,
        InstalledRole,
        CheckingRole,
        InstallingRole,
        ResolvedPathRole,
        CustomPathRole,
        VersionSummaryRole,
        VersionOutputRole,
        InstallCommandRole,
        InstallLogRole
    };
    Q_ENUM(Roles)

    explicit ToolchainManager(QObject *parent = nullptr);
    ~ToolchainManager() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void detectAll();
    Q_INVOKABLE void detectTool(const QString &toolId);
    Q_INVOKABLE void setCustomPath(const QString &toolId, const QString &pathOrUrl);
    Q_INVOKABLE void clearCustomPath(const QString &toolId);
    Q_INVOKABLE void installTool(const QString &toolId);
    Q_INVOKABLE QVariantMap getToolInfo(const QString &toolId) const;
    Q_INVOKABLE void probeStlinkTarget();

    QString executablePathFor(const QString &toolId) const;
    QProcessEnvironment toolchainEnvironment() const;

    bool stlinkProbing() const;
    bool stlinkTargetConnected() const;
    QString stlinkTargetStatus() const;
    QString stlinkTargetOutput() const;

signals:
    void toolUpdated(const QString &toolId);
    void logMessage(const QString &message);
    void stlinkTargetChanged();

private:
    struct ToolEntry {
        QString id;
        QString label;
        QString displayName;
        QString executable;
        QStringList altExecutables;
        QStringList versionArgs;
        QStringList brewInstallArgs;
        QString installCommand;

        bool installed = false;
        bool checking = false;
        bool installing = false;
        QString resolvedPath;
        QString customPath;
        QString versionSummary;
        QString versionOutput;
        QString installLog;
    };

    int findIndex(const QString &toolId) const;
    QString resolveExecutablePath(const ToolEntry &entry) const;
    QProcessEnvironment buildProcessEnvironment() const;
    void notifyToolChanged(int row);

    QVector<ToolEntry> m_tools;
    QHash<QString, QProcess *> m_detectProcesses;
    QHash<QString, QProcess *> m_installProcesses;

    QProcess *m_stlinkProbeProcess = nullptr;
    bool m_stlinkProbing = false;
    bool m_stlinkTargetConnected = false;
    QString m_stlinkTargetStatus;
    QString m_stlinkTargetOutput;
};
