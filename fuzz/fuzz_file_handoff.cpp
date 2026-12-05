// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <FileHandoff.h>

#include <QByteArray>
#include <QDir>

#include <cstddef>
#include <cstdint>

// The message another program writes to the socket of a running Bosun comes from anybody of the same user: no input may crash the parser, whatever it accepts is a path
// that passes the rules of the hand-over (absolute, ends in .keys-fx, no control character, at most 4096 bytes), and a message made from an accepted path is accepted again
// as the same path.
// Run: ./fuzz_file_handoff -max_total_time=60
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    const QByteArray message(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    const auto path = bosun::pathFromHandoff(message);
    if (!path)
        return 0;
    if (!bosun::isHandoffPath(*path) || path->toUtf8().size() > bosun::MaxHandoffPathBytes || !QDir::isAbsolutePath(*path))
        __builtin_trap(); // accepted, and not within the rules
    const auto again = bosun::pathFromHandoff(bosun::handoffMessage(*path));
    if (!again || *again != *path)
        __builtin_trap(); // an accepted path does not survive being sent
    return 0;
}
