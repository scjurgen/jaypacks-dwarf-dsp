#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>

#include "dsp/Numbers/NoteValue.h"
#include "dsp/Numbers/PanLaw.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/Spectral/PhaseVocoderPitchShifter.h"

namespace jp
{

/// Shifts of VoiceShifterPedal that only the pitch setting changes.
struct FixedShifts
{
    void setSampleRate(float) noexcept {}
    void reset() noexcept {}

    template <typename Set>
    void apply(Set&&) noexcept
    {
    }

    template <typename Shifter, typename Set>
    void update(const Shifter&, Set&&) noexcept
    {
    }
};

/**
 * @brief Pitch shifter with Voices voices on one phase vocoder analysis; mono in, stereo out.
 *
 * out = dry * x (one value for the pedal, centred) plus, per voice,
 * pan(wet * delay(shift(x))). The pitch is
 * -12 to 12 semitones, fractions included. The dry signal is not delayed. The vocoder alone
 * makes the wet signal late by c_hop * frames samples (its window and one hop of buffering);
 * the delay setting is the total delay, so that latency is subtracted from it and a setting
 * below the latency gives the latency. The pan law is constant power (-3 dB in the centre).
 *
 * The vocoder runs on the pedal's own grid of c_hop samples, so the output does not depend on
 * how the host splits the audio. Economy off runs 10 frames (26.7 ms at 48 kHz), on runs 8
 * (21.3 ms, less CPU, low notes lose harmonics earlier). Both are built at construction. A
 * change fades the wet signal out, starts the other vocoder from silence and fades in again
 * after its latency, so only one ever runs.
 *
 * A voice's delay is its ms setting or, with sync above 0, a note value of c_noteValues
 * (dsp/Numbers/NoteValue.h: 1 is 1/32 triplet, c_syncCount is 1/1) at the tempo. A voice that
 * is switched off is faded out and then not computed; switched on, it starts from silence and
 * fades in after the latency, and its delay line gives nothing written before.
 *
 * Smoothing: dry, wet, pan per sample (20 ms), delay per sample (100 ms, a gliding read
 * position), pitch per hop (5 ms, in semitones, which is the ratio's logarithm; short so that
 * the knob works as a whammy).
 *
 * Shifts chooses the pitch: FixedShifts leaves it to setPitch(). Another one sets it with
 * set(voice, semitones) in update(), which sees the analysis of the frame that is about to be shifted
 * (every hop), and in apply(), called before the settings are snapped.
 *
 * setSampleRate() allocates the delay lines (LineMs each); process() and the setters are real-time safe.
 */
template <size_t Voices, int LineMs = 1000, typename Shifts = FixedShifts>
class VoiceShifterPedal
{
  public:
    using Shifter = PhaseVocoderPitchShifter<Voices>;
    static constexpr size_t c_hop{Shifter::c_hop};
    static constexpr std::array<size_t, 3> c_frames{10, 8}; // Economy off, on
    static constexpr float c_maxDelayMs{1000.f};            // of the ms setting
    static constexpr size_t c_syncCount{17};                // note values up to 1/1
    static constexpr float c_minTempo{40.f};
    static constexpr float c_maxTempo{300.f};
    static_assert(c_noteValues[c_syncCount - 1].beats == 4.0, "sync ends at 1/1");
    static constexpr float c_muteDb{-60.f};
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_delaySmoothingMs{100.f};
    static constexpr float c_pitchSmoothingMs{5.f};
    static constexpr float c_fadeMs{10.f};
    static constexpr float c_centreGain{0.70710678f}; // -3 dB per side

    VoiceShifterPedal()
    {
        for (size_t f = 0; f < c_frames.size(); ++f)
        {
            m_shifters[f] = std::make_unique<Shifter>(c_frames[f]);
        }
        for (Voice& voice : m_voices)
        {
            voice.pitch.snapTo(-12.f);
            voice.wet.snapTo(1.f);
        }
        m_dry.snapTo(0.f);
        setSampleRate(48000.f);
    }

    VoiceShifterPedal(const VoiceShifterPedal&) = delete;
    VoiceShifterPedal& operator=(const VoiceShifterPedal&) = delete;

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_shifts.setSampleRate(sampleRate);
        m_fadeStep = 1.f / std::max(1.f, c_fadeMs * 0.001f * sampleRate);
        m_dry.setTimeMs(c_smoothingMs);
        m_dry.setSampleRate(sampleRate);
        for (Voice& voice : m_voices)
        {
            for (auto* smoother : {&voice.wet, &voice.pan})
            {
                smoother->setTimeMs(c_smoothingMs);
                smoother->setSampleRate(sampleRate);
            }
            voice.delay.setTimeMs(c_delaySmoothingMs);
            voice.delay.setSampleRate(sampleRate);
            voice.pitch.setTimeMs(c_pitchSmoothingMs);
            voice.pitch.setSampleRate(sampleRate / static_cast<float>(c_hop));
            voice.line.assign(static_cast<size_t>(std::ceil(static_cast<float>(LineMs) * 0.001f * sampleRate)) + 4,
                              0.f);
            voice.delay.snapTo(delaySamples(voice));
        }
        reset();
    }

