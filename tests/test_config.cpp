#include <QtTest>

#include "config/Config.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {

void clearConfigEnv() {
    qunsetenv("CAMPUSNET_CONFIG");
    qunsetenv("CAMPUSNET_USERNAME");
    qunsetenv("CAMPUSNET_PASSWORD");
    qunsetenv("CAMPUSNET_DOMAIN");
    qunsetenv("CAMPUSNET_AC_ID");
    qunsetenv("CAMPUSNET_BASE_URL");
}

bool writeBytes(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 written = f.write(bytes);
    f.close();
    return written == bytes.size();
}

} // namespace

class TestConfig : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void resolveFilePath_precedence();
    void loadFromPath_explicitPath();
    void loadFromPath_defaultPath();
    void pollTimerIntervalMs_clamping();
    void applyEnvOverrides_doesNotMutateDisk();
};

void TestConfig::init() {
    clearConfigEnv();
    QFile::remove(Config::filePath());
    QFile::remove(Config::filePath() + QStringLiteral(".bak"));
}

void TestConfig::cleanup() {
    clearConfigEnv();
    QFile::remove(Config::filePath());
    QFile::remove(Config::filePath() + QStringLiteral(".bak"));
}

void TestConfig::resolveFilePath_precedence() {
    const QString defaultPath = Config::filePath();
    QCOMPARE(Config::resolveFilePath(), defaultPath);

    const QString envPath = QDir::tempPath() + QStringLiteral("/env_cfg.json");
    qputenv("CAMPUSNET_CONFIG", envPath.toUtf8());
    QCOMPARE(Config::resolveFilePath(), envPath);

    const QString explicitPath = QDir::tempPath() + QStringLiteral("/explicit_cfg.json");
    QCOMPARE(Config::resolveFilePath(explicitPath), explicitPath);
    QCOMPARE(Config::resolveFilePath(QStringLiteral("  ") + explicitPath + QStringLiteral("  ")),
             explicitPath);
}

void TestConfig::loadFromPath_explicitPath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // 1. Missing explicit path -> ok=false, no .bak
    const QString missingPath = dir.filePath(QStringLiteral("missing.json"));
    bool ok = true;
    QString err;
    QString resolved;
    Config::loadFromPath(missingPath, &ok, &err, &resolved, true);
    QVERIFY(!ok);
    QVERIFY(!err.isEmpty());
    QCOMPARE(resolved, missingPath);
    QVERIFY(!QFile::exists(missingPath + QStringLiteral(".bak")));

    // 2. Invalid JSON on explicit path -> ok=false, no .bak even when backupOnCorrupt=true
    const QString invalidPath = dir.filePath(QStringLiteral("invalid.json"));
    QVERIFY(writeBytes(invalidPath, R"({"auth": {)"));
    ok = true;
    err.clear();
    Config::loadFromPath(invalidPath, &ok, &err, nullptr, true);
    QVERIFY(!ok);
    QVERIFY(!err.isEmpty());
    QVERIFY(QFile::exists(invalidPath));
    QVERIFY(!QFile::exists(invalidPath + QStringLiteral(".bak")));

    // 3. Non-object root JSON on explicit path -> ok=false, no .bak
    const QString arrayPath = dir.filePath(QStringLiteral("array.json"));
    QVERIFY(writeBytes(arrayPath, "[1, 2, 3]"));
    ok = true;
    Config::loadFromPath(arrayPath, &ok, &err, nullptr, true);
    QVERIFY(!ok);
    QVERIFY(!QFile::exists(arrayPath + QStringLiteral(".bak")));

    // 4. Missing via CAMPUSNET_CONFIG -> also treated as explicit (ok=false)
    qputenv("CAMPUSNET_CONFIG", missingPath.toUtf8());
    ok = true;
    Config::loadFromPath(QString(), &ok, &err, &resolved, true);
    QVERIFY(!ok);
    QCOMPARE(resolved, missingPath);
    qunsetenv("CAMPUSNET_CONFIG");

#ifdef Q_OS_UNIX
    // 5. Unreadable explicit file -> ok=false, no .bak (skip if root)
    if (::geteuid() != 0) {
        const QString unreadablePath = dir.filePath(QStringLiteral("unreadable.json"));
        QVERIFY(writeBytes(unreadablePath, R"({"auth":{"username":"u"}})"));
        QVERIFY(QFile::setPermissions(unreadablePath, QFileDevice::Permissions{}));
        ok = true;
        err.clear();
        Config::loadFromPath(unreadablePath, &ok, &err, nullptr, true);
        QVERIFY(!ok);
        QVERIFY(!err.isEmpty());
        QVERIFY(!QFile::exists(unreadablePath + QStringLiteral(".bak")));
        QFile::setPermissions(unreadablePath, QFile::ReadOwner | QFile::WriteOwner);
    }
#endif
}

