#include "TerminalWidget.h"
#include "ToolchainManager.h"

#include <QClipboard>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QProcessEnvironment>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#ifdef Q_OS_MACOS
#include <util.h>
#else
#include <pty.h>
#endif

namespace {
constexpr qreal kPadX = 10.0;
constexpr qreal kPadY = 6.0;

struct Rgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

// VS Code Dark Modern ANSI 16-color palette
constexpr Rgb kDarkPalette[16] = {
    { 0x1E, 0x1E, 0x1E }, // 0  Black
    { 0xCD, 0x31, 0x31 }, // 1  Red
    { 0x0D, 0xBC, 0x79 }, // 2  Green
    { 0xE5, 0xE5, 0x10 }, // 3  Yellow
    { 0x24, 0x72, 0xC8 }, // 4  Blue
    { 0xBC, 0x3F, 0xBC }, // 5  Magenta
    { 0x11, 0xA8, 0xCD }, // 6  Cyan
    { 0xE5, 0xE5, 0xE5 }, // 7  White
    { 0x66, 0x66, 0x66 }, // 8  Bright Black
    { 0xF1, 0x4C, 0x4C }, // 9  Bright Red
    { 0x23, 0xD1, 0x8B }, // 10 Bright Green
    { 0xF5, 0xF5, 0x43 }, // 11 Bright Yellow
    { 0x3B, 0x8E, 0xEA }, // 12 Bright Blue
    { 0xD6, 0x70, 0xD6 }, // 13 Bright Magenta
    { 0x29, 0xB8, 0xDB }, // 14 Bright Cyan
    { 0xFF, 0xFF, 0xFF }  // 15 Bright White
};

// VS Code Light Modern ANSI 16-color palette
constexpr Rgb kLightPalette[16] = {
    { 0x00, 0x00, 0x00 }, // 0  Black
    { 0xCD, 0x31, 0x31 }, // 1  Red
    { 0x00, 0x80, 0x00 }, // 2  Green
    { 0x94, 0x98, 0x00 }, // 3  Yellow
    { 0x04, 0x51, 0xA5 }, // 4  Blue
    { 0xBC, 0x05, 0xBC }, // 5  Magenta
    { 0x05, 0x98, 0xBC }, // 6  Cyan
    { 0x55, 0x55, 0x55 }, // 7  White
    { 0x66, 0x66, 0x66 }, // 8  Bright Black
    { 0xCD, 0x31, 0x31 }, // 9  Bright Red
    { 0x14, 0xCE, 0x14 }, // 10 Bright Green
    { 0xB5, 0xBA, 0x00 }, // 11 Bright Yellow
    { 0x04, 0x51, 0xA5 }, // 12 Bright Blue
    { 0xBC, 0x05, 0xBC }, // 13 Bright Magenta
    { 0x05, 0x98, 0xBC }, // 14 Bright Cyan
    { 0xA5, 0xA5, 0xA5 }  // 15 Bright White
};

bool isWordChar(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('-')
        || ch == QLatin1Char('.') || ch == QLatin1Char('/') || ch == QLatin1Char('~');
}

QString shellSingleQuote(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}
} // namespace

TerminalWidget::TerminalWidget(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setFlag(ItemAcceptsInputMethod, true);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    setAntialiasing(false);
    setOpaquePainting(true);
    setCursor(Qt::IBeamCursor);

    updateFontMetrics();
    initVTerm(m_rows, m_cols);
    applyColorPalette();

    m_cursorBlinkTimer.setInterval(530);
    connect(&m_cursorBlinkTimer, &QTimer::timeout, this, [this]() {
        if (!hasActiveFocus() || !m_running)
            return;
        m_cursorBlinkVisible = !m_cursorBlinkVisible;
        update();
    });

    m_repaintTimer.setSingleShot(true);
    m_repaintTimer.setInterval(12);
    connect(&m_repaintTimer, &QTimer::timeout, this, [this]() {
        update();
    });
}

TerminalWidget::~TerminalWidget()
{
    stopShell();
    freeVTerm();
}

bool TerminalWidget::darkMode() const { return m_darkMode; }

void TerminalWidget::setDarkMode(bool dark)
{
    if (m_darkMode == dark)
        return;
    m_darkMode = dark;
    applyColorPalette();
    update();
    emit darkModeChanged();
}

QString TerminalWidget::fontFamily() const { return m_fontFamily; }

void TerminalWidget::setFontFamily(const QString &family)
{
    const QString cleaned = family.trimmed().isEmpty() ? QStringLiteral("Menlo") : family.trimmed();
    if (m_fontFamily == cleaned)
        return;
    m_fontFamily = cleaned;
    updateFontMetrics();
    syncGridSizeToGeometry();
    update();
    emit fontChanged();
}

int TerminalWidget::fontSize() const { return m_fontSize; }

void TerminalWidget::setFontSize(int size)
{
    const int clamped = qBound(9, size, 28);
    if (m_fontSize == clamped)
        return;
    m_fontSize = clamped;
    updateFontMetrics();
    syncGridSizeToGeometry();
    update();
    emit fontChanged();
}

ToolchainManager *TerminalWidget::toolchainManager() const { return m_toolchain; }

void TerminalWidget::setToolchainManager(ToolchainManager *manager)
{
    if (m_toolchain == manager)
        return;
    m_toolchain = manager;
    emit toolchainManagerChanged();
}

bool TerminalWidget::running() const { return m_running; }
QString TerminalWidget::terminalTitle() const { return m_title; }
int TerminalWidget::scrollbackCount() const { return static_cast<int>(m_scrollback.size()); }
int TerminalWidget::scrollOffset() const { return m_scrollOffset; }

void TerminalWidget::setScrollOffset(int offset)
{
    const int maxOff = m_altScreen ? 0 : static_cast<int>(m_scrollback.size());
    const int clamped = qBound(0, offset, maxOff);
    if (m_scrollOffset == clamped)
        return;
    m_scrollOffset = clamped;
    emit scrollStateChanged();
    update();
}

int TerminalWidget::rows() const { return m_rows; }
int TerminalWidget::cols() const { return m_cols; }
bool TerminalWidget::hasSelection() const { return m_hasSelection; }