    void setPitch(const size_t v, const float semitones) noexcept
    {
        m_voices[v].pitch.setTarget(std::clamp(semitones, Shifter::c_minSemitones, Shifter::c_maxSemitones));
    }

    void setDelay(const size_t v, const float ms) noexcept
    {
        m_voices[v].delayMs = std::clamp(ms, 0.f, c_maxDelayMs);
        m_voices[v].delay.setTarget(delaySamples(m_voices[v]));
    }

    /// 0: the ms setting counts; 1 to c_syncCount: a note value at the tempo.
    void setSync(const size_t v, const float index) noexcept
    {
        m_voices[v].sync = static_cast<size_t>(std::clamp(std::lround(index), 0l, static_cast<long>(c_syncCount)));
        m_voices[v].delay.setTarget(delaySamples(m_voices[v]));
    }

    void setTempo(const float bpm) noexcept
    {
        m_tempo = std::clamp(bpm, c_minTempo, c_maxTempo);
        updateDelays();
    }

    void setVoice(const size_t v, const float on) noexcept
    {
        m_voices[v].wanted = on > 0.5f;
    }

    void setWet(const size_t v, const float db) noexcept
    {
        m_voices[v].wet.setTarget(dbToGain(db));
    }

    /// -100 left, 0 centre, 100 right.
    void setPan(const size_t v, const float percent) noexcept
    {
        m_voices[v].pan.setTarget(std::clamp(percent, -100.f, 100.f) / 100.f);
    }

    void setDry(const float db) noexcept
    {
        m_dry.setTarget(dbToGain(db));
    }

    void setWet1(const float db) noexcept
    {
        m_voices[0].wet.setTarget(dbToGain(db));
    }

    void setEconomy(const float value) noexcept
    {
        m_wanted = value > 0.5f ? 1 : 0;
    }

    /// Clears all signal state and snaps the settings to their targets.
    void reset() noexcept
    {
        m_active = m_wanted;
        updateDelays();
        m_shifters[m_active]->reset();
        m_shifts.reset();
        m_shifts.apply(pitchTarget());
        m_dry.snapTo(m_dry.getTarget());
        for (Voice& voice : m_voices)
        {
            for (auto* smoother : {&voice.wet, &voice.pan, &voice.delay, &voice.pitch})
            {
                smoother->snapTo(smoother->getTarget());
            }
            std::fill(voice.line.begin(), voice.line.end(), 0.f);
            voice.computing = voice.wanted;
            voice.gain = voice.wanted ? 1.f : 0.f;
            voice.hold = 0;
            voice.age = voice.line.size();
        }
        m_write = 0;
        m_fade = 1.f;
        m_hold = 0;
    }

