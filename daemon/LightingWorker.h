// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "LightingController.h"

#include <galleon/keyboard/AppearancePlayer.h>
#include <galleon/keyboard/LiveFrame.h>
#include <galleon/keyboard/LiveLink.h>
#include <galleon/keyboard/KeySignals.h>
#include <galleon/keyboard/KeysFx.h>
#include <galleon/keyboard/ReactiveGlow.h>
#include <galleon/keyboard/Ripple.h>
#include <galleon/keyboard/LiveScene.h>

#include <QDebug>
#include <QObject>
#include <QRandomGenerator>
#include <QString>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace galleond {

using galleon::keyboard::LiveClock;
using galleon::keyboard::LiveLink;

namespace lighting {
// The fade of the glow is fixed for now; its colour is the person's choice (cyan until then).
constexpr double GlowFadeSeconds = galleon::keyboard::DefaultGlowFadeSeconds;
constexpr int TickMs = 50;                            // how often the link is given the time: well under its 1 s and 3 s steps
constexpr std::chrono::milliseconds LinkTimeout{500}; // one request and its answer
} // namespace lighting

// Lives on the worker thread: owns the transport and the link, and is the only code that talks to the keyboard.
class LightingWorker : public QObject
{
    Q_OBJECT

public:
    // What it shows: the appearance (played over time, the positions of the LEDs given for it) and, over it, the scene of a tool if there is
    // one (the calibration, the keyboard drawing): the tool wins until the appearance is set again.
    LightingWorker(LightingController::Opener opener, LightingController::Clock clock, const galleon::keyboard::Appearance &appearance,
                   std::optional<galleon::keyboard::LiveScene> tool, std::vector<galleon::keyboard::LedPosition> positions,
                   std::function<double()> dayHours = [] { return 12.0; }, std::function<galleon::keyboard::SkyDay()> skyDay = [] { return galleon::keyboard::SkyDay{}; })
        : m_opener(std::move(opener)), m_clock(std::move(clock)), m_dayHours(std::move(dayHours)), m_skyDay(std::move(skyDay)), m_tool(tool), m_toolDirty(tool.has_value()), m_level(appearance.level), m_shown(appearance),
          m_positions(positions) // the ripple measures its distances on them (the player takes the other copy)
    {
        m_player.setPositions(std::move(positions));
        static_cast<void>(m_player.setAppearance(appearance, 0.0)); // the controller only hands over valid appearances
    }

public Q_SLOTS:
    void start()
    {
        m_transport = m_opener();
        if (!m_transport) {
            Q_EMIT reported(QStringLiteral("failed"), tr("The keyboard could not be opened (plugged in? rights? another program?)."));
            return;
        }
        LiveLink::Settings settings;
        settings.timeout = lighting::LinkTimeout;
        for (auto &byte : settings.sessionRandom)
            byte = static_cast<std::uint8_t>(QRandomGenerator::system()->bounded(256));
        m_link = std::make_unique<LiveLink>(*m_transport, settings);
        m_origin = m_clock();
        m_link->begin(m_origin);
        m_player.resend();
        m_toolDirty = m_tool.has_value();
        m_pending.reset();
        m_base.reset();
        m_lastSent.reset();
        m_baseChanged = false;
        m_timer = std::make_unique<QTimer>();
        m_timer->setInterval(lighting::TickMs);
        connect(m_timer.get(), &QTimer::timeout, this, &LightingWorker::tick);
        m_timer->start();
        report(QStringLiteral("starting"));
    }

    // A tool shows this scene, whatever the appearance is, until the appearance is set again.
    void setToolScene(galleon::keyboard::LiveScene scene)
    {
        m_tool = scene;
        m_toolDirty = true;
    }

    // The appearance is played from now on, and the scene of a tool, if any, is let go: the appearance has been asked for.
    void setAppearance(const galleon::keyboard::Appearance &appearance)
    {
        m_tool.reset();
        m_toolDirty = false;
        m_pending.reset();
        m_level = appearance.level;
        m_shown = appearance;
        m_effectColour.reset(); // the effect, if there is one, is played over this appearance at the next tick
        m_effectLedColours.reset();
        static_cast<void>(m_player.setAppearance(appearance, secondsSince(m_clock())));
    }

