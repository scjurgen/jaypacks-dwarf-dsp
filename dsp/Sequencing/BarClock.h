#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Sequencing/Meter.h"

namespace jp
{

/// A click the clock has reached: its accent and its place in the bar, counted from 0.
struct BarClick
{
    Accent accent;
    size_t clickInBar;
};

/**
 * @brief Sample accurate clicks of a meter, running free at a tempo or locked to a host's beat position.
 *
 * advance() is called once per sample and reports a click on the first sample at or after its ideal time. The position
 * is an anchor plus a whole number of samples times the increment, so the error of a click stays below one sample for
 * any length of a run at a constant tempo.
 *
 * Free running (after start()) the first advance() is the first click of a bar, and a new meter waits for the next bar
 * line. Following (after sync()) the position is the host's beat position, a click's place in the bar is its number
 * since beat 0 modulo the bar, and a new meter acts from the next click on.
 *
 * sync() gives the host's position at the next sample, in beats of the tempo, and may be called at every block. A
 * position within 0.02 clicks of the clock's own is a correction: no click is doubled or lost by it. Anything further
 * away (the first call after start(), a relocation) joins there: the next click is the first one at or after the
 * position, one that lies no more than 0.001 clicks behind included. release() goes back to free running from the
 * current position, with the bar lines kept.
 *
 * A join can land just before a click that has already sounded (mod-host computes its position anew when the tempo
 * changes and loses the fraction of the beat): the first click after a join is left out if the last one sounded less
 * than half a click ago.
 *
 * Real-time safe: no allocation, constant time per call.
 */
class BarClock
{
  public:
    static constexpr double c_correctionClicks{0.02};
    static constexpr double c_lateClicks{0.001};

    void setSampleRate(const float sampleRate) noexcept
    {
        reanchor(position());
        m_sampleRate = static_cast<double>(sampleRate);
        updateIncrement();
    }

    /// Beats per minute, above 0; a beat is what c_meters counts clicks per beat of.
    void setTempo(const double bpm) noexcept
    {
        if (bpm == m_bpm || !(bpm > 0.0))
        {
            return;
        }
        reanchor(position());
        m_bpm = bpm;
        updateIncrement();
    }

    void setMeter(const size_t index) noexcept
    {
        m_pending = index < c_meterCount ? index : c_meterCount - 1;
        if (m_following)
        {
            if (m_pending != m_meter)
            {
                changeMeter(position(), m_pending);
                m_nextClick = static_cast<int64_t>(std::ceil(position() - c_lateClicks));
            }
        }
        else if (m_nextClick == m_barStart)
        {
            // the bar has not begun
            adopt(m_barStart);
        }
    }

    /// Free running from the first click of a bar, which the next advance() reports.
    void start() noexcept
    {
        m_following = false;
        m_meter = m_pending;
        m_anchor = 0.0;
        m_samples = 0;
        m_nextClick = 0;
        m_barStart = 0;
        m_joined = false;
        m_sinceClick = c_longAgo;
        updateIncrement();
    }

    void sync(const double beats) noexcept
    {
        m_meter = m_pending;
        updateIncrement();
        const double host = beats * static_cast<double>(meterAt(m_meter).clicksPerBeat);
        const bool correction = m_following && std::abs(host - position()) < c_correctionClicks;
        reanchor(host);
        if (!correction)
        {
            m_nextClick = static_cast<int64_t>(std::ceil(host - c_lateClicks));
            m_joined = true;
        }
        m_following = true;
    }

    void release() noexcept
    {
        if (!m_following)
        {
            return;
        }
        m_following = false;
        const auto length = static_cast<int64_t>(clicksPerBar(meterAt(m_meter)));
        m_barStart = m_nextClick - modulo(m_nextClick, length);
    }

    /// One sample. True if a click falls on it, described in click.
    bool advance(BarClick& click) noexcept
    {
        const double now = position();
        ++m_samples;
        ++m_sinceClick;
        if (now < static_cast<double>(m_nextClick) - c_roundingClicks)
        {
            return false;
        }
        const int64_t number = m_nextClick++;
        const bool repeated = m_joined && static_cast<double>(m_sinceClick) * m_increment < 0.5;
        m_joined = false;
        if (repeated)
        {
            return false;
        }
        m_sinceClick = 0;
        if (!m_following && number - m_barStart >= static_cast<int64_t>(clicksPerBar(meterAt(m_meter))))
        {
            adopt(number);
        }
        const auto length = static_cast<int64_t>(clicksPerBar(meterAt(m_meter)));
        const auto inBar = static_cast<size_t>(modulo(m_following ? number : number - m_barStart, length));
        click = BarClick{accentOf(meterAt(m_meter), inBar), inBar};
        return true;
    }

    [[nodiscard]] bool following() const noexcept
    {
        return m_following;
    }

  private:
    // a position that should be a whole number of clicks may come out a little below it
    static constexpr double c_roundingClicks{1e-7};
    static constexpr uint64_t c_longAgo{uint64_t{1} << 62};

    [[nodiscard]] static int64_t modulo(const int64_t value, const int64_t length) noexcept
    {
        const int64_t rest = value % length;
        return rest < 0 ? rest + length : rest;
    }

    [[nodiscard]] double position() const noexcept
    {
        return m_anchor + static_cast<double>(m_samples) * m_increment;
    }

    void reanchor(const double value) noexcept
    {
        m_anchor = value;
        m_samples = 0;
    }

    void updateIncrement() noexcept
    {
        const double clicksPerMinute = m_bpm * static_cast<double>(meterAt(m_meter).clicksPerBeat);
        const double increment = clicksPerMinute / (60.0 * m_sampleRate);
        if (increment != m_increment)
        {
            reanchor(position());
            m_increment = increment;
        }
    }

    /// The position in the clicks of another meter.
    void changeMeter(const double value, const size_t index) noexcept
    {
        const double ratio =
            static_cast<double>(meterAt(index).clicksPerBeat) / static_cast<double>(meterAt(m_meter).clicksPerBeat);
        m_meter = index;
        reanchor(value * ratio);
        updateIncrement();
    }

    /// Free running: the pending meter from the bar line at click number on.
    void adopt(const int64_t number) noexcept
    {
        m_barStart = number;
        if (m_pending == m_meter)
        {
            return;
        }
        // the click numbers go on; only what lies past the bar line changes its unit
        const double past = position() - static_cast<double>(number);
        const double ratio =
            static_cast<double>(meterAt(m_pending).clicksPerBeat) / static_cast<double>(meterAt(m_meter).clicksPerBeat);
        m_meter = m_pending;
        reanchor(static_cast<double>(number) + past * ratio);
        updateIncrement();
    }

    double m_sampleRate{48000.0};
    double m_bpm{120.0};
    double m_increment{120.0 / (60.0 * 48000.0)};
    double m_anchor{0.0};
    uint64_t m_samples{0};
    int64_t m_nextClick{0};
    int64_t m_barStart{0};
    size_t m_meter{2};
    size_t m_pending{2};
    bool m_following{false};
    bool m_joined{false};
    uint64_t m_sinceClick{c_longAgo};
};

}
