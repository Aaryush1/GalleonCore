// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// The choice "the keyboard follows the screensaver" (screensaver-follow.json): off unless the person chose it, and read like any file from disk, as untrusted.
#include "ScreensaverFollowAccess.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace galleond;

namespace {

void writeRaw(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

} // namespace

class TestScreensaverFollowAccess : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void withoutAFileTheFollowingIsOffAtTheDefaultVariation()
    {
        const QTemporaryDir dir;
        const ScreensaverFollowChoice choice = screensaverFollowChoice(dir.filePath("screensaver-follow.json"));
        QVERIFY(!choice.allow);
        QCOMPARE(choice.variation, DefaultFollowVariationPercent);
    }

    void whatIsWrittenIsWhatIsReadBack()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("screensaver-follow.json");
        for (const ScreensaverFollowChoice &choice : {ScreensaverFollowChoice{true, 0}, ScreensaverFollowChoice{true, 50}, ScreensaverFollowChoice{false, 33}}) {
            QVERIFY(writeScreensaverFollowChoice(path, choice));
            QCOMPARE(screensaverFollowChoice(path), choice);
        }
    }

    void aVariationOutOfBoundsIsBroughtBackWithinThemWhenWritten()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("screensaver-follow.json");
        QVERIFY(writeScreensaverFollowChoice(path, {true, 900}));
        QCOMPARE(screensaverFollowChoice(path).variation, MaxFollowVariationPercent);
        QVERIFY(writeScreensaverFollowChoice(path, {true, -3}));
        QCOMPARE(screensaverFollowChoice(path).variation, 0);
    }

    void onlyExactlyAGoodFileIsRead_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<bool>("good");
        QTest::newRow("good") << QByteArray(R"({"version":1,"allow":true,"variation":15})") << true;
        QTest::newRow("zero") << QByteArray(R"({"version":1,"allow":false,"variation":0})") << true;
        QTest::newRow("top") << QByteArray(R"({"version":1,"allow":true,"variation":50})") << true;
        QTest::newRow("too much") << QByteArray(R"({"version":1,"allow":true,"variation":51})") << false;
        QTest::newRow("negative") << QByteArray(R"({"version":1,"allow":true,"variation":-1})") << false;
        QTest::newRow("fraction") << QByteArray(R"({"version":1,"allow":true,"variation":1.5})") << false;
        QTest::newRow("text number") << QByteArray(R"({"version":1,"allow":true,"variation":"15"})") << false;
        QTest::newRow("allow as number") << QByteArray(R"({"version":1,"allow":1,"variation":15})") << false;
        QTest::newRow("allow as text") << QByteArray(R"({"version":1,"allow":"true","variation":15})") << false;
        QTest::newRow("other version") << QByteArray(R"({"version":2,"allow":true,"variation":15})") << false;
        QTest::newRow("missing key") << QByteArray(R"({"version":1,"allow":true})") << false;
        QTest::newRow("extra key") << QByteArray(R"({"version":1,"allow":true,"variation":15,"keys":[]})") << false;
        QTest::newRow("not an object") << QByteArray("[1]") << false;
        QTest::newRow("damaged") << QByteArray(R"({"version":1,"allow":tr)") << false;
        QTest::newRow("empty") << QByteArray() << false;
    }

    void onlyExactlyAGoodFileIsRead()
    {
        QFETCH(const QByteArray, text);
        QFETCH(const bool, good);
        QString why;
        QCOMPARE(parseScreensaverFollowChoice(text, &why).has_value(), good);
        QCOMPARE(why.isEmpty(), good);
    }

    void aFileThatIsDamagedOrTooBigMeansOff()
    {
        const QTemporaryDir dir;
        const QString path = dir.filePath("screensaver-follow.json");
        writeRaw(path, R"({"version":1,"allow":true,"variation":99})");
        QVERIFY(!screensaverFollowChoice(path).allow);
        QByteArray big = R"({"version":1,"allow":true,"variation":15})";
        big.append(QByteArray(static_cast<qsizetype>(MaxScreensaverFollowBytes), ' '));
        QVERIFY(!parseScreensaverFollowChoice(big).has_value());
        writeRaw(path, big);
        QVERIFY(!screensaverFollowChoice(path).allow);
    }

    void theFileHoldsNothingButTheChoice()
    {
        const QByteArray text = encodeScreensaverFollowChoice({true, 20});
        QCOMPARE(text.size() < MaxScreensaverFollowBytes, true);
        QVERIFY(parseScreensaverFollowChoice(text).has_value());
    }
};

QTEST_GUILESS_MAIN(TestScreensaverFollowAccess)
#include "test_screensaverfollowaccess.moc"
