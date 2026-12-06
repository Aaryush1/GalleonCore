# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later
"""The public page of the keyboard effects: its four languages, its download and the way to it."""
import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SITE = ROOT / "site"
PAGE = (SITE / "keys-fx.html").read_text(encoding="utf-8")
PRESETS = ["Ocean", "Embers", "Aurora", "Calm", "Breathing", "RGB cycle"]


class KeysFxPage(unittest.TestCase):
    def test_the_page_has_one_article_per_language(self):
        self.assertEqual(re.findall(r'<article lang="(\w+)">', PAGE), ["en", "fr", "de", "es"])

    def test_every_language_names_every_effect_shipped_with_bosun(self):
        for article in PAGE.split("<article")[1:]:
            for name in PRESETS:
                self.assertIn(f"<strong>{name}</strong>", article, name)

    def test_the_page_is_in_the_sitemap_and_the_other_pages_link_to_it(self):
        self.assertIn("https://galleoncore.xyz/keys-fx.html", (SITE / "sitemap.xml").read_text(encoding="utf-8"))
        for name in ["index", "themes", "theme-format", "openrgb", "key-signals", "privacy", "terms"]:
            self.assertIn('href="keys-fx.html"', (SITE / f"{name}.html").read_text(encoding="utf-8"), name)

    def test_every_download_of_the_page_is_a_keys_fx_file_that_exists_with_the_right_format(self):
        links = re.findall(r'href="(effects/[^"]+)" download', PAGE)
        self.assertEqual(sorted(set(links)), ["effects/OnTheBeach.keys-fx", "effects/Respiration.keys-fx"])
        self.assertEqual(len(links), 8)  # two per language
        for link in set(links):
            self.assertTrue(link.endswith(".keys-fx"), link)
            effect = json.loads((SITE / link).read_text(encoding="utf-8"))
            self.assertEqual(effect["format"], "galleon-keys-fx")

    def test_bosun_links_to_the_page_it_publishes(self):
        panel = (ROOT / "bosun/qml/KeysFxPanel.qml").read_text(encoding="utf-8")
        self.assertIn("https://galleoncore.xyz/keys-fx.html", panel)


if __name__ == "__main__":
    unittest.main()
