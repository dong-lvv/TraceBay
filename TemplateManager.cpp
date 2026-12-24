#include "TemplateManager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

namespace {

bool shouldSkipEntry(const QString &name, bool isDir, bool excludeTemplateManifest)
{
    if (name == QStringLiteral(".DS_Store")
        || name == QStringLiteral("Thumbs.db")
        || name == QStringLiteral(".git")
        || name == QStringLiteral(".qtcreator")) {
        return true;
    }
    if (excludeTemplateManifest && !isDir && name == QStringLiteral("template.json")) {
        return true;
    }
    if (isDir) {
        if (name == QStringLiteral("build")
            || name.startsWith(QStringLiteral("cmake-build-"))
            || name == QStringLiteral("CMakeFiles")) {
            return true;
        }
        return false;
    }
    const QString lower = name.toLower();
    if (lower.endsWith(QStringLiteral(".elf"))
        || lower.endsWith(QStringLiteral(".bin"))
        || lower.endsWith(QStringLiteral(".hex"))
        || lower.endsWith(QStringLiteral(".map"))
        || lower.endsWith(QStringLiteral(".o"))
        || lower.endsWith(QStringLiteral(".obj"))
        || lower.endsWith(QStringLiteral(".d"))) {
        return true;
    }
    return false;
}

} // namespace

TemplateManager::TemplateManager(QObject *parent)
    : QObject(parent)
{
    refresh();
}

QVariantList TemplateManager::templates() const
{
    return m_templates;
}

QStringList TemplateManager::families() const
{
    return m_families;
}

QString TemplateManager::builtInTemplatesDir() const
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).cleanPath(appDir + QStringLiteral("/../Resources/templates")),
        QDir(appDir).filePath(QStringLiteral("templates")),
#ifdef TRACEBAY_BUILTIN_TEMPLATES_DIR
        QStringLiteral(TRACEBAY_BUILTIN_TEMPLATES_DIR),
#endif
        QDir::current().filePath(QStringLiteral("templates"))
    };

    for (const QString &dir : candidates) {
        if (!dir.isEmpty() && QFileInfo::exists(dir) && QFileInfo(dir).isDir()) {
            return QFileInfo(dir).absoluteFilePath();
        }
    }
    return candidates.first();
}

QString TemplateManager::userTemplatesDir() const
{
    QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty())
        docs = QDir::homePath();
    return QDir(docs).filePath(QStringLiteral("TraceBay/Templates"));
}

QString TemplateManager::defaultProjectsDir() const
{
    QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty())
        docs = QDir::homePath();
    return QDir(docs).filePath(QStringLiteral("TraceBayProjects"));
}

QString TemplateManager::normalizePath(const QString &urlOrPath) const
{
    const QString trimmed = urlOrPath.trimmed();
    if (trimmed.isEmpty())
        return {};
    const QUrl url(trimmed);
    if (url.isLocalFile())
        return QDir::cleanPath(url.toLocalFile());
    return QDir::cleanPath(trimmed);
}

void TemplateManager::refresh()
{
    m_entries.clear();
    m_templates.clear();
    m_families.clear();

    const QString builtInDir = builtInTemplatesDir();
    if (QDir(builtInDir).exists()) {
        scanTemplatesDir(builtInDir, true);
    }

    const QString userDir = userTemplatesDir();
    if (QDir(userDir).exists()) {
        scanTemplatesDir(userDir, false);
    }

    // Sort: built-in first, then family, then name
    std::sort(m_entries.begin(), m_entries.end(), [](const TemplateEntry &a, const TemplateEntry &b) {
        if (a.isBuiltIn != b.isBuiltIn)
            return a.isBuiltIn > b.isBuiltIn;
        const int famCmp = QString::compare(a.family, b.family, Qt::CaseInsensitive);
        if (famCmp != 0)
            return famCmp < 0;
        return QString::compare(a.name, b.name, Qt::CaseInsensitive) < 0;
    });

    QSet<QString> seenFamilies;
    for (const TemplateEntry &e : m_entries) {
        QVariantMap item;
        item[QStringLiteral("id")] = e.id;
        item[QStringLiteral("name")] = e.name;
        item[QStringLiteral("family")] = e.family;
        item[QStringLiteral("mcu")] = e.mcu;
        item[QStringLiteral("framework")] = e.framework;
        item[QStringLiteral("description")] = e.description;
        item[QStringLiteral("entryFile")] = e.entryFile;
        item[QStringLiteral("tags")] = e.tags;
        item[QStringLiteral("sourcePath")] = e.sourcePath;
        item[QStringLiteral("isBuiltIn")] = e.isBuiltIn;
        item[QStringLiteral("isCubeMx")] = e.isCubeMx;
        m_templates.append(item);

        if (!e.family.isEmpty())
            seenFamilies.insert(e.family);
    }

    m_families = seenFamilies.values();
    std::sort(m_families.begin(), m_families.end(), [](const QString &a, const QString &b) {
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });

    emit templatesChanged();
}

