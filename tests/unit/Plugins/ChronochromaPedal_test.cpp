#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "dsp/Analysis/ZeroCrossingFrequency.h"
#include "dsp/Numbers/NoteValue.h"
#include "dsp/Numbers/Random.h"
#include "plugins/chronochroma/ChronochromaPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.0f};
using Pedal = ChronochromaPedal;
using Module = ChronochromaPedal::Module;

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

Stereo run(Pedal& pedal, const std::vector<float>& input, const size_t blockSize = 128)
{
    Stereo out{std::vector<float>(input.size()), std::vector<float>(input.size())};
    for (size_t pos = 0; pos < input.size(); pos += blockSize)
    {
        const size_t n = std::min(blockSize, input.size() - pos);
        const float* in[1] = {input.data() + pos};
        float* outs[2] = {out.left.data() + pos, out.right.data() + pos};
        pedal.process(in, outs, n);
    }
    return out;
}

std::vector<float> noise(const size_t length, const uint64_t seed = 1, const float amplitude = 0.5f)
{
    Random random(seed);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

std::vector<float> impulse(const size_t length, const float height = 0.5f)
{
    std::vector<float> out(length, 0.0f);
    out[0] = height;
    return out;
}

std::vector<float> sine(const size_t length, const double hz, const float amplitude)
{
    std::vector<float> out(length);
    for (size_t n = 0; n < length; ++n)
    {
        out[n] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / c_fs));
    }
    return out;
}

/// Value of the tap time port (and of Fb Time) for a note value label: its index in c_noteValues.
float timeValue(const char* label)
{
    for (size_t i = 0; i < c_noteValueCount; ++i)
    {
        if (std::string(c_noteValues[i].label) == label)
        {
            return static_cast<float>(i);
        }
    }
    ADD_FAILURE() << label;
    return 0.0f;
}

/// Samples from the input to the end of a chain of note values (summed in beats, rounded once).
size_t chainSamples(const std::vector<const char*>& labels, const double bpm)
{
    double beats = 0.0;
    for (const char* label : labels)
    {
        beats += c_noteValues[static_cast<size_t>(timeValue(label))].beats;
    }
    return static_cast<size_t>(beats * 60.0 / bpm * static_cast<double>(c_fs) + 0.5);
}

/// A pedal with only tap 1 sounding (1/4, level 100, centre; the other taps at level 0), feedback 0, wet only;
/// settings applied before the reset.
std::unique_ptr<Pedal> oneTap(const Module module = Module::Off)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setMix(100.0f);
    pedal->setFeedback(0.0f);
    pedal->setT1Time(timeValue("1/4"));
    pedal->setT1Level(100.0f);
    pedal->setT1Pan(0.0f);
    pedal->setT1Module(static_cast<float>(module));
    pedal->setT2Level(0.0f);
    pedal->setT3Level(0.0f);
    pedal->setT4Level(0.0f);
    pedal->reset();
    return pedal;
}

/// A MIDI message at a frame of a run.
struct Event
{
    size_t frame;
    std::array<uint8_t, 3> bytes;
};

void send(Pedal& pedal, const std::array<uint8_t, 3>& bytes)
{
    pedal.midi(bytes.data(), 3);
}

std::array<uint8_t, 3> noteOn(const uint8_t channel, const uint8_t note, const uint8_t velocity)
{
    return {static_cast<uint8_t>(0x90u | channel), note, velocity};
}

std::array<uint8_t, 3> noteOff(const uint8_t channel, const uint8_t note)
{
    return {static_cast<uint8_t>(0x80u | channel), note, 64};
}

std::array<uint8_t, 3> cc(const uint8_t number, const uint8_t value, const uint8_t channel = 0)
{
    return {static_cast<uint8_t>(0xB0u | channel), number, value};
}

/// As run(), with the events applied at their frames, between the audio before and after them (as the adapter does).
Stereo runWithEvents(Pedal& pedal, const std::vector<float>& input, const std::vector<Event>& events,
                     const size_t blockSize = 128)
{
    Stereo out{std::vector<float>(input.size()), std::vector<float>(input.size())};
    size_t next = 0;
    for (size_t pos = 0; pos < input.size(); pos += blockSize)
    {
        const size_t end = std::min(pos + blockSize, input.size());
        size_t at = pos;
        while (at < end)
        {
            while (next < events.size() && events[next].frame <= at)
            {
                send(pedal, events[next++].bytes);
            }
            const size_t until = next < events.size() ? std::min(end, std::max(events[next].frame, at + 1)) : end;
            const float* in[1] = {input.data() + at};
            float* outs[2] = {out.left.data() + at, out.right.data() + at};
            pedal.process(in, outs, until - at);
            at = until;
        }
    }
    return out;
}

void expectSameTap(const Pedal::TapState& a, const Pedal::TapState& b, const size_t t)
{
    EXPECT_EQ(a.time, b.time) << "tap " << t + 1;
    EXPECT_EQ(a.level, b.level) << "tap " << t + 1;
    EXPECT_EQ(a.pan, b.pan) << "tap " << t + 1;
    EXPECT_EQ(a.midiNote, b.midiNote) << "tap " << t + 1;
    EXPECT_EQ(a.color, b.color) << "tap " << t + 1;
    EXPECT_EQ(a.amount, b.amount) << "tap " << t + 1;
}

