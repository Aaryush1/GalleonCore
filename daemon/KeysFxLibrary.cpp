// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxLibrary.h"

#include "AtomicFile.h"
#include "KeysFxFile.h"

#include <galleon/keyboard/SvgTexture.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace galleond {

namespace {

using galleon::keyboard::KeysFx;
using galleon::keyboard::KeysFxBlend;
using galleon::keyboard::KeysFxInstruction;
using galleon::keyboard::KeysFxKeyframe;
using galleon::keyboard::KeysFxReaction;
using galleon::keyboard::Rgb;

constexpr int MaxNameChars = 48;

// The bytes of a file of the folder, at most one more than the limit of a file (so that a longer one is refused by the reader and never read in full).
QByteArray readLimited(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.read(static_cast<qint64>(galleon::keyboard::MaxKeysFxFileBytes) + 1);
}

QString activePath(const QString &folder)
{
    return QDir(folder).filePath(QString::fromLatin1(ActiveKeysFxFileName));
}

KeysFx preset(const char *name, double duration, std::vector<KeysFxKeyframe> keyframes, std::vector<KeysFxInstruction> instructions)
{
    KeysFx effect;
    effect.name = name;
    effect.duration = duration;
    effect.keyframes = std::move(keyframes);
    effect.instructions = std::move(instructions);
    return effect;
}

KeysFxInstruction glowOf(Rgb colour)
{
    KeysFxInstruction instruction;
    instruction.reaction = KeysFxReaction::Glow;
    instruction.colour = colour;
    return instruction;
}

KeysFxInstruction rippleOf(Rgb colour)
{
    KeysFxInstruction instruction;
    instruction.reaction = KeysFxReaction::Ripple;
    instruction.colour = colour;
    return instruction;
}

} // namespace

bool isSafeKeysFxFileName(const QString &file)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[a-z0-9][a-z0-9-]{0,%1}\\.keys-fx\\z").arg(MaxNameChars - 1));
    return pattern.match(file).hasMatch() && file != QString::fromLatin1(ActiveKeysFxFileName);
}

QString keysFxFileNameFor(const std::string &name)
{
    QString stem;
    for (const char c : name) {
        const auto byte = static_cast<unsigned char>(c);
        const QChar character = QChar(byte).toLower();
        stem += (byte < 128 && character.isLetterOrNumber()) ? character : QLatin1Char('-');
    }
    while (stem.startsWith(QLatin1Char('-')))
        stem.remove(0, 1);
    stem = stem.left(MaxNameChars - 8); // room for a number
    while (stem.endsWith(QLatin1Char('-')))
        stem.chop(1);
    if (stem.isEmpty())
        stem = QStringLiteral("effect");
    return stem + QStringLiteral(".keys-fx");
}

