// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <optional>
#include <cstdint>
#include <array>
#include <functional>
#include <QString>

namespace galleond {

// Internal identifiers, independent of Linux input codes or Windows scan codes.
// Zero is reserved for "no held key" in the page controller.
enum class KeyCode : std::uint8_t {
    Kp0 = 1, Kp1, Kp2, Kp3, Kp4, Kp5, Kp6, Kp7, Kp8, Kp9,
    KpDot, KpEnter, KpPlus, KpMinus, KpAsterisk, KpSlash, NumLock, Backspace,
    // F13 to F24: the keys of macro pads. Most have no default action, but under the usual X keyboard layout
    // F13 is XF86Tools (System Settings on KDE), F20 the microphone mute and F21 to F23 the touchpad keys:
    // a shortcut is best given F14 to F18 (XF86Launch5 to 9).
    F13, F14, F15, F16, F17, F18, F19, F20, F21, F22, F23, F24,
    // F1 to F12 and the four arrows: keys that type no character (decision of the owner, 28 November 2026). Appended after the others:
    // the internal numbers of the older keys do not change.
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Up, Down, Left, Right,
    // The media keys of a keyboard (decision of the owner, 28 November 2026): they type no character and confirm no dialog. Appended last.
    MediaPlayPause, MediaNext, MediaPrevious, MediaStop, VolumeUp, VolumeDown, VolumeMute,
};
inline constexpr int AllowedKeyCount = 53;
[[nodiscard]] bool isAllowedKeyCode(int code);

// The keys a pages file may press, by name. A fixed list: the numeric keypad,
// Num Lock, Backspace, F1 to F24, the four arrows and seven media keys (play/pause, next, previous, stop, volume up and down, mute). No letter, no digit of the main row, no Enter,
// Space, Tab, Escape, Delete or modifier: nothing in the list types a character or confirms a dialog by itself. A name outside it is refused when the file is read,
// and the virtual keyboard is only ever given these codes, so the pages file
// cannot make galleond type anything else.
//
// Names: kp0..kp9, kpdot, kpenter, kpplus, kpminus, kpasterisk, kpslash,
// numlock, backspace, f1..f24, up, down, left, right, mediaplaypause, medianext, mediaprevious, mediastop,
// volumeup, volumedown, volumemute.
[[nodiscard]] std::optional<int> keyCodeForName(const QString &name);
[[nodiscard]] QString allowedKeyNames();

// Presses and releases keys as if a keyboard did. The real one is a virtual
// keyboard (uinput on Linux, SendInput on Windows); the tests replace it.
class KeyInjector
{
public:
    virtual ~KeyInjector() = default;
    // Called when a pages file with key actions is applied: opens the device
    // early, so that the first press is not lost while the desktop notices it.
    virtual void prepare() {}
    // `code` is an internal KeyCode from keyCodeForName(). False if it was not sent.
    virtual bool key(int code, bool down) = 0;
};

// Tracks the fixed whitelist and releases held keys on shutdown. The sender is
// injectable so the Windows lifetime policy is tested without typing real keys.
class TrackedKeyboard final : public KeyInjector
{
public:
    using Sender = std::function<bool(KeyCode, bool)>;
    explicit TrackedKeyboard(Sender sender);
    ~TrackedKeyboard() override;
    TrackedKeyboard(const TrackedKeyboard &) = delete;
    TrackedKeyboard &operator=(const TrackedKeyboard &) = delete;
    bool key(int code, bool down) override;
private:
    Sender m_send;
    std::array<bool, AllowedKeyCount> m_held{};
};

} // namespace galleond
