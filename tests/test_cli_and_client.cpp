#include <QtTest>

#include "net/SrunClient.h"
#include "util/SingleInstance.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>

#ifdef Q_OS_UNIX
#include <signal.h>
#endif

#ifndef CAMPUSNET_CLI_BIN
#define CAMPUSNET_CLI_BIN ""
#endif

namespace {

class MockSrunServer : public QObject {
    Q_OBJECT

public:
    enum class StatusMode {
        Online,
        NotOnline,
        InvalidJson,
        Http500,
    };

    enum class LoginMode {
        Success,
        E2901,
        PortalError,
    };

    struct RecordedRequest {
        QString path;
        QUrlQuery query;
    };

    explicit MockSrunServer(QObject *parent = nullptr)
        : QObject(parent)
        , m_server(new QTcpServer(this)) {
        connect(m_server, &QTcpServer::newConnection,
                this, &MockSrunServer::onNewConnection);
    }

    bool start() {
        return m_server->listen(QHostAddress::LocalHost, 0);
    }

    QString baseUrl() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort());
    }

    void setStatusMode(StatusMode mode) { m_statusMode = mode; }
    void setLoginMode(LoginMode mode) { m_loginMode = mode; }
    void setChallengeIpMismatchOnce(bool enabled) { m_ipMismatchOnce = enabled; }
    void setToken(const QString &token) { m_token = token; }
    void setOnlineUser(const QString &user) { m_onlineUser = user; }

    QList<RecordedRequest> requests() const { return m_requests; }
    void clearRequests() { m_requests.clear(); }

    int countRequests(const QString &path) const {
        int n = 0;
        for (const auto &r : m_requests) {
            if (r.path == path) {
                ++n;
            }
        }
        return n;
    }

private slots:
    void onNewConnection() {
        while (QTcpSocket *sock = m_server->nextPendingConnection()) {
            connect(sock, &QTcpSocket::readyRead, this, [this, sock] {
                m_buffers[sock].append(sock->readAll());
                const QByteArray &buf = m_buffers[sock];
                const int headerEnd = buf.indexOf("\r\n\r\n");
                if (headerEnd < 0) {
                    return;
                }

                const QByteArray headerBlock = buf.left(headerEnd);
                const QList<QByteArray> lines = headerBlock.split('\n');
                if (lines.isEmpty()) {
                    sendResponse(sock, 400, "Bad Request", QByteArray("{}"));
                    return;
                }

                const QList<QByteArray> parts = lines.first().trimmed().split(' ');
                if (parts.size() < 2) {
                    sendResponse(sock, 400, "Bad Request", QByteArray("{}"));
                    return;
                }

                const QUrl reqUrl(QString::fromUtf8(parts.at(1)));
                const QString path = reqUrl.path();
                const QUrlQuery query(reqUrl);
                m_requests.append({path, query});

                handleRequest(sock, path, query);
            });

            connect(sock, &QTcpSocket::disconnected, this, [this, sock] {
                m_buffers.remove(sock);
                sock->deleteLater();
            });
        }
    }

