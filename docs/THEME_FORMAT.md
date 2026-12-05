<!--
SPDX-FileCopyrightText: 2026 Paul Woisard
SPDX-License-Identifier: GPL-3.0-or-later
-->

# GalleonCore theme file format (`.gctheme`), version 1

A theme is a set of keys for the Stream Deck module, the colour that goes with it, what the two dials do, and the pictures it needs. A theme file is meant to be shared, so it is checked completely before anything is installed.

Status: the reader and validator (`daemon/StoredZip.*`, `daemon/ThemePackage.*`, fuzz target `fuzz_theme_package`), the installer (`daemon/ThemeInstallPlan.*`, `daemon/ThemeInstaller.*`), the exporter (`daemon/ThemeExporter.*`) and the Bosun backend calls (`importTheme`, `exportTheme`) exist and are tested. Bosun has the buttons: "Install a theme file…" in the + tab, and "Export as a theme file…" in a tab's editor (the wallpaper choice for an export is not in the interface yet). The website has the specification (`site/theme-format.html`) and a themes page with the submission button and the content rules (`site/themes.html`); no theme is published yet. A trial on the module is still to do: nothing here has been confirmed on the module yet.

## The file

A `.gctheme` file is a **zip archive whose entries are stored, not compressed** (`zip -0`). Icons and wallpapers are already compressed, and refusing compression closes the door to decompression bombs. Any zip tool opens it; to inspect one, rename it to `.zip`.

| Entry | Required | Content |
|---|---|---|
| `theme.json` | yes | The manifest, up to 128 KiB |
| `credits.txt` | no | Plain UTF-8 text for the author's notes and credits, up to 16 KiB |
| `icons/<name>.png` | if the manifest names it | A PNG key picture, up to 256 KiB and 512 x 512 pixels. At most 24 |
| `wallpapers/<name>.jpg` | no | A JPEG screen picture, up to 2 MiB and 4096 x 4096 pixels. At most 4 |

Nothing else is accepted. Every picture must be used by a key. Names use letters, digits, `.`, `_` and `-` only. The whole archive is at most 24 MiB, with at most 64 entries.

## The manifest

```json
{
  "formatVersion": 1,
  "id": "discord",
  "name": "Discord",
  "author": "A. Person",
  "license": "CC-BY-SA-4.0",
  "description": "Voice and chat keys for Discord",
  "color": "#5865F2",
  "keys": [
    { "key": 0, "label": "Mute", "icon": "mute.png", "action": { "type": "key", "key": "kp1" } },
    { "key": 1, "label": "Discord", "icon": "discord",
      "action": { "type": "app", "desktop": "discord.desktop",
                  "alternatives": ["com.discordapp.Discord.desktop", "discord_discord.desktop"] } }
  ],
  "dials": { "0": { "turn": { "type": "media", "command": "volume", "step": 2 } } }
}
```

- `formatVersion`: must be `1`.
- `id`: 1 to 32 characters among `a-z`, `0-9`, `_`, `-`. It becomes the page name when installed.
- `name` (up to 24 characters), `author` (64), `license` and `color` (`#RRGGBB`) are required. `description` is optional (300). The licence is an SPDX identifier such as `CC-BY-SA-4.0`, and says what the pictures and the theme are published under.
- `keys` and `dials` use the same fields as a page of the pages file (`pages.json`); see the README. The manifest is checked by the very same parser, so a theme can never say what a page cannot.
- An `icon` with a dot (`mute.png`) is a file of `icons/`; one without (`discord`) is a name of the desktop's icon theme.

## What a theme may do

A downloaded theme must not be able to run anything by itself. Allowed actions:

- media commands, `back`, `none`, `wallpaper-mode`;
- `page` pointing to the theme's own page only;
- `key`: a key of the fixed list (numeric keypad, Num Lock, Backspace, F13 to F24; prefer F14 to F18 for a shortcut: on Linux they are the launch keys XF86Launch5 to 9, with no default action, whereas F13 opens System Settings on KDE, F20 toggles the microphone and F19 and F24 have no name at all, so an application cannot bind them. In KDE's shortcut settings they appear as "Launch (5)" to "Launch (9)": record the key there by pressing it);
- `steam`: a Steam game by its number;
- `app`: an application named by its **desktop file ID** (`firefox.desktop`), never by a path, or by a **portable application id** (see below).

Refused: shell commands, URLs, absolute paths, other pages, switching themes, Steam or menu auto-fill, any field the format does not list.

### One application, several installations

The same program has a different desktop file ID depending on how it was installed (deb, Flatpak, Snap). An `app` action may list `alternatives` (up to 6 other IDs). Installing the theme picks the first ID, `desktop` then each alternative in order, that exists on the machine.

### Naming an application across Linux and Windows

A desktop file ID only means anything on Linux: Windows has no equivalent a theme author could write down, since an installed application is a Start Menu shortcut or registry entry whose path is specific to one machine. For the handful of applications worth naming portably (`daemon/WellKnownApps.h`), `desktop` (or an entry of `alternatives`) may instead be a short lowercase id such as `discord` — never ending in `.desktop`, so the two forms can never be confused. Today: `discord`, `audacity`, `ardour`, `kdenlive`, `lmms`, `musescore` and `tuxguitar`. Each one is in the table only with what was read on a real system (its Linux desktop file ID, and on Windows the name of the executable of its Start Menu shortcut and its version information when it has any).

At install time this id is resolved locally and replaced by whatever the installing machine actually has: a literal desktop file ID on Linux (through the same mechanism as `alternatives`), or, on Windows, a Start Menu shortcut found by matching the target's own vendor-set `ProductName`/`CompanyName` (from its version information) and executable name — never by guessing from a display name, which a user's language or a renamed shortcut would change. An id the installing machine cannot find behaves like an uninstalled `alternatives` entry: the key is kept, inert, with a warning, never a reason to refuse the whole theme. Exporting a theme does the reverse: an `app` key whose application is recognized this way is written back as the portable id, so the same exported file installs on both systems.

### An application with no portable id

A literal desktop file ID (`guitarix.desktop`) is what a theme exported on Linux carries for every application that is not in the list above. On Windows such a name is **never read as a file and never started**. At install it is looked up only if it is one of the desktop file IDs of an application of the list above (`ardour.desktop` is Ardour, so a theme exported before `ardour` had a portable id still finds it, by the same executable); the path found is what is stored. Any other name names nothing there, so the key is kept in the page, inert, with a warning at install, exactly like an application that is not installed. It is never a reason to refuse the theme. The key can be changed in the editor of the theme's page; if the same application is installed later under a name that the theme knows, nothing is lost.

## The file icon

The icon of `.gctheme` files is **not part of the format**: no entry of the archive carries it, and a theme file cannot change it. The software installs it with the file type: on Linux the MIME type `application/x-galleoncore-theme` (glob `*.gctheme`, a kind of `application/zip`) and the hicolor icon `application-x-galleoncore-theme`; on Windows the per-user (HKCU) ProgID `GalleonCore.Theme` with `gctheme.ico`. Bosun opens a theme file given on its command line and asks before installing it (see "Opening a `.gctheme` file" below). See [`tools/theme-icon/README.md`](../tools/theme-icon/README.md).

## Installing

Installing a theme never replaces anything of the user's:

- the page gets the theme's `id` as its name, or `id-2`, `id-3`... when taken; the tab gets the theme's name, with a number when taken;
- every picture is renamed `<page>-<name>.png` so it cannot overwrite another file in the icon folder (the folder of `pages.json`);
- the dials are shared by all themes, so the theme's dials are copied only when the user asks;
- at most 8 themes exist: installing a ninth is refused;
- nothing is written unless the whole theme is valid, and if the pages file cannot be changed the pictures written for it are taken away again;
- afterwards Bosun shows the new tab and asks `galleond` to show the theme on the module (D-Bus `ShowTheme` on Linux, a local command on Windows).

Wallpapers are copied to the user's wallpaper folder, in a folder named after the page, where the wallpaper dial finds them. **The first wallpaper of the theme becomes the wallpaper of its tab**: while that tab is shown, the screen shows it, and the user's own saved wallpaper is not touched. A tab without a wallpaper shows the user's own choice. When a tab is exported, its own wallpaper goes first.

## Opening a `.gctheme` file

A double click on a `.gctheme` file starts Bosun on it, or hands it to the Bosun that is already open (the same per-user local socket as for `.keys-fx` files:
`bosun/FileHandoff.h`, a file name and nothing else), instead of opening the archive in an archive tool.

1. Bosun reads the file in full (a regular file of at most 24 MiB) and validates it with the same code as "Install a theme file" (`parseThemePackage`, then the install
   plan against your pages file). Nothing is written.
2. It **shows** what the theme holds: its name as it would be here (a taken name gets a number), author, licence, description, the number of keys, pictures and
   wallpapers, and the warnings (an application that is not installed). A file that is refused shows the reasons and nothing else.
3. **Nothing is installed before you say yes.** "Install" installs the archive that was *shown* (its bytes are kept, so a file replaced meanwhile changes nothing) as a
   new tab. Nothing you have is replaced: pages, tabs, pictures and wallpaper folders that exist are never overwritten.
4. The **dial settings** of a theme are shared by every tab, so they are applied only when you tick "Use its dial settings too" (unticked by default; offered only when
   the theme says what the dials do).

Security review (AGENTS.md rule 7): the only new external input is the theme file given to Bosun, which goes through exactly the validation and install of the existing
button, with a confirmation added before anything is written; the hand-over message is the one reviewed in docs/KEYS_FX.md, now also accepting names ending in `.gctheme`.
No key press is involved. Tests: `test_themeoffer`, `test_bosun` (the question in the real window), `test_filehandoff`, `tools/test_theme_icon.py` (the desktop entry and the
NSIS open verb).

## Exporting

Bosun writes a theme from one tab. It keeps that tab's page only (steam, menu and sort settings depend on the computer and are left out, with a warning), refuses the actions a shared theme cannot hold and names the keys, shrinks pictures, drops the page prefix from picture names, and checks the result with the same validator the importer uses before writing the file.

## Wallpapers

Wallpapers are JPEG only. The module's screen is 720 × 384 pixels, so a wallpaper is never kept larger than that (smaller ones are not enlarged); a key picture is 160 × 160 pixels. When exporting, Bosun re-encodes every picture as JPEG at quality 80 or higher and no larger than the screen needs, which keeps files small. The reader does not trust that: it checks the sizes itself.

## Rights

Only share what you made or may redistribute. Do not include logos, characters, screenshots or footage of others (see `ASSETS.md`). A theme can be *for* an application without using its logo.
