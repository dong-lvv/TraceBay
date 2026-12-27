#include "AppSettings.h"

#include <QDir>
#include <QProcess>
#include <QSettings>
#include <QUrl>

AppSettings::AppSettings(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    m_editorFontSize       = qBound(10, s.value(QStringLiteral("editor/fontSize"), 13).toInt(), 24);
    m_editorFontFamily     = s.value(QStringLiteral("editor/fontFamily"), QStringLiteral("Menlo")).toString();
    m_tabSize              = qBound(2, s.value(QStringLiteral("editor/tabSize"), 4).toInt(), 8);
    m_editorWordWrap       = s.value(QStringLiteral("editor/wordWrap"), false).toBool();
    m_autoCloseBrackets    = s.value(QStringLiteral("editor/autoCloseBrackets"), true).toBool();
    m_autoComplete         = s.value(QStringLiteral("editor/autoComplete"), true).toBool();
    m_showLineNumbers      = s.value(QStringLiteral("editor/showLineNumbers"), true).toBool();
    m_highlightCurrentLine = s.value(QStringLiteral("editor/highlightCurrentLine"), true).toBool();
    m_liveDiagnostics      = s.value(QStringLiteral("editor/liveDiagnostics"), true).toBool();

    const QString defTplDir = defaultTemplatesDir();
    m_templatesDir         = s.value(QStringLiteral("templates/directory"), defTplDir).toString().trimmed();
    if (m_templatesDir.isEmpty())
        m_templatesDir = defTplDir;
    m_templatesDir = QDir::cleanPath(m_templatesDir);

    m_autoSaveBeforeBuild  = s.value(QStringLiteral("build/autoSaveBeforeBuild"), true).toBool();
    m_buildJobs            = qBound(0, s.value(QStringLiteral("build/jobs"), 0).toInt(), 32);
    m_openocdInterface     = s.value(QStringLiteral("debug/openocdInterface"), QStringLiteral("interface/stlink.cfg")).toString().trimmed();
    if (m_openocdInterface.isEmpty())
        m_openocdInterface = QStringLiteral("interface/stlink.cfg");
    m_gdbPort              = qBound(1024, s.value(QStringLiteral("debug/gdbPort"), 3333).toInt(), 65535);
    m_stopAtMain           = s.value(QStringLiteral("debug/stopAtMain"), true).toBool();
}

void AppSettings::save()
{
    QSettings s;
    s.setValue(QStringLiteral("editor/fontSize"), m_editorFontSize);
    s.setValue(QStringLiteral("editor/fontFamily"), m_editorFontFamily);
    s.setValue(QStringLiteral("editor/tabSize"), m_tabSize);
    s.setValue(QStringLiteral("editor/wordWrap"), m_editorWordWrap);
    s.setValue(QStringLiteral("editor/autoCloseBrackets"), m_autoCloseBrackets);
    s.setValue(QStringLiteral("editor/autoComplete"), m_autoComplete);
    s.setValue(QStringLiteral("editor/showLineNumbers"), m_showLineNumbers);
    s.setValue(QStringLiteral("editor/highlightCurrentLine"), m_highlightCurrentLine);
    s.setValue(QStringLiteral("editor/liveDiagnostics"), m_liveDiagnostics);

    s.setValue(QStringLiteral("templates/directory"), m_templatesDir);
    s.setValue(QStringLiteral("build/autoSaveBeforeBuild"), m_autoSaveBeforeBuild);
    s.setValue(QStringLiteral("build/jobs"), m_buildJobs);
    s.setValue(QStringLiteral("debug/openocdInterface"), m_openocdInterface);
    s.setValue(QStringLiteral("debug/gdbPort"), m_gdbPort);
    s.setValue(QStringLiteral("debug/stopAtMain"), m_stopAtMain);
}

int AppSettings::editorFontSize() const { return m_editorFontSize; }
void AppSettings::setEditorFontSize(int size)
{
    const int clamped = qBound(10, size, 24);
    if (m_editorFontSize == clamped)
        return;
    m_editorFontSize = clamped;
    save();
    emit settingsChanged();
}

QString AppSettings::editorFontFamily() const { return m_editorFontFamily; }
void AppSettings::setEditorFontFamily(const QString &family)
{
    const QString trimmed = family.trimmed();
    if (trimmed.isEmpty() || m_editorFontFamily == trimmed)
        return;
    m_editorFontFamily = trimmed;
    save();
    emit settingsChanged();
}

int AppSettings::tabSize() const { return m_tabSize; }
void AppSettings::setTabSize(int spaces)
{
    const int clamped = qBound(2, spaces, 8);
    if (m_tabSize == clamped)
        return;
    m_tabSize = clamped;
    save();
    emit settingsChanged();
}

bool AppSettings::editorWordWrap() const { return m_editorWordWrap; }
void AppSettings::setEditorWordWrap(bool wrap)
{
    if (m_editorWordWrap == wrap)
        return;
    m_editorWordWrap = wrap;
    save();
    emit settingsChanged();
}

