#include "client.h"
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUuid>
#include <qt6keychain/keychain.h>

namespace {
QString uid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString field(const QJsonObject &o, const char *key) { return o.value(key).toString(); }
QUrl join(QUrl base, QString path) {
    QString prefix = base.path();
    while (prefix.endsWith('/'))
        prefix.chop(1);
    base.setPath(prefix + "/" + path);
    return base;
}
bool validAddress(const QUrl &u) {
    if (!u.isValid() || u.host().isEmpty() || !u.userInfo().isEmpty() || u.hasQuery() || u.hasFragment())
        return false;
    if (u.scheme() == "https")
        return true;
    QHostAddress ip(u.host());
    return u.scheme() == "http" &&
           (ip.isLoopback() || ip.isPrivateUse() || ip.isLinkLocal() || u.host() == "localhost" ||
            u.host().endsWith(".local") || !u.host().contains('.'));
}
QUrlQuery params(std::initializer_list<std::pair<QString, QString>> values) {
    QUrlQuery q;
    for (const auto &[k, v] : values)
        if (!v.isEmpty())
            q.addQueryItem(k, v);
    return q;
}
QString clean(QString address) {
    address = address.trimmed();
    while (address.endsWith('/'))
        address.chop(1);
    return address;
}
} // namespace

