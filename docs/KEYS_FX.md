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
   `galleond-game`, and to clear that client when the game ends. Signals last at most 24 hours: a game session longer than that loses its keys (not refreshed).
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

1. **Storage and validation** of `keys` and `colour` in the game profile (parser, tests, fuzz). **Done (3 December 2026)**: `daemon/GameKeysConfig`
   reads and writes `keys` (a list of 1 to 16 names of physical keys, each once) and `colour` (`#rrggbb`, exactly) in the profile of `widgets.json`,
   next to `title` and `image`; `HomeWidgets::setGameKeys` and `gameKeysFor`; a profile whose keys or colour are not valid keeps its title and
   image and loses them at load; `fuzz_game_keys_config`. Nothing uses them yet.
2. **The bridge**: game started/ended lights and clears the keys. **Done (3 December 2026)**: `ScreenController::gameKeysChanged` says what the running
   game wants lit; `connectGameToKeyboard` (`Wiring.cpp`) hands it to `GameKeysLighting` (pure, two functions given: light, clear), which uses the
   signal board under `galleond-game`; lit again when the live lighting comes back; `KeySignalsService` refuses the name `galleond-game` to every
   program (set, clear, clear all, sender gone). Not seen on the keyboard yet; nothing edits the keys but the configuration file until the tab exists.
3. **The "Mode Jeu" tab**: menu of games, keys on the drawing, FPS button, colour (four languages). **Done (3 December 2026)**: a section "Keys lit during
   the game" in the tab: a drop-down menu with one entry per game (the profiles are grouped by title, so a game with several executables is one entry; the
   game that runs is added), and Apply writes the keys to every executable of the chosen game, the keys clicked on the drawing of the keyboard, an FPS button (W A S D),
   "No key", the colour among the usual swatches; saved by the tab's Apply with the title and the image. The clicks, the preset and the 16-key limit are
   `toggledGameKey`, `fpsGameKeyNames` and `gameKeyNameOfUsage` (pure, `GameKeysConfig`). Not seen on the keyboard yet.
4. **More launchers in the detection** (Rockstar, CD Projekt, Ubisoft Connect, Battle.net, Xbox, Amazon, itch.io), one per pull request, each from a
   cited source or a real sample, read-only metadata with bounded sizes. Already read: Steam (library and added games), Epic and Legendary, GOG
   (registry), EA, Heroic, and Lutris and Bottles on Linux.
5. **The `*.keys-fx` engine and format** (the rest of the first item; its rules are above; **slice 1 done on 3 December 2026**: the model, the reader and the fuzz target of the format version 1, see below; **slice 2 done on 4 December 2026**: galleond plays an effect, see "Playing an effect" below; next: the SVG textures, then the editor): LED positions are measured; next a pure engine of effects (a sky by the hour
   first, no key press), then the file format with strict validation and a fuzz target, an editor in Bosun, the reactive effects (press detection
   in galleond only, off by default, explicit, with the review of the logs and frames the rules ask for), and the exchange of files. See
   `ROADMAP.md`, section 4, for the notes and the owner's decisions on the file (active content refused as a whole).

## An effect per game (design, decisions of the owner, 6 December 2026; nothing is coded)

A game profile may name an effect. When the game starts, galleond plays that effect instead of the active one, and puts the active effect
back when the game ends. **The keys of the game and the effect of the game coexist**: the keys are an overlay over the effect, as in the
stack of layers above. Same rules as for the keys of a game: with the live lighting off nothing is lit (the game never switches the keyboard
on); a game never switches the detection of key presses on (an effect that reacts to presses plays its reaction only if the person turned
that detection on in Bosun). Pieces, one pull request each:

1. **Storage and validation. Done (7 December 2026, code and tests):** the `effect` field of the game profile in `widgets.json`, next to `keys`,
   `colour`, `title` and `image`. It is the **file name** of an effect of the library, never a path: `isSafeKeysFxFileName` (now in
   `KeysFxFileName.h`, Qt Core only, shared with the library) is the one rule, so `..`, `/`, `\`, the name of the active copy, a
   non-string or an over-long name are refused. A profile whose `effect` is not valid loses only that, and keeps its title, image, keys and
   colour; an effect needs no keys and bad keys never cost the effect. `parseGameEffect`, `gameEffectForRunning` (the executable first,
   then the first profile of the same title, as for the keys), `isEmptyGameProfile`, `HomeWidgets::setGameEffectFor` / `setGameEffect` /
   `gameEffectFor`; the fuzz target `fuzz_game_keys_config` checks that what is kept is always a safe name. Whether the file exists is looked
   at when the game starts (piece 2), not at storage: nothing plays yet.
2. **The bridge. Done (7 December 2026, code and tests, not seen on the keyboard):** `ScreenController::gameEffectWanted` / `gameEffectChanged`
   (as the keys: the effect of the running game, nothing when no game runs) and `connectGameToEffect` (`Wiring.cpp`, the one place where the screen
   side meets the keyboard side) hand it to `KeysFxApplier::setGameEffect`. The effect is read once from the library folder
   (`loadKeysFx`: the strict reader, a safe file name only) and is then the effect that plays instead of the active one; the keys of the game stay an
   overlay. A change of the active file during the game waits for its end, when the active file is read again (or no effect, if the file is gone). A
   game effect that is gone, refused by the reader or refused by the lighting is the active effect again, with a warning that gives the reason and
   never the game. Chosen while the lighting is off, it plays when the lighting is switched on; it never switches the lighting or the detection of key
   presses on (an effect that reacts to presses plays its reaction only if the person turned that detection on). The journal names the effect, never the
   game. Tests: `test_lightingcontroller` (five, one mutation checked). The emission of `gameEffectChanged` from the game state is not unit-tested
   (nothing can fake a running game in `ScreenController` tests, as for the keys); it is to be seen on the machine.
3. **The menu in the "Mode Jeu" tab. Done (7 December 2026, code and tests, not seen on the machine):** under the keys of the game, a section "Effect during
   the game" with a menu: "No effect for this game (the active effect keeps playing)" and the usable effects of the library (`KeysFxStore.effects`, passed
   down Bosun → `GamingPage` → `GameModePage`). The choice is a draft saved by Apply with the keys, for every executable of the game (`setGameEffectFor`);
   an effect that is no longer in the library is shown by its file name and kept until the person changes it; an effect chosen with no game in the menu
   is not saved and the page says so. Texts in four languages. Test: `test_bosun` (one, mutation checked).
   The menu also offers the effects that come with the program and are not in the library yet (`KeysFxStore.presetNames`); choosing one saves it in the
   library first (`addPreset`), so a game always names a library file, the only thing the daemon plays. The menu reads the folder again when it opens.

Each with its tests and the privacy review.

## Rules of the `*.keys-fx` format (decided by the owner, 3 December 2026)

A `*.keys-fx` file is **declarative data**. It contains no executable of any kind: no script, no binary, no expression language, and no
active content in the SVG textures it carries. galleond interprets it; the file never receives which keys were pressed.

**Refused as a whole.** A file that breaks one rule below is refused in its entirety: it is never "cleaned" or corrected (an invalid entry of
an ordinary configuration is ignored; an invalid effect file is not). Each rule has its own test, and the validator is fuzzed like the other
parsers. Active content, listed in the specification and tested one by one: script elements and event attributes (`on...`); `foreignObject`;
every external reference (an `href` or `xlink:href` to anything but an element of the same file, an external `<image>`, `url(...)` outside the
file, `@import`); the SVG animation elements (`animate`, `animateTransform`, `set`, ...); `DOCTYPE` and `ENTITY` declarations; embedded CSS
beyond a fixed subset; personal metadata (paths, the author's name from an editor).

**Limits, per file.** Any excess refuses the file:

| What | Limit | Counted how |
| --- | --- | --- |
| Size of the file | 256 KiB | everything in it, **all the SVG textures included** |
| Size of the SVG textures | 128 KiB in total | all the textures together, inside the 256 KiB of the file (decided by the owner, 4 December 2026) |
| Number of SVG textures | 4 (decided by the owner, 4 December 2026) | the textures of the whole file |
| Keyframes | 64 | **in total for the file**, not per track |
| Duration | 60 seconds | the longest timeline |
| Instructions | 32 | **in total for the file** (the rules, like "on a key press, ...") |

How they are counted:

- A **keyframe** is an instant of the animation and says which texture or colour is shown then. Interpolating between two consecutive keyframes
  (a fade) is a **mode of the passage**: it creates no keyframe. Four textures placed at four instants use four of the 64 keyframes, whatever the
  fade between them.
- An **instruction** is a rule that does not depend on time, for instance a reaction to a key press.
- An SVG texture is **static**: it is drawn once when the file is opened, into one colour per LED (146 colours). A fade between two textures is then
  a mix of two lists of colours, computed for each frame of the keyboard: little work, and no animated SVG.

## The format, version 1 (first slice of the engine, 3 December 2026)

What exists: the **model and its checks** (`lib/keyboard/KeysFx.{h,cpp}`, pure) and the **strict reader and writer** of the file (`daemon/KeysFxFile`),
with a fuzz target (`fuzz_keys_fx_file`). **Not wired**: nothing plays an effect yet, and nothing in Bosun offers one.

The file is JSON with exactly these keys (an extra or missing key, or a value of the wrong kind, refuses the file):

```json
{ "format": "galleon-keys-fx", "version": 1, "name": "Ocean", "duration": 10, "loop": true,
  "keyframes": [ {"at": 0, "colour": "#000040"}, {"at": 5, "colour": "#0000a0", "blend": "fade"} ],
  "instructions": [ {"on": "keypress", "do": "glow", "colour": "#4080ff"},
                    {"on": "keypress", "do": "ripple", "colour": "#80c0ff", "speed": 300, "width": 40, "duration": 1.2} ] }