void TerminalWidget::initVTerm(int rows, int cols)
{
    freeVTerm();
    m_rows = qMax(4, rows);
    m_cols = qMax(20, cols);
    m_vterm = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vterm, 1);
    vterm_output_set_callback(m_vterm, &TerminalWidget::cbOutput, this);

    m_screen = vterm_obtain_screen(m_vterm);
    static const VTermScreenCallbacks cbs = {
        &TerminalWidget::cbDamage,
        nullptr,
        &TerminalWidget::cbMoveCursor,
        &TerminalWidget::cbSetTermProp,
        &TerminalWidget::cbBell,
        &TerminalWidget::cbResize,
        &TerminalWidget::cbSbPushLine,
        &TerminalWidget::cbSbPopLine,
        &TerminalWidget::cbSbClear
    };
    vterm_screen_set_callbacks(m_screen, &cbs, this);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_enable_reflow(m_screen, true);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_reset(m_screen, 1);

    VTermState *state = vterm_obtain_state(m_vterm);
    vterm_state_set_bold_highbright(state, 1);

    m_cursorPos = {0, 0};
    m_cursorVisible = true;
    m_cursorShape = VTERM_PROP_CURSORSHAPE_BLOCK;
    m_altScreen = false;
    m_mouseMode = VTERM_PROP_MOUSE_NONE;
    m_focusReport = false;
}

void TerminalWidget::freeVTerm()
{
    if (m_vterm) {
        vterm_free(m_vterm);
        m_vterm = nullptr;
        m_screen = nullptr;
    }
}

void TerminalWidget::applyColorPalette()
{
    if (m_darkMode) {
        m_defaultBg = QColor(QStringLiteral("#181818"));
        m_defaultFg = QColor(QStringLiteral("#CCCCCC"));
        m_cursorColor = QColor(QStringLiteral("#AEAFAD"));
        m_selectionBg = QColor(QStringLiteral("#264F78"));
    } else {
        m_defaultBg = QColor(QStringLiteral("#FFFFFF"));
        m_defaultFg = QColor(QStringLiteral("#1F2328"));
        m_cursorColor = QColor(QStringLiteral("#005FB8"));
        m_selectionBg = QColor(QStringLiteral("#B6D7FF"));
    }

    if (!m_vterm || !m_screen)
        return;

    VTermColor fgCol, bgCol;
    vterm_color_rgb(&fgCol, uint8_t(m_defaultFg.red()), uint8_t(m_defaultFg.green()), uint8_t(m_defaultFg.blue()));
    vterm_color_rgb(&bgCol, uint8_t(m_defaultBg.red()), uint8_t(m_defaultBg.green()), uint8_t(m_defaultBg.blue()));
    vterm_screen_set_default_colors(m_screen, &fgCol, &bgCol);

    VTermState *state = vterm_obtain_state(m_vterm);
    const Rgb *pal = m_darkMode ? kDarkPalette : kLightPalette;
    for (int i = 0; i < 16; ++i) {
        VTermColor c;
        vterm_color_rgb(&c, pal[i].r, pal[i].g, pal[i].b);
        vterm_state_set_palette_color(state, i, &c);
    }
}

void TerminalWidget::updateFontMetrics()
{
    m_font = QFont(m_fontFamily);
    m_font.setPixelSize(m_fontSize);
    m_font.setStyleHint(QFont::Monospace);
    m_font.setFixedPitch(true);

    QFontMetricsF fm(m_font);
    m_cellWidth = qMax(5.0, fm.horizontalAdvance(QLatin1Char('M')));
    m_cellHeight = qMax(12.0, qCeil(fm.height()) + 2.0);
    m_ascent = fm.ascent() + 1.0;
}

void TerminalWidget::syncGridSizeToGeometry()
{
    if (width() <= 2 * kPadX || height() <= 2 * kPadY)
        return;

    const int newCols = qMax(20, int(std::floor((width() - 2.0 * kPadX) / m_cellWidth)));
    const int newRows = qMax(4, int(std::floor((height() - 2.0 * kPadY) / m_cellHeight)));
    if (newCols == m_cols && newRows == m_rows)
        return;

    m_cols = newCols;
    m_rows = newRows;
    clearSelection();

    if (m_vterm) {
        vterm_set_size(m_vterm, m_rows, m_cols);
        vterm_screen_flush_damage(m_screen);
    }
    updatePtyWinSize();
    emit gridSizeChanged();
    scheduleRepaint();
}

void TerminalWidget::updatePtyWinSize()
{
    if (m_masterFd < 0)
        return;
    struct winsize ws{};
    ws.ws_row = static_cast<unsigned short>(m_rows);
    ws.ws_col = static_cast<unsigned short>(m_cols);
    ws.ws_xpixel = static_cast<unsigned short>(qMax(0.0, width() - 2.0 * kPadX));
    ws.ws_ypixel = static_cast<unsigned short>(qMax(0.0, height() - 2.0 * kPadY));
    ::ioctl(m_masterFd, TIOCSWINSZ, &ws);
}

void TerminalWidget::startShell(const QString &workingDirectory)
{
    if (m_running)
        return;

    syncGridSizeToGeometry();

    QString cwd = workingDirectory.trimmed();
    if (cwd.isEmpty() || !QDir(cwd).exists())
        cwd = QDir::homePath();
    m_lastWorkingDir = cwd;

    // Prepare shell executable & login argv[0] before fork
    QString shellPath = qEnvironmentVariable("SHELL").trimmed();
    if (shellPath.isEmpty() || !QFileInfo::exists(shellPath) || !QFileInfo(shellPath).isExecutable()) {
        shellPath = QStringLiteral("/bin/zsh");
    }
    const QByteArray shellBytes = shellPath.toLocal8Bit();
    const QByteArray loginArg0 = QByteArray("-") + QFileInfo(shellPath).fileName().toLocal8Bit();
    const QByteArray cwdBytes = cwd.toLocal8Bit();

    // Build clean child environment (inheriting ToolchainManager PATH) before fork
    QProcessEnvironment env = m_toolchain
        ? m_toolchain->toolchainEnvironment()
        : QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));
    env.insert(QStringLiteral("TERM_PROGRAM"), QStringLiteral("TraceBay"));
    if (!env.value(QStringLiteral("LANG")).contains(QStringLiteral("UTF-8"), Qt::CaseInsensitive)) {
        env.insert(QStringLiteral("LANG"), QStringLiteral("en_US.UTF-8"));
    }
    env.remove(QStringLiteral("QML_DISABLE_DISK_CACHE"));

    const QStringList envList = env.toStringList();
    QVector<QByteArray> envStorage;
    envStorage.reserve(envList.size());
    for (const QString &entry : envList)
        envStorage.append(entry.toLocal8Bit());

    QVector<char *> envp;
    envp.reserve(envStorage.size() + 1);
    for (QByteArray &ba : envStorage)
        envp.append(ba.data());
    envp.append(nullptr);

    struct winsize ws{};
    ws.ws_row = static_cast<unsigned short>(m_rows);
    ws.ws_col = static_cast<unsigned short>(m_cols);
    ws.ws_xpixel = static_cast<unsigned short>(qMax(0.0, width() - 2.0 * kPadX));
    ws.ws_ypixel = static_cast<unsigned short>(qMax(0.0, height() - 2.0 * kPadY));

    int masterFd = -1;
    const pid_t pid = ::forkpty(&masterFd, nullptr, nullptr, &ws);
    if (pid < 0) {
        const QByteArray errMsg = QStringLiteral("\r\n[Terminal] 启动终端失败: %1\r\n")
                                      .arg(QString::fromLocal8Bit(std::strerror(errno)))
                                      .toUtf8();
        if (m_vterm) {
            vterm_input_write(m_vterm, errMsg.constData(), size_t(errMsg.size()));
            vterm_screen_flush_damage(m_screen);
        }
        scheduleRepaint();
        return;
    }

    if (pid == 0) {
        // Child process: strictly async-signal-safe calls only
        ::signal(SIGPIPE, SIG_DFL);
        ::signal(SIGINT, SIG_DFL);
        ::signal(SIGQUIT, SIG_DFL);
        ::signal(SIGTSTP, SIG_DFL);
        ::signal(SIGCHLD, SIG_DFL);

        if (!cwdBytes.isEmpty()) {
            (void)::chdir(cwdBytes.constData());
        }

        char *argv[2];
        argv[0] = const_cast<char *>(loginArg0.constData());
        argv[1] = nullptr;
        ::execve(shellBytes.constData(), argv, envp.data());
        ::_exit(127);
    }

    // Parent process
    int flags = ::fcntl(masterFd, F_GETFL, 0);
    if (flags >= 0)
        ::fcntl(masterFd, F_SETFL, flags | O_NONBLOCK);
    ::fcntl(masterFd, F_SETFD, FD_CLOEXEC);

    m_masterFd = masterFd;
    m_childPid = pid;
    m_running = true;

    m_readNotifier = new QSocketNotifier(m_masterFd, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this, &TerminalWidget::readFromPty);

    if (hasActiveFocus()) {
        m_cursorBlinkVisible = true;
        m_cursorBlinkTimer.start();
    }

    emit runningChanged();
    scheduleRepaint();
}

