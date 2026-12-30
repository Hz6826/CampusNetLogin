#include "cli/CliApp.h"

#include "AppInfo.h"
#include "cli/DesktopNotifier.h"
#include "cli/UnixSignalHandler.h"
#include "core/AutoLoginController.h"
#include "net/SrunClient.h"
#include "net/SrunHttpUtils.h"
#include "util/SingleInstance.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <cstdio>

CliApp *CliApp::s_instance = nullptr;

namespace {

bool isSubcommandName(const QString &token) {
    return token == QLatin1String("daemon")
           || token == QLatin1String("login")
           || token == QLatin1String("logout")
           || token == QLatin1String("status")
           || token == QLatin1String("check");
}

CliApp::Command parseCommand(const QString &token) {
    if (token == QLatin1String("daemon")) return CliApp::Command::Daemon;
    if (token == QLatin1String("login")) return CliApp::Command::Login;
    if (token == QLatin1String("logout")) return CliApp::Command::Logout;
    if (token == QLatin1String("status")) return CliApp::Command::Status;
    if (token == QLatin1String("check")) return CliApp::Command::Check;
    return CliApp::Command::None;
}

void writeStdoutLine(const QString &line) {
    QTextStream out(stdout);
    out << line << '\n';
    out.flush();
}

void writeStderrLine(const QString &line) {
    QTextStream err(stderr);
    err << line << '\n';
    err.flush();
}

} // namespace

CliApp::CliApp(QObject *parent, INotifier *notifier)
    : QObject(parent)
    , m_notifier(notifier) {
    if (!m_notifier) {
        m_notifier = new DesktopNotifier(true, this);
        m_ownsNotifier = true;
    }

    s_instance = this;
    m_prevMessageHandler = qInstallMessageHandler(&CliApp::qtMessageHandler);
}

CliApp::~CliApp() {
    if (s_instance == this) {
        qInstallMessageHandler(m_prevMessageHandler);
        s_instance = nullptr;
    }
    if (m_logFile.isOpen()) {
        m_logFile.close();
    }
}

bool CliApp::shouldExitEarly() const {
    return m_exitEarly;
}

CliApp::Command CliApp::command() const {
    return m_command;
}

const Config &CliApp::config() const {
    return m_config;
}

QString CliApp::resolvedConfigPath() const {
    return m_resolvedConfigPath;
}

QStringList CliApp::preScanLogFileOption(const QStringList &rawArgs,
                                         bool &enabled,
                                         QString &path) {
    enabled = false;
    path.clear();

    QStringList filtered;
    filtered.reserve(rawArgs.size());
    if (!rawArgs.isEmpty()) {
        filtered.append(rawArgs.first());
    }

    bool afterDoubleDash = false;
    for (qsizetype i = 1; i < rawArgs.size(); ++i) {
        const QString &arg = rawArgs.at(i);
        if (afterDoubleDash) {
            filtered.append(arg);
            continue;
        }
        if (arg == QLatin1String("--")) {
            afterDoubleDash = true;
            filtered.append(arg);
            continue;
        }
        if (arg == QLatin1String("--log-file")) {
            enabled = true;
            if (i + 1 < rawArgs.size()) {
                const QString &next = rawArgs.at(i + 1);
                if (!next.startsWith(QLatin1Char('-')) && !isSubcommandName(next)) {
                    path = next;
                    ++i;
                }
            }
            continue;
        }
        if (arg.startsWith(QLatin1String("--log-file="))) {
            enabled = true;
            path = arg.mid(QStringLiteral("--log-file=").size());
            continue;
        }
        filtered.append(arg);
    }

    return filtered;
}

