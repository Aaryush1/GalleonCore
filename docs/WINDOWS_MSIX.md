<!--
SPDX-FileCopyrightText: 2026 Paul Woisard
SPDX-License-Identifier: GPL-3.0-or-later
-->

# GalleonCore as an MSIX (test package, then the Microsoft Store)

Decision of the owner (6 December 2026): GalleonCore keeps **both** ways to install on Windows. The classic `Setup.exe` stays as it is. An MSIX is
prepared before 1.0.0, tested on the owner's physical Galleon 100 SD, and **submitted to the Microsoft Store after 1.0.0 is out**. The Store is one more
channel, not a replacement, and its certification must never hold back the release of 1.0.0.

## What exists now

- `tools/packaging/windows/msix/AppxManifest.xml.in` and `build-msix.ps1` build a **test package** from the same deployed payload as Setup (the `staging`
  folder of `windows-core.yml`): one build chain, two packagers.
- The package is signed with a **throw-away self-signed certificate** created in the script. The private key lives in a temporary folder with a random
  password, signs once, and is deleted (and removed from the certificate store) in a `finally`, whatever happens. Only the `.msix`, the **public**
  certificate `GalleonCore-test-signing.cer` and a SHA-256 list leave the script; it fails if a private key is in its output.
- The CI step uploads them as the artifact **`windows-msix-test`** (14 days) and nothing else. `linux-release.yml` downloads `windows-desktop-x86_64` only,
  so the package and the certificate are never attached to a release. `tools/test_msix_packaging.py` checks this, the manifest and the key handling.
- The step is `continue-on-error` for now: Setup does not wait for a package that has not been validated yet. It becomes blocking once the test
  on a real machine passes.

## Test on a machine (owner)

1. Uninstall the classic version (Setup) first: both use the same per-user endpoints and instance locks, so they must not run side by side.
2. From the artifact, trust the test certificate (administrator PowerShell):
   `Import-Certificate -FilePath .\GalleonCore-test-signing.cer -CertStoreLocation Cert:\LocalMachine\TrustedPeople`
3. Install the package: double-click the `.msix`, or `Add-AppxPackage .\GalleonCore-<version>-Windows-x86_64-test.msix`.
4. When done, remove the package (Settings, Apps) and the certificate (`certmgr`, Trusted People): the certificate has no other use.
   Every CI run makes a **new** certificate: trust the one that goes with the package you install.

## What changes between the classic install and the MSIX

| Subject | Classic Setup | MSIX | State |
| --- | --- | --- | --- |
| Start at sign-in | `HKCU\...\Run` for galleond and `galleon-bosun --minimized` (a box of the Setup) | a **startup task** of galleond (`GalleonCoreDaemon`), **off by default**, turned on by the person in Windows Settings, Apps, Startup; a startup task cannot pass `--minimized` | galleond: in the manifest. Bosun at sign-in: to design (detect the startup activation) |
| Configuration and data | real `%APPDATA%` / `%LOCALAPPDATA%` | Windows **redirects the writes** of a packaged program to the folder of the package; Bosun and galleond share it (same package), other programs do not see it | to check on the machine (where pages, effects, themes and logs end up); the diagnostic log path of `docs/WINDOWS_ACCEPTANCE.md` changes |
| Uninstall | keeps personal data (tested in CI) | the redirected data **is removed with the package** (Store behaviour) | to check, and to say to the person; a way to export before uninstalling may be needed |
| Bosun and galleond talk | per-user local IPC, name derived from the SID | same mechanism, same user: nothing in the package forbids it | to check on the machine |
| HID (keyboard, module) | opened by hidapi | a full-trust package is not sandboxed for HID (the `runFullTrust` capability, no device capability) | **the main point of the test on the physical Galleon 100 SD** |
| Updates | Bosun's Updates panel, GitHub releases | the Store updates the package; Bosun must **not** offer GitHub updates (as for DEB/RPM from a repository: `UpdateChecker::packageManaged`) | done (6 December 2026, code and tests, not yet seen on the machine): `bosun/PackageIdentity` asks `GetCurrentPackageFullName`; with an identity, `UpdateChecker` is package-managed (no GitHub request, no notification, status "This installation is a Windows package: Windows updates it, not Bosun.") |
| Stopping before an update | the Setup asks Bosun and galleond to stop through the per-user IPC and waits | Windows closes the processes of the package itself to update it | to check that galleond leaves the keyboard in a good state when it is ended this way |
| File types | `HKCU\Software\Classes` (ProgIDs) | `windows.fileTypeAssociation` in the manifest, same MIME types, verb `open "%1"` | in the manifest; to check by double-clicking the files |
| Signature | none yet (SmartScreen warning) | Store: signed by Microsoft; test package: self-signed, must be trusted by hand | Store signature only at submission |
| Capabilities | all of the user's | `runFullTrust` only | in the manifest |

## Order of work

1. (this change) the test package, its artifact, its tests, this page.
2. Package identity in the program: no GitHub update offer in a package (done); still to do: startup of Bosun, and the paths and logs seen from the package.
3. The test on the physical keyboard (owner), including uninstall, kept settings and the absence of regression of the classic Setup.
4. After 1.0.0: reserve the name in Partner Center, put the identity it gives in the manifest, submit; the site and the GitHub release get the links
   (the page of the Store and the link that opens the Microsoft Store application) **only once the application is accepted and available**.
   At that moment the site (four languages), the downloads page and the GitHub release page list the **Microsoft Store install just before the Setup**,
   as the recommended choice (signed by Microsoft, updated by the Store); the Setup stays offered below it. Nothing of this is announced before then.

## Seen on the owner's machine: an update ends galleond like a crash

6 December 2026, MSIX test package updated over the previous one: the update ended Bosun and galleond as a crash would (Windows stops the
processes of the package; the Setup asks them to stop through the per-user IPC). The keyboard went back to the effect stored in its own
flash (Web Hub), not frozen. The live lighting was **not** put back: galleond only restores it after a clean exit (`LightingRestore.h`,
memory "clean"), which is the safety rule, so after an update the person turns it on again. Not changed: no safe way is known to make
galleond end cleanly when Windows stops it, and the rule must not be loosened for this. What Windows sends to the processes (a close message
or a termination) is not measured.

## Version of the test package

The CI test package is `<project version>.<run number>` (`-Revision`), so each build is newer than the previous and installs over it,
settings kept; with the same version Windows refuses the installation until the package is uninstalled (seen on 6 December 2026). The
certificate of each build is new, but its subject is the same, which is what the package identity checks. A package for the Store keeps
revision 0 (the default), which the Store reserves.
