#include "cli/DesktopNotifier.h"

#include "net/SrunHttpUtils.h"

#include <QElapsedTimer>
#include <QVariantList>
#include <QVariantMap>

#ifdef CAMPUSNET_HAS_DBUS
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#endif

DesktopNotifier::DesktopNotifier(bool enabled, QObject *parent)
    : QObject(parent)
    , m_enabled(enabled) {
}

DesktopNotifier::~DesktopNotifier() = default;

void DesktopNotifier::setEnabled(bool enabled) {
    m_enabled = enabled;
}

bool DesktopNotifier::isEnabled() const {
    return m_enabled;
}

quint32 DesktopNotifier::lastNotificationId() const {
    return m_lastId;
}

void DesktopNotifier::notify(const QString &summary,
                             const QString &body,
                             quint8 urgency) {
#ifdef CAMPUSNET_HAS_DBUS
    if (!m_enabled) {
        return;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }

    QDBusInterface iface(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        bus);
    if (!iface.isValid()) {
        return;
    }
    iface.setTimeout(1000);

    const QString safeBody = SrunHttpUtils::redactSecrets(body);
    const QVariantMap hints{
        {QStringLiteral("urgency"), QVariant::fromValue<uchar>(urgency)},
    };
    const QVariantList args{
        QStringLiteral("CampusNetLogin"),
        QVariant::fromValue<quint32>(m_lastId),
        QStringLiteral("campusnetlogin"),
        summary,
        safeBody,
        QStringList{},
        hints,
        5000,
    };

    QDBusPendingCall call = iface.asyncCallWithArgumentList(
        QStringLiteral("Notify"), args);
    m_pendingCalls.append(call);

    auto *watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, &DesktopNotifier::onCallFinished);
#else
    Q_UNUSED(summary)
    Q_UNUSED(body)
    Q_UNUSED(urgency)
#endif
}

void DesktopNotifier::flushPending(int timeoutMs) {
#ifdef CAMPUSNET_HAS_DBUS
    if (m_pendingCalls.isEmpty()) {
        return;
    }

    QElapsedTimer timer;
    timer.start();

    for (QDBusPendingCall &call : m_pendingCalls) {
        if (timer.elapsed() >= timeoutMs) {
            break;
        }
        if (!call.isFinished()) {
            call.waitForFinished();
        }
        if (call.isFinished() && !call.isError()) {
            const QDBusMessage reply = call.reply();
            if (reply.type() == QDBusMessage::ReplyMessage
                && !reply.arguments().isEmpty()) {
                m_lastId = reply.arguments().constFirst().toUInt();
            }
        }
    }
    m_pendingCalls.clear();
#else
    Q_UNUSED(timeoutMs)
#endif
}

void DesktopNotifier::onCallFinished(QDBusPendingCallWatcher *watcher) {
#ifdef CAMPUSNET_HAS_DBUS
    if (!watcher) {
        return;
    }
    if (!watcher->isError()) {
        const QDBusMessage reply = watcher->reply();
        if (reply.type() == QDBusMessage::ReplyMessage
            && !reply.arguments().isEmpty()) {
            m_lastId = reply.arguments().constFirst().toUInt();
        }
    }

    for (qsizetype i = m_pendingCalls.size() - 1; i >= 0; --i) {
        if (m_pendingCalls.at(i).isFinished()) {
            m_pendingCalls.removeAt(i);
        }
    }
    watcher->deleteLater();
#else
    Q_UNUSED(watcher)
#endif
}