double frequency(const std::vector<float>& x, const size_t from)
{
    ZeroCrossingFrequency counter(c_fs, 0.01f);
    for (size_t n = from; n < x.size(); ++n)
    {
        counter.add(x[n]);
    }
    return counter.frequency();
}

double rms(const std::vector<float>& x, const size_t from, const size_t to)
{
    double sum = 0.0;
    for (size_t n = from; n < to; ++n)
    {
        sum += static_cast<double>(x[n]) * static_cast<double>(x[n]);
    }
    return std::sqrt(sum / static_cast<double>(to - from));
}
}

TEST(ChronochromaPedal, Mix0IsTheInputBitForBit)
{
    Pedal pedal;
    pedal.setMix(0.0f);
    pedal.setFeedback(100.0f);
    pedal.setT1Module(static_cast<float>(Module::Comb));
    pedal.reset();
    const auto input = noise(96000);
    const auto out = run(pedal, input);
    EXPECT_EQ(out.left, input);
    EXPECT_EQ(out.right, input);
}

TEST(ChronochromaPedal, InputZeroIsSilentAndFeedbackZeroEndsAfterTheLongestTap)
{
    {
        Pedal pedal;
        pedal.setInput(0.0f);
        pedal.setMix(100.0f);
        pedal.reset();
        const auto out = run(pedal, noise(96000));
        // the dry gain at Mix 100 % is cos(pi / 2) in float, -4e-8
        for (size_t n = 0; n < out.left.size(); ++n)
        {
            ASSERT_LT(std::abs(out.left[n]), 1e-7f) << n;
            ASSERT_LT(std::abs(out.right[n]), 1e-7f) << n;
        }
    }
    {
        Pedal pedal;
        pedal.setFeedback(0.0f);
        pedal.setMix(100.0f);
        pedal.reset();
        const auto out = run(pedal, impulse(96000));
        const size_t longest = pedal.headDelay(2); // three 1/8 (tap 4 is at level 0)
        EXPECT_EQ(longest, 36000u);
        EXPECT_GT(std::abs(out.left[longest]), 0.1f);
        for (size_t n = longest + 1; n < out.left.size(); ++n)
        {
            ASSERT_EQ(out.left[n], 0.0f) << n;
            ASSERT_EQ(out.right[n], 0.0f) << n;
        }
    }
}

TEST(ChronochromaPedal, TheTapsArriveOnTheirNoteValuesAndTheTempoMovesThem)
{
    for (const float bpm : {40.0f, 120.0f, 300.0f})
    {
        Pedal pedal;
        pedal.setTempo(bpm);
        pedal.setFeedback(0.0f);
        pedal.setMix(100.0f);
        pedal.reset();
        const auto out = run(pedal, impulse(static_cast<size_t>(4.6 * c_fs)));
        for (size_t t = 0; t < 3; ++t)
        {
            // the defaults are 1/8 each, consecutive: tap t + 1 at (t + 1) / 8
            const size_t expected = chainSamples(std::vector<const char*>(t + 1, "1/8"), bpm);
            EXPECT_EQ(pedal.headDelay(t), expected) << bpm << " bpm, tap " << t + 1;
            // left gain of the tap: level x cos((pan + 1) pi / 4)
            const float left = Pedal::c_defaultLevel[t] * 0.01f *
                               std::cos(static_cast<float>(c_pi) * 0.25f * (Pedal::c_defaultPan[t] * 0.01f + 1.0f));
            EXPECT_NEAR(out.left[expected], 0.5f * left, 1e-6f) << bpm << " bpm, tap " << t + 1;
            EXPECT_LT(std::abs(out.left[expected - 1]), 1e-6f) << bpm << " bpm, tap " << t + 1;
        }
    }
}

TEST(ChronochromaPedal, FeedbackAt100PercentHoldsTheLevelAndTheClampHoldsTheLine)
{
    auto pedal = oneTap();
    pedal->setFeedback(100.0f);
    pedal->reset();
    const size_t beat = pedal->headDelay(0);
    const auto out = run(*pedal, impulse(41 * beat + 1));
    const float first = out.left[beat];
    EXPECT_GT(first, 0.3f);
    for (size_t k = 2; k <= 40; ++k)
    {
        ASSERT_EQ(out.left[k * beat], first) << "repeat " << k;
    }

    // a sine that keeps coming in at 100 %: the line clips at 1, the tap (level 1, centre) at 1 / sqrt(2)
    auto clamped = oneTap();
    clamped->setFeedback(100.0f);
    clamped->reset();
    const auto loud = run(*clamped, sine(10 * beat, 220.0, 0.5f));
    float largest = 0.0f;
    for (const float y : loud.left)
    {
        largest = std::max(largest, std::abs(y));
    }
    std::printf("[ clamp    ] feedback 100 %%, a sine of 0.5 for 10 beats: largest output %.6f\n",
                static_cast<double>(largest));
    EXPECT_LE(largest, 0.70711f);
    EXPECT_GT(largest, 0.70f);
}

