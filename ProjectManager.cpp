#include "ProjectManager.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <algorithm>
#include <functional>

namespace {
constexpr qint64 kMaxPreviewBytes = 2 * 1024 * 1024; // 2 MB

QString formatFileSize(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}
} // namespace

ProjectManager::ProjectManager(QObject *parent)
    : QAbstractListModel(parent)
{
    loadRecentProjects();

    m_treeDebounceTimer.setSingleShot(true);
    m_treeDebounceTimer.setInterval(260);
    connect(&m_treeDebounceTimer, &QTimer::timeout, this, [this]() {
        if (m_rootPath.isEmpty())
            return;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_lastInternalTreeOpMs < 450) {
            syncWatchedDirectories();
            return;
        }
        // Prune expanded folders that no longer exist
        for (auto it = m_expandedDirs.begin(); it != m_expandedDirs.end();) {
            if (!QDir(*it).exists())
                it = m_expandedDirs.erase(it);
            else
                ++it;
        }
        syncWatchedDirectories();
        rebuildTree();
        emit externalTreeChanged();
    });

    m_fileDebounceTimer.setSingleShot(true);
    m_fileDebounceTimer.setInterval(180);
    connect(&m_fileDebounceTimer, &QTimer::timeout, this, [this]() {
        checkOpenFilesForExternalChanges();
    });

    connect(&m_fsWatcher, &QFileSystemWatcher::directoryChanged, this, &ProjectManager::handleDirectoryChanged);
    connect(&m_fsWatcher, &QFileSystemWatcher::fileChanged, this, &ProjectManager::handleFileChanged);
}

int ProjectManager::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_nodes.size();
}

QVariant ProjectManager::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_nodes.size())
        return {};

    const TreeNode &node = m_nodes.at(index.row());
    switch (role) {
    case NameRole:
        return node.name;
    case PathRole:
        return node.path;
    case RelativePathRole:
        return node.relativePath;
    case IsDirRole:
        return node.isDir;
    case DepthRole:
        return node.depth;
    case ExpandedRole:
        return node.expanded;
    default:
        return {};
    }
}

QHash<int, QByteArray> ProjectManager::roleNames() const
{
    return {
        {NameRole, "name"},
        {PathRole, "path"},
        {RelativePathRole, "relativePath"},
        {IsDirRole, "isDir"},
        {DepthRole, "depth"},
        {ExpandedRole, "expanded"}
    };
}

QString ProjectManager::rootPath() const
{
    return m_rootPath;
}

QString ProjectManager::projectName() const
{
    if (m_rootPath.isEmpty())
        return {};
    QFileInfo info(m_rootPath);
    const QString name = info.fileName();
    return name.isEmpty() ? m_rootPath : name;
}

bool ProjectManager::hasProject() const
{
    return !m_rootPath.isEmpty();
}

QVariantList ProjectManager::recentProjects() const
{
    return m_recentProjects;
}

void ProjectManager::loadRecentProjects()
{
    QSettings settings;
    const QStringList stored = settings.value(QStringLiteral("workspace/recentProjects")).toStringList();
    m_recentPaths.clear();
    for (const QString &p : stored) {
        const QString clean = QDir::cleanPath(p.trimmed());
        if (!clean.isEmpty() && QDir(clean).exists() && !m_recentPaths.contains(clean)) {
            m_recentPaths.append(clean);
            if (m_recentPaths.size() >= 10)
                break;
        }
    }
    rebuildRecentModel();
}

void ProjectManager::saveRecentProjects() const
{
    QSettings settings;
    settings.setValue(QStringLiteral("workspace/recentProjects"), m_recentPaths);
}

void ProjectManager::recordRecentProject(const QString &canonicalPath)
{
    const QString clean = QDir::cleanPath(canonicalPath);
    if (clean.isEmpty())
        return;
    m_recentPaths.removeAll(clean);
    m_recentPaths.prepend(clean);
    while (m_recentPaths.size() > 10)
        m_recentPaths.removeLast();
    saveRecentProjects();
    rebuildRecentModel();
}

void ProjectManager::rebuildRecentModel()
{
    m_recentProjects.clear();
    const QString home = QDir::homePath();
    int added = 0;
    for (const QString &p : m_recentPaths) {
        if (!QDir(p).exists())
            continue;
        QFileInfo info(p);
        QString name = info.fileName();
        if (name.isEmpty())
            name = p;
        QString displayPath = p;
        if (!home.isEmpty() && displayPath.startsWith(home))
            displayPath.replace(0, home.length(), QStringLiteral("~"));

        QVariantMap item;
        item[QStringLiteral("name")] = name;
        item[QStringLiteral("path")] = p;
        item[QStringLiteral("displayPath")] = displayPath;
        m_recentProjects.append(item);
        if (++added >= 3)
            break;
    }
    emit recentProjectsChanged();
}

void ProjectManager::removeRecentProject(const QString &projectPath)
{
    const QString clean = QDir::cleanPath(projectPath.trimmed());
    if (m_recentPaths.removeAll(clean) > 0) {
        saveRecentProjects();
        rebuildRecentModel();
    }
}

void ProjectManager::clearRecentProjects()
{
    if (m_recentPaths.isEmpty())
        return;
    m_recentPaths.clear();
    saveRecentProjects();
    rebuildRecentModel();
}

void ProjectManager::openProject(const QUrl &folderUrl)
{
    QString localPath = folderUrl.isLocalFile() ? folderUrl.toLocalFile() : folderUrl.toString();
    if (localPath.isEmpty())
        return;

    QDir dir(localPath);
    if (!dir.exists()) {
        removeRecentProject(localPath);
        return;
    }

    const QString canonical = dir.canonicalPath();
    const QString targetPath = canonical.isEmpty() ? dir.absolutePath() : canonical;

    m_rootPath = targetPath;
    m_expandedDirs.clear();
    m_openFilePaths.clear();
    m_openFileStamps.clear();
    m_internalWriteMs.clear();
    m_watchedDirMtimes.clear();
    rebuildTree();
    syncWatchedDirectories();
    recordRecentProject(targetPath);
    emit rootPathChanged();
}

void ProjectManager::closeProject()
{
    if (m_rootPath.isEmpty())
        return;

    m_treeDebounceTimer.stop();
    m_fileDebounceTimer.stop();
    if (!m_fsWatcher.directories().isEmpty())
        m_fsWatcher.removePaths(m_fsWatcher.directories());
    if (!m_fsWatcher.files().isEmpty())
        m_fsWatcher.removePaths(m_fsWatcher.files());

    beginResetModel();
    m_rootPath.clear();
    m_nodes.clear();
    m_expandedDirs.clear();
    m_openFilePaths.clear();
    m_openFileStamps.clear();
    m_internalWriteMs.clear();
    m_watchedDirMtimes.clear();
    endResetModel();

    emit rootPathChanged();
}

void ProjectManager::refresh()
{
    if (m_rootPath.isEmpty())
        return;
    syncWatchedDirectories();
    rebuildTree();
    checkOpenFilesForExternalChanges();
}

void ProjectManager::collapseAll()
{
    if (m_rootPath.isEmpty() || m_expandedDirs.isEmpty())
        return;
    m_expandedDirs.clear();
    rebuildTree();
}

