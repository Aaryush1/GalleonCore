<!--
SPDX-FileCopyrightText: 2026 Paul Woisard
SPDX-License-Identifier: GPL-3.0-or-later
-->

# The keys glow under your fingers (Linux and Windows)

When this is on, the key you just pressed lights up in cyan and fades out in a second and a half, over whatever the keyboard shows. It is the first
feature of GalleonCore that has to read the key presses of the keyboard, so it is built under the rules of AGENTS.md ("Security and privacy by design").
Everything below is a promise the code keeps and a test checks.

## Turning it on

**Off by default.** In Bosun (Keyboard tab, live lighting) the line "Keys glow under your fingers" shows the state, always, and one click changes it. Once it
is on, "Colour of the keys you press" offers the same colours as the keyboard (a few swatches, or `#rrggbb`), cyan until you choose another. Bosun writes
`~/.config/galleoncore/key-glow.json` (`{"version":2,"allow":true,"colour":"#00c8ff","style":"glow","speed":300}`); galleond only reads it, once a second, so
unticking the box stops everything within the second and a new colour, style or speed shows within the second. The file is read as untrusted like any other:
exactly the keys of its version, a true or false, a colour of the form `#rrggbb`, a style that is `glow` or `ripple`, a whole speed from 50 to 1000, a few
hundred bytes at most; anything else means off and cyan, and nothing is taken from a part of a damaged file. Version 1 (the first three keys) is still read, as
a glow at the default speed.

**Two styles** (added 4 December 2026, with the pure engine of `lib/keyboard/Ripple.h`): *Glow*, the key you press lights and fades in a second and a half; and
*Ripple*, a ring leaves that key at `speed` millimetres per second (slow 150, medium 300, fast 600 in Bosun) and spreads over the keys around it, fading as it
goes, like a stone dropped in a pond. The keys keep the colour of the keyboard; the ring is drawn in the colour chosen here. It is the same source of key presses,
the same switch, the same pause of the trace: only the drawing differs. Changing the style forgets the touches of the other one, and at most 8 waves run at once
(the oldest is dropped), each for at most 3 seconds. A key whose light was not measured starts no wave. Seen on the keyboard: **not yet**. Switching the
glow off keeps the colour for next time, and choosing a colour never switches the glow on. No program on the bus can change it, and nothing here switches the live lighting on: the glow only runs while the live lighting is on.
To try it without the window, write that file by hand. A missing, oversized or damaged file means off.

Seen working by the owner on the physical keyboard (Linux, 24 November 2026): the glow follows the keys and the settings window is clearer. The latency was not measured.

On Linux and on Windows. Only the source of key presses differs; the choice, the colour, the glow, the pause of the trace and every promise below are the same.
**Seen working by the owner on the physical keyboard on Windows 11 on 25 November 2026**: it works "exactly like on Linux" (the choice, the colour, stopping it, and text typed in another program is unchanged); the CI checks what needs no keyboard. The latency was not measured, and the rows of the recipe about another keyboard and the night (9.6 and 9.7) were not done. When the glow was ticked, no alert of Windows or of a security product was shown (row 9.8, one machine); the only warning is SmartScreen at the opening of the Setup, which is not signed yet.
The choice is never offered on a system where galleond has no source of key presses.

## What galleond reads, and what happens to it

- It reads the hidraw node of the keyboard's key interface (`1b1c:2b0c`, the one whose descriptor is a keyboard), **read-only** and **without taking it away
  from the system**: the system keeps receiving every key. `tools/udev/70-galleon.rules` already lets your session open it, so there is no new permission and no
  member of the `input` group is needed. The layout of the reports is the one the keyboard's own descriptor declares (`docs/protocol/README.md`, "Keyboard
  input reports"); the keyboard was measured sending the report of ID 1 only.
- **On Windows** the source is Raw Input (`WindowsRawKeyPressSource`), **not a low-level keyboard hook** (`WH_KEYBOARD_LL`, the way keyloggers listen). Windows is
  asked, for a window of galleond that is never shown, for the events of the keyboards, with `RIDEV_INPUTSINK` (so that they come while another program has the
  focus) and **without** `RIDEV_NOLEGACY`: the keys still reach the program that has the focus, and nothing is blocked, changed or injected. **Each message is first
  read by its header only**, which says which device sent it: the keys of any other keyboard of the computer (the laptop's, a friend's) are never read at all. Only
  a message of the Galleon keyboard (a device whose name has `VID_1B1C&PID_2B0C`, not the Stream Deck module) is read further: its scan code and flags, turned at
  once into a usage with the table of `KeyIdentity.h`, and the structure is cleared. Between `stop()` and `start()` nothing is registered with Windows. A security
  product may take a program that listens to the keyboard through Raw Input for a spy, which it is, for the Galleon keyboard, **only while you chose this effect**.
- It reads **only while the glow is on and the live lighting is on.** Between the two, nothing is opened or read.
- Each report is turned at once into "this LED went down" (the keys whose light was measured), and the bytes are cleared. What is kept is the LED and the
  time of the last touch of at most 64 keys, in memory, for the length of the fade (`ReactiveGlow.h`): **no key, no order, no count, no history, no file and
  no log.** A key held while another is pressed is said again with each report, and glows again: remembering what was down before would be a record of the keys.
- It is **internal**: not on D-Bus, not on the local endpoint, no method asks which key was pressed or whether the glow is on (a test lists the names of the
  lighting controller's methods and signals and finds none about it). Programs that light keys (`docs/KEY_SIGNALS.md`) never learn about it, and their signals
  are drawn over the glow, so what they asked to show stays visible.
- **The lighting trace is paused while it runs.** `GALLEON_LIGHTING_LOG=1` writes a line for each report sent to the keyboard, and a frame that lights a key at
  a given moment would reveal that it was pressed. While the glow is watching, the trace writes nothing (it says so in one line before, and again after, a
  couple of seconds past the end, once the last glowing frame is gone). The line of the log that says how many LEDs are lit is cut too, for the same reason.
- The glow is drawn at the brightness in force: at night ("lights off until morning") it is black like everything else, and it never lights a key that the lighting does not.

## What it does not do

The fade is fixed (1.5 s) in this first version; the colour is yours. It does not follow the neighbouring keys. It reads nothing from the
other keyboards of the computer (on Linux only the node of this one is opened; on Windows the other keyboards' messages are dropped after their header).

## For whoever reviews a change here

The review that AGENTS.md asks for after reactive effects (logs and LED frames) was done for this version: the only log lines that could have followed the typing
were the trace of the lighting and the count of lit LEDs, and both are off while the glow runs. Any change to event capture, permissions, logs or network
communication must keep that, with a test, and name its review in the pull request.