TEST(ChronochromaPedal, PanAndLevelAreConstantPowerPerTap)
{
    for (const float pan : {-100.0f, -50.0f, 0.0f, 50.0f, 100.0f})
    {
        auto pedal = oneTap();
        pedal->setT1Pan(pan);
        pedal->setT1Level(50.0f);
        pedal->reset();
        const size_t beat = pedal->headDelay(0);
        const auto out = run(*pedal, impulse(beat + 1, 1.0f));
        const float l = out.left[beat];
        const float r = out.right[beat];
        EXPECT_NEAR(l * l + r * r, 0.25f, 1e-5f) << pan;
        if (pan == -100.0f)
        {
            EXPECT_LT(std::abs(r), 1e-6f);
        }
        if (pan == 100.0f)
        {
            EXPECT_LT(std::abs(l), 1e-6f);
        }
    }
}

TEST(ChronochromaPedal, ANoteAndOctaveGiveTheRingCarrierItsFrequency)
{
    // a constant input of 1 through Ring at Amount 0 (a sine) makes the tap output the carrier itself
    for (const auto& [note, octave, hz] : {std::tuple<float, float, double>{9.0f, 3.0f, 440.0},
                                           {0.0f, 4.0f, 523.2511},
                                           {9.0f, 0.0f, 55.0},
                                           {11.0f, 8.0f, 15804.27}})
    {
        auto pedal = oneTap(Module::Ring);
        pedal->setT1Note(note);
        pedal->setT1Octave(octave);
        pedal->setT1Amount(0.0f);
        pedal->reset();
        const auto out = run(*pedal, std::vector<float>(96000, 1.0f));
        const double measured = frequency(out.left, 48000);
        EXPECT_NEAR(measured / hz, 1.0, 1e-3) << note << " " << octave;
    }
}

TEST(ChronochromaPedal, ACombIsTunedToItsNoteAndCappedAtC8)
{
    auto pedal = oneTap(Module::Comb);
    pedal->setT1Note(9.0f);
    pedal->setT1Octave(2.0f); // A3
    pedal->reset();
    EXPECT_NEAR(pedal->comb(0, false).frequency(), 220.0f, 1e-3f);
    pedal->setT1Module(static_cast<float>(Module::CombOdd));
    pedal->setT1Octave(8.0f); // A9 plays C8
    pedal->reset();
    EXPECT_NEAR(pedal->comb(0, true).frequency(), noteToFrequency(108.0f), 1e-2f);
    EXPECT_TRUE(pedal->comb(0, true).negative());
}

TEST(ChronochromaPedal, TheFilterPassbandFollowsItsLevelCurve)
{
    // a 20 Hz sine through the Filter tuned to A4: the make-up holds the passband at 0 dB, the level curve moves it
    const auto input = sine(96000, 20.0, 0.25f);
    auto plain = oneTap();
    const double reference = rms(run(*plain, input).left, 48000, 96000);
    for (const float amount : {0.0f, 30.0f, 50.0f, 85.0f, 95.0f})
    {
        auto pedal = oneTap(Module::Filter);
        pedal->setT1Amount(amount);
        pedal->reset();
        const double level = toDb(rms(run(*pedal, input).left, 48000, 96000) / reference);
        const double curve = static_cast<double>(Pedal::filterLevelDb(0.01f * amount));
        std::printf(
            "[ filter   ] Amount %3.0f %%: make-up %+.2f dB, curve %+.2f dB, 20 Hz against the plain tap %+.3f dB\n",
            static_cast<double>(amount), toDb(static_cast<double>(pedal->filterMakeUp(0))), curve, level);
        EXPECT_NEAR(level, curve, 0.15) << amount;
        EXPECT_NEAR(toDb(static_cast<double>(pedal->filterGain(0) / pedal->filterMakeUp(0))), curve, 1e-4) << amount;
    }
}

TEST(ChronochromaPedal, TheLevelCurvesHaveTheirShape)
{
    // flat to 30 %, then the power law; Comb Odd 2 dB above the Comb
    EXPECT_FLOAT_EQ(Pedal::combLevelDb(0.0f, false), 3.0f);
    EXPECT_FLOAT_EQ(Pedal::combLevelDb(0.3f, false), 3.0f);
    EXPECT_NEAR(Pedal::combLevelDb(0.5f, false), 3.0f + 11.0f * std::pow(2.0f / 7.0f, 1.5f), 1e-5f);
    EXPECT_FLOAT_EQ(Pedal::combLevelDb(1.0f, false), 14.0f);
    EXPECT_FLOAT_EQ(Pedal::combLevelDb(1.0f, true), 16.0f);
    EXPECT_FLOAT_EQ(Pedal::filterLevelDb(0.3f), 0.0f);
    EXPECT_NEAR(Pedal::filterLevelDb(0.65f), -13.0f * 0.25f, 1e-5f);
    EXPECT_FLOAT_EQ(Pedal::filterLevelDb(1.0f), -13.0f);
    for (int a = 1; a <= 100; ++a)
    {
        const float amount = 0.01f * static_cast<float>(a);
        EXPECT_GE(Pedal::combLevelDb(amount, false), Pedal::combLevelDb(amount - 0.01f, false));
        EXPECT_LE(Pedal::filterLevelDb(amount), Pedal::filterLevelDb(amount - 0.01f));
    }
}

