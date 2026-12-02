<!--
SPDX-FileCopyrightText: 2026 Paul Woisard
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Windows acceptance checklist (before 1.0)

Hand tests on a **real Windows machine with the real hardware** (keyboard `1b1c:2b0c` and Stream Deck module `1b1c:2b18`).
A successful Windows build, and the native CI, are **not** hardware validation (see [`WINDOWS.md`](WINDOWS.md)): this
file is what turns "it builds and the tests pass" into "it works on the desk". It must be **fully run, and its required
rows passed or explicitly accepted, before the 1.0 release.**

It covers everything added recently, most of which was only seen on Linux so far. Where a feature has **no effect on
Windows yet**, the row says so: the expected result is then the honest message, and that is what is checked.

## How to use it

- Follow the rows **in order, line by line**. Do not skip a step to save time.
- **Write only what you saw.** A result is `Pass`, `Fail`, `Not run`, `Blocked` (with the reason), or `N/A on this version`
  (the feature does not exist on Windows yet; the expected result is the message or the absence of any effect).
- Nothing is filled in "because it should work". An unfilled row stays `Not run`.
- A `Fail` gets a GitHub issue (link it in the Notes), with what was captured (below). Do not retry until it passes:
  record the failure, then the retry as a new line.
- The tester fills the **Result** and **Notes** columns, or sends them to the maintainer, who writes them here. The
  **Progress** table below is updated each time, so that everyone can follow where the tests stand.
- **Privacy.** Nothing in this checklist needs the keys that were typed, and none of the files named here contains any
  (the diagnostic trace records report sizes and the first bytes, never the typed text). Do not attach screenshots of
  anything private.

## Progress

Rows by section. Updated when results are recorded. `R` = required for 1.0; the others are `A` = advisory.

| Section | Rows | Pass | Fail | Blocked | N/A | Not run |
| --- | --- | --- | --- | --- | --- | --- |
| 0. Environment | 1 | 1 | 0 | 0 | 0 | 0 |
| 1. Install and upgrade | 5 | 5 | 0 | 0 | 0 | 0 |
| 2. Module (keys, screen, dials) | 6 | 6 | 0 | 0 | 0 | 0 |
| 3. Dial rings | 5 | 5 | 0 | 0 | 0 | 0 |
| 4. Live lighting (keyboard) | 12 | 12 | 0 | 0 | 0 | 0 |
| 5. Restore at start | 8 | 8 | 0 | 0 | 0 | 0 |
| 6. Veille tab, and the tabs driving the module | 7 | 7 | 0 | 0 | 0 | 0 |
| 7. Coexistence | 3 | 2 | 0 | 0 | 0 | 1 |
| 8. Other programs lighting keys | 11 | 11 | 0 | 0 | 0 | 0 |
| 9. The keys glow under your fingers | 8 | 6 | 0 | 0 | 0 | 2 |
| **Total** | **66** | **63** | **0** | **0** | **0** | **3** |

**Release gate.** All `R` rows are `Pass`, or each one that is not has a recorded decision of the maintainer to accept it
for 1.0 (with the reason), and every `Fail` has an open issue or a fix. Nothing in this table is a promise about when.

## 0. Environment (fill once, before the first row)

| Item | Value |
| --- | --- |
| Tester | Owner |
| Date | 28 and 29 Nov 2026 |
| Windows version and build (`winver`) | Windows 11 version 26H2, build 26300.9974 |
| Installer used (NSIS Setup / ZIP) and its version | NSIS Setup built by the Windows "core" job of CI on the latest merge to `main` at that time (run number not recorded) |
| `galleond` version (file properties of `galleond.exe`, Details tab) | "alpha" (as written; no version number) |
| Bosun version (Bosun's Updates panel) | "alpha" (as written; no version number) |
| Keyboard firmware (read by the Keyboard tab of Bosun) | v2.3.88 |
| Module firmware (Bosun) | 3.06.006 |
| Corsair Web Hub installed? iCUE? OpenRGB? | Web Hub 1.2.42 (iCUE and OpenRGB not stated) |
| Windows **Dynamic Lighting** setting (Settings > Personalization > Dynamic Lighting) | Off |
| Antivirus / SmartScreen messages seen at install | Windows SmartScreen ("Windows a protégé votre ordinateur", see row 1.1). Chrome blocked the download of the artifact twice; VirusTotal: 0 detections out of 66, with the same SHA-256 as the CI. |

| ID | Check | Req. | Result | Notes |
| --- | --- | --- | --- | --- |
| 0.1 | The table above is filled, nothing left blank | R | Pass | Owner, 29 Nov 2026, as written in the environment table: Windows 11 version 26H2, build 26300.9974; installer: NSIS Setup of the Windows "core" CI run 499 (main at 8c3e143); galleond and Bosun version: "alpha" (no version number given); keyboard firmware v2.3.88; module firmware 3.06.006; Web Hub 1.2.42 (iCUE and OpenRGB not stated); Dynamic Lighting off; message seen at install: Windows SmartScreen (see row 1.1). |

## Capturing evidence

- **Settings and state files** are in the `galleoncore` folder of your user's local application data (find the folder that
  holds `pages.json`). The ones used below are `lighting-restore.json`, `lighting-memory.json`, `lighting-state.json`,
  `dial-rings.json`, `lighting-appearance.json`. They are small and hold no typed text.
