#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>

#include "dsp/Delays/HoldLoop.h"
#include "dsp/Diffuser/SchroederDiffuser.h"
#include "dsp/Filters/TapeRepeat.h"
#include "dsp/Numbers/NoteValue.h"
#include "dsp/Numbers/PanLaw.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief Jays Copycat: a delay that can hold what is played, with a send and return in its loop.
 *
 * Mono in, stereo out. The signal path, per sample:
 *
 *   In -> input diffuser (Diffusion) -> HoldLoop (Feed, Feedback, Hold, level guard) -> line of Time
 *   line -> repeat: Repeats 1:1 (the sample untouched) or Analog (TapeRepeat by Age)
 *   repeat -> Send; Return in
 *   loop signal = repeat | Return | repeat + Return (Loop FX None, Serial, Parallel)
 *   loop signal -> HoldLoop (back into the line), and -> the wet
 *
 * Repeats 1:1 with Loop FX None leaves the loop at exactly the gain HoldLoop gives it, so a frozen loop (Hold on,
 * Feed 0) repeats bit for bit; the filter stage is not run then. A change of Repeats or Loop FX crossfades in
 * c_smoothingMs, so does every gain.
 *
 * Two switches say what enters the loop, both on by default and ramped like the gains; the dry signal and what is
 * already in the loop are not touched. Echo In off closes the input while hold is off, so the repeats die away by
 * Feedback. Feed In off takes the feed to 0 while held, which freezes the loop; on again, the Feed setting counts.
 *
 * Time is in milliseconds, a note value at the board tempo or a number of bars (the board's beats per bar at its
 * tempo), at most 8 s; a bar count that does not fit falls back to the longest one that does. Serial puts the external
 * effect and the host's buffering into the loop: the loop is then longer than Time by a latency the plugin cannot know,
 * and an unpatched Return is silence, which empties the loop. Parallel adds the Return to the repeat before the
 * feedback gain, so what is injected can feed back on itself; the level guard of HoldLoop bounds the level.
 *
 * Diffusion crossfades the input between the plain signal and the diffused one (four allpass sections), so at 0 the
 * input is not delayed and the first repeat comes at Time. The wet is decorrelated into left and right by two
 * allpass chains of different lengths, and Width crossfades between the mono wet (0) and that (1); the loop itself
 * stays mono. Mix is constant power.
 *
 * The loop is allocated when the sample rate is set; everything else is real-time safe.
 */
class JaysCopycatPedal
{
  public:
    static constexpr float c_maxLoopSeconds{8.0f};
    static constexpr float c_minTimeMs{20.0f};
    static constexpr float c_minTempo{40.0f};
    static constexpr float c_maxTempo{300.0f};
    /// The note values on offer: c_noteValues up to 2/1.
    static constexpr size_t c_noteCount{20};
    /// The bar counts on offer, in bars of the board's beats per bar.
    static constexpr std::array<double, 5> c_barCounts{0.5, 1.0, 2.0, 4.0, 8.0};
    static constexpr size_t c_minBeatsPerBar{1};
    static constexpr size_t c_maxBeatsPerBar{16};
    static constexpr size_t c_controlInterval{16};
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_silenceMarginSeconds{0.1f};
    static constexpr float c_diffuserGain{0.6f};
    static constexpr float c_decorrelatorGain{0.5f};

    enum class Sync
    {
        Time,
        Note,
        Bars
    };

    enum class LoopFx
    {
        None,
        Serial,
        Parallel
    };

    JaysCopycatPedal()
    {
        for (auto* smoother : {&m_dry, &m_wet, &m_diffusion, &m_analog, &m_serial, &m_parallel, &m_width})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_age.setTimeMs(c_smoothingMs);
        m_age.snapTo(0.5f);
        m_width.snapTo(1.0f);
        setMix(50.0f);
        setSampleRate(48000.0f);
    }

    JaysCopycatPedal(const JaysCopycatPedal&) = delete;
    JaysCopycatPedal& operator=(const JaysCopycatPedal&) = delete;

