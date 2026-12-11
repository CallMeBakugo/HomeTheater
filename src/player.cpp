#include "player.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFileInfo>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QPointer>
#include <QQuickOpenGLUtils>
#include <QStandardPaths>
#include <mpv/render_gl.h>
#include <vector>

Player *Surface::player = nullptr;
namespace {
QString prop(mpv_handle *p, const QString &name) {
    char *v = mpv_get_property_string(p, name.toUtf8());
    QString result = QString::fromUtf8(v);
    mpv_free(v);
    return result;
}
double number(mpv_handle *p, const char *name, double fallback = 0) {
    double n = 0;
    return mpv_get_property(p, name, MPV_FORMAT_DOUBLE, &n) >= 0 ? n : fallback;
}
class VideoRenderer : public QQuickFramebufferObject::Renderer {
public:
    ~VideoRenderer() override {
        if (context) {
            mpv_render_context_set_update_callback(context, nullptr, nullptr);
            mpv_render_context_free(context);
        }
    }
    void synchronize(QQuickFramebufferObject *surface) override {
        if (attempted || !Surface::player || !Surface::player->handle())
            return;
        attempted = true;
        target = surface;
        mpv_opengl_init_params gl{[](void *, const char *name) -> void * {
                                      return reinterpret_cast<void *>(
                                          QOpenGLContext::currentContext()->getProcAddress(name));
                                  },
                                  nullptr};
        mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
                                     {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
                                     {MPV_RENDER_PARAM_INVALID, nullptr}};
        if (mpv_render_context_create(&context, Surface::player->handle(), params) < 0) {
            QMetaObject::invokeMethod(Surface::player, &Player::renderError, Qt::QueuedConnection);
            return;
        }
        mpv_render_context_set_update_callback(
            context,
            [](void *opaque) {
                auto self = static_cast<VideoRenderer *>(opaque);
                QMetaObject::invokeMethod(self->target, "update", Qt::QueuedConnection);
            },
            this);
    }
    void render() override {
        if (!context)
            return;
        auto fbo = framebufferObject();
        mpv_opengl_fbo out{int(fbo->handle()), fbo->width(), fbo->height(), 0};
        int flip = 1, block = 0;
        mpv_render_param params[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &out},
                                     {MPV_RENDER_PARAM_FLIP_Y, &flip},
                                     {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block},
                                     {MPV_RENDER_PARAM_INVALID, nullptr}};
        QQuickOpenGLUtils::resetOpenGLState();
        mpv_render_context_update(context);
        mpv_render_context_render(context, params);
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    mpv_render_context *context = nullptr;
    QQuickFramebufferObject *target = nullptr;
    bool attempted = false;
};
} // namespace
QQuickFramebufferObject::Renderer *Surface::createRenderer() const { return new VideoRenderer; }