```

- `keyframes`: the **base colour** through time. The first is at 0, they follow each other strictly, none is after `duration`. `blend` is `"step"`
  (default: the colour is held until the next keyframe) or `"fade"` (a straight line in each channel to the next keyframe; the last one fades back to
  the first when the effect loops, and is held when it does not). A fade creates no keyframe.
- `instructions`: reactions, each independent of time. The only trigger is `"keypress"`, and it **carries nothing**: the effect never learns which key.
  `glow` (a colour) and `ripple` (a colour and the settings of `Ripple.h`, with the same bounds) are the two that exist.
- Colours are `#rrggbb`, exactly. The name is 1 to 64 plain ASCII characters (never a path or an author).
- Limits (any excess refuses the whole file): 256 KiB, 64 keyframes, 32 instructions, 60 seconds. The checks are the same in the reader and in the
  model, and a file that passes is written back as the same effect.
- **No pictures in version 1.** A version 1 file has no way to carry a texture: a `textures` part or a `texture` in a keyframe is refused as an unknown key.
  Textures are version 2, below.
- A duplicated key inside one JSON object is not detected (the parser keeps the last one); the file is still checked in full afterwards.

## First reactive effect: the ripple (idea of the owner, 3 December 2026)

**State (3 December 2026): the pure engine is done** (`lib/keyboard/Ripple.{h,cpp}`: `RippleSettings`, `rippleShare`, `RippleBoard`, tested by
`test_ripple`); it is **not wired** to the press source or to Bosun yet. It gives each LED a share of the wave and the drawing over the frame is the
glow's own `withGlow`. Defaults: 300 mm/s, a ring of 40 mm (about two keys), 1.2 seconds; at most 8 waves at once; a width that is at least a tenth of
the speed so that the ring cannot jump over a LED between two images at about 20 images a second.

Dark blue keys; when a key is pressed, a wave of lighter blue leaves that key and spreads over the neighbouring keys, fading as it goes, like a
stone in a pond.

- It runs in **galleond**, never in Bosun (Bosun does not open the keyboard or read keys; the effect must work with the window closed). Bosun
  chooses the effect and its settings and shows a preview. The press is used at once, in memory, bounded, and never passed on (rules 1 to 3); the
  lighting trace is cut while the effect runs, as for the glow, because a wave that starts at a key shows that key (rule 8).
- Pure engine: for each LED, the distance to the pressed key (the LED positions are measured, in millimetres) is compared with the radius of the
  ring, which grows with the age of the press at a given speed; the brightness follows the distance to the ring and falls with the age. A limited
  number of waves at once, so that fast typing cannot grow it. Built beside `GlowBoard`, first as a second style of the existing reactive setting,
  then written as **one instruction** of a `*.keys-fx` file (a colour of the base, a colour of the wave, a speed in mm/s, a width, a duration).

## Decisions to confirm with the owner

- Which games the menu lists: only those already seen by GalleonCore, or every installed and detected game.
- A colour per game, or one colour for all (the model has one per game).
- Other presets than FPS (arrows, space bar, Shift and Ctrl), later.
- Nothing lit while the live lighting is off (proposed, and what the bridge does now: the keys are shown when the lighting is switched on during the game), or the game mode may switch it on for the length of the game.

## Playing an effect (slice 2, 4 December 2026)

galleond plays the file `~/.config/galleoncore/keys-fx/active.keys-fx` (on Windows, the same name under the configuration folder) while the live lighting is on.
An effect is chosen in Bosun (Keyboard tab, live lighting: "Keyboard effects"), which copies the chosen file to that name; deleting the file, or "Stop", stops the effect. The effects of the person are the `*.keys-fx` files of the same folder (`daemon/KeysFxLibrary`); Bosun lists them by the name found in each file, refuses to play one that the strict reader refuses, and starts the list with the models that come with the program (Ocean, Embers, Aurora, Calm).

- **The base.** The colour of the effect, at the time since it started playing, replaces the base of the appearance (`withKeysFxColour`). The retouches and
  the level of the appearance stay. Over it come, as before: the glow or the ripple, the signals of the programs (and the game mode), and the night.
- **The file is read** when the lighting is switched on, and again when it changes while the lighting is on. No file, or a refused one, at switch-on means no
  effect. A file that becomes refused while playing is ignored (the effect stays); a file that is deleted removes the effect.
