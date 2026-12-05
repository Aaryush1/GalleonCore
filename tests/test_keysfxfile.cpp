// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

// Reading a keys effect file: an untrusted file is checked in full, and one thing wrong refuses the whole file with the reason.
#include "KeysFxFile.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace galleond;
using namespace galleon::keyboard;

namespace {

QJsonObject validFile()
{
    return QJsonDocument::fromJson(R"({
        "format": "galleon-keys-fx", "version": 1, "name": "Ocean", "duration": 10, "loop": true,
        "keyframes": [ {"at": 0, "colour": "#000040"}, {"at": 5, "colour": "#0000a0", "blend": "fade"} ],
        "instructions": [ {"on": "keypress", "do": "glow", "colour": "#4080ff"},
                          {"on": "keypress", "do": "ripple", "colour": "#80c0ff", "speed": 300, "width": 40, "duration": 1.2} ] })")
        .object();
}

QByteArray bytesOf(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

const char *const SkySvg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 100 40\"><defs><linearGradient id=\"sky\"><stop offset=\"0\" stop-color=\"#102\"/>"
                           "<stop offset=\"1\" stop-color=\"#4080ff\"/></linearGradient></defs><rect width=\"100\" height=\"40\" fill=\"url(#sky)\"/></svg>";

QJsonObject texturesFile()
{
    QJsonObject file = validFile();
    file.insert("version", 2);
    file.insert("textures", QJsonArray{QJsonObject{{"id", "sky"}, {"svg", SkySvg}}});
    QJsonArray frames = file.value("keyframes").toArray();
    QJsonObject first = frames.at(0).toObject();
    first.insert("texture", "sky");
    frames.replace(0, first);
    file.insert("keyframes", frames);
    return file;
}

} // namespace