void TemplateManager::scanTemplatesDir(const QString &baseDir, bool builtIn)
{
    QDir dir(baseDir);
    const QFileInfoList subdirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &sub : subdirs) {
        const QString subPath = sub.absoluteFilePath();
        const bool hasCmake = QFileInfo::exists(QDir(subPath).filePath(QStringLiteral("CMakeLists.txt")));
        const bool hasManifest = QFileInfo::exists(QDir(subPath).filePath(QStringLiteral("template.json")));
        if (!hasCmake && !hasManifest)
            continue;
        m_entries.append(loadTemplateEntry(subPath, builtIn));
    }
}

TemplateManager::TemplateEntry TemplateManager::loadTemplateEntry(const QString &dirPath, bool builtIn) const
{
    QFileInfo dirInfo(dirPath);
    TemplateEntry entry;
    entry.sourcePath = dirInfo.absoluteFilePath();
    entry.isBuiltIn = builtIn;

    QString inferredFamily;
    QString inferredMcu;
    QString inferredFramework;
    bool inferredCubeMx = false;
    inferMetadataFromProject(entry.sourcePath, &inferredFamily, &inferredMcu, &inferredFramework, &inferredCubeMx);

    entry.id = (builtIn ? QStringLiteral("builtin:") : QStringLiteral("user:")) + dirInfo.fileName();
    entry.name = dirInfo.fileName();
    entry.family = inferredFamily;
    entry.mcu = inferredMcu;
    entry.framework = inferredFramework;
    entry.isCubeMx = inferredCubeMx;
    entry.entryFile = detectEntryFile(entry.sourcePath);
    entry.description = builtIn
        ? QStringLiteral("内置 STM32 CMake 工程模板。")
        : QStringLiteral("用户自定义 STM32 CMake 工程模板。");

    QFile mf(QDir(entry.sourcePath).filePath(QStringLiteral("template.json")));
    if (mf.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(mf.readAll());
        mf.close();
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            const QString idVal = obj.value(QStringLiteral("id")).toString().trimmed();
            if (!idVal.isEmpty())
                entry.id = (builtIn ? QStringLiteral("builtin:") : QStringLiteral("user:")) + idVal;
            const QString nameVal = obj.value(QStringLiteral("name")).toString().trimmed();
            if (!nameVal.isEmpty())
                entry.name = nameVal;
            const QString famVal = obj.value(QStringLiteral("family")).toString().trimmed();
            if (!famVal.isEmpty())
                entry.family = famVal;
            const QString mcuVal = obj.value(QStringLiteral("mcu")).toString().trimmed();
            if (!mcuVal.isEmpty())
                entry.mcu = mcuVal;
            const QString fwVal = obj.value(QStringLiteral("framework")).toString().trimmed();
            if (!fwVal.isEmpty())
                entry.framework = fwVal;
            const QString descVal = obj.value(QStringLiteral("description")).toString().trimmed();
            if (!descVal.isEmpty())
                entry.description = descVal;
            const QString entryVal = obj.value(QStringLiteral("entryFile")).toString().trimmed();
            if (!entryVal.isEmpty())
                entry.entryFile = entryVal;
            const QJsonArray tagsArr = obj.value(QStringLiteral("tags")).toArray();
            for (const QJsonValue &v : tagsArr) {
                const QString t = v.toString().trimmed();
                if (!t.isEmpty())
                    entry.tags.append(t);
            }
        }
    }

    if (entry.tags.isEmpty()) {
        if (!entry.framework.isEmpty())
            entry.tags.append(entry.framework);
        entry.tags.append(entry.isCubeMx ? QStringLiteral("CubeMX") : QStringLiteral("CMake"));
        entry.tags.append(builtIn ? QStringLiteral("内置") : QStringLiteral("我的模板"));
    }

    return entry;
}