void ProjectManager::toggleExpand(int row)
{
    if (row < 0 || row >= m_nodes.size())
        return;
    if (!m_nodes.at(row).isDir)
        return;

    TreeNode &target = m_nodes[row];
    const QString dirPath = target.path;
    const int baseDepth = target.depth;

    if (target.expanded) {
        // Collapse: remove all following rows with depth > baseDepth
        int endRow = row + 1;
        while (endRow < m_nodes.size() && m_nodes.at(endRow).depth > baseDepth)
            ++endRow;

        target.expanded = false;
        m_expandedDirs.remove(dirPath);

        if (endRow > row + 1) {
            beginRemoveRows(QModelIndex(), row + 1, endRow - 1);
            m_nodes.remove(row + 1, endRow - (row + 1));
            endRemoveRows();
        }

        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, {ExpandedRole});
    } else {
        // Expand: insert direct children (and restore previously expanded descendants)
        target.expanded = true;
        m_expandedDirs.insert(dirPath);

        QVector<TreeNode> inserted;
        std::function<void(const QString &, int)> collect = [&](const QString &path, int depth) {
            const QVector<TreeNode> entries = readDirectoryEntries(path, depth);
            for (TreeNode entry : entries) {
                const bool wasExpanded = entry.isDir && m_expandedDirs.contains(entry.path);
                entry.expanded = wasExpanded;
                inserted.append(entry);
                if (wasExpanded)
                    collect(entry.path, depth + 1);
            }
        };
        collect(dirPath, baseDepth + 1);

        if (!inserted.isEmpty()) {
            beginInsertRows(QModelIndex(), row + 1, row + inserted.size());
            for (int i = 0; i < inserted.size(); ++i)
                m_nodes.insert(row + 1 + i, inserted.at(i));
            endInsertRows();
        }

        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx, {ExpandedRole});
    }
}

QVector<ProjectManager::TreeNode> ProjectManager::readDirectoryEntries(const QString &dirPath, int depth) const
{
    QDir dir(dirPath);
    QDir rootDir(m_rootPath);

    QFileInfoList infos = dir.entryInfoList(
        QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden,
        QDir::NoSort
    );

    // Folders first, then case-insensitive alphabetical
    std::sort(infos.begin(), infos.end(), [](const QFileInfo &a, const QFileInfo &b) {
        if (a.isDir() != b.isDir())
            return a.isDir() > b.isDir();
        return QString::compare(a.fileName(), b.fileName(), Qt::CaseInsensitive) < 0;
    });

    QVector<TreeNode> result;
    result.reserve(infos.size());

    for (const QFileInfo &info : infos) {
        const QString name = info.fileName();
        if (name == QStringLiteral(".DS_Store") || name == QStringLiteral(".git"))
            continue;

        TreeNode node;
        node.name = name;
        node.path = info.absoluteFilePath();
        node.relativePath = rootDir.relativeFilePath(node.path);
        node.isDir = info.isDir();
        node.depth = depth;
        node.expanded = false;
        result.append(node);
    }

    return result;
}

void ProjectManager::rebuildTree()
{
    beginResetModel();
    m_nodes.clear();
    if (!m_rootPath.isEmpty())
        appendChildrenRecursive(m_rootPath, 0);
    endResetModel();
}

void ProjectManager::appendChildrenRecursive(const QString &dirPath, int depth)
{
    const QVector<TreeNode> entries = readDirectoryEntries(dirPath, depth);
    for (TreeNode entry : entries) {
        const bool isExpanded = entry.isDir && m_expandedDirs.contains(entry.path);
        entry.expanded = isExpanded;
        m_nodes.append(entry);
        if (isExpanded)
            appendChildrenRecursive(entry.path, depth + 1);
    }
}

QVariantMap ProjectManager::readFile(const QString &filePath) const
{
    QVariantMap res;
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("isBinary")] = false;
        res[QStringLiteral("error")] = QStringLiteral("文件不存在或无法访问");
        return res;
    }

    const qint64 fileSize = info.size();
    res[QStringLiteral("sizeText")] = formatFileSize(fileSize);

    if (fileSize > kMaxPreviewBytes) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("isBinary")] = false;
        res[QStringLiteral("error")] = QStringLiteral("文件过大（%1），暂不支持直接打开超过 2 MB 的文件")
                                           .arg(formatFileSize(fileSize));
        return res;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("isBinary")] = false;
        res[QStringLiteral("error")] = QStringLiteral("无法读取文件：%1").arg(file.errorString());
        return res;
    }

    const QByteArray raw = file.readAll();
    file.close();

    // Detect binary files by checking NUL bytes in first 8 KB
    const int inspectLen = qMin(raw.size(), 8192);
    for (int i = 0; i < inspectLen; ++i) {
        if (raw.at(i) == '\0') {
            res[QStringLiteral("ok")] = false;
            res[QStringLiteral("isBinary")] = true;
            res[QStringLiteral("error")] = QStringLiteral("该文件为二进制文件（%1），暂不支持以文本形式预览")
                                               .arg(formatFileSize(fileSize));
            return res;
        }
    }

    const bool hasCrlf = raw.contains("\r\n");
    QByteArray payload = raw;
    if (payload.startsWith("\xEF\xBB\xBF"))
        payload.remove(0, 3);
    QString text = QString::fromUtf8(payload);
    if (hasCrlf)
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("isBinary")] = false;
    res[QStringLiteral("content")] = text;
    res[QStringLiteral("encoding")] = QStringLiteral("UTF-8");
    res[QStringLiteral("eol")] = hasCrlf ? QStringLiteral("CRLF") : QStringLiteral("LF");
    res[QStringLiteral("lineCount")] = text.isEmpty() ? 1 : text.count(QLatin1Char('\n')) + 1;
    return res;
}

QVariantMap ProjectManager::saveFile(const QString &filePath, const QString &content) const
{
    QVariantMap res;
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("保存失败：%1").arg(file.errorString());
        return res;
    }

    const QByteArray data = content.toUtf8();
    const qint64 written = file.write(data);
    file.close();

    if (written != data.size()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("写入文件不完整");
        return res;
    }

    const QFileInfo savedInfo(filePath);
    const QString absPath = savedInfo.absoluteFilePath();
    m_internalWriteMs.insert(absPath, QDateTime::currentMSecsSinceEpoch());
    FileStamp st;
    st.exists = savedInfo.exists() && savedInfo.isFile();
    st.mtimeMs = st.exists ? savedInfo.lastModified().toMSecsSinceEpoch() : -1;
    st.size = st.exists ? savedInfo.size() : -1;
    m_openFileStamps.insert(absPath, st);

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("sizeText")] = formatFileSize(data.size());
    return res;
}

QVariantMap ProjectManager::createFile(const QString &parentDir, const QString &fileName)
{
    QVariantMap res;
    const QString trimmed = fileName.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("文件名不能为空，且不能包含路径分隔符。");
        return res;
    }

    const QString targetDir = parentDir.isEmpty() ? m_rootPath : parentDir;
    QDir dir(targetDir);
    if (!dir.exists()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("目标目录不存在。");
        return res;
    }

    const QString fullPath = dir.filePath(trimmed);
    if (QFileInfo::exists(fullPath)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("同名文件或文件夹已存在：%1").arg(trimmed);
        return res;
    }

    QFile file(fullPath);
    if (!file.open(QIODevice::WriteOnly)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("创建文件失败：%1").arg(file.errorString());
        return res;
    }
    file.close();

    if (targetDir != m_rootPath)
        m_expandedDirs.insert(QFileInfo(targetDir).absoluteFilePath());
    markInternalTreeMutation();
    rebuildTree();
    syncWatchedDirectories();

    QDir rootDir(m_rootPath);
    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("name")] = trimmed;
    res[QStringLiteral("path")] = QFileInfo(fullPath).absoluteFilePath();
    res[QStringLiteral("relativePath")] = rootDir.relativeFilePath(fullPath);
    return res;
}