    // The effect (KeysFx.h) moves the BASE of the appearance with time, from now on; nothing means the appearance as it is. The controller only hands over
    // an effect that passes check(). It never reads a key: its glow is the controller's business (the style handed to setGlowColour and setRipple).
    void setEffect(std::optional<galleon::keyboard::KeysFx> effect)
    {
        m_effect = std::move(effect);
        // The pictures of the textures are worked out here, once, not at each tick (nothing when no keyframe names a texture).
        m_effectLooks = m_effect ? galleon::keyboard::keysFxLooks(*m_effect, m_positions) : std::nullopt;
        m_effectOrigin.reset(); // the time of the first tick that plays it: the clock of the link only starts with start()
        m_effectColour.reset();
        m_effectLedColours.reset();
        if (!m_effect && m_shown) // the appearance again, as it was asked for
            static_cast<void>(m_player.setAppearance(*m_shown, secondsSince(m_clock())));
    }

    // The level of the appearance only (a curve of the day changes it every hour): the rainbow keeps its place.
    void setLevel(int level)
    {
        m_level = level;
        if (m_shown)
            m_shown->level = level; // the effect is played over the appearance at the level in force
        static_cast<void>(m_player.setLevel(level));
    }

    // The keys that programs asked to be lit (KeySignals.h), drawn over what the keyboard shows, at the brightness in force: dark at night. The board is
    // checked and bounded by the controller; this thread only plays it. A copy is handed over each time it changes.
    void setSignals(galleon::keyboard::SignalBoard board) { m_signals = std::move(board); }

    // The reactive glow (ReactiveGlow.h): whether it is on, and a key that went down. The controller only calls this while the person chose the effect and the
    // lighting is on; switching it off forgets every touch. The time is read here, from the clock of the worker, so that nothing about WHEN a key was pressed
    // crosses the threads. What is kept is the LED and that time, bounded (MaxGlowing), for the length of the fade.
    void setGlow(bool on)
    {
        m_glowOn = on;
        m_glow.clear();
        m_ripple.clear();
        if (!on)
            m_loggedLit = -1; // the log says the number of lit LEDs again, now that it can no longer reveal a press
    }
    // What a key that goes down draws: one layer per style, a glow (the key itself glows and fades) when the layer has no ripple, or a ripple (Ripple.h, a ring
    // spreads from the key). The person's own choice is one layer; an effect may ask for a glow and a ripple together (KeysFx.h, at most one of each kind).
    // Changing the layers forgets the touches, so that nothing of an earlier style is left on the keyboard.
    void setGlowLayers(std::vector<galleon::keyboard::KeysFxLayer> layers)
    {
        if (layers == m_layers)
            return;
        m_layers = std::move(layers);
        m_glow.clear();
        m_ripple.clear();
    }
    void touchGlow(std::uint16_t led)
    {
        if (!m_glowOn)
            return;
        const double at = signalSeconds(m_clock());
        for (const auto &layer : m_layers) {
            if (layer.ripple)
                static_cast<void>(m_ripple.touch(led, at));
            else
                static_cast<void>(m_glow.touch(led, at));
        }
    }

    // Called with a blocking connection: it returns once the keys are given back and the keyboard is closed. True when the
    // keyboard is known to be back in its own mode (or nothing was held); false when the release could not be confirmed,
    // so the caller must not stop the watchdog: the keyboard may still be in host mode.
    [[nodiscard]] bool stopAndRelease()
    {
        m_timer.reset();
        bool released = true;
        if (m_link) {
            // A keyboard that stopped answering ("gone") has nothing to release as far as the link can tell, but a read error
            // is not proof that it was unplugged: its mode was never seen back at 1, so this is not a confirmed release.
            const bool answeredUntilNow = m_link->status() != LiveLink::Status::Disconnected;
            const auto outcome = m_link->release(m_clock());
            if (outcome == galleon::keyboard::ReleaseOutcome::Failed || !answeredUntilNow) {
                qWarning() << "galleond: lighting: the keys could not be confirmed as given back";
                released = false;
            }
            m_link.reset();
        }
        if (m_transport) {
            m_transport->close();
            m_transport.reset();
        }
        return released;
    }

Q_SIGNALS:
    void reported(const QString &name, const QString &detail);

private:
    void report(const QString &name, const QString &detail = {})
    {
        if (name == m_reported)
            return;
        m_reported = name;
        Q_EMIT reported(name, detail);
    }