void CliApp::qtMessageHandler(QtMsgType type,
                              const QMessageLogContext &context,
                              const QString &msg) {
    Q_UNUSED(context)
    if (type == QtDebugMsg) {
        return;
    }

    const bool logSensitive = s_instance ? s_instance->m_config.logSensitive : false;
    const QString safe = logSensitive ? msg : SrunHttpUtils::redactSecrets(msg);

    const char *level = "INFO";
    switch (type) {
    case QtWarningMsg:
        level = "WARN";
        break;
    case QtCriticalMsg:
    case QtFatalMsg:
        level = "ERROR";
        break;
    case QtInfoMsg:
    case QtDebugMsg:
    default:
        break;
    }

    writeStderrLine(QStringLiteral("[%1] %2").arg(QLatin1String(level), safe));
    if (type == QtFatalMsg) {
        std::abort();
    }
}

int CliApp::failPrepare(const QString &error, const QString &helpText) {
    if (!error.isEmpty()) {
        writeStderrLine(error);
    }
    if (!helpText.isEmpty()) {
        writeStderrLine(helpText);
    }
    m_exitEarly = true;
    return 1;
}

int CliApp::parseArguments(const QStringList &filteredArgs) {
    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("%1 (%2) 无头命令行与守护进程\n\n"
                       "子命令:\n"
                       "  daemon    前台运行守护进程，自动轮询并在掉线时按指数退避重连\n"
                       "  login     执行一次登录并退出\n"
                       "  logout    执行一次注销并退出\n"
                       "  status    查询当前在线状态与会话信息\n"
                       "  check     探测外网连通性与强制门户重定向")
            .arg(QString::fromUtf8(AppInfo::Description),
                 QString::fromUtf8(AppInfo::Name)));

    const QCommandLineOption helpOpt = parser.addHelpOption();
    const QCommandLineOption versionOpt = parser.addVersionOption();

    const QCommandLineOption configOpt(
        {QStringLiteral("c"), QStringLiteral("config")},
        QStringLiteral("指定配置文件路径（优先级高于 CAMPUSNET_CONFIG）"),
        QStringLiteral("path"));
    const QCommandLineOption forceAutoLoginOpt(
        QStringLiteral("force-auto-login"),
        QStringLiteral("仅用于 daemon：忽略配置中的 autoLogin=false 强制启用自动登录"));
    const QCommandLineOption logFileOpt(
        QStringLiteral("log-file"),
        QStringLiteral("将脱敏日志写入按日轮转文件（可选路径或目录）"));
    const QCommandLineOption jsonOpt(
        QStringLiteral("json"),
        QStringLiteral("以 JSON 格式输出 status/check/login/logout 结果到 stdout"));
    const QCommandLineOption noNotifyOpt(
        QStringLiteral("no-notify"),
        QStringLiteral("禁用 FreeDesktop D-Bus 桌面通知"));

    parser.addOption(configOpt);
    parser.addOption(forceAutoLoginOpt);
    parser.addOption(logFileOpt);
    parser.addOption(jsonOpt);
    parser.addOption(noNotifyOpt);
    parser.addPositionalArgument(
        QStringLiteral("command"),
        QStringLiteral("要执行的子命令：daemon | login | logout | status | check"),
        QStringLiteral("<daemon|login|logout|status|check>"));

    if (!parser.parse(filteredArgs)) {
        return failPrepare(parser.errorText(), parser.helpText());
    }

    if (parser.isSet(helpOpt)) {
        writeStdoutLine(parser.helpText().trimmed());
        m_exitEarly = true;
        return 0;
    }

    if (parser.isSet(versionOpt)) {
        writeStdoutLine(QStringLiteral("%1 %2")
                            .arg(QCoreApplication::applicationName(),
                                 QCoreApplication::applicationVersion()));
        m_exitEarly = true;
        return 0;
    }

    const QStringList positional = parser.positionalArguments();
    if (positional.size() != 1) {
        return failPrepare(
            QStringLiteral("错误：必须指定唯一子命令（daemon、login、logout、status 或 check）"),
            parser.helpText());
    }

    m_command = parseCommand(positional.constFirst());
    if (m_command == Command::None) {
        return failPrepare(
            QStringLiteral("错误：未知子命令 \"%1\"").arg(positional.constFirst()),
            parser.helpText());
    }

    m_explicitConfigPath = parser.value(configOpt);
    m_forceAutoLogin = parser.isSet(forceAutoLoginOpt);
    m_json = parser.isSet(jsonOpt);
    m_noNotify = parser.isSet(noNotifyOpt);

    if (m_forceAutoLogin && m_command != Command::Daemon) {
        return failPrepare(QStringLiteral("错误：--force-auto-login 仅适用于 daemon 子命令"));
    }
    if (m_json && m_command == Command::Daemon) {
        return failPrepare(QStringLiteral("错误：--json 不适用于 daemon 子命令"));
    }

    return 0;
}

