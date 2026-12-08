#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "mediarelay.h"
#include <QNetworkAccessManager>
#include <QObject>
#include <QQueue>
#include <QSettings>
#include <QTimer>
#include <QUrlQuery>
#include <functional>

class Client : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString endpointName READ endpoint NOTIFY sessionChanged)
    Q_PROPERTY(QStringList qualities READ qualities CONSTANT)
    Q_PROPERTY(int quality READ quality WRITE setQuality NOTIFY qualityChanged)
    Q_PROPERTY(QString serverAddress MEMBER server NOTIFY sessionChanged)
    Q_PROPERTY(QString lanAddress MEMBER local NOTIFY sessionChanged)
    Q_PROPERTY(QString savedUsername MEMBER username NOTIFY sessionChanged)
    Q_PROPERTY(QString name MEMBER serverName NOTIFY sessionChanged)
    Q_PROPERTY(QString notice MEMBER message NOTIFY stateChanged)
    Q_PROPERTY(QString quickCode MEMBER code NOTIFY stateChanged)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY sessionChanged)
    Q_PROPERTY(bool connecting MEMBER connecting NOTIFY stateChanged)
public:
    Client();
    QString endpoint() const { return base.toString(); }
    QStringList qualities() const { return {tr("Original quality"), tr("12 Mbps"), tr("6 Mbps"), tr("3 Mbps")}; }
    int quality() const { return qualityIndex; }
    Q_INVOKABLE void setQuality(int index);
    bool signedIn() const { return !token.isEmpty() && !userId.isEmpty(); }
    Q_INVOKABLE void restore();
    Q_INVOKABLE void login(QString address, QString lan, QString name, QString password, bool quick, bool remember);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void logout();
    Q_INVOKABLE void fetch(QString kind, QString parent, QString term, int requestId);
    Q_INVOKABLE QString image(QVariantMap item, bool backdrop = false) const;
    Q_INVOKABLE void prepare(QVariantMap item);
    void cancelPrepare() { ++playRequest; }
    using ItemListResult = std::function<void(QVariantList, QString)>;
    void seasonEpisodes(QString seasonId, ItemListResult done);
    void albumTracks(QString albumId, ItemListResult done);
    void mediaSegments(QString itemId, ItemListResult done);
    Q_INVOKABLE void dismissResume(QVariantMap item);
    Q_INVOKABLE void dismissNextUp(const QString &episodeId);
    Q_INVOKABLE void setWatched(QString itemId, bool watched);
    void report(QString path, QJsonObject data, bool completedVideo = false);
    void finishReports();
signals:
    void stateChanged();
    void sessionChanged();
    void qualityChanged();
    void page(int requestId, QString kind, QVariantList items, int total, QString error);
    void stream(QVariantMap item, QUrl url, QString sessionId, QString sourceId, QString method,
                QVariantList subtitles);
    void progressSaved();
    void nextUpDismissed(const QString &episodeId);
    void watchedResult(QString itemId, QVariantMap userData, QString error);
    void playbackError(QString reason);

private:
    using Done = std::function<void(QJsonDocument, QString, int)>;
    QByteArray authorization(bool auth) const;
    void request(QUrl host, QString path, QUrlQuery query, const QJsonObject *body, Done done, bool auth,
                 bool remove = false);
    QString dismissKey(const QString &group, const QString &itemId) const;
    int browseRequest = -1;
    void fetchSearch(QUrlQuery query, int requestId, QVariantList results);
    void probe(QStringList addresses, QString expected, std::function<void()> ready);
    void authenticate(QJsonObject body, bool quick, bool remember);
    void accept(QJsonObject data, bool remember);
    void pollQuick(QString secret, bool remember, int attempts);
    void fail(QString reason);
    void sendReport();
    void finishReport(QString error);
    void writeWatched(QString itemId, bool watched, Done done);
    QUrl mediaUrl(QString path, QUrlQuery query = {});
    MediaRelay relay;
    QNetworkAccessManager network;
    QSettings settings;
    QUrl base;
    QString server, local, username, serverName, serverId, device, token, userId, message, code;
    struct Report {
        QString path;
        QJsonObject body;
        bool completedVideo;
    };
    QQueue<Report> reports;
    bool connecting = false;
    int generation = 0, playRequest = 0, qualityIndex = 0;
};
