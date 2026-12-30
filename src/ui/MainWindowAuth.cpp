//
// Created by Hz6826 on 2026/10/15.
// MainWindow 的登录/注销、自动登录、网络事件相关槽函数。
//

#include "MainWindow.h"

#include "net/SrunClient.h"
#include "platform/AutoStart.h"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>

void MainWindow::syncCredentialsToController() {
    if (!m_controller) return;
    AutoLoginController::Credentials creds;
    creds.username = m_usernameEdit->text();
    creds.password = m_passwordEdit->text();
    creds.acId = m_acIdEdit->text();
    creds.domain = m_domainEdit->text();
    m_controller->setCredentials(creds);
}

void MainWindow::onAuthClicked() {
    syncAccountFieldsToConfig();
    syncCredentialsToController();

    if (m_onlineState == OnlineState::Offline ||
        m_onlineState == OnlineState::Unknown) {
        appendLog("STEP", "用户点击登录");
        m_controller->requestManualLogin();
    } else if (m_onlineState == OnlineState::Online) {
        appendLog("STEP", "用户点击注销");
        m_pendingAutoLoginLogoutChoice = AutoLoginLogoutChoice::None;
        if (m_autoLoginCheck->isChecked()) {
            m_pendingAutoLoginLogoutChoice = askAutoLoginChoiceOnLogout();
            if (m_pendingAutoLoginLogoutChoice == AutoLoginLogoutChoice::None) {
                appendLog("INFO", "已取消注销");
                return;
            }
        }
        m_controller->requestManualLogout();
    } else {
        appendLog("WARN", "当前后台正在进行其它请求，请稍后再试！");
    }
}

void MainWindow::onPingAndRefreshClicked() {
    m_client->checkInternet();
    m_client->applyPollingIntervalAndRestart();
}

void MainWindow::onSaveConfigClicked() {
    if (saveConfigSilently()) {
        appendLog("INFO", "配置已保存到 " + Config::filePath());
    } else {
        appendLog("ERROR", "配置保存失败");
    }
}

void MainWindow::onStageChanged(const QString &stage) {
    m_statusLabel->setText(stage);
}

void MainWindow::onLogMessage(const QString &level, const QString &msg) {
    appendLog(level, msg);
}

void MainWindow::onControllerLoginSucceeded(const QJsonObject &) {
    saveConfigSilently();
}

void MainWindow::onControllerLoginFailed(const QString &msg,
                                         bool,
                                         bool,
                                         bool,
                                         bool shouldNotify) {
    if (shouldNotify) {
        emit loginFailedNotify(msg);
    }
}

void MainWindow::onControllerLogoutSucceeded(const QJsonObject &) {
    applyPendingLogoutAutoLoginChoice();
}

void MainWindow::onControllerLogoutFailed(const QString &, const QJsonObject &) {
    // 注销失败也可能是服务器端其实已经下线。此时若还允许自动登录，
    // 下一轮轮询会立刻把用户重新登回去，让他误以为注销没有生效。
    if (applyPendingLogoutAutoLoginChoice()) {
        appendLog("WARN", "注销失败，已按所选策略处理自动登录，避免被自动重新登录");
    }

    m_client->queryOnline(true);
}

MainWindow::AutoLoginLogoutChoice MainWindow::askAutoLoginChoiceOnLogout() {
    const bool wasHidden = !isVisible();
    const bool wasMinimized = isMinimized();
    if (wasHidden || wasMinimized) {
#ifdef Q_OS_MACOS
        restoreFromTray();
#else
        showNormal();
        raise();
        activateWindow();
#endif
    }

    QMessageBox box(this);
    box.setWindowTitle("注销后自动登录");
    box.setText("自动登录当前已开启。注销后要如何处理自动登录？");
    box.setIcon(QMessageBox::Question);

    QPushButton *disableOnceBtn = box.addButton("临时禁用（本次运行）", QMessageBox::AcceptRole);
    QPushButton *disableAlwaysBtn = box.addButton("关闭自动登录", QMessageBox::DestructiveRole);
    QPushButton *cancelBtn = box.addButton("取消注销", QMessageBox::RejectRole);

    box.setDefaultButton(disableOnceBtn);
    box.setEscapeButton(cancelBtn);
    box.exec();

    if (wasHidden) {
#ifdef Q_OS_MACOS
        hideToTray();
#else
        hide();
#endif
    } else if (wasMinimized) {
        showMinimized();
    }

    if (box.clickedButton() == disableOnceBtn)
        return AutoLoginLogoutChoice::DisableUntilRestart;
    if (box.clickedButton() == disableAlwaysBtn)
        return AutoLoginLogoutChoice::DisablePermanently;
    return AutoLoginLogoutChoice::None;
}