void TerminalWidget::stopShell()
{
    m_cursorBlinkTimer.stop();

    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        m_readNotifier->deleteLater();
        m_readNotifier = nullptr;
    }

    if (m_masterFd >= 0) {
        ::close(m_masterFd);
        m_masterFd = -1;
    }

    if (m_childPid > 0) {
        ::kill(-m_childPid, SIGHUP);
        ::kill(m_childPid, SIGHUP);

        int status = 0;
        bool exited = false;
        for (int i = 0; i < 15; ++i) {
            if (::waitpid(m_childPid, &status, WNOHANG) == m_childPid) {
                exited = true;
                break;
            }
            ::usleep(10000);
        }
        if (!exited) {
            ::kill(-m_childPid, SIGKILL);
            ::kill(m_childPid, SIGKILL);
            ::waitpid(m_childPid, &status, WNOHANG);
        }
        m_childPid = -1;
    }

    if (m_running) {
        m_running = false;
        emit runningChanged();
    }
}

void TerminalWidget::restartShell(const QString &workingDirectory)
{
    stopShell();
    m_scrollback.clear();
    m_scrollOffset = 0;
    clearSelection();
    initVTerm(m_rows, m_cols);
    applyColorPalette();
    emit scrollStateChanged();
    const QString targetDir = workingDirectory.trimmed().isEmpty() ? m_lastWorkingDir : workingDirectory;
    startShell(targetDir);
}

void TerminalWidget::sendText(const QString &text)
{
    if (!m_running || text.isEmpty())
        return;
    scrollToBottom();
    writeToPty(text.toUtf8());
}

void TerminalWidget::changeDirectory(const QString &dirPath)
{
    if (dirPath.trimmed().isEmpty() || !QDir(dirPath).exists())
        return;
    m_lastWorkingDir = dirPath;
    if (!m_running) {
        startShell(dirPath);
        return;
    }
    if (!m_altScreen) {
        // Leading space keeps command tidy; sends cd '<path>' + newline
        const QString cmd = QStringLiteral(" cd ") + shellSingleQuote(dirPath) + QLatin1Char('\n');
        sendText(cmd);
    }
}

void TerminalWidget::clearTerminal()
{
    m_scrollback.clear();
    m_scrollOffset = 0;
    clearSelection();
    emit scrollStateChanged();
    if (m_running && !m_altScreen) {
        // Send Ctrl+L so shell redraws prompt cleanly at top
        const char ctrlL = 0x0C;
        writeToPty(&ctrlL, 1);
    } else if (m_screen) {
        vterm_screen_reset(m_screen, 0);
        vterm_screen_flush_damage(m_screen);
    }
    scheduleRepaint();
}

void TerminalWidget::copySelection()
{
    if (!m_hasSelection)
        return;
    const QString txt = selectedText();
    if (!txt.isEmpty()) {
        if (QClipboard *cb = QGuiApplication::clipboard())
            cb->setText(txt);
    }
}

void TerminalWidget::pasteClipboard()
{
    if (!m_running || !m_vterm)
        return;
    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb)
        return;
    QString text = cb->text();
    if (text.isEmpty())
        return;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\r"));
    text.replace(QLatin1Char('\n'), QLatin1Char('\r'));

    scrollToBottom();
    clearSelection();
    vterm_keyboard_start_paste(m_vterm);
    writeToPty(text.toUtf8());
    vterm_keyboard_end_paste(m_vterm);
}

void TerminalWidget::selectAll()
{
    const int totalRows = static_cast<int>(m_scrollback.size()) + m_rows;
    if (totalRows <= 0 || m_cols <= 0)
        return;
    m_selAnchor = {0, 0};
    m_selEnd = {totalRows - 1, m_cols - 1};
    m_hasSelection = true;
    emit selectionChanged();
    update();
}

void TerminalWidget::scrollToBottom()
{
    if (m_scrollOffset != 0) {
        m_scrollOffset = 0;
        emit scrollStateChanged();
        update();
    }
}

void TerminalWidget::writeToPty(const char *data, size_t len)
{
    if (m_masterFd < 0 || !data || len == 0)
        return;

    size_t offset = 0;
    int retries = 0;
    while (offset < len && retries < 20) {
        const ssize_t n = ::write(m_masterFd, data + offset, len - offset);
        if (n > 0) {
            offset += size_t(n);
            retries = 0;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            ::usleep(2000);
            ++retries;
        } else {
            break;
        }
    }
}

void TerminalWidget::writeToPty(const QByteArray &data)
{
    writeToPty(data.constData(), size_t(data.size()));
}