TEST(ChronochromaPedal, TheSoftLimiterIsTransparentBelowItsThresholdAndNeverReachesFullScale)
{
    for (float x = -0.5f; x <= 0.5f; x += 0.01f)
    {
        ASSERT_EQ(Pedal::softLimit(x), x) << x;
    }
    float previous = Pedal::softLimit(0.5f);
    for (float x = 0.501f; x < 100.0f; x *= 1.01f)
    {
        const float y = Pedal::softLimit(x);
        ASSERT_GE(y, previous) << x;
        ASSERT_LE(y, 1.0f) << x;
        ASSERT_EQ(Pedal::softLimit(-x), -y) << x;
        previous = y;
    }
    // the knee starts with slope 1 (no kink at the threshold)
    EXPECT_NEAR((Pedal::softLimit(0.5001f) - Pedal::softLimit(0.5f)) / 0.0001f, 1.0f, 1e-2f);
    EXPECT_NEAR(Pedal::softLimit(1.0f), 0.5f + 0.5f * std::tanh(1.0f), 1e-6f);
}

TEST(ChronochromaPedal, TheCombTapIsTheCombTimesItsLevelThroughTheLimiter)
{
    // tap 1 hard left (gain 1) reads the input 1/4 late; its output must be the bare comb with the pedal's settings,
    // times the level curve, through the soft limiter
    const auto input = noise(60000, 7, 0.3f);
    for (const bool odd : {false, true})
    {
        for (const float amount : {0.0f, 50.0f, 100.0f})
        {
            auto pedal = oneTap(odd ? Module::CombOdd : Module::Comb);
            pedal->setT1Pan(-100.0f);
            pedal->setT1Note(9.0f);
            pedal->setT1Octave(2.0f); // A3
            pedal->setT1Amount(amount);
            pedal->reset();
            const float gain = pedal->combGain(0, odd);
            EXPECT_NEAR(toDb(static_cast<double>(gain)), Pedal::combLevelDb(0.01f * amount, odd), 1e-4);
            TunedComb<Pedal::c_combCapacity> comb(c_fs);
            comb.setNegative(odd);
            comb.setFrequency(220.0f);
            comb.setDecay(Pedal::c_combShortestDecay *
                          std::pow(Pedal::c_combLongestDecay / Pedal::c_combShortestDecay, 0.01f * amount));
            const size_t delay = pedal->headDelay(0);
            const auto out = run(*pedal, input);
            float worst = 0.0f;
            for (size_t n = 0; n < input.size(); ++n)
            {
                const float expected = Pedal::softLimit(gain * comb.process(n >= delay ? input[n - delay] : 0.0f));
                worst = std::max(worst, std::abs(out.left[n] - expected));
            }
            EXPECT_LT(worst, 1e-5f) << "odd " << odd << ", Amount " << amount;
        }
    }
}

TEST(ChronochromaPedal, ColorZeroIsThePlainTapForEveryModule)
{
    const auto input = noise(60000);
    const auto reference = run(*oneTap(), input);
    for (const Module module : {Module::Filter, Module::Ring, Module::Comb, Module::CombOdd})
    {
        auto pedal = oneTap(module);
        pedal->setT1Mix(0.0f);
        pedal->reset();
        const auto out = run(*pedal, input);
        double worst = 0.0;
        for (size_t n = 0; n < out.left.size(); ++n)
        {
            worst = std::max(worst, static_cast<double>(std::abs(out.left[n] - reference.left[n])));
        }
        EXPECT_LT(worst, 1e-6) << static_cast<int>(module);
        pedal->setT1Mix(100.0f);
        pedal->reset();
        EXPECT_NE(run(*pedal, input).left, reference.left) << static_cast<int>(module);
    }
}

TEST(ChronochromaPedal, AModuleChangeCrossfadesWithoutAStep)
{
    // a sine through tap 1; the module switches from Off to Ring (a sine carrier) while it plays
    const auto input = sine(72000, 220.0, 0.5f);
    auto pedal = oneTap();
    pedal->setT1Note(9.0f);
    pedal->setT1Octave(1.0f); // A2, 110 Hz
    pedal->setT1Amount(0.0f);
    pedal->reset();
    const size_t change = 36000;
    Stereo out{std::vector<float>(input.size()), std::vector<float>(input.size())};
    for (size_t pos = 0; pos < input.size(); pos += 128)
    {
        if (pos == change)
        {
            pedal->setT1Module(static_cast<float>(Module::Ring));
        }
        const float* in[1] = {input.data() + pos};
        float* outs[2] = {out.left.data() + pos, out.right.data() + pos};
        pedal->process(in, outs, std::min<size_t>(128, input.size() - pos));
    }
    float steady = 0.0f;
    float around = 0.0f;
    for (size_t n = 30000; n < 70000; ++n)
    {
        const float step = std::abs(out.left[n] - out.left[n - 1]);
        (n >= change && n < change + 960 ? around : steady) =
            std::max(n >= change && n < change + 960 ? around : steady, step);
    }
    std::printf("[ module   ] Off -> Ring: largest step %.5f around the change, %.5f otherwise\n",
                static_cast<double>(around), static_cast<double>(steady));
    EXPECT_LT(around, 1.2f * steady);
}

