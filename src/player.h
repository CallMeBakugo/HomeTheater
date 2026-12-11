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
    Q_PROPERTY(QVariantList upcoming READ upcoming NOTIFY changed)
    Q_PROPERTY(bool music READ music NOTIFY changed)
    Q_PROPERTY(QVariantMap segment READ currentSegment NOTIFY timeChanged)
    Q_PROPERTY(bool stopAfter READ stopAfter WRITE setStopAfter NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
public:
    explicit Player(Client *client);
    ~Player();
    mpv_handle *handle() const { return mpv; }
    bool active() const { return !item.isEmpty(); }
    bool hasNext() const { return !queue.isEmpty(); }
    QVariantList upcoming() const { return queue; }
    bool music() const { return item.value("MediaType") == "Audio" || item.value("Type") == "Audio"; }
    bool book() const { return item.value("Type") == "Audiobook"; }
    void playBook(const QVariantMap &record);
    bool podcast() const { return item.value("Type") == "Podcast"; }
    void updatePodcastQueue(QVariantList list) {
        if (podcast()) {
            queue = list;
            emit changed();
        }
    }
    bool hasPrevious() const { return !history.isEmpty(); }
    bool ready() const { return reporting; }
    bool isPaused() const { return paused; }
    double seconds() const { return position; }
    double length() const { return duration; }
    QVariantMap currentItem() const { return item; }
    quint64 trackSerial() const { return trackInstance; }
    QVariantMap currentSegment() const;
    bool stopAfter() const { return stopAtEnd; }
    void setStopAfter(bool stop);
    void setPaused(bool value);
    double volume() const { return level; }
    void setVolume(double value);
    Q_INVOKABLE void play(QVariantMap record, QVariantList following);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void seekBy(double seconds);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void skipSegment();
    Q_INVOKABLE void playAfterCredits();
    Q_INVOKABLE void enqueue(QVariantMap record, bool front);
    Q_INVOKABLE void moveQueued(int from, int to);
    Q_INVOKABLE void removeQueued(int index);
    Q_INVOKABLE void selectTrack(QString type, int id);
    void renderError();
signals:
    void changed();
    void timeChanged();
    void seeked(double seconds);
    void bookProgress(QString scope, QString id, double position, double duration, bool finished, bool stopped);
    void podcastProgress(QString id, int position, int duration, bool played);
    void queueError(QString message);
    void tracksChanged();

private:
    void open(QVariantMap record, QUrl url, QString session, QString source, QString method, QVariantList subs);
    void prepare(QVariantMap record);
    void loadSource(const QString &source);
    void poll();
    void updateTracks();
    void send(QString path, bool completedVideo = false);
    void end();
    void start(QVariantMap record);
    void processAdditions();
    void addTracks(QVariantList tracks, bool front);
    struct Addition {
        QVariantMap record;
        bool front;
    };
    QQueue<Addition> additions;
    int editGeneration = 0;
    quint64 trackInstance = 0;
    QVariantList markers, history;
    bool stopAtEnd = false, seekPending = false;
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
