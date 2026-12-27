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

    Q_PROPERTY(QString templatesRootDir READ templatesRootDir WRITE setTemplatesRootDir NOTIFY templatesRootDirChanged)
    Q_PROPERTY(QVariantList templates READ templates NOTIFY templatesChanged)
    Q_PROPERTY(QStringList families READ families NOTIFY templatesChanged)
    Q_PROPERTY(QString defaultProjectsDir READ defaultProjectsDir CONSTANT)

public:
    explicit TemplateManager(QObject *parent = nullptr);

    QString templatesRootDir() const;
    void setTemplatesRootDir(const QString &dirOrUrl);

    QVariantList templates() const;
    QStringList families() const;
    QString defaultProjectsDir() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString normalizePath(const QString &urlOrPath) const;
    Q_INVOKABLE QString seriesFolderFor(const QString &familyOrSeries) const;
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
    Q_INVOKABLE QVariantMap deleteTemplate(const QString &templateId);
    Q_INVOKABLE void openTemplatesDir() const;

signals:
    void templatesRootDirChanged();
    void templatesChanged();

private:
    struct TemplateEntry {
        QString id;
        QString name;
        QString seriesDir; // e.g. "f1", "f4", "f7"
        QString family;    // e.g. "STM32F1"
        QString mcu;
        QString framework;
        QString description;
        QString entryFile;
        QStringList tags;
        QString sourcePath;
        bool isCubeMx = false;
    };

    void ensureDefaultSeriesDirs(const QString &rootDir) const;
    bool isTemplateProjectDir(const QString &dirPath) const;
    TemplateEntry loadTemplateEntry(const QString &dirPath, const QString &seriesDir) const;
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

    QString m_templatesRootDir;
    QVector<TemplateEntry> m_entries;
    QVariantList m_templates;
    QStringList m_families;
};
