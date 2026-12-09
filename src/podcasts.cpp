#include "podcasts.h"
#include "accountsettings.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInformation>
#include <QStandardPaths>
#include <utility>

Podcasts::Podcasts(Player *p) : player(p) {
    root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/podcasts";
    library = savedAccountSettings(root + "/library.sqlite");
    QFile script(":/podcasts.py");
    if (script.open(QIODevice::ReadOnly))
        source = QString::fromUtf8(script.readAll());
    connect(&job, &QProcess::finished, this, [this](int code, auto) { finished(code); });
    connect(&writer, &QProcess::finished, this, [this](int code, auto) {
        auto result = QJsonDocument::fromJson(writer.readAllStandardOutput()).object();
        if (code || result.contains("error")) {
            status = tr("Could not save podcast progress.");
            emit changed();
        } else if (writingCompletion) {
            syncPending = true;
        }
        flush();
        syncWhenIdle();
    });
    connect(&notesReader, &QProcess::finished, this, [this](int, auto) {
        auto obj = QJsonDocument::fromJson(notesReader.readAllStandardOutput()).object();
        emit notesReady(obj.value("id").toString(), obj.value("notes").toString());
    });
    connect(p, &Player::podcastProgress, this, &Podcasts::checkpoint);
    connect(&timer, &QTimer::timeout, this, &Podcasts::scheduled);
    timer.start(60000);
    QTimer::singleShot(0, this, [this] { run("list"); });
}

Podcasts::~Podcasts() {
    timer.stop();
    if (job.state() != QProcess::NotRunning) {
        disconnect(&job, nullptr, this, nullptr);
        job.kill();
        job.waitForFinished();
    }
    while (writer.state() != QProcess::NotRunning && writer.waitForFinished(5000)) {
    }
}

void Podcasts::invoke(QProcess &process, QString command, QVariantMap args) {
    QJsonObject request{{"cmd", command}, {"root", root}, {"args", QJsonObject::fromVariantMap(args)}};
    process.start("/usr/bin/python", {"-I", "-c", source});
    process.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    process.closeWriteChannel();
}

void Podcasts::readNotes(QString id) {
    if (notesReader.state() != QProcess::NotRunning) {
        notesReader.kill();
        notesReader.waitForFinished();
    }
    invoke(notesReader, "notes", {{"id", id}});
}

void Podcasts::run(QString command, QVariantMap args) {
    if (busy())
        return;
    if (command == "refresh") {
        QNetworkInformation::loadDefaultBackend();
        auto net = QNetworkInformation::instance();
        args["unmetered"] = net && net->supports(QNetworkInformation::Feature::Metered) && !net->isMetered();
    }
    args["active"] = player->currentItem().value("Id");
    pending = command;
    status.clear();
    invoke(job, command, args);
    emit changed();
}

void Podcasts::finished(int code) {
    auto doc = QJsonDocument::fromJson(job.readAllStandardOutput());
    auto data = doc.object().toVariantMap();
    status = data.take("error").toString();
    if (code || !doc.isObject())
        status = tr("Podcast service unavailable. Check the Python dependencies.");
    if (data.contains("episodes"))
        library = data;
    if (status.isEmpty() && (pending == "sync" || pending == "account"))
        status = tr("Synced with Nextcloud.");
    if (status.isEmpty() && pending == "refresh")
        status = library.value("base").toString().isEmpty() ? tr("Feeds refreshed.")
                                                            : tr("Feeds and listening history refreshed.");
    if (pending == "offline" && library["offline"].toBool() && player->podcast() &&
        !QFileInfo::exists(player->currentItem().value("PodcastFile").toString()))
        player->stop();
    if ((pending == "offline" || pending == "delete" || pending == "queue" || pending == "move" ||
         pending == "unqueue" || pending == "download") &&
        player->podcast())
        player->updatePodcastQueue(following(player->currentItem().value("Id").toString()));
    auto open = std::exchange(playAfterDownload, {});
    if (pending == "mark" && status.isEmpty())
        syncPending = true;
    emit changed();
    if (!open.isEmpty() && status.isEmpty())
        play(open);
    syncWhenIdle();
    if (pending == "list")
        scheduled();
}

void Podcasts::syncWhenIdle() {
    if (!syncPending || !timer.isActive() || busy() || writer.state() != QProcess::NotRunning || !updates.isEmpty())
        return;
    syncPending = false;
    if (!library.value("base").toString().isEmpty() && !library.value("offline").toBool())
        run("sync");
}