int CliApp::loadAndValidateConfig() {
    bool ok = false;
    QString errMsg;
    m_config = Config::loadFromPath(m_explicitConfigPath,
                                    &ok,
                                    &errMsg,
                                    &m_resolvedConfigPath,
                                    /*backupOnCorrupt=*/false);
    if (!ok) {
        return failPrepare(QStringLiteral("错误：加载配置失败：%1").arg(errMsg));
    }

    m_config.applyEnvOverrides();

    if (m_command == Command::Login
        && (m_config.username.trimmed().isEmpty() || m_config.password.isEmpty())) {
        return failPrepare(
            QStringLiteral("错误：缺少用户名或密码，请检查配置文件或 CAMPUSNET_USERNAME/CAMPUSNET_PASSWORD 环境变量"));
    }

    if (m_command == Command::Logout && m_config.username.trimmed().isEmpty()) {
        return failPrepare(
            QStringLiteral("错误：缺少用户名，请检查配置文件或 CAMPUSNET_USERNAME 环境变量"));
    }

    return 0;
}

int CliApp::acquireDaemonLockIfNeeded() {
    if (m_command != Command::Daemon) {
        return 0;
    }

    const QString lockKey = QStringLiteral("%1-%2-daemon")
                                .arg(QString::fromUtf8(AppInfo::Author),
                                     QString::fromUtf8(AppInfo::Name));
    m_singleInstance = new SingleInstance(lockKey, this);
    if (!m_singleInstance->tryLock()) {
        return failPrepare(QStringLiteral("错误：已有 campusnetlogin-cli daemon 实例正在运行"));
    }

    return 0;
}

int CliApp::prepare(const QStringList &arguments) {
    const QStringList filteredArgs = preScanLogFileOption(
        arguments, m_logFileEnabled, m_logFileOptionPath);

    if (const int rc = parseArguments(filteredArgs); rc != 0 || m_exitEarly) {
        return rc;
    }

    if (const int rc = loadAndValidateConfig(); rc != 0) {
        return rc;
    }

    if (const int rc = acquireDaemonLockIfNeeded(); rc != 0) {
        return rc;
    }

    if (m_notifier) {
        m_notifier->setEnabled(!m_noNotify);
    }

    return 0;
}

void CliApp::start() {
    if (m_exitEarly || m_finished) {
        return;
    }

    m_client = new SrunClient(this);
    m_client->setEchoToDebug(false);
    m_client->setLogSensitive(m_config.logSensitive);
    m_client->setBaseUrl(m_config.baseUrlOverride);

    connect(m_client, &SrunClient::logMessage,
            this, &CliApp::writeLog);

    switch (m_command) {
    case Command::Daemon:
        runDaemon();
        break;
    case Command::Login:
        runLogin();
        break;
    case Command::Logout:
        runLogout();
        break;
    case Command::Status:
        runStatus();
        break;
    case Command::Check:
        runCheck();
        break;
    case Command::None:
        finishCommand(1);
        break;
    }
}

