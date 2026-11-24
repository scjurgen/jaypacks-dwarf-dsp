#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>

#include "dsp/Delays/MultiTapDelay.h"
#include "dsp/Filters/PoleMixingFilter.h"
#include "dsp/Filters/TunedComb.h"
#include "dsp/Numbers/Convert.h"
#include "dsp/Numbers/NoteValue.h"
#include "dsp/Numbers/PanLaw.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/Wavetables/BankCarrierSource.h"
#include "dsp/Wavetables/WaveTableBank.h"

namespace jp
{

/**
 * @brief Tempo delay with a colour module per tap: one line, four taps at note values of the tempo, each with a level,
 * a pan and a module (Filter, Ring, Comb, Comb Odd); mono in, stereo out.
 *
 * Signal path: the line holds input level x in + feedback x the feedback head, clamped to [-1, 1] (a hard clamp: at
 * feedback 100 % with input the line clips instead of growing). The feedback head reads the line itself, so the
 * modules never feed back; at 100 % a repeat returns unchanged. Each tap reads the line at its note value (Off: the
 * tap fades out and is skipped), runs its module, mixes module and plain tap by Color, and adds to the wet sum with
 * its level and a constant-power pan. Mix is a constant-power law between the input and the wet sum; at 0 the output
 * is the input bit for bit. A change of a note value or of the tempo crossfades the head in 30 ms (linear; a request
 * during a fade waits, the newest wins), so the pitch never bends.
 *
 * Modules, their pitch from Note and Octave (scientific pitch notation, A4 = 440 Hz), Amount per module:
 * - Filter: the 4 pole lowpass of PoleMixingFilter with its resonance peak on the pitch (clamped to 10 Hz .. fs / 6),
 *   Amount the resonance in % of the self-oscillation threshold (as Ship Ahoy). A make-up gain (1 + r a) / (1 + r g)
 *   (a, g: the preset's resonance feedback and input gain) brings the passband back to 0 dB at every Amount; on top
 *   of it filterLevelDb() lowers the level above 30 %, where the resonance makes a tap in key louder than the plain
 *   tap.
 * - Ring: the input times a carrier that morphs from sine (Amount 0) to square (100 %) on the wavetable bank, at the
 *   RMS of a sine of peak 1.
 * - Comb and Comb Odd: TunedComb, positive and negative (odd harmonics), the pitch capped at C8; Amount sets the T60
 *   from c_combShortestDecay to c_combLongestDecay on a log scale (1 s at 50 %), capped by the comb's longest decay.
 *   combLevelDb() lifts the comb, more at long ring times (a long ring passes less of a played note), and softLimit()
 *   keeps the notes that land on its peaks below full scale.
 * The level curves are fitted to BS.1770 loudness of two guitar recordings (a C major scale, a palm-muted A minor
 * pentatonic) through a tap with the module note in key, so that such a tap is about as loud as the plain tap
 * (documentation/Chronochroma, "Module levels").
 * A module change crossfades from the old module to the new one (reset first) in c_moduleFadeMs.
 *
 * Smoothing: input, feedback, dry and wet, and per tap level, left and right gain and Color per sample (20 ms); the
 * pitch (in semitones, a glide) and Amount every c_controlInterval samples (20 ms), the module coefficients
 * follow them only while they move. The control grid is the pedal's own sample count, so the output does not depend
 * on the host's block size. The constructor and setSampleRate() allocate (the line holds 4/1 at 40 bpm, 4.6 MB at
 * 48 kHz); process() and the setters are real-time safe. Setters take the plugin port values.
 */
class ChronochromaPedal
{
  public:
    static constexpr size_t c_taps{4};
    static constexpr size_t c_feedbackHead{c_taps};
    static constexpr size_t c_controlInterval{16};
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_timeFadeMs{30.0f};
    static constexpr float c_moduleFadeMs{10.0f};
    static constexpr float c_minTempo{40.0f};
    static constexpr float c_maxTempo{300.0f};
    static constexpr float c_filterMinHz{10.0f};
    static constexpr float c_filterMaxRatio{1.0f / 6.0f};
    static constexpr float c_ringMaxRatio{0.45f};
    static constexpr float c_combHighestNote{108.0f}; // C8
    static constexpr float c_combShortestDecay{0.1f};
    static constexpr float c_combLongestDecay{10.0f};
    static constexpr size_t c_combCapacity{8192};
    /// The carrier at the RMS of a sine of peak 1.
    static constexpr float c_ringGain{0.70710678f / BankCarrierSource::c_rms};
    // level curves by Amount (combLevelDb(), filterLevelDb()) and the soft limiter after the comb
    static constexpr float c_levelKnee{0.3f};
    static constexpr float c_combLevelFlatDb{3.0f};
    static constexpr float c_combOddExtraDb{2.0f};
    static constexpr float c_combLevelRiseDb{11.0f};
    static constexpr float c_combLevelExponent{1.5f};
    static constexpr float c_filterLevelDropDb{13.0f};
    static constexpr float c_filterLevelExponent{2.0f};
    static constexpr float c_limiterThreshold{0.5f};

