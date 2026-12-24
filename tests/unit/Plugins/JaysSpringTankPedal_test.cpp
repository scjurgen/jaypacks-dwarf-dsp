#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <vector>

#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/RampedBiquad.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jaysspringtank/JaysSpringTankPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::test
{

namespace
{
struct Tank
{
    float dwell{0.0f};
    float tone{5.0f};
    float reverb{10.0f};
    float decay{3.4f};
    float length{0.0f};
    float quality{2.0f};
    float wetLevel{0.0f};
};

void configure(JaysSpringTankPedal& pedal, const Tank& t)
{
    pedal.setDwell(t.dwell);
    pedal.setTone(t.tone);
    pedal.setReverb(t.reverb);
    pedal.setDecay(t.decay);
    pedal.setLength(t.length);
    pedal.setQuality(t.quality);
    pedal.setWetLevel(t.wetLevel);
    pedal.reset();
}

/// Both outputs: Out (dry + wet) and Wet.
struct Outputs
{
    std::vector<float> out;
    std::vector<float> wet;
};

Outputs runBoth(const std::vector<float>& in, const Tank& t)
{
    JaysSpringTankPedal pedal;
    configure(pedal, t);
    Outputs y{std::vector<float>(in.size()), std::vector<float>(in.size())};
    const float* ins[1]{in.data()};
    float* outs[2]{y.out.data(), y.wet.data()};
    pedal.process(ins, outs, in.size());
    return y;
}

/// Out alone.
std::vector<float> run(const std::vector<float>& in, const Tank& t)
{
    return runBoth(in, t).out;
}

/// The wet signal: output minus input (the pedal adds the weighted return to its input).
std::vector<float> wet(const std::vector<float>& in, const Tank& t)
{
    auto out = run(in, t);
    for (size_t i = 0; i < out.size(); ++i)
    {
        out[i] -= in[i];
    }
    return out;
}

/// A 50 ms burst of seeded white noise at line level, then silence.
std::vector<float> burst(const size_t length)
{
    Random random{7};
    std::vector<float> x(length, 0.0f);
    for (size_t i = 0; i < 2400; ++i)
    {
        x[i] = 0.1f * (2.0f * random.uniform() - 1.0f);
    }
    return x;
}
}

TEST(JaysSpringTankPedalTest, ReverbZeroPassesTheInputExactly)
{
    const auto in = twin::chord(48000, 0.5);
    for (const float tone : {0.0f, 5.0f, 10.0f})
    {
        Tank t{};
        t.reverb = 0.0f;
        t.tone = tone;
        t.dwell = 24.0f;
        t.length = 100.0f;
        EXPECT_EQ(run(in, t), in) << tone;
    }
}

TEST(JaysSpringTankPedalTest, WetIsWhatReverbTenAddsToOut)
{
    // at Reverb 10 and Wet level 0 dB the wet output is Out minus In, up to the rounding of the sum
    const auto in = twin::chord(48000, 0.5);
    for (const float tone : {0.0f, 5.0f, 10.0f})
    {
        Tank t{};
        t.tone = tone;
        const auto y = runBoth(in, t);
        double maxError = 0.0;
        double peak = 0.0;
        for (size_t i = 0; i < in.size(); ++i)
        {
            maxError = std::max(maxError, static_cast<double>(std::abs(y.wet[i] - (y.out[i] - in[i]))));
            peak = std::max(peak, static_cast<double>(std::abs(y.wet[i])));
        }
        std::cout << "[ tank     ] tone " << tone << ": Wet against Out - In, max error " << maxError << ", Wet peak "
                  << peak << "\n";
        EXPECT_GT(peak, 0.01) << tone;
        EXPECT_LT(maxError, 1e-6) << tone;
    }
}

TEST(JaysSpringTankPedalTest, WetDoesNotDependOnTheReverbKnob)
{
    const auto in = twin::chord(48000, 0.5);
    const auto full = runBoth(in, Tank{});
    for (const float reverb : {0.0f, 2.0f, 7.0f})
    {
        Tank t{};
        t.reverb = reverb;
        const auto y = runBoth(in, t);
        EXPECT_EQ(y.wet, full.wet) << reverb;
        if (reverb == 0.0f)
        {
            EXPECT_EQ(y.out, in);
        }
    }
}

TEST(JaysSpringTankPedalTest, WetLevelIsAGainOnWetOnly)
{
    const auto in = twin::chord(48000, 0.5);
    const auto unity = runBoth(in, Tank{});
    for (const float db : {-24.0f, -6.0f, 24.0f})
    {
        Tank t{};
        t.wetLevel = db;
        const auto y = runBoth(in, t);
        EXPECT_EQ(y.out, unity.out) << db;
        const float gain = std::pow(10.0f, db / 20.0f);
        for (size_t i = 0; i < in.size(); ++i)
        {
            ASSERT_NEAR(y.wet[i], unity.wet[i] * gain, 1e-6f * std::abs(unity.wet[i] * gain)) << db << " at " << i;
        }
    }
}

TEST(JaysSpringTankPedalTest, WetLevelMovesSmoothly)
{
    // a jump from -24 to +24 dB in the middle of a block: the gain rises along the smoother, no step
    const auto in = twin::chord(48000, 0.5);
    JaysSpringTankPedal pedal;
    Tank t{};
    t.wetLevel = -24.0f;
    configure(pedal, t);
    std::vector<float> out(in.size());
    std::vector<float> wet(in.size());
    const size_t half = in.size() / 2;
    const float* ins[1]{in.data()};
    float* outs[2]{out.data(), wet.data()};
    pedal.process(ins, outs, half);
    pedal.setWetLevel(24.0f);
    const float* ins2[1]{in.data() + half};
    float* outs2[2]{out.data() + half, wet.data() + half};
    pedal.process(ins2, outs2, in.size() - half);
    const auto reference = runBoth(in, Tank{});
    const double ratioAfterOne = std::abs(wet[half] / reference.wet[half]);
    const double ratioAtEnd = std::abs(wet.back() / reference.wet.back());
    std::cout << "[ tank     ] wet level -24 to +24 dB: gain " << ratioAfterOne << " after one sample, " << ratioAtEnd
              << " at the end\n";
    EXPECT_LT(ratioAfterOne, 0.1);
    EXPECT_NEAR(ratioAtEnd, std::pow(10.0, 24.0 / 20.0), 0.01);
}

TEST(JaysSpringTankPedalTest, QualityOffLeavesWetSilent)
{
    const auto in = twin::chord(48000, 0.5);
    Tank t{};
    t.quality = 0.0f;
    const auto y = runBoth(in, t);
    EXPECT_EQ(y.out, in);
    EXPECT_EQ(y.wet, std::vector<float>(in.size(), 0.0f));
}

TEST(JaysSpringTankPedalTest, InPlaceEqualsSeparateBuffers)
{
    // the host may hand the input buffer as either output
    const auto in = twin::chord(48000, 0.5);
    const auto separate = runBoth(in, Tank{});
    for (const size_t shared : {size_t{0}, size_t{1}})
    {
        JaysSpringTankPedal pedal;
        configure(pedal, Tank{});
        std::vector<float> buffer = in;
        std::vector<float> other(in.size());
        const float* ins[1]{buffer.data()};
        float* outs[2]{shared == 0 ? buffer.data() : other.data(), shared == 0 ? other.data() : buffer.data()};
        pedal.process(ins, outs, in.size());
        EXPECT_EQ(shared == 0 ? buffer : other, separate.out) << shared;
        EXPECT_EQ(shared == 0 ? other : buffer, separate.wet) << shared;
    }
}

TEST(JaysSpringTankPedalTest, ToneIsTheShelfOnTheWet)
{
    // the shelves sit after every non-linear stage, so the wet of a tone setting is the wet of Tone 5 through the
    // shelf of that setting, whatever the driver did
    const auto in = twin::chord(48000, 0.5);
    const auto neutral = wet(in, Tank{});
    for (const float tone : {0.0f, 2.5f, 7.5f, 10.0f})
    {
        Tank t{};
        t.tone = tone;
        const auto shelved = wet(in, t);
        const auto db = TwinSpringTankBlock::toneShelvesDb(tone);
        RampedBiquad shelf;
        shelf.setTarget(tone < 5.0f ? designBiquad({BiquadFilterType::HiShelf, TwinSpringTankBlock::c_toneHighHz,
                                                    TwinSpringTankBlock::c_toneQ, db[0]},
                                                   48000.0f)
                                    : designBiquad({BiquadFilterType::LoShelf, TwinSpringTankBlock::c_toneLowHz,
                                                    TwinSpringTankBlock::c_toneQ, db[1]},
                                                   48000.0f));
        shelf.snapToTarget();
        double error = 0.0;
        double energy = 0.0;
        for (size_t i = 0; i < in.size(); ++i)
        {
            const double e = static_cast<double>(shelf.process(neutral[i]) - shelved[i]);
            error += e * e;
            energy += static_cast<double>(shelved[i]) * shelved[i];
        }
        const double relativeDb = 10.0 * std::log10(error / energy);
        std::cout << "[ tank     ] tone " << tone << ": wet against Tone 5 through the shelf, error " << relativeDb
                  << " dB\n";
        EXPECT_LT(relativeDb, -80.0) << tone;
    }
}

TEST(JaysSpringTankPedalTest, TwoTanksThreePercentApartAreUncorrelated)
{
    // AbacDsp's stereo Twin: the tails of tanks at -3 and +3 % after a noise burst, against one tank twice
    const size_t length = 3 * 48000;
    const auto in = burst(length);
    Tank left{};
    left.length = -3.0f;
    Tank right{};
    right.length = 3.0f;
    const auto l = run(in, left);
    const auto r = run(in, right);
    const auto centre = run(in, Tank{});
    const size_t from = 4800;
    double lr = 0.0;
    double ll = 0.0;
    double rr = 0.0;
    for (size_t i = from; i < length; ++i)
    {
        lr += static_cast<double>(l[i]) * r[i];
        ll += static_cast<double>(l[i]) * l[i];
        rr += static_cast<double>(r[i]) * r[i];
    }
    const double correlation = lr / std::sqrt(ll * rr);
    const double centreDb = twin::rmsDb(centre, from, length);
    const double leftDb = twin::rmsDb(l, from, length) - centreDb;
    const double rightDb = twin::rmsDb(r, from, length) - centreDb;
    std::cout << "[ tank     ] length -3 and +3 %: correlation " << correlation << ", levels " << leftDb << " and "
              << rightDb << " dB against Length 0\n";
    EXPECT_LT(std::abs(correlation), 0.3);
    EXPECT_NEAR(leftDb, 0.0, 1.0);
    EXPECT_NEAR(rightDb, 0.0, 1.0);
}

TEST(JaysSpringTankPedalTest, TheTailDecaysAtTheWiderDecaySettings)
{
    // Decay is the T60 at low frequencies; near the springs' transition frequency the papers' undamped fC rings
    // longer (in Jays Twin the cabinet takes most of it away), so the tail is measured below 1 kHz (two Butterworth
    // lowpass sections, 24 dB per octave)
    for (const float decay : {0.5f, 10.0f})
    {
        const size_t length = 6 * 48000;
        Tank t{};
        t.decay = decay;
        auto out = run(burst(length), t);
        const BiquadSection lowpass =
            designBiquad({BiquadFilterType::LowPass, 1000.0f, TwinSpringTankBlock::c_toneQ, 0.0f}, 48000.0f);
        for (int section = 0; section < 2; ++section)
        {
            RampedBiquad filter;
            filter.setTarget(lowpass);
            filter.snapToTarget();
            for (float& y : out)
            {
                y = filter.process(y);
            }
        }
        // a span in which the 10 s tail falls 24 dB and the 0.5 s tail 48 dB, 100 ms windows
        const double span = decay < 1.0f ? 0.4 : 4.0;
        const auto at = [](const double seconds) { return static_cast<size_t>(seconds * 48000.0); };
        const double start = decay < 1.0f ? 0.5 : 1.0;
        const double fall =
            twin::rmsDb(out, at(start), at(start + 0.1)) - twin::rmsDb(out, at(start + span), at(start + span + 0.1));
        const double t60 = 60.0 * span / fall;
        std::cout << "[ tank     ] decay " << decay << " s: tail T60 " << t60 << " s\n";
        EXPECT_NEAR(t60, decay, 0.1 * decay) << decay;
    }
}

TEST(JaysSpringTankPedalTest, DwellUpToTwentyFourDecibelsCompressesALoudSignal)
{
    // a quiet chord: dwell is a plain gain; a chord at full scale on the line (16 V at the driver's source) is
    // already compressed by the driver, +24 dB give far less than 24 dB more wet
    const auto quiet = twin::chord(48000, 0.002);
    Tank t{};
    const double quietRise =
        twin::rmsDb(wet(quiet, Tank{24.0f}), 24000, 48000) - twin::rmsDb(wet(quiet, t), 24000, 48000);
    const auto loud = twin::chord(48000, 1.0);
    const double loudRise = twin::rmsDb(wet(loud, Tank{24.0f}), 24000, 48000) - twin::rmsDb(wet(loud, t), 24000, 48000);
    std::cout << "[ tank     ] dwell +24 dB: wet rises " << quietRise << " dB (quiet), " << loudRise << " dB (loud)\n";
    EXPECT_NEAR(quietRise, 24.0, 0.5);
    EXPECT_LT(loudRise, 15.0);
}

TEST(JaysSpringTankPedalTest, ReverbInOffKeepsTheTailAndTakesNothingNew)
{
    constexpr size_t length{48000};
    constexpr size_t switched{4800};
    constexpr size_t second{28800};
    const auto first = burst(length);
    auto both = first;
    std::copy_n(first.begin(), 2400, both.begin() + second);
    const Tank t{};
    const auto reference = runBoth(first, t);

    JaysSpringTankPedal pedal;
    configure(pedal, t);
    Outputs y{std::vector<float>(length), std::vector<float>(length)};
    const auto process = [&](const size_t from, const size_t to)
    {
        const float* ins[1]{both.data() + from};
        float* outs[2]{y.out.data() + from, y.wet.data() + from};
        pedal.process(ins, outs, to - from);
    };
    process(0, switched);
    pedal.setReverbIn(0.0f);
    process(switched, length);

    EXPECT_EQ(y.wet, reference.wet) << "the tail of the first burst, and nothing of the second";
    float tail = 0.0f;
    for (size_t i = second; i < length; ++i)
    {
        tail = std::max(tail, std::abs(y.wet[i]));
        ASSERT_NEAR(y.out[i], reference.out[i] + both[i], 1e-6f) << i; // the dry signal passes
    }
    EXPECT_GT(tail, 1e-4f);
}

}