    /// Stereo out. wetOut, when not null, gets the sum of the voices after their wet level and delay, before pan.
    void process(const float* const* in, float* const* out, const size_t numSamples,
                 float* const wetOut = nullptr) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float x = in[0][i];
            advanceFade();
            // the dry signal is not panned: centred at the same constant power
            const float dry = m_dry.next() * x * c_centreGain;
            float left = dry;
            float right = dry;
            float wetSum = 0.f;
            Shifter& shifter = *m_shifters[m_active];
            for (size_t v = 0; v < Voices; ++v)
            {
                Voice& voice = m_voices[v];
                if (!voice.computing)
                {
                    voice.line[m_write] = 0.f;
                    continue;
                }
                advanceVoice(voice);
                voice.line[m_write] = shifter.output(v) * m_fade;
                const float y = voice.wet.next() * read(voice) * voice.gain;
                const float position = voice.pan.next();
                if (position != voice.panned) // cos and sin only while the pan moves
                {
                    voice.panned = position;
                    voice.gains = constantPowerMix(position);
                }
                wetSum += y;
                left += voice.gains.dry * y;
                right += voice.gains.wet * y;
            }
            out[0][i] = left;
            out[1][i] = right;
            if (wetOut != nullptr)
            {
                wetOut[i] = wetSum;
            }
            m_write = m_write + 1 == m_voices[0].line.size() ? 0 : m_write + 1;
            if (shifter.push(x))
            {
                processHop();
            }
        }
    }

    /// Least wet delay against the dry signal, samples.
    [[nodiscard]] size_t getLatency() const noexcept
    {
        return c_hop * c_frames[m_wanted];
    }

    /// Seconds a silent input and output can still hide sound: the voice delay, and no less than the window.
    [[nodiscard]] float silenceTail() const noexcept
    {
        float samples = 0.f;
        for (const Voice& voice : m_voices)
        {
            samples = std::max(samples, delaySamples(voice));
        }
        return (samples + static_cast<float>(c_hop * c_frames.front())) / m_sampleRate + 0.1f;
    }

  private:
    struct Voice
    {
        float delayMs{0.f};
        size_t sync{0};
        bool wanted{true};
        bool computing{true};
        float gain{1.f}; // fade of the voice switch
        size_t hold{0};  // samples of silence after switching on
        size_t age{0};   // samples in the line since switching on
        OnePoleSmoother wet;
        OnePoleSmoother pan;
        OnePoleSmoother delay; // samples
        OnePoleSmoother pitch; // semitones, one step per hop
        float panned{2.f};     // the pan position the gains are for; 2: none yet
        DryWet gains{};
        std::vector<float> line;
    };

    [[nodiscard]] static float dbToGain(const float db) noexcept
    {
        return db <= c_muteDb ? 0.f : std::pow(10.f, db / 20.f);
    }

    /// What the delay line adds to the vocoder's latency to make up the wanted delay.
    [[nodiscard]] float delaySamples(const Voice& voice) const noexcept
    {
        const auto latency = static_cast<float>(c_hop * c_frames[m_active]);
        const float wanted = voice.sync == 0
                                 ? std::round(voice.delayMs * 0.001f * m_sampleRate)
                                 : static_cast<float>(noteValueSamples(voice.sync - 1, static_cast<double>(m_tempo),
                                                                       static_cast<double>(m_sampleRate)));
        const float longest = static_cast<float>(voice.line.size()) - 2.f;
        return std::clamp(wanted - latency, 0.f, std::max(0.f, longest));
    }

    void updateDelays() noexcept
    {
        for (Voice& voice : m_voices)
        {
            voice.delay.setTarget(delaySamples(voice));
        }
    }

    /// What Shifts sets the pitch of a voice with.
    [[nodiscard]] auto pitchTarget() noexcept
    {
        return [this](const size_t v, const float semitones) { setPitch(v, semitones); };
    }

    void advanceVoice(Voice& voice) const noexcept
    {
        if (!voice.wanted)
        {
            voice.gain = std::max(0.f, voice.gain - m_fadeStep);
        }
        else if (voice.hold > 0)
        {
            --voice.hold;
        }
        else
        {
            voice.gain = std::min(1.f, voice.gain + m_fadeStep);
        }
    }

    /// Switching on starts the voice and its settings afresh; switched off and faded out it stops.
    void updateVoice(const size_t v) noexcept
    {
        Voice& voice = m_voices[v];
        if (voice.wanted && !voice.computing)
        {
            m_shifters[m_active]->resetVoice(v);
            for (auto* smoother : {&voice.wet, &voice.pan, &voice.delay, &voice.pitch})
            {
                smoother->snapTo(smoother->getTarget());
            }
            voice.computing = true;
            voice.hold = c_hop * c_frames[m_active];
            voice.age = 0;
        }
        else if (!voice.wanted && voice.gain == 0.f)
        {
            voice.computing = false;
        }
    }

    /// The delay line read at the smoothed delay behind the write position, linear.
    [[nodiscard]] float read(Voice& voice) const noexcept
    {
        const auto size = static_cast<float>(voice.line.size());
        const float delay = voice.delay.next();
        voice.age = std::min(voice.age + 1, voice.line.size());
        if (delay >= static_cast<float>(voice.age))
        {
            return 0.f;
        }
        float position = static_cast<float>(m_write) - delay;
        position += position < 0.f ? size : 0.f;
        const auto index = static_cast<size_t>(position);
        const float fraction = position - static_cast<float>(index);
        const size_t length = voice.line.size();
        const size_t at = index < length ? index : index - length;
        const float first = voice.line[at];
        const float second = voice.line[at + 1 < length ? at + 1 : 0];
        return first + (second - first) * fraction;
    }

    void advanceFade() noexcept
    {
        if (m_wanted != m_active)
        {
            m_fade = std::max(0.f, m_fade - m_fadeStep);
        }
        else if (m_hold > 0)
        {
            --m_hold;
        }
        else
        {
            m_fade = std::min(1.f, m_fade + m_fadeStep);
        }
    }

    /// What changes between two hops: the frame count after its fade out, the voices and their pitch.
    void processHop() noexcept
    {
        if (m_wanted != m_active && m_fade == 0.f)
        {
            Shifter& next = *m_shifters[m_wanted];
            next.reset();
            next.adoptInput(*m_shifters[m_active]);
            m_active = m_wanted;
            updateDelays();
            m_hold = c_hop * c_frames[m_active];
        }
        Shifter& shifter = *m_shifters[m_active];
        shifter.analyseHop();
        m_shifts.update(shifter, pitchTarget());
        for (size_t v = 0; v < Voices; ++v)
        {
            updateVoice(v);
            shifter.setActive(v, m_voices[v].computing);
            if (m_voices[v].computing)
            {
                shifter.setSemitones(v, m_voices[v].pitch.next());
            }
        }
        shifter.synthesiseHop();
    }

    std::array<std::unique_ptr<Shifter>, c_frames.size()> m_shifters;
    std::array<Voice, Voices> m_voices;
    OnePoleSmoother m_dry;

  protected:
    Shifts m_shifts{}; // a derived pedal holds its settings

  private:
    float m_sampleRate{48000.f};
    float m_tempo{120.f};
    float m_fade{1.f};
    float m_fadeStep{1.f};
    size_t m_hold{0};
    size_t m_wanted{0};
    size_t m_active{0};
    size_t m_write{0};
};

}