QList<KeysFxEntry> listKeysFxLibrary(const QString &folder)
{
    QList<KeysFxEntry> entries;
    const QDir directory(folder);
    const QByteArray active = readLimited(activePath(folder));
    const auto names = directory.entryList({QStringLiteral("*.keys-fx")}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    int looked = 0;
    for (const QString &file : names) {
        if (!isSafeKeysFxFileName(file))
            continue; // the active copy, and anything this code would not have written itself: not listed
        if (++looked > MaxKeysFxLibraryFiles)
            break;
        KeysFxEntry entry;
        entry.file = file;
        const QByteArray bytes = readLimited(directory.filePath(file));
        const auto read = readKeysFx(bytes);
        entry.usable = read.effect.has_value();
        entry.why = read.why;
        if (read.effect) {
            entry.name = QString::fromStdString(read.effect->name);
            entry.active = !active.isEmpty() && bytes == active;
        }
        entries.push_back(entry);
    }
    std::ranges::sort(entries, [](const KeysFxEntry &a, const KeysFxEntry &b) {
        const int order = QString::compare(a.name, b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.file < b.file;
    });
    return entries;
}

QString useKeysFx(const QString &folder, const QString &file)
{
    if (!isSafeKeysFxFileName(file))
        return QStringLiteral("this is not the file of an effect");
    const QByteArray bytes = readLimited(QDir(folder).filePath(file));
    if (bytes.isEmpty())
        return QStringLiteral("the file of the effect cannot be read");
    const auto read = readKeysFx(bytes);
    if (!read.effect)
        return QStringLiteral("this effect cannot be used: %1").arg(read.why);
    QString error;
    if (!writeFileAtomically(activePath(folder), bytes, std::nullopt, &error))
        return QStringLiteral("the effect could not be written: %1").arg(error);
    return {};
}

QString stopKeysFx(const QString &folder)
{
    const QString path = activePath(folder);
    if (!QFile::exists(path))
        return {};
    return QFile::remove(path) ? QString() : QStringLiteral("the effect could not be stopped (its file cannot be removed)");
}

QString saveKeysFx(const QString &folder, const KeysFx &effect, QString *file)
{
    const QByteArray bytes = encodeKeysFx(effect); // empty for an effect that does not pass check()
    if (bytes.isEmpty())
        return QStringLiteral("this effect is not valid");
    if (listKeysFxLibrary(folder).size() >= MaxKeysFxLibraryFiles)
        return QStringLiteral("there are already %1 effects: remove one first").arg(MaxKeysFxLibraryFiles);
    const QString wanted = keysFxFileNameFor(effect.name);
    const QString stem = wanted.chopped(QStringLiteral(".keys-fx").size());
    const QDir directory(folder);
    QString chosen = wanted;
    for (int number = 2; directory.exists(chosen) && number < 1000; ++number)
        chosen = QStringLiteral("%1-%2.keys-fx").arg(stem).arg(number);
    if (directory.exists(chosen))
        return QStringLiteral("no free name for this effect");
    QString error;
    if (!writeFileAtomically(directory.filePath(chosen), bytes, std::nullopt, &error))
        return QStringLiteral("the effect could not be written: %1").arg(error);
    if (file != nullptr)
        *file = chosen;
    return {};
}

QString removeKeysFx(const QString &folder, const QString &file)
{
    if (!isSafeKeysFxFileName(file))
        return QStringLiteral("this is not the file of an effect");
    const QString path = QDir(folder).filePath(file);
    if (!QFile::exists(path))
        return {};
    return QFile::remove(path) ? QString() : QStringLiteral("the effect could not be removed");
}

QString loadKeysFx(const QString &folder, const QString &file, KeysFx *effect)
{
    if (!isSafeKeysFxFileName(file))
        return QStringLiteral("this is not the file of an effect");
    const QByteArray bytes = readLimited(QDir(folder).filePath(file));
    if (bytes.isEmpty())
        return QStringLiteral("the file of the effect cannot be read");
    const auto read = readKeysFx(bytes);
    if (!read.effect)
        return QStringLiteral("this effect cannot be used: %1").arg(read.why);
    if (effect != nullptr)
        *effect = *read.effect;
    return {};
}

QString replaceKeysFx(const QString &folder, const QString &file, const KeysFx &effect)
{
    if (!isSafeKeysFxFileName(file))
        return QStringLiteral("this is not the file of an effect");
    const QDir directory(folder);
    if (!directory.exists(file))
        return QStringLiteral("this effect is not in the list any more");
    const QByteArray bytes = encodeKeysFx(effect); // empty for an effect that does not pass check()
    if (bytes.isEmpty())
        return QStringLiteral("this effect is not valid");
    QString error;
    if (!writeFileAtomically(directory.filePath(file), bytes, std::nullopt, &error))
        return QStringLiteral("the effect could not be written: %1").arg(error);
    return {};
}

QString readKeysFxFile(const QString &source, KeysFx *effect)
{
    const QFileInfo info(source);
    if (!info.isFile()) // not a folder, a device or a pipe (a pipe could block the window)
        return QStringLiteral("this is not a file");
    if (info.size() > static_cast<qint64>(galleon::keyboard::MaxKeysFxFileBytes))
        return QStringLiteral("this file is too big for an effect");
    const QByteArray bytes = readLimited(source);
    if (bytes.isEmpty())
        return QStringLiteral("the file cannot be read");
    auto read = readKeysFx(bytes);
    if (!read.effect)
        return QStringLiteral("this is not an effect that can be used: %1").arg(read.why);
    if (effect != nullptr)
        *effect = std::move(*read.effect);
    return {};
}

bool keysFxNameIsTaken(const QString &folder, const std::string &name)
{
    const QString wanted = QString::fromStdString(name);
    const auto entries = listKeysFxLibrary(folder);
    return std::any_of(entries.begin(), entries.end(), [&wanted](const KeysFxEntry &entry) {
        return entry.usable && entry.name.compare(wanted, Qt::CaseInsensitive) == 0;
    });
}

std::string keysFxFreeName(const QString &folder, const std::string &name)
{
    if (!keysFxNameIsTaken(folder, name))
        return name;
    for (int number = 2; number < 1000; ++number) {
        const std::string suffix = " (" + std::to_string(number) + ")";
        const std::string candidate = name.substr(0, galleon::keyboard::MaxKeysFxNameBytes - suffix.size()) + suffix;
        if (!keysFxNameIsTaken(folder, candidate))
            return candidate;
    }
    return name; // no free number: saveKeysFx still never writes over a file
}

QString importKeysFx(const QString &folder, const QString &source, QString *file)
{
    KeysFx effect;
    QString why = readKeysFxFile(source, &effect);
    if (!why.isEmpty())
        return why;
    return saveKeysFx(folder, effect, file);
}

QString readSvgTextureFile(const QString &path, std::string *svg)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return QStringLiteral("this is not a file");
    if (info.size() > static_cast<qint64>(galleon::keyboard::MaxSvgTextureBytes))
        return QStringLiteral("this picture is too big for a texture (at most %1 KiB)").arg(galleon::keyboard::MaxSvgTextureBytes / 1024);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QStringLiteral("the file cannot be read");
    const QByteArray bytes = file.read(static_cast<qint64>(galleon::keyboard::MaxSvgTextureBytes) + 1);
    if (bytes.isEmpty())
        return QStringLiteral("the file is empty");
    if (svg != nullptr)
        *svg = bytes.toStdString();
    return {};
}

QString exportKeysFx(const QString &folder, const QString &file, const QString &destination)
{
    KeysFx effect;
    QString why = loadKeysFx(folder, file, &effect);
    if (!why.isEmpty())
        return why;
    const QFileInfo target(destination);
    if (!destination.endsWith(QStringLiteral(".keys-fx"), Qt::CaseInsensitive) || target.fileName().size() <= 8)
        return QStringLiteral("the file of an effect must be named something.keys-fx");
    if (target.isDir() || target.absoluteFilePath() == QFileInfo(activePath(folder)).absoluteFilePath())
        return QStringLiteral("an effect cannot be saved there");
    const QByteArray bytes = encodeKeysFx(effect);
    if (bytes.isEmpty())
        return QStringLiteral("this effect is not valid");
    QString error;
    if (!writeFileAtomically(destination, bytes, std::nullopt, &error))
        return QStringLiteral("the effect could not be written: %1").arg(error);
    return {};
}

QString createKeysFx(const QString &folder, QString *file)
{
    using Step = KeysFxBlend;
    return saveKeysFx(folder, preset("My effect", 10.0, {{0.0, {0, 32, 96}, Step::Fade}, {5.0, {0, 96, 160}, Step::Fade}}, {}), file);
}

std::vector<KeysFx> keysFxPresets()
{
    using Step = KeysFxBlend;
    return {
        preset("Ocean", 10.0, {{0.0, {0, 0, 64}, Step::Fade}, {5.0, {0, 48, 160}, Step::Fade}}, {glowOf({64, 128, 255}), rippleOf({128, 192, 255})}),
        preset("Embers", 8.0, {{0.0, {64, 8, 0}, Step::Fade}, {3.0, {160, 40, 0}, Step::Fade}, {5.0, {96, 16, 0}, Step::Fade}}, {glowOf({255, 160, 40})}),
        preset("Aurora", 12.0, {{0.0, {0, 64, 32}, Step::Fade}, {4.0, {32, 16, 96}, Step::Fade}, {8.0, {0, 96, 64}, Step::Fade}}, {rippleOf({160, 255, 200})}),
        preset("Calm", 1.0, {{0.0, {16, 16, 32}, Step::Step}}, {}),
        preset("Breathing", 6.0, {{0.0, {16, 16, 24}, Step::Fade}, {3.0, {200, 200, 255}, Step::Fade}}, {}),
        // each colour fades to the next, and the last one back to the first when the effect repeats
        preset("RGB cycle", 12.0,
               {{0.0, {255, 0, 0}, Step::Fade}, {2.0, {255, 255, 0}, Step::Fade}, {4.0, {0, 255, 0}, Step::Fade},
                {6.0, {0, 255, 255}, Step::Fade}, {8.0, {0, 0, 255}, Step::Fade}, {10.0, {255, 0, 255}, Step::Fade}},
               {}),
    };
}

} // namespace galleond