void TerminalWidget::readFromPty()
{
    if (m_masterFd < 0 || !m_vterm)
        return;

    char buf[8192];
    bool gotData = false;
    bool eof = false;

    for (;;) {
        const ssize_t n = ::read(m_masterFd, buf, sizeof(buf));
        if (n > 0) {
            gotData = true;
            vterm_input_write(m_vterm, buf, size_t(n));
        } else if (n == 0) {
            eof = true;
            break;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            if (errno == EINTR)
                continue;
            // On macOS, PTY returns EIO when the slave side closes
            eof = true;
            break;
        }
    }

    if (gotData && m_screen) {
        vterm_screen_flush_damage(m_screen);
        scheduleRepaint();
    }

    if (eof) {
        stopShell();
        const QByteArray notice = QStringLiteral("\r\n\x1b[90m[终端进程已退出 — 按回车或点击“重启”重新打开]\x1b[0m\r\n").toUtf8();
        if (m_vterm && m_screen) {
            vterm_input_write(m_vterm, notice.constData(), size_t(notice.size()));
            vterm_screen_flush_damage(m_screen);
        }
        scheduleRepaint();
    }
}

void TerminalWidget::scheduleRepaint()
{
    if (!m_repaintTimer.isActive())
        m_repaintTimer.start();
}

// =============================================================================
// libvterm Callbacks
// =============================================================================
void TerminalWidget::cbOutput(const char *s, size_t len, void *user)
{
    auto *self = static_cast<TerminalWidget *>(user);
    self->writeToPty(s, len);
}

int TerminalWidget::cbDamage(VTermRect rect, void *user)
{
    Q_UNUSED(rect)
    auto *self = static_cast<TerminalWidget *>(user);
    self->scheduleRepaint();
    return 1;
}

int TerminalWidget::cbMoveCursor(VTermPos pos, VTermPos oldpos, int visible, void *user)
{
    Q_UNUSED(oldpos)
    auto *self = static_cast<TerminalWidget *>(user);
    self->m_cursorPos = pos;
    self->m_cursorVisible = (visible != 0);
    self->m_cursorBlinkVisible = true;
    self->scheduleRepaint();
    return 1;
}

int TerminalWidget::cbSetTermProp(VTermProp prop, VTermValue *val, void *user)
{
    auto *self = static_cast<TerminalWidget *>(user);
    switch (prop) {
    case VTERM_PROP_CURSORVISIBLE:
        self->m_cursorVisible = (val->boolean != 0);
        self->scheduleRepaint();
        break;
    case VTERM_PROP_CURSORSHAPE:
        self->m_cursorShape = val->number;
        self->scheduleRepaint();
        break;
    case VTERM_PROP_ALTSCREEN:
        self->m_altScreen = (val->boolean != 0);
        if (self->m_altScreen) {
            self->m_scrollOffset = 0;
            self->clearSelection();
            emit self->scrollStateChanged();
        }
        self->scheduleRepaint();
        break;
    case VTERM_PROP_MOUSE:
        self->m_mouseMode = val->number;
        break;
    case VTERM_PROP_FOCUSREPORT:
        self->m_focusReport = (val->boolean != 0);
        break;
    case VTERM_PROP_TITLE: {
        if (val->string.initial)
            self->m_pendingTitle.clear();
        self->m_pendingTitle.append(QString::fromUtf8(val->string.str, int(val->string.len)));
        if (val->string.final && self->m_title != self->m_pendingTitle) {
            self->m_title = self->m_pendingTitle;
            emit self->terminalTitleChanged();
        }
        break;
    }
    default:
        break;
    }
    return 1;
}

int TerminalWidget::cbBell(void *user)
{
    Q_UNUSED(user)
    return 1;
}

int TerminalWidget::cbResize(int rows, int cols, void *user)
{
    Q_UNUSED(rows)
    Q_UNUSED(cols)
    auto *self = static_cast<TerminalWidget *>(user);
    self->scheduleRepaint();
    return 1;
}

int TerminalWidget::cbSbPushLine(int cols, const VTermScreenCell *cells, void *user)
{
    auto *self = static_cast<TerminalWidget *>(user);
    QVector<ScrollbackCell> line;
    line.resize(cols);
    for (int i = 0; i < cols; ++i) {
        ScrollbackCell &dst = line[i];
        std::memcpy(dst.chars, cells[i].chars, sizeof(dst.chars));
        dst.width = uint8_t(qMax<int>(0, cells[i].width));
        dst.attrs = cells[i].attrs;
        dst.defaultFg = VTERM_COLOR_IS_DEFAULT_FG(&cells[i].fg);
        dst.defaultBg = VTERM_COLOR_IS_DEFAULT_BG(&cells[i].bg);
        if (!dst.defaultFg)
            dst.fg = self->resolveColor(cells[i].fg, true);
        if (!dst.defaultBg)
            dst.bg = self->resolveColor(cells[i].bg, false);
    }

    self->m_scrollback.push_back(std::move(line));
    if (static_cast<int>(self->m_scrollback.size()) > kMaxScrollbackLines) {
        self->m_scrollback.pop_front();
        if (self->m_hasSelection) {
            self->m_selAnchor.absRow = qMax(0, self->m_selAnchor.absRow - 1);
            self->m_selEnd.absRow = qMax(0, self->m_selEnd.absRow - 1);
        }
    } else if (self->m_scrollOffset > 0) {
        self->m_scrollOffset = qMin(self->m_scrollOffset + 1, static_cast<int>(self->m_scrollback.size()));
    }

    emit self->scrollStateChanged();
    return 1;
}

int TerminalWidget::cbSbPopLine(int cols, VTermScreenCell *cells, void *user)
{
    auto *self = static_cast<TerminalWidget *>(user);
    if (self->m_scrollback.empty())
        return 0;

    const QVector<ScrollbackCell> line = std::move(self->m_scrollback.back());
    self->m_scrollback.pop_back();

    for (int i = 0; i < cols; ++i) {
        std::memset(&cells[i], 0, sizeof(VTermScreenCell));
        if (i < line.size()) {
            const ScrollbackCell &src = line.at(i);
            std::memcpy(cells[i].chars, src.chars, sizeof(cells[i].chars));
            cells[i].width = char(src.width);
            cells[i].attrs = src.attrs;
            if (src.defaultFg) {
                cells[i].fg.type = VTERM_COLOR_DEFAULT_FG;
            } else {
                vterm_color_rgb(&cells[i].fg, uint8_t(src.fg.red()), uint8_t(src.fg.green()), uint8_t(src.fg.blue()));
            }
            if (src.defaultBg) {
                cells[i].bg.type = VTERM_COLOR_DEFAULT_BG;
            } else {
                vterm_color_rgb(&cells[i].bg, uint8_t(src.bg.red()), uint8_t(src.bg.green()), uint8_t(src.bg.blue()));
            }
        } else {
            cells[i].width = 1;
            cells[i].fg.type = VTERM_COLOR_DEFAULT_FG;
            cells[i].bg.type = VTERM_COLOR_DEFAULT_BG;
        }
    }

    if (self->m_scrollOffset > static_cast<int>(self->m_scrollback.size()))
        self->m_scrollOffset = static_cast<int>(self->m_scrollback.size());
    emit self->scrollStateChanged();
    return 1;
}

