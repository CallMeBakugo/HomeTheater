#include "client.h"
#include "books.h"
#include "mpris.h"
#include "player.h"
#include "podcasts.h"
#include "theme.h"
#include "translator.h"
#include <QCryptographicHash>
#include <QEventLoop>
#include <QTcpSocket>
#include <QTcpServer>
#include <QGuiApplication>
#include <QPointer>
#include <QNetworkReply>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <clocale>

class Smoke : public QObject {
    Q_OBJECT
private slots:
    void privatePlaybackRelay() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QUrl upstream("http://127.0.0.1:" + QString::number(server.serverPort()) + "/master.m3u8");
        MediaRelay relay;
        const QByteArray secret("fixture-session-secret");
        const auto auth = "MediaBrowser Token=\"" + secret + "\"";
        QVERIFY(relay.start(upstream, auth));
        QByteArray lastRequest;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            auto peer = server.nextPendingConnection();
            connect(peer, &QTcpSocket::readyRead, peer, [&, peer] {
                if (!peer->peek(16384).contains("\r\n\r\n")) return;
                lastRequest = peer->readAll();
                QByteArray path = lastRequest.split(' ').at(1);
                QByteArray data = "audio";
                QByteArray type = "application/octet-stream";
                if (path.startsWith("/master")) {
                    data = "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,URI=\"child.m3u8?ApiKey=" + secret +
                           "\"\nchild.m3u8?api_key=" + secret + "\n";
                    type = "application/vnd.apple.mpegurl";
                } else if (path.startsWith("/child")) {
                    data = "#EXTM3U\n#EXTINF:5,\nchunk.ts?api_key=" + secret + "\n#EXT-X-ENDLIST\n";
                    type = "application/vnd.apple.mpegurl";
                }
                peer->write("HTTP/1.1 200 OK\r\nContent-Type: " + type + "\r\nConnection: close\r\nContent-Length: " +
                            QByteArray::number(data.size()) + "\r\n\r\n" + data);
                peer->disconnectFromHost();

            });
        });
        upstream.setQuery("api_key=" + QString::fromLatin1(secret));
        const auto root = relay.url(upstream);
        QCOMPARE(root.host(), QString("127.0.0.1"));
        QVERIFY(!root.toEncoded().contains(secret));
        QVERIFY(relay.url(QUrl("https://another.invalid/audio")).isEmpty());
        QNetworkAccessManager net;
        QByteArray body;
        auto read = [&](QUrl local, bool range = false) {
            QNetworkRequest req(local);
            if (range) req.setRawHeader("Range", "bytes=0-4");
            auto reply = net.get(req);
            QSignalSpy finished(reply, &QNetworkReply::finished);
            QVERIFY(finished.wait(5000));
            QCOMPARE(reply->error(), QNetworkReply::NoError);
            body = reply->readAll();
            QVERIFY(!body.contains(secret));
            QVERIFY(!lastRequest.split('\n').first().contains(secret));
            QVERIFY(lastRequest.toLower().contains("authorization: " + auth.toLower()));
        };
        read(root);
        QVERIFY(body.contains("URI=\"http://127.0.0.1:"));
        auto child = QUrl::fromEncoded(body.trimmed().split('\n').last());
        read(child);
        auto chunk = QUrl::fromEncoded(body.split('\n').value(2));
        read(chunk, true);
        QCOMPARE(body, QByteArray("audio"));
        QVERIFY(lastRequest.toLower().contains("range: bytes=0-4"));
        relay.reset();
        QVERIFY(relay.url(upstream).isEmpty());
    }
    void sidebarAccounts() {
        QTemporaryDir isolated;
        QVERIFY(isolated.isValid());
        const auto previous = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", isolated.path().toUtf8());
        const auto restore = qScopeGuard([previous] {
            if (previous.isNull())
                qunsetenv("XDG_DATA_HOME");
            else
                qputenv("XDG_DATA_HOME", previous);
        });
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, isolated.path());
        for (bool configured : {false, true}) {
            if (configured)
                QCOMPARE(QProcess::execute("/usr/bin/python",
                                           {"-I", QFINDTESTDATA("seed_accounts.py"),
                                            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}),
                         0);
            Theme theme(isolated.path());
            Client api;
            Player player(&api);
            Books books(&player);
            Podcasts pods(&player);
            Surface::player = &player;
            QQmlApplicationEngine engine;
            auto ctx = engine.rootContext();
            ctx->setContextProperty("theme", &theme);
            ctx->setContextProperty("api", &api);
            ctx->setContextProperty("playback", &player);
            ctx->setContextProperty("books", &books);
            ctx->setContextProperty("pods", &pods);
            engine.load(QUrl("qrc:/Main.qml"));
            QVERIFY(!engine.rootObjects().isEmpty());
            auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
            auto row = [&](const char *name) { return win->findChild<QQuickItem *>(name); };
            auto jellyfin = row("jellyfinAccount");
            auto shelf = row("audiobookshelfAccount");
            auto nextpod = row("nextPodAccount");
            QVERIFY(jellyfin && shelf && nextpod);
            QCOMPARE(jellyfin->property("actionText").toString(), "Sign in");
            QCOMPARE(shelf->property("connected").toBool(), configured);
            QCOMPARE(nextpod->property("connected").toBool(), configured);
            QCOMPARE(shelf->property("actionText").toString(), configured ? "reader" : "Sign in");
            QCOMPARE(nextpod->property("actionText").toString(), configured ? "listener" : "Sign in");
            QCOMPARE(shelf->property("address").toString(), configured ? "127.0.0.1:1/books" : "");
            QCOMPARE(nextpod->property("address").toString(), configured ? "sync.example.invalid/cloud" : "");
            win->resize(win->minimumWidth(), win->minimumHeight());
            QTest::qWait(50);
            for (auto item : {jellyfin, shelf, nextpod}) {
                auto bounds = item->mapRectToScene(item->boundingRect());
                QVERIFY(item->isVisible() && bounds.height() > 0 && bounds.top() >= 0 &&
                        bounds.bottom() <= win->height());
            }
            for (auto [button, dialog] : {std::make_pair(shelf, "audiobookshelfAccountDialog"),
                                          std::make_pair(nextpod, "nextPodAccountDialog")}) {
                QTest::mouseClick(win, Qt::LeftButton, {},
                                  button->mapToScene(button->boundingRect().center()).toPoint());
                auto popup = win->findChild<QObject *>(dialog);
                QTRY_VERIFY(popup && popup->property("opened").toBool());
                QVERIFY(QMetaObject::invokeMethod(popup, "close"));
                QTRY_VERIFY(!popup->property("visible").toBool());
            }
            QTest::mouseClick(win, Qt::LeftButton, {},
                              jellyfin->mapToScene(jellyfin->boundingRect().center()).toPoint());
            QTRY_VERIFY(row("address") && row("address")->hasActiveFocus());
        }
    }
    void audiobookPlayback() {
        QString server = qEnvironmentVariable("HOMETHEATER_TEST_ABS");
        if (server.isEmpty())
            QSKIP("Requires the disposable Audiobookshelf test catalog.");
        QVERIFY(QUrl(server).host() == "127.0.0.1");
        QTemporaryDir isolated, folder;
        QVERIFY(isolated.isValid() && folder.isValid());
        const auto prior = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", isolated.path().toUtf8());
        const auto restore = qScopeGuard([prior] {
            if (prior.isNull())
                qunsetenv("XDG_DATA_HOME");
            else
                qputenv("XDG_DATA_HOME", prior);
        });
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, isolated.path());
        Theme theme(isolated.path());
        Client api;
        Player player(&api);
        player.setVolume(0);
        Books books(&player);
        Podcasts pods(&player);
        Surface::player = &player;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("api", &api);
        engine.rootContext()->setContextProperty("books", &books);
        engine.rootContext()->setContextProperty("pods", &pods);
        engine.rootContext()->setContextProperty("playback", &player);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        auto tab = win->findChild<QQuickItem *>("openAudiobooks");
        QVERIFY(tab && tab->isVisible());
        QVERIFY(QMetaObject::invokeMethod(tab, "click"));
        QTRY_VERIFY(win->findChild<QQuickItem *>("bookList"));
        QTRY_VERIFY(!books.busy());
        books.run("login", {{"base", server},
                            {"user", "reader"},
                            {"password", qEnvironmentVariable("HOMETHEATER_TEST_ABS_PASSWORD")}});
        QTRY_VERIFY_WITH_TIMEOUT(!books.busy(), 15000);
        auto list = [&] { return books.property("library").toMap()["rows"].toList(); };
        QCOMPARE(list().size(), 2);
        auto book = [&] {
            for (auto r : list())
                if (r.toMap()["title"] == "The Night Crossing")
                    return r.toMap();
            return QVariantMap{};
        };
        QVariantMap id{{"id", book()["id"]}};
        QVERIFY(!id["id"].toString().isEmpty());
        books.run("play", id);
        QTRY_VERIFY_WITH_TIMEOUT(player.ready(), 15000);
        QVERIFY(player.book());
        QTRY_VERIFY(player.length() > 149 && player.length() < 151);
        player.seek(83);
        QTRY_VERIFY(std::abs(player.seconds() - 83) < 2);
        player.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!books.busy(), 8000);
        QVERIFY(std::abs(book()["position"].toDouble() - 83) < 2);
        books.run("folder", {{"url", QUrl::fromLocalFile(folder.path()).toString()}, {"downloadId", id["id"]}});
        QTRY_VERIFY_WITH_TIMEOUT(!books.busy(), 10000);
        QVERIFY(book()["local"].toBool());
        QDir base(folder.path());
        auto dirs = base.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        QCOMPARE(dirs.size(), 1);
        QFile unrelated(base.filePath(dirs[0] + "/my-notes.txt"));
        QVERIFY(unrelated.open(QIODevice::WriteOnly));
        unrelated.close();
        books.run("refresh");
        QVERIFY(books.canPlayLocal());
        books.run("localPlay", id);
        QTRY_VERIFY_WITH_TIMEOUT(player.ready(), 10000);
        QTRY_VERIFY(std::abs(player.seconds() - 83) < 2);
        player.seek(149.5);
        QTRY_VERIFY_WITH_TIMEOUT(!player.active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!books.busy(), 8000);
        QVERIFY(book()["finished"].toBool());
        books.run("remove", id);
        QTRY_VERIFY(!books.busy());
        QVERIFY(!book()["saved"].toBool() && unrelated.exists() && book()["finished"].toBool());
        books.run("disconnect");
        QTRY_VERIFY(!books.busy());
    }
    void podcastPlayback() {
        QTemporaryDir isolated;
        QVERIFY(isolated.isValid());
        const auto prior = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", isolated.path().toUtf8());
        const auto restore = qScopeGuard([prior] {
            if (prior.isNull())
                qunsetenv("XDG_DATA_HOME");
            else
                qputenv("XDG_DATA_HOME", prior);
        });
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, isolated.path());
        QCOMPARE(QProcess::execute("/usr/bin/python",
                                   {"-I", QFINDTESTDATA("seed_podcast.py"),
                                    QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}),
                 0);
        Theme theme(isolated.path());
        Client api;
        Player player(&api);
        player.setVolume(0);
        Books books(&player);
        Podcasts pods(&player);
        Surface::player = &player;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("books",&books);
        engine.rootContext()->setContextProperty("pods", &pods);
        engine.rootContext()->setContextProperty("api", &api);
        engine.rootContext()->setContextProperty("playback", &player);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(win);
        auto open = win->findChild<QQuickItem *>("openPodcasts");
        QVERIFY(open);
        QTRY_VERIFY(open->isVisible());
        QVERIFY(QMetaObject::invokeMethod(open, "click"));
        QTRY_VERIFY(win->findChild<QQuickItem *>("podcastList"));
        QPointer<QQuickItem> list = win->findChild<QQuickItem *>("podcastList");
        QTRY_COMPARE(list->property("count").toInt(), 2);
        QQuickItem *second = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, second),
                                              Q_ARG(int, 1)) && second);
        auto options = second->findChild<QQuickItem *>("episodeOptions");
        QVERIFY(options);
        QTest::mouseClick(win, Qt::LeftButton, {}, options->mapToScene(options->boundingRect().center()).toPoint());
        auto dismiss = options->findChild<QQuickItem *>("dismissEpisode");
        QTRY_VERIFY(dismiss && dismiss->window() && dismiss->isVisible() && dismiss->isEnabled());
        QTest::mouseClick(dismiss->window(), Qt::LeftButton, {},
                          dismiss->mapToScene(dismiss->boundingRect().center()).toPoint());
        QTRY_COMPARE(list->property("count").toInt(), 1);
        QVERIFY(!player.active());
        QTest::mouseClick(win, Qt::LeftButton, {}, list->mapToScene(QPointF(50, 30)).toPoint());
        QTRY_VERIFY(player.ready());
        QVERIFY(player.podcast());
        win->requestActivate();
        QTRY_VERIFY(win->isActive());
        QTest::keyClick(win, Qt::Key_Right);
        QTRY_VERIFY(player.seconds() >= 10 && player.seconds() < 12);
        player.setPaused(true);
        QTRY_VERIFY(player.isPaused());
        auto rewind = win->findChild<QQuickItem *>("podcastRewind");
        auto forward = win->findChild<QQuickItem *>("podcastForward");
        QVERIFY(rewind && rewind->isVisible() && forward && forward->isVisible());
        const double pausedAt = player.seconds();
        QTest::mouseClick(win, Qt::LeftButton, {}, forward->mapToScene(forward->boundingRect().center()).toPoint());
        QTRY_VERIFY(qAbs(player.seconds() - pausedAt - 10) < 0.5);
        QTest::mouseClick(win, Qt::LeftButton, {}, rewind->mapToScene(rewind->boundingRect().center()).toPoint());
        QTRY_VERIFY(qAbs(player.seconds() - pausedAt) < 0.5);
        auto scrub = win->findChild<QQuickItem *>("seekSlider");
        QVERIFY(scrub);
        scrub->forceActiveFocus();
        QTest::keyClick(win, Qt::Key_Right);
        QTest::keyClick(win, Qt::Key_Right);
        QTRY_VERIFY(qAbs(player.seconds() - pausedAt - 20) < 0.5);
        QTest::keyClick(win, Qt::Key_Left);
        QTRY_VERIFY(qAbs(player.seconds() - pausedAt - 10) < 0.5);
        for (int i = 0; i < 3; ++i)
            QTest::keyClick(win, Qt::Key_Left);
        QTRY_VERIFY(qAbs(player.seconds()) < 0.5);
        QVERIFY(player.isPaused());
        auto booksLink = win->findChild<QQuickItem *>("openAudiobooks");
        auto homeLink = win->findChild<QQuickItem *>("navHome");
        QVERIFY(booksLink && homeLink && booksLink->isVisible());
        QVERIFY(QMetaObject::invokeMethod(booksLink, "click"));
        QTRY_VERIFY(win->findChild<QQuickItem *>("bookList"));
        QTRY_VERIFY(list.isNull());
        QVERIFY(booksLink->property("selected").toBool() && player.podcast());
        QVERIFY(QMetaObject::invokeMethod(homeLink, "click"));
        QTRY_VERIFY(win->findChild<QQuickItem *>("address"));
        QVERIFY(homeLink->property("selected").toBool() && player.podcast());
        auto address = win->findChild<QQuickItem *>("address");
        address->setProperty("text", "test");
        address->forceActiveFocus();
        address->setProperty("cursorPosition", 2);
        QTest::keyClick(win, Qt::Key_Left);
        QCOMPARE(address->property("cursorPosition").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(open, "click"));
        QTRY_VERIFY((list = win->findChild<QQuickItem *>("podcastList")) && list->isVisible());
        player.seek(3);
        QTRY_VERIFY(qAbs(player.seconds() - 3) < 0.5);
        player.stop();
        QTRY_VERIFY(pods.property("library").toMap()["episodes"].toList()[0].toMap()["pos"].toInt() >= 2);
        pods.play("sample");
        QTRY_VERIFY(player.ready());
        QTRY_VERIFY(player.seconds() >= 2);
        player.seek(player.length() - 4);
        QTRY_VERIFY(player.seconds() >= player.length() - 4.5);
        QTest::keyClick(win, Qt::Key_Right);
        QTRY_VERIFY_WITH_TIMEOUT(!player.active(), 5000);
        QTRY_COMPARE(list->property("count").toInt(), 0);
        QTRY_VERIFY(
            !QFileInfo::exists(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/podcasts/" +
                               QCryptographicHash::hash("sample", QCryptographicHash::Sha256).toHex() + ".audio"));
        QVERIFY(!api.signedIn());
    }
    void playbackAndNavigation() {
        QTemporaryDir isolated;
        QVERIFY(isolated.isValid());
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, isolated.path());
        QString server = qEnvironmentVariable("HOMETHEATER_TEST_SERVER");
        if (server.isEmpty())
            QSKIP("Requires a disposable local Jellyfin server.");
        QUrl testUrl(server);
        QVERIFY(testUrl.host() == "127.0.0.1" || testUrl.host() == "localhost");
        QString password = qEnvironmentVariable("HOMETHEATER_TEST_PASSWORD");
        QVERIFY(!password.isEmpty());
        QString language = isolated.filePath("language");
        Translator translator(language);
        qApp->installTranslator(&translator);
        Theme theme(isolated.path());
        Client api;
        Player player(&api);
        connect(&api, &Client::page, [](int, QString kind, QVariantList rows, int, QString error) {
            qInfo() << "Fetched" << kind << rows.size() << error;
        });
        player.setVolume(0);
        Books books(&player);
        Podcasts pods(&player);
        Surface::player = &player;
        QQmlApplicationEngine engine;
        connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
        engine.rootContext()->setContextProperty("books",&books);
        engine.rootContext()->setContextProperty("pods", &pods);
        engine.rootContext()->setContextProperty("api", &api);
        engine.rootContext()->setContextProperty("playback", &player);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(win);
        Mpris mpris(&player, win);
        win->resize(1120, 740);
        QTest::qWait(350);
        auto obj = [win](const char *name) { return win->findChild<QObject *>(name); };
        auto click = [win](QObject *o) {
            auto it = qobject_cast<QQuickItem *>(o);
            if (!it || !it->isVisible() || it->width() < 1 || it->height() < 1)
                return false;
            QTest::mouseClick(win, Qt::LeftButton, {}, it->mapToScene(it->boundingRect().center()).toPoint());
            return true;
        };
        auto snap = [win](QString name) {
            QString dir = qEnvironmentVariable("HOMETHEATER_SNAPSHOT_DIR");
            if (!dir.isEmpty())
                win->grabWindow().save(dir + "/" + name + ".png");
        };
        QVERIFY(obj("address"));
        obj("address")->setProperty("text", server);
        snap("login");
        QFile lang(language);
        QVERIFY(lang.open(QIODevice::WriteOnly));
        lang.write("da");
        lang.close();
        QTRY_COMPARE(obj("submit")->property("text").toString(), "Hent en kode");
        snap("login-da");
        QVERIFY(lang.open(QIODevice::WriteOnly | QIODevice::Truncate));
        lang.write("en");
        lang.close();
        QTRY_COMPARE(obj("submit")->property("text").toString(), "Get a code");
        QVERIFY(click(obj("passwordMode")));
        QVERIFY(obj("username")->property("visible").toBool());
        obj("username")->setProperty("text", "studio");
        obj("password")->setProperty("text", password);
        QVERIFY(click(obj("remember")));
        QVERIFY(!obj("remember")->property("checked").toBool());
        QVERIFY(click(obj("submit")));
        QTRY_VERIFY_WITH_TIMEOUT(api.signedIn(), 10000);
        auto jellyfinAccount = obj("jellyfinAccount");
        QVERIFY(jellyfinAccount && jellyfinAccount->property("connected").toBool());
        QVERIFY(jellyfinAccount->property("identity").toString().contains("studio"));
        QCOMPARE(jellyfinAccount->property("endpoint").toString(), server);
        QVERIFY(click(jellyfinAccount));
        auto jellyfinDialog = obj("jellyfinAccountDialog");
        QTRY_VERIFY(jellyfinDialog && jellyfinDialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(jellyfinDialog, "close"));
        QTRY_VERIFY(!jellyfinDialog->property("visible").toBool());
        auto lib = obj("libraryView");
        QVERIFY(lib);
        auto count = [lib](QString key) {
            QQmlExpression e(qmlContext(lib), lib, key + ".length");
            return e.evaluate().toInt();
        };
        QTRY_VERIFY_WITH_TIMEOUT(count("libraries") >= 2, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(count("recent") > 0, 10000);
        QTest::qWait(350);
        snap("home");
        auto js = [lib](QString expr) {
            QQmlExpression expression(qmlContext(lib), lib, expr);
            auto v = expression.evaluate();
            if (expression.hasError())
                qWarning() << expression.error();
            return v;
        };
        auto side = win->findChild<QQuickItem *>("sidebar");
        auto home = win->findChild<QQuickItem *>("navHome");
        auto podcasts = win->findChild<QQuickItem *>("openPodcasts");
        auto audiobooks = win->findChild<QQuickItem *>("openAudiobooks");
        auto heading = win->findChild<QQuickItem *>("librariesHeading");
        QVERIFY(side && home && podcasts && audiobooks && heading);
        QVERIFY(!win->property("footer").value<QObject *>());
        QCOMPARE(side->mapToScene({}).x(), 0.);
        qreal lastY = -1;
        for (auto link : {home, podcasts, audiobooks, heading}) {
            QVERIFY(link->isVisible());
            const auto pos = link->mapToScene({});
            QVERIFY(pos.x() < side->width() && pos.y() > lastY);
            lastY = pos.y();
        }
        QVERIFY(click(podcasts));
        QTRY_VERIFY(obj("podcastList") && podcasts->property("selected").toBool());
        QVERIFY(click(audiobooks));
        QTRY_VERIFY(obj("bookList") && audiobooks->property("selected").toBool());
        QVERIFY(!podcasts->property("selected").toBool());
        const auto movieId = js("libraries.find(x=>x.CollectionType==='movies').Id").toString();
        QVERIFY(!movieId.isEmpty());
        const auto libraryButtons = side->findChild<QQuickItem *>("libraryLinks");
        QVERIFY(libraryButtons);
        QQuickItem *movies = nullptr;
        for (auto button : libraryButtons->childItems())
            if (button->objectName() == "navLibrary_" + movieId)
                movies = button;
        QVERIFY(movies && movies->mapToScene({}).y() > lastY);
        QVERIFY(click(movies));
        QTRY_VERIFY(movies->property("selected").toBool() && !audiobooks->property("selected").toBool());
        QVERIFY(js("route.kind === 'movies'").toBool());
        QVERIFY(click(podcasts));
        QVERIFY(click(home));
        QTRY_VERIFY(home->property("selected").toBool() && js("isHome").toBool());
        QVERIFY(click(movies));
        QTRY_VERIFY_WITH_TIMEOUT(count("entries") >= 1, 8000);
        if (qEnvironmentVariableIsSet("HOMETHEATER_TEST_CATALOG")) {
            QTRY_COMPARE(count("entries"), 129);
            QCOMPARE(js("new Set(entries.map(x=>x.Id)).size").toInt(), 129);
            js("go('search','Search results','','ZZ Catalog')");
            QTRY_COMPARE(count("entries"), 125);
            const auto lastId = js("entries[124].Id").toString();
            QVERIFY(!lastId.isEmpty());
            js("refresh()");
            QTRY_VERIFY(!lib->property("busy").toBool());
            QCOMPARE(count("entries"), 125);
            QCOMPARE(js("entries[124].Id").toString(), lastId);
            js("back()");
            QTRY_COMPARE(count("entries"), 129);
        }
        js("choose(entries.find(x=>x.Name.startsWith('Signal Coast')) || entries[0],0)");
        QSignalSpy negotiated(&api, &Client::stream);
        js("playVideo()");
        QTRY_VERIFY_WITH_TIMEOUT(
            !player.property("loading").toBool() && player.property("position").toDouble() > 0.4, 15000);
        QVERIFY(win->property("playerView").toBool());
        QVERIFY(!side->isVisible());
        player.toggle();
        QTRY_VERIFY(player.property("paused").toBool());
        player.seek(8);
        QTRY_VERIFY(std::abs(player.property("position").toDouble() - 8) < 1);
        snap("video");
        QTRY_VERIFY(player.property("tracks").toList().size() >= 2);
        if (QGuiApplication::platformName() == "wayland") {
            auto frame = win->grabWindow();
            int colorful = 0;
            for (int y = frame.height() / 3; y < frame.height() * 2 / 3; y += 13)
                for (int x = frame.width() / 5; x < frame.width() * 4 / 5; x += 11)
                    if (frame.pixelColor(x, y).hsvSaturation() > 100)
                        ++colorful;
            QVERIFY2(colorful > 50, "The video surface did not render the color-bar fixture.");
        }
        const auto filmId = player.property("item").toMap().value("Id");
        player.stop();
        QVERIFY(!player.active());
        api.finishReports();
        js("go('home','Home')");
        QTRY_VERIFY_WITH_TIMEOUT(count("resumeItems") > 0, 10000);
        auto resumed = js("resumeItems[0]").toMap();
        QCOMPARE(resumed.value("Id"), filmId);
        double saved = resumed.value("UserData").toMap().value("PlaybackPositionTicks").toDouble() / 1e7;
        QVERIFY(std::abs(saved - 8) < 1.5);
        js("choose(resumeItems[0])");
        auto dismiss = obj("dismissResume");
        QVERIFY(dismiss && click(dismiss));
        QTRY_VERIFY(!js("resumeItems.some(r=>r.Id===detail.Id)").toBool());
        js("refresh()");
        QTRY_VERIFY(!lib->property("busy").toBool());
        QVERIFY(!js("resumeItems.some(r=>r.Id===detail.Id)").toBool());
        js("choose(libraries.find(x=>x.CollectionType==='movies'))");
        QTRY_VERIFY(count("entries") > 0);
        QVERIFY(std::abs(js("entries.find(x=>x.Id===detail.Id).UserData.PlaybackPositionTicks").toDouble() / 1e7 -
                         saved) < 1);
        js("go('home','Home')");

        api.setQuality(3);
        negotiated.clear();
        player.play(resumed, {});
        QTRY_VERIFY_WITH_TIMEOUT(!negotiated.isEmpty(), 10000);
        QCOMPARE(negotiated.last().at(4).toString(), "Transcode");
        QTRY_VERIFY_WITH_TIMEOUT(!player.property("loading").toBool() &&
                                     player.property("position").toDouble() > 6.5 && player.active(),
                                 20000);
        QTest::qWait(650);
        QVERIFY(player.active());
        player.stop();
        api.finishReports();
        js("refresh()");
        QTRY_VERIFY_WITH_TIMEOUT(js("resumeItems.some(r=>r.Id===detail.Id)").toBool(), 10000);
        api.setQuality(0);
        if (qEnvironmentVariableIsSet("HOMETHEATER_TEST_MUSIC_VIEWS")) {
            js("choose(libraries.find(x=>x.Name==='Music'))");
            QTRY_COMPARE(count("entries"), 2);
            QVERIFY(click(obj("musicTab_artists")));
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Juniper,Zinnia");
            snap("artists");
            js("choose(entries[0])");
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Movement 1,Movement 2");
            js("back()");
            QTRY_VERIFY(obj("musicTab_artists")->property("selected").toBool());
            QVERIFY(click(obj("musicTab_songs")));
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Movement 1,Movement 2,Waterline song");
            snap("all-songs");
            js("choose(entries[1],1)");
            QTRY_VERIFY(player.ready());
            QCOMPARE(player.currentItem().value("Name").toString(), "Movement 2");
            QCOMPARE(player.upcoming().size(), 1);
            QCOMPARE(player.upcoming()[0].toMap().value("Name").toString(), "Waterline song");
            js("choose(libraries.find(x=>x.Name==='Other Music'))");
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Archive song");
            QVERIFY(obj("musicTab_songs")->property("selected").toBool());
            QVERIFY(click(obj("musicTab_artists")));
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Juniper");
            js("choose(entries[0])");
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Archive song");
            player.stop();
            api.finishReports();
            js("back()");
            QVERIFY(click(obj("musicTab_albums")));
            QTRY_COMPARE(js("entries.map(x=>x.Name).join(',')").toString(), "Archive");
        }
        js("choose(libraries.find(x=>x.CollectionType==='music'))");
        QTRY_VERIFY_WITH_TIMEOUT(count("entries") >= 1, 8000);
        js("choose(entries[0],0)");
        QTRY_VERIFY_WITH_TIMEOUT(count("entries") >= 2, 8000);
        js("choose(entries[0],0)");
        QTRY_VERIFY_WITH_TIMEOUT(player.property("position").toDouble() > .3, 10000);
        QVERIFY(player.hasNext());
        auto first = player.property("item").toMap().value("Id");
        QTRY_VERIFY_WITH_TIMEOUT(player.property("item").toMap().value("Id") != first && player.active(), 12000);
        QTRY_VERIFY_WITH_TIMEOUT(player.property("position").toDouble() > .3, 6000);
        snap("music");
        player.stop();
        api.finishReports();
        QVariantMap dismissedEpisode;
        if (qEnvironmentVariableIsSet("HOMETHEATER_TEST_SEASON")) {
            js("choose(libraries.find(x=>x.CollectionType==='tvshows'))");
            QTRY_VERIFY(count("entries") > 0);
            js("choose(entries[0])");
            QTRY_COMPARE(count("entries"), 2);
            js("choose(entries.find(x=>x.IndexNumber===1))");
            QTRY_COMPARE(count("entries"), 3);
            for (int i = 0; i < 3; ++i) {
                QSignalSpy written(&api, &Client::watchedResult);
                api.setWatched(js(QString("entries[%1].Id").arg(i)).toString(), false);
                QTRY_COMPARE(written.size(), 1);
                QVERIFY(written.first().at(2).toString().isEmpty());
            }
            QTRY_VERIFY(!lib->property("busy").toBool());
            QVERIFY(click(obj("playSeason")));
            auto episode = [&] { return player.property("item").toMap().value("IndexNumber").toInt(); };
            QTRY_COMPARE(episode(), 1);
            QTRY_COMPARE_WITH_TIMEOUT(episode(), 2, 12000);
            QVERIFY(win->property("playerView").toBool());
            QTRY_VERIFY(js("entries[0].UserData.Played").toBool());
            player.stop();
            api.finishReports();
            QVERIFY(!player.active() && !player.hasNext());
            QTRY_VERIFY(!lib->property("busy").toBool());
            QVERIFY(!js("entries[1].UserData.Played").toBool());
            QCOMPARE(obj("playSeason")->property("text").toString(), QString("Continue season"));
            snap("season-watched");
            QVERIFY(click(obj("playSeason")));
            QTRY_COMPARE(episode(), 2);
            player.stop();
            api.finishReports();
            js("choose(entries[1])");
            js("playVideo()");
            QTRY_VERIFY(player.hasNext());
            QTRY_COMPARE_WITH_TIMEOUT(episode(), 3, 12000);
            QVERIFY(!player.hasNext() && win->property("playerView").toBool());
            QTRY_VERIFY_WITH_TIMEOUT(!player.active(), 10000);
            api.finishReports();
            QTRY_VERIFY(js("entries.every(x=>x.UserData.Played)").toBool());
            js("choose(entries[0])");
            QTRY_VERIFY(obj("watchedToggle")->property("text").toString().contains("Mark unwatched"));
            QVERIFY(click(obj("watchedToggle")));
            QTRY_VERIFY(!js("detail.UserData.Played").toBool());
            QTRY_VERIFY(!js("entries[0].UserData.Played").toBool());
            QVERIFY(click(obj("watchedToggle")));
            QTRY_VERIFY(js("entries[0].UserData.Played").toBool());
            js("detailBox.close()");
            QTRY_VERIFY(!js("detailBox.visible").toBool());
            js("back()");
            QTRY_COMPARE(count("entries"), 2);
            js("choose(entries.find(x=>x.IndexNumber===2))");
            QTRY_COMPARE(count("entries"), 1);
            QVERIFY(!js("entries[0].UserData.Played").toBool());
            dismissedEpisode = js("entries[0]").toMap();
            js("choose(libraries.find(x=>x.CollectionType==='movies'))");
            QTRY_VERIFY(count("entries") > 0);
            js("choose(entries.find(x=>x.Name.startsWith('Signal Coast')))");
            js("playVideo()");
            QTRY_VERIFY(!player.property("loading").toBool() && player.active());
            player.seek(22);
            QTRY_VERIFY_WITH_TIMEOUT(!player.active(), 8000);
            api.finishReports();
            QTRY_VERIFY(js("entries.find(x=>x.Name.startsWith('Signal Coast')).UserData.Played").toBool());
            js("go('home','Home')");
            const auto episodeId = dismissedEpisode.value("Id").toString();
            const auto inNextUp = [&] {
                for (const auto &entry : lib->property("nextUp").toList())
                    if (entry.toMap().value("Id") == episodeId)
                        return true;
                return false;
            };
            QTRY_VERIFY(inNextUp());
            auto visualItem = [win](const QString &name) -> QQuickItem * {
                QList<QQuickItem *> pending{win->contentItem()};
                while (!pending.isEmpty()) {
                    auto item = pending.takeLast();
                    if (item->isVisible() && item->objectName() == name)
                        return item;
                    pending.append(item->childItems());
                }
                return nullptr;
            };
            QTRY_VERIFY(visualItem("dismissOptions_" + episodeId));
            QVERIFY(click(visualItem("dismissOptions_" + episodeId)));
            QTRY_VERIFY(visualItem("dismissAction"));
            QCOMPARE(visualItem("dismissAction")->property("text").toString(), "Remove from Next Up");
            QVERIFY(click(visualItem("dismissAction")));
            QTRY_VERIFY(!inNextUp());
            QVERIFY(js("hero.Id").toString() != episodeId);
            QVERIFY(!player.active());
            js("refresh()");
            QTRY_VERIFY(!lib->property("busy").toBool());
            QVERIFY(!inNextUp());

            qInfo() << "Verified continuous season playback, Stop, Continue season, season boundary, and Jellyfin "
                       "watched state for episodes and movies.";
        }
        if (qEnvironmentVariableIsSet("HOMETHEATER_TEST_DESKTOP")) {
            QVERIFY(!mpris.serviceName().isEmpty());
            auto dbus = [&](const QString &method, QStringList arguments = QStringList()) {
                QProcess client;
                QStringList args{"call",          "--session",
                                 "--dest",        mpris.serviceName(),
                                 "--object-path", "/org/mpris/MediaPlayer2",
                                 "--method",      method};
                client.start("gdbus", args + arguments);
                if (!client.waitForStarted(2000))
                    return QString("error");
                QDeadlineTimer deadline(4000);
                while (client.state() != QProcess::NotRunning && !deadline.hasExpired())
                    QTest::qWait(10);
                return client.exitCode() == 0 ? QString::fromUtf8(client.readAllStandardOutput())
                                              : QString::fromUtf8(client.readAllStandardError());
            };
            const QString iface = "org.mpris.MediaPlayer2.Player";
            auto property = [&](QString name) {
                return dbus("org.freedesktop.DBus.Properties.Get", {iface, name});
            };
            js("choose(libraries.find(x=>x.CollectionType==='music'))");
            QTRY_VERIFY(count("entries") > 0);
            auto album = js("entries[0]").toMap();
            js("choose(entries[0])");
            QTRY_COMPARE(count("entries"), 2);
            auto one = js("entries[0]").toMap(), two = js("entries[1]").toMap();
            player.enqueue(one, false);
            QTRY_VERIFY(player.ready());
            QCOMPARE(dbus(iface + ".Pause").trimmed(), "()");
            QTRY_VERIFY(player.isPaused());
            QVERIFY(property("PlaybackStatus").contains("Paused"));
            QVERIFY(property("Metadata").contains("Juniper"));
            QVERIFY(property("Metadata").contains("Movement 1"));
            QCOMPARE(dbus(iface + ".Seek", {"1000000"}).trimmed(), "()");
            QTRY_VERIFY(player.seconds() >= 1.0);
            player.enqueue(album, false);
            player.enqueue(two, true);
            QTRY_COMPARE(player.upcoming().size(), 3);
            QCOMPARE(player.upcoming()[0].toMap().value("Id"), two.value("Id"));
            player.moveQueued(0, 1);
            player.removeQueued(0);
            QCOMPARE(player.upcoming().size(), 2);
            QCOMPARE(player.currentItem().value("Id"), one.value("Id"));
            QVERIFY(click(obj("showQueue")));
            QTRY_VERIFY(obj("queueDrawer")->property("opened").toBool());
            snap("queue");
            QVERIFY(QMetaObject::invokeMethod(obj("queueDrawer"), "close"));
            QCOMPARE(dbus(iface + ".PlayPause").trimmed(), "()");
            QTRY_VERIFY(!player.isPaused());
            QCOMPARE(dbus(iface + ".Next").trimmed(), "()");
            QTRY_COMPARE(player.currentItem().value("Id"), two.value("Id"));
            QTRY_VERIFY(player.ready());
            QCOMPARE(dbus(iface + ".Previous").trimmed(), "()");
            QTRY_COMPARE(player.currentItem().value("Id"), one.value("Id"));
            QCOMPARE(dbus(iface + ".Stop").trimmed(), "()");
            QTRY_VERIFY(!player.active());
            player.enqueue(album, false);
            player.stop();
            QTest::qWait(250);
            QVERIFY(!player.active());

            js("choose(libraries.find(x=>x.CollectionType==='tvshows'))");
            QTRY_VERIFY(count("entries") > 0);
            js("choose(entries[0])");
            QTRY_COMPARE(count("entries"), 2);
            js("choose(entries.find(x=>x.IndexNumber===1))");
            QTRY_COMPARE(count("entries"), 3);
            const auto first = js("entries[0]").toMap(), second = js("entries[1]").toMap(),
                       third = js("entries[2]").toMap();
            for (const auto &episode : {first, second, third}) {
                QSignalSpy saved(&api, &Client::watchedResult);
                api.setWatched(episode.value("Id").toString(), episode == first);
                QTRY_COMPARE(saved.size(), 1);
            }
            js("go('home','Home')");
            QTRY_VERIFY_WITH_TIMEOUT(js("nextUp.some(x=>x.IndexNumber===2 && x.ParentIndexNumber===1)").toBool(),
                                     5000);
            snap("next-up");
            js("startVideo(nextUp.find(x=>x.IndexNumber===2 && x.ParentIndexNumber===1))");
            QTRY_VERIFY(player.ready());
            QCOMPARE(player.currentItem().value("Id"), second.value("Id"));
            QTRY_COMPARE(player.currentSegment().value("Type").toString(), "Intro");
            QVERIFY(click(obj("skipSegment")));
            QTRY_VERIFY(player.seconds() >= 1.9);
            QTRY_COMPARE(player.currentSegment().value("Type").toString(), "Outro");
            QVERIFY(click(obj("stopAfter")));
            QVERIFY(player.stopAfter());
            snap("credits");
            QTRY_VERIFY_WITH_TIMEOUT(!player.active(), 6000);
            api.finishReports();
            js("go('home','Home')");
            QTRY_VERIFY(js("nextUp.some(x=>x.IndexNumber===3 && x.ParentIndexNumber===1)").toBool());
            if (js("hero.Id").toString() == third.value("Id").toString()) {
                QVERIFY(click(obj("dismissFeaturedNextUp")));
                QTRY_VERIFY(!js("nextUp.some(x=>x.IndexNumber===3 && x.ParentIndexNumber===1)").toBool());
                QVERIFY(!player.active());
            }
            player.play(second, {third});
            QTRY_VERIFY(player.ready());
            player.seek(3);
            QTRY_COMPARE(player.currentSegment().value("Type").toString(), "Outro");
            player.playAfterCredits();
            QTRY_COMPARE(player.currentItem().value("Id"), third.value("Id"));
            QTRY_VERIFY(player.ready());
            player.seek(3);
            QTRY_COMPARE(player.currentSegment().value("Type").toString(), "Outro");
            player.skipSegment();
            QTRY_VERIFY_WITH_TIMEOUT(!player.active(), 3500);
            api.finishReports();
            qInfo() << "Verified Next Up, queue editing and album ordering, desktop D-Bus controls, and real "
                       "Jellyfin intro and credits markers.";
        }
        api.logout();
        QVERIFY(!api.signedIn());
        QCOMPARE(jellyfinAccount->property("actionText").toString(), "Sign in");
        QVERIFY(jellyfinAccount->property("endpoint").toString().isEmpty());
        api.login(server, QString(server).replace("127.0.0.1", "localhost"), {}, {}, true, false);
        QTRY_VERIFY_WITH_TIMEOUT(!api.property("quickCode").toString().isEmpty(), 10000);
        QNetworkAccessManager approval;
        auto post = [&](QString path, QJsonObject body, QByteArray auth) {
            QNetworkRequest req{QUrl(qEnvironmentVariable("HOMETHEATER_TEST_SERVER") + path)};
            req.setRawHeader("Authorization", auth);
            req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            req.setTransferTimeout(5000);
            auto result = approval.post(req, QJsonDocument(body).toJson());
            QEventLoop wait;
            connect(result, &QNetworkReply::finished, &wait, &QEventLoop::quit);
            wait.exec();
            return result;
        };
        QByteArray header =
            "MediaBrowser Client=\"Fixture\", Device=\"Approval\", DeviceId=\"fixture-approval\", Version=\"1\"";
        auto auth = post("/Users/AuthenticateByName", {{"Username", "studio"}, {"Pw", password}}, header);
        QCOMPARE(auth->error(), QNetworkReply::NoError);
        header += ", Token=\"" +
                  QJsonDocument::fromJson(auth->readAll()).object().value("AccessToken").toString().toUtf8() + "\"";
        auto authorized = post("/QuickConnect/Authorize?code=" + api.property("quickCode").toString(), {}, header);
        QCOMPARE(authorized->error(), QNetworkReply::NoError);
        QTRY_VERIFY_WITH_TIMEOUT(api.signedIn(), 10000);
        api.logout();
        if (qEnvironmentVariableIsSet("HOMETHEATER_TEST_KEYRING")) {
            api.login(server, QString(server).replace("127.0.0.1", "localhost"), "studio", password, false, true);
            QTRY_VERIFY_WITH_TIMEOUT(api.signedIn(), 10000);
            QTRY_VERIFY_WITH_TIMEOUT(!QSettings().value("credential").toString().isEmpty(), 10000);
            Client restored;
            restored.restore();
            QTRY_VERIFY_WITH_TIMEOUT(restored.signedIn(), 10000);
            QCOMPARE(QUrl(restored.endpoint()).host(), "localhost");
            QSettings().setValue("local", "http://127.0.0.1:1");
            Client fallback;
            fallback.restore();
            QTRY_VERIFY_WITH_TIMEOUT(fallback.signedIn(), 10000);
            QCOMPARE(fallback.endpoint(), server);
            fallback.logout();
            QVERIFY(QSettings().value("credential").toString().isEmpty());
            qInfo() << "Verified keyring restoration, preferred LAN endpoint and fallback to main address.";
        }
        if (!dismissedEpisode.isEmpty()) {
            Client reopened;
            reopened.login(server, {}, "studio", password, false, false);
            QTRY_VERIFY(reopened.signedIn());
            QSignalSpy pages(&reopened, &Client::page);
            reopened.fetch("nextUp", {}, {}, 1);
            QTRY_COMPARE(pages.size(), 1);
            QVERIFY(pages.first().at(4).toString().isEmpty());
            for (const auto &entry : pages.takeFirst().at(2).toList())
                QVERIFY(entry.toMap().value("Id") != dismissedEpisode.value("Id"));
            reopened.fetch("season", dismissedEpisode.value("SeasonId").toString(), {}, 2);
            QTRY_COMPARE(pages.size(), 1);
            QVERIFY(pages.first().at(4).toString().isEmpty());
            const auto season = pages.first().at(2).toList();
            QCOMPARE(season.size(), 1);
            QCOMPARE(season.first().toMap().value("Id"), dismissedEpisode.value("Id"));
            QCOMPARE(season.first().toMap().value("UserData"), dismissedEpisode.value("UserData"));
        }
        qInfo() << "Verified Jellyfin Quick Connect, saved position, subtitles, and bitrate-limited HLS playback.";
        qInfo() << "Validated sign-in, browsing, video, pause, seek, track enumeration, album playback, queue "
                   "advance, and logout.";
    }
};
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName("HomeTheater-test");
    app.setApplicationName("hometheater-test");
    app.setApplicationVersion("1.0.0");
    QQuickStyle::setStyle("Material");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    std::setlocale(LC_NUMERIC, "C");
    qmlRegisterType<Surface>("HomeTheater", 1, 0, "VideoSurface");
    Smoke suite;
    return QTest::qExec(&suite, argc, argv);
}
#include "smoke.moc"
