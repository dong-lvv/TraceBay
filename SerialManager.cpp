#include "SerialManager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#ifdef Q_OS_MACOS
#include <IOKit/serial/ioss.h>
#endif

namespace {
constexpr int kMaxReceiveChars = 200000;

int portPriority(const QString &name)
{
    const QString lower = name.toLower();
    if (lower.contains(QStringLiteral("usbmodem"))
        || lower.contains(QStringLiteral("usbserial"))
        || lower.contains(QStringLiteral("wchusbserial"))
        || lower.contains(QStringLiteral("slab_usbtouart"))
        || lower.contains(QStringLiteral("ftdi"))
        || lower.contains(QStringLiteral("ch34"))
        || lower.contains(QStringLiteral("stlink"))) {
        return 0;
    }
    if (lower.contains(QStringLiteral("bluetooth")))
        return 2;
    if (lower.contains(QStringLiteral("debug-console")))
        return 3;
    return 1;
}

QString portTag(const QString &name)
{
    const QString lower = name.toLower();
    if (lower.contains(QStringLiteral("usbmodem")))
        return QStringLiteral("USB CDC / ST-Link");
    if (lower.contains(QStringLiteral("wchusbserial")) || lower.contains(QStringLiteral("ch34")))
        return QStringLiteral("CH340 / WCH USB-UART");
    if (lower.contains(QStringLiteral("slab_usbtouart")))
        return QStringLiteral("CP210x USB-UART");
    if (lower.contains(QStringLiteral("usbserial")))
        return QStringLiteral("USB-UART");
    if (lower.contains(QStringLiteral("bluetooth")))
        return QStringLiteral("Bluetooth");
    if (lower.contains(QStringLiteral("debug-console")))
        return QStringLiteral("System Console");
    return QStringLiteral("Serial Port");
}
} // namespace

SerialManager::SerialManager(QObject *parent)
    : QObject(parent)
{
    m_repeatTimer = new QTimer(this);
    connect(m_repeatTimer, &QTimer::timeout, this, [this]() {
        if (!connected()) {
            stopAutoRepeat();
            return;
        }
        sendData(m_repeatText, m_repeatAsHex, m_repeatLineEnding);
    });

    loadQuickCommands();
    refreshPorts();
}

SerialManager::~SerialManager()
{
    closePort();
}

QVariantList SerialManager::availablePorts() const { return m_availablePorts; }
bool SerialManager::connected() const { return m_fd >= 0; }
QString SerialManager::currentPort() const { return m_currentPort; }
int SerialManager::currentBaudRate() const { return m_currentBaudRate; }
QString SerialManager::connectionSummary() const { return m_connectionSummary; }
QString SerialManager::lastError() const { return m_lastError; }
QString SerialManager::receiveText() const { return m_receiveText; }
qint64 SerialManager::rxBytes() const { return m_rxBytes; }
qint64 SerialManager::txBytes() const { return m_txBytes; }

bool SerialManager::hexDisplay() const { return m_hexDisplay; }
void SerialManager::setHexDisplay(bool enabled)
{
    if (m_hexDisplay == enabled)
        return;
    m_hexDisplay = enabled;
    emit optionsChanged();
}

bool SerialManager::showTimestamp() const { return m_showTimestamp; }
void SerialManager::setShowTimestamp(bool enabled)
{
    if (m_showTimestamp == enabled)
        return;
    m_showTimestamp = enabled;
    emit optionsChanged();
}

bool SerialManager::showTxEcho() const { return m_showTxEcho; }
void SerialManager::setShowTxEcho(bool enabled)
{
    if (m_showTxEcho == enabled)
        return;
    m_showTxEcho = enabled;
    emit optionsChanged();
}

bool SerialManager::displayPaused() const { return m_displayPaused; }
void SerialManager::setDisplayPaused(bool paused)
{
    if (m_displayPaused == paused)
        return;
    m_displayPaused = paused;
    emit optionsChanged();
}

