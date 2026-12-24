#pragma once

#include <QByteArray>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class SerialManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList availablePorts READ availablePorts NOTIFY availablePortsChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectionChanged)
    Q_PROPERTY(QString currentPort READ currentPort NOTIFY connectionChanged)
    Q_PROPERTY(int currentBaudRate READ currentBaudRate NOTIFY connectionChanged)
    Q_PROPERTY(QString connectionSummary READ connectionSummary NOTIFY connectionChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

    Q_PROPERTY(QString receiveText READ receiveText NOTIFY receiveTextChanged)
    Q_PROPERTY(qint64 rxBytes READ rxBytes NOTIFY statsChanged)
    Q_PROPERTY(qint64 txBytes READ txBytes NOTIFY statsChanged)

    Q_PROPERTY(bool hexDisplay READ hexDisplay WRITE setHexDisplay NOTIFY optionsChanged)
    Q_PROPERTY(bool showTimestamp READ showTimestamp WRITE setShowTimestamp NOTIFY optionsChanged)
    Q_PROPERTY(bool showTxEcho READ showTxEcho WRITE setShowTxEcho NOTIFY optionsChanged)
    Q_PROPERTY(bool displayPaused READ displayPaused WRITE setDisplayPaused NOTIFY optionsChanged)
    Q_PROPERTY(bool dtrEnabled READ dtrEnabled WRITE setDtrEnabled NOTIFY modemLinesChanged)
    Q_PROPERTY(bool rtsEnabled READ rtsEnabled WRITE setRtsEnabled NOTIFY modemLinesChanged)

    Q_PROPERTY(bool autoRepeatActive READ autoRepeatActive NOTIFY autoRepeatChanged)
    Q_PROPERTY(QVariantList quickCommands READ quickCommands NOTIFY quickCommandsChanged)

public:
    explicit SerialManager(QObject *parent = nullptr);
    ~SerialManager() override;

    QVariantList availablePorts() const;
    bool connected() const;
    QString currentPort() const;
    int currentBaudRate() const;
    QString connectionSummary() const;
    QString lastError() const;

    QString receiveText() const;
    qint64 rxBytes() const;
    qint64 txBytes() const;

    bool hexDisplay() const;
    void setHexDisplay(bool enabled);
    bool showTimestamp() const;
    void setShowTimestamp(bool enabled);
    bool showTxEcho() const;
    void setShowTxEcho(bool enabled);
    bool displayPaused() const;
    void setDisplayPaused(bool paused);
    bool dtrEnabled() const;
    void setDtrEnabled(bool enabled);
    bool rtsEnabled() const;
    void setRtsEnabled(bool enabled);

    bool autoRepeatActive() const;
    QVariantList quickCommands() const;

    Q_INVOKABLE void refreshPorts();
    Q_INVOKABLE bool openPort(const QString &portPath,
                              int baudRate,
                              int dataBits,
                              const QString &parity,
                              int stopBits,
                              const QString &flowControl);
    Q_INVOKABLE void closePort();

    Q_INVOKABLE bool sendData(const QString &text, bool asHex, const QString &lineEnding);
    Q_INVOKABLE bool sendFile(const QUrl &fileUrl);
    Q_INVOKABLE void startAutoRepeat(const QString &text, bool asHex, const QString &lineEnding, int intervalMs);
    Q_INVOKABLE void stopAutoRepeat();

    Q_INVOKABLE void clearReceive();
    Q_INVOKABLE void resetCounters();
    Q_INVOKABLE QVariantMap saveReceiveLog(const QUrl &fileUrl) const;

    Q_INVOKABLE void addQuickCommand(const QString &name, const QString &payload, bool asHex);
    Q_INVOKABLE void removeQuickCommand(int index);

signals:
    void availablePortsChanged();
    void connectionChanged();
    void lastErrorChanged();
    void receiveTextChanged();
    void statsChanged();
    void optionsChanged();
    void modemLinesChanged();
    void autoRepeatChanged();
    void quickCommandsChanged();

private:
    void handleReadyRead();
    bool writeRawBytes(const QByteArray &data);
    void applyModemLines();
    void appendReceiveDisplay(const QString &chunk);
    void setError(const QString &err);
    void loadQuickCommands();
    void saveQuickCommands() const;
    static QByteArray parseHexString(const QString &text, QString *errorOut);
    static QString formatHexBytes(const QByteArray &data);

    int m_fd = -1;
    QSocketNotifier *m_readNotifier = nullptr;
    QTimer *m_repeatTimer = nullptr;

    QVariantList m_availablePorts;
    QString m_currentPort;
    int m_currentBaudRate = 115200;
    QString m_connectionSummary;
    QString m_lastError;

    QString m_receiveText;
    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;

    bool m_hexDisplay = false;
    bool m_showTimestamp = false;
    bool m_showTxEcho = true;
    bool m_displayPaused = false;
    bool m_dtrEnabled = true;
    bool m_rtsEnabled = true;

    QString m_repeatText;
    bool m_repeatAsHex = false;
    QString m_repeatLineEnding;

    QVariantList m_quickCommands;
};
