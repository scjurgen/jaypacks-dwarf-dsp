#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

#include "dsp/Sampler/RoundRobinVoices.h"
#include "dsp/Sampler/WavFile.h"
#include "dsp/Sequencing/BarClock.h"
#include "lv2/PedalServices.h"

namespace jp
{

/**
 * @brief Jays Horsekick: a metronome that plays round robin takes of a drum, with three accent levels and a choice of
 * meters, on the host's transport or at its own tempo.
 *
 * Each click plays the next take of the chosen instrument at the level of its accent (strong on the first click of the
 * bar, medium on the first of every further group, weak elsewhere; dsp/Sequencing/Meter.h). The instrument BD+HH plays
 * the bass drum on the strong and medium clicks and the hi-hat on the weak ones, each with its own takes in turn. A
 * level at -60 dB is off. The levels are taken at the click, so turning one never steps a sounding take.
 *
 * Start and position. With Source Own, Start clicks at once, on 1. With Source Transport the clock follows the host's
 * position whether Start is on or not, so a Start joins at the next click with the place in the bar counted from the
 * start of the transport, and a transport that starts finds an armed pedal on 1. A stopped transport is silent. Stop
 * and a stopped transport let sounding takes ring out. A new meter acts at the next bar line when running free and at
 * the next click when following. Start begins every instrument with its first take again.
 *
 * Source Transport needs positions with bar and beat (time:Position, lv2/PedalServices.h); between them the clock runs
 * on at the last tempo. Its place is counted in beats from the start of the transport. A change of the host's beats per
 * bar keeps the bar number (measured on the Dwarf, docs/device.md), so bar times beats per bar jumps: the pedal takes
 * the jump out, to whole beats, against the beats that have passed since the last position, until the transport stops.
 * The takes are read from samples/<code>_<n>.wav in the bundle (48 kHz; see tools/prepare_horsekick_samples.py); a
 * missing or unreadable file is left out, an instrument without any is silent.
 */
class JaysHorsekickPedal
{
  public:
    static constexpr size_t c_instruments{4};
    /// The choices of the Instrument control: the instruments and, last, bass drum with hi-hat.
    static constexpr size_t c_choices{c_instruments + 1};
    static constexpr size_t c_mix{c_instruments};
    static constexpr size_t c_bassDrum{0};
    static constexpr size_t c_hiHat{2};
    static constexpr size_t c_takes{4};
    static constexpr size_t c_voices{8};
    static constexpr float c_offDb{-60.0f};
    static constexpr std::array<const char*, c_instruments> c_codes{"bd", "sd", "hhsoft", "wood"};
    enum class Source
    {
        Transport,
        Own
    };

    /// Loads the takes. File I/O and allocation: called by the adapter at instantiation only.
    void setBundlePath(const char* folder)
    {
        std::string base = folder != nullptr ? folder : "";
        if (!base.empty() && base.back() != '/')
        {
            base += '/';
        }
        for (size_t instrument = 0; instrument < c_instruments; ++instrument)
        {
            for (size_t take = 1; take <= c_takes; ++take)
            {
                StereoSound sound;
                if (readWav16(base + "samples/" + c_codes[instrument] + "_" + std::to_string(take) + ".wav", sound))
                {
                    m_voices.addTake(instrument, std::move(sound));
                }
            }
        }
    }

    [[nodiscard]] size_t takes(const size_t instrument) const noexcept
    {
        return m_voices.takes(instrument);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_clock.setSampleRate(sampleRate);
        m_voices.setSampleRate(sampleRate);
    }

    /// Silence, the first takes and, running free, the first click of a bar.
    void reset() noexcept
    {
        m_voices.clear();
        m_voices.restartOrder();
        m_clock.start();
        forgetHost();
    }

    void setInstrument(const float value) noexcept
    {
        m_instrument = index(value, c_choices);
    }

    void setRhythm(const float value) noexcept
    {
        m_clock.setMeter(index(value, c_meterCount));
    }

    /// Beats per minute for Source Own; a beat is a quarter, in the x/8 meters a dotted quarter.
    void setTempo(const float bpm) noexcept
    {
        m_tempo = bpm;
        if (m_source == Source::Own)
        {
            m_clock.setTempo(static_cast<double>(m_tempo));
        }
    }

    void setStrong(const float db) noexcept
    {
        m_gains[static_cast<size_t>(Accent::Strong)] = gain(db);
    }

    void setMedium(const float db) noexcept
    {
        m_gains[static_cast<size_t>(Accent::Medium)] = gain(db);
    }

    void setWeak(const float db) noexcept
    {
        m_gains[static_cast<size_t>(Accent::Weak)] = gain(db);
    }

    void setRun(const float value) noexcept
    {
        const bool run = value >= 0.5f;
        if (run && !m_run)
        {
            m_voices.restartOrder();
            if (m_source == Source::Own)
            {
                m_clock.start();
            }
        }
        m_run = run;
    }