QString TemplateManager::detectEntryFile(const QString &dirPath) const
{
    const QStringList candidates = {
        QStringLiteral("Core/Src/main.c"),
        QStringLiteral("User/Src/main.c"),
        QStringLiteral("Src/main.c"),
        QStringLiteral("src/main.c"),
        QStringLiteral("main.c"),
        QStringLiteral("CMakeLists.txt")
    };
    QDir dir(dirPath);
    for (const QString &rel : candidates) {
        if (QFileInfo::exists(dir.filePath(rel)))
            return rel;
    }
    return {};
}

void TemplateManager::inferMetadataFromProject(const QString &dirPath,
                                               QString *familyOut,
                                               QString *mcuOut,
                                               QString *frameworkOut,
                                               bool *isCubeMxOut) const
{
    QDir dir(dirPath);
    QString family;
    QString mcu;
    QString framework = QStringLiteral("CMake");
    bool isCubeMx = QFileInfo::exists(dir.filePath(QStringLiteral("CMakePresets.json")))
                    || QFileInfo::exists(dir.filePath(QStringLiteral("cmake/stm32cubemx/CMakeLists.txt")));

    const QStringList iocs = dir.entryList({QStringLiteral("*.ioc")}, QDir::Files);
    if (!iocs.isEmpty()) {
        isCubeMx = true;
        QFile f(dir.filePath(iocs.first()));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!f.atEnd()) {
                const QString line = QString::fromUtf8(f.readLine()).trimmed();
                if (line.startsWith(QStringLiteral("Mcu.CPN=")))
                    mcu = line.mid(8).trimmed();
                else if (line.startsWith(QStringLiteral("Mcu.Family=")))
                    family = line.mid(11).trimmed();
            }
            f.close();
        }
    }

    QString corpus = (family + QLatin1Char('\n') + mcu).toUpper();
    const QStringList cmakeFiles = {
        dir.filePath(QStringLiteral("CMakeLists.txt")),
        dir.filePath(QStringLiteral("cmake/stm32cubemx/CMakeLists.txt"))
    };
    for (const QString &p : cmakeFiles) {
        QFile f(p);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString content = QString::fromUtf8(f.readAll());
            corpus.append(QLatin1Char('\n'));
            corpus.append(content.toUpper());
            f.close();

            if (mcu.isEmpty()) {
                static const QRegularExpression mcuCommentRe(
                    QStringLiteral("#\\s*TraceBay-MCU\\s*:\\s*([A-Za-z0-9_-]+)"),
                    QRegularExpression::CaseInsensitiveOption);
                const QRegularExpressionMatch mm = mcuCommentRe.match(content);
                if (mm.hasMatch())
                    mcu = mm.captured(1).trimmed();
            }
        }
    }

    if (family.isEmpty()) {
        static const QStringList kFamilies = {
            QStringLiteral("STM32F0"), QStringLiteral("STM32F1"), QStringLiteral("STM32F2"),
            QStringLiteral("STM32F3"), QStringLiteral("STM32F4"), QStringLiteral("STM32F7"),
            QStringLiteral("STM32G0"), QStringLiteral("STM32G4"), QStringLiteral("STM32H7"),
            QStringLiteral("STM32L0"), QStringLiteral("STM32L1"), QStringLiteral("STM32L4"),
            QStringLiteral("STM32U5"), QStringLiteral("STM32WB"), QStringLiteral("STM32WL")
        };
        for (const QString &fName : kFamilies) {
            if (corpus.contains(fName)) {
                family = fName;
                break;
            }
        }
    }

    if (corpus.contains(QStringLiteral("USE_HAL_DRIVER"))) {
        framework = isCubeMx ? QStringLiteral("CubeMX HAL") : QStringLiteral("HAL + CMSIS");
    } else if (corpus.contains(QStringLiteral("USE_FULL_LL_DRIVER"))) {
        framework = isCubeMx ? QStringLiteral("CubeMX LL") : QStringLiteral("LL + CMSIS");
    } else if (corpus.contains(QStringLiteral("USE_STDPERIPH_DRIVER"))) {
        framework = QStringLiteral("SPL 标准库");
    } else if (isCubeMx) {
        framework = QStringLiteral("CubeMX CMake");
    } else {
        framework = QStringLiteral("CMSIS / 裸机");
    }

    if (family.isEmpty())
        family = QStringLiteral("通用");
    if (mcu.isEmpty())
        mcu = family;

    if (familyOut) *familyOut = family;
    if (mcuOut) *mcuOut = mcu;
    if (frameworkOut) *frameworkOut = framework;
    if (isCubeMxOut) *isCubeMxOut = isCubeMx;
}