- **The reactions.** The effect gives the styles used by the reactive glow in place of the person's own: **the first glow and the first ripple** of its
  instructions, drawn together in the order of the file (a later one over an earlier one). A second glow, or a second ripple, passes the checks and is
  ignored for now. **It never switches the detection of key presses on**: the glow only runs when the person turned it on in Bosun.
- The log says the name of the effect and the number of keyframes and instructions, and nothing else.

Example (a slow blue breathing with a ripple; save it as `active.keys-fx`):

```json
{ "format": "galleon-keys-fx", "version": 1, "name": "Ocean", "duration": 10, "loop": true,
  "keyframes": [ {"at": 0, "colour": "#000040", "blend": "fade"}, {"at": 5, "colour": "#0030a0", "blend": "fade"} ],
  "instructions": [ {"on": "keypress", "do": "ripple", "colour": "#80c0ff", "speed": 300, "width": 40, "duration": 1.2} ] }
```

## Editing an effect in Bosun (slice 3b, 4 December 2026)

In the list of the keyboard effects, "Edit" opens the effect as a draft, and "Uninstall" (asked twice: the second click does it) removes it from the list.
The draft is changed one value at a time, and **every change goes through the checks of the format when it is made** (`daemon/KeysFxEdit`): a change that
would break a rule is refused with the reason and leaves the draft as it was, so the editor never writes a file that galleond would refuse.

- Name (plain ASCII, 1 to 64), length and loop; the length can not be shorter than the last colour.
- Colours over time: a time in steps of a tenth of a second (never the first one, always strictly between its neighbours), a colour, "fades in" or "jumps to it".
  A new colour is added one second after the last (or at the end), as a copy of it.
- Under the keys you press: the glow and the ripple (colour, speed, width, duration). Only the first glow and the first ripple of the file are edited, and
  any other instruction of the file is kept as it was.
- "Save" writes over the file (if it is the one that is played, the played copy is renewed and galleond shows the change); "Save as a copy" adds a new file.
  Both write the file atomically, under a safe name only, and never `active.keys-fx` directly.

Nothing here reads a key press, and editing never switches the detection on: the glow still depends only on "Keys glow under your fingers".

## The preview of an effect in Bosun (slice 3b-2, 4 December 2026)

While an effect is open in the editor, the strip of its colours has a thin line that moves along it and the keyboard drawing next to it shows the colour the
draft has at that moment (`KeysFxEditor.colourAt`, which is `keysFxColourAt`: the same function galleond plays). It restarts from the beginning each time an
effect is opened, repeats when the effect repeats, and holds the last colour when it does not. It is the BASE of the effect only: the glow and the ripple
show on the keyboard under the keys pressed, and the preview never simulates key presses. Nothing is read from the keyboard.

The "fade" of a colour is how it goes to the NEXT one (the last one goes towards the first when the effect repeats), as `keysFxColourAt` plays it; the
editor says "Fades to the next" and "Jumps to the next", and the strip is drawn the same way.

## Create, import and export (slice 4, 5 December 2026)

In the list of the keyboard effects: "Create a new effect" adds a small starting effect and opens it in the editor; "Import…" adds an effect given as a file;
"Export…" (one per effect) writes it out as a file named something.keys-fx. "Breathing" and "RGB cycle" come with the program next to Ocean, Embers, Aurora and Calm.

An imported file is **untrusted data** (it may come from anybody): it must be a regular file of at most 256 KiB (a folder, a device or a pipe is refused, a pipe could
block the window), it is read by the same strict reader as every other file (refused as a whole on any violation, so a file that carries pictures or anything that
is not version 1 is refused), and what is saved in the folder is **the effect the reader understood, written again by Bosun, under a name made from the name of the
effect** (numbered if it is taken, never over another effect): never the bytes of the file as they came, never a name or a path taken from the file. Importing never
plays the effect and never touches the choice of the glow. Exporting reads the effect in full again, writes it atomically, only to a name ending in `.keys-fx`, never
to a folder and never over the played copy. The number of effects in the list stays bounded (64).

## SVG textures: the format, version 2 (slice 5a, 5 December 2026)

Version 2 adds the textures and nothing else. The file is the same JSON object plus one more part, and a keyframe may name a texture:

```json
{ "format": "galleon-keys-fx", "version": 2, "name": "Sky", "duration": 20, "loop": true,
  "keyframes": [ {"at": 0, "colour": "#000040", "texture": "dawn"}, {"at": 10, "colour": "#0030a0", "blend": "fade"} ],
  "instructions": [],
  "textures": [ {"id": "dawn", "svg": "<svg viewBox=\"0 0 100 40\"><rect width=\"100\" height=\"40\" fill=\"#102\"/></svg>"} ] }
```

- Exactly the parts of version 1 plus `textures` (a list, possibly empty). At most **4** textures, at most **128 KiB** of SVG text all together, inside the
  256 KiB of the file. A texture is `{"id", "svg"}` and nothing else; the id is 1 to 16 of `a-z`, `0-9` and `-`, unique in the file.
