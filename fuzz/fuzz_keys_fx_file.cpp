// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <KeysFxFile.h>

#include <QByteArray>

#include <cmath>
#include <cstddef>
#include <cstdint>

// A keys effect file comes from somebody else: no input may crash the reader, whatever it accepts passes the check of the model and respects every limit,
// reading what was written gives the same effect, and the colour at any time is a colour (never a read outside the lists).
// Run: ./fuzz_keys_fx_file -max_total_time=60
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    using namespace galleond;
    using namespace galleon::keyboard;
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    const KeysFxRead read = readKeysFx(bytes);
    if (!read.effect) {
        if (read.why.isEmpty())
            __builtin_trap(); // a refusal without a reason
        return 0;
    }
    const KeysFx &effect = *read.effect;
    if (check(effect).error != KeysFxError::Ok || effect.keyframes.size() > MaxKeysFxKeyframes || effect.instructions.size() > MaxKeysFxInstructions || effect.textures.size() > MaxKeysFxTextures
        || size > MaxKeysFxFileBytes || !(effect.duration > 0.0) || effect.duration > MaxKeysFxSeconds)
        __builtin_trap(); // accepted, and not within the limits
    const QByteArray written = encodeKeysFx(effect);
    // A file with textures that is near the limit can be larger once written indented and escaped again: it is then not written (and not imported), never cut.
    if (written.isEmpty() && !effect.textures.empty() && size > MaxKeysFxFileBytes / 2)
        return 0;
    const KeysFxRead again = readKeysFx(written);
    if (written.isEmpty() || !again.effect || !(*again.effect == effect))
        __builtin_trap(); // does not survive being written and read again
    for (const double seconds : {0.0, 0.5, effect.duration, effect.duration * 2.5, 1.0e9, -1.0, std::nan("")})
        static_cast<void>(keysFxColourAt(effect, seconds));
    return 0;
}