    void tick()
    {
        const auto now = m_clock();
        m_link->tick(now);
        switch (m_link->status()) {
        case LiveLink::Status::Idle: report(QStringLiteral("starting")); break;
        case LiveLink::Status::Listening: report(QStringLiteral("listening")); break;
        case LiveLink::Status::Yielded: report(QStringLiteral("yielded"), tr("Another program is using the keyboard's lighting (the Web Hub?): nothing is sent until it has been quiet for a minute.")); break;
        case LiveLink::Status::Frozen: report(QStringLiteral("frozen"), tr("The lighting stopped after two failures in a row and gave the keys back.")); return;
        case LiveLink::Status::Disconnected: report(QStringLiteral("disconnected"), tr("The keyboard is gone.")); return;
        case LiveLink::Status::Released: return;
        case LiveLink::Status::Holding:
            report(m_link->keysTaken() ? QStringLiteral("holding") : QStringLiteral("taking"));
            break;
        }
        if (m_link->generation() != m_generation) { // the keys were (re)taken: what is shown has to be sent again
            m_generation = m_link->generation();
            m_toolDirty = m_tool.has_value();
            m_player.resend();
            m_pending.reset();
            m_lastSent.reset();
            m_baseChanged = m_base.has_value();
        }
        if (m_link->status() != LiveLink::Status::Holding || !m_link->keysTaken())
            return;
        updateBase(now);
        if (!m_base)
            return;
        // What the keyboard gets: the picture of the appearance (or of a tool), with the signals over it. Sent when either changed; a signal that
        // breathes or ends changes it by itself, without anyone asking.
        const double at = signalSeconds(now);
        m_signals.expire(at);
        // The glow of the keys that were pressed, then the signals over it: what another program asked to show stays visible.
        galleon::keyboard::LiveFrame under = *m_base;
        if (m_glowOn) {
            for (const auto &layer : m_layers) {
                if (layer.ripple) {
                    m_ripple.expire(at, *layer.ripple);
                    under = galleon::keyboard::withGlow(under, m_ripple.shares(m_positions, at, *layer.ripple), layer.colour, m_level);
                } else {
                    m_glow.expire(at, lighting::GlowFadeSeconds);
                    under = galleon::keyboard::withGlow(under, m_glow.shares(at, lighting::GlowFadeSeconds), layer.colour, m_level);
                }
            }
        }
        const auto frame = galleon::keyboard::withSignals(under, m_signals.overlay(at), m_level);
        if (!m_baseChanged && m_lastSent && *m_lastSent == frame)
            return;
        if (m_link->show(frame, now) == LiveLink::ShowResult::Sent) { // else it is tried again at the next tick (dropped for pacing, or failed)
            noteSent(frame);
            m_lastSent = frame;
            m_baseChanged = false;
            m_toolDirty = false;
            m_pending.reset();
        }
    }

    // The picture under the signals: a tool's scene if there is one, else what the appearance plays. Unchanged when there is nothing new.
    void updateBase(LiveClock::time_point now)
    {
        if (m_tool) {
            if (m_toolDirty) {
                if (const auto frame = galleon::keyboard::sceneFrame(*m_tool)) {
                    m_base = *frame;
                    m_baseChanged = true;
                }
            }
            return;
        }
        playEffect(now);
        if (!m_pending)
            m_pending = m_player.sceneAt(secondsSince(now), m_dayHours(), m_skyDay()); // nothing when it is the scene already shown
        if (!m_pending)
            return;
        if (const auto frame = galleon::keyboard::sceneFrame(*m_pending)) {
            m_base = *frame;
            m_baseChanged = true;
        }
        m_pending.reset(); // a scene that cannot be made into a frame is dropped, never sent half
    }

    // The base colour of the effect at this time, given to the player as a uniform base only when it has changed (a step holds its colour, a fade changes it
    // a little at a time): so a still colour sends one picture and then nothing.
    void playEffect(LiveClock::time_point now)
    {
        if (!m_effect || !m_shown)
            return;
        if (!m_effectOrigin)
            m_effectOrigin = secondsSince(now);
        if (m_effectLooks) { // textures: one colour per LED, the looks of the keyframes mixed where the effect fades
            const auto colours = galleon::keyboard::keysFxLedColoursAt(*m_effect, *m_effectLooks, secondsSince(now) - *m_effectOrigin);
            if (m_effectLedColours && *m_effectLedColours == colours)
                return;
            m_effectLedColours = colours;
            static_cast<void>(m_player.setAppearance(galleon::keyboard::withKeysFxLedColours(*m_shown, colours), secondsSince(now)));
            return;
        }
        const auto colour = galleon::keyboard::keysFxColourAt(*m_effect, secondsSince(now) - *m_effectOrigin);
        if (m_effectColour && *m_effectColour == colour)
            return;
        m_effectColour = colour;
        static_cast<void>(m_player.setAppearance(galleon::keyboard::withKeysFxColour(*m_shown, colour), secondsSince(now)));
    }