    enum class Module
    {
        Off,
        Filter,
        Ring,
        Comb,
        CombOdd
    };

    // defaults (the blueprint's)
    static constexpr float c_defaultInput{100.0f};
    static constexpr float c_defaultFbTime{10.0f}; // 1/4
    static constexpr float c_defaultFeedback{35.0f};
    static constexpr float c_defaultMix{50.0f};
    static constexpr float c_defaultTempo{120.0f};
    static constexpr std::array<float, c_taps> c_defaultTime{8.0f, 11.0f, 13.0f, 0.0f}; // 1/8, 1/4, 1/4 D, Off
    static constexpr std::array<float, c_taps> c_defaultLevel{80.0f, 65.0f, 50.0f, 50.0f};
    static constexpr std::array<float, c_taps> c_defaultPan{-50.0f, 50.0f, -25.0f, 25.0f};
    static constexpr float c_defaultModule{0.0f};
    static constexpr float c_defaultNote{9.0f};   // A
    static constexpr float c_defaultOctave{3.0f}; // 4
    static constexpr float c_defaultColor{100.0f};
    static constexpr float c_defaultAmount{50.0f};

    ChronochromaPedal()
        : m_carriers{{{m_bank, c_carrierRow}, {m_bank, c_carrierRow}, {m_bank, c_carrierRow}, {m_bank, c_carrierRow}}}
    {
        for (auto* smoother : {&m_input, &m_feedback, &m_dry, &m_wet})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        for (auto& tap : m_tap)
        {
            for (auto* smoother : {&tap.level, &tap.left, &tap.right, &tap.color, &tap.pitch, &tap.amount})
            {
                smoother->setTimeMs(c_smoothingMs);
            }
            tap.filter.setPreset(c_filterPreset);
            tap.combs[1].setNegative(true);
        }
        setInput(c_defaultInput);
        setFbTime(c_defaultFbTime);
        setFeedback(c_defaultFeedback);
        setMix(c_defaultMix);
        setTempo(c_defaultTempo);
        for (size_t t = 0; t < c_taps; ++t)
        {
            setTapTime(t, c_defaultTime[t]);
            setTapLevel(t, c_defaultLevel[t]);
            setTapPan(t, c_defaultPan[t]);
            setTapModule(t, c_defaultModule);
            setTapNote(t, c_defaultNote);
            setTapOctave(t, c_defaultOctave);
            setTapColor(t, c_defaultColor);
            setTapAmount(t, c_defaultAmount);
        }
        setSampleRate(48000.0f);
    }

    ChronochromaPedal(const ChronochromaPedal&) = delete;
    ChronochromaPedal& operator=(const ChronochromaPedal&) = delete;

    /// Builds the line for the rate (allocates when the rate changes), then applies every setting and clears the state.
    void setSampleRate(const float sampleRate)
    {
        if (!m_line || sampleRate != m_sampleRate)
        {
            m_sampleRate = sampleRate;
            m_line = std::make_unique<Line>(noteValueSamples(c_noteValueCount - 1, static_cast<double>(c_minTempo),
                                                             static_cast<double>(sampleRate)));
        }
        m_line->setFadeSamples(std::max<size_t>(1, static_cast<size_t>(c_timeFadeMs * 0.001f * sampleRate + 0.5f)));
        m_moduleFadeSamples = std::max<size_t>(1, static_cast<size_t>(c_moduleFadeMs * 0.001f * sampleRate + 0.5f));
        for (auto* smoother : {&m_input, &m_feedback, &m_dry, &m_wet})
        {
            smoother->setSampleRate(sampleRate);
        }
        for (size_t t = 0; t < c_taps; ++t)
        {
            Tap& tap = m_tap[t];
            for (auto* smoother : {&tap.level, &tap.left, &tap.right, &tap.color})
            {
                smoother->setSampleRate(sampleRate);
            }
            for (auto* smoother : {&tap.pitch, &tap.amount})
            {
                smoother->setSampleRate(sampleRate / static_cast<float>(c_controlInterval));
            }
            tap.filter.setSampleRate(sampleRate);
            for (auto& comb : tap.combs)
            {
                comb.setSampleRate(sampleRate);
            }
        }
        reset();
    }