TEST(ChronochromaPedal, TheTapTimesAreConsecutiveAndLandOnTheirExactSamples)
{
    const std::vector<const char*> times{"1/8 D", "1/16 T", "1/4 T", "1/1"};
    for (const float bpm : {40.0f, 120.0f, 300.0f})
    {
        Pedal pedal;
        pedal.setTempo(bpm);
        pedal.setFeedback(0.0f);
        pedal.setMix(100.0f);
        pedal.setT1Time(timeValue(times[0]));
        pedal.setT2Time(timeValue(times[1]));
        pedal.setT3Time(timeValue(times[2]));
        pedal.setT4Time(timeValue(times[3]));
        for (size_t t = 0; t < Pedal::c_taps; ++t)
        {
            pedal.setTapLevel(t, 100.0f);
            pedal.setTapPan(t, -100.0f);
        }
        pedal.reset();
        const size_t last = chainSamples(times, bpm);
        const auto out = run(pedal, impulse(last + 1));
        for (size_t t = 0; t < Pedal::c_taps; ++t)
        {
            const size_t expected =
                chainSamples(std::vector<const char*>(times.begin(), times.begin() + static_cast<long>(t) + 1), bpm);
            EXPECT_EQ(pedal.headDelay(t), expected) << bpm << " bpm, tap " << t + 1;
            EXPECT_NEAR(out.left[expected], 0.5f, 1e-6f) << bpm << " bpm, tap " << t + 1;
            EXPECT_LT(std::abs(out.left[expected - 1]), 1e-6f) << bpm << " bpm, tap " << t + 1;
        }
    }
}

TEST(ChronochromaPedal, FourWholeNotesAt40BpmFillTheLineExactly)
{
    Pedal pedal;
    pedal.setTempo(40.0f);
    pedal.setFeedback(0.0f);
    pedal.setMix(100.0f);
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        pedal.setTapTime(t, static_cast<float>(Pedal::c_tapTimeCount - 1)); // 1/1, the longest tap value
        pedal.setTapLevel(t, t == 3 ? 100.0f : 0.0f);
        pedal.setTapPan(t, -100.0f);
    }
    // a value past the list is clamped to 1/1
    pedal.setT4Time(30.0f);
    pedal.reset();
    EXPECT_EQ(pedal.tapState(3).time, Pedal::c_tapTimeCount - 1);
    EXPECT_EQ(pedal.headDelay(3), 1152000u); // 24 s at 48 kHz, the line's length (4/1 at 40 bpm)
    EXPECT_EQ(pedal.headDelay(3), noteValueSamples(c_noteValueCount - 1, 40.0, c_fs));
    const auto out = run(pedal, impulse(1152001), 4096);
    EXPECT_NEAR(out.left[1152000], 0.5f, 1e-6f);
    EXPECT_EQ(out.left[1151999], 0.0f);
}

TEST(ChronochromaPedal, ASilentTapKeepsTheTapsAfterItInPlaceAndAnEarlierTapMovesThem)
{
    Pedal pedal;
    pedal.setFeedback(0.0f);
    pedal.setMix(100.0f);
    pedal.setT2Level(0.0f);
    pedal.setT3Pan(-100.0f);
    pedal.reset();
    const size_t second = pedal.headDelay(1);
    const size_t third = pedal.headDelay(2);
    EXPECT_EQ(third, chainSamples({"1/8", "1/8", "1/8"}, 120.0));
    const auto out = run(pedal, impulse(third + 1));
    EXPECT_EQ(out.left[second], 0.0f);
    EXPECT_EQ(out.right[second], 0.0f);
    EXPECT_NEAR(out.left[third], 0.5f * 0.5f, 1e-6f); // level 50 %, hard left

    // tap 1 one step longer (1/8 -> 1/4 T): every tap after it moves by the same amount, the feedback head does not
    const size_t feedback = pedal.headDelay(Pedal::c_feedbackHead);
    std::array<size_t, Pedal::c_taps> before{};
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        before[t] = pedal.headDelay(t);
    }
    pedal.setT1Time(timeValue("1/4 T"));
    const size_t shift = chainSamples({"1/4 T"}, 120.0) - chainSamples({"1/8"}, 120.0);
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        EXPECT_EQ(pedal.headDelay(t), before[t] + shift) << "tap " << t + 1;
    }
    EXPECT_EQ(pedal.headDelay(Pedal::c_feedbackHead), feedback);
}