- A keyframe may have `"texture"`: the id of a texture of the file. Its `colour` stays required: it is what is shown where a texture cannot be (and in every
  version of the program that does not play textures). A texture that no keyframe names is allowed.
- The writer writes version 1 as long as there is no texture and no keyframe names one, so a file without pictures stays readable by earlier versions. A file that
  would be larger than 256 KiB once written (the JSON escapes make a line break two bytes) is not written, never cut.
- Slice 5a only stored and checked the textures; slice 5b (below) draws them on the keyboard.

### What an SVG texture may contain (`lib/keyboard/SvgTexture.h`, `checkSvgTexture`)

An SVG file is an image that can also be a program. A texture comes from somebody else, so it is accepted **only if everything in it is on a short list of what is
known to be harmless**; one thing off the list refuses the whole texture (and so the whole file). The list is of what is allowed, not of what is forbidden: an
element or attribute nobody thought of is refused. Nothing is cleaned or rewritten, the bytes that were checked are the bytes that are kept.

| Part | Allowed | Everything else |
|---|---|---|
| Document | one root `svg`; printable ASCII, space, tab, line breaks; no text between elements | any other byte (UTF-8, control characters, a NUL), an XML declaration, `DOCTYPE`, comment, CDATA, processing instruction, **any `&`** (so no entity, no billion-laughs), a second root |
| Elements | `svg` (root), `g`, `defs` (only in `svg`), `linearGradient` and `radialGradient` (only in `defs`), `stop` (only in a gradient), `rect`, `circle`, `ellipse`, `line`, `polyline`, `polygon`, `path` (in `svg` or `g`; shapes have no child) | `script`, `foreignObject`, `image`, `use`, `style`, `text`, `a`, `animate`, `animateTransform`, `set`, `filter`, `mask`, `pattern`, `symbol`, `switch`, `metadata`, any namespace prefix |
| Attributes | a short list per element (below) | `style`, `class`, `href`, `xlink:href`, every `on...` event, `data-...`, editor metadata (`inkscape:`, `sodipodi:`), a repeated attribute, more than 16 per element |
| Colours | `none`, `#rgb`, `#rrggbb`, and `url(#id)` of a gradient **of the same texture** (the id must exist and be a gradient) | names (`red`), `rgb()`, `currentColor`, any other `url(...)` |
| Numbers | plain decimal numbers (`12`, `-.5`, `1e2`), at most 24 characters, at most 1,000,000 in size, no unit (a few gradient values take `%`) | `inf`, `nan`, hexadecimal, units (`px`), a number out of range |
| Transforms | `matrix(6)`, `translate(1-2)`, `scale(1-2)`, `rotate(1 or 3)`, `skewX(1)`, `skewY(1)`; at most 8 of them, 256 characters | anything else |
| Path data | `M L H V C S Q T Z` (and their lower-case forms), starting with a move, the right number of numbers for each command | arcs (`A`, `a`), an unknown letter, a missing number |
| Size | 128 KiB, 8 levels, 500 elements, 30,000 numbers, 32 KiB in one attribute | refused as too big |

The attributes: `svg`: `viewBox` (required, positive size), `width`, `height`, `xmlns` (only `http://www.w3.org/2000/svg`), `version` (`1.0` or `1.1`),
`preserveAspectRatio` (a few fixed words). `g` and the shapes: `id`, `fill`, `stroke`, `stroke-width`, `opacity`, `fill-opacity`, `stroke-opacity`, `fill-rule`,
`stroke-linecap`, `stroke-linejoin`, `transform`, plus their own geometry (`x y width height rx ry`, `cx cy r rx ry`, `x1 y1 x2 y2`, `points` with pairs of
numbers, `d`). `defs`: `id`. Gradients: `id`, their coordinates, `gradientUnits`, `gradientTransform`, `spreadMethod`. `stop`: `offset`, `stop-color`, `stop-opacity`.

Security review of this slice (AGENTS.md, rule 7), for the pull request: the texture is external data and is validated in full before anything uses it (length,
characters, structure, values, references); a texture is read with no parser of the system (no XML library, so no external entity, DTD or network access is possible),
by a single scanner with an explicit stack, bounded in time and memory; the check is pure (nothing is opened, logged or kept) and its error messages carry
no part of the texture; it is fuzzed (`fuzz/fuzz_svg_texture.cpp`, 60 s in the CI, and the keys-effect file fuzzer reaches it) and tested with an attack corpus
(`tests/test_svgtexture.cpp`, `tests/test_keysfxfile.cpp`). Nothing here observes a key press, and a texture cannot carry or receive one.

## Drawing the textures on the keyboard (slice 5b, 5 December 2026)