    /// Builds the loop and the diffusers for the rate (allocates), then applies every setting and clears the state.
    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_loop = std::make_unique<HoldLoop>(maxLoopSamples());
        m_loop->setSampleRate(sampleRate);
        m_inputDiffuser = std::make_unique<InputDiffuser>(sampleRate);
        m_decorrelatorLeft = std::make_unique<Decorrelator>(sampleRate);
        m_decorrelatorRight = std::make_unique<Decorrelator>(sampleRate);
        m_inputDiffuser->setSizes(scaled(100), scaled(1000));
        m_decorrelatorLeft->setSizes(scaled(60), scaled(400));
        m_decorrelatorRight->setSizes(scaled(80), scaled(520));
        m_inputDiffuser->setFeedback(c_diffuserGain);
        m_decorrelatorLeft->setFeedback(c_decorrelatorGain);
        m_decorrelatorRight->setFeedback(c_decorrelatorGain);
        m_inputDiffuser->snapSizes();
        m_decorrelatorLeft->snapSizes();
        m_decorrelatorRight->snapSizes();
        for (auto* smoother : {&m_dry, &m_wet, &m_diffusion, &m_analog, &m_serial, &m_parallel, &m_width})
        {
            smoother->setSampleRate(sampleRate);
        }
        m_age.setSampleRate(sampleRate / static_cast<float>(c_controlInterval));
        m_tape.setSampleRate(sampleRate);
        m_loop->setFeedback(m_feedbackSetting);
        applyFeed();
        m_loop->setInputOpen(m_echoIn);
        m_loop->setHold(m_hold);
        updateTime(true);
        reset();
    }

    // ---- face ----

    /// Time in ms; used when Sync is off.
    void setTime(const float milliseconds) noexcept
    {
        m_timeMs = std::clamp(milliseconds, c_minTimeMs, c_maxLoopSeconds * 1000.0f);
        updateTime(false);
    }

    void setFeedback(const float percent) noexcept
    {
        m_feedbackSetting = std::clamp(percent, 0.0f, 100.0f) * 0.01f;
        m_loop->setFeedback(m_feedbackSetting);
    }

    void setFeed(const float percent) noexcept
    {
        m_feedSetting = std::clamp(percent, 0.0f, 100.0f) * 0.01f;
        applyFeed();
    }

    void setDiffusion(const float percent) noexcept
    {
        m_diffusion.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    void setAge(const float percent) noexcept
    {
        m_age.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    void setMix(const float percent) noexcept
    {
        const DryWet gains = constantPowerMix(std::clamp(percent, 0.0f, 100.0f) * 0.02f - 1.0f);
        m_dry.setTarget(gains.dry);
        m_wet.setTarget(gains.wet);
    }

    // ---- settings ----

    /// 0 or 1; the loop holds while 1.
    void setHold(const float value) noexcept
    {
        m_hold = value >= 0.5f;
        m_loop->setHold(m_hold);
    }

    /// 0 or 1; at 0 the input does not enter the loop while hold is off.
    void setEchoIn(const float value) noexcept
    {
        m_echoIn = value >= 0.5f;
        m_loop->setInputOpen(m_echoIn);
    }

    /// 0 or 1; at 0 the input does not enter the loop while held, whatever Feed says.
    void setFeedIn(const float value) noexcept
    {
        m_feedIn = value >= 0.5f;
        applyFeed();
    }

    /// 0: 1:1, 1: Analog.
    void setRepeats(const float value) noexcept
    {
        m_analog.setTarget(value >= 0.5f ? 1.0f : 0.0f);
    }

    /// 0: None, 1: Serial, 2: Parallel.
    void setLoopFx(const float value) noexcept
    {
        const auto index = static_cast<size_t>(std::clamp(value, 0.0f, 2.0f) + 0.5f);
        m_serial.setTarget(index == static_cast<size_t>(LoopFx::Serial) ? 1.0f : 0.0f);
        m_parallel.setTarget(index == static_cast<size_t>(LoopFx::Parallel) ? 1.0f : 0.0f);
    }

    /// 0: Time in ms, 1: a note value at the board tempo, 2: a number of bars at the board tempo and beats per bar.
    void setSync(const float value) noexcept
    {
        m_sync = static_cast<Sync>(static_cast<size_t>(std::clamp(value, 0.0f, 2.0f) + 0.5f));
        updateTime(false);
    }

    /// Index into c_noteValues, up to c_noteCount - 1 (2/1); used when Sync is on.
    void setNote(const float index) noexcept
    {
        m_note = std::min(static_cast<size_t>(std::max(index, 0.0f) + 0.5f), c_noteCount - 1);
        updateTime(false);
    }

    void setTempo(const float bpm) noexcept
    {
        m_tempo = std::clamp(bpm, c_minTempo, c_maxTempo);
        updateTime(false);
    }

    /// Beats (quarter notes) in a bar, 1 to 16; used when Sync is Bars.
    void setBeatsPerBar(const float beats) noexcept
    {
        m_beatsPerBar =
            std::clamp(std::lround(beats), static_cast<long>(c_minBeatsPerBar), static_cast<long>(c_maxBeatsPerBar));
        updateTime(false);
    }

    /// Index into c_barCounts; used when Sync is Bars. A count that does not fit in the loop falls back to the longest
    /// one that does, so the loop stays on the bar grid.
    void setBars(const float index) noexcept
    {
        m_bars = std::min(static_cast<size_t>(std::max(index, 0.0f) + 0.5f), c_barCounts.size() - 1);
        updateTime(false);
    }

    /// 0 to 100 %: how far left and right of the wet differ.
    void setWidth(const float percent) noexcept
    {
        m_width.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    /// Clears the loop and the filters and puts every smoother on its target.
    void reset() noexcept
    {
        m_loop->reset();
        m_inputDiffuser->clear();
        m_decorrelatorLeft->clear();
        m_decorrelatorRight->clear();
        m_tape.reset();
        m_tapeRunning = false;
        for (auto* smoother : {&m_dry, &m_wet, &m_diffusion, &m_analog, &m_serial, &m_parallel, &m_width})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_age.snapTo(m_age.getTarget());
        m_tape.setAge(m_age.getTarget());
        m_loop->jumpDelaySamples(m_delaySamples);
        m_controlCountdown = 0;
    }

    /// In: audio in and Return. Out: left, right and Send.
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            if (m_controlCountdown == 0)
            {
                m_tape.setAge(m_age.next());
                m_controlCountdown = c_controlInterval;
            }
            --m_controlCountdown;
            const float x = in[0][i];
            const float returnIn = in[1][i];

            const float diffusion = m_diffusion.next();
            const float diffused = m_inputDiffuser->step(x);
            const float fed = diffusion == 0.0f ? x : x + diffusion * (diffused - x);

            const float raw = m_loop->output();
            const float repeat = analogRepeat(raw);
            out[2][i] = repeat;

            const float serial = m_serial.next();
            const float parallel = m_parallel.next();
            const float loopSignal = (serial == 0.0f && parallel == 0.0f)
                                         ? repeat
                                         : repeat * (1.0f - serial) + returnIn * (serial + parallel);
            m_loop->step(fed, loopSignal);

            const float width = m_width.next();
            const float wetLeft = loopSignal + width * (m_decorrelatorLeft->step(loopSignal) - loopSignal);
            const float wetRight = loopSignal + width * (m_decorrelatorRight->step(loopSignal) - loopSignal);
            const float dry = m_dry.next();
            const float wet = m_wet.next();
            out[0][i] = dry * x + wet * wetLeft;
            out[1][i] = dry * x + wet * wetRight;
        }
    }

    /// Hold time of the silence gate: the loop time plus a margin; the repeats are not in it, while they sound the
    /// output keeps the gate open.
    [[nodiscard]] float silenceTail() const noexcept
    {
        return static_cast<float>(m_delaySamples) / m_sampleRate + c_silenceMarginSeconds;
    }

    /// The loop length in samples as set by Time, Sync, Note and Tempo.
    [[nodiscard]] size_t delaySamples() const noexcept
    {
        return m_delaySamples;
    }

  private:
    using InputDiffuser = SchroederDiffuser<2400, 4, c_controlInterval>;
    using Decorrelator = SchroederDiffuser<1200, 3, c_controlInterval>;

    [[nodiscard]] size_t maxLoopSamples() const noexcept
    {
        return static_cast<size_t>(std::lround(c_maxLoopSeconds * m_sampleRate));
    }

    [[nodiscard]] size_t scaled(const size_t samplesAt48kHz) const noexcept
    {
        return static_cast<size_t>(std::lround(static_cast<float>(samplesAt48kHz) * m_sampleRate / 48000.0f));
    }

    void applyFeed() noexcept
    {
        m_loop->setFeed(m_feedIn ? m_feedSetting : 0.0f);
    }

    /// The raw repeat through the analog stage by its crossfade; at 0 the sample itself and the filters stand still.
    [[nodiscard]] float analogRepeat(const float raw) noexcept
    {
        const float weight = m_analog.next();
        if (weight == 0.0f)
        {
            m_tapeRunning = false;
            return raw;
        }
        if (!m_tapeRunning)
        {
            m_tape.reset();
            m_tapeRunning = true;
        }
        const float aged = m_tape.process(raw);
        return weight == 1.0f ? aged : raw + weight * (aged - raw);
    }

    /// The chosen bar count in samples, or the longest of the list that fits in the loop (0.5 bar at the least).
    [[nodiscard]] size_t barSamples() const noexcept
    {
        const double barSeconds = static_cast<double>(m_beatsPerBar) * 60.0 / static_cast<double>(m_tempo);
        const double longest = static_cast<double>(c_maxLoopSeconds);
        size_t index = m_bars;
        while (index > 0 && c_barCounts[index] * barSeconds > longest)
        {
            --index;
        }
        return static_cast<size_t>(c_barCounts[index] * barSeconds * static_cast<double>(m_sampleRate) + 0.5);
    }

    void updateTime(const bool jump) noexcept
    {
        size_t samples = 0;
        switch (m_sync)
        {
            case Sync::Note:
                samples = noteValueSamples(m_note, static_cast<double>(m_tempo), static_cast<double>(m_sampleRate));
                break;
            case Sync::Bars:
                samples = barSamples();
                break;
            default:
                samples = static_cast<size_t>(std::lround(m_timeMs * 0.001f * m_sampleRate));
                break;
        }
        const auto shortest = static_cast<size_t>(std::lround(c_minTimeMs * 0.001f * m_sampleRate));
        m_delaySamples = std::clamp(samples, shortest, maxLoopSamples());
        if (jump)
        {
            m_loop->jumpDelaySamples(m_delaySamples);
        }
        else
        {
            m_loop->setDelaySamples(m_delaySamples);
        }
    }

    float m_sampleRate{48000.0f};
    std::unique_ptr<HoldLoop> m_loop;
    std::unique_ptr<InputDiffuser> m_inputDiffuser;
    std::unique_ptr<Decorrelator> m_decorrelatorLeft;
    std::unique_ptr<Decorrelator> m_decorrelatorRight;
    TapeRepeat m_tape;
    bool m_tapeRunning{false};
    OnePoleSmoother m_dry;
    OnePoleSmoother m_wet;
    OnePoleSmoother m_diffusion;
    OnePoleSmoother m_analog;
    OnePoleSmoother m_serial;
    OnePoleSmoother m_parallel;
    OnePoleSmoother m_width;
    OnePoleSmoother m_age;
    float m_feedbackSetting{0.4f};
    float m_feedSetting{0.0f};
    bool m_hold{false};
    bool m_echoIn{true};
    bool m_feedIn{true};
    float m_timeMs{500.0f};
    Sync m_sync{Sync::Time};
    size_t m_note{10};
    float m_tempo{120.0f};
    long m_beatsPerBar{4};
    size_t m_bars{1};
    size_t m_delaySamples{24000};
    size_t m_controlCountdown{0};
};

}
