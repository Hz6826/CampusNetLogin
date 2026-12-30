#include <QtTest>

#include "core/AutoLoginController.h"

namespace {

AutoLoginController::Credentials sampleCreds() {
    AutoLoginController::Credentials c;
    c.username = QStringLiteral("alice");
    c.password = QStringLiteral("secret");
    c.acId = QStringLiteral("1");
    c.domain = QStringLiteral("@stu");
    return c;
}

} // namespace

class TestAutoLoginController : public QObject {
    Q_OBJECT

private slots:
    void guiCircuitBreaker_threeFailuresAndReset();
    void guiCircuitBreaker_e2901ImmediatePause();
    void guiCircuitBreaker_shouldAttemptGuards();

    void daemonBackoff_defaultSchedule();
    void daemonBackoff_scaledProgressionAndNotifyOnce();
    void daemonBackoff_internetUnreachableEscalates();
    void daemonBackoff_loginSucceededAndOnlineResetSemantics();
    void daemonBackoff_e2901PauseAndReset();
    void daemonBackoff_operationCancelledRestoresState();
};

void TestAutoLoginController::guiCircuitBreaker_threeFailuresAndReset() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::GuiCircuitBreaker);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);

    QSignalSpy failSpy(&ctrl, &AutoLoginController::loginFailed);
    QVERIFY(failSpy.isValid());

    // Failure 1 -> shouldNotify=true, circuitBroken=false
    ctrl.triggerAutoLogin();
    QVERIFY(ctrl.isPendingAutoLogin());
    QCOMPARE(ctrl.onlineState(), OnlineState::Busy);
    ctrl.onLoginFailed(QStringLiteral("timeout 1"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 1);
    QVERIFY(!ctrl.isCircuitBroken());
    QVERIFY(ctrl.shouldAttemptAutoLogin());

    // Failure 2 -> shouldNotify=true, circuitBroken=false
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("timeout 2"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 2);
    QVERIFY(!ctrl.isCircuitBroken());
    QVERIFY(ctrl.shouldAttemptAutoLogin());

    // Failure 3 -> shouldNotify=false, circuitBroken=true
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("timeout 3"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 3);
    QVERIFY(ctrl.isCircuitBroken());
    QVERIFY(!ctrl.shouldAttemptAutoLogin());

    QCOMPARE(failSpy.count(), 3);
    QCOMPARE(failSpy.at(0).at(1).toBool(), true);  // wasAuto
    QCOMPARE(failSpy.at(0).at(3).toBool(), false); // circuitBroken
    QCOMPARE(failSpy.at(0).at(4).toBool(), true);  // shouldNotify

    QCOMPARE(failSpy.at(1).at(3).toBool(), false);
    QCOMPARE(failSpy.at(1).at(4).toBool(), true);

    QCOMPARE(failSpy.at(2).at(3).toBool(), true);
    QCOMPARE(failSpy.at(2).at(4).toBool(), false);

    // Reset restores auto-login eligibility
    ctrl.resetCircuitBreaker();
    QCOMPARE(ctrl.consecutiveFailures(), 0);
    QVERIFY(!ctrl.isCircuitBroken());
    QVERIFY(ctrl.shouldAttemptAutoLogin());
}

void TestAutoLoginController::guiCircuitBreaker_e2901ImmediatePause() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::GuiCircuitBreaker);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);

    QSignalSpy failSpy(&ctrl, &AutoLoginController::loginFailed);

    ctrl.triggerAutoLogin();
    QJsonObject raw;
    raw.insert(QStringLiteral("error"), QStringLiteral("E2901"));
    raw.insert(QStringLiteral("error_msg"), QStringLiteral("E2901: User not found"));
    ctrl.onLoginFailed(QStringLiteral("E2901: User not found"), raw);

    QVERIFY(ctrl.isE2901Paused());
    QVERIFY(ctrl.isCircuitBroken());
    QCOMPARE(ctrl.consecutiveFailures(), 3);
    QVERIFY(!ctrl.shouldAttemptAutoLogin());

    QCOMPARE(failSpy.count(), 1);
    QCOMPARE(failSpy.at(0).at(1).toBool(), true);  // wasAuto
    QCOMPARE(failSpy.at(0).at(2).toBool(), true);  // isE2901
    QCOMPARE(failSpy.at(0).at(3).toBool(), true);  // circuitBroken
    QCOMPARE(failSpy.at(0).at(4).toBool(), false); // shouldNotify (GUI suppresses on circuit break)

    // External online refresh does NOT clear GUI E2901 pause
    QJsonObject info;
    info.insert(QStringLiteral("error"), QStringLiteral("ok"));
    ctrl.onOnlineStatusRefreshed(true, info);
    QVERIFY(ctrl.isE2901Paused());
    QVERIFY(ctrl.isCircuitBroken());

    ctrl.resetCircuitBreaker();
    QVERIFY(!ctrl.isE2901Paused());
    QVERIFY(!ctrl.isCircuitBroken());
}