A keyframe that names a texture shows **the texture over its own colour** (`colour` is the background: it shows wherever the texture draws nothing, and on
every key that has no measured position). galleond plays it as follows, all in `lib/keyboard` (pure) and `daemon/LightingWorker.h`:

- **The picture is not rasterised.** `SvgImage` (`SvgImage.h`) turns an already checked texture into polygons (curves cut into 12 straight pieces, circles into
  48 sides) and works out the colour of ONE POINT by going through the shapes in order: fill (non-zero or even-odd rule), stroke, opacities, linear and radial
  gradients, transforms. A LED is a point, so 146 points are asked, and the work and memory are bounded by what the check allows. `SvgImage::parse` runs
  `checkSvgTexture` again itself: a texture that was not checked cannot be drawn. A heavy texture (the largest the check allows, about 24,000 segments) takes about
  0.1 s once, when the effect is set.
- **Where a LED is in the picture**: the box of the measured LED positions (`data/devices/galleon-100-sd-led-positions.json`) is stretched over the whole viewBox,
  so the left edge of the keyboard is the left edge of the picture and the top row is the top.
- **Simplifications, said plainly**: rounded corners (`rx`, `ry`) are ignored; the focus of a radial gradient (`fx`, `fy`) is ignored; strokes have round ends and
  joins; `preserveAspectRatio` is not applied (the picture is stretched); a group's opacity multiplies the opacity of what it holds, one by one.
- **The fade between two textures** (and between a texture and a plain colour) is a straight mix, key by key, of the two pictures
  (`keysFxLedColoursAt`), in the same proportion as the colour of a fade (`keysFxSegmentAt`, which `keysFxColourAt` also uses: a colour and a picture change at
  the same moments). A `step` holds the picture until the next keyframe. The pictures of the keyframes are worked out once when the effect is set, never at each
  tick; a still picture sends one frame and then nothing.
- The glow and the ripple (the reactions to a key press) are drawn over the picture as they are over a colour; nothing about a key press reaches a texture.
- The picture is handed to the lighting as `BaseType::Texture` (one colour per LED). Like the hidden rain, it is **never written to a file**
  (`writeAppearance` refuses it, `parseAppearance` does not know it).

Slice 5c (below) adds the editor and the preview.

## Pictures in the editor of Bosun (slice 5c, 5 December 2026)

In the editor of an effect, under the colours: **Pictures** lists the SVG textures of the effect, with "Add a picture…" (a native file chooser) and, for each one,
"Remove". Under the colour that is chosen on the strip, **Picture over this colour** offers "None" and each picture of the effect.

