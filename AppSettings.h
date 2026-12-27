#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class AppSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(AppSettings)
    QML_SINGLETON

    // Editor settings
    Q_PROPERTY(int editorFontSize READ editorFontSize WRITE setEditorFontSize NOTIFY settingsChanged)
    Q_PROPERTY(QString editorFontFamily READ editorFontFamily WRITE setEditorFontFamily NOTIFY settingsChanged)
    Q_PROPERTY(int tabSize READ tabSize WRITE setTabSize NOTIFY settingsChanged)
    Q_PROPERTY(bool editorWordWrap READ editorWordWrap WRITE setEditorWordWrap NOTIFY settingsChanged)
    Q_PROPERTY(bool autoCloseBrackets READ autoCloseBrackets WRITE setAutoCloseBrackets NOTIFY settingsChanged)
    Q_PROPERTY(bool autoComplete READ autoComplete WRITE setAutoComplete NOTIFY settingsChanged)
    Q_PROPERTY(bool showLineNumbers READ showLineNumbers WRITE setShowLineNumbers NOTIFY settingsChanged)
    Q_PROPERTY(bool highlightCurrentLine READ highlightCurrentLine WRITE setHighlightCurrentLine NOTIFY settingsChanged)
    Q_PROPERTY(bool liveDiagnostics READ liveDiagnostics WRITE setLiveDiagnostics NOTIFY settingsChanged)

    // Build & Debug settings
    Q_PROPERTY(QString templatesDir READ templatesDir WRITE setTemplatesDir NOTIFY settingsChanged)
    Q_PROPERTY(QString defaultTemplatesDir READ defaultTemplatesDir CONSTANT)
    Q_PROPERTY(bool autoSaveBeforeBuild READ autoSaveBeforeBuild WRITE setAutoSaveBeforeBuild NOTIFY settingsChanged)
    Q_PROPERTY(int buildJobs READ buildJobs WRITE setBuildJobs NOTIFY settingsChanged) // 0 = auto
    Q_PROPERTY(QString openocdInterface READ openocdInterface WRITE setOpenocdInterface NOTIFY settingsChanged)
    Q_PROPERTY(int gdbPort READ gdbPort WRITE setGdbPort NOTIFY settingsChanged)
    Q_PROPERTY(bool stopAtMain READ stopAtMain WRITE setStopAtMain NOTIFY settingsChanged)

public:
    explicit AppSettings(QObject *parent = nullptr);

    int editorFontSize() const;
    void setEditorFontSize(int size);

    QString editorFontFamily() const;
    void setEditorFontFamily(const QString &family);

    int tabSize() const;
    void setTabSize(int spaces);

    bool editorWordWrap() const;
    void setEditorWordWrap(bool wrap);

    bool autoCloseBrackets() const;
    void setAutoCloseBrackets(bool enabled);

    bool autoComplete() const;
    void setAutoComplete(bool enabled);

    bool showLineNumbers() const;
    void setShowLineNumbers(bool show);

    bool highlightCurrentLine() const;
    void setHighlightCurrentLine(bool enabled);

    bool liveDiagnostics() const;
    void setLiveDiagnostics(bool enabled);

    QString templatesDir() const;
    void setTemplatesDir(const QString &dirOrUrl);
    QString defaultTemplatesDir() const;
    Q_INVOKABLE void openTemplatesDirectory() const;

    bool autoSaveBeforeBuild() const;
    void setAutoSaveBeforeBuild(bool enabled);

    int buildJobs() const;
    void setBuildJobs(int jobs);

    QString openocdInterface() const;
    void setOpenocdInterface(const QString &iface);

    int gdbPort() const;
    void setGdbPort(int port);

    bool stopAtMain() const;
    void setStopAtMain(bool stop);

    Q_INVOKABLE void resetToDefaults();

signals:
    void settingsChanged();

private:
    void save();

    int m_editorFontSize = 13;
    QString m_editorFontFamily = QStringLiteral("Menlo");
    int m_tabSize = 4;
    bool m_editorWordWrap = false;
    bool m_autoCloseBrackets = true;
    bool m_autoComplete = true;
    bool m_showLineNumbers = true;
    bool m_highlightCurrentLine = true;
    bool m_liveDiagnostics = true;

    QString m_templatesDir;
    bool m_autoSaveBeforeBuild = true;
    int m_buildJobs = 0;
    QString m_openocdInterface = QStringLiteral("interface/stlink.cfg");
    int m_gdbPort = 3333;
    bool m_stopAtMain = true;
};