private:
    void handleRequest(QTcpSocket *sock, const QString &path, const QUrlQuery &query) {
        if (path == QLatin1String("/cgi-bin/rad_user_info")) {
            switch (m_statusMode) {
            case StatusMode::Online: {
                QJsonObject obj;
                obj.insert(QStringLiteral("error"), QStringLiteral("ok"));
                obj.insert(QStringLiteral("user_name"), m_onlineUser);
                obj.insert(QStringLiteral("domain"), QStringLiteral("@stu"));
                obj.insert(QStringLiteral("online_ip"), QStringLiteral("10.10.20.30"));
                obj.insert(QStringLiteral("user_mac"), QStringLiteral("aa:bb:cc:dd:ee:ff"));
                obj.insert(QStringLiteral("products_name"), QStringLiteral("CampusNet"));
                obj.insert(QStringLiteral("billing_name"), QStringLiteral("Monthly"));
                obj.insert(QStringLiteral("sum_bytes"), 1234567);
                obj.insert(QStringLiteral("sum_seconds"), 3600);
                obj.insert(QStringLiteral("user_balance"), 50.5);
                obj.insert(QStringLiteral("online_device_total"), 1);
                sendJson(sock, obj);
                return;
            }
            case StatusMode::NotOnline: {
                QJsonObject obj;
                obj.insert(QStringLiteral("error"), QStringLiteral("not_online_error"));
                sendJson(sock, obj);
                return;
            }
            case StatusMode::InvalidJson:
                sendResponse(sock, 200, "OK", QByteArray("{invalid_json"));
                return;
            case StatusMode::Http500:
                sendResponse(sock, 500, "Internal Server Error",
                             QByteArray(R"({"error":"server_down","error_msg":"portal unavailable"})"));
                return;
            }
        }

        if (path == QLatin1String("/cgi-bin/get_challenge")) {
            QJsonObject obj;
            obj.insert(QStringLiteral("error"), QStringLiteral("ok"));
            obj.insert(QStringLiteral("challenge"), m_token);
            const QString reqIp = query.queryItemValue(QStringLiteral("ip"));
            if (m_ipMismatchOnce && reqIp != QLatin1String("10.10.20.30")) {
                obj.insert(QStringLiteral("client_ip"), QStringLiteral("10.10.20.30"));
            } else {
                obj.insert(QStringLiteral("client_ip"),
                           reqIp.isEmpty() ? QStringLiteral("10.10.20.30") : reqIp);
            }
            sendJson(sock, obj);
            return;
        }

        if (path == QLatin1String("/cgi-bin/srun_portal")) {
            const QString action = query.queryItemValue(QStringLiteral("action"));
            if (action == QLatin1String("login")) {
                if (!query.queryItemValue(QStringLiteral("username")).isEmpty()) {
                    m_onlineUser = query.queryItemValue(QStringLiteral("username"));
                }
                switch (m_loginMode) {
                case LoginMode::Success: {
                    m_statusMode = StatusMode::Online;
                    QJsonObject obj;
                    obj.insert(QStringLiteral("error"), QStringLiteral("ok"));
                    obj.insert(QStringLiteral("suc_msg"), QStringLiteral("login_ok"));
                    sendJson(sock, obj);
                    return;
                }
                case LoginMode::E2901: {
                    QJsonObject obj;
                    obj.insert(QStringLiteral("error"), QStringLiteral("E2901"));
                    obj.insert(QStringLiteral("error_msg"),
                               QStringLiteral("E2901: User not found or password error"));
                    sendJson(sock, obj);
                    return;
                }
                case LoginMode::PortalError: {
                    QJsonObject obj;
                    obj.insert(QStringLiteral("error"), QStringLiteral("login_error"));
                    obj.insert(QStringLiteral("error_msg"),
                               QStringLiteral("E2616: Arrears or quota exceeded"));
                    sendJson(sock, obj);
                    return;
                }
                }
            }

            if (action == QLatin1String("logout")) {
                m_statusMode = StatusMode::NotOnline;
                QJsonObject obj;
                obj.insert(QStringLiteral("error"), QStringLiteral("ok"));
                sendJson(sock, obj);
                return;
            }
        }

        sendResponse(sock, 404, "Not Found", QByteArray(R"({"error":"not_found"})"));
    }

    void sendJson(QTcpSocket *sock, const QJsonObject &obj) {
        const QByteArray body = QJsonDocument(obj).toJson(QJsonDocument::Compact);
        sendResponse(sock, 200, "OK", body);
    }

    void sendResponse(QTcpSocket *sock,
                      int code,
                      const char *reason,
                      const QByteArray &body) {
        const QByteArray header = QStringLiteral(
            "HTTP/1.1 %1 %2\r\n"
            "Content-Type: application/json; charset=utf-8\r\n"
            "Content-Length: %3\r\n"
            "Connection: close\r\n\r\n")
            .arg(code)
            .arg(QLatin1String(reason))
            .arg(body.size())
            .toUtf8();
        sock->write(header);
        sock->write(body);
        sock->flush();
        sock->disconnectFromHost();
    }

    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QList<RecordedRequest> m_requests;
    StatusMode m_statusMode = StatusMode::NotOnline;
    LoginMode m_loginMode = LoginMode::Success;
    bool m_ipMismatchOnce = false;
    QString m_token = QStringLiteral("mock_challenge_token_secret_987654");
    QString m_onlineUser = QStringLiteral("alice@stu");
};

