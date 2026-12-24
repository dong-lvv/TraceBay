#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QString>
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

signals:
    void rootPathChanged();
    void recentProjectsChanged();

private:
    struct TreeNode {
        QString name;
        QString path;
        QString relativePath;
        bool isDir = false;
        int depth = 0;
        bool expanded = false;
    };

    QVector<TreeNode> readDirectoryEntries(const QString &dirPath, int depth) const;
    void rebuildTree();
    void appendChildrenRecursive(const QString &dirPath, int depth);
    void loadRecentProjects();
    void saveRecentProjects() const;
    void recordRecentProject(const QString &canonicalPath);
    void rebuildRecentModel();

    QString m_rootPath;
    QVector<TreeNode> m_nodes;
    QSet<QString> m_expandedDirs;
    QStringList m_recentPaths;
    QVariantList m_recentProjects;
};
