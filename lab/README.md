# lab (working notes, not for upstream)

Windows-side experiments toward live per-key lighting on the Galleon 100 SD (keyboard part `1b1c:2b0c`). Lives on the `key-lighting` branch of this fork only. Pull requests to upstream take findings from here and rewrite them to the project's conventions; this folder itself is never proposed upstream.

- `research/`: G0 notes from public sources (GalleonCore, OpenRGB, other Bragi implementations, Web Hub's front-end).
- `tools/Snap`: takes a photo from a camera pointed at the keyboard, so tests can check what the keys show.

Raw logs, captures and keyboard backups stay out of git (see `.gitignore` in this folder).
- `tools/DeskLights`: the desk lights helper (protocol in `DESK-LIGHTS-PROTOCOL.md`). **Keyboard-off mode:** create `%APPDATA%\DeskLights\settings.json` containing `{"keyboard":"off"}` and restart the helper. It then never touches the keyboard (no HID link, no `Guard`, no typing glow) while still driving the dials and mouse, and reports `keys: "external"`. Delete the file (or write `"on"`) and restart to drive the keyboard again. An unreadable or malformed file also means off. Self-test: build and run `tools/DeskLightsTests` (it prints `DESKLIGHTS SELFTEST PASSED`; it opens no device and no pipe).