void CliApp::runDaemon() {
    m_controller = new AutoLoginController(
        m_client, AutoLoginController::Policy::DaemonBackoff, this);
    syncCredentialsToController();
    m_controller->setAutoLoginEnabled(m_config.autoLogin || m_forceAutoLogin);

    connect(m_controller, &AutoLoginController::logMessage,
            this, &CliApp::writeLog);

    connect(m_controller, &AutoLoginController::loginSucceeded,
            this, [this](const QJsonObject &) {
                if (m_notifier) {
                    m_notifier->notify(
                        QStringLiteral("登录成功"),
                        QStringLiteral("已连接到校园网"),
                        1);
                }
            });

    connect(m_controller, &AutoLoginController::loginFailed,
            this, [this](const QString &msg,
                         bool wasAuto,
                         bool isE2901,
                         bool circuitBroken,
                         bool shouldNotify) {
                Q_UNUSED(wasAuto)
                if (!m_notifier || !m_notifier->isEnabled()) {
                    return;
                }
                if (isE2901 || circuitBroken) {
                    m_notifier->notify(
                        QStringLiteral("校园网凭据错误 (E2901)"),
                        QStringLiteral("用户名或密码错误，自动登录已暂停，请更新配置后重载"),
                        2);
                } else if (shouldNotify) {
                    m_notifier->notify(
                        QStringLiteral("自动登录失败"),
                        redactText(msg),
                        1);
                }
            });

    connect(m_controller, &AutoLoginController::logoutSucceeded,
            this, [this](const QJsonObject &) {
                if (m_notifier) {
                    m_notifier->notify(
                        QStringLiteral("已注销"),
                        QStringLiteral("已断开校园网连接"),
                        1);
                }
            });

    connect(m_controller, &AutoLoginController::logoutFailed,
            this, [this](const QString &msg, const QJsonObject &) {
                if (m_notifier) {
                    m_notifier->notify(
                        QStringLiteral("注销失败"),
                        redactText(msg),
                        1);
                }
            });

    m_signalHandler = new UnixSignalHandler(this);
    if (m_signalHandler->isValid()) {
        connect(m_signalHandler, &UnixSignalHandler::sigTermRequested,
                this, &CliApp::onSigTermOrInt);
        connect(m_signalHandler, &UnixSignalHandler::sigIntRequested,
                this, &CliApp::onSigTermOrInt);
        connect(m_signalHandler, &UnixSignalHandler::sigHupRequested,
                this, &CliApp::onSigHup);
    } else {
        writeLog(QStringLiteral("WARN"),
                 QStringLiteral("Unix 信号处理器初始化失败"));
    }

    writeLog(QStringLiteral("INFO"),
             QStringLiteral("campusnetlogin-cli daemon 已启动（配置：%1，自动登录：%2）")
                 .arg(m_resolvedConfigPath,
                      (m_config.autoLogin || m_forceAutoLogin)
                          ? QStringLiteral("开启")
                          : QStringLiteral("关闭")));

    m_client->startPolling(m_config.pollTimerIntervalMs);
}

void CliApp::runLogin() {
    connect(m_client, &SrunClient::loginSucceeded,
            this, [this](const QJsonObject &info) {
                if (m_notifier) {
                    m_notifier->notify(
                        QStringLiteral("登录成功"),
                        QStringLiteral("已连接到校园网"),
                        1);
                    m_notifier->flushPending(1000);
                }
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("success"), true);
                    out.insert(QStringLiteral("online"), true);
                    out.insert(QStringLiteral("info"), info);
                    writeJsonOutput(out);
                } else {
                    writeStdoutLine(QStringLiteral("登录成功"));
                }
                finishCommand(0);
            });

    connect(m_client, &SrunClient::loginFailed,
            this, [this](const QString &msg, const QJsonObject &raw) {
                const bool isE2901 = SrunClient::isCredentialError(msg, raw);
                const QString safeMsg = redactText(msg);
                if (m_notifier) {
                    if (isE2901) {
                        m_notifier->notify(
                            QStringLiteral("校园网凭据错误 (E2901)"),
                            QStringLiteral("用户名或密码错误，请检查配置"),
                            2);
                    } else {
                        m_notifier->notify(
                            QStringLiteral("登录失败"),
                            safeMsg,
                            1);
                    }
                    m_notifier->flushPending(1000);
                }
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("success"), false);
                    out.insert(QStringLiteral("credential_error"), isE2901);
                    out.insert(QStringLiteral("error"), safeMsg);
                    writeJsonOutput(out);
                } else {
                    writeStderrLine(QStringLiteral("登录失败: %1").arg(safeMsg));
                }
                finishCommand(isE2901 ? 4 : 3);
            });

    m_client->login(m_config.username, m_config.password, m_config.acId, m_config.domain);
}