void TestAutoLoginController::guiCircuitBreaker_shouldAttemptGuards() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::GuiCircuitBreaker);

    // Missing credentials -> false, logs missing-creds WARN once
    QSignalSpy logSpy(&ctrl, &AutoLoginController::logMessage);
    QVERIFY(!ctrl.shouldAttemptAutoLogin());
    QVERIFY(!ctrl.shouldAttemptAutoLogin());
    int warnCount = 0;
    for (const auto &entry : logSpy) {
        if (entry.at(0).toString() == QStringLiteral("WARN")) {
            ++warnCount;
        }
    }
    QCOMPARE(warnCount, 1);

    ctrl.setCredentials(sampleCreds());
    QVERIFY(ctrl.shouldAttemptAutoLogin());

    // Disabled autoLogin -> false
    ctrl.setAutoLoginEnabled(false);
    QVERIFY(!ctrl.shouldAttemptAutoLogin());
    ctrl.setAutoLoginEnabled(true);
    QVERIFY(ctrl.shouldAttemptAutoLogin());

    // Disabled until restart -> false
    ctrl.setDisabledUntilRestart(true);
    QVERIFY(!ctrl.shouldAttemptAutoLogin());
    ctrl.setDisabledUntilRestart(false);
    QVERIFY(ctrl.shouldAttemptAutoLogin());

    // Busy -> false
    ctrl.requestManualLogin();
    QCOMPARE(ctrl.onlineState(), OnlineState::Busy);
    QVERIFY(!ctrl.shouldAttemptAutoLogin());

    // Online -> false
    ctrl.onLoginSucceeded(QJsonObject{{QStringLiteral("error"), QStringLiteral("ok")}});
    QCOMPARE(ctrl.onlineState(), OnlineState::Online);
    QVERIFY(!ctrl.shouldAttemptAutoLogin());
}

void TestAutoLoginController::daemonBackoff_defaultSchedule() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::DaemonBackoff);
    QCOMPARE(ctrl.backoffScheduleMs(), (QList<int>{30000, 60000, 120000, 300000}));
    QCOMPARE(ctrl.backoffDelayMs(1), 30000);
    QCOMPARE(ctrl.backoffDelayMs(2), 60000);
    QCOMPARE(ctrl.backoffDelayMs(3), 120000);
    QCOMPARE(ctrl.backoffDelayMs(4), 300000);
    QCOMPARE(ctrl.backoffDelayMs(10), 300000);
}

