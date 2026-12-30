#include "cli/UnixSignalHandler.h"

#ifdef Q_OS_UNIX
#include <QSocketNotifier>

#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

int UnixSignalHandler::s_signalFds[2] = {-1, -1};

namespace {

bool setNonBlockAndCloexec(int fd) {
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags == -1 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) {
        return false;
    }
    const int fdFlags = ::fcntl(fd, F_GETFD, 0);
    if (fdFlags == -1 || ::fcntl(fd, F_SETFD, fdFlags | FD_CLOEXEC) == -1) {
        return false;
    }
    return true;
}

} // namespace

UnixSignalHandler::UnixSignalHandler(QObject *parent)
    : QObject(parent) {
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, s_signalFds) != 0) {
        s_signalFds[0] = -1;
        s_signalFds[1] = -1;
        return;
    }

    if (!setNonBlockAndCloexec(s_signalFds[0])
        || !setNonBlockAndCloexec(s_signalFds[1])) {
        ::close(s_signalFds[0]);
        ::close(s_signalFds[1]);
        s_signalFds[0] = -1;
        s_signalFds[1] = -1;
        return;
    }

    m_notifier = new QSocketNotifier(s_signalFds[1], QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated,
            this, &UnixSignalHandler::handleSocketReadable);

    struct sigaction sa {};
    sa.sa_handler = &UnixSignalHandler::signalCallback;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;

    if (::sigaction(SIGTERM, &sa, &m_oldTerm) != 0
        || ::sigaction(SIGINT, &sa, &m_oldInt) != 0
        || ::sigaction(SIGHUP, &sa, &m_oldHup) != 0) {
        m_notifier->setEnabled(false);
        ::close(s_signalFds[0]);
        ::close(s_signalFds[1]);
        s_signalFds[0] = -1;
        s_signalFds[1] = -1;
        return;
    }

    m_installed = true;
}

UnixSignalHandler::~UnixSignalHandler() {
    if (m_installed) {
        ::sigaction(SIGTERM, &m_oldTerm, nullptr);
        ::sigaction(SIGINT, &m_oldInt, nullptr);
        ::sigaction(SIGHUP, &m_oldHup, nullptr);
        m_installed = false;
    }
    if (m_notifier) {
        m_notifier->setEnabled(false);
    }
    if (s_signalFds[0] != -1) {
        ::close(s_signalFds[0]);
        s_signalFds[0] = -1;
    }
    if (s_signalFds[1] != -1) {
        ::close(s_signalFds[1]);
        s_signalFds[1] = -1;
    }
}

bool UnixSignalHandler::isValid() const {
    return m_installed;
}

void UnixSignalHandler::signalCallback(int sig) {
    const int savedErrno = errno;
    if (s_signalFds[0] != -1) {
        char code = 0;
        switch (sig) {
        case SIGTERM:
            code = 'T';
            break;
        case SIGINT:
            code = 'I';
            break;
        case SIGHUP:
            code = 'H';
            break;
        default:
            break;
        }
        if (code != 0) {
            const ssize_t ignored = ::write(s_signalFds[0], &code, 1);
            (void)ignored;
        }
    }
    errno = savedErrno;
}

void UnixSignalHandler::handleSocketReadable() {
    if (!m_notifier || s_signalFds[1] == -1) {
        return;
    }

    m_notifier->setEnabled(false);

    char buf[64];
    for (;;) {
        const ssize_t n = ::read(s_signalFds[1], buf, sizeof(buf));
        if (n > 0) {
            for (ssize_t i = 0; i < n; ++i) {
                switch (buf[i]) {
                case 'T':
                    emit sigTermRequested();
                    break;
                case 'I':
                    emit sigIntRequested();
                    break;
                case 'H':
                    emit sigHupRequested();
                    break;
                default:
                    break;
                }
            }
        } else if (n == -1 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }

    if (m_installed && s_signalFds[1] != -1) {
        m_notifier->setEnabled(true);
    }
}
#else
UnixSignalHandler::UnixSignalHandler(QObject *parent)
    : QObject(parent) {
}

UnixSignalHandler::~UnixSignalHandler() = default;

bool UnixSignalHandler::isValid() const {
    return false;
}

void UnixSignalHandler::handleSocketReadable() {
}
#endif