bool TemplateManager::copyDirectoryFiltered(const QString &srcDir,
                                            const QString &dstDir,
                                            bool excludeTemplateManifest,
                                            QString *errorOut) const
{
    QDir source(srcDir);
    if (!source.exists()) {
        if (errorOut)
            *errorOut = QStringLiteral("源目录不存在：%1").arg(srcDir);
        return false;
    }

    QDir dest(dstDir);
    if (!dest.exists() && !QDir().mkpath(dstDir)) {
        if (errorOut)
            *errorOut = QStringLiteral("无法创建目标目录：%1").arg(dstDir);
        return false;
    }

    const QFileInfoList entries = source.entryInfoList(
        QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden,
        QDir::Name);

    for (const QFileInfo &info : entries) {
        const QString name = info.fileName();
        if (shouldSkipEntry(name, info.isDir(), excludeTemplateManifest))
            continue;

        const QString srcPath = info.absoluteFilePath();
        const QString dstPath = dest.filePath(name);

        if (info.isDir()) {
            if (!copyDirectoryFiltered(srcPath, dstPath, excludeTemplateManifest, errorOut))
                return false;
        } else {
            if (QFileInfo::exists(dstPath))
                QFile::remove(dstPath);
            if (!QFile::copy(srcPath, dstPath)) {
                if (errorOut)
                    *errorOut = QStringLiteral("复制文件失败：%1").arg(name);
                return false;
            }
            QFile::setPermissions(dstPath, QFile::permissions(srcPath) | QFileDevice::WriteOwner);
        }
    }
    return true;
}

QString TemplateManager::sanitizeFolderSlug(const QString &name) const
{
    QString slug = name.trimmed();
    static const QRegularExpression badChars(QStringLiteral("[\\\\/:*?\"<>|\\s]+"));
    slug.replace(badChars, QStringLiteral("_"));
    slug.remove(QRegularExpression(QStringLiteral("^_+|_+$")));
    if (slug.isEmpty())
        slug = QStringLiteral("custom_template");
    return slug;
}

QString TemplateManager::sanitizeCmakeName(const QString &name) const
{
    QString safe = name.trimmed();
    static const QRegularExpression invalidRe(QStringLiteral("[^A-Za-z0-9_.-]+"));
    safe.replace(invalidRe, QStringLiteral("_"));
    if (safe.isEmpty())
        safe = QStringLiteral("stm32_project");
    return safe;
}

