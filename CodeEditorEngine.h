#pragma once

#include <QHash>
#include <QObject>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <QtQml/qqmlregistration.h>

class CodeEditorEngine : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QQuickTextDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(QString fileName READ fileName WRITE setFileName NOTIFY fileNameChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(QString language READ language NOTIFY fileNameChanged)
    Q_PROPERTY(QString languageLabel READ languageLabel NOTIFY fileNameChanged)

public:
    explicit CodeEditorEngine(QObject *parent = nullptr);
    ~CodeEditorEngine() override;

    QQuickTextDocument *document() const;
    void setDocument(QQuickTextDocument *doc);

    QString fileName() const;
    void setFileName(const QString &name);

    bool darkMode() const;
    void setDarkMode(bool dark);

    QString language() const;
    QString languageLabel() const;

    Q_INVOKABLE void prepareForFile(const QString &name);
    Q_INVOKABLE void refreshDocumentView();
    Q_INVOKABLE void invalidateProjectCaches();
    Q_INVOKABLE void updateOpenBuffer(const QString &filePath, const QString &content);
    Q_INVOKABLE void removeOpenBuffer(const QString &filePath);
    Q_INVOKABLE void clearOpenBuffers();
    Q_INVOKABLE QVariantMap findMatchingBracket(const QString &text, int cursorPos) const;
    Q_INVOKABLE QVariantList completionsFor(const QString &text,
                                            int cursorPos,
                                            const QString &projectRoot,
                                            bool forceTrigger = false,
                                            const QString &currentFilePath = QString()) const;
    Q_INVOKABLE QVariantMap prefixInfo(const QString &text, int cursorPos) const;
    Q_INVOKABLE QVariantMap lineColumnAt(const QString &text, int cursorPos) const;
    Q_INVOKABLE QVariantMap resolveSymbolAt(const QString &text,
                                            int cursorPos,
                                            const QString &currentFilePath,
                                            const QString &projectRoot) const;
    Q_INVOKABLE QVariantMap signatureHelpAt(const QString &text,
                                            int cursorPos,
                                            const QString &currentFilePath,
                                            const QString &projectRoot) const;

signals:
    void documentChanged();
    void fileNameChanged();
    void darkModeChanged();

private:
    class SyntaxHighlighter;

    struct CachedHeaderSymbols {
        qint64 mtimeMs = -1;
        qint64 fileSize = -1;
        QVariantList symbols;
    };

    QString detectLanguage(const QString &name) const;
    void rebuildHighlighter();

    QQuickTextDocument *m_document = nullptr;
    SyntaxHighlighter *m_highlighter = nullptr;
    QString m_fileName;
    QString m_language = QStringLiteral("plain");
    bool m_darkMode = false;
    QHash<QString, QString> m_openBuffers;
    mutable QString m_sigCacheRoot;
    mutable QHash<QString, QVariantMap> m_sigCache;
    mutable QHash<QString, CachedHeaderSymbols> m_headerSymbolCache;
};