QVariantMap ProjectManager::createFolder(const QString &parentDir, const QString &folderName)
{
    QVariantMap res;
    const QString trimmed = folderName.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("文件夹名称不能为空，且不能包含路径分隔符。");
        return res;
    }

    const QString targetDir = parentDir.isEmpty() ? m_rootPath : parentDir;
    QDir dir(targetDir);
    if (!dir.exists()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("目标目录不存在。");
        return res;
    }

    const QString fullPath = dir.filePath(trimmed);
    if (QFileInfo::exists(fullPath)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("同名文件或文件夹已存在：%1").arg(trimmed);
        return res;
    }

    if (!dir.mkdir(trimmed)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("创建文件夹失败：%1").arg(trimmed);
        return res;
    }

    if (targetDir != m_rootPath)
        m_expandedDirs.insert(QFileInfo(targetDir).absoluteFilePath());
    markInternalTreeMutation();
    rebuildTree();
    syncWatchedDirectories();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("path")] = QFileInfo(fullPath).absoluteFilePath();
    return res;
}

QVariantMap ProjectManager::renameEntry(const QString &oldPath, const QString &newName)
{
    QVariantMap res;
    const QString trimmed = newName.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("新名称不能为空，且不能包含路径分隔符。");
        return res;
    }

    QFileInfo oldInfo(oldPath);
    if (!oldInfo.exists()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("原路径不存在。");
        return res;
    }

    const QString newPath = oldInfo.dir().filePath(trimmed);
    if (newPath == oldInfo.absoluteFilePath()) {
        res[QStringLiteral("ok")] = true;
        res[QStringLiteral("oldPath")] = oldInfo.absoluteFilePath();
        res[QStringLiteral("newPath")] = newPath;
        res[QStringLiteral("newName")] = trimmed;
        res[QStringLiteral("newRelativePath")] = QDir(m_rootPath).relativeFilePath(newPath);
        return res;
    }

    if (QFileInfo::exists(newPath)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("目标名称已存在：%1").arg(trimmed);
        return res;
    }

    const QString absOld = oldInfo.absoluteFilePath();
    bool ok = false;
    if (oldInfo.isDir()) {
        ok = QDir().rename(absOld, newPath);
    } else {
        ok = QFile::rename(absOld, newPath);
    }

    if (!ok) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("重命名失败，请检查权限或文件占用情况。");
        return res;
    }

    // Update expanded directory cache if a directory was renamed
    if (oldInfo.isDir()) {
        QSet<QString> updated;
        const QString oldPrefix = absOld + QLatin1Char('/');
        for (const QString &dirPath : std::as_const(m_expandedDirs)) {
            if (dirPath == absOld) {
                updated.insert(newPath);
            } else if (dirPath.startsWith(oldPrefix)) {
                updated.insert(newPath + dirPath.mid(absOld.length()));
            } else {
                updated.insert(dirPath);
            }
        }
        m_expandedDirs = updated;
    }

    markInternalTreeMutation();
    rebuildTree();
    syncWatchedDirectories();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("isDir")] = oldInfo.isDir();
    res[QStringLiteral("oldPath")] = absOld;
    res[QStringLiteral("newPath")] = newPath;
    res[QStringLiteral("newName")] = trimmed;
    res[QStringLiteral("newRelativePath")] = QDir(m_rootPath).relativeFilePath(newPath);
    return res;
}

QVariantMap ProjectManager::deleteEntry(const QString &targetPath)
{
    QVariantMap res;
    QFileInfo info(targetPath);
    if (!info.exists()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("目标不存在。");
        return res;
    }

    const QString absPath = info.absoluteFilePath();
    if (absPath == m_rootPath) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("不能直接删除项目根目录。");
        return res;
    }

    QString pathInTrash;
    bool ok = QFile::moveToTrash(absPath, &pathInTrash);
    if (!ok) {
        // Fallback if trash is unavailable on the volume
        ok = info.isDir() ? QDir(absPath).removeRecursively() : QFile::remove(absPath);
    }

    if (!ok) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("删除失败，请检查文件权限。");
        return res;
    }

    if (info.isDir()) {
        const QString prefix = absPath + QLatin1Char('/');
        for (auto it = m_expandedDirs.begin(); it != m_expandedDirs.end();) {
            if (*it == absPath || it->startsWith(prefix))
                it = m_expandedDirs.erase(it);
            else
                ++it;
        }
    }

    markInternalTreeMutation();
    rebuildTree();
    syncWatchedDirectories();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("isDir")] = info.isDir();
    res[QStringLiteral("deletedPath")] = absPath;
    return res;
}

void ProjectManager::copyToClipboard(const QString &text) const
{
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(text);
}

void ProjectManager::revealInFinder(const QString &targetPath) const
{
    if (targetPath.isEmpty())
        return;
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), targetPath});
}

void ProjectManager::openInTerminal(const QString &targetPath) const
{
    QString dirPath = targetPath.isEmpty() ? m_rootPath : targetPath;
    QFileInfo info(dirPath);
    if (info.isFile())
        dirPath = info.absolutePath();
    if (dirPath.isEmpty() || !QDir(dirPath).exists())
        return;
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-a"), QStringLiteral("Terminal"), dirPath});
}

QString ProjectManager::parentDirectory(const QString &path) const
{
    if (path.isEmpty())
        return m_rootPath;
    QFileInfo info(path);
    return info.isDir() ? info.absoluteFilePath() : info.absolutePath();
}

