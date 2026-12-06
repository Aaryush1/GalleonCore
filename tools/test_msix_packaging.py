# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later
"""The test MSIX: what its manifest asks for, and that its private key and the package never reach a release."""
import re
import subprocess
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MSIX = ROOT / "tools/packaging/windows/msix"
MANIFEST = (MSIX / "AppxManifest.xml.in").read_text(encoding="utf-8")
SCRIPT = (MSIX / "build-msix.ps1").read_text(encoding="utf-8")
WORKFLOW = (ROOT / ".github/workflows/windows-core.yml").read_text(encoding="utf-8")
NS = {
    "m": "http://schemas.microsoft.com/appx/manifest/foundation/windows10",
    "uap": "http://schemas.microsoft.com/appx/manifest/uap/windows10",
    "uap3": "http://schemas.microsoft.com/appx/manifest/uap/windows10/3",
    "desktop": "http://schemas.microsoft.com/appx/manifest/desktop/windows10",
    "rescap": "http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities",
}
TREE = ET.fromstring(MANIFEST.split("-->", 1)[1])


class Manifest(unittest.TestCase):
    def test_the_only_capability_is_run_full_trust_like_the_installed_program(self):
        names = [c.get("Name") for c in TREE.iter() if c.tag.endswith("Capability")]
        self.assertEqual(names, ["runFullTrust"])

    def test_the_values_the_script_fills_in_are_the_only_placeholders(self):
        self.assertEqual(sorted(set(re.findall(r"@[A-Z_]+@", MANIFEST))), ["@IDENTITY_NAME@", "@PUBLISHER@", "@PUBLISHER_DISPLAY_NAME@", "@VERSION@"])
        for name in ("@IDENTITY_NAME@", "@PUBLISHER@", "@VERSION@", "@PUBLISHER_DISPLAY_NAME@"):
            self.assertIn(f".Replace('{name}'", SCRIPT)

    def test_each_executable_is_a_program_of_the_payload_that_setup_installs(self):
        nsis = (ROOT / "tools/packaging/windows/galleoncore.nsi").read_text(encoding="utf-8")
        for app in TREE.findall(".//m:Application", NS):
            executable = app.get("Executable").replace("\\", "/")
            self.assertIn(executable.split("/")[-1], nsis, executable)
            self.assertIn(f"'{executable.replace('/', chr(92))}'", SCRIPT, executable)

    def test_the_daemon_starts_at_sign_in_only_if_the_person_turns_it_on(self):
        tasks = TREE.findall(".//desktop:StartupTask", NS)
        self.assertEqual([t.get("TaskId") for t in tasks], ["GalleonCoreDaemon"])
        self.assertEqual(tasks[0].get("Enabled"), "false")

    def test_both_file_types_of_the_classic_setup_open_bosun_with_the_file_as_its_argument(self):
        types = {t.text: t.get("ContentType") for t in TREE.findall(".//uap:FileType", NS)}
        self.assertEqual(types, {".keys-fx": "application/x-galleoncore-keys-fx", ".gctheme": "application/x-galleoncore-theme"})
        associations = TREE.findall(".//uap3:FileTypeAssociation", NS)
        self.assertEqual(len(associations), 2)
        for association in associations:
            self.assertEqual(association.get("Parameters"), '"%1"')  # the file is the argument, as the open verb of the classic Setup

    def test_every_logo_of_the_manifest_exists(self):
        for logo in re.findall(r'Assets\\([A-Za-z0-9.\-]+\.png)', MANIFEST):
            self.assertTrue((MSIX / "assets" / logo).is_file(), logo)

    def test_the_ci_package_is_a_newer_version_each_time_and_a_store_package_keeps_revision_zero(self):
        # Windows refuses to install the same version again until the package is uninstalled (seen on the owner's machine).
        self.assertRegex(SCRIPT, r'\[int\]\$Revision = 0')
        self.assertIn('"$Version.$Revision"', SCRIPT)
        self.assertNotIn('"$Version.0"', SCRIPT)
        self.assertIn("-Revision ([int]$env:GITHUB_RUN_NUMBER)", WORKFLOW)

    def test_each_file_type_has_its_own_icon_like_the_setup_not_the_application_logo(self):
        # Without uap:Logo, Explorer showed the application logo for .keys-fx and .gctheme files.
        associations = re.findall(r'<uap3:FileTypeAssociation .*?</uap3:FileTypeAssociation>', MANIFEST, re.S)
        self.assertEqual(len(associations), 2)
        logos = [re.search(r'<uap:Logo>Assets\\([^<]+)</uap:Logo>', block) for block in associations]
        self.assertTrue(all(logos))
        self.assertEqual(len({m.group(1) for m in logos}), 2)


class Artifact(unittest.TestCase):
    def test_the_script_and_the_manifest_are_not_ignored_by_git_so_the_ci_has_them(self):
        # `*build-*` in .gitignore once hid build-msix.ps1: the CI checkout did not have it.
        for name in ("build-msix.ps1", "AppxManifest.xml.in"):
            path = (MSIX / name).relative_to(ROOT).as_posix()
            ignored = subprocess.run(["git", "check-ignore", "-q", path], cwd=ROOT, check=False).returncode == 0
            self.assertFalse(ignored, path)

    def test_the_private_key_is_deleted_and_only_the_public_certificate_leaves(self):
        self.assertIn("finally", SCRIPT)
        self.assertRegex(SCRIPT, r"Remove-Item \$work -Recurse")
        self.assertRegex(SCRIPT, r"Remove-Item \"Cert:\\CurrentUser\\My\\\$thumbprint\"")
        self.assertIn("Export-Certificate", SCRIPT)
        self.assertIn("'*.pfx'", SCRIPT)  # the output is checked for a private key
        self.assertNotRegex(SCRIPT, r"Write-(Host|Output)[^\n]*\$password")

    def test_the_workflow_keeps_the_package_as_a_short_lived_artifact_only(self):
        block = WORKFLOW.split("name: windows-msix-test", 1)[1].split("- name:", 1)[0]
        paths = [line.strip() for line in block.split("path: |", 1)[1].split("if-no-files-found", 1)[0].strip().splitlines()]
        self.assertEqual(paths, ["msix/*.msix", "msix/*.cer", "msix/Windows-MSIX-SHA256SUMS"])
        self.assertRegex(block, r"retention-days: \d+")

    def test_no_release_workflow_takes_the_package(self):
        for workflow in (ROOT / ".github/workflows").glob("*.yml"):
            if workflow.name == "windows-core.yml":
                continue
            text = workflow.read_text(encoding="utf-8")
            self.assertNotIn("windows-msix-test", text, workflow.name)
            self.assertNotRegex(text, r"\.msix", workflow.name)


if __name__ == "__main__":
    unittest.main()