QString writeConfigFile(const QString &path, const QJsonObject &root) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {};
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
    return path;
}

QJsonObject makeConfigJson(const QString &baseUrl,
                           const QString &user = QStringLiteral("alice"),
                           const QString &pass = QStringLiteral("SuperSecretPass123"),
                           bool autoLogin = true,
                           int pollMs = 10000) {
    QJsonObject auth;
    auth.insert(QStringLiteral("username"), user);
    auth.insert(QStringLiteral("password"), pass);
    auth.insert(QStringLiteral("acId"), QStringLiteral("1"));
    auth.insert(QStringLiteral("domain"), QStringLiteral("@stu"));
    auth.insert(QStringLiteral("baseUrlOverride"), baseUrl);

    QJsonObject autoCfg;
    autoCfg.insert(QStringLiteral("autoLogin"), autoLogin);
    autoCfg.insert(QStringLiteral("pollTimerIntervalMs"), pollMs);

    QJsonObject root;
    root.insert(QStringLiteral("auth"), auth);
    root.insert(QStringLiteral("auto"), autoCfg);
    return root;
}

bool waitForProcessPumpingEvents(QProcess &proc, int timeoutMs = 15000) {
    if (proc.state() == QProcess::NotRunning) {
        return true;
    }
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&proc, &QProcess::finished, &loop, &QEventLoop::quit);
    QObject::connect(&proc, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    if (proc.state() != QProcess::NotRunning) {
        loop.exec();
    }
    return proc.state() == QProcess::NotRunning;
}

struct ProcessGuard {
    QProcess &proc;
    ~ProcessGuard() {
        if (proc.state() != QProcess::NotRunning) {
            proc.kill();
            proc.waitForFinished(2000);
        }
    }
};

} // namespace

class TestCliAndClient : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void srunClient_queryAndLoginLogoutAndCancel();
    void srunClient_loginE2901();

    void cli_helpVersionAndArgValidation();
    void cli_statusJsonExitCodes();
    void cli_loginLogoutAndEnvOverridesAndRedaction();
    void cli_logFileDoesNotSwallowDaemon();
    void cli_daemonSingleInstanceAndAutoLoginAndSignals();

private:
    QString m_cliBin;
};

void TestCliAndClient::initTestCase() {
    m_cliBin = QString::fromUtf8(CAMPUSNET_CLI_BIN);
    QVERIFY2(!m_cliBin.isEmpty(), "CAMPUSNET_CLI_BIN was not configured");
    QVERIFY2(QFileInfo::exists(m_cliBin), qPrintable(QStringLiteral("CLI binary missing: ") + m_cliBin));
}

void TestCliAndClient::srunClient_queryAndLoginLogoutAndCancel() {
    MockSrunServer server;
    QVERIFY(server.start());
    server.setStatusMode(MockSrunServer::StatusMode::NotOnline);
    server.setLoginMode(MockSrunServer::LoginMode::Success);
    server.setChallengeIpMismatchOnce(true);

    SrunClient client;
    client.setEchoToDebug(false);
    client.setLogSensitive(false);
    client.setBaseUrl(server.baseUrl());

    QStringList logs;
    connect(&client, &SrunClient::logMessage, this, [&logs](const QString &lvl, const QString &msg) {
        logs.append(lvl + QStringLiteral(": ") + msg);
    });

    // 1. queryOnline offline
    QSignalSpy statusSpy(&client, &SrunClient::onlineStatusRefreshed);
    client.queryOnline(false);
    QTRY_COMPARE_WITH_TIMEOUT(statusSpy.count(), 1, 5000);
    QCOMPARE(statusSpy.at(0).at(0).toBool(), false);

    // 2. login (with IP mismatch re-challenge + verify poll)
    QSignalSpy loginOkSpy(&client, &SrunClient::loginSucceeded);
    client.login(QStringLiteral("alice"),
                 QStringLiteral("SuperSecretPass123"),
                 QStringLiteral("1"),
                 QStringLiteral("@stu"));
    QTRY_COMPARE_WITH_TIMEOUT(loginOkSpy.count(), 1, 10000);
    QVERIFY(server.countRequests(QStringLiteral("/cgi-bin/get_challenge")) >= 2);
    QCOMPARE(server.countRequests(QStringLiteral("/cgi-bin/srun_portal")), 1);

    const QString joinedLogs = logs.join(QLatin1Char('\n'));
    QVERIFY(!joinedLogs.contains(QStringLiteral("SuperSecretPass123")));
    QVERIFY(!joinedLogs.contains(QStringLiteral("mock_challenge_token_secret_987654")));

    // 3. logout
    QSignalSpy logoutOkSpy(&client, &SrunClient::logoutSucceeded);
    client.logout(QStringLiteral("alice"), QStringLiteral("1"), QStringLiteral("@stu"));
    QTRY_COMPARE_WITH_TIMEOUT(logoutOkSpy.count(), 1, 10000);

    // 4. cancel during login
    QSignalSpy cancelSpy(&client, &SrunClient::operationCancelled);
    client.login(QStringLiteral("alice"),
                 QStringLiteral("SuperSecretPass123"),
                 QStringLiteral("1"),
                 QStringLiteral("@stu"));
    client.cancel();
    QCOMPARE(cancelSpy.count(), 1);
}