TEST(ChronochromaPedal, ANoteTunesItsTapAtItsNoteOffInTheOrderTheNotesArrived)
{
    // the arpeggio C3, C4, G3, G4: positions 1 to 4 by arrival, each tap set only when its note is released
    Pedal pedal;
    std::array<Pedal::TapState, Pedal::c_taps> before{};
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        before[t] = pedal.tapState(t);
    }
    const std::array<uint8_t, 4> notes{48, 60, 55, 67};
    const std::array<uint8_t, 4> velocities{127, 100, 64, 1};
    for (size_t k = 0; k < notes.size(); ++k)
    {
        send(pedal, noteOn(0, notes[k], velocities[k]));
    }
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        expectSameTap(pedal.tapState(t), before[t], t);
    }
    // release order C4, G4, C3, G3; a note-on with velocity 0 is a note-off too
    const std::array<size_t, 4> releases{1, 3, 0, 2};
    for (size_t r = 0; r < releases.size(); ++r)
    {
        const size_t t = releases[r];
        if (r == 3)
        {
            send(pedal, noteOn(0, notes[t], 0));
        }
        else
        {
            send(pedal, noteOff(0, notes[t]));
        }
        EXPECT_EQ(pedal.tapState(t).midiNote, notes[t]) << "release " << r;
        EXPECT_FLOAT_EQ(pedal.tapState(t).level, static_cast<float>(velocities[t]) / 127.0f) << "release " << r;
        for (size_t later = r + 1; later < releases.size(); ++later)
        {
            EXPECT_EQ(pedal.tapState(releases[later]).midiNote, before[releases[later]].midiNote) << r;
            EXPECT_EQ(pedal.tapState(releases[later]).level, before[releases[later]].level) << r;
        }
    }
    // the chord is over: the next note is tap 1 again
    send(pedal, noteOn(0, 62, 127));
    send(pedal, noteOff(0, 62));
    EXPECT_EQ(pedal.tapState(0).midiNote, 62);
}

TEST(ChronochromaPedal, TheTapsWithoutANoteGoSilentAtTheFirstNoteOffAndANoteCanJoinTheChord)
{
    Pedal pedal;
    send(pedal, noteOn(0, 60, 127));
    send(pedal, noteOn(0, 64, 127));
    EXPECT_GT(pedal.tapState(2).level, 0.0f);
    send(pedal, noteOff(0, 64));
    EXPECT_EQ(pedal.tapState(1).midiNote, 64);
    EXPECT_EQ(pedal.tapState(2).level, 0.0f);
    EXPECT_EQ(pedal.tapState(3).level, 0.0f);
    EXPECT_EQ(pedal.tapState(0).level, Pedal::c_defaultLevel[0] * 0.01f); // C4 still held
    // E4 is released, C4 still held: G4 joins the chord at position 3 and sets tap 3 when released
    send(pedal, noteOn(0, 67, 64));
    send(pedal, noteOff(0, 67));
    EXPECT_EQ(pedal.tapState(2).midiNote, 67);
    EXPECT_FLOAT_EQ(pedal.tapState(2).level, 64.0f / 127.0f);
    EXPECT_EQ(pedal.tapState(3).level, 0.0f);
    send(pedal, noteOff(0, 60));
    EXPECT_EQ(pedal.tapState(0).midiNote, 60);
}

TEST(ChronochromaPedal, AFifthNoteIsIgnoredWithItsNoteOff)
{
    Pedal pedal;
    for (const uint8_t note : {60, 62, 64, 65, 67})
    {
        send(pedal, noteOn(0, note, 100));
    }
    std::array<Pedal::TapState, Pedal::c_taps> before{};
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        before[t] = pedal.tapState(t);
    }
    send(pedal, noteOff(0, 67));
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        expectSameTap(pedal.tapState(t), before[t], t);
    }
    send(pedal, noteOff(0, 65));
    EXPECT_EQ(pedal.tapState(3).midiNote, 65);
}

TEST(ChronochromaPedal, MpeNotesOnSeveralChannelsAreSeparateVoices)
{
    // the same note on channels 2 and 3 takes two taps; its note-off on channel 4 is not one of them
    Pedal pedal;
    const int initial = pedal.tapState(0).midiNote;
    send(pedal, noteOn(1, 60, 127));
    send(pedal, noteOn(2, 60, 32));
    send(pedal, noteOff(3, 60));
    EXPECT_EQ(pedal.tapState(0).midiNote, initial);
    EXPECT_EQ(pedal.tapState(1).midiNote, initial);
    send(pedal, noteOff(2, 60));
    EXPECT_EQ(pedal.tapState(1).midiNote, 60);
    EXPECT_FLOAT_EQ(pedal.tapState(1).level, 32.0f / 127.0f);
    EXPECT_EQ(pedal.tapState(0).midiNote, initial); // still held on channel 2
    send(pedal, noteOff(1, 60));
    EXPECT_EQ(pedal.tapState(0).midiNote, 60);
    EXPECT_FLOAT_EQ(pedal.tapState(0).level, 1.0f);
}

TEST(ChronochromaPedal, NotesBelowC1AreRaisedByOctaves)
{
    for (const auto& [played, tuned] : {std::pair<uint8_t, int>{0, 24}, {5, 29}, {23, 35}, {24, 24}, {127, 127}})
    {
        Pedal pedal;
        send(pedal, noteOn(0, played, 100));
        send(pedal, noteOff(0, played));
        EXPECT_EQ(pedal.tapState(0).midiNote, tuned) << static_cast<int>(played);
    }
    // the Note and Octave ports go on from the MIDI pitch: Octave 5 (index 4) keeps F
    Pedal pedal;
    send(pedal, noteOn(0, 29, 100));
    send(pedal, noteOff(0, 29));
    pedal.setT1Octave(4.0f);
    EXPECT_EQ(pedal.tapState(0).midiNote, pitchToMidiNote(5, 5));
}