void TestAutoLoginController::daemonBackoff_scaledProgressionAndNotifyOnce() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::DaemonBackoff);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);
    ctrl.setBackoffScheduleMs({30, 60, 120, 300});

    QSignalSpy failSpy(&ctrl, &AutoLoginController::loginFailed);

    // 1st failure -> 30ms backoff, shouldNotify=true
    ctrl.onCaptivePortalDetected(QStringLiteral("http://127.0.0.1:8080"));
    QVERIFY(ctrl.isPendingAutoLogin());
    ctrl.onLoginFailed(QStringLiteral("network error 1"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 1);
    QVERIFY(ctrl.isBackoffTimerActive());
    QVERIFY(!ctrl.shouldAttemptAutoLogin());
    QCOMPARE(failSpy.at(0).at(4).toBool(), true);
    QCOMPARE(failSpy.at(0).at(3).toBool(), false);

    // Wait for 30ms backoff timer to fire
    QTRY_VERIFY_WITH_TIMEOUT(!ctrl.isBackoffTimerActive(), 2000);
    // While awaiting backoff probe, periodic poll offline check must not double-trigger
    QVERIFY(!ctrl.shouldAttemptAutoLogin());

    // 2nd failure -> 60ms backoff, shouldNotify=false
    ctrl.onCaptivePortalDetected(QStringLiteral("http://127.0.0.1:8080"));
    QCOMPARE(ctrl.consecutiveFailures(), 1);
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("network error 2"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 2);
    QVERIFY(ctrl.isBackoffTimerActive());
    QCOMPARE(failSpy.at(1).at(4).toBool(), false);

    QTRY_VERIFY_WITH_TIMEOUT(!ctrl.isBackoffTimerActive(), 2000);

    // 3rd failure -> 120ms backoff, shouldNotify=false
    ctrl.onCaptivePortalDetected(QStringLiteral("http://127.0.0.1:8080"));
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("network error 3"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 3);
    QVERIFY(ctrl.isBackoffTimerActive());
    QCOMPARE(failSpy.at(2).at(4).toBool(), false);

    QTRY_VERIFY_WITH_TIMEOUT(!ctrl.isBackoffTimerActive(), 2000);

    // 4th failure -> 300ms cap, shouldNotify=false
    ctrl.onCaptivePortalDetected(QStringLiteral("http://127.0.0.1:8080"));
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("network error 4"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 4);
    QVERIFY(ctrl.isBackoffTimerActive());
    QCOMPARE(ctrl.backoffDelayMs(ctrl.consecutiveFailures()), 300);
    QCOMPARE(failSpy.at(3).at(4).toBool(), false);
}

void TestAutoLoginController::daemonBackoff_internetUnreachableEscalates() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::DaemonBackoff);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);
    ctrl.setBackoffScheduleMs({20, 40, 80, 160});

    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("err"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 1);
    QVERIFY(ctrl.isBackoffTimerActive());

    // Wait for backoff probe to fire (sets m_awaitingBackoffProbe = true)
    QTRY_VERIFY_WITH_TIMEOUT(!ctrl.isBackoffTimerActive(), 2000);

    // internetUnreachable during backoff probe escalates consecutiveFailures & re-arms timer
    ctrl.onInternetUnreachable(QStringLiteral("DNS failure"));
    QCOMPARE(ctrl.consecutiveFailures(), 2);
    QVERIFY(ctrl.isBackoffTimerActive());

    // Wait for 2nd backoff probe -> internetReachable clears backoff
    QTRY_VERIFY_WITH_TIMEOUT(!ctrl.isBackoffTimerActive(), 2000);
    ctrl.onInternetReachable();
    QCOMPARE(ctrl.consecutiveFailures(), 0);
    QVERIFY(!ctrl.isBackoffTimerActive());
    QVERIFY(ctrl.shouldAttemptAutoLogin());
}

void TestAutoLoginController::daemonBackoff_loginSucceededAndOnlineResetSemantics() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::DaemonBackoff);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);
    ctrl.setBackoffScheduleMs({30, 60, 120, 300});

    // Fail once -> backoff active, firstFailureNotified set
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("err"), {});
    QCOMPARE(ctrl.consecutiveFailures(), 1);
    QVERIFY(ctrl.isBackoffTimerActive());

    // External onlineStatusRefreshed(true) resets backoff counters & stops timer
    ctrl.onOnlineStatusRefreshed(true, QJsonObject{{QStringLiteral("error"), QStringLiteral("ok")}});
    QCOMPARE(ctrl.onlineState(), OnlineState::Online);
    QCOMPARE(ctrl.consecutiveFailures(), 0);
    QVERIFY(!ctrl.isBackoffTimerActive());

    // Next offline failure notifies again since firstFailureNotified was reset
    ctrl.onOnlineStatusRefreshed(false, {});
    ctrl.triggerAutoLogin();
    QSignalSpy failSpy(&ctrl, &AutoLoginController::loginFailed);
    ctrl.onLoginFailed(QStringLiteral("err2"), {});
    QCOMPARE(failSpy.count(), 1);
    QCOMPARE(failSpy.at(0).at(4).toBool(), true);

    // loginSucceeded resets backoff & E2901 pause
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("E2901"), QJsonObject{{QStringLiteral("error"), QStringLiteral("E2901")}});
    QVERIFY(ctrl.isE2901Paused());

    // External onlineStatusRefreshed(true) MUST keep E2901 pause active while resetting backoff count
    ctrl.onOnlineStatusRefreshed(true, QJsonObject{{QStringLiteral("error"), QStringLiteral("ok")}});
    QVERIFY(ctrl.isE2901Paused());
    QVERIFY(ctrl.isCircuitBroken());
    QCOMPARE(ctrl.consecutiveFailures(), 0);

    // Manual loginSucceeded clears E2901 pause too
    ctrl.requestManualLogin();
    ctrl.onLoginSucceeded(QJsonObject{{QStringLiteral("error"), QStringLiteral("ok")}});
    QVERIFY(!ctrl.isE2901Paused());
    QVERIFY(!ctrl.isCircuitBroken());
    QCOMPARE(ctrl.consecutiveFailures(), 0);
    QCOMPARE(ctrl.onlineState(), OnlineState::Online);
}

