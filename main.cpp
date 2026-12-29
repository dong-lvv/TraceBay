#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QTimer>
#include <QWindow>

#ifdef Q_OS_MACOS
#include "MacWindowStyle.h"

namespace {
class MacCloseToBackgroundFilter : public QObject
{
public:
    explicit MacCloseToBackgroundFilter(QWindow *window)
        : QObject(window)
        , m_window(window)
    {
    }

protected:
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (obj == m_window && event->type() == QEvent::Close && !isMacAppQuitting()) {
            event->ignore();
            m_window->hide();
            return true;
        }
        return QObject::eventFilter(obj, event);
    }

private:
    QWindow *m_window = nullptr;
};
} // namespace
#endif

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("TraceBay"));
    QCoreApplication::setApplicationName(QStringLiteral("TraceBay"));
#ifdef Q_OS_MACOS
    // Keep app running in Dock when the main window's red close button is clicked;
    // only quit completely on Dock -> Quit or Cmd+Q.
    app.setQuitOnLastWindowClosed(false);
#else
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/TraceBay/assets/AppIcon.png")));
#endif

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.loadFromModule("TraceBay", "Main");

#ifdef Q_OS_MACOS
    if (!engine.rootObjects().isEmpty()) {
        if (auto *mainWin = qobject_cast<QWindow *>(engine.rootObjects().constFirst())) {
            installMacLifecycle(mainWin);
            mainWin->installEventFilter(new MacCloseToBackgroundFilter(mainWin));
            QTimer::singleShot(0, mainWin, [mainWin]() {
                installMacLifecycle(mainWin);
            });
        }
    }
#endif

    return QGuiApplication::exec();
}
