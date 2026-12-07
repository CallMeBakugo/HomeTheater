#include "books.h"
#include "client.h"
#include "mpris.h"
#include "player.h"
#include "podcasts.h"
#include "theme.h"
#include "translator.h"
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <clocale>

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("hometheater");
    app.setOrganizationName("HomeTheater");
    app.setApplicationDisplayName("HomeTheater");
    QSettings current;
    if (!QFileInfo::exists(current.fileName())) {
        QSettings legacy("Stillwave", "stillwave");
        for (const auto &key : legacy.allKeys())
            current.setValue(key, legacy.value(key));
        if (legacy.contains("credential"))
            current.setValue("credentialService", "stillwave");
        current.sync();
    }
    app.setApplicationVersion("1.6.2");
    app.setDesktopFileName("hometheater");
    app.setWindowIcon(QIcon(":/mark.svg"));
    std::setlocale(LC_NUMERIC, "C");
    QQuickStyle::setStyle("Material");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    Translator translator;
    app.installTranslator(&translator);
    Theme theme;
    Client client;
    Player player(&client);
    Podcasts podcasts(&player);
    Books books(&player);
    QObject::connect(&client, &Client::sessionChanged, &podcasts, [&] {
        if (!client.signedIn())
            podcasts.forgetMusic();
    });
    Surface::player = &player;
    qmlRegisterType<Surface>("HomeTheater", 1, 0, "VideoSurface");
    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    auto ctx = engine.rootContext();
    ctx->setContextProperty("theme", &theme);
    ctx->setContextProperty("books", &books);
    ctx->setContextProperty("pods", &podcasts);
    ctx->setContextProperty("api", &client);
    ctx->setContextProperty("playback", &player);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    Mpris mpris(&player, qobject_cast<QWindow *>(engine.rootObjects().first()));
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &player, [&] {
        player.stop();
        client.finishReports();
    });
    return app.exec();
}