int TerminalWidget::cbSbClear(void *user)
{
    auto *self = static_cast<TerminalWidget *>(user);
    self->m_scrollback.clear();
    self->m_scrollOffset = 0;
    self->clearSelection();
    emit self->scrollStateChanged();
    return 1;
}

// =============================================================================
// Rendering
// =============================================================================
QColor TerminalWidget::resolveColor(const VTermColor &col, bool isFg) const
{
    if (isFg && VTERM_COLOR_IS_DEFAULT_FG(&col))
        return m_defaultFg;
    if (!isFg && VTERM_COLOR_IS_DEFAULT_BG(&col))
        return m_defaultBg;

    VTermColor tmp = col;
    if (m_screen)
        vterm_screen_convert_color_to_rgb(m_screen, &tmp);
    return QColor(tmp.rgb.red, tmp.rgb.green, tmp.rgb.blue);
}

QString TerminalWidget::cellText(const uint32_t *chars) const
{
    if (!chars || chars[0] == 0)
        return {};
    int len = 0;
    while (len < VTERM_MAX_CHARS_PER_CELL && chars[len] != 0)
        ++len;
    return QString::fromUcs4(reinterpret_cast<const char32_t *>(chars), len);
}

void TerminalWidget::paint(QPainter *painter)
{
    painter->setRenderHint(QPainter::TextAntialiasing, true);
    painter->fillRect(boundingRect(), m_defaultBg);

    if (!m_screen)
        return;

    const int sbCount = m_altScreen ? 0 : static_cast<int>(m_scrollback.size());
    const int effOffset = m_altScreen ? 0 : qBound(0, m_scrollOffset, sbCount);
    const int firstAbsRow = sbCount - effOffset;

    QFont drawFont = m_font;

    for (int r = 0; r < m_rows; ++r) {
        const int absRow = firstAbsRow + r;
        const qreal y = kPadY + r * m_cellHeight;

        for (int c = 0; c < m_cols; ) {
            uint32_t chars[VTERM_MAX_CHARS_PER_CELL] = {0};
            int cellW = 1;
            VTermScreenCellAttrs attrs{};
            QColor fg = m_defaultFg;
            QColor bg = m_defaultBg;
            bool isDefBg = true;

            if (absRow < sbCount) {
                const QVector<ScrollbackCell> &sbLine = m_scrollback[size_t(absRow)];
                if (c < sbLine.size()) {
                    const ScrollbackCell &sc = sbLine.at(c);
                    std::memcpy(chars, sc.chars, sizeof(chars));
                    cellW = qMax(1, int(sc.width));
                    attrs = sc.attrs;
                    fg = sc.defaultFg ? m_defaultFg : sc.fg;
                    bg = sc.defaultBg ? m_defaultBg : sc.bg;
                    isDefBg = sc.defaultBg;
                }
            } else {
                const int screenRow = absRow - sbCount;
                if (screenRow >= 0 && screenRow < m_rows) {
                    VTermScreenCell cell{};
                    vterm_screen_get_cell(m_screen, VTermPos{screenRow, c}, &cell);
                    std::memcpy(chars, cell.chars, sizeof(chars));
                    cellW = qMax(1, int(cell.width));
                    attrs = cell.attrs;
                    isDefBg = VTERM_COLOR_IS_DEFAULT_BG(&cell.bg);
                    fg = resolveColor(cell.fg, true);
                    bg = isDefBg ? m_defaultBg : resolveColor(cell.bg, false);
                }
            }

            if (attrs.reverse) {
                std::swap(fg, bg);
                isDefBg = false;
            }
            if (attrs.conceal) {
                fg = bg;
            }

            const bool selected = isCellSelected(absRow, c)
                                  || (cellW > 1 && isCellSelected(absRow, c + 1));
            const qreal x = kPadX + c * m_cellWidth;
            const qreal spanW = cellW * m_cellWidth;

            if (selected) {
                painter->fillRect(QRectF(x, y, spanW + 0.5, m_cellHeight), m_selectionBg);
            } else if (!isDefBg && bg != m_defaultBg) {
                painter->fillRect(QRectF(x, y, spanW + 0.5, m_cellHeight), bg);
            }

            const QString txt = cellText(chars);
            if (!txt.isEmpty() && !(txt.size() == 1 && txt.at(0) == QLatin1Char(' '))) {
                drawFont.setBold(attrs.bold != 0);
                drawFont.setItalic(attrs.italic != 0);
                painter->setFont(drawFont);
                painter->setPen(fg);
                painter->drawText(QPointF(x, y + m_ascent), txt);
            }

            if (attrs.underline != VTERM_UNDERLINE_OFF) {
                painter->setPen(QPen(fg, 1.0));
                const qreal uy = y + m_ascent + 2.0;
                painter->drawLine(QPointF(x, uy), QPointF(x + spanW, uy));
                if (attrs.underline == VTERM_UNDERLINE_DOUBLE) {
                    painter->drawLine(QPointF(x, uy + 2.0), QPointF(x + spanW, uy + 2.0));
                }
            }

            if (attrs.strike) {
                painter->setPen(QPen(fg, 1.0));
                const qreal sy = y + m_cellHeight * 0.5;
                painter->drawLine(QPointF(x, sy), QPointF(x + spanW, sy));
            }

            c += cellW;
        }
    }

    // Draw cursor when pinned to live bottom screen
    if (effOffset == 0 && m_cursorVisible
        && m_cursorPos.row >= 0 && m_cursorPos.row < m_rows
        && m_cursorPos.col >= 0 && m_cursorPos.col < m_cols) {
        const qreal cx = kPadX + m_cursorPos.col * m_cellWidth;
        const qreal cy = kPadY + m_cursorPos.row * m_cellHeight;

        VTermScreenCell curCell{};
        vterm_screen_get_cell(m_screen, m_cursorPos, &curCell);
        const int curW = qMax(1, int(curCell.width));
        const qreal cw = curW * m_cellWidth;

        if (!hasActiveFocus()) {
            painter->setPen(QPen(m_cursorColor, 1.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(QRectF(cx + 0.5, cy + 0.5, cw - 1.0, m_cellHeight - 1.0));
        } else if (m_cursorBlinkVisible) {
            if (m_cursorShape == VTERM_PROP_CURSORSHAPE_BAR_LEFT) {
                painter->fillRect(QRectF(cx, cy + 1.0, 2.0, m_cellHeight - 2.0), m_cursorColor);
            } else if (m_cursorShape == VTERM_PROP_CURSORSHAPE_UNDERLINE) {
                painter->fillRect(QRectF(cx, cy + m_cellHeight - 2.5, cw, 2.0), m_cursorColor);
            } else {
                painter->fillRect(QRectF(cx, cy, cw, m_cellHeight), m_cursorColor);
                const QString ch = cellText(curCell.chars);
                if (!ch.isEmpty() && !(ch.size() == 1 && ch.at(0) == QLatin1Char(' '))) {
                    drawFont.setBold(curCell.attrs.bold != 0);
                    drawFont.setItalic(curCell.attrs.italic != 0);
                    painter->setFont(drawFont);
                    painter->setPen(m_defaultBg);
                    painter->drawText(QPointF(cx, cy + m_ascent), ch);
                }
            }
        }

        // Draw IME preedit text inline if composing (e.g. macOS Pinyin)
        if (!m_preeditText.isEmpty()) {
            QFont preFont = m_font;
            preFont.setUnderline(true);
            QFontMetricsF pfm(preFont);
            const qreal pw = pfm.horizontalAdvance(m_preeditText) + 4.0;
            painter->fillRect(QRectF(cx, cy, pw, m_cellHeight), m_defaultBg);
            painter->setFont(preFont);
            painter->setPen(m_defaultFg);
            painter->drawText(QPointF(cx + 2.0, cy + m_ascent), m_preeditText);
        }
    }
}

// =============================================================================
// Geometry, Focus & Input Method
// =============================================================================
void TerminalWidget::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        syncGridSizeToGeometry();
}

void TerminalWidget::focusInEvent(QFocusEvent *event)
{
    QQuickPaintedItem::focusInEvent(event);
    m_cursorBlinkVisible = true;
    if (m_running)
        m_cursorBlinkTimer.start();
    if (m_vterm && m_focusReport)
        vterm_state_focus_in(vterm_obtain_state(m_vterm));
    update();
}

void TerminalWidget::focusOutEvent(QFocusEvent *event)
{
    QQuickPaintedItem::focusOutEvent(event);
    m_cursorBlinkTimer.stop();
    m_preeditText.clear();
    if (m_vterm && m_focusReport)
        vterm_state_focus_out(vterm_obtain_state(m_vterm));
    update();
}

QVariant TerminalWidget::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (query == Qt::ImCursorRectangle) {
        const qreal cx = kPadX + m_cursorPos.col * m_cellWidth;
        const qreal cy = kPadY + m_cursorPos.row * m_cellHeight;
        return QRectF(cx, cy, m_cellWidth, m_cellHeight);
    }
    if (query == Qt::ImEnabled)
        return true;
    return QQuickPaintedItem::inputMethodQuery(query);
}

