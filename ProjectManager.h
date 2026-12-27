#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class ProjectManager : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString rootPath READ rootPath NOTIFY rootPathChanged)
    Q_PROPERTY(QString projectName READ projectName NOTIFY rootPathChanged)
    Q_PROPERTY(bool hasProject READ hasProject NOTIFY rootPathChanged)
    Q_PROPERTY(QVariantList recentProjects READ recentProjects NOTIFY recentProjectsChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        PathRole,
        RelativePathRole,
        IsDirRole,
        DepthRole,
        ExpandedRole
    };
    Q_ENUM(Roles)

    explicit ProjectManager(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString rootPath() const;
    QString projectName() const;
    bool hasProject() const;
    QVariantList recentProjects() const;

    Q_INVOKABLE void openProject(const QUrl &folderUrl);
    Q_INVOKABLE void closeProject();
    Q_INVOKABLE void removeRecentProject(const QString &projectPath);
    Q_INVOKABLE void clearRecentProjects();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void collapseAll();
    Q_INVOKABLE void toggleExpand(int row);

    Q_INVOKABLE QVariantMap readFile(const QString &filePath) const;
    Q_INVOKABLE QVariantMap saveFile(const QString &filePath, const QString &content) const;

    Q_INVOKABLE QVariantMap createFile(const QString &parentDir, const QString &fileName);
    Q_INVOKABLE QVariantMap createFolder(const QString &parentDir, const QString &folderName);
    Q_INVOKABLE QVariantMap renameEntry(const QString &oldPath, const QString &newName);
    Q_INVOKABLE QVariantMap deleteEntry(const QString &targetPath);
    Q_INVOKABLE void copyToClipboard(const QString &text) const;
    Q_INVOKABLE void revealInFinder(const QString &targetPath) const;
    Q_INVOKABLE void openInTerminal(const QString &targetPath) const;
    Q_INVOKABLE QString parentDirectory(const QString &path) const;
    Q_INVOKABLE QVariantMap searchProject(const QString &query,
                                          const QString &mode = QStringLiteral("all"),
                                          bool caseSensitive = false,
                                          bool wholeWord = false,
                                          bool useRegex = false) const;

    Q_INVOKABLE QVariantList listDriversDirectories() const;
    Q_INVOKABLE QVariantMap createDriverDirectory(const QString &parentRelPath, const QString &folderName);
    Q_INVOKABLE QVariantMap createDriver(const QString &rawFileName,
                                         bool createHeader,
                                         const QString &targetDirRelPath,
                                         bool updateCMake = true);
    Q_INVOKABLE void setWatchedOpenFiles(const QStringList &filePaths);
    Q_INVOKABLE void checkExternalChanges();

signals:
    void rootPathChanged();
    void recentProjectsChanged();
    void externalTreeChanged();
    void externalFileChanged(const QString &filePath, bool exists);

private:
    struct TreeNode {
        QString name;
        QString path;
        QString relativePath;
        bool isDir = false;
        int depth = 0;
        bool expanded = false;
    };

    struct FileStamp {
        bool exists = false;
        qint64 mtimeMs = -1;
        qint64 size = -1;
    };

    QVector<TreeNode> readDirectoryEntries(const QString &dirPath, int depth) const;
    void rebuildTree();
    void appendChildrenRecursive(const QString &dirPath, int depth);
    void loadRecentProjects();
    void saveRecentProjects() const;
    void recordRecentProject(const QString &canonicalPath);
    void rebuildRecentModel();
    void syncWatchedDirectories();
    void checkOpenFilesForExternalChanges();
    void recordOpenFileStamp(const QString &filePath, bool markInternalWrite = false);
    void markInternalTreeMutation();
    void handleDirectoryChanged(const QString &dirPath);
    void handleFileChanged(const QString &filePath);

    QString m_rootPath;
    QVector<TreeNode> m_nodes;
    QSet<QString> m_expandedDirs;
    QStringList m_recentPaths;
    QVariantList m_recentProjects;

    QFileSystemWatcher m_fsWatcher;
    QTimer m_treeDebounceTimer;
    QTimer m_fileDebounceTimer;
    QStringList m_openFilePaths;
    mutable QHash<QString, FileStamp> m_openFileStamps;
    mutable QHash<QString, qint64> m_internalWriteMs;
    QHash<QString, qint64> m_watchedDirMtimes;
    qint64 m_lastInternalTreeOpMs = 0;
};
