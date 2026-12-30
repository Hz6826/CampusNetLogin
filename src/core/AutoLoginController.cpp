#include "core/AutoLoginController.h"

#include "net/SrunClient.h"

#include <QTimer>
#include <QtGlobal>

AutoLoginController::AutoLoginController(SrunClient *client,
                                         Policy policy,
                                         QObject *parent)
    : QObject(parent)
    , m_client(client)
    , m_policy(policy)
    , m_backoffTimer(new QTimer(this))
    , m_postLoginTimer(new QTimer(this)) {
    m_backoffTimer->setSingleShot(true);
    connect(m_backoffTimer, &QTimer::timeout,
            this, &AutoLoginController::onBackoffTimeout);

    m_postLoginTimer->setSingleShot(true);
    connect(m_postLoginTimer, &QTimer::timeout,
            this, &AutoLoginController::onPostLoginCheckTimeout);

    if (m_client) {
        connect(m_client, &SrunClient::loginSucceeded,
                this, &AutoLoginController::onLoginSucceeded);
        connect(m_client, &SrunClient::loginFailed,
                this, &AutoLoginController::onLoginFailed);
        connect(m_client, &SrunClient::logoutSucceeded,
                this, &AutoLoginController::onLogoutSucceeded);
        connect(m_client, &SrunClient::logoutFailed,
                this, &AutoLoginController::onLogoutFailed);
        connect(m_client, &SrunClient::onlineStatusRefreshed,
                this, &AutoLoginController::onOnlineStatusRefreshed);
        connect(m_client, &SrunClient::internetReachable,
                this, &AutoLoginController::onInternetReachable);
        connect(m_client, &SrunClient::internetUnreachable,
                this, &AutoLoginController::onInternetUnreachable);
        connect(m_client, &SrunClient::captivePortalDetected,
                this, &AutoLoginController::onCaptivePortalDetected);
        connect(m_client, &SrunClient::operationCancelled,
                this, &AutoLoginController::onOperationCancelled);
    }
}

AutoLoginController::Policy AutoLoginController::policy() const {
    return m_policy;
}

OnlineState AutoLoginController::onlineState() const {
    return m_onlineState;
}

const AutoLoginController::Credentials &AutoLoginController::credentials() const {
    return m_creds;
}

void AutoLoginController::setCredentials(const Credentials &creds) {
    m_creds = creds;
}

bool AutoLoginController::isAutoLoginEnabled() const {
    return m_autoLoginEnabled;
}

void AutoLoginController::setAutoLoginEnabled(bool enabled) {
    m_autoLoginEnabled = enabled;
    if (!enabled && m_onlineState != OnlineState::Busy) {
        m_pendingAutoLogin = false;
    }
    if (!enabled) {
        m_backoffTimer->stop();
        m_awaitingBackoffProbe = false;
    }
}

bool AutoLoginController::isDisabledUntilRestart() const {
    return m_disabledUntilRestart;
}

void AutoLoginController::setDisabledUntilRestart(bool disabled) {
    m_disabledUntilRestart = disabled;
}

bool AutoLoginController::isCircuitBroken() const {
    if (m_e2901Paused) {
        return true;
    }
    if (m_policy == Policy::GuiCircuitBreaker) {
        return m_consecutiveFailures >= kGuiMaxFailures;
    }
    return false;
}

bool AutoLoginController::isE2901Paused() const {
    return m_e2901Paused;
}

int AutoLoginController::consecutiveFailures() const {
    return m_consecutiveFailures;
}

bool AutoLoginController::isPendingAutoLogin() const {
    return m_pendingAutoLogin;
}

bool AutoLoginController::isPostLoginCheckEnabled() const {
    return m_postLoginCheckEnabled;
}

void AutoLoginController::setPostLoginCheckEnabled(bool enabled) {
    m_postLoginCheckEnabled = enabled;
    if (!enabled) {
        m_postLoginTimer->stop();
    }
}

void AutoLoginController::setBackoffScheduleMs(const QList<int> &scheduleMs) {
    if (!scheduleMs.isEmpty()) {
        m_backoffScheduleMs = scheduleMs;
    }
}

const QList<int> &AutoLoginController::backoffScheduleMs() const {
    return m_backoffScheduleMs;
}