- **A picture file is untrusted.** It must be a regular file of at most 128 KiB (a folder, a device or a pipe is refused; only that many bytes are ever read), and it
  is then checked as a whole by `checkSvgTexture`: a picture that is not on the list is refused with the reason in words ("this picture cannot be used: the
  texture has an element that is not allowed"), and the effect stays as it was. An effect has at most 4 pictures and 128 KiB of them together.
- **The name of a picture** (its id in the file) is made from the name of the file: letters and digits in lower case, other characters as one "-", at most 16
  characters, a number added if it is taken (`keysFxTextureIdFor`).
- **A picture is never taken away from under a colour silently**: removing one that a colour shows is refused, and says which colour; choose "None" or another picture
  for that colour first.
- **The preview** (the keyboard drawing of the editor) plays the pictures too, key by key, from the same functions galleond plays (`keysFxLooks`,
  `keysFxLedColoursAt`, the LED positions of the keyboard): the picture over its colour, and the mix between two pictures where the effect fades. An effect of
  colours only keeps the one-colour drawing. The pictures are drawn when the draft changes (never at each step of the preview).
- Saving writes the effect (version 2 as soon as a colour shows a picture). Nothing here plays anything, reads a key press or talks to the keyboard.

Security review of this slice (AGENTS.md, rule 7): the only new external input is the picture file chosen by the person in Bosun. It goes through
`readSvgTextureFile` (regular file, bounded read) and `checkSvgTexture` (closed list) before it is kept in the draft, and the draft is written only through the
strict writer. Bosun still never opens the keyboard.

## Continuous fades between pictures (slice 5d, 5 December 2026)

A fade, pictures included, goes in a straight line in time over the **whole** slice between two keyframes, from the first picture of a slice to the next one:
no stop at a keyframe, no jump, the same speed throughout. With four pictures of 1.5 s each, looping, the effect is
picture 1 → 1.5 s fade → picture 2 → 1.5 s fade → picture 3 → 1.5 s fade → picture 4 → 1.5 s fade → picture 1. The fade is worked out colour by colour over
the colours of the pictures (LED by LED), not only between the colours of the strip. It is the same function (`keysFxSegmentAt`) for the keyboard, the base
colour and the preview of Bosun, and the preview now steps every 50 ms like the keyboard (it was 125 ms). (An easing curve was tried and dropped: it slowed
each fade to nothing at the keyframes, which looks like a pause.) No new input, nothing written: nothing to add to the security review.

## Opening a `.keys-fx` file (slice 6, 5 December 2026)

`.keys-fx` files have an icon and a file type (`application/x-galleoncore-keys-fx`; `GalleonCore.KeysFx` on Windows), and a double click opens Bosun on them:

1. **Bosun is not open**: it starts with the file as its argument (`galleon-bosun effect.keys-fx`; `%f` in the desktop entry, `"%1"` in the Windows open verb).
2. **Bosun is open** (also hidden in the notification area): the new program hands the file *name* to it through a local socket of the current user (`FileHandoff.h`:
   a socket only the user can use on Linux, a per-user pipe on Windows) and quits, so there is only one window. If nobody answers in 1.5 s it runs by itself.
3. Bosun reads the file in full with the strict reader (`readKeysFxFile`: a regular file of at most 256 KiB, nothing the reader does not accept) and **shows what it
   holds**: name, duration, number of colours and pictures, whether it repeats. A file that is refused shows the reason and nothing else.
4. **Nothing is added before the person says yes.** "Add" saves the effect that was *shown* (not the file read again, so a file replaced meanwhile changes nothing),
   written again by this code under a safe file name. It is only added to the list; it does not play until it is chosen.
5. **A name that is taken never replaces an effect**: the new one is added as "Name (2)" (then 3, ...), and the window says so. The file it is saved in is chosen
   by `saveKeysFx`, which never writes over a file either.

Security review of this slice (AGENTS.md rule 7): two new external inputs.
- The **effect file**: the same strict reader as any import, in a bounded read; the confirmation adds a human step before anything is saved.
- The **hand-over message**: any program of the same user can write to the socket, so it is untrusted. It must be exactly `GALLEON-BOSUN-OPEN 1`, a newline, one
  absolute path of at most 4096 bytes of valid UTF-8 without a control character ending in `.keys-fx`, and a newline; anything else is answered "no" and dropped, a
  connection that says nothing is closed after 2 s, at most 4 are open at once, and one offer waits at a time (a later one replaces it, nothing queues). A message
  can only make Bosun *ask*; it cannot add, play or write anything, and it carries nothing but a file name. A running Bosun is never replaced by a second one that wants
  its name (the name is only taken when nobody answers on it). No key press is read, kept or sent.
- Windows: the file type is registered for the current user only (HKCU), the command line quotes both paths, and uninstall removes only what the installer wrote.

Fuzzing: `fuzz/fuzz_file_handoff.cpp` feeds the message parser (whatever it accepts follows the rules and survives being sent again; 2 million mutations were run clean under ASan/UBSan with a standalone driver, the libFuzzer run is in the Clang CI build).

Tests: `test_filehandoff` (the message and its refusals, the socket, a second server, nobody listening), `test_keysfxincoming` (shown, yes, no, taken name, refused file,
shown-is-what-is-added, four pictures with their times and fades kept), `test_keysfxlibrary`, `test_bosun` (the question in the real window), and `tools/test_theme_icon.py`
(MIME file, icons, RPM, desktop entry, the NSIS keys and open command, and that the installer test checks them). The same Qt tests run on Linux and Windows; the installer
test (`test-setup.ps1`) checks the registry keys on Windows. A real effect of four pictures (the "OnTheBeach" file of the owner) was checked by hand: accepted,
added, and read back equal (four pictures, four colours, 8 s, a fade at each colour, repeating).


## One state for every drawing (7 December 2026, piece 1 of 3)

Several drawings of the keyboard and the module in Bosun (the keyboard tab, the Mode Jeu tab, the effect editor) each worked out alone what the keyboard
really shows. The plan, in three pieces, with the decision of the owner:

1. **One source of truth** (done: code and tests, nothing changes on screen). `bosun/ShownState.h`: a pure function `shownState` takes the lighting state of
   galleond, whether a custom effect is chosen, and the theme count and last theme looked at, and answers *who drives the keys* (`corsair`, `appearance`,
   `effect`), whether galleond really holds the keys (`keysShowDrawing`, true only in the state `holding`) and which theme the module shows. `Bosun.qml` reads
   it through `BosunBackend::shownState` (a thin wrapper) for the three mode entries, the drawing of the keyboard tab and the module's theme. It reads no
   file, asks no daemon and sends nothing.
2. **Every drawing follows it** (done, 8 December 2026: code and tests, not seen on a desktop): `Bosun.qml` builds what the module shows once
   (`moduleShown`: theme name, colour and the picture of each of its 12 keys, from `shownState`) and hands it to every drawing of the keyboard: the keyboard
   tab, the Mode Jeu tab (`GamingPage` → `GameModePage`) and the effect editor (`KeysFxPanel` → `KeysFxColours` → `KeysFxPreview`). Before, only the keyboard
   tab drew the module's theme; the other two showed an empty module. The lit keys of the Mode Jeu drawing (the keys of the game) and the effect editor
   (the effect being edited) remain what they are: previews of what is edited, not of the real state. Test: `test_bosun`, one test comparing the three.
3. **The exception of the game profiles** (done, 8 December 2026: code and tests, not seen on a desktop): the drawing of the game being edited in the Mode Jeu
   tab shows the effect chosen for the game on the keyboard (its background, moving as it does on the keys), with the keys of the game over it as the daemon does,
   while the module stays the one of the single source of truth, in step with the other drawings. The effect is drawn by `KeysFxPreviewer`, a **read-only object
   separate from the real state**: it reads a library file with the strict reader and answers its colours at a moment; it writes no file (never `active.keys-fx`),
   plays nothing and has no way to reach galleond. `tools/test_preview_isolation.py` checks that its sources include and call nothing that writes or sends.
   `test_keysfxpreviewer` checks that showing writes nothing and that a refused file shows nothing; a `test_bosun` test checks that choosing an effect for the
   drawing saves nothing and plays nothing. Only the background is drawn: the reactions (glow, ripple) answer key presses, which a preview never observes.
   The sampling of an effect (`KeysFxSampling`) is shared with the effect editor, so the two drawings agree.

Rule for 3: the **preview of a game profile is a separate object from the real state, never written into it**, and nothing of it can reach the keyboard until
the game really runs: the code of the preview has no path to a D-Bus call or to the local IPC, and a test checks that previewing sends no command.

## The keyboard that follows the screensaver (8 December 2026, piece 1: the pure part)

Idea of the owner (24 November, decided 8 December): while the module plays its screensaver video, the keyboard takes its colours from the same video, so the two
look like one. Decisions: the colours come **by zones** (each LED takes the average colour of the zone of the image around it); the whole keyboard, the light bar
included; some **random drift** so that a loop is never exactly the same twice; the frames are limited to what the keyboard can take (8 a second for now: that is what
the live lighting draws; the maximum of the keyboard was not measured); when the screensaver stops, the keyboard goes back to what it showed before. It is off by
default and visible in Bosun, it never runs when the live lighting is off, and it observes nothing about key presses: the colours come from the image alone.

Plan in three pieces, one pull request each:
1. **The pure part** (done: code and tests, nothing is connected yet): `daemon/ScreensaverLeds`. `zoneColours` stretches the image over the box of the LED places
   (`data/devices/galleon-100-sd-led-positions.json`) and gives each LED the average of the zone around it (14 mm); `LedSmoother` glides towards the new colours (no
   flicker) and drifts each LED around its colour with a deterministic noise (the same seed gives the same drift; a dark LED stays dark); `RateGate` lets at most so
   many images through a second. The image comes from a decoder and is **untrusted**: its size is checked against its bytes and a limit (2048 pixels a side) before
   anything is read. Time is an argument, so it is tested without waiting. Tests: `test_screensaverleds` (20, mutations caught); fuzz target `fuzz_screensaver_leds`.
2. **In galleond** (done: code and tests; nothing in Bosun yet, so it stays off): `ScreensaverController` announces each frame it already decodes (`frameShown`);
   `ScreensaverFollower` (keyboard side) lets at most 8 a second through, takes the zone colours, smooths them and hands them to `LightingController::followColours`,
   which shows them as the base picture under the key signals and glow (the same "tool scene" slot as a tool, so night still silences it). `Wiring.cpp` is the only
   place where the Stream Deck side and the keyboard side meet; the keyboard side never calls the Stream Deck side. When the screensaver stops, `stopFollowing`
   gives the previous appearance and effect back. The choice is `screensaver-follow.json` (`{"version":1,"allow":false,"variation":15}`), read like any file from disk
   (strict, 256 bytes at most, missing or damaged means off); galleond only reads it, Bosun will write it. Following never switches the live lighting on. Tests:
   `test_lightingcontroller` (follower and `followColours`), `test_screensaverfollowaccess`; fuzz target `fuzz_screensaver_follow`.
3. **In Bosun** (done, setting only): in the Screensavers tab, a section "The keyboard follows the screensaver" with its state always shown (a switch, off by default) and
   the amount of variation (none, a little, more: 0, 15 or 35 percent), written at each change to `screensaver-follow.json` by `ScreensaverFollowStore` (the file galleond
   reads). The section is shown only where the live lighting exists. Tests: `test_screensaverfollowstore`, and two in `test_bosun`. The preview in the drawing of the
   keyboard is not done: to see the result, play a screensaver with the live lighting on.