bool AppSettings::autoCloseBrackets() const { return m_autoCloseBrackets; }
void AppSettings::setAutoCloseBrackets(bool enabled)
{
    if (m_autoCloseBrackets == enabled)
        return;
    m_autoCloseBrackets = enabled;
    save();
    emit settingsChanged();
}

bool AppSettings::autoComplete() const { return m_autoComplete; }
void AppSettings::setAutoComplete(bool enabled)
{
    if (m_autoComplete == enabled)
        return;
    m_autoComplete = enabled;
    save();
    emit settingsChanged();
}

bool AppSettings::showLineNumbers() const { return m_showLineNumbers; }
void AppSettings::setShowLineNumbers(bool show)
{
    if (m_showLineNumbers == show)
        return;
    m_showLineNumbers = show;
    save();
    emit settingsChanged();
}

bool AppSettings::highlightCurrentLine() const { return m_highlightCurrentLine; }
void AppSettings::setHighlightCurrentLine(bool enabled)
{
    if (m_highlightCurrentLine == enabled)
        return;
    m_highlightCurrentLine = enabled;
    save();
    emit settingsChanged();
}

bool AppSettings::autoSaveBeforeBuild() const { return m_autoSaveBeforeBuild; }
void AppSettings::setAutoSaveBeforeBuild(bool enabled)
{
    if (m_autoSaveBeforeBuild == enabled)
        return;
    m_autoSaveBeforeBuild = enabled;
    save();
    emit settingsChanged();
}

int AppSettings::buildJobs() const { return m_buildJobs; }
void AppSettings::setBuildJobs(int jobs)
{
    const int clamped = qBound(0, jobs, 32);
    if (m_buildJobs == clamped)
        return;
    m_buildJobs = clamped;
    save();
    emit settingsChanged();
}

QString AppSettings::openocdInterface() const { return m_openocdInterface; }
void AppSettings::setOpenocdInterface(const QString &iface)
{
    const QString trimmed = iface.trimmed();
    if (trimmed.isEmpty() || m_openocdInterface == trimmed)
        return;
    m_openocdInterface = trimmed;
    save();
    emit settingsChanged();
}

int AppSettings::gdbPort() const { return m_gdbPort; }
void AppSettings::setGdbPort(int port)
{
    const int clamped = qBound(1024, port, 65535);
    if (m_gdbPort == clamped)
        return;
    m_gdbPort = clamped;
    save();
    emit settingsChanged();
}

bool AppSettings::stopAtMain() const { return m_stopAtMain; }
void AppSettings::setStopAtMain(bool stop)
{
    if (m_stopAtMain == stop)
        return;
    m_stopAtMain = stop;
    save();
    emit settingsChanged();
}

bool AppSettings::liveDiagnostics() const { return m_liveDiagnostics; }
void AppSettings::setLiveDiagnostics(bool enabled)
{
    if (m_liveDiagnostics == enabled)
        return;
    m_liveDiagnostics = enabled;
    save();
    emit settingsChanged();
}

QString AppSettings::defaultTemplatesDir() const
{
    return QDir::cleanPath(QDir(QDir::homePath()).filePath(QStringLiteral("TraceBay/templates")));
}

QString AppSettings::templatesDir() const
{
    return m_templatesDir.isEmpty() ? defaultTemplatesDir() : m_templatesDir;
}

void AppSettings::setTemplatesDir(const QString &dirOrUrl)
{
    QString path = dirOrUrl.trimmed();
    if (path.isEmpty()) {
        path = defaultTemplatesDir();
    } else {
        const QUrl url(path);
        if (url.isLocalFile())
            path = url.toLocalFile();
    }
    path = QDir::cleanPath(path);
    if (m_templatesDir == path)
        return;
    m_templatesDir = path;
    save();
    emit settingsChanged();
}

void AppSettings::openTemplatesDirectory() const
{
    const QString dirPath = templatesDir();
    QDir().mkpath(dirPath);
#ifdef Q_OS_MACOS
    QProcess::startDetached(QStringLiteral("/usr/bin/open"), {dirPath});
#elif defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("explorer.exe"), {QDir::toNativeSeparators(dirPath)});
#else
    QProcess::startDetached(QStringLiteral("xdg-open"), {dirPath});
#endif
}

void AppSettings::resetToDefaults()
{
    m_editorFontSize = 13;
    m_editorFontFamily = QStringLiteral("Menlo");
    m_tabSize = 4;
    m_editorWordWrap = false;
    m_autoCloseBrackets = true;
    m_autoComplete = true;
    m_showLineNumbers = true;
    m_highlightCurrentLine = true;
    m_liveDiagnostics = true;

    m_templatesDir = defaultTemplatesDir();
    m_autoSaveBeforeBuild = true;
    m_buildJobs = 0;
    m_openocdInterface = QStringLiteral("interface/stlink.cfg");
    m_gdbPort = 3333;
    m_stopAtMain = true;

    save();
    emit settingsChanged();
}