int AutoLoginController::backoffDelayMs(int failureCount) const {
    if (m_backoffScheduleMs.isEmpty()) {
        return 30000;
    }
    const int idx = qBound(0,
                           failureCount - 1,
                           static_cast<int>(m_backoffScheduleMs.size()) - 1);
    return m_backoffScheduleMs.at(idx);
}

bool AutoLoginController::isBackoffTimerActive() const {
    return m_backoffTimer->isActive();
}

bool AutoLoginController::shouldAttemptAutoLogin() {
    if (!m_autoLoginEnabled || m_disabledUntilRestart) {
        return false;
    }
    if (m_onlineState == OnlineState::Online || m_onlineState == OnlineState::Busy) {
        return false;
    }
    if (m_e2901Paused) {
        return false;
    }
    if (m_policy == Policy::GuiCircuitBreaker
        && m_consecutiveFailures >= kGuiMaxFailures) {
        return false;
    }
    if (m_policy == Policy::DaemonBackoff
        && (m_backoffTimer->isActive() || m_awaitingBackoffProbe)) {
        return false;
    }
    if (m_creds.username.trimmed().isEmpty() || m_creds.password.isEmpty()) {
        if (!m_missingCredsNoted) {
            emit logMessage(QStringLiteral("WARN"),
                            QStringLiteral("未填写账号或密码，已跳过自动登录"));
            m_missingCredsNoted = true;
        }
        return false;
    }
    m_missingCredsNoted = false;
    return true;
}

void AutoLoginController::requestManualLogin() {
    m_backoffTimer->stop();
    m_pendingAutoLogin = false;
    m_awaitingBackoffProbe = false;
    enterBusyState();
    if (m_client) {
        m_client->login(m_creds.username, m_creds.password,
                        m_creds.acId, m_creds.domain);
    }
}

void AutoLoginController::requestManualLogout() {
    if (m_postLoginTimer->isActive()) {
        m_postLoginTimer->stop();
        emit logMessage(QStringLiteral("WARN"),
                        QStringLiteral("取消了计划的外网连通性检查"));
    }
    m_backoffTimer->stop();
    m_pendingAutoLogin = false;
    m_awaitingBackoffProbe = false;
    enterBusyState();
    if (m_client) {
        m_client->logout(m_creds.username, m_creds.acId, m_creds.domain);
    }
}

void AutoLoginController::triggerAutoLogin() {
    if (m_creds.username.trimmed().isEmpty() || m_creds.password.isEmpty()) {
        if (!m_missingCredsNoted) {
            emit logMessage(QStringLiteral("WARN"),
                            QStringLiteral("未填写账号或密码，已跳过自动登录"));
            m_missingCredsNoted = true;
        }
        return;
    }
    m_missingCredsNoted = false;

    if (!m_autoLoginEnabled || m_disabledUntilRestart) {
        return;
    }
    if (m_onlineState == OnlineState::Online || m_onlineState == OnlineState::Busy) {
        return;
    }
    if (m_e2901Paused) {
        return;
    }
    if (m_policy == Policy::GuiCircuitBreaker
        && m_consecutiveFailures >= kGuiMaxFailures) {
        return;
    }

    emit logMessage(QStringLiteral("STEP"),
                    QStringLiteral("自动登录触发，尝试登录..."));
    m_pendingAutoLogin = true;
    m_awaitingBackoffProbe = false;
    m_backoffTimer->stop();
    enterBusyState();
    if (m_client) {
        m_client->login(m_creds.username, m_creds.password,
                        m_creds.acId, m_creds.domain);
    }
}

void AutoLoginController::resetCircuitBreaker() {
    m_backoffTimer->stop();
    m_consecutiveFailures = 0;
    m_e2901Paused = false;
    m_firstFailureNotified = false;
    m_awaitingBackoffProbe = false;
    m_missingCredsNoted = false;
    m_disabledUntilRestart = false;
}

void AutoLoginController::stopPostLoginCheck() {
    m_postLoginTimer->stop();
}

