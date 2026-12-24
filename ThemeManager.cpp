#include "ThemeManager.h"

#include <QSettings>
#include <QTimer>

#ifdef Q_OS_MACOS
#include "MacWindowStyle.h"
#endif

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    m_isDark = settings.value(QStringLiteral("ui/darkTheme"), false).toBool();
    QTimer::singleShot(0, this, &ThemeManager::syncNativeAppearance);
}

bool ThemeManager::isDark() const
{
    return m_isDark;
}

void ThemeManager::setDark(bool dark)
{
    if (m_isDark == dark)
        return;
    m_isDark = dark;
    QSettings settings;
    settings.setValue(QStringLiteral("ui/darkTheme"), m_isDark);
    syncNativeAppearance();
    emit themeChanged();
}

QString ThemeManager::themeName() const
{
    return m_isDark ? QStringLiteral("现代深色") : QStringLiteral("现代浅色");
}

void ThemeManager::toggleTheme()
{
    setDark(!m_isDark);
}

void ThemeManager::syncNativeAppearance()
{
#ifdef Q_OS_MACOS
    applyMacAppAppearance(m_isDark);
#endif
}

// VS Code Dark Modern (#181818 chrome / #1F1F1F editor / #2B2B2B borders / #0078D4 accent)
// VS Code Light Modern (#F6F7F9 chrome / #FFFFFF editor / #E5E7EB borders / #0066CC accent)
QColor ThemeManager::windowBg() const          { return QColor(m_isDark ? "#1F1F1F" : "#FFFFFF"); }
QColor ThemeManager::titleBarBg() const        { return QColor(m_isDark ? "#181818" : "#F6F7F9"); }
QColor ThemeManager::activityBarBg() const     { return QColor(m_isDark ? "#181818" : "#F3F4F6"); }
QColor ThemeManager::sidebarBg() const         { return QColor(m_isDark ? "#181818" : "#F8F9FB"); }
QColor ThemeManager::sidebarSectionBg() const  { return QColor(m_isDark ? "#202020" : "#F1F3F6"); }
QColor ThemeManager::editorBg() const          { return QColor(m_isDark ? "#1F1F1F" : "#FFFFFF"); }
QColor ThemeManager::gutterBg() const          { return QColor(m_isDark ? "#1F1F1F" : "#FAFBFD"); }
QColor ThemeManager::tabBarBg() const          { return QColor(m_isDark ? "#181818" : "#F3F4F6"); }
QColor ThemeManager::tabActiveBg() const       { return QColor(m_isDark ? "#1F1F1F" : "#FFFFFF"); }
QColor ThemeManager::panelBg() const           { return QColor(m_isDark ? "#181818" : "#FFFFFF"); }
QColor ThemeManager::panelHeaderBg() const     { return QColor(m_isDark ? "#181818" : "#FAFBFD"); }
QColor ThemeManager::statusBarBg() const       { return QColor(m_isDark ? "#181818" : "#F6F7F9"); }
QColor ThemeManager::surfaceCard() const       { return QColor(m_isDark ? "#202020" : "#FAFBFD"); }
QColor ThemeManager::surfaceSubtle() const     { return QColor(m_isDark ? "#252526" : "#F8F9FB"); }
QColor ThemeManager::inputBg() const           { return QColor(m_isDark ? "#2A2A2A" : "#FFFFFF"); }
QColor ThemeManager::popupBg() const           { return QColor(m_isDark ? "#252526" : "#FFFFFF"); }
QColor ThemeManager::overlayScrim() const      { return QColor(m_isDark ? "#66000000" : "#400F172A"); }

QColor ThemeManager::border() const            { return QColor(m_isDark ? "#2B2B2B" : "#E5E7EB"); }
QColor ThemeManager::borderSubtle() const      { return QColor(m_isDark ? "#262626" : "#EEF0F3"); }
QColor ThemeManager::borderStrong() const      { return QColor(m_isDark ? "#3C3C3C" : "#D0D7DE"); }
QColor ThemeManager::hoverBg() const           { return QColor(m_isDark ? "#2A2D2E" : "#EAECEF"); }
QColor ThemeManager::activeItemBg() const      { return QColor(m_isDark ? "#04395E" : "#E6F0FC"); }
QColor ThemeManager::buttonBg() const          { return QColor(m_isDark ? "#2D2D2D" : "#F3F4F6"); }
QColor ThemeManager::buttonHoverBg() const     { return QColor(m_isDark ? "#383838" : "#EAECEF"); }

QColor ThemeManager::accent() const            { return QColor(m_isDark ? "#0078D4" : "#0066CC"); }
QColor ThemeManager::accentHover() const       { return QColor(m_isDark ? "#1A86D9" : "#0055B3"); }
QColor ThemeManager::accentSoft() const        { return QColor(m_isDark ? "#1A334D" : "#E8F1FC"); }
QColor ThemeManager::accentBorder() const      { return QColor(m_isDark ? "#2B5B84" : "#B6D4FA"); }
QColor ThemeManager::textPrimary() const       { return QColor(m_isDark ? "#CCCCCC" : "#1F2328"); }
QColor ThemeManager::textSecondary() const     { return QColor(m_isDark ? "#9D9D9D" : "#57606A"); }
QColor ThemeManager::textMuted() const         { return QColor(m_isDark ? "#6E7681" : "#8C959F"); }

QColor ThemeManager::success() const           { return QColor(m_isDark ? "#3FB950" : "#1A7F37"); }
QColor ThemeManager::successSoft() const       { return QColor(m_isDark ? "#173322" : "#E6F4EA"); }
QColor ThemeManager::warning() const           { return QColor(m_isDark ? "#E3B341" : "#B45309"); }
QColor ThemeManager::warningSoft() const       { return QColor(m_isDark ? "#3D2F10" : "#FEF3C7"); }
QColor ThemeManager::danger() const            { return QColor(m_isDark ? "#F14C4C" : "#CF222E"); }
QColor ThemeManager::dangerHover() const       { return QColor(m_isDark ? "#D93838" : "#B42318"); }
QColor ThemeManager::dangerSoft() const        { return QColor(m_isDark ? "#3D1D1E" : "#FCE8E6"); }

QColor ThemeManager::currentLineBg() const     { return QColor(m_isDark ? "#282828" : "#F3F7FD"); }
QColor ThemeManager::gutterActiveBg() const    { return QColor(m_isDark ? "#282828" : "#EEF4FC"); }
QColor ThemeManager::debugLineBg() const       { return QColor(m_isDark ? "#4A3F14" : "#FFF5B8"); }
QColor ThemeManager::selectionBg() const       { return QColor(m_isDark ? "#264F78" : "#CFE4FF"); }
QColor ThemeManager::caretColor() const        { return QColor(m_isDark ? "#3794FF" : "#0066CC"); }
QColor ThemeManager::bracketMatchBg() const    { return QColor(m_isDark ? "#2B4A6F" : "#D6E8FF"); }
QColor ThemeManager::bracketMatchBorder() const{ return QColor(m_isDark ? "#569CD6" : "#4A90E2"); }
QColor ThemeManager::bracketMismatchBg() const { return QColor(m_isDark ? "#4B1E21" : "#FCE8E6"); }
QColor ThemeManager::bracketMismatchBorder() const { return QColor(m_isDark ? "#F14C4C" : "#CF222E"); }
QColor ThemeManager::folderColor() const       { return QColor(m_isDark ? "#6CB6FF" : "#4B83CD"); }

QString ThemeManager::monoFont() const         { return QStringLiteral("Menlo"); }