class TestKeysFxFile : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aValidFileIsReadWithEverythingItSays()
    {
        const auto read = readKeysFx(bytesOf(validFile()));
        if (!read.effect) {
            QFAIL(qPrintable(read.why));
            return;
        }
        const KeysFx &effect = *read.effect;
        QVERIFY(read.why.isEmpty());
        QCOMPARE(effect.name, std::string("Ocean"));
        QCOMPARE(effect.duration, 10.0);
        QVERIFY(effect.loop);
        QCOMPARE(effect.keyframes.size(), std::size_t{2});
        QCOMPARE(effect.keyframes[1].blend, KeysFxBlend::Fade);
        QCOMPARE(effect.keyframes[0].colour, (Rgb{0, 0, 0x40}));
        QCOMPARE(effect.instructions.size(), std::size_t{2});
        QCOMPARE(effect.instructions[0].reaction, KeysFxReaction::Glow);
        QCOMPARE(effect.instructions[1].reaction, KeysFxReaction::Ripple);
        QCOMPARE(effect.instructions[1].ripple, (RippleSettings{300.0, 40.0, 1.2}));
    }

    void whatIsWrittenIsReadBackTheSame()
    {
        const auto read = readKeysFx(bytesOf(validFile()));
        if (!read.effect) {
            QFAIL(qPrintable(read.why));
            return;
        }
        const QByteArray written = encodeKeysFx(*read.effect);
        QVERIFY(!written.isEmpty());
        const auto again = readKeysFx(written);
        if (!again.effect) {
            QFAIL(qPrintable(again.why));
            return;
        }
        QCOMPARE(*again.effect, *read.effect);
    }

    void anEffectThatIsNotValidIsNotWritten()
    {
        const KeysFx effect;
        QVERIFY(encodeKeysFx(effect).isEmpty());
    }

    void aFileThatIsNotJsonOrNotAnObjectIsRefused()
    {
        QVERIFY(!readKeysFx("").effect);
        QVERIFY(!readKeysFx("not json").effect);
        QVERIFY(!readKeysFx("[1, 2]").effect);
        QVERIFY(!readKeysFx("\"galleon-keys-fx\"").effect);
        QVERIFY(!readKeysFx(QByteArray("\x00\xff\xfe", 3)).effect);
    }

    void aFileLargerThanTheLimitIsRefusedWhateverItSays()
    {
        QByteArray big = bytesOf(validFile());
        big.append(QByteArray(static_cast<qsizetype>(MaxKeysFxFileBytes), ' ')); // valid JSON followed by blanks
        const auto read = readKeysFx(big);
        QVERIFY(!read.effect);
        QVERIFY(!read.why.isEmpty());
    }

    void anExtraOrMissingKeyAnywhereRefusesTheWholeFile()
    {
        QJsonObject file = validFile();
        file.insert("author", "somebody");
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        for (const char *key : {"format", "version", "name", "duration", "loop", "keyframes", "instructions"}) {
            file = validFile();
            file.remove(key);
            QVERIFY2(!readKeysFx(bytesOf(file)).effect, key);
        }
        file = validFile();
        QJsonArray frames = file.value("keyframes").toArray();
        QJsonObject frame = frames.at(0).toObject();
        frame.insert("script", "x");
        frames[0] = frame;
        file.insert("keyframes", frames);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file = validFile();
        QJsonArray rules = file.value("instructions").toArray();
        QJsonObject rule = rules.at(0).toObject();
        rule.insert("key", "W"); // a glow has no say about which key: nothing to name one
        rules[0] = rule;
        file.insert("instructions", rules);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aPartOfTheWrongKindRefusesTheWholeFile()
    {
        const auto refusedWith = [](const char *key, const QJsonValue &value) {
            QJsonObject file = validFile();
            file.insert(key, value);
            return !readKeysFx(bytesOf(file)).effect;
        };
        QVERIFY(refusedWith("format", "other"));
        QVERIFY(refusedWith("version", 2));
        QVERIFY(refusedWith("version", "1"));
        QVERIFY(refusedWith("name", 7));
        QVERIFY(refusedWith("name", ""));
        QVERIFY(refusedWith("name", QString(QChar(0xe9)))); // not plain ASCII
        QVERIFY(refusedWith("name", QString(MaxKeysFxNameBytes + 1, QLatin1Char('a'))));
        QVERIFY(refusedWith("duration", "10"));
        QVERIFY(refusedWith("duration", 0));
        QVERIFY(refusedWith("duration", 61));
        QVERIFY(refusedWith("loop", 1));
        QVERIFY(refusedWith("keyframes", "none"));
        QVERIFY(refusedWith("instructions", QJsonObject()));
    }

    void aColourThatIsNotExactlyRrggbbRefusesTheWholeFile()
    {
        for (const char *bad : {"#fff", "red", "#ff 780", "ff7800", "#ff78000", "#gg0000", "", " #ff7800"}) {
            QJsonObject file = validFile();
            QJsonArray frames = file.value("keyframes").toArray();
            QJsonObject frame = frames.at(1).toObject();
            frame.insert("colour", bad);
            frames[1] = frame;
            file.insert("keyframes", frames);
            QVERIFY2(!readKeysFx(bytesOf(file)).effect, bad);
        }
    }

    void theLimitsOfTheFileRefuseItWhole()
    {
        QJsonObject file = validFile();
        QJsonArray frames;
        for (std::size_t i = 0; i <= MaxKeysFxKeyframes; ++i)
            frames.push_back(QJsonObject{{"at", static_cast<double>(i) * 0.5}, {"colour", "#102030"}});
        file.insert("keyframes", frames);
        file.insert("duration", 60);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file = validFile();
        QJsonArray rules;
        for (std::size_t i = 0; i <= MaxKeysFxInstructions; ++i)
            rules.push_back(QJsonObject{{"on", "keypress"}, {"do", "glow"}, {"colour", "#102030"}});
        file.insert("instructions", rules);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        // the same files with one fewer are accepted
        rules.removeLast();
        file.insert("instructions", rules);
        QVERIFY(readKeysFx(bytesOf(file)).effect);
    }

    void aKeyframeOutOfOrderOrAfterTheEndRefusesTheWholeFile()
    {
        QJsonObject file = validFile();
        file.insert("keyframes", QJsonArray{QJsonObject{{"at", 0}, {"colour", "#000000"}}, QJsonObject{{"at", 0}, {"colour", "#ffffff"}}});
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file.insert("keyframes", QJsonArray{QJsonObject{{"at", 0}, {"colour", "#000000"}}, QJsonObject{{"at", 11}, {"colour", "#ffffff"}}});
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file.insert("keyframes", QJsonArray{QJsonObject{{"at", 1}, {"colour", "#000000"}}});
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aReactionThatIsNotAKeyPressOrNotOneOfTheTwoKnownIsRefused()
    {
        const auto refusedRule = [](const QJsonObject &rule) {
            QJsonObject file = validFile();
            file.insert("instructions", QJsonArray{rule});
            return !readKeysFx(bytesOf(file)).effect;
        };
        QVERIFY(refusedRule({{"on", "timer"}, {"do", "glow"}, {"colour", "#102030"}}));
        QVERIFY(refusedRule({{"on", "keypress"}, {"do", "run"}, {"colour", "#102030"}}));
        QVERIFY(refusedRule({{"on", "keypress"}, {"do", "script"}, {"colour", "#102030"}, {"code", "x"}}));
        // a ripple needs all its settings, each within its bounds
        QVERIFY(refusedRule({{"on", "keypress"}, {"do", "ripple"}, {"colour", "#102030"}}));
        QVERIFY(refusedRule({{"on", "keypress"}, {"do", "ripple"}, {"colour", "#102030"}, {"speed", 5000}, {"width", 40}, {"duration", 1.2}}));
        QVERIFY(refusedRule({{"on", "keypress"}, {"do", "ripple"}, {"colour", "#102030"}, {"speed", 1000}, {"width", 10}, {"duration", 1.2}})); // too thin for the speed
        QVERIFY(!refusedRule({{"on", "keypress"}, {"do", "ripple"}, {"colour", "#102030"}, {"speed", 300}, {"width", 40}, {"duration", 1.2}}));
    }

    void theReasonOfARefusalIsGivenForAPersonToRead()
    {
        QJsonObject file = validFile();
        file.insert("duration", 61);
        const auto read = readKeysFx(bytesOf(file));
        QVERIFY(!read.effect);
        QVERIFY(!read.why.isEmpty());
        file = validFile();
        file.insert("keyframes", QJsonArray{QJsonObject{{"at", 1}, {"colour", "#000000"}}});
        QVERIFY(readKeysFx(bytesOf(file)).why.contains("0 seconds"));
    }

    void aVersion2FileWithTexturesIsReadAndWrittenBackTheSame()
    {
        const auto read = readKeysFx(bytesOf(texturesFile()));
        QVERIFY2(read.effect.has_value(), qPrintable(read.why));
        const KeysFx effect = read.effect.value_or(KeysFx{});
        QCOMPARE(effect.textures.size(), std::size_t(1));
        QCOMPARE(effect.textures.front().id, std::string("sky"));
        QCOMPARE(effect.textures.front().svg, std::string(SkySvg));
        QCOMPARE(effect.keyframes.front().texture, std::string("sky"));
        QVERIFY(effect.keyframes.back().texture.empty());
        const QByteArray written = encodeKeysFx(effect);
        QVERIFY(!written.isEmpty());
        QVERIFY(written.contains("\"version\": 2"));
        const auto again = readKeysFx(written);
        QVERIFY2(again.effect.has_value(), qPrintable(again.why));
        QVERIFY(again.effect.value_or(KeysFx{}) == effect);
    }

    void aVersion2FileWithNoTextureAtAllIsWrittenAsVersion1()
    {
        const auto read = readKeysFx(bytesOf(validFile()));
        QVERIFY(read.effect.has_value());
        QVERIFY(encodeKeysFx(read.effect.value_or(KeysFx{})).contains("\"version\": 1"));
        QJsonObject empty = validFile();
        empty.insert("version", 2);
        empty.insert("textures", QJsonArray{});
        const auto two = readKeysFx(bytesOf(empty));
        QVERIFY2(two.effect.has_value(), qPrintable(two.why));
        QVERIFY(encodeKeysFx(two.effect.value_or(KeysFx{})).contains("\"version\": 1"));
    }

    void aVersion1FileCannotCarryTextures()
    {
        QJsonObject file = texturesFile();
        file.insert("version", 1);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file = validFile();
        QJsonArray frames = file.value("keyframes").toArray();
        QJsonObject first = frames.at(0).toObject();
        first.insert("texture", "sky");
        frames.replace(0, first);
        file.insert("keyframes", frames);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aVersion2FileMustHaveItsTexturesPart()
    {
        QJsonObject file = validFile();
        file.insert("version", 2);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file = texturesFile();
        file.insert("extra", 1);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        file = texturesFile();
        file.insert("version", 3);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aTextureThatIsNotAnObjectOfIdAndSvgRefusesTheFile()
    {
        for (const QJsonValue &bad : {QJsonValue(1), QJsonValue(QJsonObject{{"id", "a"}}), QJsonValue(QJsonObject{{"id", "a"}, {"svg", 1}}),
                                      QJsonValue(QJsonObject{{"id", "a"}, {"svg", SkySvg}, {"more", 1}})}) {
            QJsonObject file = texturesFile();
            file.insert("textures", QJsonArray{bad});
            file.insert("keyframes", QJsonArray{QJsonObject{{"at", 0}, {"colour", "#000040"}}});
            QVERIFY(!readKeysFx(bytesOf(file)).effect);
        }
        QJsonObject file = texturesFile();
        file.insert("textures", QJsonObject{});
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aTextureWithActiveContentRefusesTheWholeFile()
    {
        const auto attacks = {R"x(<svg viewBox="0 0 1 1"><script>alert(1)</script></svg>)x", R"x(<svg viewBox="0 0 1 1" onload="x()"/>)x",
                              R"x(<svg viewBox="0 0 1 1"><image href="http://example.org/x.png"/></svg>)x", R"x(<svg viewBox="0 0 1 1"><foreignObject/></svg>)x",
                              R"x(<!DOCTYPE svg><svg viewBox="0 0 1 1"/>)x", R"x(<svg viewBox="0 0 1 1"><g>&lt;</g></svg>)x", "<svg viewBox=\"0 0 1 1\">\u00e9</svg>", ""};
        for (const char *svg : attacks) {
            QJsonObject file = texturesFile();
            file.insert("textures", QJsonArray{QJsonObject{{"id", "sky"}, {"svg", svg}}});
            const auto read = readKeysFx(bytesOf(file));
            QVERIFY2(!read.effect, svg);
            QVERIFY2(read.why.contains("texture"), svg);
        }
    }

    void anEscapedAttackIsCheckedAfterTheJsonIsDecoded()
    {
        // `&` written as \u0026 in the JSON is the character `&` once decoded, and is refused as such.
        const QByteArray escaped = R"({ "format": "galleon-keys-fx", "version": 2, "name": "X", "duration": 1, "loop": true,
          "keyframes": [ {"at": 0, "colour": "#000000"} ], "instructions": [],
          "textures": [ {"id": "a", "svg": "<svg viewBox=\"0 0 1 1\"><g id=\"\u0026x\"/></svg>"} ] })";
        QVERIFY(!readKeysFx(escaped).effect);
    }

    void theLimitsOnTexturesRefuseTheFileWhole()
    {
        QJsonObject file = texturesFile();
        QJsonArray five;
        for (int i = 0; i < 5; ++i)
            five.push_back(QJsonObject{{"id", QString("t%1").arg(i)}, {"svg", SkySvg}});
        file.insert("textures", five);
        file.insert("keyframes", QJsonArray{QJsonObject{{"at", 0}, {"colour", "#000040"}}});
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
        QVERIFY(readKeysFx(bytesOf(file)).why.contains("4"));

        QJsonArray four;
        for (int i = 0; i < 4; ++i)
            four.push_back(QJsonObject{{"id", QString("t%1").arg(i)}, {"svg", SkySvg}});
        file.insert("textures", four);
        QVERIFY(readKeysFx(bytesOf(file)).effect.has_value());

        // together more than 128 KiB: five texures of 30 KiB would be too many, four of 33 KiB are too big.
        const QString padding(static_cast<qsizetype>(33U * 1024U), ' ');
        QJsonArray big;
        for (int i = 0; i < 4; ++i)
            big.push_back(QJsonObject{{"id", QString("t%1").arg(i)}, {"svg", QString("<svg viewBox=\"0 0 1 1\">%1</svg>").arg(padding)}});
        file.insert("textures", big);
        const auto read = readKeysFx(bytesOf(file));
        QVERIFY(!read.effect);
        QVERIFY(read.why.contains("128"));
    }

    void textureNamesAreSmallAndUnique()
    {
        for (const char *id : {"", "Sky", "has space", "a_b", "../x", "this-name-is-too-long"}) {
            QJsonObject file = texturesFile();
            file.insert("textures", QJsonArray{QJsonObject{{"id", id}, {"svg", SkySvg}}});
            file.insert("keyframes", QJsonArray{QJsonObject{{"at", 0}, {"colour", "#000040"}}});
            QVERIFY2(!readKeysFx(bytesOf(file)).effect, id);
        }
        QJsonObject file = texturesFile();
        file.insert("textures", QJsonArray{QJsonObject{{"id", "sky"}, {"svg", SkySvg}}, QJsonObject{{"id", "sky"}, {"svg", SkySvg}}});
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aKeyframeCannotNameATextureTheFileDoesNotHave()
    {
        QJsonObject file = texturesFile();
        QJsonArray frames = file.value("keyframes").toArray();
        QJsonObject first = frames.at(0).toObject();
        first.insert("texture", "other");
        frames.replace(0, first);
        file.insert("keyframes", frames);
        const auto read = readKeysFx(bytesOf(file));
        QVERIFY(!read.effect);
        QVERIFY(read.why.contains("keyframe number 1"));
        first.insert("texture", 5);
        frames.replace(0, first);
        file.insert("keyframes", frames);
        QVERIFY(!readKeysFx(bytesOf(file)).effect);
    }

    void aFileThatWouldGrowPastTheLimitWhenEscapedIsNotWritten()
    {
        // A line break is one byte in the SVG and two in the JSON (\n): a texture of 127 KiB of them passes check(), but the file would be larger than 256 KiB.
        KeysFx effect = readKeysFx(bytesOf(texturesFile())).effect.value_or(KeysFx{});
        effect.textures[0].svg = "<svg viewBox=\"0 0 1 1\">" + std::string(MaxKeysFxTextureBytes - 100, '\n') + "</svg>";
        QCOMPARE(check(effect).error, KeysFxError::Ok);
        QVERIFY(encodeKeysFx(effect).isEmpty());
        effect.textures[0].svg = "<svg viewBox=\"0 0 1 1\">" + std::string(MaxKeysFxTextureBytes / 4, '\n') + "</svg>";
        const QByteArray written = encodeKeysFx(effect);
        QVERIFY(!written.isEmpty());
        QVERIFY(readKeysFx(written).effect.has_value());
    }

    void theExampleOfTheDocumentationIsAcceptedAsItIsWritten()
    {
        // The same text as docs/KEYS_FX.md ("Playing an effect"): a person copies it, so it has to be a good file.
        const QByteArray example = R"({ "format": "galleon-keys-fx", "version": 1, "name": "Ocean", "duration": 10, "loop": true,
  "keyframes": [ {"at": 0, "colour": "#000040", "blend": "fade"}, {"at": 5, "colour": "#0030a0", "blend": "fade"} ],
  "instructions": [ {"on": "keypress", "do": "ripple", "colour": "#80c0ff", "speed": 300, "width": 40, "duration": 1.2} ] })";
        const auto read = readKeysFx(example);
        QVERIFY2(read.effect.has_value(), qPrintable(read.why));
    }
};

QTEST_APPLESS_MAIN(TestKeysFxFile)
#include "test_keysfxfile.moc"
