#pragma once
#include <QThread>
#include <QUrl>

class RelayWorker;

// libmpv can wait synchronously for subtitle and stream reads on the GUI thread.
class MediaRelay {
  public:
    MediaRelay();
    ~MediaRelay();
    void reset();
    bool start(QUrl base, QByteArray key);
    QUrl url(QUrl upstream);
  private:
    Q_DISABLE_COPY_MOVE(MediaRelay)
    QThread thread;
    RelayWorker *worker;
};