TEST(ChronochromaPedal, TheControlChangesScaleToTheirControlsOnAnyChannel)
{
    Pedal pedal;
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        const auto base = static_cast<uint8_t>(16 + 4 * t);
        const auto channel = static_cast<uint8_t>(t * 5); // channels 1, 6, 11, 16
        send(pedal, cc(base, 0, channel));
        send(pedal, cc(static_cast<uint8_t>(base + 1), 127, channel));
        send(pedal, cc(static_cast<uint8_t>(base + 3), 0, channel));
        EXPECT_EQ(pedal.tapState(t).color, 0.0f) << t;
        EXPECT_FLOAT_EQ(pedal.tapState(t).amount, 1.0f) << t;
        EXPECT_EQ(pedal.tapState(t).pan, -1.0f) << t;
        send(pedal, cc(base, 127, channel));
        send(pedal, cc(static_cast<uint8_t>(base + 1), 64, channel));
        send(pedal, cc(static_cast<uint8_t>(base + 3), 64, channel));
        EXPECT_FLOAT_EQ(pedal.tapState(t).color, 1.0f) << t;
        EXPECT_NEAR(pedal.tapState(t).amount, 64.0f / 127.0f, 1e-6f) << t;
        EXPECT_EQ(pedal.tapState(t).pan, 0.0f) << t;
        send(pedal, cc(static_cast<uint8_t>(base + 3), 127, channel));
        EXPECT_FLOAT_EQ(pedal.tapState(t).pan, 1.0f) << t;
    }
    // Time: 128 values in c_tapTimeCount bins, in order, every bin reached, 127 the longest
    std::vector<size_t> hits(Pedal::c_tapTimeCount, 0);
    size_t previous = 0;
    for (int value = 0; value < 128; ++value)
    {
        send(pedal, cc(18, static_cast<uint8_t>(value)));
        const size_t time = pedal.tapState(0).time;
        ASSERT_GE(time, previous) << value;
        ASSERT_EQ(time, static_cast<size_t>(value) * Pedal::c_tapTimeCount / 128) << value;
        ++hits[time];
        previous = time;
    }
    EXPECT_EQ(previous, Pedal::c_tapTimeCount - 1);
    for (size_t bin = 0; bin < hits.size(); ++bin)
    {
        EXPECT_GE(hits[bin], 7u) << bin;
        EXPECT_LE(hits[bin], 8u) << bin;
    }
    // the neighbours of the range and All Notes Off change nothing
    std::array<Pedal::TapState, Pedal::c_taps> before{};
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        before[t] = pedal.tapState(t);
    }
    for (const uint8_t number : {15, 32, 123})
    {
        send(pedal, cc(number, 99));
    }
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        expectSameTap(pedal.tapState(t), before[t], t);
    }
}

TEST(ChronochromaPedal, AKnobOverridesAMidiValueAndTheOtherWayRound)
{
    Pedal pedal;
    send(pedal, cc(17, 127));
    EXPECT_FLOAT_EQ(pedal.tapState(0).amount, 1.0f);
    pedal.setT1Amount(25.0f);
    EXPECT_FLOAT_EQ(pedal.tapState(0).amount, 0.25f);
    send(pedal, cc(17, 0));
    EXPECT_EQ(pedal.tapState(0).amount, 0.0f);
    send(pedal, noteOn(0, 50, 127));
    send(pedal, noteOff(0, 50));
    EXPECT_FLOAT_EQ(pedal.tapState(0).level, 1.0f);
    pedal.setT1Level(30.0f);
    EXPECT_FLOAT_EQ(pedal.tapState(0).level, 0.3f);
    pedal.setT1Note(0.0f);
    EXPECT_EQ(pedal.tapState(0).midiNote, 48); // C of the octave MIDI set (3)
}