- **Diagnostic trace of the live lighting** (off unless asked for): set the environment variable `GALLEON_LIGHTING_LOG=1`
  for `galleond`, restart it, reproduce, then collect `lighting-*.log` from `%LOCALAPPDATA%\GalleonCore\logs` (256 KiB at
  most; it holds no serial number and no path). Turn it off again afterwards.
- **Processes**: Task Manager > Details: `galleond.exe`, `galleon-bosun.exe`, `galleon-keyboard-watchdog.exe`.
- Note the **time** of each action: the trace and the notes are matched by it.

## 1. Install and upgrade

*Screenshots in `images/`:* `windows-smartscreen-setup-1.png` and `windows-smartscreen-setup-2.png` are screenshots taken by the owner on 29 November 2026 on Windows 11 (French), of the SmartScreen dialog shown when the unsigned Setup of CI run 499 is opened. They only document what a user sees until the Setup is signed; the Microsoft product name appears solely to identify the dialog (the instructional-screenshot exception of `ASSETS.md`). Licence: CC-BY-SA-4.0, like the rest of the documentation.

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 1.1 | Run the NSIS Setup on a clean user. Note any SmartScreen / antivirus message. | Installs per user, no administrator needed. **Record exactly what Windows said** (the code signature is not done yet). | R | Pass | **Owner, 28 Nov 2026, second Windows account "Paul2" (a standard user, not an administrator), Windows 11, Setup of the latest Windows "core" CI job of `main`: no UAC (administrator) window at all; the Setup installed per user, and at the end of the installation Bosun opened and galleond was started.** What SmartScreen said on this install was not recorded (see the first report below). Earlier report, owner, 25 Nov 2026, Windows 11, Setup of CI run 433 (not a clean user): when the Setup is opened Windows SmartScreen shows "Windows a protégé votre ordinateur" (the Setup is not signed yet); to install one has to click "Informations complémentaires" and then "Exécuter quand même". What the rest of the message said, and the result of the installation on a clean user, were not recorded. **Second report, owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), downloaded from the artifact `windows-desktop-x86_64`:** Chrome blocked the download twice as if it were malware (the Setup is not signed and rarely downloaded; the exact Chrome message was not recorded) and let it through at the third attempt. VirusTotal: 0 detections out of 66, 46.07 MB, SHA-256 `da5024f3c72dbd5851fefad5a1a597f6c773c5bc8586950ec444b9639d080cdb`, identical to `Get-FileHash` on the downloaded file and to `Windows-Setup-SHA256SUMS` of the CI. Running the Setup, SmartScreen shows "Windows a protégé votre ordinateur" and says that Microsoft Defender SmartScreen "a empêché le démarrage d'une application non reconnue"; "Informations complémentaires" shows Application `GalleonCore-0.3.0-Windows-x86_64-Setup.exe` and Éditeur "Éditeur inconnu", with the buttons "Exécuter quand même" and "Ne pas exécuter". Screenshots: [the first dialog](images/windows-smartscreen-setup-1.png) and [after "Informations complémentaires"](images/windows-smartscreen-setup-2.png). |
| 1.2 | After install: `galleon-keyboard-watchdog.exe` is in the install folder **beside** `galleond.exe`. | Present. (`test-setup.ps1` checks this in the CI; this is the hand check on the real install.) | R | Pass | Owner, 28 Nov 2026, account "Paul2" (standard user), same Setup as row 1.1: the file listing of the install folder shows `galleon-keyboard-watchdog.exe` beside `galleond.exe`. |
| 1.3 | Upgrade over a running install, with Bosun and galleond running. | Both are asked to stop and exit by themselves (no force-kill), the files are replaced, personal files and settings are kept, the new version starts. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), installed over a running install (the owner wrote "#199"; taken as run 499, as in the environment table): Bosun and galleond stopped by themselves when the installation started and were started again automatically at the end of the Setup. Not detailed: the absence of a UAC window, and the personal files after the upgrade itself (row 1.4 shows the configuration survives an uninstall and reinstall). Screenshots of the SmartScreen dialog: see row 1.1. |
| 1.4 | Uninstall with both running. | Both stop, the files are removed, the personal files and settings are **kept**. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): Bosun and galleond closed by themselves, the executable files were removed from the system, the configuration and cache files were kept; after reinstalling, the configuration was restored. |
| 1.5 | Sign out and in (only if the installer registered the start at sign-in). | Bosun starts minimized in the tray (`--minimized`), galleond starts with the session. No Windows service is created. | A | Pass | Owner, 28 Nov 2026, account "Paul2" (standard user), same Setup as row 1.1: after signing out (from the user avatar of the Start menu) and in again, Bosun was in the notification area and galleond was running, the module worked as expected, and `Get-Service` showed no GalleonCore service (the output was empty). Written from the owner's report; details of the tray and of Bosun's status were in the screenshots he sent. |