bool TemplateManager::patchProjectName(const QString &projectDir,
                                       const QString &projectName,
                                       QString *errorOut) const
{
    const QString cmakeSafe = sanitizeCmakeName(projectName);
    QDir dir(projectDir);

    // 1. Update CMakeLists.txt
    const QString cmakePath = dir.filePath(QStringLiteral("CMakeLists.txt"));
    if (QFileInfo::exists(cmakePath)) {
        QFile f(cmakePath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (errorOut)
                *errorOut = QStringLiteral("无法读取新工程的 CMakeLists.txt");
            return false;
        }
        QString content = QString::fromUtf8(f.readAll());
        f.close();

        bool patched = false;
        // CubeMX style: set(CMAKE_PROJECT_NAME oldName)
        static const QRegularExpression cmakeProjVarRe(
            QStringLiteral("(\\bset\\s*\\(\\s*CMAKE_PROJECT_NAME\\s+)([^\\s\\)]+)"),
            QRegularExpression::CaseInsensitiveOption);
        if (cmakeProjVarRe.match(content).hasMatch()) {
            content.replace(cmakeProjVarRe, QStringLiteral("\\1") + cmakeSafe);
            patched = true;
        }

        // Standard CMake style: project(oldName C ASM) — skip if using ${...}
        if (!patched) {
            static const QRegularExpression projectRe(
                QStringLiteral("(\\bproject\\s*\\(\\s*)(?!\\$\\{)([^\\s\\)]+)"),
                QRegularExpression::CaseInsensitiveOption);
            if (projectRe.match(content).hasMatch()) {
                content.replace(projectRe, QStringLiteral("\\1") + cmakeSafe);
            }
        }

        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            if (errorOut)
                *errorOut = QStringLiteral("无法写入新工程的 CMakeLists.txt");
            return false;
        }
        f.write(content.toUtf8());
        f.close();
    }

    // 2. If template came from CubeMX (*.ioc), rename & patch project name inside .ioc
    const QStringList iocs = dir.entryList({QStringLiteral("*.ioc")}, QDir::Files);
    if (iocs.size() == 1) {
        const QString oldIocPath = dir.filePath(iocs.first());
        const QString newIocName = cmakeSafe + QStringLiteral(".ioc");
        const QString newIocPath = dir.filePath(newIocName);

        QFile iocFile(oldIocPath);
        if (iocFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QString text = QString::fromUtf8(iocFile.readAll());
            iocFile.close();

            static const QRegularExpression projNameRe(QStringLiteral("(^|\\n)ProjectManager\\.ProjectName=[^\\r\\n]*"));
            static const QRegularExpression projFileRe(QStringLiteral("(^|\\n)ProjectManager\\.ProjectFileName=[^\\r\\n]*"));
            text.replace(projNameRe, QStringLiteral("\\1ProjectManager.ProjectName=") + cmakeSafe);
            text.replace(projFileRe, QStringLiteral("\\1ProjectManager.ProjectFileName=") + newIocName);

            if (iocFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                iocFile.write(text.toUtf8());
                iocFile.close();
            }
        }
        if (oldIocPath != newIocPath) {
            QFile::rename(oldIocPath, newIocPath);
        }
    }

    return true;
}

QVariantMap TemplateManager::createProjectFromTemplate(const QString &templateId,
                                                       const QString &projectName,
                                                       const QString &parentDirOrUrl)
{
    QVariantMap res;
    res[QStringLiteral("ok")] = false;

    const QString trimmedName = projectName.trimmed();
    if (trimmedName.isEmpty()) {
        res[QStringLiteral("error")] = QStringLiteral("请输入项目名称。");
        return res;
    }

    static const QRegularExpression invalidNameRe(QStringLiteral("[\\\\/:*?\"<>|]"));
    if (trimmedName == QStringLiteral(".")
        || trimmedName == QStringLiteral("..")
        || invalidNameRe.match(trimmedName).hasMatch()) {
        res[QStringLiteral("error")] = QStringLiteral("项目名称不能包含 / \\ : * ? \" < > | 等非法字符。");
        return res;
    }

    const QString parentDir = normalizePath(parentDirOrUrl);
    if (parentDir.isEmpty()) {
        res[QStringLiteral("error")] = QStringLiteral("请选择项目保存位置。");
        return res;
    }

    const TemplateEntry *selected = nullptr;
    for (const TemplateEntry &e : m_entries) {
        if (e.id == templateId) {
            selected = &e;
            break;
        }
    }
    if (!selected) {
        res[QStringLiteral("error")] = QStringLiteral("未找到所选工程模板，请刷新模板列表后重试。");
        return res;
    }

    if (!QDir().mkpath(parentDir)) {
        res[QStringLiteral("error")] = QStringLiteral("无法创建保存目录：%1").arg(parentDir);
        return res;
    }

    const QString targetDir = QDir(parentDir).filePath(trimmedName);
    if (QFileInfo::exists(targetDir)) {
        res[QStringLiteral("error")] = QStringLiteral("目标文件夹已存在：%1").arg(targetDir);
        return res;
    }

    QString err;
    if (!copyDirectoryFiltered(selected->sourcePath, targetDir, true, &err)) {
        QDir(targetDir).removeRecursively();
        res[QStringLiteral("error")] = err;
        return res;
    }

    if (!patchProjectName(targetDir, trimmedName, &err)) {
        res[QStringLiteral("error")] = err;
        return res;
    }

    QString entryRel = selected->entryFile;
    if (entryRel.isEmpty() || !QFileInfo::exists(QDir(targetDir).filePath(entryRel)))
        entryRel = detectEntryFile(targetDir);

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("projectPath")] = targetDir;
    res[QStringLiteral("projectName")] = trimmedName;
    res[QStringLiteral("entryFile")] = entryRel;
    res[QStringLiteral("entryFilePath")] = entryRel.isEmpty() ? QString() : QDir(targetDir).filePath(entryRel);
    res[QStringLiteral("templateName")] = selected->name;
    return res;
}