Player::Player(Client *client) : api(client) {
    mpv = mpv_create();
    if (mpv) {
        for (auto kv : std::initializer_list<std::pair<const char *, const char *>>{
                 {"vo", "libmpv"},
                 {"hwdec", "auto-safe"},
                 {"terminal", "no"},
                 {"config", "no"},
                 {"tls-verify", "yes"},
                 {"tls-ca-file", "/etc/ssl/certs/ca-certificates.crt"},
                 {"audio-display", "no"},
                 {"ytdl", "no"},
                 {"load-scripts", "no"},
                 {"sub-auto", "no"},
                 {"network-timeout", "18"},
                 {"keep-open", "no"}})
            mpv_set_option_string(mpv, kv.first, kv.second);
        if (mpv_initialize(mpv) < 0) {
            mpv_terminate_destroy(mpv);
            mpv = nullptr;
        }
    }
    if (!mpv)
        renderError();
    setVolume(QSettings().value("volume", 85).toDouble());
    connect(api, &Client::stream, this, &Player::open);
    connect(api, &Client::playbackError, this, [this](QString why) {
        end();
        error = why;
        emit changed();
    });
    timer.setInterval(150);
    connect(&timer, &QTimer::timeout, this, &Player::poll);
    timer.start();
}
Player::~Player() {
    timer.stop();
    if (mpv)
        mpv_terminate_destroy(mpv);
}
void Player::renderError() {
    error = tr("Could not initialize the video renderer. Check your OpenGL driver.");
    emit changed();
}
int Player::command(QStringList words) {
    if (!mpv)
        return -1;
    QList<QByteArray> bytes;
    std::vector<const char *> args;
    for (auto &w : words)
        bytes.append(w.toUtf8());
    for (const auto &a : bytes)
        args.push_back(a.constData());
    args.push_back(nullptr);
    return mpv_command(mpv, args.data());
}
void Player::setVolume(double v) {
    level = qBound(0., v, 100.);
    if (mpv)
        mpv_set_property(mpv, "volume", MPV_FORMAT_DOUBLE, &level);
    QSettings().setValue("volume", level);
    emit changed();
}
void Player::play(QVariantMap record, QVariantList following) {
    stop();
    if (!mpv) {
        renderError();
        return;
    }
    queue = following;
    start(record);
    const auto seasonId = record.value("SeasonId", record.value("ParentId")).toString();
    if (record.value("Type") != "Episode" || seasonId.isEmpty() || !following.isEmpty()) {
        prepare(record);
        return;
    }
    const int request = ++seasonRequest;
    api->seasonEpisodes(seasonId, [this, record, request](QVariantList episodes, QString err) {
        if (request != seasonRequest)
            return;
        if (!err.isEmpty()) {
            end();
            error = err;
            emit changed();
            return;
        }
        for (qsizetype i = 0; i < episodes.size(); ++i) {
            if (episodes[i].toMap().value("Id") == record.value("Id")) {
                queue = episodes.mid(i + 1);
                break;
            }
        }
        emit changed();
        prepare(record);
    });
}
void Player::start(QVariantMap record) {
    item = record;
    const auto serial = ++trackInstance;
    markers.clear();
    stopAtEnd = false;
    seekPending = false;
    if (!music()) {
        api->mediaSegments(item.value("Id").toString(), [this, serial](QVariantList list, QString) {
            if (serial != trackInstance || !active())
                return;
            markers = list;
            emit timeChanged();
        });
    }
    tracks.clear();
    subtitles.clear();
    paused = false;
    entry = -1;
    emit tracksChanged();
    loading = true;
    error.clear();
    position = record.value("UserData").toMap().value("PlaybackPositionTicks").toDouble() / 1e7;
    duration = record.value("RunTimeTicks").toDouble() / 1e7;
    emit changed();
    emit timeChanged();
}
void Player::playBook(const QVariantMap &record) {
    QStringList segments;
    double seconds = 0;
    for (const auto &v : record.value("parts").toList()) {
        const auto part = v.toMap();
        const auto path = part.value("path").toString();
        const double length = part.value("duration").toDouble();
        if (path.isEmpty() || length <= 0)
            return;
        segments.append("%" + QString::number(path.toUtf8().size()) + "%" + path +
                        ",length=" + QString::number(length, 'f', 6));
        seconds += length;
    }
    if (segments.isEmpty())
        return;
    stop();
    if (!mpv) {
        renderError();
        return;
    }
    start({{"Type", "Audiobook"},
           {"MediaType", "Audio"},
           {"Name", record["title"]},
           {"Id", record["id"]},
           {"BookScope", record["scope"]},
           {"Artists", QStringList{record["author"].toString()}},
           {"RunTimeTicks", qRound64(seconds * 1e7)},
           {"UserData", QVariantMap{{"PlaybackPositionTicks",
                                     qRound64(qBound(0., record["pos"].toDouble(), seconds) * 1e7)}}}});
    loadSource("edl://" + segments.join(';'));
}
void Player::prepare(QVariantMap record) {
    if (!podcast()) {
        api->prepare(record);
        return;
    }
    QUrl url(record.value("PodcastUrl").toString());
    const QString file =
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/podcasts/" +
        QString::fromLatin1(
            QCryptographicHash::hash(record.value("Id").toString().toUtf8(), QCryptographicHash::Sha256).toHex()) +
        ".audio";
    if (QFileInfo(file).isFile())
        url = QUrl::fromLocalFile(file);
    else if (url.scheme() != "https" || record.value("NeedsDownload").toBool()) {
        end();
        error = tr("Download this episode before playing it.");
        emit changed();
        return;
    }
    open(record, url, {}, {}, {}, {});
}
void Player::open(QVariantMap record, QUrl url, QString session, QString source, QString method,
                  QVariantList subs) {
    if (record.value("Id") != item.value("Id"))
        return;
    sessionId = session;
    sourceId = source;
    playMethod = method;
    subtitles = subs;
    loadSource(url.toString(QUrl::FullyEncoded));
}
void Player::loadSource(const QString &source) {
    int off = 0;
    mpv_set_property(mpv, "pause", MPV_FORMAT_FLAG, &off);
    if (command({"loadfile", source, "replace", "-1", "start=" + QString::number(position, 'f', 3)}) < 0) {
        end();
        error = tr("The player could not open this stream.");
        emit changed();
        return;
    }
    entry = prop(mpv, "playlist/0/id").toLongLong();
}
void Player::send(QString path, bool completedVideo) {
    if (book()) {
        if (!path.isEmpty())
            emit bookProgress(item.value("BookScope").toString(), item.value("Id").toString(), position, duration,
                              completedVideo, path == "/Stopped");
        return;
    }
    if (podcast()) {
        if (!path.isEmpty())
            emit podcastProgress(item.value("Id").toString(), int(position), int(duration), completedVideo);
        return;
    }
    api->report(path,
                {{"ItemId", item.value("Id").toString()},
                 {"MediaSourceId", sourceId},
                 {"PlaySessionId", sessionId},
                 {"PositionTicks", qRound64(position * 1e7)},
                 {"IsPaused", paused},
                 {"CanSeek", true},
                 {"PlayMethod", playMethod},
                 {"VolumeLevel", qRound(level)}},
                completedVideo);
}
void Player::reportStop(bool completed) {
    if (!reporting)
        return;
    if (completed && duration > 0)
        position = duration;
    else
        position = number(mpv, "time-pos", position);
    const QString type = item.value("Type").toString();
    send("/Stopped", completed && (type == "Movie" || type == "Episode" || podcast() || book()));
    reporting = false;
}
void Player::end() {
    reportStop(false);
    queue.clear();
    markers.clear();
    history.clear();
    stopAtEnd = false;
    seekPending = false;
    loading = false;
    paused = false;
    item.clear();
    tracks.clear();
    subtitles.clear();
    entry = -1;
    position = 0;
    duration = 0;
    emit changed();
    emit tracksChanged();
    emit timeChanged();
}
void Player::stop() {
    ++editGeneration;
    additions.clear();
    ++seasonRequest;
    api->cancelPrepare();
    if (active()) {
        end();
        command({"stop"});
    }
    queue.clear();
    error.clear();
    emit changed();
}
void Player::next() {
    if (hasNext())
        advance(false);
}
void Player::advance(bool completed) {
    reportStop(completed);
    if (!hasNext() || (completed && stopAtEnd)) {
        end();
        return;
    }
    api->cancelPrepare();
    command({"stop"});
    history.append(item);
    auto record = queue.takeFirst().toMap();
    start(record);
    prepare(record);
}
void Player::previous() {
    if (history.isEmpty())
        return;
    reportStop(false);
    api->cancelPrepare();
    command({"stop"});
    queue.prepend(item);
    auto prior = history.takeLast().toMap();
    start(prior);
    prepare(prior);
}
void Player::enqueue(QVariantMap record, bool front) {
    if (book() || podcast() || (active() && !music()) || record.value("Id").toString().isEmpty())
        return;
    if (record.value("Type") != "MusicAlbum" && record.value("Type") != "Audio" &&
        record.value("MediaType") != "Audio")
        return;
    additions.enqueue({record, front});
    if (additions.size() == 1)
        processAdditions();
}
void Player::processAdditions() {
    // Resolve albums in click order, even if their HTTP replies would arrive out of order.
    while (!additions.isEmpty()) {
        const auto addition = additions.head();
        if (addition.record.value("Type") == "MusicAlbum") {
            const int session = editGeneration;
            api->albumTracks(addition.record.value("Id").toString(), [this, session, addition](QVariantList tracks,
                                                                                               QString err) {
                if (session != editGeneration)
                    return;
                additions.dequeue();
                if (!err.isEmpty() || tracks.isEmpty())
                    emit queueError(err.isEmpty() ? tr("This album has no playable tracks.") : err);
                else
                    addTracks(tracks, addition.front);
                processAdditions();
            });
            return;
        }
        additions.dequeue();
        addTracks({addition.record}, addition.front);
    }
}
void Player::addTracks(QVariantList tracks, bool front) {
    if (!mpv) {
        renderError();
        return;
    }
    if (!active()) {
        auto first = tracks.takeFirst().toMap();
        queue = tracks;
        start(first);
        prepare(first);
        return;
    }
    if (front)
        queue = tracks + queue;
    else
        queue.append(tracks);
    emit changed();
}
void Player::moveQueued(int from, int to) {
    if (!music() || from < 0 || to < 0 || from >= queue.size() || to >= queue.size() || from == to)
        return;
    queue.move(from, to);
    emit changed();
}
void Player::removeQueued(int index) {
    if (!music() || index < 0 || index >= queue.size())
        return;
    queue.removeAt(index);
    emit changed();
}
QVariantMap Player::currentSegment() const {
    if (!reporting)
        return {};
    for (const auto &v : markers) {
        const auto m = v.toMap();
        const auto type = m.value("Type").toString();
        const double start = m.value("StartTicks").toDouble() / 1e7, end = m.value("EndTicks").toDouble() / 1e7;
        if ((type == "Intro" || type == "Outro") && start >= 0 && position >= start && position < end)
            return m;
    }
    return {};
}
void Player::skipSegment() {
    auto m = currentSegment();
    if (m.isEmpty())
        return;
    seek(m.value("EndTicks").toDouble() / 1e7);
}
void Player::playAfterCredits() {
    if (!hasNext() || currentSegment().value("Type") != "Outro")
        return;
    stopAtEnd = false;
    advance(true);
}
void Player::setStopAfter(bool stop) {
    if (!active() || stopAtEnd == stop)
        return;
    stopAtEnd = stop;
    emit changed();
}
void Player::setPaused(bool value) {
    if (!ready())
        return;
    int flag = value;
    mpv_set_property(mpv, "pause", MPV_FORMAT_FLAG, &flag);
}
void Player::toggle() {
    if (!mpv || !reporting)
        return;
    command({"cycle", "pause"});
}
void Player::seek(double sec) {
    if (reporting)
        seekPending = command({"seek", QString::number(qBound(0., sec, duration)), "absolute+exact"}) >= 0;
}
void Player::seekBy(double seconds) {
    if (reporting && duration > 0)
        seekPending = command({"seek", QString::number(seconds), "relative+exact"}) >= 0;
}
void Player::selectTrack(QString type, int id) {
    if (type != "audio" && type != "sub")
        return;
    command({"set", type == "audio" ? "aid" : "sid", id <= 0 ? "no" : QString::number(id)});
    updateTracks();
}
void Player::updateTracks() {
    QVariantList all;
    int n = prop(mpv, "track-list/count").toInt();
    for (int i = 0; i < n; ++i) {
        QString root = "track-list/" + QString::number(i) + "/";
        QString type = prop(mpv, root + "type");
        if (type != "sub" && type != "audio")
            continue;
        int id = prop(mpv, root + "id").toInt();
        QString name = prop(mpv, root + "title"), lang = prop(mpv, root + "lang");
        if (name.isEmpty())
            name = lang.isEmpty() ? tr("Track %1").arg(id) : lang;
        all.append(QVariantMap{
            {"id", id}, {"type", type}, {"name", name}, {"selected", prop(mpv, root + "selected") == "yes"}});
    }
    tracks = all;
    emit tracksChanged();
}
void Player::poll() {
    if (!mpv)
        return;
    while (auto e = mpv_wait_event(mpv, 0)) {
        if (e->event_id == MPV_EVENT_NONE)
            break;
        if (e->event_id == MPV_EVENT_START_FILE) {
            eventEntry = static_cast<mpv_event_start_file *>(e->data)->playlist_entry_id;
        } else if (e->event_id == MPV_EVENT_FILE_LOADED && active() && loading && entry >= 0 &&
                   entry == eventEntry) {
            loading = false;
            reporting = true;
            for (auto &v : subtitles) {
                auto s = v.toMap();
                command({"sub-add", s.value("url").toUrl().toString(QUrl::FullyEncoded), "auto",
                         s.value("title").toString(), s.value("lang").toString()});
            }
            updateTracks();
            send("");
            elapsed = QDateTime::currentMSecsSinceEpoch();
            emit changed();
        } else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART && seekPending && eventEntry == entry) {
            seekPending = false;
            emit seeked(number(mpv, "time-pos", position));
        } else if (e->event_id == MPV_EVENT_END_FILE) {
            auto d = static_cast<mpv_event_end_file *>(e->data);
            if (d->playlist_entry_id != entry || !active())
                continue;
            if (d->reason == MPV_END_FILE_REASON_EOF) {
                advance(true);
            } else if (d->reason == MPV_END_FILE_REASON_ERROR) {
                end();
                error = tr("Playback failed (%1). Check your connection or try a lower streaming quality.")
                            .arg(QString::fromUtf8(mpv_error_string(d->error)));
                emit changed();
            }
        }
    }
    if (!reporting)
        return;
    int state = 0;
    mpv_get_property(mpv, "pause", MPV_FORMAT_FLAG, &state);
    bool toggled = paused != bool(state);
    paused = state;
    position = number(mpv, "time-pos", position);
    duration = number(mpv, "duration", duration);
    emit timeChanged();
    auto now = QDateTime::currentMSecsSinceEpoch();
    if (toggled || now - elapsed > 10000) {
        send("/Progress");
        elapsed = now;
        if (toggled)
            emit changed();
    }
}
