<!--
SPDX-FileCopyrightText: 2026 Paul Woisard
SPDX-License-Identifier: GPL-3.0-or-later
-->

# Keyboard effects and the game mode: design of the first item of 1.0

Status: **design and first slice (3 December 2026).** The owner's scope for 1.0 is in [`RELEASE_1_0.md`](RELEASE_1_0.md): the effects engine
(`*.keys-fx`), then the game mode. This page says how the pieces fit, what already exists, and in which order the rest is built, one
pull request each.

## What already exists (read, not written here)

| Piece | Where | Role |
| --- | --- | --- |
| `Appearance`, `renderAppearance` | `lib/keyboard` | the base: one colour, rainbow, sky, matrix rain; retouches on single LEDs; a level. Pure. |
| `AppearancePlayer` | `lib/keyboard` | plays an appearance over time and gives a scene only when it changed. |
| `SignalBoard` | `lib/keyboard/KeySignals.h` | what other programs ask for ("F3 pulses amber"): bounded, write-only, expires. Drawn over the frame. |
| `GlowBoard`, `withGlow` | `lib/keyboard/ReactiveGlow.h` | the glow under a pressed key. Pure engine; the press source is a separate component, off by default. |
| `KeyMap`, `KeyIdentity` | `lib/keyboard` | LED ↔ physical key (measured). Names are those of the PHYSICAL keys ("W" is the key that says Z on an AZERTY keyboard). |
| LED positions | `data/devices/galleon-100-sd-led-positions.json` | where each LED is, in millimetres: what neighbourhood effects need. |

So the engine is a stack of **layers over one frame**, bottom to top: base appearance, effect, overlays (game keys, signals, glow), level.
Each layer is a pure function of data and time. galleond is the only writer of the keyboard.

## The first slice: the keys of a game (done in this pull request, the pure logic only)

The owner's design (2 December 2026): in the **"Mode Jeu"** tab, a menu of the games GalleonCore knows, and for the chosen game the keys to light
(clicked on the drawing of the keyboard), an **FPS** button that picks the four keys of movement, and a colour.

- **Model** (`GameKeys.h`): the names of at most `MaxGameKeys` (16) physical keys and a colour. `fpsKeys()` is the physical W, A, S, D. `check()`
  refuses an empty list, more than 16 keys, a name that is not in the table, the same key twice. `resolveGameKeys()` turns the names into LEDs
  through the key map; a key whose LED is not measured is reported, the others still light.
- **No new engine to light them**: the game mode is one client of the existing signal board, named `galleond-game` (reserved, see below), with a
  steady colour on each LED. So the limits, the expiry, the night (black) and "only while the live lighting is on" are the board's, not rewritten.
- **Where the setting lives** (next slices): in the profile of the game that the "Mode Jeu" tab already keeps (`widgets.json`, `profiles`, keyed by the
  name of the executable): `keys` and `colour` next to the title and the image.

## How a game lights its keys (later slices)

1. The game is detected as today (`HomeWidgets`: `gameState` has `active` and `process`; Windows looks at the process list, Linux at MangoHud).
2. A small **bridge in `Wiring.cpp`** (not in the keyboard component) hears "game started, process X" and "game ended". The rule of `AGENTS.md` stays:
   the keyboard-owning component never calls into the screen controllers and is never called by them; the bridge is the only place that knows both.
3. For a game with a setting, the bridge asks the lighting controller, through its existing signal call, to light the resolved LEDs under the client
   `galleond-game`, and to clear that client when the game ends. Signals last at most 24 hours: a very long session refreshes them.
4. With the live lighting **off**, nothing is lit (decision to confirm): the game mode never switches the keyboard on by itself.

## Security and privacy (AGENTS.md, rules 1 to 8)

- The setting is a **fixed list of keys to light**, never a reaction to a press; nothing here reads, stores or sends a key press (rule 3). A light on
  the same keys for the whole game shows nothing of what is typed (rule 8 is about a light that follows a press).
- It is **bounded** and **validated** before use; a configuration file edited by hand or damaged is refused, never "cleaned" (rule: external data is
  untrusted). Reading the profile will come with its own tests and fuzz target, like the other parsers.
- The client name `galleond-game` is **reserved**: the code that takes requests from other programs (D-Bus, local endpoint, `galleon-key-signal`)
  must refuse it, so that a program cannot clear or replace what the game mode lights. A test comes with that change.
- The public API gains nothing: no function returns which keys a game lights beyond the configuration file the person owns.

## Order of the next pull requests

1. **Storage and validation** of `keys` and `colour` in the game profile (parser, tests, fuzz). 
2. **The bridge**: game started/ended lights and clears the keys (`Wiring.cpp`, reserved client, tests with fakes).
3. **The "Mode Jeu" tab**: menu of games, keys on the drawing, FPS button, colour (four languages).
4. **More launchers in the detection** (Rockstar, CD Projekt, Ubisoft Connect, Battle.net, Xbox, Amazon, itch.io), one per pull request, each from a
   cited source or a real sample, read-only metadata with bounded sizes. Already read: Steam (library and added games), Epic and Legendary, GOG
   (registry), EA, Heroic, and Lutris and Bottles on Linux.
5. **The `*.keys-fx` engine and format** (the rest of the first item): LED positions are measured; next a pure engine of effects (a sky by the hour
   first, no key press), then the file format with strict validation and a fuzz target, an editor in Bosun, the reactive effects (press detection
   in galleond only, off by default, explicit, with the review of the logs and frames the rules ask for), and the exchange of files. See
   `ROADMAP.md`, section 4, for the notes and the owner's decisions on the file (active content refused as a whole).

## Decisions to confirm with the owner

- Which games the menu lists: only those already seen by GalleonCore, or every installed and detected game.
- A colour per game, or one colour for all (the model has one per game).
- Other presets than FPS (arrows, space bar, Shift and Ctrl), later.
- Nothing lit while the live lighting is off (proposed), or the game mode may switch it on for the length of the game.