void Podcasts::scheduled() {
    if (busy() || library.isEmpty() || library["offline"].toBool())
        return;
    static qint64 refreshAttempt = 0, syncAttempt = 0;
    auto now = QDateTime::currentSecsSinceEpoch();
    bool stale = false;
    for (const auto &show : library["shows"].toList()) {
        const auto s = show.toMap();
        if (s["state"] == "active" && now - s["checked"].toLongLong() >= 4 * 3600)
            stale = true;
    }
    bool refresh = stale && now - refreshAttempt >= 4 * 3600;
    if (refresh) {
        refreshAttempt = syncAttempt = now;
        run("refresh");
    } else if (!library["base"].toString().isEmpty() && now - qMax(syncAttempt, library["last"].toLongLong()) >= 3600) {
        syncAttempt = now;
        run("sync");
    }
}

QVariantMap Podcasts::record(const QVariantMap &r) const {
    auto id = r["id"].toString();
    auto path = root + "/" +
                QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex()) +
                ".audio";
    return {{"Type", "Podcast"},
            {"MediaType", "Audio"},
            {"Id", id},
            {"Name", r["title"]},
            {"Artists", QStringList{r["show"].toString()}},
            {"PodcastUrl", r["url"]},
            {"PodcastFile", path},
            {"NeedsDownload", library["offline"].toBool() || !r["username"].toString().isEmpty()},
            {"UserData", QVariantMap{{"PlaybackPositionTicks", r["pos"].toLongLong() * 10000000}}},
            {"RunTimeTicks", r["total"].toLongLong() * 10000000}};
}

QVariantList Podcasts::following(const QString &id) const {
    QMap<int, QVariantMap> ordered;
    QVariantList remaining;
    for (const auto &row : library["episodes"].toList()) {
        auto r = row.toMap();
        if ((downloadsOnly || library["offline"].toBool()) && !r["downloaded"].toBool())
            continue;
        if (downloadsOnly && r["rank"].isNull())
            remaining.append(record(r));
        else if (!r["rank"].isNull())
            ordered.insert(r["rank"].toInt(), record(r));
    }
    QVariantList result;
    for (auto it = ordered.constEnd(); it != ordered.constBegin();)
        remaining.prepend((--it).value());
    for (const auto &v : remaining) {
        const auto r = v.toMap();
        if (r["Id"] == id)
            result.clear();
        else
            result.append(r);
    }
    return result;
}

void Podcasts::play(QString id, bool downloadedList) {
    for (const auto &v : library["episodes"].toList()) {
        auto row = v.toMap();
        if (row["id"] != id)
            continue;
        if (library["offline"].toBool() && !row["downloaded"].toBool()) {
            status = tr("Download this episode before listening offline.");
            emit changed();
            return;
        }
        auto item = record(row);
        if (item["NeedsDownload"].toBool() && !QFileInfo::exists(item["PodcastFile"].toString())) {
            if (!busy()) {
                playAfterDownload = id;
                run("download", {{"id", id}});
            }
            return;
        }
        if (player->music() && !player->podcast() && !player->book()) {
            auto current = player->currentItem();
            current["UserData"] = QVariantMap{{"PlaybackPositionTicks", qRound64(player->seconds() * 1e7)}};
            music = player->upcoming();
            music.prepend(current);
        }
        downloadsOnly = downloadedList;
        player->play(item, following(id));
        emit changed();
        return;
    }
}

void Podcasts::restoreMusic() {
    if (music.isEmpty())
        return;
    auto first = music.takeFirst().toMap();
    player->play(first, std::exchange(music, {}));
    emit changed();
}

void Podcasts::checkpoint(QString id, int pos, int duration, bool played) {
    QVariantMap event{{"id", id}, {"pos", pos}, {"total", duration}, {"played", played}};
    updates.enqueue(event);
    auto rows = library["episodes"].toList();
    for (auto &v : rows) {
        auto r = v.toMap();
        if (r["id"] != id)
            continue;
        r["pos"] = played ? 0 : pos;
        r["played"] = played;
        if (duration > 0)
            r["total"] = duration;
        if (played) {
            r["inbox"] = 0;
            r["downloaded"] = false;
            r["rank"] = QVariant();
        }
        v = r;
        break;
    }
    library["episodes"] = rows;
    emit changed();
    flush();
}

void Podcasts::flush() {
    if (!updates.isEmpty() && writer.state() == QProcess::NotRunning) {
        auto event = updates.dequeue();
        writingCompletion = event.value("played").toBool();
        invoke(writer, "progress", event);
    }
}
