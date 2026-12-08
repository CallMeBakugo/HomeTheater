#include "mediarelay.h"
#include <QCryptographicHash>
#include <QUrlQuery>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QUuid>

#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QSet>

class RelayWorker : public QObject {
  public:
    explicit RelayWorker(QObject *parent = nullptr);
    ~RelayWorker() override { reset(); }
    void reset();
    bool start(QUrl base, QByteArray key);
    QUrl url(QUrl upstream);

  private:
    void accept(QTcpSocket *socket);
    void serve(QTcpSocket *socket, const QByteArray &headers);
    QTcpServer listener;
    QNetworkAccessManager network;
    QUrl origin;
    QByteArray salt;
    QHash<QByteArray, QUrl> routes;
    QByteArray playlist(const QByteArray &body, const QUrl &base);
    QByteArray credential;
    QSet<QTcpSocket *> peers;
};

MediaRelay::MediaRelay() : worker(new RelayWorker()) {
    worker->moveToThread(&thread);
    QObject::connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    thread.start();
}

MediaRelay::~MediaRelay() {
    thread.quit();
    thread.wait();
}

void MediaRelay::reset() {
    QMetaObject::invokeMethod(worker, [this] { worker->reset(); }, Qt::BlockingQueuedConnection);
}

bool MediaRelay::start(QUrl base, QByteArray key) {
    bool ready = false;
    QMetaObject::invokeMethod(worker, [&] { ready = worker->start(base, key); }, Qt::BlockingQueuedConnection);
    return ready;
}

QUrl MediaRelay::url(QUrl upstream) {
    QUrl local;
    QMetaObject::invokeMethod(worker, [&] { local = worker->url(upstream); }, Qt::BlockingQueuedConnection);
    return local;
}

RelayWorker::RelayWorker(QObject *parent) : QObject(parent), listener(this), network(this) {
    listener.setProxy(QNetworkProxy::NoProxy);
    connect(&listener, &QTcpServer::newConnection, this, [this] {
        while (auto *socket = listener.nextPendingConnection())
            accept(socket);
    });
}

void RelayWorker::reset() {
    listener.close();
    const auto old = peers;
    for (auto *socket : old)
        socket->abort();
    credential.clear();
    salt.clear();
    routes.clear();
}

bool RelayWorker::start(QUrl base, QByteArray key) {
    reset();
    origin = base;
    credential = key;
    salt = QUuid::createUuid().toRfc4122();
    return !key.isEmpty() && listener.listen(QHostAddress::LocalHost);
}

QUrl RelayWorker::url(QUrl upstream) {
    const int defaultPort = origin.scheme() == "https" ? 443 : 80;
    if (!listener.isListening() || !upstream.isValid() || upstream.scheme() != origin.scheme() ||
        upstream.host() != origin.host() || upstream.port(defaultPort) != origin.port(defaultPort) ||
        !upstream.userInfo().isEmpty())
        return {};
    QUrlQuery cleaned;
    for (const auto &[key, value] : QUrlQuery(upstream).queryItems(QUrl::FullyEncoded)) {
        auto name = QUrl::fromPercentEncoding(key.toLatin1()).toLower();
        if (name != "api_key" && name != "apikey" && name != "access_token")
            cleaned.addQueryItem(key, value);
    }
    upstream.setQuery(cleaned);
    upstream.setFragment({});
    auto path = "/" + QCryptographicHash::hash(salt + upstream.toEncoded(), QCryptographicHash::Sha256).toHex();
    // FFmpeg uses the suffix for HLS format detection and its segment extension allowlist.
    auto ext = upstream.path().section('/', -1).section('.', -1).toLower();
    static const QRegularExpression extension("^[a-z0-9]{1,8}$");
    if (upstream.path().section('/', -1).contains('.') && extension.match(ext).hasMatch())
        path += "." + ext.toLatin1();
    routes.insert(path, upstream);
    return QUrl("http://127.0.0.1:" + QString::number(listener.serverPort()) + QString::fromLatin1(path));
}