void TerminalWidget::inputMethodEvent(QInputMethodEvent *event)
{
    m_preeditText = event->preeditString();
    const QString commit = event->commitString();
    if (!commit.isEmpty() && m_running) {
        scrollToBottom();
        clearSelection();
        writeToPty(commit.toUtf8());
    }
    update();
    event->accept();
}

bool TerminalWidget::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        auto *ke = static_cast<QKeyEvent *>(event);
        const Qt::KeyboardModifiers mods = ke->modifiers();
        const int key = ke->key();

#ifdef Q_OS_MACOS
        const bool isCmd = (mods & Qt::ControlModifier);
        const bool isCtrl = (mods & Qt::MetaModifier);
#else
        const bool isCmd = false;
        const bool isCtrl = (mods & Qt::ControlModifier);
#endif

        // Claim terminal navigation, Tab, Escape, Ctrl+key, and Cmd+C/V/A/K
        if (key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Escape
            || isCtrl
            || (isCmd && (key == Qt::Key_C || key == Qt::Key_V || key == Qt::Key_A || key == Qt::Key_K))) {
            ke->accept();
            return true;
        }
    }
    return QQuickPaintedItem::event(event);
}

void TerminalWidget::keyPressEvent(QKeyEvent *event)
{
    const int key = event->key();
    const Qt::KeyboardModifiers mods = event->modifiers();

#ifdef Q_OS_MACOS
    const bool isCmd = (mods & Qt::ControlModifier);
    const bool isCtrl = (mods & Qt::MetaModifier);
#else
    const bool isCmd = false;
    const bool isCtrl = (mods & Qt::ControlModifier);
#endif
    const bool isAlt = (mods & Qt::AltModifier);
    const bool isShift = (mods & Qt::ShiftModifier);

    // Local macOS clipboard & clear shortcuts (Cmd+C / Cmd+V / Cmd+A / Cmd+K)
    if (isCmd && !isCtrl && !isAlt) {
        if (key == Qt::Key_C) {
            copySelection();
            event->accept();
            return;
        }
        if (key == Qt::Key_V) {
            pasteClipboard();
            event->accept();
            return;
        }
        if (key == Qt::Key_A) {
            selectAll();
            event->accept();
            return;
        }
        if (key == Qt::Key_K) {
            clearTerminal();
            event->accept();
            return;
        }
        // Let other Cmd shortcuts (Cmd+S, Cmd+B, Cmd+Q, etc.) propagate to the IDE
        event->ignore();
        return;
    }

    // Shift+PageUp / Shift+PageDown for scrollback navigation in normal screen
    if (isShift && !m_altScreen && (key == Qt::Key_PageUp || key == Qt::Key_PageDown)) {
        const int step = qMax(1, m_rows - 2);
        setScrollOffset(m_scrollOffset + (key == Qt::Key_PageUp ? step : -step));
        event->accept();
        return;
    }

    // Ignore pure modifier key presses
    if (key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Meta || key == Qt::Key_Alt) {
        event->accept();
        return;
    }

    // Restart shell on Enter if previous shell exited
    if (!m_running) {
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            restartShell(m_lastWorkingDir);
            event->accept();
            return;
        }
        event->accept();
        return;
    }

    if (!m_vterm) {
        event->accept();
        return;
    }

    scrollToBottom();
    clearSelection();
    m_cursorBlinkVisible = true;
    m_cursorBlinkTimer.start();

    VTermModifier vmod = VTERM_MOD_NONE;
    if (isShift) vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_SHIFT);
    if (isAlt)   vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_ALT);
    if (isCtrl)  vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_CTRL);

    // Map special keys via libvterm so application cursor / keypad modes work properly (vim, htop, zsh)
    VTermKey vkey = VTERM_KEY_NONE;
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:     vkey = VTERM_KEY_ENTER; break;
    case Qt::Key_Tab:       vkey = VTERM_KEY_TAB; break;
    case Qt::Key_Backtab:   vkey = VTERM_KEY_TAB; vmod = static_cast<VTermModifier>(vmod | VTERM_MOD_SHIFT); break;
    case Qt::Key_Backspace: vkey = VTERM_KEY_BACKSPACE; break;
    case Qt::Key_Escape:    vkey = VTERM_KEY_ESCAPE; break;
    case Qt::Key_Up:        vkey = VTERM_KEY_UP; break;
    case Qt::Key_Down:      vkey = VTERM_KEY_DOWN; break;
    case Qt::Key_Left:      vkey = VTERM_KEY_LEFT; break;
    case Qt::Key_Right:     vkey = VTERM_KEY_RIGHT; break;
    case Qt::Key_Insert:    vkey = VTERM_KEY_INS; break;
    case Qt::Key_Delete:    vkey = VTERM_KEY_DEL; break;
    case Qt::Key_Home:      vkey = VTERM_KEY_HOME; break;
    case Qt::Key_End:       vkey = VTERM_KEY_END; break;
    case Qt::Key_PageUp:    vkey = VTERM_KEY_PAGEUP; break;
    case Qt::Key_PageDown:  vkey = VTERM_KEY_PAGEDOWN; break;
    default:
        if (key >= Qt::Key_F1 && key <= Qt::Key_F12) {
            vkey = static_cast<VTermKey>(VTERM_KEY_FUNCTION(key - Qt::Key_F1 + 1));
        }
        break;
    }

    if (vkey != VTERM_KEY_NONE) {
        // macOS Option+Backspace -> ESC + DEL (delete previous word in zsh/bash)
        if (vkey == VTERM_KEY_BACKSPACE && isAlt && !isCtrl) {
            const char seq[2] = { '\x1b', '\x7f' };
            writeToPty(seq, 2);
        } else {
            vterm_keyboard_key(m_vterm, vkey, vmod);
        }
        event->accept();
        return;
    }

    // Control key combinations (Ctrl+A..Z, Ctrl+[, Ctrl+\, Ctrl+], Ctrl+^, Ctrl+_, Ctrl+Space)
    if (isCtrl) {
        char ctrlByte = 0;
        bool hasCtrl = false;
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            ctrlByte = char(key - Qt::Key_A + 1);
            hasCtrl = true;
        } else if (key == Qt::Key_Space || key == Qt::Key_At || key == Qt::Key_2) {
            ctrlByte = 0x00;
            hasCtrl = true;
        } else if (key == Qt::Key_BracketLeft) {
            ctrlByte = 0x1B;
            hasCtrl = true;
        } else if (key == Qt::Key_Backslash) {
            ctrlByte = 0x1C;
            hasCtrl = true;
        } else if (key == Qt::Key_BracketRight) {
            ctrlByte = 0x1D;
            hasCtrl = true;
        } else if (key == Qt::Key_AsciiCircum || key == Qt::Key_6) {
            ctrlByte = 0x1E;
            hasCtrl = true;
        } else if (key == Qt::Key_Underscore || key == Qt::Key_Minus) {
            ctrlByte = 0x1F;
            hasCtrl = true;
        }

        if (hasCtrl) {
            if (isAlt) {
                const char esc = '\x1b';
                writeToPty(&esc, 1);
            }
            writeToPty(&ctrlByte, 1);
            event->accept();
            return;
        }
    }

    // Printable Unicode text
    const QString text = event->text();
    if (!text.isEmpty()) {
        writeToPty(text.toUtf8());
    }
    event->accept();
}