QVariantMap ProjectManager::searchProject(const QString &query,
                                          const QString &mode,
                                          bool caseSensitive,
                                          bool wholeWord,
                                          bool useRegex) const
{
    QVariantMap res;
    QVariantList fileMatches;
    QVariantList contentMatches;
    int matchedFileCount = 0;
    bool truncated = false;

    if (m_rootPath.isEmpty() || !QDir(m_rootPath).exists()) {
        res[QStringLiteral("fileMatches")] = fileMatches;
        res[QStringLiteral("contentMatches")] = contentMatches;
        res[QStringLiteral("matchedFileCount")] = 0;
        res[QStringLiteral("truncated")] = false;
        return res;
    }

    const QString trimmedQuery = query.trimmed();
    const bool wantFiles = (mode != QStringLiteral("content"));
    const bool wantContent = (mode != QStringLiteral("files")) && !trimmedQuery.isEmpty();

    QRegularExpression regex;
    if (!trimmedQuery.isEmpty() && (useRegex || wholeWord)) {
        QString pattern = useRegex ? trimmedQuery : QRegularExpression::escape(trimmedQuery);
        if (wholeWord)
            pattern = QStringLiteral("\\b(?:") + pattern + QStringLiteral(")\\b");
        QRegularExpression::PatternOptions opts = caseSensitive
            ? QRegularExpression::NoPatternOption
            : QRegularExpression::CaseInsensitiveOption;
        regex = QRegularExpression(pattern, opts);
        if (!regex.isValid()) {
            res[QStringLiteral("fileMatches")] = fileMatches;
            res[QStringLiteral("contentMatches")] = contentMatches;
            res[QStringLiteral("matchedFileCount")] = 0;
            res[QStringLiteral("truncated")] = false;
            res[QStringLiteral("error")] = QStringLiteral("正则表达式语法错误：%1").arg(regex.errorString());
            return res;
        }
    }

    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const QDir rootDir(m_rootPath);
    constexpr int kMaxFileMatches = 150;
    constexpr int kMaxContentMatches = 400;
    constexpr qint64 kMaxSearchFileBytes = 1024 * 1024; // 1 MB

    auto isSkippedRelPath = [](const QString &relPath) -> bool {
        const QStringList parts = relPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        for (int i = 0; i < parts.size(); ++i) {
            const QString &seg = parts.at(i);
            if (seg == QStringLiteral(".git")
                || seg == QStringLiteral(".DS_Store")
                || seg == QStringLiteral(".qtcreator")
                || seg == QStringLiteral("CMakeFiles")) {
                return true;
            }
            // Skip build output directories (not the filename itself)
            if (i < parts.size() - 1 && (seg == QStringLiteral("build") || seg.startsWith(QStringLiteral("cmake-build-")))) {
                return true;
            }
        }
        return false;
    };

    auto isBinaryExt = [](const QString &lowerName) -> bool {
        static const QStringList kBinExts = {
            QStringLiteral(".elf"), QStringLiteral(".bin"), QStringLiteral(".hex"),
            QStringLiteral(".axf"), QStringLiteral(".out"), QStringLiteral(".o"),
            QStringLiteral(".obj"), QStringLiteral(".a"),   QStringLiteral(".lib"),
            QStringLiteral(".so"),  QStringLiteral(".dylib"), QStringLiteral(".dll"),
            QStringLiteral(".png"), QStringLiteral(".jpg"), QStringLiteral(".jpeg"),
            QStringLiteral(".gif"), QStringLiteral(".icns"), QStringLiteral(".ico"),
            QStringLiteral(".pdf"), QStringLiteral(".zip"), QStringLiteral(".gz"),
            QStringLiteral(".tar"), QStringLiteral(".map")
        };
        for (const QString &ext : kBinExts) {
            if (lowerName.endsWith(ext))
                return true;
        }
        return false;
    };

    struct RankedFile {
        int score = 0;
        QVariantMap item;
    };
    QVector<RankedFile> rankedFiles;

    QDirIterator it(m_rootPath, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString absPath = it.next();
        const QString relPath = rootDir.relativeFilePath(absPath);
        if (isSkippedRelPath(relPath))
            continue;

        const QFileInfo info = it.fileInfo();
        const QString fileName = info.fileName();
        const QString parentRel = QFileInfo(relPath).path();
        const QString displayParent = (parentRel == QStringLiteral(".")) ? QString() : parentRel;

        // 1) File name / path matching
        if (wantFiles && rankedFiles.size() < kMaxFileMatches * 2) {
            bool matched = false;
            int score = 2;
            if (trimmedQuery.isEmpty()) {
                matched = true;
                score = 1;
            } else if (useRegex || wholeWord) {
                if (regex.match(fileName).hasMatch()) {
                    matched = true;
                    score = 0;
                } else if (regex.match(relPath).hasMatch()) {
                    matched = true;
                    score = 1;
                }
            } else {
                const int nameIdx = fileName.indexOf(trimmedQuery, 0, cs);
                if (nameIdx >= 0) {
                    matched = true;
                    score = (nameIdx == 0) ? 0 : 1;
                } else if (relPath.indexOf(trimmedQuery, 0, cs) >= 0) {
                    matched = true;
                    score = 2;
                }
            }

            if (matched) {
                QVariantMap fItem;
                fItem[QStringLiteral("name")] = fileName;
                fItem[QStringLiteral("path")] = absPath;
                fItem[QStringLiteral("relativePath")] = relPath;
                fItem[QStringLiteral("parentDir")] = displayParent;
                rankedFiles.append({score, fItem});
            }
        }

        // 2) File content matching
        if (wantContent && contentMatches.size() < kMaxContentMatches) {
            if (info.size() <= 0 || info.size() > kMaxSearchFileBytes)
                continue;
            if (isBinaryExt(fileName.toLower()))
                continue;

            QFile f(absPath);
            if (!f.open(QIODevice::ReadOnly))
                continue;
            const QByteArray raw = f.readAll();
            f.close();

            // Quick NUL-byte check for binary files
            const int probeLen = qMin(raw.size(), 2048);
            bool isBin = false;
            for (int i = 0; i < probeLen; ++i) {
                if (raw.at(i) == '\0') {
                    isBin = true;
                    break;
                }
            }
            if (isBin)
                continue;

            const QString text = QString::fromUtf8(raw);
            // Fast pre-check when not using regex
            if (!useRegex && !wholeWord && !text.contains(trimmedQuery, cs))
                continue;

            const QStringList lines = text.split(QLatin1Char('\n'));
            bool fileHadMatch = false;
            for (int lineIdx = 0; lineIdx < lines.size(); ++lineIdx) {
                QString lineStr = lines.at(lineIdx);
                if (lineStr.endsWith(QLatin1Char('\r')))
                    lineStr.chop(1);

                int col = -1;
                if (useRegex || wholeWord) {
                    const QRegularExpressionMatch m = regex.match(lineStr);
                    if (m.hasMatch())
                        col = m.capturedStart();
                } else {
                    col = lineStr.indexOf(trimmedQuery, 0, cs);
                }

                if (col >= 0) {
                    if (!fileHadMatch) {
                        fileHadMatch = true;
                        matchedFileCount++;
                    }
                    QString preview = lineStr.trimmed();
                    if (preview.length() > 140)
                        preview = preview.left(140) + QStringLiteral("…");

                    QVariantMap cItem;
                    cItem[QStringLiteral("name")] = fileName;
                    cItem[QStringLiteral("path")] = absPath;
                    cItem[QStringLiteral("relativePath")] = relPath;
                    cItem[QStringLiteral("parentDir")] = displayParent;
                    cItem[QStringLiteral("line")] = lineIdx + 1;
                    cItem[QStringLiteral("column")] = col + 1;
                    cItem[QStringLiteral("preview")] = preview;
                    contentMatches.append(cItem);

                    if (contentMatches.size() >= kMaxContentMatches) {
                        truncated = true;
                        break;
                    }
                }
            }
        }
    }

    std::sort(rankedFiles.begin(), rankedFiles.end(), [](const RankedFile &a, const RankedFile &b) {
        if (a.score != b.score)
            return a.score < b.score;
        return QString::compare(a.item.value(QStringLiteral("relativePath")).toString(),
                                b.item.value(QStringLiteral("relativePath")).toString(),
                                Qt::CaseInsensitive) < 0;
    });

    if (rankedFiles.size() > kMaxFileMatches) {
        truncated = true;
        rankedFiles.resize(kMaxFileMatches);
    }
    for (const RankedFile &rf : rankedFiles)
        fileMatches.append(rf.item);

    res[QStringLiteral("fileMatches")] = fileMatches;
    res[QStringLiteral("contentMatches")] = contentMatches;
    res[QStringLiteral("matchedFileCount")] = matchedFileCount;
    res[QStringLiteral("truncated")] = truncated;
    return res;
}