QVariantMap TemplateManager::saveProjectAsTemplate(const QString &projectRoot,
                                                   const QString &templateName,
                                                   const QString &family,
                                                   const QString &mcu,
                                                   const QString &framework,
                                                   const QString &description)
{
    QVariantMap res;
    res[QStringLiteral("ok")] = false;

    const QString srcRoot = normalizePath(projectRoot);
    if (srcRoot.isEmpty() || !QFileInfo::exists(QDir(srcRoot).filePath(QStringLiteral("CMakeLists.txt")))) {
        res[QStringLiteral("error")] = QStringLiteral("当前项目根目录未找到 CMakeLists.txt，无法保存为模板。");
        return res;
    }

    const QString trimmedName = templateName.trimmed();
    if (trimmedName.isEmpty()) {
        res[QStringLiteral("error")] = QStringLiteral("请输入模板名称。");
        return res;
    }

    const QString baseUserDir = userTemplatesDir();
    if (!QDir().mkpath(baseUserDir)) {
        res[QStringLiteral("error")] = QStringLiteral("无法创建用户模板目录：%1").arg(baseUserDir);
        return res;
    }

    QString slug = sanitizeFolderSlug(trimmedName);
    QString targetDir = QDir(baseUserDir).filePath(slug);
    int suffix = 2;
    while (QFileInfo::exists(targetDir)) {
        targetDir = QDir(baseUserDir).filePath(QStringLiteral("%1_%2").arg(slug).arg(suffix++));
    }

    QString err;
    if (!copyDirectoryFiltered(srcRoot, targetDir, true, &err)) {
        QDir(targetDir).removeRecursively();
        res[QStringLiteral("error")] = err;
        return res;
    }

    QString inferredFam, inferredMcu, inferredFw;
    bool isCubeMx = false;
    inferMetadataFromProject(targetDir, &inferredFam, &inferredMcu, &inferredFw, &isCubeMx);

    const QString finalFamily = family.trimmed().isEmpty() ? inferredFam : family.trimmed();
    const QString finalMcu = mcu.trimmed().isEmpty() ? inferredMcu : mcu.trimmed();
    const QString finalFramework = framework.trimmed().isEmpty() ? inferredFw : framework.trimmed();
    const QString finalDesc = description.trimmed().isEmpty()
        ? QStringLiteral("由项目 %1 保存的自定义 STM32 工程模板。").arg(QFileInfo(srcRoot).fileName())
        : description.trimmed();

    QJsonObject meta;
    meta[QStringLiteral("id")] = QFileInfo(targetDir).fileName();
    meta[QStringLiteral("name")] = trimmedName;
    meta[QStringLiteral("family")] = finalFamily;
    meta[QStringLiteral("mcu")] = finalMcu;
    meta[QStringLiteral("framework")] = finalFramework;
    meta[QStringLiteral("description")] = finalDesc;
    meta[QStringLiteral("entryFile")] = detectEntryFile(targetDir);

    QJsonArray tags;
    if (!finalFramework.isEmpty())
        tags.append(finalFramework);
    tags.append(isCubeMx ? QStringLiteral("CubeMX") : QStringLiteral("CMake"));
    tags.append(QStringLiteral("我的模板"));
    meta[QStringLiteral("tags")] = tags;

    QFile mf(QDir(targetDir).filePath(QStringLiteral("template.json")));
    if (!mf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        res[QStringLiteral("error")] = QStringLiteral("无法写入 template.json 元数据文件。");
        return res;
    }
    mf.write(QJsonDocument(meta).toJson(QJsonDocument::Indented));
    mf.close();

    refresh();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("templatePath")] = targetDir;
    res[QStringLiteral("templateId")] = QStringLiteral("user:") + QFileInfo(targetDir).fileName();
    return res;
}

