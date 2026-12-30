#include <QtTest>

#include "net/SrunHttpUtils.h"

class TestSrunHttpUtils : public QObject {
    Q_OBJECT

private slots:
    void parseJsonOrJsonp_validCases_data();
    void parseJsonOrJsonp_validCases();
    void parseJsonOrJsonp_invalidCases_data();
    void parseJsonOrJsonp_invalidCases();
    void extractServerError_cases();
    void redactSecrets_cases();
    void buildQuery_cases();
};

void TestSrunHttpUtils::parseJsonOrJsonp_validCases_data() {
    QTest::addColumn<QByteArray>("payload");
    QTest::addColumn<QString>("expectedError");

    QTest::newRow("plain-json")
        << QByteArray(R"({"error":"ok","client_ip":"10.1.2.3"})")
        << QStringLiteral("ok");
    QTest::newRow("utf8-bom-json")
        << QByteArray("\xEF\xBB\xBF  {\"error\":\"not_online_error\"} \n")
        << QStringLiteral("not_online_error");
    QTest::newRow("jsonp-simple")
        << QByteArray(R"(cb({"error":"ok","challenge":"abc"}))")
        << QStringLiteral("ok");
    QTest::newRow("jsonp-namespaced-semicolon")
        << QByteArray("\xEF\xBB\xBF jQuery123.cb( {\"error\":\"E2901\"} ); ")
        << QStringLiteral("E2901");
}

void TestSrunHttpUtils::parseJsonOrJsonp_validCases() {
    QFETCH(QByteArray, payload);
    QFETCH(QString, expectedError);

    bool ok = false;
    const QJsonObject obj = SrunHttpUtils::parseJsonOrJsonp(payload, &ok);
    QVERIFY(ok);
    QCOMPARE(obj.value(QStringLiteral("error")).toString(), expectedError);
}

void TestSrunHttpUtils::parseJsonOrJsonp_invalidCases_data() {
    QTest::addColumn<QByteArray>("payload");

    QTest::newRow("empty") << QByteArray();
    QTest::newRow("whitespace") << QByteArray("   \r\n  ");
    QTest::newRow("json-array") << QByteArray(R"([1,2,3])");
    QTest::newRow("json-null") << QByteArray("null");
    QTest::newRow("json-string") << QByteArray(R"("hello")");
    QTest::newRow("json-number") << QByteArray("42");
    QTest::newRow("malformed-json") << QByteArray(R"({"error":)");
    QTest::newRow("malformed-jsonp") << QByteArray(R"(cb({bad json}))");
    QTest::newRow("html-page") << QByteArray("<html><body>Login</body></html>");
    QTest::newRow("jsonp-non-object") << QByteArray("cb([1,2])");
}

void TestSrunHttpUtils::parseJsonOrJsonp_invalidCases() {
    QFETCH(QByteArray, payload);

    bool ok = true;
    const QJsonObject obj = SrunHttpUtils::parseJsonOrJsonp(payload, &ok);
    QVERIFY(!ok);
    QVERIFY(obj.isEmpty());
}

void TestSrunHttpUtils::extractServerError_cases() {
    QCOMPARE(
        SrunHttpUtils::extractServerError(
            R"({"error":"E2901","error_msg":"E2901: User not found","ploy_msg":"fallback"})"),
        QStringLiteral("E2901: User not found"));
    QCOMPARE(
        SrunHttpUtils::extractServerError(
            R"(cb({"error":"err","ploy_msg":"quota exceeded","msg":"other"}))"),
        QStringLiteral("quota exceeded"));
    QCOMPARE(
        SrunHttpUtils::extractServerError(R"({"msg":"bad request"})"),
        QStringLiteral("bad request"));
    QCOMPARE(
        SrunHttpUtils::extractServerError(R"({"error":"ip_already_online"})"),
        QStringLiteral("ip_already_online"));
    QVERIFY(SrunHttpUtils::extractServerError(R"({"error":"ok"})").isEmpty());
    QVERIFY(SrunHttpUtils::extractServerError(R"({"error":"not_online_error"})").isEmpty());
    QVERIFY(SrunHttpUtils::extractServerError("not json").isEmpty());
}