void TestCliAndClient::srunClient_loginE2901() {
    MockSrunServer server;
    QVERIFY(server.start());
    server.setLoginMode(MockSrunServer::LoginMode::E2901);

    SrunClient client;
    client.setEchoToDebug(false);
    client.setBaseUrl(server.baseUrl());

    QSignalSpy failSpy(&client, &SrunClient::loginFailed);
    client.login(QStringLiteral("alice"),
                 QStringLiteral("WrongPass"),
                 QStringLiteral("1"),
                 QStringLiteral("@stu"));
    QTRY_COMPARE_WITH_TIMEOUT(failSpy.count(), 1, 5000);
    const QString msg = failSpy.at(0).at(0).toString();
    const QJsonObject raw = failSpy.at(0).at(1).toJsonObject();
    QVERIFY(SrunClient::isCredentialError(msg, raw));
}

void TestCliAndClient::cli_helpVersionAndArgValidation() {
    auto runSync = [this](const QStringList &args) {
        QProcess p;
        p.start(m_cliBin, args);
        const bool finished = p.waitForFinished(5000);
        return std::tuple<bool, int, QByteArray, QByteArray>{
            finished, p.exitCode(), p.readAllStandardOutput(), p.readAllStandardError()};
    };

    {
        auto [ok, code, out, err] = runSync({QStringLiteral("--help")});
        QVERIFY(ok);
        QCOMPARE(code, 0);
        QVERIFY(out.contains("daemon"));
        QVERIFY(out.contains("status"));
        QVERIFY(!out.contains("--password"));
    }
    {
        auto [ok, code, out, err] = runSync({QStringLiteral("--version")});
        QVERIFY(ok);
        QCOMPARE(code, 0);
        QVERIFY(out.contains("CampusNetLogin"));
    }
    {
        auto [ok, code, out, err] = runSync({QStringLiteral("--password"), QStringLiteral("secret"), QStringLiteral("login")});
        QVERIFY(ok);
        QCOMPARE(code, 1);
    }
    {
        auto [ok, code, out, err] = runSync({QStringLiteral("-p"), QStringLiteral("secret"), QStringLiteral("login")});
        QVERIFY(ok);
        QCOMPARE(code, 1);
    }
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString missing = dir.filePath(QStringLiteral("does_not_exist.json"));
        auto [ok, code, out, err] = runSync({QStringLiteral("--config"), missing, QStringLiteral("status")});
        QVERIFY(ok);
        QCOMPARE(code, 1);
    }
}