bool SerialManager::dtrEnabled() const { return m_dtrEnabled; }
void SerialManager::setDtrEnabled(bool enabled)
{
    if (m_dtrEnabled == enabled)
        return;
    m_dtrEnabled = enabled;
    applyModemLines();
    emit modemLinesChanged();
}

bool SerialManager::rtsEnabled() const { return m_rtsEnabled; }
void SerialManager::setRtsEnabled(bool enabled)
{
    if (m_rtsEnabled == enabled)
        return;
    m_rtsEnabled = enabled;
    applyModemLines();
    emit modemLinesChanged();
}

bool SerialManager::autoRepeatActive() const
{
    return m_repeatTimer && m_repeatTimer->isActive();
}

QVariantList SerialManager::quickCommands() const { return m_quickCommands; }

void SerialManager::setError(const QString &err)
{
    if (m_lastError == err)
        return;
    m_lastError = err;
    emit lastErrorChanged();
}

void SerialManager::refreshPorts()
{
    QDir devDir(QStringLiteral("/dev"));
    QStringList entries = devDir.entryList({QStringLiteral("cu.*")}, QDir::System | QDir::Readable | QDir::Writable);

    std::sort(entries.begin(), entries.end(), [](const QString &a, const QString &b) {
        const int pa = portPriority(a);
        const int pb = portPriority(b);
        if (pa != pb)
            return pa < pb;
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });

    QVariantList list;
    for (const QString &name : entries) {
        QVariantMap item;
        const QString fullPath = QStringLiteral("/dev/") + name;
        const QString shortName = name.startsWith(QStringLiteral("cu.")) ? name.mid(3) : name;
        item[QStringLiteral("path")] = fullPath;
        item[QStringLiteral("name")] = shortName;
        item[QStringLiteral("tag")] = portTag(name);
        item[QStringLiteral("display")] = QStringLiteral("%1  (%2)").arg(shortName, portTag(name));
        list.append(item);
    }

    m_availablePorts = list;
    emit availablePortsChanged();
}