void CliApp::runLogout() {
    connect(m_client, &SrunClient::logoutSucceeded,
            this, [this](const QJsonObject &) {
                if (m_notifier) {
                    m_notifier->notify(
                        QStringLiteral("已注销"),
                        QStringLiteral("已断开校园网连接"),
                        1);
                    m_notifier->flushPending(1000);
                }
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("success"), true);
                    out.insert(QStringLiteral("online"), false);
                    writeJsonOutput(out);
                } else {
                    writeStdoutLine(QStringLiteral("注销成功"));
                }
                finishCommand(0);
            });

    connect(m_client, &SrunClient::logoutFailed,
            this, [this](const QString &msg, const QJsonObject &) {
                const QString safeMsg = redactText(msg);
                if (m_notifier) {
                    m_notifier->notify(
                        QStringLiteral("注销失败"),
                        safeMsg,
                        1);
                    m_notifier->flushPending(1000);
                }
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("success"), false);
                    out.insert(QStringLiteral("error"), safeMsg);
                    writeJsonOutput(out);
                } else {
                    writeStderrLine(QStringLiteral("注销失败: %1").arg(safeMsg));
                }
                finishCommand(3);
            });

    m_client->logout(m_config.username, m_config.acId, m_config.domain);
}

void CliApp::runStatus() {
    connect(m_client, &SrunClient::onlineStatusRefreshed,
            this, [this](bool online, const QJsonObject &info) {
                if (online) {
                    if (m_json) {
                        QJsonObject out;
                        out.insert(QStringLiteral("online"), true);
                        out.insert(QStringLiteral("user_name"),
                                   info.value(QStringLiteral("user_name")).toString());
                        out.insert(QStringLiteral("domain"),
                                   info.value(QStringLiteral("domain")).toString());
                        out.insert(QStringLiteral("online_ip"),
                                   info.value(QStringLiteral("online_ip")).toString());
                        out.insert(QStringLiteral("user_mac"),
                                   info.value(QStringLiteral("user_mac")).toString());
                        out.insert(QStringLiteral("products_name"),
                                   info.value(QStringLiteral("products_name")).toString());
                        out.insert(QStringLiteral("billing_name"),
                                   info.value(QStringLiteral("billing_name")).toString());
                        out.insert(QStringLiteral("sum_bytes"),
                                   info.value(QStringLiteral("sum_bytes")).toVariant().toLongLong());
                        out.insert(QStringLiteral("sum_seconds"),
                                   info.value(QStringLiteral("sum_seconds")).toVariant().toLongLong());
                        out.insert(QStringLiteral("user_balance"),
                                   info.value(QStringLiteral("user_balance")).toVariant().toDouble());
                        out.insert(QStringLiteral("online_device_total"),
                                   info.value(QStringLiteral("online_device_total")).toVariant().toInt());
                        out.insert(QStringLiteral("raw"), info);
                        writeJsonOutput(out);
                    } else {
                        const QString user = info.value(QStringLiteral("user_name")).toString();
                        const QString ip = info.value(QStringLiteral("online_ip")).toString();
                        const QString product = info.value(QStringLiteral("products_name")).toString();
                        writeStdoutLine(
                            QStringLiteral("状态: 在线 (user=%1, ip=%2, product=%3)")
                                .arg(user, ip, product));
                    }
                    finishCommand(0);
                } else {
                    if (m_json) {
                        QJsonObject out;
                        out.insert(QStringLiteral("online"), false);
                        out.insert(QStringLiteral("error"), QStringLiteral("not_online_error"));
                        writeJsonOutput(out);
                    } else {
                        writeStdoutLine(QStringLiteral("状态: 离线 (not_online_error)"));
                    }
                    finishCommand(2);
                }
            });

    connect(m_client, &SrunClient::onlineQueryFailed,
            this, [this](const QString &errorMessage) {
                // queryOnline(false) 在 not_online_error 时会先发 onlineQueryFailed("not_online_error")，
                // 再发 onlineStatusRefreshed(false, {})；这里让后者统一按离线码 2 退出。
                if (errorMessage == QLatin1String("not_online_error")) {
                    return;
                }
                const QString safeErr = redactText(errorMessage);
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("online"), false);
                    out.insert(QStringLiteral("error"), safeErr);
                    writeJsonOutput(out);
                } else {
                    writeStderrLine(QStringLiteral("状态查询失败: %1").arg(safeErr));
                }
                finishCommand(3);
            });

    m_client->queryOnline(false);
}