void TestCliAndClient::cli_statusJsonExitCodes() {
    MockSrunServer server;
    QVERIFY(server.start());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgPath = writeConfigFile(
        dir.filePath(QStringLiteral("config.json")),
        makeConfigJson(server.baseUrl()));
    QVERIFY(!cfgPath.isEmpty());

    auto runStatus = [&](MockSrunServer::StatusMode mode, const QString &overrideBaseUrl = QString()) {
        server.setStatusMode(mode);
        QProcess p;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        if (!overrideBaseUrl.isEmpty()) {
            env.insert(QStringLiteral("CAMPUSNET_BASE_URL"), overrideBaseUrl);
        }
        p.setProcessEnvironment(env);
        p.start(m_cliBin, {QStringLiteral("--no-notify"),
                           QStringLiteral("--config"), cfgPath,
                           QStringLiteral("status"), QStringLiteral("--json")});
        const bool ok = waitForProcessPumpingEvents(p, 10000);
        return std::tuple<bool, int, QByteArray, QByteArray>{
            ok, p.exitCode(), p.readAllStandardOutput(), p.readAllStandardError()};
    };

    // 1. Online -> exit 0, valid JSON on stdout, no log lines polluting stdout
    {
        auto [ok, code, out, err] = runStatus(MockSrunServer::StatusMode::Online);
        QVERIFY(ok);
        QCOMPARE(code, 0);
        QJsonParseError parseErr;
        const QJsonDocument doc = QJsonDocument::fromJson(out.trimmed(), &parseErr);
        QCOMPARE(parseErr.error, QJsonParseError::NoError);
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value(QStringLiteral("online")).toBool(), true);
        QCOMPARE(doc.object().value(QStringLiteral("user_name")).toString(), QStringLiteral("alice@stu"));
        QVERIFY(!out.contains("[STEP]"));
        QVERIFY(!out.contains("[HTTP]"));
    }

    // 2. Offline (not_online_error) -> exit 2
    {
        auto [ok, code, out, err] = runStatus(MockSrunServer::StatusMode::NotOnline);
        QVERIFY(ok);
        QCOMPARE(code, 2);
        const QJsonDocument doc = QJsonDocument::fromJson(out.trimmed());
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value(QStringLiteral("online")).toBool(), false);
        QCOMPARE(doc.object().value(QStringLiteral("error")).toString(), QStringLiteral("not_online_error"));
    }

    // 3. Invalid JSON / portal error -> exit 3
    {
        auto [ok, code, out, err] = runStatus(MockSrunServer::StatusMode::InvalidJson);
        QVERIFY(ok);
        QCOMPARE(code, 3);
        const QJsonDocument doc = QJsonDocument::fromJson(out.trimmed());
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value(QStringLiteral("online")).toBool(), false);
    }

    // 4. Unreachable closed local port -> exit 3
    {
        QTcpServer closedPort;
        QVERIFY(closedPort.listen(QHostAddress::LocalHost, 0));
        const quint16 deadPort = closedPort.serverPort();
        closedPort.close();

        auto [ok, code, out, err] = runStatus(
            MockSrunServer::StatusMode::Online,
            QStringLiteral("http://127.0.0.1:%1").arg(deadPort));
        QVERIFY(ok);
        QCOMPARE(code, 3);
        const QJsonDocument doc = QJsonDocument::fromJson(out.trimmed());
        QVERIFY(doc.isObject());
        QCOMPARE(doc.object().value(QStringLiteral("online")).toBool(), false);
    }
}

