#include "mpris.h"
#include <QCoreApplication>
#include <QDBusMessage>

namespace {
constexpr auto path = "/org/mpris/MediaPlayer2";
constexpr auto interface = "org.mpris.MediaPlayer2.Player";
} // namespace
void MprisRoot::Raise() {
    if (window->visibility() == QWindow::Minimized)
        window->showNormal();
    window->raise();
    window->requestActivate();
}
void MprisRoot::Quit() { QCoreApplication::quit(); }
MprisPlayer::MprisPlayer(QObject *parent, Player *player) : QDBusAbstractAdaptor(parent), player(player) {
    connect(player, &Player::changed, this, &MprisPlayer::publish);
    connect(player, &Player::timeChanged, this, [this] {
        if (publishedLength != qRound64(this->player->length() * 1e6))
            publish();
    });
    connect(player, &Player::seeked, this, [this](double seconds) { emit Seeked(qRound64(seconds * 1e6)); });
}
QDBusObjectPath MprisPlayer::trackPath() const {
    return QDBusObjectPath(player->active()
                               ? QString("/org/mpris/MediaPlayer2/track/t%1").arg(player->trackSerial())
                               : QString("/org/mpris/MediaPlayer2/TrackList/NoTrack"));
}
QString MprisPlayer::status() const {
    if (!player->active())
        return "Stopped";
    return player->isPaused() ? "Paused" : "Playing";
}
QVariantMap MprisPlayer::metadata() const {
    if (!player->active())
        return {};
    const auto item = player->currentItem();
    QVariantMap data{{"mpris:trackid", QVariant::fromValue(trackPath())},
                     {"xesam:title", item.value("Name").toString()},
                     {"mpris:length", qRound64(player->length() * 1e6)}};
    auto artists = item.value("Artists").toStringList();
    if (!artists.isEmpty())
        data["xesam:artist"] = artists;
    auto album = item.value("Album", item.value("SeriesName")).toString();
    if (!album.isEmpty())
        data["xesam:album"] = album;
    return data;
}
void MprisPlayer::publish() {
    QVariantMap values{
        {"PlaybackStatus", status()},     {"Metadata", metadata()}, {"Volume", volume()},  {"CanGoNext", canNext()},
        {"CanGoPrevious", canPrevious()}, {"CanPlay", ready()},     {"CanPause", ready()}, {"CanSeek", canSeek()}};
    publishedLength = qRound64(player->length() * 1e6);
    QVariantMap changed;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (published.value(it.key()) != it.value())
            changed.insert(it.key(), it.value());
    published = values;
    if (changed.isEmpty())
        return;
    auto signal = QDBusMessage::createSignal(path, "org.freedesktop.DBus.Properties", "PropertiesChanged");
    signal << QString(interface) << changed << QStringList{};
    QDBusConnection::sessionBus().send(signal);
}
void MprisPlayer::Seek(qlonglong offset) {
    if (!canSeek())
        return;
    double target = player->seconds() + offset / 1e6;
    if (target > player->length() && canNext())
        Next();
    else
        player->seek(target);
}
void MprisPlayer::SetPosition(const QDBusObjectPath &trackId, qlonglong microseconds) {
    if (canSeek() && trackId == trackPath() && microseconds >= 0 &&
        microseconds <= qRound64(player->length() * 1e6))
        player->seek(microseconds / 1e6);
}
Mpris::Mpris(Player *player, QWindow *window) {
    new MprisRoot(this, window);
    new MprisPlayer(this, player);
    if (!bus.registerObject(path, this, QDBusConnection::ExportAdaptors)) {
        qWarning() << "MPRIS session bus unavailable";
        return;
    }
    service = "org.mpris.MediaPlayer2.hometheater";
    if (!bus.registerService(service)) {
        service += ".instance" + QString::number(QCoreApplication::applicationPid());
        if (!bus.registerService(service)) {
            qWarning() << "Could not register HomeTheater media controls";
            service.clear();
        }
    }
}
Mpris::~Mpris() {
    if (!service.isEmpty())
        bus.unregisterService(service);
}