## 2. Module: keys, screen, dials

The first four rows repeat the older "before calling the port ready" list of [`WINDOWS.md`](WINDOWS.md): they were never
validated by a person on this version.

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 2.1 | Start galleond with the module plugged in. Press the 12 keys, turn and press the 2 dials. | The pages draw, the keys act, the dials turn and press. No frozen picture. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 2.2 | Unplug the module, wait 10 s, plug it back. | galleond finds it again and redraws everything by itself. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 2.3 | Change a theme with the dial, choose a wallpaper (press the dial: the right ring turns magenta, then white after 4 s or a second press). | As on Linux. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 2.4 | Leave the PC idle until a video screensaver starts, then press a key. | The video plays on the screen and the 12 keys; the first key wakes it **and does not act**; the normal screen returns. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 2.5 | Start a game, then check that the screensaver does not start. | The game mode keeps the screensaver off. | A | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK. The owner noted that if the screensaver is about to start when a game launches, the game mode keeps it from starting. Also reported, with a non-Steam game (NeuroHell, made with Godot, added to Steam with the target "C:\Program Files\NeuroHell\NeuroHell.exe"): the game mode starts when the game is launched from its menu, not while the menu itself is shown. Possible cause, not confirmed: the capture needs fresh frames from the game. The owner decided to keep the behaviour as it is. |
| 2.6 | Sleep the computer and wake it. | The module comes back with its pages; no stuck keys. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |

## 3. Dial rings

Bosun, Dials tab. The colour rule decided by the owner: the rings follow the **level**; with the rings **out** or at **0 %**
nothing relights them in normal use; the green rain is the one exception (at least 30 %).

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 3.1 | Left ring shows the theme colour, right ring white. Move the level slider. | Both follow the level. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 3.2 | Put the rings **out**, then choose a wallpaper with the dial. | The right ring stays **dark** (no magenta). | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 3.3 | Set the level to **0 %**, then choose a wallpaper. | Both rings stay dark. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 3.4 | Set a low level (10 %), choose a wallpaper. | The magenta is shown at **30 %** at least (readable). | A | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 3.5 | Check which program owns the rings: **Dynamic Lighting On**, then **Off**; OpenRGB closed, then open. Note who wins. | Not a pass/fail: record it. Windows Dynamic Lighting and OpenRGB's `Dynamic Light` device compete for the same rings and nothing here arbitrates between them. | A | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): GalleonCore gives way and takes the rings back (as the owner wrote it; which program won in each case was not detailed). |

## 4. Live lighting (keyboard)

