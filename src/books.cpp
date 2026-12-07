#include "books.h"
#include "accountsettings.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

Books::Books(Player *p) : player(p) {
    root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/audiobooks";
    library = savedAccountSettings(root + "/books.sqlite");
    connect(&process, &QProcess::readyReadStandardOutput, this, &Books::received);
    connect(&process, &QProcess::errorOccurred, this, [this](auto) {
        pending.clear();
        localPending = false;
        status = tr("Audiobook service unavailable.");
        emit changed();
    });
    connect(
        p, &Player::bookProgress, this,
        [this](QString scope, QString id, double pos, double duration, bool finished, bool stopped) {
            write(
                "progress",
                {{"scope", scope}, {"id", id}, {"position", pos}, {"duration", duration}, {"finished", finished}});
            auto rows = library.value("rows").toList();
            for (auto &v : rows) {
                auto row = v.toMap();
                if (row["id"] != id || library["scope"] != scope)
                    continue;
                row["position"] = pos;
                row["finished"] = finished;
                row["dirty"] = true;
                v = row;
                break;
            }
            library["rows"] = rows;
            emit changed();
            if (stopped) {
                if (busy())
                    syncPending = true;
                else
                    run("sync");
            }
        });
    timer.setInterval(60000);
    connect(&timer, &QTimer::timeout, this, [this] {
        if (!busy() && !library.value("scope").toString().isEmpty())
            run("sync");
    });
}
Books::~Books() {
    timer.stop();
    if (process.state() != QProcess::NotRunning) {
        disconnect(&process, nullptr, this, nullptr);
        process.closeWriteChannel();
        // Let the worker consume final playback checkpoints even during an offline shutdown.
        if (!process.waitForFinished(1800)) {
            process.kill();
            process.waitForFinished();
        }
    }
}
void Books::openPage(bool refresh) {
    if (process.state() == QProcess::NotRunning) {
        QFile script(":/audiobooks.py");
        if (!script.open(QIODevice::ReadOnly))
            return;
        process.start("/usr/bin/python",
                      {"-I", "-u", "-c", QString::fromUtf8(script.readAll()), root});
        timer.start();
        refreshAfterList = refresh;
        run("list");
    } else if (pending == "list") {
        refreshAfterList |= refresh;
    } else if (refresh && !busy() && !library.value("scope").toString().isEmpty())
        run("refresh");
}
void Books::write(const QString &cmd, const QVariantMap &args) {
    QJsonObject obj{{"cmd", cmd}, {"args", QJsonObject::fromVariantMap(args)}};
    process.write(QJsonDocument(obj).toJson(QJsonDocument::Compact) + "\n");
}
void Books::run(QString cmd, QVariantMap args) {
    if (process.state() == QProcess::NotRunning)
        return;
    if (cmd == "localPlay") {
        if (!canPlayLocal())
            return;
        args["scope"] = library.value("scope");
        localPending = true;
        localPriorTrack = player->trackSerial();
        write(cmd, args);
        emit changed();
        return;
    }
    if (busy())
        return;
    pending = cmd;
    if ((cmd == "disconnect" || cmd == "login") && player->book())
        player->stop();
    if (cmd == "disconnect" || cmd == "login")
        syncPending = false;
    status.clear();
    priorTrack = player->trackSerial();
    write(cmd, args);
    emit changed();
}
void Books::received() {
    while (process.canReadLine()) {
        auto r = QJsonDocument::fromJson(process.readLine()).object().toVariantMap();
        if (r.contains("notice")) {
            status = r["notice"].toString();
            emit changed();
            continue;
        }
        if (r.contains("localPlay")) {
            auto book = r["localPlay"].toMap();
            localPending = false;
            if (r.contains("error"))
                status = r["error"].toString();
            else if (localPriorTrack == player->trackSerial() && book.value("scope") == library.value("scope"))
                player->playBook(book);
            emit changed();
            if (syncPending && !busy()) {
                syncPending = false;
                run("sync");
            }
            continue;
        }
        if (!r.contains("done"))
            continue;
        const auto cmd = r["done"].toString();
        library = r["library"].toMap();
        status = r["error"].toString();
        if (cmd == pending)
            pending.clear();
        if (r.contains("play") && priorTrack == player->trackSerial())
            player->playBook(r["play"].toMap());
        emit changed();
        if (cmd == "list" && refreshAfterList && !library["scope"].toString().isEmpty())
            run("refresh");
        else if (syncPending && !busy() && !library["scope"].toString().isEmpty()) {
            syncPending = false;
            run("sync");
        }
    }
}
