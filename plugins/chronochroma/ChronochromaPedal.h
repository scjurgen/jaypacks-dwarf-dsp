#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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
 * a pan and a module (Filter, Ring, Comb, Comb Odd), played and tuned over MIDI; mono in, stereo out.
 *
 * Delay In off stops the input from being written (ramped like the gains): the feedback and the taps go on reading what
 * is in the line, so the repeats ring out, and the dry signal stays.
 *
 * Signal path: the line holds input level x in + feedback x the feedback head, clamped to [-1, 1] (a hard clamp: at
 * feedback 100 % with input the line clips instead of growing). The feedback head reads the line itself, so the
 * modules never feed back; at 100 % a repeat returns unchanged. Each tap runs its module on what it reads, mixes
 * module and plain tap by Color, and adds to the wet sum with its level and a constant-power pan (a tap whose level
 * has settled at 0 is skipped). Mix is a constant-power law between the input and the wet sum; at 0 the output is the
 * input bit for bit.
 *
 * Times: the tap times are consecutive, each counts from the tap before it (tap 1 from the input), so the taps are
 * always in order; the sum is rounded to the sample once, so a tap lands on the exact sample of its total. A silent
 * tap (level 0) keeps its time, so the taps after it never move. The tap values end at 1/1 (c_tapTimeCount): four of
 * them at the slowest tempo fill the line exactly, which holds the longest feedback time, 4/1 at 40 bpm. The feedback
 * time counts from the input. A change of a time or of the tempo crossfades every head that moves in 30 ms (linear; a
 * request during a fade waits, the newest wins), so the pitch never bends.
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
 * MIDI (midi(), any channel): notes set a tap's module pitch and level, never a time. A chord lasts from its first
 * note-on until all its notes are released; each note-on takes the next position (tap 1 to 4) in the order the notes
 * arrive, which is the order of their timestamps (the host delivers the events in time order, each at its frame), and a
 * fifth note is ignored with its note-off. Notes are told apart by channel and number, so an MPE controller can hold
 * the same note on several channels. Nothing changes at a note-on: at the note-off of a chord note, its tap gets the
 * note's pitch (below C1 raised by octaves; C4 = 60) and the velocity of its note-on as the level (linear, 127 is
 * 100 %), so an arpeggio released note by note tunes the taps one by one. At the first note-off of a chord the taps
 * without a note in it get level 0. Control changes CC 16 + 4 (tap - 1) + k act on Color (k = 0), Amount (1), Time
 * (2, c_tapTimeCount equal bins) and Pan (3, 64 the centre); a MIDI value holds until the port's setter is called
 * again, which the adapter does only when the port value changes. CC 120 (All Sound Off) fades the taps out in
 * c_soundOffFadeMs, then empties the line (MultiTapDelay::clear(), constant time) with the feedback in it, resets the
 * module states and forgets the chord; the settings stay. CC 123 (All Notes Off) is not used: the taps hold their
 * notes, there is nothing to release.
 * @see https://midi.org/summary-of-midi-1-0-messages (MIDI 1.0: note-on and note-off, control change, CC 120 and 123)
 * @see https://en.wikipedia.org/wiki/MIDI#MIDI_Polyphonic_Expression (MPE: each note on its own channel)
 *
 * Smoothing: input, Delay In, feedback, dry and wet, and per tap level, left and right gain and Color per sample (20
 * ms); the pitch (in semitones, a glide) and Amount every c_controlInterval samples (20 ms), the module coefficients
 * follow them only while they move. The control grid is the pedal's own sample count, so the output does not depend on
 * the host's block size. The constructor and setSampleRate() allocate (the line holds 4/1 at 40 bpm, 4.6 MB at 48 kHz);
 * process(), midi() and the setters are real-time safe. Setters take the plugin port values.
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
    static constexpr float c_soundOffFadeMs{5.0f};
    /// Tap time values: c_noteValues up to 1/1.
    static constexpr size_t c_tapTimeCount{17};
    static_assert(c_noteValues[c_tapTimeCount - 1].beats == 4.0, "the tap times end at 1/1");
    static_assert(c_taps * c_noteValues[c_tapTimeCount - 1].beats == c_longestNoteBeats,
                  "four of the longest tap times fill the line, which holds the longest feedback time");
    static constexpr uint8_t c_ccFirstTap{16};
    static constexpr uint8_t c_ccAllSoundOff{120};
    static constexpr int c_lowestNote{24}; // C1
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
    static constexpr std::array<float, c_taps> c_defaultTime{7.0f, 7.0f, 7.0f, 7.0f}; // 1/8 each, at 1/8 .. 1/2
    static constexpr std::array<float, c_taps> c_defaultLevel{80.0f, 65.0f, 50.0f, 0.0f};
    static constexpr std::array<float, c_taps> c_defaultPan{-50.0f, 50.0f, -25.0f, 25.0f};
    static constexpr float c_defaultModule{0.0f};
    static constexpr float c_defaultNote{9.0f};   // A
    static constexpr float c_defaultOctave{3.0f}; // 4
    static constexpr float c_defaultColor{100.0f};
    static constexpr float c_defaultAmount{50.0f};
    static constexpr float c_defaultDelayIn{1.0f};

    ChronochromaPedal()
        : m_carriers{{{m_bank, c_carrierRow}, {m_bank, c_carrierRow}, {m_bank, c_carrierRow}, {m_bank, c_carrierRow}}}
    {
        for (auto* smoother : {&m_input, &m_delayIn, &m_feedback, &m_dry, &m_wet})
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
        setDelayIn(c_defaultDelayIn);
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
        m_soundOffSamples = std::max<size_t>(1, static_cast<size_t>(c_soundOffFadeMs * 0.001f * sampleRate + 0.5f));
        for (auto* smoother : {&m_input, &m_delayIn, &m_feedback, &m_dry, &m_wet})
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

    /// 0 or 1: whether the input is written into the line.
    void setDelayIn(const float value) noexcept
    {
        m_delayIn.setTarget(value >= 0.5f ? 1.0f : 0.0f);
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

    /// Index into c_noteValues, up to c_tapTimeCount - 1 (1/1); the time after the tap before (tap 1: the input).
    void setTapTime(const size_t t, const float index) noexcept
    {
        m_tap[t].time = std::min(static_cast<size_t>(std::max(index, 0.0f) + 0.5f), c_tapTimeCount - 1);
        for (size_t head = t; head < c_taps; ++head)
        {
            updateHead(head);
        }
    }

    void setTapLevel(const size_t t, const float percent) noexcept
    {
        m_tap[t].level.setTarget(std::clamp(percent, 0.0f, 100.0f) * 0.01f);
    }

    void setTapPan(const size_t t, const float percent) noexcept
    {
        // the constant-power law of a mix: -1 all left, +1 all right
        m_tap[t].pan = std::clamp(percent, -100.0f, 100.0f) * 0.01f;
        const DryWet gains = constantPowerMix(m_tap[t].pan);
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

    /// Note and Octave from a MIDI note number; below C1 raised by octaves (MIDI's 127 is G9, within octave 9).
    void setTapMidiNote(const size_t t, int midiNote) noexcept
    {
        while (midiNote < c_lowestNote)
        {
            midiNote += 12;
        }
        m_tap[t].note = midiNote % 12;
        m_tap[t].octave = midiNote / 12 - 1;
        m_tap[t].pitch.setTarget(static_cast<float>(midiNote));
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

    /// A MIDI message from the host at its frame (msg has 3 readable bytes); see the class comment.
    void midi(const uint8_t* msg, const uint32_t size) noexcept
    {
        if (size < 3)
        {
            return;
        }
        const auto channel = static_cast<uint8_t>(msg[0] & 0x0Fu);
        const auto data1 = static_cast<uint8_t>(msg[1] & 0x7Fu);
        const auto data2 = static_cast<uint8_t>(msg[2] & 0x7Fu);
        switch (msg[0] & 0xF0u)
        {
            case 0x90u:
                if (data2 > 0)
                {
                    noteOn(channel, data1, data2);
                }
                else
                {
                    noteOff(channel, data1);
                }
                break;
            case 0x80u:
                noteOff(channel, data1);
                break;
            case 0xB0u:
                controlChange(data1, data2);
                break;
            default:
                break;
        }
    }

    /// Clears the line and the modules, snaps every smoother to its target and the heads to their delays.
    void reset() noexcept
    {
        m_soundOffLeft = 0;
        forgetChord();
        m_line->reset();
        for (size_t head = 0; head <= c_feedbackHead; ++head)
        {
            m_line->jumpDelay(head, headDelay(head));
        }
        for (auto* smoother : {&m_input, &m_delayIn, &m_feedback, &m_dry, &m_wet})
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
            float soundOff = 1.0f;
            if (m_soundOffLeft > 0)
            {
                soundOff = static_cast<float>(--m_soundOffLeft) / static_cast<float>(m_soundOffSamples);
                if (m_soundOffLeft == 0)
                {
                    clearSound();
                }
            }
            const float x = in[0][i];
            float wetLeft = 0.0f;
            float wetRight = 0.0f;
            for (size_t t = 0; t < c_taps; ++t)
            {
                Tap& tap = m_tap[t];
                if (tap.level.isSettled() && tap.level.getCurrent() == 0.0f)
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
            const float written = m_input.next() * m_delayIn.next() * x;
            m_line->write(std::clamp(written + fed, -1.0f, 1.0f));
            const float dry = m_dry.next();
            const float wet = m_wet.next() * soundOff;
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

    /// Delay of a head from the input: a tap's is the sum of its time and those of the taps before it.
    [[nodiscard]] size_t headDelay(const size_t head) const noexcept
    {
        if (head == c_feedbackHead)
        {
            return noteValueSamples(m_fbTime, static_cast<double>(m_tempo), static_cast<double>(m_sampleRate));
        }
        double beats = 0.0;
        for (size_t t = 0; t <= head; ++t)
        {
            beats += c_noteValues[m_tap[t].time].beats;
        }
        return static_cast<size_t>(beats * 60.0 / static_cast<double>(m_tempo) * static_cast<double>(m_sampleRate) +
                                   0.5);
    }

    /// A tap's settings as the pedal holds them: level, Color and Amount 0 .. 1, pan -1 .. 1, the pitch as a MIDI
    /// note (the targets, before smoothing).
    struct TapState
    {
        size_t time;
        float level;
        float pan;
        int midiNote;
        float color;
        float amount;
    };

    [[nodiscard]] TapState tapState(const size_t t) const noexcept
    {
        const Tap& tap = m_tap[t];
        return {tap.time,
                tap.level.getTarget(),
                tap.pan,
                pitchToMidiNote(tap.note, tap.octave),
                tap.color.getTarget(),
                tap.amount.getTarget()};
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

    /// Seconds after which a silent input and output leave nothing the output would show later
    /// (dsp/Analysis/SilenceGate.h): the longest delay of a tap or of the feedback head, as set by tempo and times,
    /// plus c_silenceMarginSeconds. The repeats are not in it: while they sound the output keeps the gate open.
    [[nodiscard]] float silenceTail() const noexcept
    {
        size_t longest = 0;
        for (size_t head = 0; head <= c_feedbackHead; ++head)
        {
            longest = std::max(longest, headDelay(head));
        }
        return static_cast<float>(longest) / m_sampleRate + c_silenceMarginSeconds;
    }

  private:
    static constexpr float c_silenceMarginSeconds{0.1f};
    using Line = MultiTapDelay<c_taps + 1>;
    static constexpr std::array<BasicWave, 3> c_carrierRow{BasicWave::Sine, BasicWave::Square, BasicWave::Square};
    static constexpr size_t c_filterPreset{findPoleMixingPreset("4 pole lp")};
    static_assert(c_filterPreset != c_poleMixingPresetNotFound, "the LP24 preset is in the pole-mixing table");

    struct Tap
    {
        size_t time{0};
        float pan{0.0f};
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

    /// A note of the chord: which key (channel and number), its note-on velocity, whether it is still held.
    struct ChordNote
    {
        uint8_t channel{0};
        uint8_t note{0};
        uint8_t velocity{0};
        bool held{false};
    };

    void updateHead(const size_t head) noexcept
    {
        if (!m_line)
        {
            return;
        }
        m_line->setDelay(head, headDelay(head));
    }

    void noteOn(const uint8_t channel, const uint8_t note, const uint8_t velocity) noexcept
    {
        if (m_chordSize == c_taps)
        {
            return;
        }
        m_chord[m_chordSize++] = {channel, note, velocity, true};
        ++m_chordHeld;
    }

    /// Tunes the tap of a held chord note (the earliest one if the key is held twice); ends the chord with its last.
    void noteOff(const uint8_t channel, const uint8_t note) noexcept
    {
        for (size_t t = 0; t < m_chordSize; ++t)
        {
            ChordNote& held = m_chord[t];
            if (!held.held || held.channel != channel || held.note != note)
            {
                continue;
            }
            held.held = false;
            setTapMidiNote(t, note);
            setTapLevel(t, static_cast<float>(held.velocity) * (100.0f / 127.0f));
            if (!m_chordReleased)
            {
                m_chordReleased = true;
                for (size_t silent = m_chordSize; silent < c_taps; ++silent)
                {
                    setTapLevel(silent, 0.0f);
                }
            }
            if (--m_chordHeld == 0)
            {
                forgetChord();
            }
            return;
        }
    }

    void forgetChord() noexcept
    {
        m_chordSize = 0;
        m_chordHeld = 0;
        m_chordReleased = false;
    }

    void controlChange(const uint8_t cc, const uint8_t value) noexcept
    {
        if (cc == c_ccAllSoundOff)
        {
            forgetChord();
            if (m_soundOffLeft == 0)
            {
                m_soundOffLeft = m_soundOffSamples;
            }
            return;
        }
        if (cc < c_ccFirstTap || cc >= c_ccFirstTap + 4 * c_taps)
        {
            return;
        }
        const size_t t = static_cast<size_t>(cc - c_ccFirstTap) / 4;
        const float v = static_cast<float>(value);
        switch ((cc - c_ccFirstTap) % 4)
        {
            case 0:
                setTapColor(t, v * (100.0f / 127.0f));
                break;
            case 1:
                setTapAmount(t, v * (100.0f / 127.0f));
                break;
            case 2:
                setTapTime(t, static_cast<float>(static_cast<size_t>(value) * c_tapTimeCount / 128));
                break;
            default:
                // 0 is all left, 64 the centre, 127 all right
                setTapPan(t, v < 64.0f ? (v - 64.0f) * (100.0f / 64.0f) : (v - 64.0f) * (100.0f / 63.0f));
                break;
        }
    }

    /// The end of All Sound Off: the line (and the feedback in it) and every module state cleared.
    void clearSound() noexcept
    {
        m_line->clear();
        for (auto& tap : m_tap)
        {
            tap.filter.reset();
            for (auto& comb : tap.combs)
            {
                comb.reset();
            }
            tap.phase = 0.0;
        }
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
    OnePoleSmoother m_delayIn;
    OnePoleSmoother m_feedback;
    OnePoleSmoother m_dry;
    OnePoleSmoother m_wet;
    float m_sampleRate{48000.0f};
    float m_tempo{c_defaultTempo};
    size_t m_fbTime{10};
    size_t m_moduleFadeSamples{480};
    size_t m_controlCountdown{0};
    size_t m_soundOffSamples{240};
    size_t m_soundOffLeft{0};
    std::array<ChordNote, c_taps> m_chord{};
    size_t m_chordSize{0};
    size_t m_chordHeld{0};
    bool m_chordReleased{false};
};

}