bool SerialManager::openPort(const QString &portPath,
                             int baudRate,
                             int dataBits,
                             const QString &parity,
                             int stopBits,
                             const QString &flowControl)
{
    closePort();
    setError(QString());

    const QString trimmedPort = portPath.trimmed();
    if (trimmedPort.isEmpty()) {
        setError(QStringLiteral("请先选择一个可用的串口设备。"));
        return false;
    }

    if (baudRate <= 0) {
        setError(QStringLiteral("波特率无效，请输入正整数（如 115200）。"));
        return false;
    }

    const QByteArray pathBytes = trimmedPort.toLocal8Bit();
    int fd = ::open(pathBytes.constData(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        setError(QStringLiteral("打开串口 %1 失败：%2").arg(trimmedPort, QString::fromLocal8Bit(std::strerror(errno))));
        return false;
    }

    ::ioctl(fd, TIOCEXCL);

    struct termios tty{};
    if (::tcgetattr(fd, &tty) != 0) {
        const QString err = QString::fromLocal8Bit(std::strerror(errno));
        ::close(fd);
        setError(QStringLiteral("读取串口属性失败：%1").arg(err));
        return false;
    }

    ::cfmakeraw(&tty);
    tty.c_cflag |= (CLOCAL | CREAD);

    // Data bits
    tty.c_cflag &= ~CSIZE;
    switch (dataBits) {
    case 5: tty.c_cflag |= CS5; break;
    case 6: tty.c_cflag |= CS6; break;
    case 7: tty.c_cflag |= CS7; break;
    default: tty.c_cflag |= CS8; break;
    }

    // Parity
    if (parity.compare(QStringLiteral("Odd"), Qt::CaseInsensitive) == 0) {
        tty.c_cflag |= (PARENB | PARODD);
        tty.c_iflag |= INPCK;
    } else if (parity.compare(QStringLiteral("Even"), Qt::CaseInsensitive) == 0) {
        tty.c_cflag |= PARENB;
        tty.c_cflag &= ~PARODD;
        tty.c_iflag |= INPCK;
    } else {
        tty.c_cflag &= ~(PARENB | PARODD);
        tty.c_iflag &= ~INPCK;
    }

    // Stop bits
    if (stopBits == 2)
        tty.c_cflag |= CSTOPB;
    else
        tty.c_cflag &= ~CSTOPB;

    // Flow control
    tty.c_cflag &= ~CRTSCTS;
    tty.c_iflag &= ~(IXON | IXOFF | IXANY);
    if (flowControl.compare(QStringLiteral("RTS/CTS"), Qt::CaseInsensitive) == 0) {
        tty.c_cflag |= CRTSCTS;
    } else if (flowControl.compare(QStringLiteral("XON/XOFF"), Qt::CaseInsensitive) == 0) {
        tty.c_iflag |= (IXON | IXOFF);
    }

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if (::tcsetattr(fd, TCSANOW, &tty) != 0) {
        const QString err = QString::fromLocal8Bit(std::strerror(errno));
        ::close(fd);
        setError(QStringLiteral("应用串口参数失败：%1").arg(err));
        return false;
    }

#ifdef Q_OS_MACOS
    speed_t speed = static_cast<speed_t>(baudRate);
    if (::ioctl(fd, IOSSIOSPEED, &speed) == -1) {
        const QString err = QString::fromLocal8Bit(std::strerror(errno));
        ::close(fd);
        setError(QStringLiteral("设置波特率 %1 失败：%2").arg(baudRate).arg(err));
        return false;
    }
#else
    ::cfsetspeed(&tty, static_cast<speed_t>(baudRate));
    ::tcsetattr(fd, TCSANOW, &tty);
#endif

    ::tcflush(fd, TCIOFLUSH);

    m_fd = fd;
    m_currentPort = trimmedPort;
    m_currentBaudRate = baudRate;

    const QString parityChar = parity.isEmpty() ? QStringLiteral("N") : parity.left(1).toUpper();
    const QString shortPort = trimmedPort.startsWith(QStringLiteral("/dev/cu."))
                                  ? trimmedPort.mid(8)
                                  : QFileInfo(trimmedPort).fileName();
    m_connectionSummary = QStringLiteral("%1 @ %2 (%3%4%5)")
                              .arg(shortPort)
                              .arg(baudRate)
                              .arg(dataBits)
                              .arg(parityChar)
                              .arg(stopBits);

    applyModemLines();

    m_readNotifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this, &SerialManager::handleReadyRead);

    emit connectionChanged();
    return true;
}

void SerialManager::closePort()
{
    stopAutoRepeat();

    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        m_readNotifier->deleteLater();
        m_readNotifier = nullptr;
    }

    const bool wasConnected = (m_fd >= 0);
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }

    m_currentPort.clear();
    m_connectionSummary.clear();

    if (wasConnected)
        emit connectionChanged();
}

void SerialManager::applyModemLines()
{
    if (m_fd < 0)
        return;
    int status = 0;
    if (::ioctl(m_fd, TIOCMGET, &status) == 0) {
        if (m_dtrEnabled)
            status |= TIOCM_DTR;
        else
            status &= ~TIOCM_DTR;

        if (m_rtsEnabled)
            status |= TIOCM_RTS;
        else
            status &= ~TIOCM_RTS;

        ::ioctl(m_fd, TIOCMSET, &status);
    }
}

