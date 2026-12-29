#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPoint>
#include <QQuickPaintedItem>
#include <QSocketNotifier>
#include <QTimer>
#include <QVector>
#include <QtQml/qqmlregistration.h>
#include <deque>

#include <sys/types.h>
#include <vterm.h>

class ToolchainManager;

class TerminalWidget : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY fontChanged)
    Q_PROPERTY(ToolchainManager *toolchainManager READ toolchainManager WRITE setToolchainManager NOTIFY toolchainManagerChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString terminalTitle READ terminalTitle NOTIFY terminalTitleChanged)
    Q_PROPERTY(int scrollbackCount READ scrollbackCount NOTIFY scrollStateChanged)
    Q_PROPERTY(int scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollStateChanged)
    Q_PROPERTY(int rows READ rows NOTIFY gridSizeChanged)
    Q_PROPERTY(int cols READ cols NOTIFY gridSizeChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)

public:
    explicit TerminalWidget(QQuickItem *parent = nullptr);
    ~TerminalWidget() override;

    bool darkMode() const;
    void setDarkMode(bool dark);

    QString fontFamily() const;
    void setFontFamily(const QString &family);

    int fontSize() const;
    void setFontSize(int size);

    ToolchainManager *toolchainManager() const;
    void setToolchainManager(ToolchainManager *manager);

    bool running() const;
    QString terminalTitle() const;
    int scrollbackCount() const;
    int scrollOffset() const;
    void setScrollOffset(int offset);
    int rows() const;
    int cols() const;
    bool hasSelection() const;

    Q_INVOKABLE void startShell(const QString &workingDirectory = QString());
    Q_INVOKABLE void stopShell();
    Q_INVOKABLE void restartShell(const QString &workingDirectory = QString());
    Q_INVOKABLE void sendText(const QString &text);
    Q_INVOKABLE void changeDirectory(const QString &dirPath);
    Q_INVOKABLE void clearTerminal();
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void pasteClipboard();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void scrollToBottom();

    void paint(QPainter *painter) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
    void darkModeChanged();
    void fontChanged();
    void toolchainManagerChanged();
    void runningChanged();
    void terminalTitleChanged();
    void scrollStateChanged();
    void gridSizeChanged();
    void selectionChanged();
    void contextMenuRequested(qreal x, qreal y);

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct ScrollbackCell {
        uint32_t chars[VTERM_MAX_CHARS_PER_CELL] = {0};
        uint8_t width = 1;
        VTermScreenCellAttrs attrs{};
        QColor fg;
        QColor bg;
        bool defaultFg = true;
        bool defaultBg = true;
    };

    struct GridPoint {
        int absRow = 0; // 0 .. scrollback.size() + rows - 1
        int col = 0;
        bool operator==(const GridPoint &o) const { return absRow == o.absRow && col == o.col; }
        bool operator!=(const GridPoint &o) const { return !(*this == o); }
        bool operator<(const GridPoint &o) const {
            return (absRow != o.absRow) ? (absRow < o.absRow) : (col < o.col);
        }
    };

    void initVTerm(int rows, int cols);
    void freeVTerm();
    void applyColorPalette();
    void updateFontMetrics();
    void syncGridSizeToGeometry();
    void updatePtyWinSize();
    void writeToPty(const char *data, size_t len);
    void writeToPty(const QByteArray &data);
    void readFromPty();
    void scheduleRepaint();

    QColor resolveColor(const VTermColor &col, bool isFg) const;
    QString cellText(const uint32_t *chars) const;
    GridPoint pixelToGrid(const QPointF &pos) const;
    bool isCellSelected(int absRow, int col) const;
    void clearSelection();
    QString selectedText() const;
    QString extractLineText(int absRow, int startCol, int endCol, bool trimTrailing) const;
    void selectWordAt(const GridPoint &gp);
    void selectLineAt(int absRow);

    // libvterm static callbacks
    static void cbOutput(const char *s, size_t len, void *user);
    static int cbDamage(VTermRect rect, void *user);
    static int cbMoveCursor(VTermPos pos, VTermPos oldpos, int visible, void *user);
    static int cbSetTermProp(VTermProp prop, VTermValue *val, void *user);
    static int cbBell(void *user);
    static int cbResize(int rows, int cols, void *user);
    static int cbSbPushLine(int cols, const VTermScreenCell *cells, void *user);
    static int cbSbPopLine(int cols, VTermScreenCell *cells, void *user);
    static int cbSbClear(void *user);

    VTerm *m_vterm = nullptr;
    VTermScreen *m_screen = nullptr;
    int m_rows = 24;
    int m_cols = 80;

    int m_masterFd = -1;
    pid_t m_childPid = -1;
    QSocketNotifier *m_readNotifier = nullptr;
    bool m_running = false;
    QString m_lastWorkingDir;

    ToolchainManager *m_toolchain = nullptr;
    bool m_darkMode = true;
    QString m_fontFamily = QStringLiteral("Menlo");
    int m_fontSize = 13;
    QFont m_font;
    qreal m_cellWidth = 8.0;
    qreal m_cellHeight = 17.0;
    qreal m_ascent = 13.0;

    QColor m_defaultBg;
    QColor m_defaultFg;
    QColor m_cursorColor;
    QColor m_selectionBg;

    VTermPos m_cursorPos{0, 0};
    bool m_cursorVisible = true;
    int m_cursorShape = VTERM_PROP_CURSORSHAPE_BLOCK;
    bool m_cursorBlinkVisible = true;
    QTimer m_cursorBlinkTimer;
    QTimer m_repaintTimer;

    bool m_altScreen = false;
    int m_mouseMode = VTERM_PROP_MOUSE_NONE;
    bool m_focusReport = false;
    QString m_title;
    QString m_pendingTitle;

    // Scrollback buffer (oldest at front, newest at back)
    std::deque<QVector<ScrollbackCell>> m_scrollback;
    static constexpr int kMaxScrollbackLines = 3000;
    int m_scrollOffset = 0; // lines scrolled up from bottom
    qreal m_wheelRemainder = 0.0;

    // Mouse selection state
    bool m_selecting = false;
    bool m_hasSelection = false;
    GridPoint m_selAnchor{0, 0};
    GridPoint m_selEnd{0, 0};
    QElapsedTimer m_clickTimer;
    int m_clickCount = 0;
    QPointF m_lastClickPos;

    // IME composition
    QString m_preeditText;
};