void TestAutoLoginController::daemonBackoff_e2901PauseAndReset() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::DaemonBackoff);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);

    QSignalSpy failSpy(&ctrl, &AutoLoginController::loginFailed);

    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("E2901: bad password"),
                       QJsonObject{{QStringLiteral("error"), QStringLiteral("E2901")}});

    QVERIFY(ctrl.isE2901Paused());
    QVERIFY(ctrl.isCircuitBroken());
    QVERIFY(!ctrl.isBackoffTimerActive());
    QVERIFY(!ctrl.shouldAttemptAutoLogin());

    QCOMPARE(failSpy.count(), 1);
    QCOMPARE(failSpy.at(0).at(1).toBool(), true); // wasAuto
    QCOMPARE(failSpy.at(0).at(2).toBool(), true); // isE2901
    QCOMPARE(failSpy.at(0).at(3).toBool(), true); // circuitBroken
    QCOMPARE(failSpy.at(0).at(4).toBool(), true); // shouldNotify (Daemon notifies on E2901)

    ctrl.resetCircuitBreaker();
    QVERIFY(!ctrl.isE2901Paused());
    QVERIFY(!ctrl.isCircuitBroken());
    QVERIFY(ctrl.shouldAttemptAutoLogin());
}

void TestAutoLoginController::daemonBackoff_operationCancelledRestoresState() {
    AutoLoginController ctrl(nullptr, AutoLoginController::Policy::DaemonBackoff);
    ctrl.setCredentials(sampleCreds());
    ctrl.setPostLoginCheckEnabled(false);
    ctrl.setBackoffScheduleMs({20, 40, 80, 160});

    // Unknown -> Busy -> cancelled -> Unknown
    QCOMPARE(ctrl.onlineState(), OnlineState::Unknown);
    ctrl.requestManualLogin();
    QCOMPARE(ctrl.onlineState(), OnlineState::Busy);
    ctrl.onOperationCancelled();
    QCOMPARE(ctrl.onlineState(), OnlineState::Unknown);

    // Offline -> trigger auto-login -> fail -> backoff probe active -> manual login -> cancelled -> Offline & probe flag cleared
    ctrl.onOnlineStatusRefreshed(false, {});
    QCOMPARE(ctrl.onlineState(), OnlineState::Offline);
    ctrl.triggerAutoLogin();
    ctrl.onLoginFailed(QStringLiteral("err"), {});
    QTRY_VERIFY_WITH_TIMEOUT(!ctrl.isBackoffTimerActive(), 2000);
    // Probe flag is now true; shouldAttemptAutoLogin() is false
    QVERIFY(!ctrl.shouldAttemptAutoLogin());

    ctrl.requestManualLogin();
    QCOMPARE(ctrl.onlineState(), OnlineState::Busy);
    ctrl.onOperationCancelled();
    QCOMPARE(ctrl.onlineState(), OnlineState::Offline);
    QVERIFY(!ctrl.isPendingAutoLogin());
    // Backoff probe flag was cleared by onOperationCancelled()
    QVERIFY(ctrl.shouldAttemptAutoLogin());
}

QTEST_MAIN(TestAutoLoginController)
#include "test_auto_login_controller.moc"
