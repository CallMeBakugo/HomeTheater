#pragma once
#include "player.h"
#include <QProcess>
#include <QTimer>

class Books : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap library MEMBER library NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canPlayLocal READ canPlayLocal NOTIFY changed)
    Q_PROPERTY(QString status MEMBER status NOTIFY changed)
public:
    explicit Books(Player *player);
    ~Books();
    bool busy() const { return !pending.isEmpty() || localPending; }
    bool canPlayLocal() const {
        return !localPending && (pending.isEmpty() || pending == "refresh" || pending == "sync");
    }
    Q_INVOKABLE void openPage(bool refresh = true);
    Q_INVOKABLE void run(QString cmd, QVariantMap args = {});
signals:
    void changed();

private:
    void write(const QString &cmd, const QVariantMap &args);
    void received();
    Player *player;
    QProcess process;
    QTimer timer;
    QVariantMap library;
    QString root, status, pending;
    quint64 priorTrack = 0;
    quint64 localPriorTrack = 0;
    bool syncPending = false, localPending = false, refreshAfterList = false;
};