void AutoLoginController::onLoginSucceeded(const QJsonObject &info) {
    m_pendingAutoLogin = false;
    m_consecutiveFailures = 0;
    m_e2901Paused = false;
    m_firstFailureNotified = false;
    m_awaitingBackoffProbe = false;
    m_backoffTimer->stop();

    emit statusTextChanged(QStringLiteral("已在线"));
    emit logMessage(QStringLiteral("SUCCESS"), QStringLiteral("登录成功"));
    emit onlineInfoUpdated(info);
    setOnlineState(OnlineState::Online);
    emit loginSucceeded(info);

    if (m_postLoginCheckEnabled) {
        emit logMessage(QStringLiteral("STEP"),
                        QStringLiteral("3 秒后检查外网连通性..."));
        m_postLoginTimer->start(kPostLoginCheckDelayMs);
    }
}

void AutoLoginController::onLoginFailed(const QString &msg, const QJsonObject &raw) {
    const bool wasAuto = m_pendingAutoLogin;
    m_pendingAutoLogin = false;
    m_awaitingBackoffProbe = false;

    const bool isE2901 = SrunClient::isCredentialError(msg, raw);

    emit statusTextChanged(QStringLiteral("登录失败"));
    emit logMessage(QStringLiteral("ERROR"), QStringLiteral("登录失败: ") + msg);
    if (msg.contains(QStringLiteral("Network unreachable"))) {
        emit logMessage(QStringLiteral("ERROR"),
                        QStringLiteral("你似乎没有连接到校园网，请检查你的网络配置"));
    }
    if (isE2901) {
        emit logMessage(QStringLiteral("ERROR"), QStringLiteral("用户名或密码错误"));
    }

    bool circuitBroken = false;
    bool shouldNotify = false;

    if (m_policy == Policy::GuiCircuitBreaker) {
        if (wasAuto) {
            if (isE2901) {
                m_consecutiveFailures = kGuiMaxFailures;
                m_e2901Paused = true;
                emit logMessage(
                    QStringLiteral("WARN"),
                    QStringLiteral("账号或密码错误，已暂停自动登录。关闭再打开该选项后可重试"));
            } else {
                ++m_consecutiveFailures;
                if (m_consecutiveFailures >= kGuiMaxFailures) {
                    emit logMessage(
                        QStringLiteral("WARN"),
                        QStringLiteral("自动登录已连续失败，已暂停。关闭再打开该选项后可重试"));
                }
            }
            emit logMessage(QStringLiteral("ERROR"),
                            QStringLiteral("自动登录失败：") + msg);
            circuitBroken = (m_consecutiveFailures >= kGuiMaxFailures) || m_e2901Paused;
            shouldNotify = (m_consecutiveFailures < kGuiMaxFailures) && !isE2901;
        } else {
            shouldNotify = true;
            circuitBroken = false;
        }
    } else {
        if (wasAuto) {
            if (isE2901) {
                m_e2901Paused = true;
                m_backoffTimer->stop();
                m_awaitingBackoffProbe = false;
                circuitBroken = true;
                shouldNotify = true;
                emit logMessage(
                    QStringLiteral("WARN"),
                    QStringLiteral("凭据错误 (E2901)，已暂停自动登录，请更新配置后重载"));
            } else {
                ++m_consecutiveFailures;
                const int delayMs = backoffDelayMs(m_consecutiveFailures);
                m_backoffTimer->start(delayMs);
                circuitBroken = false;
                shouldNotify = !m_firstFailureNotified;
                m_firstFailureNotified = true;
                emit logMessage(
                    QStringLiteral("WARN"),
                    QStringLiteral("自动登录失败（第 %1 次），将在 %2 ms 后重试：%3")
                        .arg(m_consecutiveFailures)
                        .arg(delayMs)
                        .arg(msg));
            }
        } else {
            shouldNotify = true;
            circuitBroken = isE2901;
        }
    }

    setOnlineState(OnlineState::Offline);
    emit loginFailed(msg, wasAuto, isE2901, circuitBroken, shouldNotify);
}

void AutoLoginController::onLogoutSucceeded(const QJsonObject &raw) {
    m_pendingAutoLogin = false;
    m_awaitingBackoffProbe = false;

    emit statusTextChanged(QStringLiteral("已离线"));
    setOnlineState(OnlineState::Offline);
    emit onlineInfoCleared();
    emit logMessage(QStringLiteral("SUCCESS"), QStringLiteral("注销成功"));
    emit logoutSucceeded(raw);
}

