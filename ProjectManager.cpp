#include "ProjectManager.h"

#include <QClipboard>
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
    rebuildTree();
    recordRecentProject(targetPath);
    emit rootPathChanged();
}

void ProjectManager::closeProject()
{
    if (m_rootPath.isEmpty())
        return;

    beginResetModel();
    m_rootPath.clear();
    m_nodes.clear();
    m_expandedDirs.clear();
    endResetModel();

    emit rootPathChanged();
}

void ProjectManager::refresh()
{
    if (m_rootPath.isEmpty())
        return;
    rebuildTree();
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
    rebuildTree();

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
    rebuildTree();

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

    rebuildTree();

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

    rebuildTree();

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
