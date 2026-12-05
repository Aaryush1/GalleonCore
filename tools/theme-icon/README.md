<!--
SPDX-FileCopyrightText: 2026 Paul Woisard
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Icon of `.gctheme` files

The icon of theme files is **shipped by the software**, never stored inside a `.gctheme` file (the format, [docs/THEME_FORMAT.md](../../docs/THEME_FORMAT.md), has no icon entry and must not get one).

| Platform | What is installed | By |
|---|---|---|
| Linux | `application/x-galleoncore-theme` (`bosun/mime/galleoncore-theme.xml`, glob `*.gctheme`, a kind of `application/zip`) and the icon `application-x-galleoncore-theme` in hicolor (`<n>x<n>/mimetypes`, 16 to 512 px) | `bosun/CMakeLists.txt`, so the Debian/PPA, AUR and AppImage packages get it from `cmake --install`; the RPM/COPR `%files` lists it. There is no Flatpak or Snap recipe. |
| Windows | `HKCU\Software\Classes\.gctheme` → ProgID `GalleonCore.Theme` (label "GalleonCore theme" / "Thème GalleonCore"), `DefaultIcon` → `<install folder>\gctheme.ico`, an **open verb** (`"<install folder>\bin\galleon-bosun.exe" "%1"`), then `SHChangeNotify` | `tools/packaging/windows/galleoncore.nsi` (current user only; with an open verb that starts Bosun with the quoted file; uninstall removes exactly these keys) |

Since 5 December 2026 Bosun opens a theme given on its command line (or hands it to the Bosun that is already open) and asks before installing it: `galleon-bosun.desktop` declares the theme type, and because the exact type comes before its parent `application/zip`, the archive tool is no longer the default. On Windows the ProgID has the same open verb as the `.keys-fx` one. See "Opening a `.gctheme` file" in docs/THEME_FORMAT.md.

# Icon and file type of `.keys-fx` files

The keyboard effect files (`*.keys-fx`, [docs/KEYS_FX.md](../../docs/KEYS_FX.md)) have their own icon and file type, built the same way, and Bosun **opens** them.

| Platform | What is installed | By |
|---|---|---|
| Linux | `application/x-galleoncore-keys-fx` (`bosun/mime/galleoncore-keys-fx.xml`, glob `*.keys-fx`, a kind of `application/json`), the icon `application-x-galleoncore-keys-fx` in hicolor (16 to 512 px), and `MimeType=` plus `Exec=galleon-bosun %f` in `galleon-bosun.desktop` | `bosun/CMakeLists.txt` (so Debian/PPA, AUR and AppImage get it from `cmake --install`); the RPM/COPR `%files` lists it |
| Windows | `HKCU\Software\Classes\.keys-fx` → ProgID `GalleonCore.KeysFx` (label "GalleonCore keyboard effect" / "Effet de clavier GalleonCore"), `DefaultIcon` → `<install folder>\keys-fx.ico`, and an **open verb**: `"<install folder>\bin\galleon-bosun.exe" "%1"` | `tools/packaging/windows/galleoncore.nsi` (current user only; uninstall removes exactly these keys, and leaves `.keys-fx` alone if another program has taken it over) |

A double click starts Bosun with the file, or hands it to the Bosun that is already open (`bosun/FileHandoff.h`: a local socket of the current user only, carrying the file name and nothing else), shows what the file holds (read in full by the strict reader) and asks before adding it. See "Opening a `.keys-fx` file" in docs/KEYS_FX.md.

Source: `source/galleoncore-keys-fx.png` is the 1024 × 1024 master rendered from `bosun/icons/key-fx/key_fx_icon.svg` (Chromium, transparent background). `python3 tools/theme-icon/build_icons.py --keys-fx` makes `bosun/icons/key-fx/keys-fx-{16,22,24,32,48,64,128,256,512}.png` and `keys-fx.ico` (16, 24, 32, 48, 64, 128, 256) from it, byte for byte the same each time; `tools/test_theme_icon.py` checks that the committed icons are exactly that.

## Files

- `source/galleoncore-theme.png`: the master picture (square, transparent, at least 512 × 512; currently 1024 × 1024). **This is the file to replace.**
- `source/galleoncore-theme.svg`: the SVG supplied by the owner, from which the master is rendered (1024 px, transparent, e.g. with Chromium or `rsvg-convert -w 1024 -h 1024`). Keep it in step with the master.
- `build_icons.py`: makes everything below from the master.
- `../../bosun/icons/theme-file/gctheme-{16,22,24,32,48,64,128,256,512}.png` and `gctheme.ico` (16, 24, 32, 48, 64, 128, 256): the generated, committed result, so building the packages needs neither Python nor Pillow.

## Replacing the picture

1. Put the new square, transparent PNG (at least 512 × 512) at `tools/theme-icon/source/galleoncore-theme.png`. The provenance goes in [ASSETS.md](../../ASSETS.md) (tool, date, prompt, licence).
2. `python3 tools/theme-icon/build_icons.py` (needs Pillow). It rewrites the ten files of `bosun/icons/theme-file/`; a given picture always gives the same bytes. An SVG can be passed instead of the PNG if `rsvg-convert`, `inkscape` or ImageMagick is installed: `python3 tools/theme-icon/build_icons.py my.svg`.
3. Replace or delete `source/galleoncore-theme.svg` so it matches the master.
4. `python3 -m unittest tools/test_theme_icon.py`: it also checks that the committed icons are exactly what the script makes from the master.

Nothing else changes: the MIME file, CMake, the RPM `%files` and the NSIS script only refer to these file names.
