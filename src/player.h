#pragma once
#include "client.h"
#include <QQuickFramebufferObject>
#include <mpv/client.h>

class Player : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap item MEMBER item NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool paused MEMBER paused NOTIFY changed)
    Q_PROPERTY(bool loading MEMBER loading NOTIFY changed)
    Q_PROPERTY(double position MEMBER position NOTIFY timeChanged)
    Q_PROPERTY(double duration MEMBER duration NOTIFY timeChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(QVariantList tracks MEMBER tracks NOTIFY tracksChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
public:
    explicit Player(Client *client);
    ~Player();
    mpv_handle *handle() const { return mpv; }
    bool active() const { return !item.isEmpty(); }
    bool hasNext() const { return !queue.isEmpty(); }
    double volume() const { return level; }
    void setVolume(double value);
    Q_INVOKABLE void play(QVariantMap record, QVariantList following);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void next();
    Q_INVOKABLE void selectTrack(QString type, int id);
    void renderError();
signals:
    void changed();
    void timeChanged();
    void tracksChanged();

private:
    void open(QVariantMap record, QUrl url, QString session, QString source, QString method, QVariantList subs);
    void poll();
    void updateTracks();
    void send(QString path, bool completedVideo = false);
    void end();
    void start(QVariantMap record);
    void advance(bool completed);
    void reportStop(bool completed);
    int command(QStringList args);
    Client *api;
    mpv_handle *mpv = nullptr;
    int seasonRequest = 0;
    QTimer timer;
    QVariantMap item;
    QVariantList queue, tracks, subtitles;
    bool paused = false, loading = false, reporting = false;
    double position = 0, duration = 0, level = 85;
    QString sessionId, sourceId, playMethod, error;
    qint64 entry = -1, eventEntry = -1, elapsed = 0;
};

class Surface : public QQuickFramebufferObject {
    Q_OBJECT
public:
    Surface() { setMirrorVertically(true); }
    static Player *player;
    Renderer *createRenderer() const override;
};