void TestConfig::loadFromPath_defaultPath() {
    const QString defPath = Config::filePath();
    QVERIFY(!QFile::exists(defPath));

    // 1. Missing default path -> default Config with ok=true
    bool ok = false;
    QString err;
    QString resolved;
    const Config defCfg = Config::loadFromPath(QString(), &ok, &err, &resolved, false);
    QVERIFY(ok);
    QVERIFY(err.isEmpty());
    QCOMPARE(resolved, defPath);
    QCOMPARE(defCfg.acId, QStringLiteral("1"));
    QCOMPARE(defCfg.domain, QStringLiteral("@stu"));
    QCOMPARE(defCfg.pollTimerIntervalMs, 30000);
    QCOMPARE(defCfg.autoLogin, true);

    // 2. UTF-8 BOM on default path
    const QByteArray bomJson =
        QByteArray("\xEF\xBB\xBF")
        + QByteArray(R"({"auth":{"username":"bom_user","password":"bom_pass"},"auto":{"autoLogin":false}})");
    QVERIFY(writeBytes(defPath, bomJson));
    ok = false;
    const Config bomCfg = Config::loadFromPath(QString(), &ok, &err, nullptr, false);
    QVERIFY(ok);
    QCOMPARE(bomCfg.username, QStringLiteral("bom_user"));
    QCOMPARE(bomCfg.password, QStringLiteral("bom_pass"));
    QCOMPARE(bomCfg.autoLogin, false);

    // 3. Malformed JSON with backupOnCorrupt=false -> ok=false, no .bak, original kept
    QVERIFY(writeBytes(defPath, "{corrupt json"));
    ok = true;
    err.clear();
    Config::loadFromPath(QString(), &ok, &err, nullptr, false);
    QVERIFY(!ok);
    QVERIFY(!err.isEmpty());
    QVERIFY(QFile::exists(defPath));
    QVERIFY(!QFile::exists(defPath + QStringLiteral(".bak")));

    // 4. Malformed JSON with backupOnCorrupt=true -> ok=false, .bak created
    ok = true;
    err.clear();
    Config::loadFromPath(QString(), &ok, &err, nullptr, true);
    QVERIFY(!ok);
    QVERIFY(!QFile::exists(defPath));
    QVERIFY(QFile::exists(defPath + QStringLiteral(".bak")));
}

void TestConfig::pollTimerIntervalMs_clamping() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString lowPath = dir.filePath(QStringLiteral("low.json"));
    QVERIFY(writeBytes(lowPath, R"({"auto":{"pollTimerIntervalMs":500}})"));
    bool ok = false;
    const Config lowCfg = Config::loadFromPath(lowPath, &ok);
    QVERIFY(ok);
    QCOMPARE(lowCfg.pollTimerIntervalMs, Config::kMinPollInterval);

    const QString highPath = dir.filePath(QStringLiteral("high.json"));
    QVERIFY(writeBytes(highPath, R"({"auto":{"pollTimerIntervalMs":9999999}})"));
    const Config highCfg = Config::loadFromPath(highPath, &ok);
    QVERIFY(ok);
    QCOMPARE(highCfg.pollTimerIntervalMs, Config::kMaxPollInterval);

    const QString midPath = dir.filePath(QStringLiteral("mid.json"));
    QVERIFY(writeBytes(midPath, R"({"auto":{"pollTimerIntervalMs":45000}})"));
    const Config midCfg = Config::loadFromPath(midPath, &ok);
    QVERIFY(ok);
    QCOMPARE(midCfg.pollTimerIntervalMs, 45000);
}

void TestConfig::applyEnvOverrides_doesNotMutateDisk() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString cfgPath = dir.filePath(QStringLiteral("config.json"));
    const QByteArray initialBytes = QByteArray(
        "{\n"
        "  \"auth\": {\n"
        "    \"username\": \"disk_user\",\n"
        "    \"password\": \"disk_pass\",\n"
        "    \"acId\": \"1\",\n"
        "    \"domain\": \"@stu\",\n"
        "    \"baseUrlOverride\": \"http://10.6.21.2\"\n"
        "  }\n"
        "}\n");
    QVERIFY(writeBytes(cfgPath, initialBytes));

    bool ok = false;
    Config cfg = Config::loadFromPath(cfgPath, &ok, nullptr, nullptr, false);
    QVERIFY(ok);

    qputenv("CAMPUSNET_USERNAME", "env_user");
    qputenv("CAMPUSNET_PASSWORD", "env_pass");
    qputenv("CAMPUSNET_DOMAIN", "");
    qputenv("CAMPUSNET_AC_ID", "7");
    qputenv("CAMPUSNET_BASE_URL", " http://127.0.0.1:18080 ");

    cfg.applyEnvOverrides();

    QCOMPARE(cfg.username, QStringLiteral("env_user"));
    QCOMPARE(cfg.password, QStringLiteral("env_pass"));
    QCOMPARE(cfg.domain, QStringLiteral(""));
    QCOMPARE(cfg.acId, QStringLiteral("7"));
    QCOMPARE(cfg.baseUrlOverride, QStringLiteral("http://127.0.0.1:18080"));

    // Empty CAMPUSNET_BASE_URL clears baseUrlOverride
    qputenv("CAMPUSNET_BASE_URL", "");
    cfg.applyEnvOverrides();
    QVERIFY(cfg.baseUrlOverride.isEmpty());

    // Disk file must remain untouched
    QFile diskFile(cfgPath);
    QVERIFY(diskFile.open(QIODevice::ReadOnly));
    QCOMPARE(diskFile.readAll(), initialBytes);
}

int main(int argc, char *argv[]) {
    QTemporaryDir xdgDir;
    if (!xdgDir.isValid()) {
        return 1;
    }
    qputenv("XDG_DATA_HOME", xdgDir.filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_CONFIG_HOME", xdgDir.filePath(QStringLiteral("config")).toUtf8());
    clearConfigEnv();

    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Hz6826"));
    QCoreApplication::setApplicationName(QStringLiteral("CampusNetLogin"));

    TestConfig tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_config.moc"