// =============================================================================
// Mouse Selection, Scrolling & Terminal Mouse Reporting
// =============================================================================
TerminalWidget::GridPoint TerminalWidget::pixelToGrid(const QPointF &pos) const
{
    const int sbCount = m_altScreen ? 0 : static_cast<int>(m_scrollback.size());
    const int effOffset = m_altScreen ? 0 : qBound(0, m_scrollOffset, sbCount);
    const int row = qBound(0, int(std::floor((pos.y() - kPadY) / m_cellHeight)), m_rows - 1);
    const int col = qBound(0, int(std::floor((pos.x() - kPadX) / m_cellWidth)), m_cols - 1);
    return GridPoint{sbCount - effOffset + row, col};
}

bool TerminalWidget::isCellSelected(int absRow, int col) const
{
    if (!m_hasSelection)
        return false;
    GridPoint a = m_selAnchor;
    GridPoint b = m_selEnd;
    if (b < a)
        std::swap(a, b);
    GridPoint p{absRow, col};
    return !(p < a) && !(b < p);
}

void TerminalWidget::clearSelection()
{
    m_selecting = false;
    if (m_hasSelection) {
        m_hasSelection = false;
        emit selectionChanged();
        update();
    }
}

QString TerminalWidget::extractLineText(int absRow, int startCol, int endCol, bool trimTrailing) const
{
    const int sbCount = m_altScreen ? 0 : static_cast<int>(m_scrollback.size());
    QString line;
    const int c0 = qMax(0, startCol);
    const int c1 = qMin(m_cols - 1, endCol);

    for (int c = c0; c <= c1; ) {
        if (absRow < sbCount) {
            const QVector<ScrollbackCell> &sbLine = m_scrollback[size_t(absRow)];
            if (c < sbLine.size()) {
                const ScrollbackCell &sc = sbLine.at(c);
                const QString ch = cellText(sc.chars);
                line.append(ch.isEmpty() ? QStringLiteral(" ") : ch);
                c += qMax(1, int(sc.width));
            } else {
                line.append(QLatin1Char(' '));
                ++c;
            }
        } else {
            const int screenRow = absRow - sbCount;
            if (m_screen && screenRow >= 0 && screenRow < m_rows) {
                VTermScreenCell cell{};
                vterm_screen_get_cell(m_screen, VTermPos{screenRow, c}, &cell);
                const QString ch = cellText(cell.chars);
                line.append(ch.isEmpty() ? QStringLiteral(" ") : ch);
                c += qMax(1, int(cell.width));
            } else {
                ++c;
            }
        }
    }

    if (trimTrailing) {
        while (line.endsWith(QLatin1Char(' ')))
            line.chop(1);
    }
    return line;
}

QString TerminalWidget::selectedText() const
{
    if (!m_hasSelection)
        return {};
    GridPoint a = m_selAnchor;
    GridPoint b = m_selEnd;
    if (b < a)
        std::swap(a, b);

    if (a.absRow == b.absRow)
        return extractLineText(a.absRow, a.col, b.col, true);

    QStringList lines;
    for (int r = a.absRow; r <= b.absRow; ++r) {
        const int c0 = (r == a.absRow) ? a.col : 0;
        const int c1 = (r == b.absRow) ? b.col : (m_cols - 1);
        lines.append(extractLineText(r, c0, c1, true));
    }
    return lines.join(QLatin1Char('\n'));
}