void TestCliAndClient::cli_loginLogoutAndEnvOverridesAndRedaction() {
    MockSrunServer server;
    QVERIFY(server.start());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString logDir = dir.filePath(QStringLiteral("logs"));
    QVERIFY(QDir().mkpath(logDir));
    const QString cfgPath = dir.filePath(QStringLiteral("config.json"));
    QVERIFY(!writeConfigFile(
        cfgPath,
        makeConfigJson(QStringLiteral("http://127.0.0.1:1"),
                       QStringLiteral("disk_user"),
                       QStringLiteral("DiskSecretPass"),
                       true,
                       10000)).isEmpty());

    QFile origFile(cfgPath);
    QVERIFY(origFile.open(QIODevice::ReadOnly));
    const QByteArray origDiskBytes = origFile.readAll();
    origFile.close();

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("CAMPUSNET_USERNAME"), QStringLiteral("env_alice"));
    env.insert(QStringLiteral("CAMPUSNET_PASSWORD"), QStringLiteral("EnvSecretPass999"));
    env.insert(QStringLiteral("CAMPUSNET_DOMAIN"), QStringLiteral("@stu"));
    env.insert(QStringLiteral("CAMPUSNET_AC_ID"), QStringLiteral("2"));
    env.insert(QStringLiteral("CAMPUSNET_BASE_URL"), server.baseUrl());

    // 1. login success -> exit 0 + daily log created + secrets redacted
    {
        server.setStatusMode(MockSrunServer::StatusMode::NotOnline);
        server.setLoginMode(MockSrunServer::LoginMode::Success);
        QProcess p;
        p.setProcessEnvironment(env);
        p.start(m_cliBin, {QStringLiteral("--no-notify"),
                           QStringLiteral("--config"), cfgPath,
                           QStringLiteral("--log-file"), logDir,
                           QStringLiteral("login")});
        QVERIFY(waitForProcessPumpingEvents(p, 15000));
        QCOMPARE(p.exitCode(), 0);

        const QByteArray stdoutBytes = p.readAllStandardOutput();
        const QByteArray stderrBytes = p.readAllStandardError();

        const QString todayTag = QDate::currentDate().toString(QStringLiteral("yyyyMMdd"));
        const QString logFilePath = QStringLiteral("%1/campus-netlogin-cli-%2.log").arg(logDir, todayTag);
        QVERIFY2(QFile::exists(logFilePath), qPrintable(logFilePath));

        QFile logFile(logFilePath);
        QVERIFY(logFile.open(QIODevice::ReadOnly));
        const QByteArray logBytes = logFile.readAll();

        const QList<QByteArray> allOutputs = {stdoutBytes, stderrBytes, logBytes};
        for (const QByteArray &buf : allOutputs) {
            QVERIFY(!buf.contains("EnvSecretPass999"));
            QVERIFY(!buf.contains("mock_challenge_token_secret_987654"));
            // Check raw {SRBX1}<cipher> is redacted to {SRBX1}*** or %7BSRBX1%7D***
            QVERIFY(!buf.contains("password={MD5}"));
            QVERIFY(!buf.contains("hmd5=1") && !buf.contains("hmd5=a") && !buf.contains("hmd5=0"));
        }
        QVERIFY(logBytes.contains("password=***") || logBytes.contains("chksum=***"));
    }

    // 2. logout success -> exit 0
    {
        QProcess p;
        p.setProcessEnvironment(env);
        p.start(m_cliBin, {QStringLiteral("--no-notify"),
                           QStringLiteral("--config"), cfgPath,
                           QStringLiteral("logout")});
        QVERIFY(waitForProcessPumpingEvents(p, 15000));
        QCOMPARE(p.exitCode(), 0);
    }

    // 3. login E2901 -> exit 4
    {
        server.setLoginMode(MockSrunServer::LoginMode::E2901);
        QProcess p;
        p.setProcessEnvironment(env);
        p.start(m_cliBin, {QStringLiteral("--no-notify"),
                           QStringLiteral("--config"), cfgPath,
                           QStringLiteral("login")});
        QVERIFY(waitForProcessPumpingEvents(p, 15000));
        QCOMPARE(p.exitCode(), 4);
    }

    // 4. login portal error -> exit 3
    {
        server.setLoginMode(MockSrunServer::LoginMode::PortalError);
        QProcess p;
        p.setProcessEnvironment(env);
        p.start(m_cliBin, {QStringLiteral("--no-notify"),
                           QStringLiteral("--config"), cfgPath,
                           QStringLiteral("login")});
        QVERIFY(waitForProcessPumpingEvents(p, 15000));
        QCOMPARE(p.exitCode(), 3);
    }

    // Disk config.json must remain untouched
    QFile afterFile(cfgPath);
    QVERIFY(afterFile.open(QIODevice::ReadOnly));
    QCOMPARE(afterFile.readAll(), origDiskBytes);
}

