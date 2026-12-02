#pragma once
#include "player.h"
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QWindow>

class MprisRoot : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ yes CONSTANT)
    Q_PROPERTY(bool CanRaise READ yes CONSTANT)
    Q_PROPERTY(bool HasTrackList READ no CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ emptyList CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ emptyList CONSTANT)
public:
    MprisRoot(QObject *parent, QWindow *window) : QDBusAbstractAdaptor(parent), window(window) {}
    bool yes() const { return true; }
    bool no() const { return false; }
    QString identity() const { return QStringLiteral("HomeTheater"); }
    QString desktopEntry() const { return QStringLiteral("hometheater"); }
    QStringList emptyList() const { return {}; }
public slots:
    void Raise();
    void Quit();

private:
    QWindow *window;
};

class MprisPlayer : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ status)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(double MinimumRate READ rate CONSTANT)
    Q_PROPERTY(double MaximumRate READ rate CONSTANT)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(bool CanGoNext READ canNext)
    Q_PROPERTY(bool CanGoPrevious READ canPrevious)
    Q_PROPERTY(bool CanPlay READ ready)
    Q_PROPERTY(bool CanPause READ ready)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canControl CONSTANT)
public:
    MprisPlayer(QObject *parent, Player *player);
    QString status() const;
    QVariantMap metadata() const;
    bool ready() const { return player->ready(); }
    bool canNext() const { return player->hasNext(); }
    bool canPrevious() const { return player->hasPrevious(); }
    bool canSeek() const { return ready() && player->length() > 0; }
    bool canControl() const { return true; }
    double rate() const { return 1.0; }
    void setRate(double value) {
        if (value == 0)
            Pause();
    }
    double volume() const { return player->volume() / 100.; }
    void setVolume(double value) { player->setVolume(value * 100.); }
    qlonglong position() const { return qRound64(player->seconds() * 1e6); }
public slots:
    void Play() { player->setPaused(false); }
    void Pause() { player->setPaused(true); }
    void PlayPause() { player->toggle(); }
    void Stop() { player->stop(); }
    void Next() { player->next(); }
    void Previous() { player->previous(); }
    void Seek(qlonglong offset);
    void SetPosition(const QDBusObjectPath &trackId, qlonglong microseconds);
    void OpenUri(const QString &) {}
signals:
    void Seeked(qlonglong position);

private:
    QDBusObjectPath trackPath() const;
    void publish();
    Player *player;
    QVariantMap published;
    qlonglong publishedLength = -1;
};

class Mpris : public QObject {
    Q_OBJECT
public:
    Mpris(Player *player, QWindow *window);
    ~Mpris();
    QString serviceName() const { return service; }

private:
    QDBusConnection bus = QDBusConnection::sessionBus();
    QString service;
};
