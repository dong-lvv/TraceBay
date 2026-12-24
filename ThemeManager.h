#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class ThemeManager : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Theme)
    QML_SINGLETON

    Q_PROPERTY(bool isDark READ isDark WRITE setDark NOTIFY themeChanged)
    Q_PROPERTY(QString themeName READ themeName NOTIFY themeChanged)

    // Core surfaces (VS Code Dark Modern / Light Modern)
    Q_PROPERTY(QColor windowBg READ windowBg NOTIFY themeChanged)
    Q_PROPERTY(QColor titleBarBg READ titleBarBg NOTIFY themeChanged)
    Q_PROPERTY(QColor activityBarBg READ activityBarBg NOTIFY themeChanged)
    Q_PROPERTY(QColor sidebarBg READ sidebarBg NOTIFY themeChanged)
    Q_PROPERTY(QColor sidebarSectionBg READ sidebarSectionBg NOTIFY themeChanged)
    Q_PROPERTY(QColor editorBg READ editorBg NOTIFY themeChanged)
    Q_PROPERTY(QColor gutterBg READ gutterBg NOTIFY themeChanged)
    Q_PROPERTY(QColor tabBarBg READ tabBarBg NOTIFY themeChanged)
    Q_PROPERTY(QColor tabActiveBg READ tabActiveBg NOTIFY themeChanged)
    Q_PROPERTY(QColor panelBg READ panelBg NOTIFY themeChanged)
    Q_PROPERTY(QColor panelHeaderBg READ panelHeaderBg NOTIFY themeChanged)
    Q_PROPERTY(QColor statusBarBg READ statusBarBg NOTIFY themeChanged)
    Q_PROPERTY(QColor surfaceCard READ surfaceCard NOTIFY themeChanged)
    Q_PROPERTY(QColor surfaceSubtle READ surfaceSubtle NOTIFY themeChanged)
    Q_PROPERTY(QColor inputBg READ inputBg NOTIFY themeChanged)
    Q_PROPERTY(QColor popupBg READ popupBg NOTIFY themeChanged)
    Q_PROPERTY(QColor overlayScrim READ overlayScrim NOTIFY themeChanged)

    // Borders & interaction states
    Q_PROPERTY(QColor border READ border NOTIFY themeChanged)
    Q_PROPERTY(QColor borderSubtle READ borderSubtle NOTIFY themeChanged)
    Q_PROPERTY(QColor borderStrong READ borderStrong NOTIFY themeChanged)
    Q_PROPERTY(QColor hoverBg READ hoverBg NOTIFY themeChanged)
    Q_PROPERTY(QColor activeItemBg READ activeItemBg NOTIFY themeChanged)
    Q_PROPERTY(QColor buttonBg READ buttonBg NOTIFY themeChanged)
    Q_PROPERTY(QColor buttonHoverBg READ buttonHoverBg NOTIFY themeChanged)

    // Accent & text
    Q_PROPERTY(QColor accent READ accent NOTIFY themeChanged)
    Q_PROPERTY(QColor accentHover READ accentHover NOTIFY themeChanged)
    Q_PROPERTY(QColor accentSoft READ accentSoft NOTIFY themeChanged)
    Q_PROPERTY(QColor accentBorder READ accentBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor textPrimary READ textPrimary NOTIFY themeChanged)
    Q_PROPERTY(QColor textSecondary READ textSecondary NOTIFY themeChanged)
    Q_PROPERTY(QColor textMuted READ textMuted NOTIFY themeChanged)

    // Semantic statuses
    Q_PROPERTY(QColor success READ success NOTIFY themeChanged)
    Q_PROPERTY(QColor successSoft READ successSoft NOTIFY themeChanged)
    Q_PROPERTY(QColor warning READ warning NOTIFY themeChanged)
    Q_PROPERTY(QColor warningSoft READ warningSoft NOTIFY themeChanged)
    Q_PROPERTY(QColor danger READ danger NOTIFY themeChanged)
    Q_PROPERTY(QColor dangerHover READ dangerHover NOTIFY themeChanged)
    Q_PROPERTY(QColor dangerSoft READ dangerSoft NOTIFY themeChanged)

    // Editor highlights
    Q_PROPERTY(QColor currentLineBg READ currentLineBg NOTIFY themeChanged)
    Q_PROPERTY(QColor gutterActiveBg READ gutterActiveBg NOTIFY themeChanged)
    Q_PROPERTY(QColor debugLineBg READ debugLineBg NOTIFY themeChanged)
    Q_PROPERTY(QColor selectionBg READ selectionBg NOTIFY themeChanged)
    Q_PROPERTY(QColor caretColor READ caretColor NOTIFY themeChanged)
    Q_PROPERTY(QColor bracketMatchBg READ bracketMatchBg NOTIFY themeChanged)
    Q_PROPERTY(QColor bracketMatchBorder READ bracketMatchBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor bracketMismatchBg READ bracketMismatchBg NOTIFY themeChanged)
    Q_PROPERTY(QColor bracketMismatchBorder READ bracketMismatchBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor folderColor READ folderColor NOTIFY themeChanged)

    Q_PROPERTY(QString monoFont READ monoFont CONSTANT)

public:
    explicit ThemeManager(QObject *parent = nullptr);

    bool isDark() const;
    Q_INVOKABLE void setDark(bool dark);
    QString themeName() const;

    Q_INVOKABLE void toggleTheme();
    Q_INVOKABLE void syncNativeAppearance();

    QColor windowBg() const;
    QColor titleBarBg() const;
    QColor activityBarBg() const;
    QColor sidebarBg() const;
    QColor sidebarSectionBg() const;
    QColor editorBg() const;
    QColor gutterBg() const;
    QColor tabBarBg() const;
    QColor tabActiveBg() const;
    QColor panelBg() const;
    QColor panelHeaderBg() const;
    QColor statusBarBg() const;
    QColor surfaceCard() const;
    QColor surfaceSubtle() const;
    QColor inputBg() const;
    QColor popupBg() const;
    QColor overlayScrim() const;

    QColor border() const;
    QColor borderSubtle() const;
    QColor borderStrong() const;
    QColor hoverBg() const;
    QColor activeItemBg() const;
    QColor buttonBg() const;
    QColor buttonHoverBg() const;

    QColor accent() const;
    QColor accentHover() const;
    QColor accentSoft() const;
    QColor accentBorder() const;
    QColor textPrimary() const;
    QColor textSecondary() const;
    QColor textMuted() const;

    QColor success() const;
    QColor successSoft() const;
    QColor warning() const;
    QColor warningSoft() const;
    QColor danger() const;
    QColor dangerHover() const;
    QColor dangerSoft() const;

    QColor currentLineBg() const;
    QColor gutterActiveBg() const;
    QColor debugLineBg() const;
    QColor selectionBg() const;
    QColor caretColor() const;
    QColor bracketMatchBg() const;
    QColor bracketMatchBorder() const;
    QColor bracketMismatchBg() const;
    QColor bracketMismatchBorder() const;
    QColor folderColor() const;

    QString monoFont() const;

signals:
    void themeChanged();

private:
    bool m_isDark = false;
};