    // The number of LEDs of a frame that are not black. Said in the log when it changes, so that a dark picture does not pass for a lit one.
    void noteSent(const galleon::keyboard::LiveFrame &frame)
    {
        if (m_glowOn)
            return; // while keys glow under the fingers, how many LEDs are lit would follow what is typed: nothing of it is said
        int lit = 0;
        for (std::size_t led = 0; led < galleon::keyboard::LiveLedCount; ++led) {
            const std::size_t at = 2 + 3 * led;
            if (frame.at(at) != 0 || frame.at(at + 1) != 0 || frame.at(at + 2) != 0)
                ++lit;
        }
        if (lit != m_loggedLit) {
            m_loggedLit = lit;
            qInfo() << "galleond: lighting: a picture of" << lit << "lit LEDs was sent";
        }
    }

    // The time of the signals: seconds of the clock itself, the same as the controller counts them in.
    [[nodiscard]] static double signalSeconds(LiveClock::time_point now) { return std::chrono::duration<double>(now.time_since_epoch()).count(); }
    [[nodiscard]] double secondsSince(LiveClock::time_point now) const { return std::chrono::duration<double>(now - m_origin).count(); }

    LightingController::Opener m_opener;
    LightingController::Clock m_clock;
    std::function<double()> m_dayHours; // the hour of the day (0 to 24), for the sky
    std::function<galleon::keyboard::SkyDay()> m_skyDay; // when the sky changes (the sun, or the fixed schedule), called from this thread
    std::unique_ptr<galleon::Transport> m_transport;
    std::unique_ptr<LiveLink> m_link;
    std::unique_ptr<QTimer> m_timer;
    QString m_reported;
    std::uint32_t m_generation = 0;
    LiveClock::time_point m_origin;
    galleon::keyboard::AppearancePlayer m_player;
    std::optional<galleon::keyboard::LiveScene> m_pending; // a scene from the player that has not been sent yet
    std::optional<galleon::keyboard::LiveScene> m_tool;
    bool m_toolDirty = false;
    int m_level;                                // the brightness in force, for the signals
    std::optional<galleon::keyboard::Appearance> m_shown; // the appearance as asked for (the effect, if any, moves its base)
    std::optional<galleon::keyboard::KeysFx> m_effect;
    std::optional<double> m_effectOrigin;                 // seconds, on the worker's clock, when the effect started playing
    std::optional<galleon::keyboard::Rgb> m_effectColour; // the colour last given to the player
    std::optional<std::vector<galleon::keyboard::KeysFxLedColours>> m_effectLooks; // the picture of each keyframe, when the effect has textures
    std::optional<galleon::keyboard::KeysFxLedColours> m_effectLedColours;         // what was last given to the player, for such an effect
    galleon::keyboard::SignalBoard m_signals;
    galleon::keyboard::GlowBoard m_glow; // only here, only while m_glowOn: the LED and the time of each recent touch, bounded
    galleon::keyboard::RippleBoard m_ripple; // the same, for the ripple style: at most MaxRipples touches, forgotten with the glow
    std::vector<galleon::keyboard::KeysFxLayer> m_layers{{galleon::keyboard::DefaultGlowColour, std::nullopt}}; // what a key press draws: the glow of cyan until told otherwise
    std::vector<galleon::keyboard::LedPosition> m_positions;
    bool m_glowOn = false;
    std::optional<galleon::keyboard::LiveFrame> m_base;     // the picture under the signals
    std::optional<galleon::keyboard::LiveFrame> m_lastSent; // what the keyboard was last given
    bool m_baseChanged = false;                              // the picture under the signals has not been sent yet
    int m_loggedLit = -1; // the number of lit LEDs last said in the log
};


} // namespace galleond