bool MainWindow::applyPendingLogoutAutoLoginChoice() {
    const AutoLoginLogoutChoice choice = m_pendingAutoLoginLogoutChoice;
    m_pendingAutoLoginLogoutChoice = AutoLoginLogoutChoice::None;
    if (choice == AutoLoginLogoutChoice::None)
        return false;

    setAutoLoginCheckboxSilently(false);
    m_controller->setAutoLoginEnabled(false);
    if (choice == AutoLoginLogoutChoice::DisableUntilRestart) {
        m_disableAutoLoginUntilRestart = true;
        m_controller->setDisabledUntilRestart(true);
        m_autoLoginCheck->setText("自动登录（禁用至应用重启）");
        appendLog("INFO", "已临时禁用自动登录至下次启动");
    } else {
        m_disableAutoLoginUntilRestart = false;
        m_controller->setDisabledUntilRestart(false);
        m_autoLoginCheck->setText("自动登录");
        appendLog("INFO", "已关闭自动登录");
        if (!saveConfigSilently()) {
            appendLog("ERROR", "自动登录设置保存失败");
        }
    }
    return true;
}

void MainWindow::setAutoLoginCheckboxSilently(bool checked) {
    const QSignalBlocker blocker(m_autoLoginCheck);
    m_autoLoginCheck->setChecked(checked);
}

void MainWindow::onAutoLoginToggled(bool on) {
    syncAccountFieldsToConfig();
    syncCredentialsToController();

    if (on && m_disableAutoLoginUntilRestart) {
        m_disableAutoLoginUntilRestart = false;
        m_autoLoginCheck->setText("自动登录");
    }

    m_controller->setAutoLoginEnabled(on);
    m_controller->resetCircuitBreaker();
    saveConfigSilently();
    if (!on) return;
    if (m_onlineState == OnlineState::Offline ||
        m_onlineState == OnlineState::Unknown) {
        m_controller->triggerAutoLogin();
    } else if (m_onlineState == OnlineState::Online) {
        appendLog("INFO", "已在线，无需自动登录");
    }
}

void MainWindow::onAutoStartToggled(bool on) {
    const bool ok = AutoStart::setEnabled(on);
#ifdef Q_OS_MACOS
    refreshMacLoginItem();
    saveConfigSilently();
    if (!ok) {
        appendLog("ERROR", "无法修改 macOS 登录项，请确认应用已解压并放在固定位置");
    } else if (AutoStart::loginItemStatus() == AutoStart::LoginItemStatus::RequiresApproval) {
        appendLog("INFO", "请在系统设置的「登录项与扩展」中允许校园网络助手");
        AutoStart::openLoginItemSettings();
    } else {
        appendLog("INFO", on ? "已启用登录时启动" : "已取消登录时启动");
    }
#else
    if (!ok) {
        // 设置失败时把勾选框回滚，保证 UI 与注册表真实状态一致
        {
            const QSignalBlocker blocker(m_autoStartCheck);
            m_autoStartCheck->setChecked(!on);
        }
        saveConfigSilently();
        appendLog("ERROR", "开机自启设置失败，可能被安全软件阻止");
        return;
    }
    saveConfigSilently();
    appendLog("INFO", on ? "已启用开机自启" : "已取消开机自启");
#endif
}

void MainWindow::onPollTimerApplyBtnClicked() {
    bool ok = false;
    const QString text = m_pollTimerIntervalEdit->text().trimmed();
    int interval = text.toInt(&ok);
    if (text.isEmpty()) {
        // 未填写时按“重置并应用”的语义沿用当前配置，而不是报解析错误
        interval = m_config.pollTimerIntervalMs;
        ok = true;
    }
    if (!ok) {
        QMessageBox::critical(this, "错误", "数字解析失败！");
        m_pollTimerIntervalEdit->setFocus();
        m_pollTimerIntervalEdit->selectAll();
        return;
    }

    if (interval < Config::kMinPollInterval || interval > Config::kMaxPollInterval) {
        const QString detail = QString("请输入%1 (%2) 到%3 (%4) 间的整数值！")
            .arg(Config::kMinPollInterval)
            .arg(formatDuration(static_cast<qint64>(Config::kMinPollInterval) / 1000))
            .arg(Config::kMaxPollInterval)
            .arg(formatDuration(static_cast<qint64>(Config::kMaxPollInterval) / 1000));
        QMessageBox::critical(this, "错误", detail);
        m_pollTimerIntervalEdit->setFocus();
        m_pollTimerIntervalEdit->selectAll();
        return;
    }

    m_client->applyPollingIntervalAndRestart(interval);
    if (!savePollTimerInterval(interval)) {
        appendLog("WARN", "轮询间隔已生效，但保存到配置文件失败");
    }
    QString successTip = QString("成功设置间隔时间为 %1ms (%2) 并重启轮询计时器！")
        .arg(interval)
        .arg(formatDuration(static_cast<qint64>(interval) / 1000));
    appendLog("SUCCESS", successTip);
    QMessageBox::information(this, "成功", successTip);
    m_pollTimerIntervalEdit->setPlaceholderText(QString("当前设置: %1").arg(QString::number(interval)));
    m_pollTimerIntervalEdit->setText(QString::number(interval));
}