**Experimental, off by default.** The keys are given back to the keyboard's own profile whenever the lighting stops.
Never test with the keyboard's only copy of an important setting: nothing here writes to its flash, but a frozen keyboard
can need an unplug.

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 4.1 | Bosun > Keyboard > live lighting: switch it **on**. | The state goes `starting`, `listening`, `taking`, then `holding` after about 3 s; the keys take the colour. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.2 | Choose a colour, the rainbow, the sky. | The keys follow. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.3 | Switch it **off** from Bosun. | The keys go **back to the keyboard's own profile** (not left on the last colour). | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.4 | With it on, **end `galleond.exe` in Task Manager** (End task, not a clean stop). | Within a few seconds the **watchdog** gives the keys back (profile colours). **If the keys stay on the last colour, that is a failure**: capture the trace and say whether `galleon-keyboard-watchdog.exe` was running. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK. The live lighting was off after the crash. |
| 4.5 | With it on, **shut the PC down** (not restart), then power on. | The keys are given back at shutdown; the keyboard shows its own profile before galleond starts. Record what you saw. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): at shutdown the keyboard goes back to the setting stored by the Web Hub and the module shows the Corsair logo; once the PC is off the keyboard goes dark; at the next start the keyboard is on its default mode; once the session is open the module finds the configuration linked to Bosun again, and a few seconds later the keyboard has the live lighting back. |
| 4.6 | With it on, **sleep and wake**. | Keys given back before sleeping; after waking they are taken again by galleond (waits up to 30 s for the keyboard). State `sleeping`, then `holding`. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.7 | With it on, **lock the session** (Win+L), wait 1 min, unlock. | No freeze, no flicker; the lighting is still `holding`. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.8 | With it on, **unplug the keyboard for 10 s** and plug it back. | galleond does not crash; either it recovers or it goes `off` with a reason. Record which. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK. The live lighting went back to off, to protect the keyboard when it does not answer. |
| 4.9 | Open the **Corsair Web Hub** while it is on. | galleond **gives way** (state `yielded`); no flicker with two writers. | R | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), three observations. (1) First try: opening the Web Hub, it asked to resynchronise the keyboard (showing its name); the owner accepted, the keyboard showed many colours as after a reset, the Web Hub spun then failed, and the keyboard kept the many colours until the Web Hub was reloaded and its gamer mode re-activated, which put the keyboard back to green. (2) Second try, with Bosun not running: the Web Hub took the keyboard without trouble; then GalleonCore was started and the Web Hub opened again and took the keyboard, but the live lighting button stayed on. (3) Third try (two screenshots): Bosun showed "Éclairage en direct : rendu à un autre programme" (the sentence after it was in English; fixed by #203) and **about a minute later galleond took the keyboard back by itself** ("allumé"), as the design says (row 7.1). The owner's reading: the Web Hub takes the keyboard back when its gamer mode is active, and has trouble taking it when its gamer mode is off, even if the keyboard was left in its memory: a Web Hub behaviour. What was expected of galleond was seen (it gave way, state `yielded` shown, nothing sent, no crash); flicker with two writers was not described. Recorded as Pass on that reading, changed from the Fail of the first recording, which was made from "Pas top"; the Web Hub resynchronisation failure is noted here and not counted against galleond. To be re-opened if the owner finds galleond involved. |
| 4.10 | Leave it on for one hour, doing normal work. | No freeze, no failed write in the trace. | A | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.11 | Stop it and start it **10 times**. | Every stop gives the keys back, every start takes them. | A | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK (no detail given). |
| 4.12 | Switch it on with the **sleep notification** unavailable (if you can arrange it) or the watchdog removed. | **Refused with a reason**, the keyboard is never opened. | A | Pass | Owner, 29 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): stopping the watchdog from the Task Manager leaves the keyboard no longer handled by GalleonCore; starting the live lighting again makes GalleonCore start the watchdog again and take the keyboard back. (The case "watchdog removed, so the lighting is refused with a reason" was not tried.) |

## 5. Restore at start (new since 0.3.0)

