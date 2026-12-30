#ifndef DESKTOPNOTIFIER_H
#define DESKTOPNOTIFIER_H

#include <QList>
#include <QObject>
#include <QString>

#ifdef CAMPUSNET_HAS_DBUS
#include <QDBusPendingCall>
#endif

class QDBusPendingCallWatcher;

class INotifier {
public:
    virtual ~INotifier() = default;

    virtual void setEnabled(bool enabled) = 0;
    virtual bool isEnabled() const = 0;

    virtual void notify(const QString &summary,
                        const QString &body,
                        quint8 urgency = 1) = 0;
    virtual void flushPending(int timeoutMs = 1000) = 0;
};

class DesktopNotifier : public QObject, public INotifier {
    Q_OBJECT

public:
    explicit DesktopNotifier(bool enabled = true, QObject *parent = nullptr);
    ~DesktopNotifier() override;

    void setEnabled(bool enabled) override;
    bool isEnabled() const override;

    void notify(const QString &summary,
                const QString &body,
                quint8 urgency = 1) override;
    void flushPending(int timeoutMs = 1000) override;

    quint32 lastNotificationId() const;

private slots:
    void onCallFinished(QDBusPendingCallWatcher *watcher);

private:
    bool m_enabled = true;
    quint32 m_lastId = 0;
#ifdef CAMPUSNET_HAS_DBUS
    QList<QDBusPendingCall> m_pendingCalls;
#endif
};

#endif // DESKTOPNOTIFIER_H