void AutoLoginController::onLogoutFailed(const QString &msg, const QJsonObject &raw) {
    m_pendingAutoLogin = false;
    m_awaitingBackoffProbe = false;

    emit statusTextChanged(QStringLiteral("注销失败"));
    emit logMessage(QStringLiteral("ERROR"), QStringLiteral("注销失败: ") + msg);
    if (msg.contains(QStringLiteral("Network unreachable"))) {
        emit logMessage(QStringLiteral("ERROR"),
                        QStringLiteral("你似乎没有连接到校园网，请检查你的网络配置"));
    }
    setOnlineState(OnlineState::Offline);
    emit logoutFailed(msg, raw);
}

void AutoLoginController::onOnlineStatusRefreshed(bool online, const QJsonObject &info) {
    if (m_onlineState == OnlineState::Busy) {
        return;
    }

    if (online) {
        if (m_policy == Policy::DaemonBackoff) {
            m_consecutiveFailures = 0;
            m_firstFailureNotified = false;
            m_awaitingBackoffProbe = false;
            m_backoffTimer->stop();
        }
        emit onlineInfoUpdated(info);
        setOnlineState(OnlineState::Online);
    } else {
        emit onlineInfoCleared();
        setOnlineState(OnlineState::Offline);

        if (shouldAttemptAutoLogin()) {
            emit logMessage(QStringLiteral("STEP"),
                            QStringLiteral("检测到离线，探测校园网认证需求..."));
            if (m_client) {
                m_client->checkInternet();
            }
        }
    }
}

void AutoLoginController::onInternetReachable() {
    emit logMessage(QStringLiteral("SUCCESS"), QStringLiteral("外网连通 ✓"));
    if (m_policy == Policy::DaemonBackoff) {
        m_awaitingBackoffProbe = false;
        m_consecutiveFailures = 0;
        m_firstFailureNotified = false;
        m_backoffTimer->stop();
    }
}

void AutoLoginController::onInternetUnreachable(const QString &reason) {
    emit logMessage(QStringLiteral("WARN"),
                    QStringLiteral("外网不通: ") + reason);
    if (m_policy == Policy::DaemonBackoff && m_awaitingBackoffProbe) {
        m_awaitingBackoffProbe = false;
        ++m_consecutiveFailures;
        const int delayMs = backoffDelayMs(m_consecutiveFailures);
        emit logMessage(
            QStringLiteral("INFO"),
            QStringLiteral("外网探测失败（第 %1 次），将在 %2 ms 后重试")
                .arg(m_consecutiveFailures)
                .arg(delayMs));
        m_backoffTimer->start(delayMs);
    }
}

void AutoLoginController::onCaptivePortalDetected(const QString &newBaseUrl) {
    m_awaitingBackoffProbe = false;
    emit logMessage(QStringLiteral("INFO"),
                    QStringLiteral("检测到 captive portal：") + newBaseUrl);
    emit captivePortalDetected(newBaseUrl);

    if (shouldAttemptAutoLogin()) {
        triggerAutoLogin();
    }
}

void AutoLoginController::onOperationCancelled() {
    m_pendingAutoLogin = false;
    m_awaitingBackoffProbe = false;
    if (m_onlineState == OnlineState::Busy) {
        const OnlineState restored = (m_preBusyState == OnlineState::Unknown)
                                         ? OnlineState::Unknown
                                         : OnlineState::Offline;
        setOnlineState(restored);
    }
    emit operationCancelled();
}

void AutoLoginController::onBackoffTimeout() {
    if (m_policy != Policy::DaemonBackoff) {
        return;
    }
    if (!m_autoLoginEnabled || m_disabledUntilRestart || m_e2901Paused) {
        return;
    }
    if (m_onlineState == OnlineState::Online || m_onlineState == OnlineState::Busy) {
        return;
    }

    m_awaitingBackoffProbe = true;
    emit logMessage(QStringLiteral("STEP"),
                    QStringLiteral("退避定时器触发，探测网络状态..."));
    if (m_client) {
        m_client->checkInternet();
    }
}

void AutoLoginController::onPostLoginCheckTimeout() {
    if (m_client) {
        m_client->checkInternet();
    }
}

void AutoLoginController::setOnlineState(OnlineState state) {
    if (m_onlineState == state) {
        return;
    }
    m_onlineState = state;
    emit onlineStateChanged(state);
}

void AutoLoginController::enterBusyState() {
    if (m_onlineState != OnlineState::Busy) {
        m_preBusyState = m_onlineState;
    }
    setOnlineState(OnlineState::Busy);
}