TEST(ChronochromaPedal, AllSoundOffFadesTheEchoesOutAndClearsTheLineAndTheModules)
{
    // a sine on A3 into a comb on A3 that rings for 10 s, with feedback 80 %; the input stops at 1 s, All Sound Off
    // arrives at 1.5 s in the middle of a block
    const size_t stop = 48000;
    const size_t off = 72000 + 37;
    std::vector<float> input = sine(240000, 220.0, 0.25f);
    std::fill(input.begin() + stop, input.end(), 0.0f);
    const auto make = []
    {
        auto pedal = oneTap(Module::Comb);
        pedal->setT1Note(9.0f);
        pedal->setT1Octave(2.0f);
        pedal->setT1Amount(100.0f);
        pedal->setFeedback(80.0f);
        pedal->reset();
        return pedal;
    };
    auto ringing = make();
    const auto reference = run(*ringing, input);
    EXPECT_GT(rms(reference.left, 200000, 240000), 0.01) << "nothing to silence";

    auto pedal = make();
    std::array<Pedal::TapState, Pedal::c_taps> before{};
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        before[t] = pedal->tapState(t);
    }
    send(*pedal, noteOn(0, 40, 100)); // a chord in progress is forgotten
    const auto out = runWithEvents(*pedal, input, {{off, cc(120, 0, 9)}});
    send(*pedal, noteOff(0, 40));
    const size_t fade = static_cast<size_t>(Pedal::c_soundOffFadeMs * 0.001f * c_fs + 0.5f);
    for (size_t n = 0; n < off; ++n)
    {
        ASSERT_EQ(out.left[n], reference.left[n]) << n;
    }
    for (size_t n = off + fade; n < out.left.size(); ++n)
    {
        ASSERT_EQ(out.left[n], 0.0f) << n;
        ASSERT_EQ(out.right[n], 0.0f) << n;
    }
    float steady = 0.0f;
    for (size_t n = off - 4800; n < off; ++n)
    {
        steady = std::max(steady, std::abs(out.left[n] - out.left[n - 1]));
    }
    float around = 0.0f;
    for (size_t n = off; n < off + fade + 1; ++n)
    {
        around = std::max(around, std::abs(out.left[n] - out.left[n - 1]));
    }
    std::printf("[ sound off] largest step %.5f in the fade, %.5f before it\n", static_cast<double>(around),
                static_cast<double>(steady));
    EXPECT_LT(around, 1.2f * steady);
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        expectSameTap(pedal->tapState(t), before[t], t);
    }

    // it plays again as a new pedal does: the same notes through it and through a fresh one
    const auto notes = sine(96000, 220.0, 0.25f);
    const auto again = run(*pedal, notes);
    const auto fresh = run(*make(), notes);
    float worst = 0.0f;
    for (size_t n = 0; n < notes.size(); ++n)
    {
        worst = std::max(worst, std::abs(again.left[n] - fresh.left[n]));
    }
    EXPECT_LT(worst, 1e-6f);
    EXPECT_GT(rms(again.left, 48000, 96000), 0.01);
}


TEST(ChronochromaPedal, SilenceTailIsTheLongestDelay)
{
    // all four taps at 1/1 at 120 bpm: 4 x 4 beats = 8 s to the last tap, the feedback head at its default; plus 100 ms
    Pedal pedal;
    pedal.setSampleRate(48000.0f);
    pedal.setTempo(120.0f);
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        pedal.setTapTime(t, static_cast<float>(Pedal::c_tapTimeCount - 1));
    }
    EXPECT_NEAR(pedal.silenceTail(), 8.1f, 1.0e-3f);
    pedal.setTempo(40.0f);
    EXPECT_NEAR(pedal.silenceTail(), 24.1f, 1.0e-3f) << "the line's longest time, 4/1 at 40 bpm";
    for (size_t t = 0; t < Pedal::c_taps; ++t)
    {
        pedal.setTapTime(t, 0.0f);
    }
    pedal.setFbTime(static_cast<float>(c_noteValueCount - 1));
    const float shortTaps = pedal.silenceTail();
    pedal.setFbTime(0.0f);
    EXPECT_LT(pedal.silenceTail(), shortTaps) << "the feedback head counts too";
}

TEST(ChronochromaPedal, DelayInOffLetsTheRepeatsRingOutAndTakesNothingNew)
{
    constexpr size_t length{96000};
    constexpr size_t switched{12000};
    constexpr size_t second{48000}; // the 20 ms ramp has long reached 0
    const auto burst = noise(2400, 3, 0.3f);
    std::vector<float> first(length, 0.0f);
    std::copy(burst.begin(), burst.end(), first.begin());
    auto both = first;
    std::copy(burst.begin(), burst.end(), both.begin() + second);
    const auto setUp = [](Pedal& pedal)
    {
        pedal.setMix(100.0f);
        pedal.setFeedback(60.0f);
        pedal.reset();
    };
    auto reference = std::make_unique<Pedal>();
    setUp(*reference);
    const auto expected = run(*reference, first);

    auto pedal = std::make_unique<Pedal>();
    setUp(*pedal);
    const auto head = run(*pedal, {both.begin(), both.begin() + switched});
    pedal->setDelayIn(0.0f);
    const auto tail = run(*pedal, {both.begin() + switched, both.end()});
    auto left = head.left;
    left.insert(left.end(), tail.left.begin(), tail.left.end());
    // at Mix 100 the dry gain is cos(pi / 2) in float, about -4e-8, so the second burst shows at that level
    float peak = 0.0f;
    for (size_t i = 0; i < length; ++i)
    {
        ASSERT_NEAR(left[i], expected.left[i], 1e-6f) << i;
        peak = i >= second ? std::max(peak, std::abs(left[i])) : peak;
    }
    EXPECT_GT(peak, 1e-3f) << "the repeats of the first burst are still there";
}

TEST(ChronochromaPedal, DelayInOffLeavesTheDrySignal)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setMix(0.0f);
    pedal->setDelayIn(0.0f);
    pedal->reset();
    const auto input = noise(4800);
    EXPECT_EQ(run(*pedal, input).left, input);
}

}