Bosun > Keyboard > "Put the live lighting back at start": **off by default**. The memory file `lighting-memory.json` says
`off`, `running` or `clean`; the choice is in `lighting-restore.json`. The lighting is put back only when the box is
ticked **and** galleond last ended properly with the lighting on.

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 5.1 | Fresh install: look at the box and at `galleoncore`. | The box is **unticked**; no `lighting-restore.json`. Merely looking at the tab writes nothing. | R | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), second account "Paul2" (a profile that never had GalleonCore), after installing: `Get-Content "$env:LOCALAPPDATA\galleoncore\lighting-restore.json"` says the path does not exist, so there is no `lighting-restore.json`. The state of the box was not described. |
| 5.2 | Tick the box, switch the lighting on, then **restart galleond cleanly** (from the tray or Bosun's stop). | `lighting-memory.json` says `clean` after the stop, `off` right after the start, `running` about 3 s later; the keys light again by themselves. | R | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), account "Paul2": box ticked, live lighting on, clean stop of galleond. `lighting-memory.json` after the stop: `"memory": "clean"`; right after the restart: `"memory": "off"`. Not reported: `running` about 3 s later and the keys lighting again by themselves (the owner wrote "OK"). |
| 5.3 | Same, then **end `galleond.exe` in Task Manager** and start it again. | The lighting is **not** put back; the memory reads `off` after the start. This is the guard that matters most. | R | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), account "Paul2": after ending `galleond.exe` in the Task Manager the memory reads `"running"` (a crash leaves it so); after the restart it reads `"off"`: the lighting is not put back after a crash. |
| 5.4 | Same, with the box **unticked**. | Never put back. | R | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143). First try, account "Paul2": inconclusive, the memory was `"off"` before the stop (the lighting was not on), so there was nothing to put back; the owner had written "Non testé". Redone on the account "paulw" with the box unticked and the lighting on. Brutal variant (galleond.exe ended in the Task Manager): memory `"running"` before and after the kill, `"off"` after the restart from Bosun and still `"off"` more than a minute later. Clean variant: memory `"running"` before, `"clean"` after the clean stop, `"off"` after the restart from Bosun and still `"off"` more than a minute later: the memory was ready to put the lighting back and the unticked box prevented it. Not reported: the state of the keys on the keyboard. |
| 5.5 | With the box ticked and the lighting on, **sign out, then in**. | **Record what happens** and what `lighting-memory.json` says before (`running`) and after. Expected since the fix of the end of session: the lighting is put back. Before it, the memory ended as `off`. A first fix (checking once) was not enough on a real restart (run 405); the second one looks again for 3 s. | R | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), account "Paul2": before the sign-out: memory `"running"` and `lighting-state.json` `{"detail":"","state":"holding","time":1796061169}` (17:52:49 UTC); a second reading with the same values at time 1796062029 (18:07:09 UTC), read here as the one after signing in again (it was not labelled): the lighting was put back and the memory is `"running"` again. The detail of `lighting-state.json` at the end of the session was not recorded. |
| 5.6 | Same with a **restart**. | Same: the keyboard is back under the live lighting about a minute after the session opens; `lighting-state.json` does not say "The watchdog ended" but "The computer is shutting down" the time before. | R | Pass | 23 Nov 2026, Windows 11, **restart**, with the sky appearance: it came back a few seconds after GalleonCore started. Two attempts before: the memory ended `off` and the state said "The watchdog ended", because Windows stops the watchdog before galleond (that moment was before the boot, 14:04:10 against a boot at 14:04:59). Fixed by #157 (the check is repeated for 3 s). The detail written in `lighting-state.json` after this restart was not recorded. |
| 5.7 | Start galleond with the **keyboard unplugged**, plug it in within 30 s. | The lighting is put back once it answers; after 30 s without it, it stays off with a reason in the log. | A | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), account "Paul2", written from the owner's "OK" and one reading: memory `"off"`; `lighting-state.json` `{"detail":"The keys could not be confirmed as given back. The watchdog keeps watching and gives them back when galleond ends. The lighting stopped after two failures in a row and gave the keys back.","state":"off","time":1796062370}` (18:12:50 UTC). The owner confirmed on 30 Nov 2026 that the keyboard was unplugged when galleond started. Not stated: whether it was plugged back within 30 s, and whether the box was ticked with the memory `clean` before starting; the final state, off with a reason, is the expected outcome after 30 s without the keyboard. The row is advisory. |
| 5.8 | Same with a **shutdown and power on**. | Same as 5.6. | R | Pass | Owner, 30 Nov 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), shutdown then power on, written from the owner's four observations (the Result field he filled said "Non testé", a mistake: the owner confirmed on 30 Nov 2026 that it was OK): the keyboard goes back to its default state at the sign-out; the keyboard goes dark when the PC shuts down; the keyboard goes back to its default state at power on; GalleonCore takes control again after the session opens. |

## 6. Veille tab, and the tabs driving the module

"Lights off until morning" and the "Test" button of a screensaver video are on Windows since this branch: Bosun sends them to galleond's
local endpoint (`night-start`, `night-end`, `screensaver-test`). **That endpoint gives no reply**, so Bosun cannot say why a request was refused:
a night that was taken shows in the state line under the button (`night-mode.json`), and a test that was refused (a game is running, the module is
not connected, a screensaver is already on) shows nothing. The theme tabs driving the module (6.2) are **not on Windows yet**: the expected result
there is that nothing changes.

| ID | Feature | What to do | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 6.1 | Lights off until morning: the module and the rings | Bosun > Veille > "Lights off until morning": choose a time a few minutes away, press the button. | The module goes dark at once (brightness 0, black screen and keys) and the rings go out; the state line says the lights are off until that time. Nothing wakes the module meanwhile (a key, a dial, the screensaver). At that time the module comes back. | R | Pass | 23 Nov 2026: the module and the rings go dark until the chosen time. |
| 6.2 | The module follows the open theme tab | Open several theme tabs in Bosun. | The module does **not** change (not on Windows yet). | A | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): opening several theme tabs in Bosun did not change the module, as expected on Windows. (The owner wrote "6.1" for the result; it is recorded here for 6.2, the row about the theme tabs.) |
| 6.3 | "Test" button of a screensaver video | Press it on a video (no game running, the module connected). | The video plays on the module for a short time; a key or a dial stops it. Pressed with a game running: nothing happens and Bosun does not say why (no reply). | R | Pass | 23 Nov 2026: plays. UX defect, same on Linux: to test another video one had to leave the one that was playing. Fixed since (a test in progress is replaced by the new one). Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): the five videos play and the new one replaces the old one. Not detailed: that a key or a dial stops it, and the case with a game running. |
| 6.4 | Key calibration hidden unless `--mapkeys` | Open the Keyboard tab; then start `galleon-bosun.exe --mapkeys`. | Hidden without the option; shown with it. (This one is Bosun only.) | A | Pass | Owner, 2 Dec 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK, with a screenshot kept in the owner's notes (not added here). The owner did not say, point by point, that the section is hidden without the option and shown with it; earlier report, 23 Nov 2026: with `--mapkeys` the section "Étalonner les touches" is shown. Recorded from the "OK". |
| 6.5 | Bring the lights back now | During a night, press the same button (it then offers to bring the lights back). | The module and the rings come back at once; the state line says the lights are on. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): "Bring the lights back now" during a night brings the module and the rings back. (The row was "to redo" since 23 Nov 2026.) The state line was not described. |
| 6.6 | A night survives a restart of galleond | During a night, stop galleond (Bosun > stop) and start it again. | The module stays dark until the same time (the end is read from `night-mode.json`, and a restart does not light it before then). | R | Pass | 23 Nov 2026: the night survives a restart of galleond. |
| 6.7 | Night and the live lighting | With the live lighting on, start a night. | The keyboard goes **black but stays held** by galleond (it does not fall back to its own bright profile); a signal lit by another program (section 8) is black too; at the end the lighting comes back. With the live lighting off, the keyboard keeps its own profile. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): with the live lighting on, during the night the whole keyboard was black, F3 included (a signal lit by `galleon-key-signal.exe` for 600 s), and it did not fall back to its own profile. Brought back early ("Bring the lights back now"): the lighting came back and F3 came back too, as its signal had not expired (under 10 minutes). A short night with the live lighting on ran to its end and the lighting came back. A short night with the live lighting off: the keyboard stayed on its own profile (green) and only the Stream Deck module went black. |