void TestCliAndClient::cli_logFileDoesNotSwallowDaemon() {
    MockSrunServer server;
    QVERIFY(server.start());
    server.setStatusMode(MockSrunServer::StatusMode::NotOnline);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgPath = writeConfigFile(
        dir.filePath(QStringLiteral("config.json")),
        makeConfigJson(server.baseUrl(),
                       QStringLiteral("alice"),
                       QStringLiteral("secret"),
                       /*autoLogin=*/false,
                       10000));

    QProcess daemon;
    ProcessGuard daemonGuard{daemon};
    daemon.start(m_cliBin, {QStringLiteral("--no-notify"),
                            QStringLiteral("--config"), cfgPath,
                            QStringLiteral("--log-file"),
                            QStringLiteral("daemon")});
    QVERIFY(daemon.waitForStarted(5000));

    QByteArray outBuf;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        outBuf.append(daemon.readAllStandardOutput());
        return outBuf.contains("campusnetlogin-cli daemon")
               && server.countRequests(QStringLiteral("/cgi-bin/rad_user_info")) >= 1;
    }()), 5000);

#ifdef Q_OS_UNIX
    ::kill(static_cast<pid_t>(daemon.processId()), SIGTERM);
#else
    daemon.terminate();
#endif
    QVERIFY(waitForProcessPumpingEvents(daemon, 5000));
    QCOMPARE(daemon.exitStatus(), QProcess::NormalExit);
    QCOMPARE(daemon.exitCode(), 0);

    const QString todayTag = QDate::currentDate().toString(QStringLiteral("yyyyMMdd"));
    const QString defaultLogPath = dir.filePath(
        QStringLiteral("logs/campus-netlogin-cli-%1.log").arg(todayTag));
    QVERIFY2(QFile::exists(defaultLogPath), qPrintable(defaultLogPath));
}

void TestCliAndClient::cli_daemonSingleInstanceAndAutoLoginAndSignals() {
    MockSrunServer server1;
    MockSrunServer server2;
    QVERIFY(server1.start());
    QVERIFY(server2.start());
    server1.setStatusMode(MockSrunServer::StatusMode::NotOnline);
    server2.setStatusMode(MockSrunServer::StatusMode::Online);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgPath = writeConfigFile(
        dir.filePath(QStringLiteral("config.json")),
        makeConfigJson(server1.baseUrl(),
                       QStringLiteral("alice"),
                       QStringLiteral("secret"),
                       /*autoLogin=*/false,
                       10000));

    // Hold GUI SingleInstance lock ("Hz6826-CampusNetLogin") in this process;
    // daemon uses "Hz6826-CampusNetLogin-daemon" and MUST NOT collide.
    SingleInstance guiLock(QStringLiteral("Hz6826-CampusNetLogin"));
    QVERIFY(guiLock.tryLock());

    // 1. Start daemon with autoLogin=false -> monitors rad_user_info without calling get_challenge/srun_portal
    QProcess daemon1;
    ProcessGuard daemon1Guard{daemon1};
    daemon1.setProcessChannelMode(QProcess::MergedChannels);
    daemon1.start(m_cliBin, {QStringLiteral("--no-notify"),
                             QStringLiteral("--config"), cfgPath,
                             QStringLiteral("daemon")});
    QVERIFY(daemon1.waitForStarted(5000));

    QByteArray daemonLogs;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        daemonLogs.append(daemon1.readAll());
        return daemonLogs.contains("campusnetlogin-cli daemon")
               && server1.countRequests(QStringLiteral("/cgi-bin/rad_user_info")) >= 1;
    }()), 5000);
    QCOMPARE(server1.countRequests(QStringLiteral("/cgi-bin/get_challenge")), 0);
    QCOMPARE(server1.countRequests(QStringLiteral("/cgi-bin/srun_portal")), 0);

    // 2. Second daemon MUST fail with exit code 1 due to SingleInstance
    {
        QProcess daemon2;
        daemon2.start(m_cliBin, {QStringLiteral("--no-notify"),
                                 QStringLiteral("--config"), cfgPath,
                                 QStringLiteral("daemon")});
        QVERIFY(waitForProcessPumpingEvents(daemon2, 5000));
        QCOMPARE(daemon2.exitCode(), 1);
    }

    // 3. One-shot status MUST succeed even while daemon1 is active
    {
        QProcess statusProc;
        statusProc.start(m_cliBin, {QStringLiteral("--no-notify"),
                                    QStringLiteral("--config"), cfgPath,
                                    QStringLiteral("status"), QStringLiteral("--json")});
        QVERIFY(waitForProcessPumpingEvents(statusProc, 5000));
        QCOMPARE(statusProc.exitCode(), 2);
    }