void SerialManager::handleReadyRead()
{
    if (m_fd < 0)
        return;

    QByteArray incoming;
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(m_fd, buf, sizeof(buf));
        if (n > 0) {
            incoming.append(buf, static_cast<int>(n));
            if (incoming.size() >= 65536)
                break;
        } else if (n == 0) {
            // EOF: device unplugged
            setError(QStringLiteral("串口连接已断开（设备可能已被拔出）。"));
            closePort();
            refreshPorts();
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            setError(QStringLiteral("读取串口数据出错：%1").arg(QString::fromLocal8Bit(std::strerror(errno))));
            closePort();
            refreshPorts();
            return;
        }
    }

    if (incoming.isEmpty())
        return;

    m_rxBytes += incoming.size();
    emit statsChanged();

    if (m_displayPaused)
        return;

    QString formatted;
    if (m_hexDisplay) {
        formatted = formatHexBytes(incoming);
        if (m_showTimestamp) {
            const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
            formatted = QStringLiteral("[%1 RX] %2\n").arg(ts, formatted);
        } else {
            formatted.append(QLatin1Char(' '));
        }
    } else {
        QString text = QString::fromUtf8(incoming);
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        if (m_showTimestamp) {
            const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
            const bool needPrefix = m_receiveText.isEmpty() || m_receiveText.endsWith(QLatin1Char('\n'));
            if (needPrefix)
                formatted.append(QStringLiteral("[%1] ").arg(ts));
            for (int i = 0; i < text.length(); ++i) {
                formatted.append(text.at(i));
                if (text.at(i) == QLatin1Char('\n') && i + 1 < text.length())
                    formatted.append(QStringLiteral("[%1] ").arg(ts));
            }
        } else {
            formatted = text;
        }
    }

    appendReceiveDisplay(formatted);
}

bool SerialManager::writeRawBytes(const QByteArray &data)
{
    if (m_fd < 0) {
        setError(QStringLiteral("串口未打开，无法发送数据。"));
        return false;
    }
    if (data.isEmpty())
        return true;

    const char *ptr = data.constData();
    qint64 remaining = data.size();
    int retries = 0;
    while (remaining > 0) {
        const ssize_t written = ::write(m_fd, ptr, static_cast<size_t>(remaining));
        if (written > 0) {
            ptr += written;
            remaining -= written;
            retries = 0;
        } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (++retries > 200) {
                setError(QStringLiteral("串口写入超时（缓冲区已满或流控阻塞）。"));
                return false;
            }
            ::usleep(1000);
        } else {
            setError(QStringLiteral("发送数据失败：%1").arg(QString::fromLocal8Bit(std::strerror(errno))));
            return false;
        }
    }

    m_txBytes += data.size();
    emit statsChanged();
    return true;
}

bool SerialManager::sendData(const QString &text, bool asHex, const QString &lineEnding)
{
    setError(QString());
    if (!connected()) {
        setError(QStringLiteral("请先打开串口后再发送数据。"));
        return false;
    }

    QByteArray payload;
    if (asHex) {
        QString parseErr;
        payload = parseHexString(text, &parseErr);
        if (!parseErr.isEmpty()) {
            setError(parseErr);
            return false;
        }
        if (payload.isEmpty())
            return false;
    } else {
        payload = text.toUtf8();
        if (lineEnding == QStringLiteral("CRLF"))
            payload.append("\r\n");
        else if (lineEnding == QStringLiteral("LF"))
            payload.append("\n");
        else if (lineEnding == QStringLiteral("CR"))
            payload.append("\r");
        if (payload.isEmpty())
            return false;
    }

    if (!writeRawBytes(payload))
        return false;

    if (m_showTxEcho && !m_displayPaused) {
        const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
        QString preview = asHex ? formatHexBytes(payload) : text;
        if (!m_receiveText.isEmpty() && !m_receiveText.endsWith(QLatin1Char('\n')))
            appendReceiveDisplay(QStringLiteral("\n"));
        appendReceiveDisplay(QStringLiteral("[%1 TX →] %2\n").arg(ts, preview));
    }
    return true;
}

