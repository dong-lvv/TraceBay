#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("TraceBay"));
    QCoreApplication::setApplicationName(QStringLiteral("TraceBay"));
    app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/TraceBay/assets/AppIcon.png")));

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.loadFromModule("TraceBay", "Main");

    return QGuiApplication::exec();
}
