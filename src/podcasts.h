#pragma once
#include "player.h"
#include <QProcess>
#include <QTimer>

class Podcasts : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap library MEMBER library NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status MEMBER status NOTIFY changed)
    Q_PROPERTY(bool savedMusic READ hasSavedMusic NOTIFY changed)
public:
    explicit Podcasts(Player *player);
    ~Podcasts();
    bool busy() const { return job.state() != QProcess::NotRunning; }
    bool hasSavedMusic() const { return !music.isEmpty(); }
    Q_INVOKABLE void run(QString command, QVariantMap args = {});
    Q_INVOKABLE void play(QString id, bool downloadedList = false);
    Q_INVOKABLE void restoreMusic();
    Q_INVOKABLE void readNotes(QString id);
    void forgetMusic() {
        music.clear();
        emit changed();
    }
signals:
    void changed();
    void notesReady(QString id, QString notes);

private:
    void invoke(QProcess &process, QString command, QVariantMap args);
    void finished(int code);
    void checkpoint(QString id, int pos, int duration, bool played);
    void flush();
    void scheduled();
    void syncWhenIdle();
    QVariantMap record(const QVariantMap &row) const;
    QVariantList following(const QString &id) const;
    QString root, source, pending, status;
    QVariantMap library;
    QVariantList music;
    Player *player;
    QProcess job, writer, notesReader;
    QQueue<QVariantMap> updates;
    QTimer timer;
    QString playAfterDownload;
    bool downloadsOnly = false;
    bool writingCompletion = false, syncPending = false;
};