bool SerialManager::sendFile(const QUrl &fileUrl)
{
    setError(QString());
    if (!connected()) {
        setError(QStringLiteral("请先打开串口后再发送文件。"));
        return false;
    }

    const QString localPath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(QStringLiteral("读取文件失败：%1").arg(file.errorString()));
        return false;
    }

    const QByteArray data = file.readAll();
    file.close();

    if (data.isEmpty()) {
        setError(QStringLiteral("文件内容为空。"));
        return false;
    }

    if (!writeRawBytes(data))
        return false;

    if (!m_displayPaused) {
        const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
        if (!m_receiveText.isEmpty() && !m_receiveText.endsWith(QLatin1Char('\n')))
            appendReceiveDisplay(QStringLiteral("\n"));
        appendReceiveDisplay(QStringLiteral("[%1 TX 文件] %2（%3 字节）\n")
                                 .arg(ts, QFileInfo(localPath).fileName())
                                 .arg(data.size()));
    }
    return true;
}

void SerialManager::startAutoRepeat(const QString &text, bool asHex, const QString &lineEnding, int intervalMs)
{
    if (!connected()) {
        setError(QStringLiteral("请先打开串口后再开启定时发送。"));
        return;
    }
    const int safeInterval = qMax(20, intervalMs);
    m_repeatText = text;
    m_repeatAsHex = asHex;
    m_repeatLineEnding = lineEnding;
    m_repeatTimer->start(safeInterval);
    emit autoRepeatChanged();
    sendData(text, asHex, lineEnding);
}

void SerialManager::stopAutoRepeat()
{
    if (m_repeatTimer && m_repeatTimer->isActive()) {
        m_repeatTimer->stop();
        emit autoRepeatChanged();
    }
}

void SerialManager::appendReceiveDisplay(const QString &chunk)
{
    m_receiveText.append(chunk);
    if (m_receiveText.length() > kMaxReceiveChars)
        m_receiveText = m_receiveText.right(kMaxReceiveChars - 30000);
    emit receiveTextChanged();
}

void SerialManager::clearReceive()
{
    m_receiveText.clear();
    emit receiveTextChanged();
}

void SerialManager::resetCounters()
{
    m_rxBytes = 0;
    m_txBytes = 0;
    emit statsChanged();
}

QVariantMap SerialManager::saveReceiveLog(const QUrl &fileUrl) const
{
    QVariantMap res;
    const QString localPath = fileUrl.isLocalFile() ? fileUrl.toLocalFile() : fileUrl.toString();
    if (localPath.isEmpty()) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("未指定保存路径。");
        return res;
    }

    QFile file(localPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        res[QStringLiteral("ok")] = false;
        res[QStringLiteral("error")] = QStringLiteral("保存日志失败：%1").arg(file.errorString());
        return res;
    }

    file.write(m_receiveText.toUtf8());
    file.close();

    res[QStringLiteral("ok")] = true;
    res[QStringLiteral("path")] = localPath;
    return res;
}

void SerialManager::loadQuickCommands()
{
    QSettings settings;
    const QByteArray raw = settings.value(QStringLiteral("serial/quickCommands")).toByteArray();
    if (!raw.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        if (doc.isArray()) {
            QVariantList loaded;
            for (const QJsonValue &v : doc.array()) {
                if (!v.isObject())
                    continue;
                const QJsonObject o = v.toObject();
                QVariantMap m;
                m[QStringLiteral("name")] = o.value(QStringLiteral("name")).toString();
                m[QStringLiteral("payload")] = o.value(QStringLiteral("payload")).toString();
                m[QStringLiteral("asHex")] = o.value(QStringLiteral("asHex")).toBool(false);
                loaded.append(m);
            }
            if (!loaded.isEmpty()) {
                m_quickCommands = loaded;
                return;
            }
        }
    }

    // Default helpful STM32 / UART preset commands
    auto makeCmd = [](const QString &name, const QString &payload, bool asHex) {
        QVariantMap m;
        m[QStringLiteral("name")] = name;
        m[QStringLiteral("payload")] = payload;
        m[QStringLiteral("asHex")] = asHex;
        return m;
    };
    m_quickCommands = {
        makeCmd(QStringLiteral("AT"), QStringLiteral("AT"), false),
        makeCmd(QStringLiteral("LED ON"), QStringLiteral("LED ON"), false),
        makeCmd(QStringLiteral("LED OFF"), QStringLiteral("LED OFF"), false),
        makeCmd(QStringLiteral("STATUS"), QStringLiteral("STATUS"), false),
        makeCmd(QStringLiteral("HEX 帧"), QStringLiteral("AA 55 01 00 0D 0A"), true)
    };
}