void TestSrunHttpUtils::redactSecrets_cases() {
    const QString infoUrl = QStringLiteral(
        "GET http://10.6.21.2/cgi-bin/srun_portal?"
        "action=login&username=alice%40stu&password={MD5}deadbeef1234"
        "&info=%7BSRBX1%7DAbCdEf12345%3D%3D&ac_id=1");
    const QString redactedInfoUrl = SrunHttpUtils::redactSecrets(infoUrl);
    QVERIFY(!redactedInfoUrl.contains(QStringLiteral("deadbeef1234")));
    QVERIFY(!redactedInfoUrl.contains(QStringLiteral("AbCdEf12345")));
    QVERIFY(redactedInfoUrl.contains(QStringLiteral("password=***")));
    QVERIFY(redactedInfoUrl.contains(QStringLiteral("info=***")));
    QVERIFY(redactedInfoUrl.contains(QStringLiteral("username=alice%40stu")));

    const QString chksumUrl = QStringLiteral(
        "GET http://10.6.21.2/cgi-bin/srun_portal?"
        "action=login&password={MD5}deadbeef1234"
        "&chksum=0123456789abcdef&info=%7BSRBX1%7DAbCdEf12345%3D%3D&ac_id=1");
    const QString redactedChksumUrl = SrunHttpUtils::redactSecrets(chksumUrl);
    QVERIFY(!redactedChksumUrl.contains(QStringLiteral("deadbeef1234")));
    QVERIFY(!redactedChksumUrl.contains(QStringLiteral("0123456789abcdef")));
    QVERIFY(!redactedChksumUrl.contains(QStringLiteral("AbCdEf12345")));
    QVERIFY(redactedChksumUrl.contains(QStringLiteral("password=***")));
    QVERIFY(redactedChksumUrl.contains(QStringLiteral("chksum=***")));

    const QString rawLogs = QStringLiteral(
        "token = secret_tok_999 hmd5=secret_hmd5_888 chksum = secret_chk_777 "
        "{\"challenge\":\"chal_secret_666\",\"client_ip\":\"10.0.0.2\"} "
        "payload={SRBX1}XyZ+/123== encoded=%7bSRBX1%7dEncodedPayload");
    const QString redactedLogs = SrunHttpUtils::redactSecrets(rawLogs);
    QVERIFY(!redactedLogs.contains(QStringLiteral("secret_tok_999")));
    QVERIFY(!redactedLogs.contains(QStringLiteral("secret_hmd5_888")));
    QVERIFY(!redactedLogs.contains(QStringLiteral("secret_chk_777")));
    QVERIFY(!redactedLogs.contains(QStringLiteral("chal_secret_666")));
    QVERIFY(!redactedLogs.contains(QStringLiteral("XyZ+/123==")));
    QVERIFY(!redactedLogs.contains(QStringLiteral("EncodedPayload")));
    QVERIFY(redactedLogs.contains(QStringLiteral("token=***")));
    QVERIFY(redactedLogs.contains(QStringLiteral("hmd5=***")));
    QVERIFY(redactedLogs.contains(QStringLiteral("chksum=***")));
    QVERIFY(redactedLogs.contains(QStringLiteral("\"challenge\":\"***\"")));
    QVERIFY(redactedLogs.contains(QStringLiteral("{SRBX1}***")));
    QVERIFY(redactedLogs.contains(QStringLiteral("%7BSRBX1%7D***")));
}

void TestSrunHttpUtils::buildQuery_cases() {
    const QList<QPair<QString, QString>> params = {
        {QStringLiteral("username"), QStringLiteral("alice@stu")},
        {QStringLiteral("info"), QStringLiteral("{SRBX1}a+b/c=")},
        {QStringLiteral("note"), QStringLiteral("a&b=c d")},
    };
    const QString query = SrunHttpUtils::buildQuery(params);
    QCOMPARE(
        query,
        QStringLiteral("username=alice%40stu&info=%7BSRBX1%7Da%2Bb%2Fc%3D&note=a%26b%3Dc%20d"));
}

QTEST_MAIN(TestSrunHttpUtils)
#include "test_srun_http_utils.moc"
