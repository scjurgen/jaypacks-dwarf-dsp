#include <algorithm>
#include <cmath>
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

/// Value of the tap time port for a note value label.
float timeValue(const char* label)
{
    for (size_t i = 0; i < c_noteValueCount; ++i)
    {
        if (std::string(c_noteValues[i].label) == label)
        {
            return static_cast<float>(i + 1);
        }
    }
    ADD_FAILURE() << label;
    return 0.0f;
}

/// A pedal with only tap 1 on (1/4, level 100, centre), feedback 0, wet only; settings applied before the reset.
std::unique_ptr<Pedal> oneTap(const Module module = Module::Off)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setMix(100.0f);
    pedal->setFeedback(0.0f);
    pedal->setT1Time(timeValue("1/4"));
    pedal->setT1Level(100.0f);
    pedal->setT1Pan(0.0f);
    pedal->setT1Module(static_cast<float>(module));
    pedal->setT2Time(0.0f);
    pedal->setT3Time(0.0f);
    pedal->setT4Time(0.0f);
    pedal->reset();
    return pedal;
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
        const size_t longest = pedal.headDelay(2); // 1/4 D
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
            const size_t expected = noteValueSamples(static_cast<size_t>(Pedal::c_defaultTime[t]) - 1, bpm, c_fs);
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

TEST(ChronochromaPedal, TheFilterMakeUpKeepsThePassbandAtEveryAmount)
{
    // a 20 Hz sine through the Filter tuned to A4: the passband, against the plain tap
    const auto input = sine(96000, 20.0, 0.25f);
    auto plain = oneTap();
    const double reference = rms(run(*plain, input).left, 48000, 96000);
    for (const float amount : {0.0f, 50.0f, 85.0f, 95.0f})
    {
        auto pedal = oneTap(Module::Filter);
        pedal->setT1Amount(amount);
        pedal->reset();
        const double level = toDb(rms(run(*pedal, input).left, 48000, 96000) / reference);
        std::printf("[ make-up  ] Amount %3.0f %%: make-up %+.2f dB, 20 Hz against the plain tap %+.3f dB\n",
                    static_cast<double>(amount), toDb(static_cast<double>(pedal->filterMakeUp(0))), level);
        EXPECT_NEAR(level, 0.0, 0.15) << amount;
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

}
