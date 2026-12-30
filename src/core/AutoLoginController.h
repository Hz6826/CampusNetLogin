#ifndef AUTOLOGINCONTROLLER_H
#define AUTOLOGINCONTROLLER_H

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

class QTimer;
class SrunClient;

enum class OnlineState : int { Unknown, Offline, Online, Busy };

class AutoLoginController : public QObject {
    Q_OBJECT

public:
    enum class Policy {
        GuiCircuitBreaker,
        DaemonBackoff,
    };
    Q_ENUM(Policy)

    struct Credentials {
        QString username;
        QString password;
        QString acId = QStringLiteral("1");
        QString domain = QStringLiteral("@stu");
    };

    explicit AutoLoginController(SrunClient *client,
                                 Policy policy = Policy::GuiCircuitBreaker,
                                 QObject *parent = nullptr);

    Policy policy() const;
    OnlineState onlineState() const;

    const Credentials &credentials() const;
    void setCredentials(const Credentials &creds);

    bool isAutoLoginEnabled() const;
    void setAutoLoginEnabled(bool enabled);

    bool isDisabledUntilRestart() const;
    void setDisabledUntilRestart(bool disabled);

    bool isCircuitBroken() const;
    bool isE2901Paused() const;
    int consecutiveFailures() const;
    bool isPendingAutoLogin() const;

    bool isPostLoginCheckEnabled() const;
    void setPostLoginCheckEnabled(bool enabled);

    void setBackoffScheduleMs(const QList<int> &scheduleMs);
    const QList<int> &backoffScheduleMs() const;
    int backoffDelayMs(int failureCount) const;
    bool isBackoffTimerActive() const;

    bool shouldAttemptAutoLogin();

public slots:
    void requestManualLogin();
    void requestManualLogout();
    void triggerAutoLogin();
    void resetCircuitBreaker();
    void stopPostLoginCheck();

    void onLoginSucceeded(const QJsonObject &info);
    void onLoginFailed(const QString &msg, const QJsonObject &raw);
    void onLogoutSucceeded(const QJsonObject &raw);
    void onLogoutFailed(const QString &msg, const QJsonObject &raw);
    void onOnlineStatusRefreshed(bool online, const QJsonObject &info);
    void onInternetReachable();
    void onInternetUnreachable(const QString &reason);
    void onCaptivePortalDetected(const QString &newBaseUrl);
    void onOperationCancelled();

signals:
    void logMessage(const QString &level, const QString &message);
    void statusTextChanged(const QString &text);
    void onlineStateChanged(OnlineState state);
    void onlineInfoUpdated(const QJsonObject &info);
    void onlineInfoCleared();

    void loginSucceeded(const QJsonObject &info);
    void loginFailed(const QString &errorMessage,
                     bool wasAuto,
                     bool isE2901,
                     bool circuitBroken,
                     bool shouldNotify);
    void logoutSucceeded(const QJsonObject &rawResponse);
    void logoutFailed(const QString &errorMessage, const QJsonObject &rawResponse);
    void captivePortalDetected(const QString &newBaseUrl);
    void operationCancelled();

private slots:
    void onBackoffTimeout();
    void onPostLoginCheckTimeout();

private:
    void setOnlineState(OnlineState state);
    void enterBusyState();

    static constexpr int kGuiMaxFailures = 3;
    static constexpr int kPostLoginCheckDelayMs = 3000;

    SrunClient *m_client = nullptr;
    Policy m_policy = Policy::GuiCircuitBreaker;
    OnlineState m_onlineState = OnlineState::Unknown;
    OnlineState m_preBusyState = OnlineState::Unknown;
    Credentials m_creds;

    bool m_autoLoginEnabled = true;
    bool m_disabledUntilRestart = false;
    bool m_pendingAutoLogin = false;
    bool m_missingCredsNoted = false;
    int m_consecutiveFailures = 0;
    bool m_e2901Paused = false;
    bool m_firstFailureNotified = false;
    bool m_awaitingBackoffProbe = false;
    bool m_postLoginCheckEnabled = true;

    QList<int> m_backoffScheduleMs = {30000, 60000, 120000, 300000};
    QTimer *m_backoffTimer = nullptr;
    QTimer *m_postLoginTimer = nullptr;
};

#endif // AUTOLOGINCONTROLLER_H