    // ---- global controls ----

    void setInput(const float percent) noexcept
    {
        m_input.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    /// Index into c_noteValues.
    void setFbTime(const float index) noexcept
    {
        m_fbTime = std::min(static_cast<size_t>(std::max(index, 0.0f) + 0.5f), c_noteValueCount - 1);
        updateHead(c_feedbackHead);
    }

    void setFeedback(const float percent) noexcept
    {
        m_feedback.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    void setMix(const float percent) noexcept
    {
        const DryWet gains = constantPowerMix(std::clamp(percent, 0.0f, 100.0f) * 0.02f - 1.0f);
        m_dry.setTarget(gains.dry);
        m_wet.setTarget(gains.wet);
    }

    void setTempo(const float bpm) noexcept
    {
        m_tempo = std::clamp(bpm, c_minTempo, c_maxTempo);
        for (size_t head = 0; head <= c_feedbackHead; ++head)
        {
            updateHead(head);
        }
    }

    // ---- per tap (the blueprint's tN... setters below call these) ----

    /// 0 is Off, k the note value k - 1.
    void setTapTime(const size_t t, const float value) noexcept
    {
        m_tap[t].time = std::min(static_cast<size_t>(std::max(value, 0.0f) + 0.5f), c_noteValueCount);
        updateHead(t);
        updateLevel(t);
    }

    void setTapLevel(const size_t t, const float percent) noexcept
    {
        m_tap[t].levelValue = std::clamp(percent, 0.0f, 100.0f) * 0.01f;
        updateLevel(t);
    }

    void setTapPan(const size_t t, const float percent) noexcept
    {
        // the constant-power law of a mix: -1 all left, +1 all right
        const DryWet gains = constantPowerMix(std::clamp(percent, -100.0f, 100.0f) * 0.01f);
        m_tap[t].left.setTarget(gains.dry);
        m_tap[t].right.setTarget(gains.wet);
    }

    void setTapModule(const size_t t, const float value) noexcept
    {
        const auto module = static_cast<Module>(std::min(static_cast<int>(std::max(value, 0.0f) + 0.5f), 4));
        Tap& tap = m_tap[t];
        if (module == tap.module)
        {
            return;
        }
        tap.previous = tap.module;
        tap.module = module;
        tap.fadeLeft = m_moduleFadeSamples;
        resetModule(t, module);
        updateModule(t);
    }

    /// Pitch class 0 (C) .. 11 (B).
    void setTapNote(const size_t t, const float value) noexcept
    {
        m_tap[t].note = std::min(static_cast<int>(std::max(value, 0.0f) + 0.5f), 11);
        m_tap[t].pitch.setTarget(static_cast<float>(pitchToMidiNote(m_tap[t].note, m_tap[t].octave)));
    }

    /// Octave index 0 .. 8 is the octave 1 .. 9.
    void setTapOctave(const size_t t, const float value) noexcept
    {
        m_tap[t].octave = std::min(static_cast<int>(std::max(value, 0.0f) + 0.5f), 8) + 1;
        m_tap[t].pitch.setTarget(static_cast<float>(pitchToMidiNote(m_tap[t].note, m_tap[t].octave)));
    }

    void setTapColor(const size_t t, const float percent) noexcept
    {
        m_tap[t].color.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    void setTapAmount(const size_t t, const float percent) noexcept
    {
        m_tap[t].amount.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    // clang-format off
    void setT1Time(const float v) noexcept { setTapTime(0, v); }
    void setT1Level(const float v) noexcept { setTapLevel(0, v); }
    void setT1Pan(const float v) noexcept { setTapPan(0, v); }
    void setT1Module(const float v) noexcept { setTapModule(0, v); }
    void setT1Note(const float v) noexcept { setTapNote(0, v); }
    void setT1Octave(const float v) noexcept { setTapOctave(0, v); }
    void setT1Mix(const float v) noexcept { setTapColor(0, v); }
    void setT1Amount(const float v) noexcept { setTapAmount(0, v); }
    void setT2Time(const float v) noexcept { setTapTime(1, v); }
    void setT2Level(const float v) noexcept { setTapLevel(1, v); }
    void setT2Pan(const float v) noexcept { setTapPan(1, v); }
    void setT2Module(const float v) noexcept { setTapModule(1, v); }
    void setT2Note(const float v) noexcept { setTapNote(1, v); }
    void setT2Octave(const float v) noexcept { setTapOctave(1, v); }
    void setT2Mix(const float v) noexcept { setTapColor(1, v); }
    void setT2Amount(const float v) noexcept { setTapAmount(1, v); }
    void setT3Time(const float v) noexcept { setTapTime(2, v); }
    void setT3Level(const float v) noexcept { setTapLevel(2, v); }
    void setT3Pan(const float v) noexcept { setTapPan(2, v); }
    void setT3Module(const float v) noexcept { setTapModule(2, v); }
    void setT3Note(const float v) noexcept { setTapNote(2, v); }
    void setT3Octave(const float v) noexcept { setTapOctave(2, v); }
    void setT3Mix(const float v) noexcept { setTapColor(2, v); }
    void setT3Amount(const float v) noexcept { setTapAmount(2, v); }
    void setT4Time(const float v) noexcept { setTapTime(3, v); }
    void setT4Level(const float v) noexcept { setTapLevel(3, v); }
    void setT4Pan(const float v) noexcept { setTapPan(3, v); }
    void setT4Module(const float v) noexcept { setTapModule(3, v); }
    void setT4Note(const float v) noexcept { setTapNote(3, v); }
    void setT4Octave(const float v) noexcept { setTapOctave(3, v); }
    void setT4Mix(const float v) noexcept { setTapColor(3, v); }
    void setT4Amount(const float v) noexcept { setTapAmount(3, v); }
    // clang-format on

    /// Clears the line and the modules, snaps every smoother to its target and the heads to their delays.
    void reset() noexcept
    {
        m_line->reset();
        for (size_t head = 0; head <= c_feedbackHead; ++head)
        {
            m_line->jumpDelay(head, headDelay(head));
        }
        for (auto* smoother : {&m_input, &m_feedback, &m_dry, &m_wet})
        {
            smoother->snapTo(smoother->getTarget());
        }
        for (size_t t = 0; t < c_taps; ++t)
        {
            Tap& tap = m_tap[t];
            for (auto* smoother : {&tap.level, &tap.left, &tap.right, &tap.color, &tap.pitch, &tap.amount})
            {
                smoother->snapTo(smoother->getTarget());
            }
            tap.previous = tap.module;
            tap.fadeLeft = 0;
            resetModule(t, tap.module);
            updateModule(t);
        }
        m_controlCountdown = 0;
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            if (m_controlCountdown == 0)
            {
                controlTick();
                m_controlCountdown = c_controlInterval;
            }
            --m_controlCountdown;
            const float x = in[0][i];
            float wetLeft = 0.0f;
            float wetRight = 0.0f;
            for (size_t t = 0; t < c_taps; ++t)
            {
                Tap& tap = m_tap[t];
                if (tap.time == 0 && tap.level.isSettled() && tap.level.getCurrent() == 0.0f)
                {
                    continue;
                }
                const float plain = m_line->read(t);
                const float color = tap.color.next();
                const float coloured = plain + color * (moduleSample(t, plain) - plain);
                const float level = tap.level.next();
                wetLeft += coloured * level * tap.left.next();
                wetRight += coloured * level * tap.right.next();
            }
            const float fed = m_feedback.next() * m_line->read(c_feedbackHead);
            m_line->write(std::clamp(m_input.next() * x + fed, -1.0f, 1.0f));
            const float dry = m_dry.next();
            const float wet = m_wet.next();
            out[0][i] = dry * x + wet * wetLeft;
            out[1][i] = dry * x + wet * wetRight;
        }
    }

    /// Level of the comb by Amount (0 .. 1) in dB: flat to c_levelKnee, then rising; Comb Odd c_combOddExtraDb more.
    [[nodiscard]] static float combLevelDb(const float amount, const bool odd) noexcept
    {
        const float above = std::max(0.0f, (amount - c_levelKnee) / (1.0f - c_levelKnee));
        return c_combLevelFlatDb + (odd ? c_combOddExtraDb : 0.0f) +
               c_combLevelRiseDb * std::pow(above, c_combLevelExponent);
    }

    /// Level of the filter by Amount (0 .. 1) in dB, on top of the passband make-up: 0 to c_levelKnee, then falling.
    [[nodiscard]] static float filterLevelDb(const float amount) noexcept
    {
        const float above = std::max(0.0f, (amount - c_levelKnee) / (1.0f - c_levelKnee));
        return -c_filterLevelDropDb * std::pow(above, c_filterLevelExponent);
    }

    /// Unchanged up to c_limiterThreshold, then a tanh knee towards 1: the output never reaches full scale.
    [[nodiscard]] static float softLimit(const float x) noexcept
    {
        const float magnitude = std::abs(x);
        if (magnitude <= c_limiterThreshold)
        {
            return x;
        }
        const float room = 1.0f - c_limiterThreshold;
        return std::copysign(c_limiterThreshold + room * std::tanh((magnitude - c_limiterThreshold) / room), x);
    }

    // ---- for tests and documentation ----

    [[nodiscard]] size_t headDelay(const size_t head) const noexcept
    {
        const size_t index = head == c_feedbackHead ? m_fbTime : (m_tap[head].time == 0 ? 0 : m_tap[head].time - 1);
        return noteValueSamples(index, static_cast<double>(m_tempo), static_cast<double>(m_sampleRate));
    }

    /// The passband make-up of the Filter of a tap (without the level curve).
    [[nodiscard]] float filterMakeUp(const size_t t) const noexcept
    {
        return m_tap[t].makeUp;
    }

    /// The gain on the Filter output of a tap: the passband make-up times the level curve.
    [[nodiscard]] float filterGain(const size_t t) const noexcept
    {
        return m_tap[t].filterGain;
    }

    /// The gain on the output of a tap's Comb (odd: Comb Odd), before the soft limiter.
    [[nodiscard]] float combGain(const size_t t, const bool odd) const noexcept
    {
        return m_tap[t].combGain[odd ? 1 : 0];
    }

    [[nodiscard]] const TunedComb<c_combCapacity>& comb(const size_t t, const bool odd) const noexcept
    {
        return m_tap[t].combs[odd ? 1 : 0];
    }

  private:
    using Line = MultiTapDelay<c_taps + 1>;
    static constexpr std::array<BasicWave, 3> c_carrierRow{BasicWave::Sine, BasicWave::Square, BasicWave::Square};
    static constexpr size_t c_filterPreset{findPoleMixingPreset("4 pole lp")};
    static_assert(c_filterPreset != c_poleMixingPresetNotFound, "the LP24 preset is in the pole-mixing table");

    struct Tap
    {
        size_t time{0};
        float levelValue{0.0f};
        int note{9};
        int octave{4};
        Module module{Module::Off};
        Module previous{Module::Off};
        size_t fadeLeft{0};
        OnePoleSmoother level;
        OnePoleSmoother left;
        OnePoleSmoother right;
        OnePoleSmoother color;
        OnePoleSmoother pitch;
        OnePoleSmoother amount;
        float appliedPitch{-1.0f};
        float appliedAmount{-1.0f};
        PoleMixingFilter filter;
        float makeUp{1.0f};
        float filterGain{1.0f};
        std::array<TunedComb<c_combCapacity>, 2> combs;
        std::array<float, 2> combGain{1.0f, 1.0f};
        double phase{0.0};
        double increment{0.0};
    };

    void updateHead(const size_t head) noexcept
    {
        if (!m_line || (head < c_taps && m_tap[head].time == 0))
        {
            return;
        }
        m_line->setDelay(head, headDelay(head));
    }

    void updateLevel(const size_t t) noexcept
    {
        m_tap[t].level.setTarget(m_tap[t].time == 0 ? 0.0f : m_tap[t].levelValue);
    }

    void resetModule(const size_t t, const Module module) noexcept
    {
        Tap& tap = m_tap[t];
        switch (module)
        {
            case Module::Filter:
                tap.filter.reset();
                break;
            case Module::Ring:
                tap.phase = 0.0;
                break;
            case Module::Comb:
            case Module::CombOdd:
                tap.combs[module == Module::CombOdd ? 1 : 0].reset();
                break;
            case Module::Off:
                break;
        }
    }

    [[nodiscard]] static bool uses(const Tap& tap, const Module module) noexcept
    {
        return tap.module == module || (tap.fadeLeft > 0 && tap.previous == module);
    }

    [[nodiscard]] static float dbToGain(const float db) noexcept
    {
        return std::pow(10.0f, 0.05f * db);
    }

    /// Coefficients of the modules in use from the current pitch and Amount.
    void updateModule(const size_t t) noexcept
    {
        Tap& tap = m_tap[t];
        const float note = tap.pitch.getCurrent();
        const float amount = tap.amount.getCurrent();
        tap.appliedPitch = note;
        tap.appliedAmount = amount;
        const float hz = noteToFrequency(note);
        if (uses(tap, Module::Filter))
        {
            const float peak = std::clamp(hz, c_filterMinHz, c_filterMaxRatio * m_sampleRate);
            const PoleMixingTuning tuning = poleMixingTuningForPeak(peak, m_sampleRate);
            const PoleMixingPreset& preset = c_poleMixingPresets[c_filterPreset];
            const float loopGain = amount * tuning.oscillationThreshold; // r a
            const float resonance = loopGain / preset.resonanceFeedback;
            tap.filter.setPole(tuning.pole);
            tap.filter.setResonance(resonance);
            tap.makeUp = (1.0f + loopGain) / (1.0f + resonance * preset.resonanceInputGain);
            tap.filterGain = tap.makeUp * dbToGain(filterLevelDb(amount));
        }
        if (uses(tap, Module::Ring))
        {
            const float carrier = std::min(hz, c_ringMaxRatio * m_sampleRate);
            tap.increment = static_cast<double>(carrier) / static_cast<double>(m_sampleRate);
            m_carriers[t].setIncrement(tap.increment);
            m_carriers[t].setShape(0.5f * amount);
        }
        const float decay = c_combShortestDecay * std::pow(c_combLongestDecay / c_combShortestDecay, amount);
        const float combHz = std::min(hz, noteToFrequency(c_combHighestNote));
        for (size_t odd = 0; odd < 2; ++odd)
        {
            if (uses(tap, odd == 0 ? Module::Comb : Module::CombOdd))
            {
                tap.combs[odd].setFrequency(combHz);
                tap.combs[odd].setDecay(decay);
                tap.combGain[odd] = dbToGain(combLevelDb(amount, odd == 1));
            }
        }
    }

    /// Steps the pitch and Amount smoothers and follows them with the module coefficients while they move.
    void controlTick() noexcept
    {
        for (size_t t = 0; t < c_taps; ++t)
        {
            Tap& tap = m_tap[t];
            const float pitch = tap.pitch.next();
            const float amount = tap.amount.next();
            if (pitch != tap.appliedPitch || amount != tap.appliedAmount)
            {
                updateModule(t);
            }
        }
    }

    [[nodiscard]] float runModule(const size_t t, const Module module, const float x) noexcept
    {
        Tap& tap = m_tap[t];
        switch (module)
        {
            case Module::Filter:
                return tap.filterGain * tap.filter.process(x);
            case Module::Ring:
                return x * c_ringGain * m_carriers[t].process(tap.phase).equalRms;
            case Module::Comb:
                return softLimit(tap.combGain[0] * tap.combs[0].process(x));
            case Module::CombOdd:
                return softLimit(tap.combGain[1] * tap.combs[1].process(x));
            case Module::Off:
                break;
        }
        return x;
    }

    /// The module output of a tap, crossfaded from the previous module after a change.
    [[nodiscard]] float moduleSample(const size_t t, const float x) noexcept
    {
        Tap& tap = m_tap[t];
        float y = runModule(t, tap.module, x);
        if (tap.fadeLeft > 0)
        {
            const float old = runModule(t, tap.previous, x);
            const float k = static_cast<float>(tap.fadeLeft) / static_cast<float>(m_moduleFadeSamples);
            y += k * (old - y);
            if (--tap.fadeLeft == 0)
            {
                tap.previous = tap.module;
            }
        }
        if (uses(tap, Module::Ring))
        {
            tap.phase += tap.increment;
            tap.phase -= std::floor(tap.phase);
        }
        return y;
    }

    WaveTableBank m_bank{BasicWave::Sine, BasicWave::Square};
    std::array<BankCarrierSource, c_taps> m_carriers;
    std::unique_ptr<Line> m_line;
    std::array<Tap, c_taps> m_tap;
    OnePoleSmoother m_input;
    OnePoleSmoother m_feedback;
    OnePoleSmoother m_dry;
    OnePoleSmoother m_wet;
    float m_sampleRate{48000.0f};
    float m_tempo{c_defaultTempo};
    size_t m_fbTime{10};
    size_t m_moduleFadeSamples{480};
    size_t m_controlCountdown{0};
};

}