void SerialManager::saveQuickCommands() const
{
    QJsonArray arr;
    for (const QVariant &v : m_quickCommands) {
        const QVariantMap m = v.toMap();
        QJsonObject o;
        o[QStringLiteral("name")] = m.value(QStringLiteral("name")).toString();
        o[QStringLiteral("payload")] = m.value(QStringLiteral("payload")).toString();
        o[QStringLiteral("asHex")] = m.value(QStringLiteral("asHex")).toBool();
        arr.append(o);
    }
    QSettings settings;
    settings.setValue(QStringLiteral("serial/quickCommands"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void SerialManager::addQuickCommand(const QString &name, const QString &payload, bool asHex)
{
    const QString trimmedName = name.trimmed();
    const QString trimmedPayload = payload.trimmed();
    if (trimmedPayload.isEmpty())
        return;

    QVariantMap item;
    item[QStringLiteral("name")] = trimmedName.isEmpty() ? trimmedPayload.left(12) : trimmedName;
    item[QStringLiteral("payload")] = trimmedPayload;
    item[QStringLiteral("asHex")] = asHex;
    m_quickCommands.append(item);
    saveQuickCommands();
    emit quickCommandsChanged();
}

void SerialManager::removeQuickCommand(int index)
{
    if (index < 0 || index >= m_quickCommands.size())
        return;
    m_quickCommands.removeAt(index);
    saveQuickCommands();
    emit quickCommandsChanged();
}

QByteArray SerialManager::parseHexString(const QString &text, QString *errorOut)
{
    QString cleaned;
    cleaned.reserve(text.length());
    for (const QChar &c : text) {
        if (c.isSpace() || c == QLatin1Char(',') || c == QLatin1Char(';'))
            continue;
        cleaned.append(c);
    }

    // Strip optional 0x prefixes if user typed "0xAA 0x55"
    if (text.contains(QStringLiteral("0x"), Qt::CaseInsensitive)) {
        cleaned.clear();
        const QStringList tokens = text.split(QRegularExpression(QStringLiteral("[\\s,;]+")), Qt::SkipEmptyParts);
        for (QString tok : tokens) {
            if (tok.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive))
                tok = tok.mid(2);
            if (tok.length() == 1)
                tok.prepend(QLatin1Char('0'));
            cleaned.append(tok);
        }
    }

    if (cleaned.isEmpty()) {
        if (errorOut)
            *errorOut = QStringLiteral("HEX 发送内容为空。");
        return {};
    }

    if (cleaned.length() % 2 != 0) {
        if (errorOut)
            *errorOut = QStringLiteral("HEX 格式错误：十六进制字符个数必须为偶数（例如 AA 55 01）。");
        return {};
    }

    QByteArray out;
    out.reserve(cleaned.length() / 2);
    for (int i = 0; i < cleaned.length(); i += 2) {
        bool ok = false;
        const uint byteVal = cleaned.mid(i, 2).toUInt(&ok, 16);
        if (!ok) {
            if (errorOut)
                *errorOut = QStringLiteral("HEX 格式错误：包含非法字符 \"%1\"。").arg(cleaned.mid(i, 2));
            return {};
        }
        out.append(static_cast<char>(byteVal));
    }
    return out;
}

QString SerialManager::formatHexBytes(const QByteArray &data)
{
    QString out;
    out.reserve(data.size() * 3);
    for (int i = 0; i < data.size(); ++i) {
        if (i > 0)
            out.append(QLatin1Char(' '));
        out.append(QStringLiteral("%1").arg(static_cast<unsigned char>(data.at(i)), 2, 16, QLatin1Char('0')).toUpper());
    }
    return out;
}
