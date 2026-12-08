// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <ScreensaverFollowAccess.h>

#include <QByteArray>

#include <cstddef>
#include <cstdint>

// screensaver-follow.json is read from disk, so it is untrusted: no input may crash the reader, what it accepts stays within the bounds, and it survives
// being written and read again unchanged.
// Run: ./fuzz_screensaver_follow -max_total_time=60
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    using namespace galleond;
    const QByteArray bytes(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    const auto choice = parseScreensaverFollowChoice(bytes);
    if (!choice)
        return 0;
    if (choice->variation < 0 || choice->variation > MaxFollowVariationPercent)
        __builtin_trap();
    const auto again = parseScreensaverFollowChoice(encodeScreensaverFollowChoice(*choice));
    if (!again || !(*again == *choice))
        __builtin_trap();
    return 0;
}