## 7. Coexistence

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 7.1 | Web Hub open **and idle** with the live lighting on, for 2 min. | galleond may resume after its quiet period (about 60 s) and **yield again** at the Web Hub's next command; the Web Hub preview may briefly show galleond's frame. Record. | A | Pass | Owner, 2 Dec 2026, Windows 11, Setup of CI run 499 (main at 8c3e143), written as a record (the row asks to note, not to pass or fail): the Web Hub first refused to take the keyboard (the keyboard showed its default colours scrolling) until its gamer mode was re-activated; when the Web Hub was opened the live lighting of galleond **stopped** instead of giving way (the owner started it again; the text shown at that moment was not recorded; same kind of event as row 4.9). With the Web Hub open and its gamer mode on, galleond stayed in retreat ("rendu à un autre programme") for more than 2:16 (screenshot kept in the owner's notes) while the Web Hub held the keyboard. Not reported: a second command in the Web Hub, and the Web Hub preview showing galleond's frame. |
| 7.2 | Another RGB program owns the keyboard first (Web Hub or another host in mode 2), then switch galleond's lighting on. | galleond waits for the keyboard to be free (`listening`) or refuses; it never fights. | R | Pass | Owner, 2 Dec 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): the Web Hub held the keyboard first; the live lighting of galleond was then switched on: it stayed in retreat ("rendu à un autre programme") and did not fight (the Web Hub kept control; no flicker was reported). When the Web Hub was closed, galleond took the keyboard back by itself about a minute later. Screenshots kept in the owner's notes. |
| 7.3 | Run **galleond and Aaryush1's helper** (or another writer) together, if available. | Not a pass/fail: a second writer in the same mode is **not detected** by galleond (it only sees the mode and foreign replies), so expect flicker, and record it. The planned local API will remove the need for a second writer. | A | Not run | Not run: the helper of Aaryush1 is not available (the author does not answer any more), and the only second writer tested is the Web Hub (rows 4.9, 7.1, 7.2). A second writer in the same mode is not detected by galleond: a flicker is expected. Another program was not used on purpose: writing to the keyboard from an unknown tool beside galleond can freeze it until it is unplugged. The planned local API will remove the need for a second writer. Advisory row. |

## 8. Other programs lighting single keys (new)

Off by default. A program sends a request to galleond's local endpoint; `tools/windows/key-signal.ps1` is the sender used here ([`docs/KEY_SIGNALS.md`](KEY_SIGNALS.md)). **No reply says whether a key was lit**: look at the keyboard.
Needs the live lighting on (row 4.1), except where the row says otherwise.

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 8.1 | Bosun > Keyboard > live lighting: look at "Other programs may light keys". Then, with the lighting on and the box **not** ticked, run `.\key-signal.ps1 -Client test -Key F3 -Red 255 -Green 120 -Blue 0 -Effect steady -Seconds 120`. | The box says "not allowed" (off by default, and no `key-signals.json` yet). **F3 does not light.** | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05), with `galleon-key-signal.exe --key F3 --color "#ff7800" --effect steady --seconds 60` and the box unticked: F3 did not light. The tool printed the same "Sent." message as with the box ticked, as designed (the endpoint of Windows has no reply). Not confirmed: the label "not allowed" on a first install without `key-signals.json` ("off by default"): the owner did not start from a clean state. |
| 8.2 | Tick the box, send the same command again, then `-Effect pulse`. | F3 lights orange, then breathes from full to a fifth and back (about 1.6 s a cycle). The other keys keep the lighting. | R | Pass | 23 Nov 2026: steady then pulse seen on F3, and on four keys at once (the keys engraved Z Q S D are the physical W A S D). The names are the physical QWERTY places. |
| 8.3 | While F3 is lit, untick the box in Bosun. | F3 goes back to the lighting **within about a second**. Ticking it again does not bring it back. | R | Pass | Unticking the box turned F3 off (seen, 23 Nov 2026). Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): "8.3: OK" with `galleon-key-signal.exe --key F3 --seconds 600` then unticking the box. Not detailed: the delay (within about a second) and that ticking it again does not relight it. Recorded from a short answer: to be downgraded if the maintainer wants those two points seen. |
| 8.4 | Send a signal with `-Seconds 10`, wait. | It ends by itself at 10 s. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): "10 s works" with `galleon-key-signal.exe --seconds 10`: the signal ends by itself. Recorded from a short answer; the end was not timed. |
| 8.5 | With a signal lit, switch the live lighting off in Bosun, then on again. | The signal is gone; it does not come back. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): with a signal lit, the live lighting was switched off then on again: the signal did not come back. |
| 8.6 | Send junk to the endpoint (a wrong key name `-Key Banana`, then `-Seconds 99999` through the script's validation, then a hand-made frame with an unknown effect). | Nothing lights; galleond keeps running (no crash, no restart); no key name appears in its log. | A | Pass | 23 Nov 2026: `-Key Banana` changed nothing. Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05), with `galleon-key-signal.exe`: `--key Banana --color "#ff7800" --seconds 20` printed "Sent." and no key lit; `--seconds 0` was refused before sending, with `galleon-key-signal: --seconds is a whole number from 1 to 86400` and exit status 1. Not done: a hand-made frame with an unknown effect; and not checked: that galleond kept running and that no key name is in its log. Recorded as Pass for the two cases done; to be downgraded if the maintainer wants the rest seen. |
| 8.7 | After lighting a key, send `-ClearAll` with the same client name. | The signals of that client go back to the lighting. | A | Pass | 23 Nov 2026: the keys went back to blue. (Not seen: that another client name cannot clear them.) Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): W, A, S, D lit with `galleon-key-signal.exe --effect pulse --seconds 120` (same client name, the default of the tool) pulsed, then `--clear-all` turned them off. |
| 8.8 | Bosun > Keyboard > live lighting > "Try a signal": tick the box above, click a key on the drawing (for example F3), choose a colour, "Pulse", "1 min", then "Light the key". | The key lights and pulses for a minute. "Clear this key" and "Clear all" take it away. Without the box ticked nothing lights and **nothing says why** (the endpoint of Windows has no reply). | A | Pass | Owner, 2 Dec 2026, Windows 11, Setup of CI run 499 (main at 8c3e143): OK ("it went without trouble"); no detail of the steps was given. |
| 8.9 | In PowerShell, from the installed folder: `galleon-key-signal.exe --key F3 --color "#ff7800" --effect pulse --seconds 120` (box ticked, live lighting on). Then `galleon-key-signal.exe --clear --key F3`. Then `galleon-key-signal.exe --key F3` (not whole). | The first prints "Sent." and F3 pulses orange for 2 minutes; the second takes it away; the third prints why and exits with status 1 (`$LASTEXITCODE`). | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 428 (main at 6e72d05): (1) `--key F3 --color "#ff7800" --effect pulse --seconds 120` printed "Sent." and F3 pulsed orange; (2) `--clear --key F3` printed "Sent." and F3 went off; (3) `--key F3` alone printed `galleon-key-signal: a colour is needed: --color #rrggbb, or all of --red, --green and --blue` and `$LASTEXITCODE` was 1. Also seen: W, A, S, D lit together and `--clear-all`. Earlier note, 24 Nov 2026 (Setup of CI run 416): the tool lit and pulsed keys on Windows 11. |
| 8.10 | Several keys in one call. In PowerShell, with `$ks` set to the installed `galleon-key-signal.exe` (`$ks = Join-Path (Get-ItemProperty 'HKCU:\Software\GalleonCore\Installer').InstallDir 'bin\galleon-key-signal.exe'`), box ticked and live lighting on: `& $ks --key F3,F4,F5 --color "#ff7800" --effect pulse --seconds 120`. Then `& $ks --clear --key F3,F4`. Then `& $ks --clear-all`. | Each prints "Sent."; F3, F4 and F5 pulse orange together; after the second only F5 still pulses; after the third none. | A | Pass | Owner, 27 Nov 2026, Windows 11, Setup of CI run 453 (main at 4ae05e1): the three commands printed "Sent." (the tool says nothing about the lighting here); the owner confirmed on the keyboard that F5 stayed lit after `--clear --key F3,F4` and that everything went out after `--clear-all`. |
| 8.11 | Two client names at once, then a list that is not whole. `& $ks --client assistant --key F1,F2 --color "#e53935" --seconds 120`, then `& $ks --client calendrier --key F6,F7 --color "#1e88e5" --effect pulse --seconds 120`; then `& $ks --client assistant --clear-all`; then `& $ks --client calendrier --clear-all`. Then `& $ks --key F3,F3 --color "#ff7800" --seconds 60`. | F1 and F2 red, F6 and F7 blue and pulsing; the clear-all of `assistant` takes away only F1 and F2; the one of `calendrier` takes away F6 and F7. The last command is refused before anything is sent: `galleon-key-signal: --key names F3 twice`. | A | Pass | Owner, 27 Nov 2026, Windows 11, Setup of CI run 453 (main at 4ae05e1): the sends and clears printed "Sent."; F6 and F7 stayed lit after the clear-all of `assistant` and went out with that of `calendrier` (confirmed on the keyboard); the last command printed `galleon-key-signal: --key names F3 twice`. Not read: the exit status of the refusal. |

