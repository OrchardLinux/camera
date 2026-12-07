// Camera for Omarchy A: the live picture of this device's cameras, and
// photos. Adapted from John Beatty's (johnbeatty) camera app.
#include "controller.h"

#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QWindow>

#include <cstdio>
#include <cstring>

namespace {

// One camera app at a time: a second start shows the first one's window.
QString socketPath()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath();
    return dir + QLatin1String("/org.orchardlinux.camera");
}

bool forwardToRunning()
{
    QLocalSocket socket;
    socket.connectToServer(socketPath());
    if (!socket.waitForConnected(500))
        return false;
    socket.write("show\n");
    socket.waitForBytesWritten(500);
    return true;
}

void test(const char *format, const QString &value = {})
{
    fprintf(stderr, "omacam test: ");
    fprintf(stderr, format, qPrintable(value));
    fprintf(stderr, "\n");
    fflush(stderr);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 1 && (!strcmp(argv[1], "--version") || !strcmp(argv[1], "-v"))) {
        printf("omacam %s\n", OMACAM_VERSION);
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        printf("Usage: omacam\nThe live picture of this device's cameras; the shutter saves a photo to Pictures.\n");
        return 0;
    }

    if (qgetenv("OMACAM_RENDERER") == "software")
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);

    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("omacam"));
    QCoreApplication::setApplicationName(QStringLiteral("omacam"));
    QCoreApplication::setApplicationVersion(QStringLiteral(OMACAM_VERSION));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Camera"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.orchardlinux.camera"));
    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("org.orchardlinux.camera")));

    if (forwardToRunning())
        return 0;
    QLocalServer server;
    QLocalServer::removeServer(socketPath()); // a crashed one's socket
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(socketPath()))
        fprintf(stderr, "omacam: cannot listen on %s: %s\n", qPrintable(socketPath()), qPrintable(server.errorString()));

    const bool demo = qEnvironmentVariableIntValue("OMACAM_DEMO") == 1;
    omacam::Controller controller(demo);
    if (const QString photo = qEnvironmentVariable("OMACAM_TEST_PHOTO"); !photo.isEmpty())
        controller.setLastPhoto(photo);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("controller"), &controller);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("Omacam", "Main");

    QObject::connect(&server, &QLocalServer::newConnection, &app, [&server] {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            for (QWindow *window : QGuiApplication::topLevelWindows()) {
                window->show();
                window->raise();
                window->requestActivate();
            }
        }
    });

    // Tests (CI): OMACAM_SCREENSHOT=FILE saves the window
    // OMACAM_SCREENSHOT_DELAY seconds (default 5) after start, then quits.
    if (const QString shot = qEnvironmentVariable("OMACAM_SCREENSHOT"); !shot.isEmpty()) {
        const int delay = qEnvironmentVariableIsSet("OMACAM_SCREENSHOT_DELAY")
            ? qEnvironmentVariableIntValue("OMACAM_SCREENSHOT_DELAY") : 5;
        // Headless there is no desktop platform theme to name the XDG icon
        // directories; add them as it does, then say whether the desktop
        // entry's icon is found.
        QStringList paths = QIcon::themeSearchPaths();
        for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
            if (!paths.contains(dir + QLatin1String("/icons")))
                paths.append(dir + QLatin1String("/icons"));
        QIcon::setThemeSearchPaths(paths);
        if (QIcon::themeName().isEmpty())
            QIcon::setThemeName(QStringLiteral("hicolor"));
        test("icon %s", QIcon::fromTheme(QStringLiteral("org.orchardlinux.camera")).isNull() ? QStringLiteral("missing")
                                                                                          : QStringLiteral("found"));
        QTimer::singleShot(delay * 1000, &app, [shot] {
            int status = 1;
            for (QWindow *window : QGuiApplication::topLevelWindows()) {
                auto *quick = qobject_cast<QQuickWindow *>(window);
                if (quick && quick->isVisible()) {
                    status = quick->grabWindow().save(shot) ? 0 : 1;
                    break;
                }
            }
            QCoreApplication::exit(status);
        });
    }
    // OMACAM_TEST_SHOOT=1: a photo two seconds after the first frame; says
    // where it went and how big it is, then quits.
    if (qEnvironmentVariableIntValue("OMACAM_TEST_SHOOT") == 1) {
        QObject::connect(&controller, &omacam::Controller::firstFrame, &controller, [&controller] {
            QTimer::singleShot(2000, &controller, &omacam::Controller::takePhoto);
        });
        QObject::connect(&controller, &omacam::Controller::photoSaved, &app, [](const QString &path, QSize size) {
            fprintf(stderr, "omacam test: saved %s %dx%d\n", qPrintable(path), size.width(), size.height());
            QTimer::singleShot(1500, qApp, [] { QCoreApplication::exit(0); });
        });
        QObject::connect(&controller, &omacam::Controller::photoFailed, &app, [](const QString &reason) {
            test("photo failed: %s", reason);
            QCoreApplication::exit(1);
        });
    }

    return app.exec();
}
