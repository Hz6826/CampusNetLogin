#ifndef UNIXSIGNALHANDLER_H
#define UNIXSIGNALHANDLER_H

#include <QObject>

#ifdef Q_OS_UNIX
#include <csignal>
#endif

class QSocketNotifier;

class UnixSignalHandler : public QObject {
    Q_OBJECT

public:
    explicit UnixSignalHandler(QObject *parent = nullptr);
    ~UnixSignalHandler() override;

    bool isValid() const;

signals:
    void sigTermRequested();
    void sigIntRequested();
    void sigHupRequested();

private slots:
    void handleSocketReadable();

private:
#ifdef Q_OS_UNIX
    static void signalCallback(int sig);

    static int s_signalFds[2];
    QSocketNotifier *m_notifier = nullptr;
    bool m_installed = false;
    struct sigaction m_oldTerm {};
    struct sigaction m_oldInt {};
    struct sigaction m_oldHup {};
#endif
};

#endif // UNIXSIGNALHANDLER_H