void TerminalWidget::selectWordAt(const GridPoint &gp)
{
    const QString fullLine = extractLineText(gp.absRow, 0, m_cols - 1, false);
    if (fullLine.isEmpty())
        return;

    // Map cell col roughly to character index (handles ASCII & CJK)
    const int sbCount = m_altScreen ? 0 : static_cast<int>(m_scrollback.size());
    auto charAtCol = [&](int col) -> QChar {
        if (col < 0 || col >= m_cols)
            return QLatin1Char(' ');
        if (gp.absRow < sbCount) {
            const auto &sbLine = m_scrollback[size_t(gp.absRow)];
            if (col < sbLine.size() && sbLine[col].chars[0] != 0)
                return QChar(sbLine[col].chars[0]);
            return QLatin1Char(' ');
        }
        const int screenRow = gp.absRow - sbCount;
        if (m_screen && screenRow >= 0 && screenRow < m_rows) {
            VTermScreenCell cell{};
            vterm_screen_get_cell(m_screen, VTermPos{screenRow, col}, &cell);
            if (cell.chars[0] != 0)
                return QChar(cell.chars[0]);
        }
        return QLatin1Char(' ');
    };

    const bool targetIsWord = isWordChar(charAtCol(gp.col));
    int left = gp.col;
    int right = gp.col;
    while (left > 0 && isWordChar(charAtCol(left - 1)) == targetIsWord)
        --left;
    while (right + 1 < m_cols && isWordChar(charAtCol(right + 1)) == targetIsWord)
        ++right;

    m_selAnchor = {gp.absRow, left};
    m_selEnd = {gp.absRow, right};
    m_hasSelection = true;
    emit selectionChanged();
    update();
}

void TerminalWidget::selectLineAt(int absRow)
{
    m_selAnchor = {absRow, 0};
    m_selEnd = {absRow, m_cols - 1};
    m_hasSelection = true;
    emit selectionChanged();
    update();
}

void TerminalWidget::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();

    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(event->position().x(), event->position().y());
        event->accept();
        return;
    }

    // Forward mouse events to TUI apps (vim / htop / tmux) when requested and Shift is not held
    if (m_mouseMode != VTERM_PROP_MOUSE_NONE && m_vterm && !(event->modifiers() & Qt::ShiftModifier)) {
        const int row = qBound(0, int(std::floor((event->position().y() - kPadY) / m_cellHeight)), m_rows - 1);
        const int col = qBound(0, int(std::floor((event->position().x() - kPadX) / m_cellWidth)), m_cols - 1);
        const int btn = (event->button() == Qt::LeftButton) ? 1 : ((event->button() == Qt::MiddleButton) ? 2 : 3);
        vterm_mouse_move(m_vterm, row, col, VTERM_MOD_NONE);
        vterm_mouse_button(m_vterm, btn, true, VTERM_MOD_NONE);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        const qint64 elapsed = m_clickTimer.isValid() ? m_clickTimer.elapsed() : 1000;
        const qreal dist = (event->position() - m_lastClickPos).manhattanLength();
        if (elapsed < 400 && dist < 8.0) {
            m_clickCount = (m_clickCount % 3) + 1;
        } else {
            m_clickCount = 1;
        }
        m_clickTimer.restart();
        m_lastClickPos = event->position();

        const GridPoint gp = pixelToGrid(event->position());
        if (m_clickCount == 2) {
            m_selecting = false;
            selectWordAt(gp);
        } else if (m_clickCount == 3) {
            m_selecting = false;
            selectLineAt(gp.absRow);
        } else {
            m_selecting = true;
            m_selAnchor = gp;
            m_selEnd = gp;
            if (m_hasSelection) {
                m_hasSelection = false;
                emit selectionChanged();
            }
            update();
        }
        event->accept();
        return;
    }

    event->accept();
}

void TerminalWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_mouseMode >= VTERM_PROP_MOUSE_DRAG && m_vterm && !(event->modifiers() & Qt::ShiftModifier)) {
        const int row = qBound(0, int(std::floor((event->position().y() - kPadY) / m_cellHeight)), m_rows - 1);
        const int col = qBound(0, int(std::floor((event->position().x() - kPadX) / m_cellWidth)), m_cols - 1);
        vterm_mouse_move(m_vterm, row, col, VTERM_MOD_NONE);
        event->accept();
        return;
    }

    if (m_selecting && (event->buttons() & Qt::LeftButton)) {
        const GridPoint gp = pixelToGrid(event->position());
        if (gp != m_selEnd) {
            m_selEnd = gp;
            const bool nowHas = (m_selAnchor != m_selEnd);
            if (nowHas != m_hasSelection) {
                m_hasSelection = nowHas;
                emit selectionChanged();
            }
            update();
        }
    }
    event->accept();
}

void TerminalWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_mouseMode != VTERM_PROP_MOUSE_NONE && m_vterm && !(event->modifiers() & Qt::ShiftModifier)) {
        const int row = qBound(0, int(std::floor((event->position().y() - kPadY) / m_cellHeight)), m_rows - 1);
        const int col = qBound(0, int(std::floor((event->position().x() - kPadX) / m_cellWidth)), m_cols - 1);
        const int btn = (event->button() == Qt::LeftButton) ? 1 : ((event->button() == Qt::MiddleButton) ? 2 : 3);
        vterm_mouse_move(m_vterm, row, col, VTERM_MOD_NONE);
        vterm_mouse_button(m_vterm, btn, false, VTERM_MOD_NONE);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_selecting = false;
    }
    event->accept();
}

void TerminalWidget::wheelEvent(QWheelEvent *event)
{
    qreal deltaLines = 0.0;
    if (!event->pixelDelta().isNull()) {
        m_wheelRemainder += event->pixelDelta().y() / m_cellHeight;
        deltaLines = std::trunc(m_wheelRemainder);
        m_wheelRemainder -= deltaLines;
    } else if (!event->angleDelta().isNull()) {
        deltaLines = (event->angleDelta().y() / 120.0) * 3.0;
    }

    const int lines = int(deltaLines);
    if (lines == 0) {
        event->accept();
        return;
    }

    // In TUI mouse mode, send wheel buttons (4=up, 5=down)
    if (m_mouseMode != VTERM_PROP_MOUSE_NONE && m_vterm) {
        const int row = qBound(0, int(std::floor((event->position().y() - kPadY) / m_cellHeight)), m_rows - 1);
        const int col = qBound(0, int(std::floor((event->position().x() - kPadX) / m_cellWidth)), m_cols - 1);
        const int btn = (lines > 0) ? 4 : 5;
        const int count = qMin(5, qAbs(lines));
        vterm_mouse_move(m_vterm, row, col, VTERM_MOD_NONE);
        for (int i = 0; i < count; ++i)
            vterm_mouse_button(m_vterm, btn, true, VTERM_MOD_NONE);
        event->accept();
        return;
    }

    // In alternate screen (less, vim, git log), translate wheel into Up/Down arrow keys
    if (m_altScreen && m_vterm && m_running) {
        const VTermKey k = (lines > 0) ? VTERM_KEY_UP : VTERM_KEY_DOWN;
        const int count = qMin(5, qAbs(lines));
        for (int i = 0; i < count; ++i)
            vterm_keyboard_key(m_vterm, k, VTERM_MOD_NONE);
        event->accept();
        return;
    }

    // Normal screen: scroll through scrollback history
    setScrollOffset(m_scrollOffset + lines);
    event->accept();
}