void CliApp::runCheck() {
    connect(m_client, &SrunClient::internetReachable,
            this, [this] {
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("reachable"), true);
                    out.insert(QStringLiteral("captive_portal"), false);
                    out.insert(QStringLiteral("base_url"), m_client->baseUrl());
                    writeJsonOutput(out);
                } else {
                    writeStdoutLine(QStringLiteral("外网连通: 可达"));
                }
                finishCommand(0);
            });

    connect(m_client, &SrunClient::captivePortalDetected,
            this, [this](const QString &newBaseUrl) {
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("reachable"), false);
                    out.insert(QStringLiteral("captive_portal"), true);
                    out.insert(QStringLiteral("base_url"), newBaseUrl);
                    writeJsonOutput(out);
                } else {
                    writeStdoutLine(
                        QStringLiteral("外网连通: 检测到强制门户 (%1)").arg(newBaseUrl));
                }
                finishCommand(2);
            });

    connect(m_client, &SrunClient::internetUnreachable,
            this, [this](const QString &reason) {
                const QString safeReason = redactText(reason);
                if (m_json) {
                    QJsonObject out;
                    out.insert(QStringLiteral("reachable"), false);
                    out.insert(QStringLiteral("captive_portal"), false);
                    out.insert(QStringLiteral("reason"), safeReason);
                    out.insert(QStringLiteral("base_url"), m_client->baseUrl());
                    writeJsonOutput(out);
                } else {
                    writeStdoutLine(QStringLiteral("外网连通: 不可达 (%1)").arg(safeReason));
                }
                finishCommand(2);
            });

    m_client->checkInternet();
}

void CliApp::onSigTermOrInt() {
    writeLog(QStringLiteral("INFO"), QStringLiteral("收到退出信号，正在停止守护进程..."));
    if (m_controller) {
        m_controller->stopPostLoginCheck();
    }
    if (m_client) {
        m_client->reset();
    }
    finishCommand(0);
}

void CliApp::onSigHup() {
    writeLog(QStringLiteral("INFO"), QStringLiteral("收到 SIGHUP，重新加载配置..."));
    reloadDaemonConfig();
}

void CliApp::reloadDaemonConfig() {
    bool ok = false;
    QString errMsg;
    QString reloadedPath;
    Config reloaded = Config::loadFromPath(m_explicitConfigPath,
                                           &ok,
                                           &errMsg,
                                           &reloadedPath,
                                           /*backupOnCorrupt=*/false);
    if (!ok) {
        writeLog(QStringLiteral("ERROR"),
                 QStringLiteral("重载配置失败，保留当前有效配置：%1").arg(errMsg));
        return;
    }

    reloaded.applyEnvOverrides();
    m_config = reloaded;
    m_resolvedConfigPath = reloadedPath;

    m_client->setBaseUrl(m_config.baseUrlOverride);
    m_client->setLogSensitive(m_config.logSensitive);
    if (m_controller) {
        syncCredentialsToController();
        m_controller->setAutoLoginEnabled(m_config.autoLogin || m_forceAutoLogin);
        m_controller->resetCircuitBreaker();
    }
    m_client->applyPollingIntervalAndRestart(m_config.pollTimerIntervalMs);

    if (m_controller && m_controller->onlineState() != OnlineState::Busy) {
        m_client->queryOnline(true);
    }

    writeLog(QStringLiteral("INFO"),
             QStringLiteral("配置重载成功（配置：%1，自动登录：%2）")
                 .arg(m_resolvedConfigPath,
                      (m_config.autoLogin || m_forceAutoLogin)
                          ? QStringLiteral("开启")
                          : QStringLiteral("关闭")));
}