QByteArray RelayWorker::playlist(const QByteArray &body, const QUrl &base) {
    auto lines = body.split('\n');
    if (lines.empty() || lines.first().trimmed() != "#EXTM3U") return {};
    static const QRegularExpression attribute(R"rx(\bURI="([^"]*)")rx");
    for (auto &line : lines) {
        auto text = QString::fromUtf8(line).trimmed();
        if (text.isEmpty()) continue;
        if (!text.startsWith('#')) {
            auto local = url(base.resolved(QUrl(text, QUrl::StrictMode)));
            if (local.isEmpty()) return {};
            line = local.toEncoded();
        } else if (text.contains("URI=")) {
            auto matches = attribute.globalMatch(text);
            QString rewritten;
            qsizetype offset = 0;
            while (matches.hasNext()) {
                auto match = matches.next();
                auto local = url(base.resolved(QUrl(match.captured(1), QUrl::StrictMode)));
                if (local.isEmpty()) return {};
                rewritten += text.mid(offset, match.capturedStart(1) - offset) + local.toString();
                offset = match.capturedEnd(1);
            }
            if (!offset) return {};
            line = (rewritten + text.mid(offset)).toUtf8();
        }
    }
    return lines.join('\n');
}

static void reject(QTcpSocket *socket, int code) {
    socket->write("HTTP/1.1 " + QByteArray::number(code) +
                  " Error\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
    socket->disconnectFromHost();
}

void RelayWorker::accept(QTcpSocket *socket) {
    peers.insert(socket);
    connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
        peers.remove(socket);
        socket->deleteLater();
    });
    socket->setReadBufferSize(16384);
    QTimer::singleShot(10000, socket, [socket] {
        if (!socket->property("served").toBool())
            socket->abort();
    });
    auto read = [this, socket] {
        if (socket->property("served").toBool())
            return;
        const auto data = socket->peek(16384);
        const auto end = data.indexOf("\r\n\r\n");
        if (end < 0) {
            if (data.size() >= 16384)
                reject(socket, 431);
            return;
        }
        socket->setProperty("served", true);
        serve(socket, socket->read(end + 4));
    };
    connect(socket, &QTcpSocket::readyRead, socket, read);
    read();
}

void RelayWorker::serve(QTcpSocket *socket, const QByteArray &headers) {
    const auto lines = headers.split('\n');
    const auto first = lines.first().trimmed().split(' ');
    if (first.size() != 3 || (first[0] != "GET" && first[0] != "HEAD"))
        return reject(socket, 405);
    auto route = routes.constFind(first[1]);
    if (route == routes.cend()) return reject(socket, 404);
    QNetworkRequest req{route.value()};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    req.setRawHeader("Authorization", credential);
    req.setTransferTimeout(60000);
    req.setRawHeader("Accept-Encoding", "identity");
    for (const auto &line : lines) {
        if (line.toLower().startsWith("range:")) {
            const auto value = line.mid(6).trimmed();
            static const QRegularExpression single("^bytes=([0-9]+-[0-9]*|-[0-9]+)$");
            if (!single.match(QString::fromLatin1(value)).hasMatch())
                return reject(socket, 416);
            req.setRawHeader("Range", value);
        }
    }
    auto *reply = first[0] == "HEAD" ? network.head(req) : network.get(req);
    reply->setReadBufferSize(256 * 1024);
    connect(socket, &QTcpSocket::disconnected, reply, [reply] {
        if (!reply->isFinished())
            reply->abort();
    });
    connect(socket, &QObject::destroyed, reply, &QObject::deleteLater);
    auto pump = [this, socket, reply, head = first[0] == "HEAD"] {
        if (socket->state() != QAbstractSocket::ConnectedState)
            return;
        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!status && !reply->isFinished())
            return;
        if (status >= 300 && status < 400) {
            const auto location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            const auto next = location.isEmpty() ? QUrl{} : url(reply->url().resolved(location));
            if (next.isEmpty()) return reject(socket, 502);
            socket->write("HTTP/1.1 307 Temporary Redirect\r\nConnection: close\r\nCache-Control: no-store\r\n"
                          "Content-Length: 0\r\nLocation: " + next.toEncoded() + "\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        if (status != 200 && status != 206)
            return reject(socket, status >= 400 ? status : 502);
        const bool manifest = reply->url().path().endsWith(".m3u8", Qt::CaseInsensitive) ||
                              reply->rawHeader("Content-Type").toLower().contains("mpegurl");
        if (!head && manifest) {
            auto body = socket->property("manifest").toByteArray();
            body += reply->readAll();
            if (body.size() > 4 * 1024 * 1024) return reject(socket, 502);
            if (!reply->isFinished()) {
                socket->setProperty("manifest", body);
                return;
            }
            const auto local = playlist(body, reply->url());
            if (local.isEmpty()) return reject(socket, 502);
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store\r\n"
                          "Content-Type: application/vnd.apple.mpegurl\r\nContent-Length: " +
                          QByteArray::number(local.size()) + "\r\n\r\n" + local);
            socket->disconnectFromHost();
            return;
        }
        if (!socket->property("sent").toBool()) {
            QByteArray h = "HTTP/1.1 " + QByteArray::number(status) +
                           (status == 206 ? " Partial Content" : " OK") +
                           "\r\nConnection: close\r\nCache-Control: no-store\r\n";
            for (QByteArray name : {"Content-Type", "Content-Length", "Content-Range", "Accept-Ranges"})
                if (reply->hasRawHeader(name) && !(manifest && name == "Content-Length"))
                    h += name + ": " + reply->rawHeader(name) + "\r\n";
            socket->setProperty("sent", true);
            socket->write(h + "\r\n");
        }
        while (reply->bytesAvailable() > 0 && socket->bytesToWrite() < 256 * 1024)
            socket->write(reply->read(64 * 1024));
        if (reply->isFinished() && !reply->bytesAvailable())
            socket->disconnectFromHost();
    };
    connect(reply, &QNetworkReply::metaDataChanged, socket, pump);
    connect(reply, &QNetworkReply::readyRead, socket, pump);
    connect(reply, &QNetworkReply::finished, socket, pump);
    connect(socket, &QTcpSocket::bytesWritten, reply, pump);
}