namespace {

bool isOfficialStDriverFolder(const QString &name)
{
    if (name.compare(QStringLiteral("CMSIS"), Qt::CaseInsensitive) == 0)
        return true;
    static const QRegularExpression halRe(QStringLiteral("^STM32[A-Za-z0-9]+_HAL_Driver$"),
                                          QRegularExpression::CaseInsensitiveOption);
    return halRe.match(name).hasMatch();
}

QString sanitizeRelativeSubPath(const QString &raw)
{
    QString s = raw.trimmed();
    s.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (s.startsWith(QLatin1Char('/')))
        s.remove(0, 1);
    while (s.endsWith(QLatin1Char('/')))
        s.chop(1);
    const QStringList parts = s.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList clean;
    for (const QString &part : parts) {
        if (part == QStringLiteral(".") || part == QStringLiteral(".."))
            return {};
        clean.append(part);
    }
    return clean.join(QLatin1Char('/'));
}

QString toHeaderGuard(const QString &baseName)
{
    QString guard;
    for (const QChar ch : baseName) {
        if (ch.isLetterOrNumber())
            guard.append(ch.toUpper());
        else
            guard.append(QLatin1Char('_'));
    }
    if (guard.isEmpty())
        guard = QStringLiteral("DRIVER");
    return QStringLiteral("__") + guard + QStringLiteral("_H");
}

QString toFunctionPrefix(const QString &baseName)
{
    QString prefix;
    for (const QChar ch : baseName) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_'))
            prefix.append(ch.toUpper());
        else
            prefix.append(QLatin1Char('_'));
    }
    if (prefix.isEmpty() || prefix.at(0).isDigit())
        prefix.prepend(QStringLiteral("DRV_"));
    return prefix;
}

struct CMakeBlockSpan {
    bool found = false;
    int openParen = -1;
    int closeParen = -1;
};

int findMatchingCloseParen(const QString &text, int openParen)
{
    int depth = 1;
    bool inQuotes = false;
    bool inComment = false;
    for (int i = openParen + 1; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inComment) {
            if (c == QLatin1Char('\n'))
                inComment = false;
            continue;
        }
        if (inQuotes) {
            if (c == QLatin1Char('\\') && i + 1 < text.size()) {
                ++i;
                continue;
            }
            if (c == QLatin1Char('"'))
                inQuotes = false;
            continue;
        }
        if (c == QLatin1Char('#')) {
            inComment = true;
            continue;
        }
        if (c == QLatin1Char('"')) {
            inQuotes = true;
            continue;
        }
        if (c == QLatin1Char('(')) {
            ++depth;
        } else if (c == QLatin1Char(')')) {
            --depth;
            if (depth == 0)
                return i;
        }
    }
    return -1;
}

CMakeBlockSpan findCMakeCommandBlock(const QString &text, const QRegularExpression &headerRe)
{
    CMakeBlockSpan span;
    QRegularExpressionMatchIterator it = headerRe.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const int matchStart = m.capturedStart();
        // Verify this match is not inside a comment on its line
        const int lineStart = text.lastIndexOf(QLatin1Char('\n'), matchStart) + 1;
        const QString prefix = text.mid(lineStart, matchStart - lineStart);
        if (prefix.contains(QLatin1Char('#')))
            continue;
        const int openParen = text.indexOf(QLatin1Char('('), matchStart);
        if (openParen < 0)
            continue;
        const int closeParen = findMatchingCloseParen(text, openParen);
        if (closeParen < 0)
            continue;
        span.found = true;
        span.openParen = openParen;
        span.closeParen = closeParen;
        return span;
    }
    return span;
}

bool cmakeBlockContainsEntry(const QString &text, const CMakeBlockSpan &span, const QString &entry)
{
    if (!span.found)
        return false;
    const QString inner = text.mid(span.openParen + 1, span.closeParen - span.openParen - 1);
    const QStringList lines = inner.split(QLatin1Char('\n'));
    static const QRegularExpression wsRe(QStringLiteral("\\s+"));
    for (QString line : lines) {
        const int hashIdx = line.indexOf(QLatin1Char('#'));
        if (hashIdx >= 0)
            line.truncate(hashIdx);
        const QStringList tokens = line.split(wsRe, Qt::SkipEmptyParts);
        for (QString tok : tokens) {
            if (tok.size() >= 2 && tok.startsWith(QLatin1Char('"')) && tok.endsWith(QLatin1Char('"')))
                tok = tok.mid(1, tok.size() - 2);
            tok.replace(QStringLiteral("${CMAKE_CURRENT_SOURCE_DIR}/"), QString());
            tok.replace(QStringLiteral("${CMAKE_SOURCE_DIR}/"), QString());
            if (tok.startsWith(QStringLiteral("./")))
                tok.remove(0, 2);
            if (tok == entry)
                return true;
        }
    }
    return false;
}

bool insertIntoCMakeBlock(QString &text, const CMakeBlockSpan &span, const QString &entry, const QString &eol)
{
    if (!span.found)
        return false;
    if (cmakeBlockContainsEntry(text, span, entry))
        return false;

    const QString inner = text.mid(span.openParen + 1, span.closeParen - span.openParen - 1);
    if (inner.contains(QLatin1Char('\n'))) {
        // Detect indentation from existing lines inside the block
        QString indent = QStringLiteral("    ");
        const QStringList lines = inner.split(QLatin1Char('\n'));
        for (int i = lines.size() - 1; i >= 1; --i) {
            QString ln = lines.at(i);
            if (ln.endsWith(QLatin1Char('\r')))
                ln.chop(1);
            if (!ln.trimmed().isEmpty()) {
                int spaces = 0;
                while (spaces < ln.size() && (ln.at(spaces) == QLatin1Char(' ') || ln.at(spaces) == QLatin1Char('\t')))
                    ++spaces;
                if (spaces > 0)
                    indent = ln.left(spaces);
                break;
            }
        }

        const int closeLineStart = text.lastIndexOf(QLatin1Char('\n'), span.closeParen) + 1;
        const QString beforeClose = text.mid(closeLineStart, span.closeParen - closeLineStart);
        if (beforeClose.trimmed().isEmpty()) {
            text.insert(closeLineStart, indent + entry + eol);
        } else {
            text.insert(span.closeParen, eol + indent + entry);
        }
    } else {
        text.insert(span.closeParen, QLatin1Char(' ') + entry);
    }
    return true;
}

QString extractCMakeTargetName(const QString &text)
{
    static const QRegularExpression exeRe(
        QStringLiteral("(?m)^[ \\t]*add_executable\\s*\\(\\s*([^\\s\\)#]+)"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = exeRe.match(text);
    if (m.hasMatch())
        return m.captured(1);
    return QStringLiteral("${CMAKE_PROJECT_NAME}");
}

} // namespace

QVariantList ProjectManager::listDriversDirectories() const
{
    QVariantList result;
    if (m_rootPath.isEmpty())
        return result;

    const QDir rootDir(m_rootPath);
    const QString driversAbs = rootDir.filePath(QStringLiteral("Drivers"));
    const bool driversExists = QDir(driversAbs).exists();

    QVariantMap rootItem;
    rootItem[QStringLiteral("name")] = QStringLiteral("Drivers");
    rootItem[QStringLiteral("relativePath")] = QStringLiteral("Drivers");
    rootItem[QStringLiteral("path")] = driversAbs;
    rootItem[QStringLiteral("depth")] = 0;
    rootItem[QStringLiteral("exists")] = driversExists;
    rootItem[QStringLiteral("isSystem")] = false;
    result.append(rootItem);

    if (!driversExists)
        return result;

    QVariantList userItems;
    QVariantList systemItems;

    std::function<void(const QString &, int)> scanDir = [&](const QString &absDir, int depth) {
        if (depth > 4)
            return;
        QDir dir(absDir);
        QFileInfoList dirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::NoSort);
        std::sort(dirs.begin(), dirs.end(), [](const QFileInfo &a, const QFileInfo &b) {
            return QString::compare(a.fileName(), b.fileName(), Qt::CaseInsensitive) < 0;
        });

        for (const QFileInfo &info : dirs) {
            const QString name = info.fileName();
            if (name == QStringLiteral(".git") || name == QStringLiteral("build") || name == QStringLiteral("CMakeFiles"))
                continue;

            const bool isSys = (depth == 1 && isOfficialStDriverFolder(name));
            QVariantMap item;
            item[QStringLiteral("name")] = name;
            item[QStringLiteral("relativePath")] = rootDir.relativeFilePath(info.absoluteFilePath());
            item[QStringLiteral("path")] = info.absoluteFilePath();
            item[QStringLiteral("depth")] = depth;
            item[QStringLiteral("exists")] = true;
            item[QStringLiteral("isSystem")] = isSys;

            if (isSys) {
                systemItems.append(item);
            } else {
                userItems.append(item);
                scanDir(info.absoluteFilePath(), depth + 1);
            }
        }
    };

    scanDir(driversAbs, 1);

    for (const QVariant &v : userItems)
        result.append(v);
    for (const QVariant &v : systemItems)
        result.append(v);

    return result;
}

