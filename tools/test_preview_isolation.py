# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later
"""The preview of a game profile has no path to the keyboard: its source cannot include, or call, anything that writes or sends."""
import re
import unittest
from pathlib import Path

BOSUN = Path(__file__).resolve().parent.parent / "bosun"
PREVIEW_SOURCES = ["KeysFxPreviewer.h", "KeysFxPreviewer.cpp", "KeysFxSampling.h", "KeysFxSampling.cpp"]

# What would let a preview change what the keyboard shows: the daemon's lighting, the local IPC, D-Bus, any other channel,
# and the library functions that write or play a file.
FORBIDDEN_INCLUDES = ["QtDBus", "QDBus", "QLocalSocket", "QTcpSocket", "QNetwork", "QProcess", "LocalControl", "KeysFxApplier",
                      "LightingController", "DaemonStatus", "KeysFxStore", "KeysFxEditor", "Transport", "StreamDeck", "keyboard/Keyboard"]
FORBIDDEN_CALLS = ["saveKeysFx", "useKeysFx", "stopKeysFx", "replaceKeysFx", "removeKeysFx", "createKeysFx", "importKeysFx",
                   "activeKeysFxPath", "QSaveFile", "QDBusInterface", "sendLocalCommand", "setGameEffect"]


def code(name: str) -> str:
    """The file without its comments (a comment may say what the code must not do)."""
    text = (BOSUN / name).read_text(encoding="utf-8")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


class PreviewIsolation(unittest.TestCase):
    def test_the_preview_includes_nothing_that_talks_to_the_daemon_or_the_keyboard(self):
        for name in PREVIEW_SOURCES:
            includes = re.findall(r"#include\s*[<\"]([^>\"]+)[>\"]", code(name))
            for include in includes:
                for forbidden in FORBIDDEN_INCLUDES:
                    self.assertNotIn(forbidden, include, f"{name} includes {include}")

    def test_the_preview_calls_nothing_that_writes_a_file_or_plays_an_effect(self):
        for name in PREVIEW_SOURCES:
            text = code(name)
            for forbidden in FORBIDDEN_CALLS:
                self.assertNotIn(forbidden, text, f"{name} uses {forbidden}")

    def test_the_guard_sees_a_forbidden_include_and_call(self):
        # a check that never fails checks nothing: the same rules applied to a text that breaks them
        bad = '#include <QtDBus/QDBusInterface>\nvoid f() { useKeysFx(a, b); }'
        self.assertTrue(any(f in bad for f in FORBIDDEN_INCLUDES))
        self.assertTrue(any(f in bad for f in FORBIDDEN_CALLS))

    def test_every_source_the_guard_names_exists(self):
        for name in PREVIEW_SOURCES:
            self.assertTrue((BOSUN / name).is_file(), name)


if __name__ == "__main__":
    unittest.main()