#ifdef Q_OS_UNIX
    // 4. SIGHUP reload after updating config.json (switches baseUrlOverride -> server2)
    QVERIFY(!writeConfigFile(
        cfgPath,
        makeConfigJson(server2.baseUrl(),
                       QStringLiteral("alice_reloaded"),
                       QStringLiteral("NewSecret"),
                       /*autoLogin=*/true,
                       10000)).isEmpty());

    ::kill(static_cast<pid_t>(daemon1.processId()), SIGHUP);

    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        daemonLogs.append(daemon1.readAll());
        return daemonLogs.contains("配置重载成功")
               && server2.countRequests(QStringLiteral("/cgi-bin/rad_user_info")) >= 1;
    }()), 5000);

    // 5. SIGHUP with malformed config retains active config & logs error (no .bak created)
    {
        QFile f(cfgPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("{invalid");
        f.close();
    }
    ::kill(static_cast<pid_t>(daemon1.processId()), SIGHUP);
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        daemonLogs.append(daemon1.readAll());
        return daemonLogs.contains("重载配置失败");
    }()), 5000);
    QVERIFY(!QFile::exists(cfgPath + QStringLiteral(".bak")));

    // 6. SIGTERM exits cleanly with code 0
    ::kill(static_cast<pid_t>(daemon1.processId()), SIGTERM);
    QVERIFY(waitForProcessPumpingEvents(daemon1, 5000));
    QCOMPARE(daemon1.exitStatus(), QProcess::NormalExit);
    QCOMPARE(daemon1.exitCode(), 0);
#else
    daemon1.terminate();
    QVERIFY(waitForProcessPumpingEvents(daemon1, 5000));
#endif

    // 7. --force-auto-login overrides auto.autoLogin=false
    {
        QVERIFY(!writeConfigFile(
            cfgPath,
            makeConfigJson(server2.baseUrl(),
                           QStringLiteral("alice"),
                           QStringLiteral("secret"),
                           /*autoLogin=*/false,
                           10000)).isEmpty());

        QProcess forcedDaemon;
        ProcessGuard forcedGuard{forcedDaemon};
        forcedDaemon.setProcessChannelMode(QProcess::MergedChannels);
        forcedDaemon.start(m_cliBin, {QStringLiteral("--no-notify"),
                                      QStringLiteral("--config"), cfgPath,
                                      QStringLiteral("--force-auto-login"),
                                      QStringLiteral("daemon")});
        QVERIFY(forcedDaemon.waitForStarted(5000));

        QByteArray forcedLogs;
        QTRY_VERIFY_WITH_TIMEOUT(([&] {
            forcedLogs.append(forcedDaemon.readAll());
            return forcedLogs.contains("自动登录：开启");
        }()), 5000);

#ifdef Q_OS_UNIX
        ::kill(static_cast<pid_t>(forcedDaemon.processId()), SIGTERM);
#else
        forcedDaemon.terminate();
#endif
        QVERIFY(waitForProcessPumpingEvents(forcedDaemon, 5000));
        QCOMPARE(forcedDaemon.exitCode(), 0);
    }
}

int main(int argc, char *argv[]) {
    QTemporaryDir envDir;
    if (!envDir.isValid()) {
        return 1;
    }
    qputenv("TMPDIR", envDir.filePath(QStringLiteral("tmp")).toUtf8());
    qputenv("XDG_DATA_HOME", envDir.filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_CONFIG_HOME", envDir.filePath(QStringLiteral("config")).toUtf8());
    qputenv("XDG_RUNTIME_DIR", envDir.filePath(QStringLiteral("run")).toUtf8());
    QDir().mkpath(envDir.filePath(QStringLiteral("tmp")));
    QDir().mkpath(envDir.filePath(QStringLiteral("run")));

    QCoreApplication app(argc, argv);
    TestCliAndClient tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_cli_and_client.moc"