    void setSource(const float value) noexcept
    {
        const Source source = value >= 0.5f ? Source::Own : Source::Transport;
        if (source == m_source)
        {
            return;
        }
        m_source = source;
        if (m_source == Source::Own)
        {
            // from the host's position on with its bar lines; without one, from 1
            if (m_clock.following())
            {
                m_clock.release();
            }
            else
            {
                m_clock.start();
            }
            m_clock.setTempo(static_cast<double>(m_tempo));
        }
        else
        {
            m_clock.start();
            m_clock.setTempo(static_cast<double>(m_hostBpm));
        }
    }

    void transport(const TransportPosition& position) noexcept
    {
        if (position.speed)
        {
            m_rolling = *position.speed > 0.0f;
        }
        if (position.beatsPerMinute && *position.beatsPerMinute > 0.0f)
        {
            m_hostBpm = *position.beatsPerMinute;
        }
        if (position.beatsPerBar && *position.beatsPerBar > 0.0f)
        {
            m_hostBeatsPerBar = *position.beatsPerBar;
        }
        if (!m_rolling)
        {
            forgetHost();
        }
        else if (position.bar && position.barBeat)
        {
            follow(static_cast<double>(*position.bar) * static_cast<double>(m_hostBeatsPerBar) + *position.barBeat);
        }
        if (m_source != Source::Transport)
        {
            return;
        }
        m_clock.setTempo(static_cast<double>(m_hostBpm));
        if (!m_rolling)
        {
            if (m_clock.following())
            {
                m_clock.start(); // the next start of the transport is a new join
            }
            return;
        }
        if (position.bar && position.barBeat)
        {
            m_clock.sync(m_seenBeats + m_beatOffset);
        }
    }

    void process(const float* const* /*in*/, float* const* out, const size_t n) noexcept
    {
        const bool clocked = m_source == Source::Own ? m_run : m_rolling && m_clock.following();
        for (size_t i = 0; i < n; ++i)
        {
            BarClick click{};
            if (clocked && m_clock.advance(click) && m_run)
            {
                const float level = m_gains[static_cast<size_t>(click.accent)];
                if (level > 0.0f)
                {
                    m_voices.trigger(bankFor(click.accent), level);
                }
            }
            float left = 0.0f;
            float right = 0.0f;
            m_voices.process(left, right);
            out[0][i] = left;
            out[1][i] = right;
        }
        m_samplesSinceSeen += n;
    }

  private:
    /// The host is at bar * beatsPerBar + barBeat = beats now; see the class brief for the offset.
    void follow(const double beats) noexcept
    {
        if (m_seen && std::abs(m_hostBeatsPerBar - m_seenBeatsPerBar) > 0.01f)
        {
            const double passed = static_cast<double>(m_samplesSinceSeen) * static_cast<double>(m_hostBpm) /
                                  (60.0 * static_cast<double>(m_sampleRate));
            m_beatOffset += std::round(m_seenBeats + passed - beats);
        }
        m_seen = true;
        m_seenBeats = beats;
        m_seenBeatsPerBar = m_hostBeatsPerBar;
        m_samplesSinceSeen = 0;
    }

    void forgetHost() noexcept
    {
        m_seen = false;
        m_beatOffset = 0.0;
    }

    [[nodiscard]] size_t bankFor(const Accent accent) const noexcept
    {
        if (m_instrument != c_mix)
        {
            return m_instrument;
        }
        return accent == Accent::Weak ? c_hiHat : c_bassDrum;
    }

    [[nodiscard]] static size_t index(const float value, const size_t count) noexcept
    {
        const float rounded = std::floor(value + 0.5f);
        if (!(rounded > 0.0f))
        {
            return 0;
        }
        const auto result = static_cast<size_t>(rounded);
        return result < count ? result : count - 1;
    }

    [[nodiscard]] static float gain(const float db) noexcept
    {
        return db <= c_offDb ? 0.0f : std::pow(10.0f, db / 20.0f);
    }

    BarClock m_clock;
    RoundRobinVoices<c_instruments, c_voices> m_voices;
    std::array<float, 3> m_gains{1.0f, 0.5f, 0.25f};
    size_t m_instrument{c_instruments - 1};
    float m_tempo{120.0f};
    float m_hostBpm{120.0f};
    float m_hostBeatsPerBar{4.0f};
    float m_sampleRate{48000.0f};
    // the host's last position while rolling, and the beats our count is ahead of its bar * beatsPerBar + barBeat
    bool m_seen{false};
    double m_seenBeats{0.0};
    float m_seenBeatsPerBar{4.0f};
    size_t m_samplesSinceSeen{0};
    double m_beatOffset{0.0};
    Source m_source{Source::Transport};
    bool m_run{false};
    bool m_rolling{false};
};

}
