#include <QtTest>

#include "net/SrunCrypto.h"

class TestSrunCrypto : public QObject {
    Q_OBJECT

private slots:
    void customBase64Encode_data();
    void customBase64Encode();
    void xxteaEncrypt_cases();
    void hmacMd5_cases();
    void sha1_cases();
    void encodeUserInfo_cases();
    void buildChksum_cases();
};

void TestSrunCrypto::customBase64Encode_data() {
    QTest::addColumn<QByteArray>("input");
    QTest::addColumn<QString>("expected");

    QTest::newRow("empty") << QByteArray() << QString();
    QTest::newRow("one-byte") << QByteArray("f") << QStringLiteral("1S==");
    QTest::newRow("two-bytes") << QByteArray("fo") << QStringLiteral("1U4=");
    QTest::newRow("three-bytes") << QByteArray("foo") << QStringLiteral("1U5w");
    QTest::newRow("low-bytes") << QByteArray("\x00\x01\x02", 3) << QStringLiteral("LLPo");
}

void TestSrunCrypto::customBase64Encode() {
    QFETCH(QByteArray, input);
    QFETCH(QString, expected);

    QCOMPARE(SrunCrypto::customBase64Encode(input), expected);
}

void TestSrunCrypto::xxteaEncrypt_cases() {
    QVERIFY(SrunCrypto::xxteaEncrypt(QString(), QStringLiteral("key")).isEmpty());

    const QByteArray asciiEncrypted = SrunCrypto::xxteaEncrypt(
        QStringLiteral("hello"), QStringLiteral("key"));
    QCOMPARE(asciiEncrypted, QByteArray::fromHex("f08847cc6fdecf6bda12909b"));

    // Non-ASCII verifies UTF-16 charCodeAt code-unit packing matches Srun JS
    const QByteArray utf16Encrypted = SrunCrypto::xxteaEncrypt(
        QString::fromUtf8("测试"), QString::fromUtf8("密钥"));
    QCOMPARE(utf16Encrypted, QByteArray::fromHex("c9b57abda454542d"));
}

void TestSrunCrypto::hmacMd5_cases() {
    const QString hash = SrunCrypto::hmacMd5(
        QStringLiteral("secret"), QStringLiteral("token123"));
    QCOMPARE(hash, QStringLiteral("4c9d93bdec3624172f5b227ac8a1cc33"));
    QCOMPARE(hash.size(), 32);
    QCOMPARE(hash, hash.toLower());
}

void TestSrunCrypto::sha1_cases() {
    const QString hash = SrunCrypto::sha1(QStringLiteral("hello world"));
    QCOMPARE(hash, QStringLiteral("2aae6c35c94fcfb415dbe95f408b9ce91ee846ed"));
    QCOMPARE(hash.size(), 40);
    QCOMPARE(hash, hash.toLower());
}

void TestSrunCrypto::encodeUserInfo_cases() {
    const QString info = SrunCrypto::encodeUserInfo(
        QStringLiteral("alice@stu"),
        QStringLiteral("p\"1\\2%1"),
        QStringLiteral("10.0.0.1"),
        QStringLiteral("1"),
        QStringLiteral("tok123"));

    QVERIFY(info.startsWith(QStringLiteral("{SRBX1}")));
    QCOMPARE(
        info,
        QStringLiteral("{SRBX1}nHp04YGDC3dGo39nZ/B88bP99Bk/p5KCAfaDk9ZDFIOyycXrZ/Ra+a13g0x5fTJO3GX2xMasj5MGht+jriPQZTMB4pmh03PQQi53FMt0/RZO6M56I5dJ//jOfygBJDiHUiyMpL=="));
}

void TestSrunCrypto::buildChksum_cases() {
    const QString token = QStringLiteral("tok123");
    const QString username = QStringLiteral("alice@stu");
    const QString password = QStringLiteral("p\"1\\2%1");
    const QString ip = QStringLiteral("10.0.0.1");
    const QString acId = QStringLiteral("1");

    const QString hmd5 = SrunCrypto::hmacMd5(password, token);
    const QString info = SrunCrypto::encodeUserInfo(username, password, ip, acId, token);
    const QString chksum = SrunCrypto::buildChksum(
        token, username, hmd5, acId, ip, 200, 1, info);

    QCOMPARE(chksum, QStringLiteral("757b069f2a6d9607a076a1b6bda2fb9209ffdc15"));
    QCOMPARE(chksum.size(), 40);
}

QTEST_MAIN(TestSrunCrypto)
#include "test_srun_crypto.moc"