QVariantMap ProjectManager::createDriverDirectory(const QString &parentRelPath, const QString &folderName)
{
    QVariantMap res;
    if (m_rootPath.isEmpty()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("请先打开项目目录。");
        return res;
    }

    const QString cleanFolder = sanitizeRelativeSubPath(folderName);
    if (cleanFolder.isEmpty()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("请输入有效的目录名称（如 DHT11）。");
        return res;
    }

    static const QRegularExpression invalidCharsRe(QStringLiteral("[:*?\"<>|]"));
    if (invalidCharsRe.match(cleanFolder).hasMatch()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("目录名称包含非法字符。");
        return res;
    }

    QString cleanParent = sanitizeRelativeSubPath(parentRelPath);
    if (cleanParent.isEmpty())
        cleanParent = QStringLiteral("Drivers");

    const QString relPath = cleanParent + QLatin1Char('/') + cleanFolder;
    const QDir rootDir(m_rootPath);
    const QString fullPath = rootDir.filePath(relPath);

    if (QFileInfo::exists(fullPath)) {
        if (QFileInfo(fullPath).isDir()) {
            res[QStringLiteral("ok")] = true;
            res[QStringLiteral("alreadyExisted")] = true;
            res[QStringLiteral("name")] = QFileInfo(fullPath).fileName();
            res[QStringLiteral("relativePath")] = relPath;
            res[QStringLiteral("path")] = QFileInfo(fullPath).absoluteFilePath();
            return res;
        }
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("同名文件已存在：%1").arg(relPath);
        return res;
    }

    if (!rootDir.mkpath(relPath)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("创建目录失败：%1").arg(relPath);
        return res;
    }

    // Expand Drivers and parent path in the tree view
    const QString driversAbs = QFileInfo(rootDir.filePath(QStringLiteral("Drivers"))).absoluteFilePath();
    m_expandedDirs.insert(driversAbs);
    const QString parentAbs = QFileInfo(rootDir.filePath(cleanParent)).absoluteFilePath();
    m_expandedDirs.insert(parentAbs);
    markInternalTreeMutation();
    rebuildTree();
    syncWatchedDirectories();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("alreadyExisted")] = false;
    res[QStringLiteral("name")] = QFileInfo(fullPath).fileName();
    res[QStringLiteral("relativePath")] = relPath;
    res[QStringLiteral("path")] = QFileInfo(fullPath).absoluteFilePath();
    return res;
}