QVariantMap TemplateManager::importTemplateFolder(const QString &folderUrlOrPath)
{
    QVariantMap res;
    res[QStringLiteral("ok")] = false;

    const QString srcRoot = normalizePath(folderUrlOrPath);
    if (srcRoot.isEmpty() || !QFileInfo(srcRoot).isDir()) {
        res[QStringLiteral("error")] = QStringLiteral("请选择有效的工程模板目录。");
        return res;
    }

    if (!QFileInfo::exists(QDir(srcRoot).filePath(QStringLiteral("CMakeLists.txt")))) {
        res[QStringLiteral("error")] = QStringLiteral("所选目录中未找到 CMakeLists.txt，暂不支持导入非 CMake 工程。");
        return res;
    }

    // Read existing template.json if present; otherwise infer from folder
    QString name = QFileInfo(srcRoot).fileName();
    QString family, mcu, framework, desc;
    bool isCubeMx = false;
    inferMetadataFromProject(srcRoot, &family, &mcu, &framework, &isCubeMx);

    QFile existingMf(QDir(srcRoot).filePath(QStringLiteral("template.json")));
    if (existingMf.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(existingMf.readAll()).object();
        existingMf.close();
        if (!obj.value(QStringLiteral("name")).toString().trimmed().isEmpty())
            name = obj.value(QStringLiteral("name")).toString().trimmed();
        if (!obj.value(QStringLiteral("family")).toString().trimmed().isEmpty())
            family = obj.value(QStringLiteral("family")).toString().trimmed();
        if (!obj.value(QStringLiteral("mcu")).toString().trimmed().isEmpty())
            mcu = obj.value(QStringLiteral("mcu")).toString().trimmed();
        if (!obj.value(QStringLiteral("framework")).toString().trimmed().isEmpty())
            framework = obj.value(QStringLiteral("framework")).toString().trimmed();
        desc = obj.value(QStringLiteral("description")).toString().trimmed();
    }

    return saveProjectAsTemplate(srcRoot, name, family, mcu, framework, desc);
}

QVariantMap TemplateManager::deleteUserTemplate(const QString &templateId)
{
    QVariantMap res;
    res[QStringLiteral("ok")] = false;

    for (const TemplateEntry &e : m_entries) {
        if (e.id == templateId) {
            if (e.isBuiltIn) {
                res[QStringLiteral("error")] = QStringLiteral("内置官方模板不可删除。");
                return res;
            }
            QString trashPath;
            if (!QFile::moveToTrash(e.sourcePath, &trashPath)) {
                if (!QDir(e.sourcePath).removeRecursively()) {
                    res[QStringLiteral("error")] = QStringLiteral("删除模板失败：%1").arg(e.sourcePath);
                    return res;
                }
            }
            refresh();
            res[QStringLiteral("ok")] = true;
            return res;
        }
    }

    res[QStringLiteral("error")] = QStringLiteral("未找到要删除的模板。");
    return res;
}

void TemplateManager::openUserTemplatesDir() const
{
    const QString dirPath = userTemplatesDir();
    QDir().mkpath(dirPath);
#ifdef Q_OS_MACOS
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), {dirPath});
#elif defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("explorer.exe"), {QDir::toNativeSeparators(dirPath)});
#else
    QProcess::startDetached(QStringLiteral("xdg-open"), {dirPath});
#endif
}
