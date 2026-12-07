# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later
"""A fuzz target lists the sources it compiles itself: one that takes GameKeysConfig.cpp must also take what it calls."""
import re
import unittest
from pathlib import Path

FUZZ_CMAKE = (Path(__file__).resolve().parent.parent / "fuzz" / "CMakeLists.txt").read_text(encoding="utf-8")


class FuzzSources(unittest.TestCase):
    def test_every_target_that_compiles_the_game_profile_parser_also_compiles_the_file_name_rule(self):
        # GameKeysConfig.cpp calls isSafeKeysFxFileName (KeysFxFileName.cpp): a target without it fails to link, which only the
        # sanitizer build (and so the CI) shows.
        blocks = re.findall(r"add_executable\((\w+)(.*?)\n\)", FUZZ_CMAKE, re.S)
        users = [name for name, body in blocks if "daemon/GameKeysConfig.cpp" in body]
        self.assertGreaterEqual(len(users), 2, users)
        for name, body in blocks:
            if name in users:
                self.assertIn("daemon/KeysFxFileName.cpp", body, name)


if __name__ == "__main__":
    unittest.main()