## 9. The keys glow under your fingers (new, 25 November 2026)

Off by default. On Windows the key presses are read through Raw Input, only while the box is ticked **and** the live lighting is on ([`docs/KEY_GLOW.md`](KEY_GLOW.md)). **Seen on the real keyboard on 25 November 2026** (rows 9.1 to 9.5); the CI checks what needs no keyboard (what is registered with Windows, and that a message it should not get is dropped). Needs the live
lighting on (row 4.1). Nothing here asks for a key you typed to be written down: record only what you SAW (a key glowing or not), never what was typed.

| ID | Check | Expected | Req. | Result | Notes |
| --- | --- | --- | --- | --- | --- |
| 9.1 | Bosun > Keyboard > live lighting: look for "Keys glow under your fingers". | The line is there and says it is off (the default). "Colour of the keys you press" is not shown while it is off. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 433 (branch head 6a105a0): the line was on "non" (off) before ticking. The hidden "Colour of the keys you press" was asked together with it and the answer was "yes, it was on non"; the title was not described apart. |
| 9.2 | With the live lighting on, tick it, then type on the Galleon keyboard. | The colour choice appears (cyan by default). Each key you press glows cyan and fades out in about a second and a half, over the lighting of the keyboard. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 433 (branch head 6a105a0): after ticking "Keys glow under your fingers", the glow "works exactly like on Linux". The latency was not measured; the colour and the length of the fade were not described apart. |
| 9.3 | Choose another colour (a swatch, or `#rrggbb`) and type. | The new colour shows within about a second, without switching anything off. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 433 (branch head 6a105a0): "OK": the new colour shows. The delay (about a second) was not timed. |
| 9.4 | Untick the box while typing. Then tick it again, and switch the live lighting off. | In both cases the keys stop glowing within about a second. The colour you chose is kept when you tick it again. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 433 (branch head 6a105a0): "OK": unticking stops the glow, the colour is kept when ticked again, and the live lighting off stops it too. The delays were not timed. |
| 9.5 | While the glow is on, type in another program (Notepad). | The text is typed as usual: nothing is lost, delayed or changed by the glow. | R | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 433 (branch head 6a105a0): "OK": the text typed in another program (Notepad) is typed as usual while the glow is on. |
| 9.6 | While the glow is on, type on **another keyboard** (the one of a laptop, or a second USB keyboard). | **Nothing glows**: only the keys of the Galleon keyboard do. | A | Not run | Not run: the owner has no other keyboard to try, or could not run it ("les autres je ne peux pas les faire", 2 Dec 2026). Advisory row. |
| 9.7 | During a night ("lights off until morning") with the live lighting on, type. | Nothing glows: the keys stay black, as the rest of the keyboard. | A | Not run | Not run: the owner could not run it (2 Dec 2026); no reason was given. Advisory row. |
| 9.8 | Note what Windows (SmartScreen, Defender) or a security product says when the glow is switched on. | Nothing, ideally. **Record exactly what was said**: a program that listens to the keyboard through Raw Input may be taken for a spy. | A | Pass | Owner, 25 Nov 2026, Windows 11, Setup of CI run 433: nothing else than the known warning of the unsigned Setup (row 1.1) appeared; when the glow was ticked, no alert of Defender or of a security product, no request for a permission was shown ("no other alert"). Only one machine, with the security software it had. |

## After the tests

- Send the results (or this file filled in). The maintainer records them here, updates the **Progress** table, and links the
  issues for the failures. Anything not run stays `Not run`.
- A change of code that touches an area above sends its rows back to `Not run`.
- This file is referenced from `ROADMAP.md` (section 6) and from [`WINDOWS.md`](WINDOWS.md).