QVariantMap ProjectManager::createDriver(const QString &rawFileName,
                                         bool createHeader,
                                         const QString &targetDirRelPath,
                                         bool updateCMake)
{
    QVariantMap res;
    if (m_rootPath.isEmpty()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("请先打开项目目录。");
        return res;
    }

    const QString trimmed = rawFileName.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("请输入有效的驱动文件名（例如 dht11 或 dht11.c）。");
        return res;
    }

    static const QRegularExpression invalidFileRe(QStringLiteral("[:*?\"<>|]"));
    if (invalidFileRe.match(trimmed).hasMatch()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("文件名包含非法字符。");
        return res;
    }

    QString baseName = trimmed;
    QString sourceFileName;
    const QString lower = trimmed.toLower();
    if (lower.endsWith(QStringLiteral(".c"))) {
        baseName = trimmed.chopped(2);
        sourceFileName = trimmed;
    } else if (lower.endsWith(QStringLiteral(".cpp"))) {
        baseName = trimmed.chopped(4);
        sourceFileName = trimmed;
    } else if (lower.endsWith(QStringLiteral(".cc"))) {
        baseName = trimmed.chopped(3);
        sourceFileName = trimmed;
    } else if (lower.endsWith(QStringLiteral(".h"))) {
        baseName = trimmed.chopped(2);
        sourceFileName = baseName + QStringLiteral(".c");
    } else {
        sourceFileName = baseName + QStringLiteral(".c");
    }

    if (baseName.isEmpty() || baseName == QStringLiteral(".") || baseName == QStringLiteral("..")) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("请输入有效的驱动名称（例如 dht11）。");
        return res;
    }

    const QString headerFileName = baseName + QStringLiteral(".h");

    QString cleanTargetRel = sanitizeRelativeSubPath(targetDirRelPath);
    if (cleanTargetRel.isEmpty())
        cleanTargetRel = QStringLiteral("Drivers");

    const QDir rootDir(m_rootPath);
    if (!rootDir.exists(cleanTargetRel) && !rootDir.mkpath(cleanTargetRel)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("无法创建目标目录：%1").arg(cleanTargetRel);
        return res;
    }

    const QString targetDirAbs = QFileInfo(rootDir.filePath(cleanTargetRel)).absoluteFilePath();
    const QDir targetDir(targetDirAbs);

    const QString sourceAbs = targetDir.filePath(sourceFileName);
    const QString headerAbs = targetDir.filePath(headerFileName);
    const QString sourceRel = cleanTargetRel + QLatin1Char('/') + sourceFileName;
    const QString headerRel = cleanTargetRel + QLatin1Char('/') + headerFileName;

    if (QFileInfo::exists(sourceAbs)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("源文件已存在：%1").arg(sourceRel);
        return res;
    }
    if (createHeader && QFileInfo::exists(headerAbs)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("头文件已存在：%1").arg(headerRel);
        return res;
    }

    const QString guard = toHeaderGuard(baseName);
    const QString fnPrefix = toFunctionPrefix(baseName);

    // 1. Create .h header if requested
    if (createHeader) {
        QFile hFile(headerAbs);
        if (!hFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            res[QStringLiteral("ok")] = false;
            res[QStringLiteral("error")] = QStringLiteral("创建头文件失败：%1").arg(hFile.errorString());
            return res;
        }
        const QString hContent = QStringLiteral(
            "#ifndef %1\n"
            "#define %1\n"
            "\n"
            "#ifdef __cplusplus\n"
            "extern \"C\" {\n"
            "#endif\n"
            "\n"
            "#include <stdint.h>\n"
            "\n"
            "void %2_Init(void);\n"
            "\n"
            "#ifdef __cplusplus\n"
            "}\n"
            "#endif\n"
            "\n"
            "#endif /* %1 */\n"
        ).arg(guard, fnPrefix);
        hFile.write(hContent.toUtf8());
        hFile.close();
    }

    // 2. Create .c source file
    {
        QFile cFile(sourceAbs);
        if (!cFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            res[QStringLiteral("ok")] = false;
            res[QStringLiteral("error")] = QStringLiteral("创建源文件失败：%1").arg(cFile.errorString());
            return res;
        }
        QString cContent;
        if (createHeader) {
            cContent = QStringLiteral(
                "#include \"%1\"\n"
                "\n"
                "void %2_Init(void)\n"
                "{\n"
                "    /* TODO: implement %3 initialization */\n"
                "}\n"
            ).arg(headerFileName, fnPrefix, baseName);
        } else {
            cContent = QStringLiteral(
                "#include <stdint.h>\n"
                "\n"
                "void %1_Init(void)\n"
                "{\n"
                "    /* TODO: implement %2 initialization */\n"
                "}\n"
            ).arg(fnPrefix, baseName);
        }
        cFile.write(cContent.toUtf8());
        cFile.close();
    }

    // 3. Automatically update root CMakeLists.txt
    bool cmakeUpdated = false;
    bool addedSourceToCMake = false;
    bool addedIncludeToCMake = false;
    QString cmakeWarning;
    const QString cmakePath = rootDir.filePath(QStringLiteral("CMakeLists.txt"));

    if (updateCMake) {
        QFile cmakeFile(cmakePath);
        if (!cmakeFile.exists()) {
            cmakeWarning = QStringLiteral("项目根目录未找到 CMakeLists.txt，已跳过自动同步。");
        } else if (!cmakeFile.open(QIODevice::ReadOnly)) {
            cmakeWarning = QStringLiteral("无法读取 CMakeLists.txt：%1").arg(cmakeFile.errorString());
        } else {
            const QByteArray raw = cmakeFile.readAll();
            cmakeFile.close();

            const bool hasCrlf = raw.contains("\r\n");
            const QString eol = hasCrlf ? QStringLiteral("\r\n") : QStringLiteral("\n");
            QString text = QString::fromUtf8(raw);

            // 3a. Insert include directory (e.g. Drivers/DHT11)
            static const QRegularExpression targetIncRe(
                QStringLiteral("(?m)^[ \\t]*target_include_directories\\s*\\("),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression incDirsRe(
                QStringLiteral("(?m)^[ \\t]*include_directories\\s*\\("),
                QRegularExpression::CaseInsensitiveOption);

            CMakeBlockSpan incSpan = findCMakeCommandBlock(text, targetIncRe);
            if (!incSpan.found)
                incSpan = findCMakeCommandBlock(text, incDirsRe);

            if (incSpan.found) {
                addedIncludeToCMake = insertIntoCMakeBlock(text, incSpan, cleanTargetRel, eol);
            } else {
                const QString targetName = extractCMakeTargetName(text);
                if (!text.endsWith(QLatin1Char('\n')))
                    text.append(eol);
                text.append(eol);
                text.append(QStringLiteral("target_include_directories(") + targetName + QStringLiteral(" PRIVATE") + eol);
                text.append(QStringLiteral("    ") + cleanTargetRel + eol);
                text.append(QStringLiteral(")") + eol);
                addedIncludeToCMake = true;
            }

            // 3b. Insert source file (e.g. Drivers/DHT11/dht11.c)
            static const QRegularExpression targetSrcRe(
                QStringLiteral("(?m)^[ \\t]*target_sources\\s*\\("),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression globUserSrcRe(
                QStringLiteral("(?m)^[ \\t]*file\\s*\\(\\s*GLOB(?:_RECURSE)?\\s+USER_SOURCES\\b"),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression globGenericSrcRe(
                QStringLiteral("(?m)^[ \\t]*file\\s*\\(\\s*GLOB(?:_RECURSE)?\\s+(?:APP_SOURCES|DRIVER_SOURCES|C_SOURCES|SOURCES)\\b"),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression setSrcRe(
                QStringLiteral("(?m)^[ \\t]*set\\s*\\(\\s*(?:USER_SOURCES|APP_SOURCES|DRIVER_SOURCES|C_SOURCES|SOURCES)\\b"),
                QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression addExeRe(
                QStringLiteral("(?m)^[ \\t]*add_executable\\s*\\("),
                QRegularExpression::CaseInsensitiveOption);

            CMakeBlockSpan srcSpan = findCMakeCommandBlock(text, targetSrcRe);
            if (!srcSpan.found)
                srcSpan = findCMakeCommandBlock(text, globUserSrcRe);
            if (!srcSpan.found)
                srcSpan = findCMakeCommandBlock(text, globGenericSrcRe);
            if (!srcSpan.found)
                srcSpan = findCMakeCommandBlock(text, setSrcRe);
            if (!srcSpan.found)
                srcSpan = findCMakeCommandBlock(text, addExeRe);

            if (srcSpan.found) {
                addedSourceToCMake = insertIntoCMakeBlock(text, srcSpan, sourceRel, eol);
            } else {
                const QString targetName = extractCMakeTargetName(text);
                if (!text.endsWith(QLatin1Char('\n')))
                    text.append(eol);
                text.append(eol);
                text.append(QStringLiteral("target_sources(") + targetName + QStringLiteral(" PRIVATE") + eol);
                text.append(QStringLiteral("    ") + sourceRel + eol);
                text.append(QStringLiteral(")") + eol);
                addedSourceToCMake = true;
            }

            if (addedIncludeToCMake || addedSourceToCMake) {
                QFile outFile(cmakePath);
                if (outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    outFile.write(text.toUtf8());
                    outFile.close();
                    cmakeUpdated = true;
                    recordOpenFileStamp(QFileInfo(cmakePath).absoluteFilePath(), true);
                } else {
                    cmakeWarning = QStringLiteral("写入 CMakeLists.txt 失败：%1").arg(outFile.errorString());
                }
            }
        }
    }

    // Expand every ancestor folder from Drivers down to targetDir in the project tree
    const QStringList segs = cleanTargetRel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString accum;
    for (const QString &seg : segs) {
        accum = accum.isEmpty() ? seg : (accum + QLatin1Char('/') + seg);
        m_expandedDirs.insert(QFileInfo(rootDir.filePath(accum)).absoluteFilePath());
    }
    markInternalTreeMutation();
    rebuildTree();
    syncWatchedDirectories();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("sourceName")] = sourceFileName;
    res[QStringLiteral("sourcePath")] = QFileInfo(sourceAbs).absoluteFilePath();
    res[QStringLiteral("sourceRelativePath")] = sourceRel;
    res[QStringLiteral("headerCreated")] = createHeader;
    res[QStringLiteral("headerName")] = createHeader ? headerFileName : QString();
    res[QStringLiteral("headerPath")] = createHeader ? QFileInfo(headerAbs).absoluteFilePath() : QString();
    res[QStringLiteral("headerRelativePath")] = createHeader ? headerRel : QString();
    res[QStringLiteral("targetDirRelativePath")] = cleanTargetRel;
    res[QStringLiteral("cmakeUpdated")] = cmakeUpdated;
    res[QStringLiteral("cmakePath")] = QFileInfo(cmakePath).absoluteFilePath();
    res[QStringLiteral("addedSourceToCMake")] = addedSourceToCMake;
    res[QStringLiteral("addedIncludeToCMake")] = addedIncludeToCMake;
    res[QStringLiteral("cmakeWarning")] = cmakeWarning;
    return res;
}

void ProjectManager::markInternalTreeMutation()
{
    m_lastInternalTreeOpMs = QDateTime::currentMSecsSinceEpoch();
}

void ProjectManager::recordOpenFileStamp(const QString &filePath, bool markInternalWrite)
{
    if (filePath.isEmpty())
        return;
    const QFileInfo fi(filePath);
    const QString absPath = fi.absoluteFilePath();
    if (markInternalWrite)
        m_internalWriteMs.insert(absPath, QDateTime::currentMSecsSinceEpoch());
    FileStamp st;
    st.exists = fi.exists() && fi.isFile();
    st.mtimeMs = st.exists ? fi.lastModified().toMSecsSinceEpoch() : -1;
    st.size = st.exists ? fi.size() : -1;
    m_openFileStamps.insert(absPath, st);
}

void ProjectManager::syncWatchedDirectories()
{
    if (m_rootPath.isEmpty() || !QDir(m_rootPath).exists())
        return;

    constexpr int kMaxWatchedDirs = 256;
    QSet<QString> desired;
    desired.insert(m_rootPath);

    auto shouldSkipDirName = [](const QString &name) -> bool {
        return name == QStringLiteral(".git")
            || name == QStringLiteral("build")
            || name.startsWith(QStringLiteral("cmake-build-"))
            || name == QStringLiteral("CMakeFiles")
            || name == QStringLiteral(".qtcreator")
            || name == QStringLiteral("node_modules");
    };

    // Breadth-first scan so top-level & user directories are always prioritized
    QStringList queue;
    queue.append(m_rootPath);
    int head = 0;
    while (head < queue.size() && desired.size() < kMaxWatchedDirs) {
        const QString cur = queue.at(head++);
        QDir dir(cur);
        const QFileInfoList subdirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &sub : subdirs) {
            if (shouldSkipDirName(sub.fileName()))
                continue;
            const QString absSub = sub.absoluteFilePath();
            if (!desired.contains(absSub)) {
                desired.insert(absSub);
                queue.append(absSub);
                if (desired.size() >= kMaxWatchedDirs)
                    break;
            }
        }
    }

    // Always also watch parent directories of currently open files (handles atomic save-and-rename)
    for (const QString &openPath : std::as_const(m_openFilePaths)) {
        const QString parentDir = QFileInfo(openPath).absolutePath();
        if (!parentDir.isEmpty() && QDir(parentDir).exists())
            desired.insert(parentDir);
    }

    const QStringList currentlyWatched = m_fsWatcher.directories();
    QSet<QString> currentSet(currentlyWatched.cbegin(), currentlyWatched.cend());

    QStringList toRemove;
    for (const QString &d : currentlyWatched) {
        if (!desired.contains(d))
            toRemove.append(d);
    }
    if (!toRemove.isEmpty())
        m_fsWatcher.removePaths(toRemove);

    QStringList toAdd;
    for (const QString &d : desired) {
        if (!currentSet.contains(d))
            toAdd.append(d);
    }
    if (!toAdd.isEmpty())
        m_fsWatcher.addPaths(toAdd);

    // Refresh directory mtime snapshot for fast focus-regain diffing
    m_watchedDirMtimes.clear();
    for (const QString &d : desired) {
        const QFileInfo fi(d);
        if (fi.exists())
            m_watchedDirMtimes.insert(d, fi.lastModified().toMSecsSinceEpoch());
    }
}

void ProjectManager::setWatchedOpenFiles(const QStringList &filePaths)
{
    QStringList cleaned;
    QSet<QString> desiredFiles;
    for (const QString &p : filePaths) {
        if (p.isEmpty())
            continue;
        const QString abs = QFileInfo(p).absoluteFilePath();
        if (!desiredFiles.contains(abs)) {
            desiredFiles.insert(abs);
            cleaned.append(abs);
        }
    }

    m_openFilePaths = cleaned;

    // Remove stale stamps for closed tabs, seed stamps for newly opened tabs
    for (auto it = m_openFileStamps.begin(); it != m_openFileStamps.end();) {
        if (!desiredFiles.contains(it.key()))
            it = m_openFileStamps.erase(it);
        else
            ++it;
    }
    for (const QString &abs : std::as_const(m_openFilePaths)) {
        if (!m_openFileStamps.contains(abs))
            recordOpenFileStamp(abs, false);
    }

    // Sync QFileSystemWatcher file watches
    const QStringList currentlyWatched = m_fsWatcher.files();
    QSet<QString> currentSet(currentlyWatched.cbegin(), currentlyWatched.cend());

    QStringList toRemove;
    for (const QString &f : currentlyWatched) {
        if (!desiredFiles.contains(f))
            toRemove.append(f);
    }
    if (!toRemove.isEmpty())
        m_fsWatcher.removePaths(toRemove);

    QStringList toAdd;
    for (const QString &f : std::as_const(m_openFilePaths)) {
        if (!currentSet.contains(f) && QFileInfo::exists(f))
            toAdd.append(f);
    }
    if (!toAdd.isEmpty())
        m_fsWatcher.addPaths(toAdd);

    if (!m_rootPath.isEmpty())
        syncWatchedDirectories();
}

void ProjectManager::handleDirectoryChanged(const QString &dirPath)
{
    if (m_rootPath.isEmpty())
        return;

    m_treeDebounceTimer.start();

    // If any open file lives inside this directory, also check open files (atomic replace editors)
    for (const QString &openPath : std::as_const(m_openFilePaths)) {
        if (QFileInfo(openPath).absolutePath() == dirPath) {
            m_fileDebounceTimer.start();
            break;
        }
    }
}

void ProjectManager::handleFileChanged(const QString &filePath)
{
    Q_UNUSED(filePath)
    if (m_openFilePaths.isEmpty())
        return;
    m_fileDebounceTimer.start();
}

void ProjectManager::checkOpenFilesForExternalChanges()
{
    if (m_openFilePaths.isEmpty())
        return;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const QStringList watchedNow = m_fsWatcher.files();
    QSet<QString> watchedSet(watchedNow.cbegin(), watchedNow.cend());

    const QStringList snapshot = m_openFilePaths;
    for (const QString &absPath : snapshot) {
        QFileInfo fi(absPath);
        fi.refresh();
        const bool existsNow = fi.exists() && fi.isFile();
        const qint64 mtimeNow = existsNow ? fi.lastModified().toMSecsSinceEpoch() : -1;
        const qint64 sizeNow = existsNow ? fi.size() : -1;

        // Re-watch file if atomic replace dropped its inode watch
        if (existsNow && !watchedSet.contains(absPath)) {
            m_fsWatcher.addPath(absPath);
            watchedSet.insert(absPath);
        }

        const FileStamp prev = m_openFileStamps.value(absPath);
        const bool changed = (existsNow != prev.exists)
                             || (existsNow && (mtimeNow != prev.mtimeMs || sizeNow != prev.size));
        if (!changed)
            continue;

        FileStamp updated{existsNow, mtimeNow, sizeNow};
        m_openFileStamps.insert(absPath, updated);

        // Ignore our own very recent write
        const qint64 lastInternal = m_internalWriteMs.value(absPath, 0);
        if (lastInternal > 0 && (now - lastInternal) < 600)
            continue;

        emit externalFileChanged(absPath, existsNow);
    }
}

void ProjectManager::checkExternalChanges()
{
    if (m_rootPath.isEmpty())
        return;

    checkOpenFilesForExternalChanges();

    // Fast check if any watched directory was modified or deleted while window was inactive
    bool treeChanged = false;
    for (auto it = m_watchedDirMtimes.cbegin(); it != m_watchedDirMtimes.cend(); ++it) {
        QFileInfo fi(it.key());
        fi.refresh();
        if (!fi.exists() || fi.lastModified().toMSecsSinceEpoch() != it.value()) {
            treeChanged = true;
            break;
        }
    }

    if (treeChanged) {
        for (auto it = m_expandedDirs.begin(); it != m_expandedDirs.end();) {
            if (!QDir(*it).exists())
                it = m_expandedDirs.erase(it);
            else
                ++it;
        }
        syncWatchedDirectories();
        rebuildTree();
        emit externalTreeChanged();
    }
}
