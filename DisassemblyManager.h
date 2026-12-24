#pragma once

#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class ToolchainManager;

class DisassemblyManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QObject *toolchainManager READ toolchainManager WRITE setToolchainManager NOTIFY toolchainManagerChanged)
    Q_PROPERTY(QString elfPath READ elfPath NOTIFY elfChanged)
    Q_PROPERTY(QString elfFileName READ elfFileName NOTIFY elfChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY statusChanged)

    Q_PROPERTY(QVariantList symbols READ symbols NOTIFY analysisChanged)
    Q_PROPERTY(QVariantList sections READ sections NOTIFY analysisChanged)
    Q_PROPERTY(qint64 totalFlashBytes READ totalFlashBytes NOTIFY analysisChanged)
    Q_PROPERTY(qint64 totalRamBytes READ totalRamBytes NOTIFY analysisChanged)
    Q_PROPERTY(int functionCount READ functionCount NOTIFY analysisChanged)
    Q_PROPERTY(int symbolCount READ symbolCount NOTIFY analysisChanged)

    Q_PROPERTY(QString selectedSymbol READ selectedSymbol NOTIFY disassemblyChanged)
    Q_PROPERTY(QString selectedSymbolAddress READ selectedSymbolAddress NOTIFY disassemblyChanged)
    Q_PROPERTY(int selectedSymbolSize READ selectedSymbolSize NOTIFY disassemblyChanged)
    Q_PROPERTY(QVariantList disassemblyLines READ disassemblyLines NOTIFY disassemblyChanged)
    Q_PROPERTY(int instructionCount READ instructionCount NOTIFY disassemblyChanged)
    Q_PROPERTY(QString rawDisassemblyText READ rawDisassemblyText NOTIFY disassemblyChanged)

    Q_PROPERTY(bool interleaveSource READ interleaveSource WRITE setInterleaveSource NOTIFY optionsChanged)
    Q_PROPERTY(bool showLineInfo READ showLineInfo WRITE setShowLineInfo NOTIFY optionsChanged)
    Q_PROPERTY(bool demangle READ demangle WRITE setDemangle NOTIFY optionsChanged)

public:
    explicit DisassemblyManager(QObject *parent = nullptr);
    ~DisassemblyManager() override;

    QObject *toolchainManager() const;
    void setToolchainManager(QObject *manager);

    QString elfPath() const;
    QString elfFileName() const;
    bool busy() const;
    QString statusText() const;
    QString errorText() const;

    QVariantList symbols() const;
    QVariantList sections() const;
    qint64 totalFlashBytes() const;
    qint64 totalRamBytes() const;
    int functionCount() const;
    int symbolCount() const;

    QString selectedSymbol() const;
    QString selectedSymbolAddress() const;
    int selectedSymbolSize() const;
    QVariantList disassemblyLines() const;
    int instructionCount() const;
    QString rawDisassemblyText() const;

    bool interleaveSource() const;
    void setInterleaveSource(bool enabled);
    bool showLineInfo() const;
    void setShowLineInfo(bool enabled);
    bool demangle() const;
    void setDemangle(bool enabled);

    Q_INVOKABLE void loadElf(const QString &elfPathOrUrl, const QString &initialSymbol = QString());
    Q_INVOKABLE void disassembleSymbol(const QString &symbolName);
    Q_INVOKABLE void disassembleSection(const QString &sectionName);
    Q_INVOKABLE QVariantMap exportDisassembly(const QString &destUrlOrPath, bool fullElf);
    Q_INVOKABLE bool hasSymbol(const QString &name) const;
    Q_INVOKABLE QString formatBytes(qint64 bytes) const;

signals:
    void toolchainManagerChanged();
    void elfChanged();
    void busyChanged();
    void statusChanged();
    void analysisChanged();
    void disassemblyChanged();
    void optionsChanged();

private:
    QString resolveBinutil(const QString &toolName) const;
    QProcessEnvironment buildEnvironment() const;
    QString normalizePath(const QString &urlOrPath) const;
    void runSymbolsAndSections(const QString &pendingSymbol);
    void parseSymbolsOutput(const QString &output);
    void parseSectionsOutput(const QString &output);
    void parseDisassemblyOutput(const QString &output);
    QString classifyInstruction(const QString &mnemonic) const;
    void setBusy(bool b);
    void setStatus(const QString &status, const QString &error = QString());

    ToolchainManager *m_toolchain = nullptr;
    QString m_elfPath;
    bool m_busy = false;
    QString m_statusText;
    QString m_errorText;

    QVariantList m_symbols;
    QVariantList m_sections;
    qint64 m_totalFlashBytes = 0;
    qint64 m_totalRamBytes = 0;
    int m_functionCount = 0;

    QString m_selectedSymbol;
    QString m_selectedSymbolAddress;
    int m_selectedSymbolSize = 0;
    QString m_lastMode = QStringLiteral("symbol"); // "symbol" | "section"
    QVariantList m_disassemblyLines;
    int m_instructionCount = 0;
    QString m_rawDisassemblyText;

    bool m_interleaveSource = true;
    bool m_showLineInfo = true;
    bool m_demangle = true;

    QProcess *m_disasmProcess = nullptr;
};
