#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class TemplateManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList templates READ templates NOTIFY templatesChanged)
    Q_PROPERTY(QStringList families READ families NOTIFY templatesChanged)
    Q_PROPERTY(QString builtInTemplatesDir READ builtInTemplatesDir CONSTANT)
    Q_PROPERTY(QString userTemplatesDir READ userTemplatesDir CONSTANT)
    Q_PROPERTY(QString defaultProjectsDir READ defaultProjectsDir CONSTANT)

public:
    explicit TemplateManager(QObject *parent = nullptr);

    QVariantList templates() const;
    QStringList families() const;
    QString builtInTemplatesDir() const;
    QString userTemplatesDir() const;
    QString defaultProjectsDir() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString normalizePath(const QString &urlOrPath) const;
    Q_INVOKABLE QVariantMap createProjectFromTemplate(const QString &templateId,
                                                      const QString &projectName,
                                                      const QString &parentDirOrUrl);
    Q_INVOKABLE QVariantMap saveProjectAsTemplate(const QString &projectRoot,
                                                  const QString &templateName,
                                                  const QString &family,
                                                  const QString &mcu,
                                                  const QString &framework,
                                                  const QString &description);
    Q_INVOKABLE QVariantMap importTemplateFolder(const QString &folderUrlOrPath);
    Q_INVOKABLE QVariantMap deleteUserTemplate(const QString &templateId);
    Q_INVOKABLE void openUserTemplatesDir() const;

signals:
    void templatesChanged();

private:
    struct TemplateEntry {
        QString id;
        QString name;
        QString family;
        QString mcu;
        QString framework;
        QString description;
        QString entryFile;
        QStringList tags;
        QString sourcePath;
        bool isBuiltIn = false;
        bool isCubeMx = false;
    };

    void scanTemplatesDir(const QString &baseDir, bool builtIn);
    TemplateEntry loadTemplateEntry(const QString &dirPath, bool builtIn) const;
    QString detectEntryFile(const QString &dirPath) const;
    void inferMetadataFromProject(const QString &dirPath,
                                  QString *familyOut,
                                  QString *mcuOut,
                                  QString *frameworkOut,
                                  bool *isCubeMxOut) const;
    bool copyDirectoryFiltered(const QString &srcDir,
                               const QString &dstDir,
                               bool excludeTemplateManifest,
                               QString *errorOut) const;
    bool patchProjectName(const QString &projectDir,
                          const QString &projectName,
                          QString *errorOut) const;
    QString sanitizeFolderSlug(const QString &name) const;
    QString sanitizeCmakeName(const QString &name) const;

    QVector<TemplateEntry> m_entries;
    QVariantList m_templates;
    QStringList m_families;
};