void CliApp::syncCredentialsToController() {
    if (!m_controller) {
        return;
    }
    AutoLoginController::Credentials creds;
    creds.username = m_config.username;
    creds.password = m_config.password;
    creds.acId = m_config.acId;
    creds.domain = m_config.domain;
    m_controller->setCredentials(creds);
}

void CliApp::writeLog(const QString &level, const QString &message) {
    const QString safe = redactText(message);
    const QString ts = QDateTime::currentDateTime()
                           .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    const QString fileLine = QStringLiteral("[%1] [%2] %3\n").arg(ts, level, safe);

    if (m_logFileEnabled) {
        ensureLogFileForToday();
        if (m_logFile.isOpen()) {
            m_logFile.write(fileLine.toUtf8());
            m_logFile.flush();
        }
    }

    const QString consoleLine = QStringLiteral("[%1] [%2] %3").arg(ts, level, safe);
    if (m_json || level == QLatin1String("ERROR") || level == QLatin1String("WARN")) {
        writeStderrLine(consoleLine);
    } else {
        writeStdoutLine(consoleLine);
    }
}

void CliApp::ensureLogFileForToday() {
    const QDate today = QDate::currentDate();
    if (m_logFile.isOpen() && m_logFileDate == today) {
        return;
    }
    if (m_logFile.isOpen()) {
        m_logFile.close();
    }

    const QString fullPath = computeDailyLogFilePath(today);
    const QString dirPath = QFileInfo(fullPath).absolutePath();
    if (!QDir().mkpath(dirPath)) {
        writeStderrLine(QStringLiteral("[WARN] 无法创建日志目录: %1").arg(dirPath));
        return;
    }

    m_logFile.setFileName(fullPath);
    if (!m_logFile.open(QIODevice::Append | QIODevice::Text)) {
        writeStderrLine(QStringLiteral("[WARN] 无法打开日志文件: %1 (%2)")
                            .arg(fullPath, m_logFile.errorString()));
        return;
    }

    m_logFileDate = today;
}

QString CliApp::computeDailyLogFilePath(const QDate &date) const {
    const QString dateTag = date.toString(QStringLiteral("yyyyMMdd"));
    const QString trimmed = m_logFileOptionPath.trimmed();

    if (trimmed.isEmpty()) {
        const QString baseDir = m_resolvedConfigPath.isEmpty()
                                    ? Config::appDataDir()
                                    : QFileInfo(m_resolvedConfigPath).absolutePath();
        return QStringLiteral("%1/logs/campus-netlogin-cli-%2.log").arg(baseDir, dateTag);
    }

    const QFileInfo fi(trimmed);
    if (trimmed.endsWith(QLatin1Char('/'))
        || trimmed.endsWith(QLatin1Char('\\'))
        || fi.isDir()) {
        const QString cleanDir = QDir::cleanPath(trimmed);
        return QStringLiteral("%1/campus-netlogin-cli-%2.log").arg(cleanDir, dateTag);
    }

    const QString dir = fi.absolutePath();
    const QString baseName = fi.completeBaseName();
    const QString suffix = fi.suffix();
    if (suffix.isEmpty()) {
        return QStringLiteral("%1/%2-%3.log").arg(dir, baseName, dateTag);
    }
    return QStringLiteral("%1/%2-%3.%4").arg(dir, baseName, dateTag, suffix);
}

QString CliApp::redactText(const QString &text) const {
    return m_config.logSensitive ? text : SrunHttpUtils::redactSecrets(text);
}

void CliApp::writeJsonOutput(const QJsonObject &obj) const {
    const QByteArray jsonBytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    writeStdoutLine(QString::fromUtf8(jsonBytes));
}

void CliApp::finishCommand(int exitCode) {
    if (m_finished) {
        return;
    }
    m_finished = true;
    QCoreApplication::exit(exitCode);
}