Client::Client() {
    server = settings.value("server").toString();
    if (server.isEmpty()) {
        auto path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, "applications/Jellyfin.desktop");
        QFile launcher(path);
        if (!path.isEmpty() && launcher.open(QIODevice::ReadOnly)) {
            QRegularExpression pattern(R"rx(^Exec=[^\n]*?"(https?://[^"\s]+)")rx",
                                       QRegularExpression::MultilineOption);
            auto candidate = pattern.match(QString::fromUtf8(launcher.readAll())).captured(1);
            if (validAddress(QUrl(candidate)))
                server = clean(candidate);
        }
    }
    local = settings.value("local").toString();
    username = settings.value("username").toString();
    device = settings.value("device").toString();
    if (device.isEmpty()) {
        device = uid();
        settings.setValue("device", device);
    }
    qualityIndex = qBound(0, settings.value("quality", 0).toInt(), 3);
}
void Client::setQuality(int index) {
    qualityIndex = qBound(0, index, 3);
    settings.setValue("quality", qualityIndex);
    emit qualityChanged();
}
QByteArray Client::authorization(bool auth) const {
    QByteArray header = "MediaBrowser Client=\"HomeTheater\", Device=\"Linux Desktop\", DeviceId=\"" +
                        device.toUtf8() + "\", Version=\"" + QCoreApplication::applicationVersion().toUtf8() + "\"";
    if (auth && !token.isEmpty())
        header += ", Token=\"" + token.toUtf8() + "\"";
    return header;
}
void Client::request(QUrl host, QString path, QUrlQuery query, const QJsonObject *body, Done done, bool auth,
                     bool remove) {
    QUrl url = join(host, path);
    url.setQuery(query);
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    req.setTransferTimeout(path == "System/Info/Public" ? 3500 : 20000);
    req.setRawHeader("Authorization", authorization(auth));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    auto *reply = remove ? network.deleteResource(req)
                  : body ? network.post(req, QJsonDocument(*body).toJson(QJsonDocument::Compact))
                         : network.get(req);
    int epoch = generation;
    connect(reply, &QNetworkReply::finished, this, [this, reply, done, epoch] {
        reply->deleteLater();
        if (epoch != generation)
            return;
        int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString err;
        if (reply->error() != QNetworkReply::NoError) {
            if (status == 401 || status == 403)
                err = tr("Access denied. Check your sign-in or server permissions.");
            else if (status)
                err = tr("The server returned HTTP %1.").arg(status);
            else
                err = tr("Could not reach %1. Check the address, network, and TLS certificate.")
                          .arg(reply->url().host());
        }
        auto bytes = reply->readAll();
        QJsonParseError parse;
        auto doc = QJsonDocument::fromJson(bytes, &parse);
        if (err.isEmpty() && !bytes.trimmed().isEmpty() && parse.error != QJsonParseError::NoError)
            err = tr("The address did not return a Jellyfin response.");
        done(doc, err, status);
    });
}
void Client::fail(QString reason) {
    connecting = false;
    code.clear();
    message = reason;
    emit stateChanged();
}
void Client::cancel() {
    ++generation;
    if (!signedIn())
        token.clear();
    fail({});
}
void Client::probe(QStringList addresses, QString expected, std::function<void()> ready) {
    addresses.removeAll("");
    addresses.removeDuplicates();
    if (addresses.isEmpty()) {
        fail(tr("No configured address reached this Jellyfin server. Check your connection and server addresses."));
        return;
    }
    QUrl target(addresses.takeFirst());
    request(
        target, "System/Info/Public", {}, nullptr,
        [=, this](QJsonDocument doc, QString err, int) {
            auto o = doc.object();
            QString id = field(o, "Id");
            if (!err.isEmpty() || id.isEmpty() || (!expected.isEmpty() && id != expected)) {
                if (addresses.isEmpty() && !err.isEmpty())
                    fail(err);
                else if (addresses.isEmpty())
                    fail(tr("This address did not identify the expected Jellyfin server."));
                else
                    probe(addresses, expected, ready);
                return;
            }
            base = target;
            serverId = id;
            serverName = field(o, "ServerName");
            ready();
        },
        false);
}
void Client::login(QString address, QString lan, QString name, QString password, bool quick, bool remember) {
    if (connecting || signedIn())
        return;
    address = clean(address);
    lan = clean(lan);
    if (!validAddress(QUrl(address)) || (!lan.isEmpty() && !validAddress(QUrl(lan)))) {
        fail(tr("Enter an HTTPS server URL. HTTP is supported for local network addresses."));
        return;
    }
    if (!quick && (name.trimmed().isEmpty() || password.isEmpty())) {
        fail(tr("Enter your Jellyfin username and password."));
        return;
    }
    ++generation;
    connecting = true;
    code.clear();
    message.clear();
    emit stateChanged();
    const QString expected =
        (address == settings.value("server").toString()) ? settings.value("serverId").toString() : QString();
    server = address;
    local = lan;
    // On first pairing, establish the identity at the main address before trusting a fallback.
    QStringList routes{address};
    if (!expected.isEmpty())
        routes = {lan, address};
    probe(routes, expected, [=, this] {
        if (!quick) {
            authenticate({{"Username", name.trimmed()}, {"Pw", password}}, false, remember);
            return;
        }
        QJsonObject body;
        request(
            base, "QuickConnect/Initiate", {}, &body,
            [=, this](QJsonDocument d, QString err, int) {
                if (!err.isEmpty()) {
                    fail(tr("Quick Connect is unavailable. Sign in with your password."));
                    return;
                }
                auto o = d.object();
                code = field(o, "Code");
                auto secret = field(o, "Secret");
                if (code.isEmpty() || secret.isEmpty()) {
                    fail(tr("The server did not issue a pairing code."));
                    return;
                }
                emit stateChanged();
                pollQuick(secret, remember, 0);
            },
            false);
    });
}
void Client::pollQuick(QString secret, bool remember, int attempts) {
    if (attempts >= 100) {
        fail(tr("The code expired. Request a new code."));
        return;
    }
    int epoch = generation;
    QTimer::singleShot(2500, this, [=, this] {
        if (epoch != generation)
            return;
        request(
            base, "QuickConnect/Connect", params({{"secret", secret}}), nullptr,
            [=, this](QJsonDocument doc, QString err, int) {
                if (!err.isEmpty()) {
                    fail(err);
                    return;
                }
                if (doc.object().value("Authenticated").toBool())
                    authenticate({{"Secret", secret}}, true, remember);
                else
                    pollQuick(secret, remember, attempts + 1);
            },
            false);
    });
}
void Client::authenticate(QJsonObject body, bool quick, bool remember) {
    request(
        base, quick ? "Users/AuthenticateWithQuickConnect" : "Users/AuthenticateByName", {}, &body,
        [=, this](QJsonDocument doc, QString err, int) {
            if (!err.isEmpty())
                fail(err);
            else
                accept(doc.object(), remember);
        },
        false);
}
void Client::accept(QJsonObject data, bool remember) {
    auto user = data.value("User").toObject();
    auto id = field(data, "ServerId");
    if ((!id.isEmpty() && id != serverId) || field(data, "AccessToken").isEmpty() || field(user, "Id").isEmpty()) {
        fail(tr("The server returned an incomplete sign-in."));
        return;
    }
    token = field(data, "AccessToken");
    userId = field(user, "Id");
    username = field(user, "Name");
    settings.setValue("server", server);
    settings.setValue("local", local);
    settings.setValue("username", username);
    settings.setValue("serverId", serverId);
    settings.remove("credential");
    settings.remove("credentialService");
    fail({});
    emit sessionChanged();
    if (remember) {
        auto job = new QKeychain::WritePasswordJob("hometheater", this);
        QString key = uid();
        int epoch = generation;
        job->setKey(key);
        job->setInsecureFallback(false);
        job->setTextData(token);
        connect(job, &QKeychain::Job::finished, this, [=, this] {
            if (epoch != generation && !job->error()) {
                auto del = new QKeychain::DeletePasswordJob("hometheater", this);
                del->setKey(key);
                del->start();
                return;
            }
            if (job->error()) {
                if (epoch == generation)
                    fail(tr("Signed in for this session. The desktop keyring could not save your login."));
            } else
                settings.setValue("credential", key);
        });
        job->start();
    }
}
void Client::restore() {
    QString key = settings.value("credential").toString();
    if (key.isEmpty() || server.isEmpty() || signedIn() || connecting)
        return;
    connecting = true;
    emit stateChanged();
    int epoch = ++generation;
    auto job = new QKeychain::ReadPasswordJob(settings.value("credentialService", "hometheater").toString(), this);
    job->setKey(key);
    job->setInsecureFallback(false);
    connect(job, &QKeychain::Job::finished, this, [=, this] {
        if (epoch != generation)
            return;
        QString saved = job->textData();
        if (job->error() || saved.isEmpty()) {
            fail(tr("Unlock your keyring or sign in again."));
            return;
        }
        probe({local, server}, settings.value("serverId").toString(), [=, this] {
            token = saved;
            request(
                base, "Users/Me", {}, nullptr,
                [=, this](QJsonDocument doc, QString err, int) {
                    if (!err.isEmpty() || field(doc.object(), "Id").isEmpty()) {
                        token.clear();
                        fail(err.isEmpty() ? tr("Please sign in again.") : err);
                        return;
                    }
                    userId = field(doc.object(), "Id");
                    username = field(doc.object(), "Name");
                    fail({});
                    emit sessionChanged();
                },
                true);
        });
    });
    job->start();
}
void Client::logout() {
    relay.reset();
    finishReports();
    QJsonObject body;
    request(base, "Sessions/Logout", {}, &body, [](auto, auto, int) {}, true);
    auto key = settings.value("credential").toString();
    const auto service = settings.value("credentialService", "hometheater").toString();
    settings.remove("credential");
    settings.remove("credentialService");
    if (!key.isEmpty()) {
        auto j = new QKeychain::DeletePasswordJob(service, this);
        j->setKey(key);
        j->start();
    }
    ++generation;
    ++playRequest;
    reports.clear();
    token.clear();
    userId.clear();
    fail({});
    emit sessionChanged();
}
QString Client::dismissKey(const QString &group, const QString &id) const {
    return group + "/" + serverId + "/" + userId + "/" + id;
}
void Client::dismissResume(QVariantMap item) {
    auto id = item.value("Id").toString();
    if (!signedIn() || id.isEmpty())
        return;
    const auto position = item.value("UserData").toMap().value("PlaybackPositionTicks").toLongLong();
    settings.setValue(dismissKey("dismissedResume", id), position);
    emit progressSaved();
}
void Client::dismissNextUp(const QString &episodeId) {
    if (!signedIn() || episodeId.isEmpty())
        return;
    settings.setValue(dismissKey("dismissedNextUp", episodeId), true);
    emit nextUpDismissed(episodeId);
}
void Client::fetch(QString kind, QString parent, QString term, int requestId) {
    if (!signedIn())
        return;
    if (kind != "libraries")
        browseRequest = requestId;
    if (kind == "season") {
        seasonEpisodes(parent, [this, requestId, kind](QVariantList episodes, QString err) {
            emit page(requestId, kind, episodes, episodes.size(), err);
        });
        return;
    }
    if (kind == "tracks") {
        albumTracks(parent, [this, requestId, kind](QVariantList tracks, QString err) {
            emit page(requestId, kind, tracks, tracks.size(), err);
        });
        return;
    }
    QString path = "Items";
    auto q = params({{"userId", userId},
                     {"fields", "Overview,PrimaryImageAspectRatio,ParentId"},
                     {"enableUserData", "true"},
                     {"parentId", parent}});
    if (kind == "nextUp" || kind == "resume" || kind == "latest")
        q.addQueryItem("limit", "60");
    if (kind == "libraries") {
        path = "UserViews";
        q = params({{"userId", userId}});
    } else if (kind == "nextUp") {
        path = "Shows/NextUp";
        q.addQueryItem("enableResumable", "false");
        q.addQueryItem("enableRewatching", "false");
    } else if (kind == "resume") {
        path = "UserItems/Resume";
        q.addQueryItem("mediaTypes", "Video");
    } else if (kind == "latest") {
        path = "Items/Latest";
        q.addQueryItem("includeItemTypes", "Movie,Series,Episode,MusicAlbum");
    } else if (kind == "search") {
        q.addQueryItem("recursive", "true");
        q.addQueryItem("searchTerm", term);
        q.addQueryItem("includeItemTypes", "Movie,Series,Episode,MusicAlbum,Audio,MusicVideo");
        fetchSearch(q, requestId, {});
        return;
    } else if (kind == "artists") {
        path = "Artists";
        q.addQueryItem("sortBy", "SortName");
    } else if (kind == "songs" || kind == "artistSongs") {
        q.addQueryItem("recursive", "true");
        q.addQueryItem("includeItemTypes", "Audio");
        q.addQueryItem("sortBy", kind == "songs" ? "Name,AlbumArtist,Album" : "Album,ParentIndexNumber,IndexNumber,Name");
        if (kind == "artistSongs")
            q.addQueryItem("artistIds", term);
    } else if (kind == "albums" || kind == "movies" || kind == "series") {
        q.addQueryItem("recursive", "true");
        q.addQueryItem("includeItemTypes", kind == "albums" ? "MusicAlbum" : kind == "movies" ? "Movie" : "Series");
        q.addQueryItem("sortBy", "SortName");
    } else if (kind == "playlist") {
        path = "Playlists/" + parent + "/Items";
    } else
        q.addQueryItem("sortBy", "ParentIndexNumber,IndexNumber,SortName");
    request(
        base, path, q, nullptr,
        [=, this](QJsonDocument doc, QString err, int) {
            auto array = doc.isArray() ? doc.array() : doc.object().value("Items").toArray();
            if (kind == "resume" || kind == "nextUp") {
                const bool nextUp = kind == "nextUp";
                const QString group = nextUp ? "dismissedNextUp" : "dismissedResume";
                QJsonArray visible;
                for (auto entry : array) {
                    auto r = entry.toObject();
                    auto key = dismissKey(group, r.value("Id").toString());
                    if (settings.contains(key)) {
                        const auto position = r.value("UserData").toObject().value("PlaybackPositionTicks").toInteger();
                        if (nextUp || settings.value(key).toLongLong() == position)
                            continue;
                        settings.remove(key);
                    }
                    visible.append(entry);
                }
                array = visible;
            }
            emit page(requestId, kind, array.toVariantList(),
                      doc.object().value("TotalRecordCount").toInt(array.size()), err);
        },
        true);
}
void Client::fetchSearch(QUrlQuery query, int requestId, QVariantList results) {
    // The server can report a total equal to the search limit even when more matches exist.
    constexpr int batchSize = 100;
    auto pageQuery = query;
    pageQuery.addQueryItem("limit", QString::number(batchSize));
    pageQuery.addQueryItem("startIndex", QString::number(results.size()));
    request(base, "Items", pageQuery, nullptr,
            [this, query, requestId, results = std::move(results)](QJsonDocument doc, QString error, int) mutable {
                if (requestId != browseRequest)
                    return;
                const auto rows = doc.object().value("Items").toArray();
                if (error.isEmpty()) {
                    results.append(rows.toVariantList());
                    if (rows.size() == batchSize) {
                        fetchSearch(query, requestId, std::move(results));
                        return;
                    }
                }
                emit page(requestId, "search", results, results.size(), error);
            }, true);
}
void Client::seasonEpisodes(QString seasonId, ItemListResult done) {
    auto query = params({{"parentId", seasonId},
                         {"userId", userId},
                         {"includeItemTypes", "Episode"},
                         {"isMissing", "false"},
                         {"sortBy", "ParentIndexNumber,IndexNumber,SortName"},
                         {"fields", "Overview,ParentId"},
                         {"enableUserData", "true"}});
    request(
        base, "Items", query, nullptr,
        [done](QJsonDocument data, QString err, int) {
            done(data.object().value("Items").toArray().toVariantList(), err);
        },
        true);
}
void Client::albumTracks(QString albumId, ItemListResult done) {
    auto query = params({{"parentId", albumId},
                         {"userId", userId},
                         {"recursive", "true"},
                         {"includeItemTypes", "Audio"},
                         {"sortBy", "ParentIndexNumber,IndexNumber,SortName"},
                         {"enableUserData", "true"}});
    request(
        base, "Items", query, nullptr,
        [done](QJsonDocument doc, QString err, int) {
            done(doc.object().value("Items").toArray().toVariantList(), err);
        },
        true);
}
void Client::mediaSegments(QString itemId, ItemListResult done) {
    request(
        base, "MediaSegments/" + itemId, {}, nullptr,
        [done](QJsonDocument doc, QString err, int status) {
            done(doc.object().value("Items").toArray().toVariantList(), status == 404 ? QString() : err);
        },
        true);
}
void Client::writeWatched(QString id, bool watched, Done done) {
    QJsonObject body;
    request(base, "UserPlayedItems/" + id, params({{"userId", userId}}), &body, done, true, !watched);
}
void Client::setWatched(QString id, bool watched) {
    if (!signedIn() || id.isEmpty())
        return;
    writeWatched(id, watched, [this, id](QJsonDocument data, QString err, int) {
        emit watchedResult(id, data.object().toVariantMap(), err);
        if (err.isEmpty())
            emit progressSaved();
    });
}
QString Client::image(QVariantMap item, bool backdrop) const {
    QString id = item.value("Id").toString(), tag;
    if (backdrop) {
        auto tags = item.value("BackdropImageTags").toList();
        if (!tags.isEmpty())
            tag = tags.first().toString();
        else {
            tags = item.value("ParentBackdropImageTags").toList();
            if (tags.isEmpty())
                return {};
            tag = tags.first().toString();
            id = item.value("ParentBackdropItemId").toString();
        }
    } else {
        tag = item.value("ImageTags").toMap().value("Primary").toString();
        if (tag.isEmpty()) {
            id = item.value("AlbumId").toString();
            tag = item.value("AlbumPrimaryImageTag").toString();
        }
        if (tag.isEmpty()) {
            id = item.value("SeriesId").toString();
            tag = item.value("SeriesPrimaryImageTag").toString();
        }
    }
    if (id.isEmpty() || tag.isEmpty())
        return {};
    QUrl url = join(base, "Items/" + id + "/Images/" + (backdrop ? "Backdrop/0" : "Primary"));
    url.setQuery(params({{"tag", tag}, {"maxWidth", backdrop ? "1200" : "480"}, {"quality", "85"}}));
    return url.toString();
}
QUrl Client::mediaUrl(QString path, QUrlQuery query) {
    QUrl url = join(base, path);
    url.setQuery(query);
    return relay.url(url);
}
void Client::prepare(QVariantMap item) {
    int serial = ++playRequest;
    QString id = item.value("Id").toString();
    bool audio = item.value("MediaType").toString() == "Audio" || item.value("Type") == "Audio";
    const int bitrates[] = {160000000, 12000000, 6000000, 3000000};
    int rate = bitrates[qualityIndex];
    QJsonArray direct{QJsonObject{{"Type", "Video"}}, QJsonObject{{"Type", "Audio"}}};
    QJsonArray trans{QJsonObject{{"Type", "Video"},
                                 {"Context", "Streaming"},
                                 {"Container", "ts"},
                                 {"Protocol", "hls"},
                                 {"VideoCodec", "h264"},
                                 {"AudioCodec", "aac"},
                                 {"MaxAudioChannels", "2"}},
                     QJsonObject{{"Type", "Audio"},
                                 {"Context", "Streaming"},
                                 {"Container", "mp3"},
                                 {"Protocol", "http"},
                                 {"AudioCodec", "mp3"}}};
    QJsonObject profile{{"Name", "HomeTheater / mpv"},
                        {"MaxStreamingBitrate", rate},
                        {"MaxStaticBitrate", rate},
                        {"DirectPlayProfiles", direct},
                        {"TranscodingProfiles", trans}};
    QJsonArray subtitleProfiles;
    for (const QString &format :
         QStringList{"srt", "subrip", "ass", "ssa", "vtt", "webvtt", "pgssub", "dvdsub", "dvbsub", "mov_text"}) {
        subtitleProfiles.append(QJsonObject{{"Format", format}, {"Method", "Embed"}});
        if (QStringList{"srt", "subrip", "ass", "ssa", "vtt", "webvtt"}.contains(format))
            subtitleProfiles.append(QJsonObject{{"Format", format}, {"Method", "External"}});
    }
    profile["SubtitleProfiles"] = subtitleProfiles;
    QJsonObject body{{"UserId", userId},         {"DeviceProfile", profile},   {"MaxStreamingBitrate", rate},
                     {"EnableDirectPlay", true}, {"EnableDirectStream", true}, {"EnableTranscoding", true}};
    request(
        base, "Items/" + id + "/PlaybackInfo", {}, &body,
        [=, this](QJsonDocument doc, QString err, int) {
            if (serial != playRequest)
                return;
            auto result = doc.object();
            auto sources = result.value("MediaSources").toArray();
            if (!err.isEmpty() || sources.isEmpty()) {
                emit playbackError(err.isEmpty() ? tr("Jellyfin could not find a playable source.") : err);
                return;
            }
            auto s = sources.first().toObject();
            QString sid = field(s, "Id"), session = field(result, "PlaySessionId"), method = "DirectPlay";
            if (!relay.start(base, authorization(true))) {
                emit playbackError(tr("Could not start the local playback connection."));
                return;
            }
            QUrl url;
            if (!s.value("SupportsDirectPlay").toBool() && !field(s, "TranscodingUrl").isEmpty()) {
                auto supplied = QUrl(field(s, "TranscodingUrl"));
                // Jellyfin may include its server base path in the returned URL.
                if (!supplied.isRelative() || !supplied.authority().isEmpty()) {
                    emit playbackError(tr("Unexpected streaming address."));
                    return;
                }
                auto path = supplied.path();
                QString prefix = base.path();
                if (!prefix.isEmpty() && path.startsWith(prefix + "/"))
                    path.remove(0, prefix.size());
                while (path.startsWith('/'))
                    path.remove(0, 1);
                auto q = QUrlQuery(supplied);
                url = mediaUrl(path, q);
                method = "Transcode";
            } else
                url =
                    mediaUrl((audio ? "Audio/" : "Videos/") + id + "/stream", params({{"static", "true"},
                                                                                      {"mediaSourceId", sid},
                                                                                      {"deviceId", device},
                                                                                      {"playSessionId", session}}));
            QVariantList subs;
            if (method == "DirectPlay")
                for (auto v : s.value("MediaStreams").toArray()) {
                    auto st = v.toObject();
                    if (field(st, "Type") != "Subtitle" || !st.value("IsExternal").toBool() ||
                        !st.value("IsTextSubtitleStream").toBool())
                        continue;
                    QString format = field(st, "Codec") == "ass" ? "ass" : "srt";
                    auto path = "Videos/" + id + "/" + sid + "/Subtitles/" +
                                QString::number(st.value("Index").toInt()) + "/0/Stream." + format;
                    subs.append(QVariantMap{{"url", mediaUrl(path)},
                                            {"title", field(st, "DisplayTitle")},
                                            {"lang", field(st, "Language")}});
                }
            emit stream(item, url, session, sid, method, subs);
        },
        true);
}
void Client::report(QString path, QJsonObject body, bool completedVideo) {
    if (!signedIn())
        return;
    if (path.isEmpty())
        settings.remove(dismissKey("dismissedResume", body.value("ItemId").toString()));
    reports.enqueue({path, body, completedVideo});
    if (reports.size() == 1)
        sendReport();
}
void Client::sendReport() {
    const auto report = reports.head();
    request(
        base, "Sessions/Playing" + report.path, {}, &report.body,
        [this, report](auto, QString err, int) {
            if (!report.completedVideo || !err.isEmpty()) {
                finishReport(err);
                return;
            }
            // Jellyfin generally marks the item in the stop report. Only write if
            // it still reports unwatched, so one viewing counts as one play.
            const QString id = report.body.value("ItemId").toString();
            request(
                base, "UserItems/" + id + "/UserData", params({{"userId", userId}}), nullptr,
                [this, id](QJsonDocument doc, QString error, int) {
                    if (!error.isEmpty() || doc.object().value("Played").toBool()) {
                        finishReport(error);
                        return;
                    }
                    writeWatched(id, true, [this](auto, QString writeError, int) { finishReport(writeError); });
                },
                true);
        },
        true);
}
void Client::finishReport(QString err) {
    const bool stopped = reports.dequeue().path == "/Stopped";
    if (!reports.isEmpty())
        sendReport();
    if (!err.isEmpty())
        fail(tr("Playback progress could not be synced to Jellyfin."));
    else if (stopped)
        emit progressSaved();
}
void Client::finishReports() {
    QDeadlineTimer deadline(1200);
    while (!reports.isEmpty() && !deadline.hasExpired())
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 20);
}
