# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later
"""The user guide (site/guide.html), in its first version: published without a link to it for now.

Four articles (the four languages of the site) that say the same thing: the same sections, the same pictures, each picture present and described. The page is not
linked from the other pages nor listed in the sitemap, and it asks search engines not to index it, until the owner decides to link it.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SITE = ROOT / 'site'
PAGE = (SITE / 'guide.html').read_text(encoding='utf-8')
LANGUAGES = ('en', 'fr', 'de', 'es')


def articles(html):
    return {lang: body for lang, body in re.findall(r'<article lang="(\w+)">(.*?)</article>', html, flags=re.S)}


def section_ids(body, lang):
    return re.findall(r'<h2 id="([\w-]+)-' + lang + '">', body)


class GuidePageTests(unittest.TestCase):
    def test_the_four_languages_have_the_same_sections_in_the_same_order(self):
        found = articles(PAGE)
        self.assertEqual(sorted(found), sorted(LANGUAGES))
        reference = section_ids(found['en'], 'en')
        self.assertGreaterEqual(len(reference), 6)
        for lang in LANGUAGES:
            self.assertEqual(section_ids(found[lang], lang), reference, lang)

    def test_every_link_of_the_contents_leads_to_a_section_of_its_language(self):
        for lang, body in articles(PAGE).items():
            targets = re.findall(r'<li><a href="#([\w-]+)">', body)
            self.assertEqual(sorted(targets), sorted(f'{i}-{lang}' for i in section_ids(body, lang)), lang)

    def test_every_picture_exists_in_every_language_with_a_description(self):
        pictures = {}
        for lang, body in articles(PAGE).items():
            found = re.findall(r'<img class="guide-shot" src="([^"]+)"[^>]*alt="([^"]+)"', body)
            self.assertGreaterEqual(len(found), 5, lang)
            pictures[lang] = [source for source, _ in found]
            for source, alt in found:
                self.assertTrue((SITE / source).is_file(), source)
                self.assertGreater(len(alt), 10, source)
        for lang in LANGUAGES:
            self.assertEqual(pictures[lang], pictures['en'], lang)

    def test_the_guide_is_not_linked_nor_listed_nor_indexed_for_now(self):
        self.assertIn('<meta name="robots" content="noindex">', PAGE)
        self.assertNotIn('guide.html', (SITE / 'sitemap.xml').read_text(encoding='utf-8'))
        for other in SITE.glob('*.html'):
            if other.name != 'guide.html':
                self.assertNotIn('guide.html', other.read_text(encoding='utf-8'), other.name)


if __name__ == '__main__':
    unittest.main()
