// jp::RotaryPedal: the combined rotary speaker equals the modular chain (LinkwitzRileySplit, two RotorMotor,
// RotaryHorn, RotaryDrum), and its controls act where they say.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Filters/LinkwitzRileySplit.h"
#include "dsp/Modulation/RotaryDrum.h"
#include "dsp/Modulation/RotaryHorn.h"
#include "dsp/Modulation/RotorMotor.h"
#include "plugins/rotary/RotaryPedal.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.f};
constexpr double c_pi{3.14159265358979323846};

std::vector<float> tone(const size_t length)
{
    std::vector<float> x(length);
    for (size_t i = 0; i < length; ++i)
    {
        const double t = static_cast<double>(i) / c_fs;
        x[i] = static_cast<float>(0.3 * std::sin(2.0 * c_pi * 300.0 * t) + 0.2 * std::sin(2.0 * c_pi * 2500.0 * t));
    }
    return x;
}

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

template <typename Setup>
Stereo run(const std::vector<float>& in, Setup&& setup)
{
    RotaryPedal pedal;
    pedal.setSampleRate(c_fs);
    setup(pedal);
    pedal.reset();
    Stereo out{std::vector<float>(in.size()), std::vector<float>(in.size())};
    const float* inputs[1] = {in.data()};
    float* outputs[2] = {out.left.data(), out.right.data()};
    pedal.process(inputs, outputs, in.size());
    return out;
}

double peakDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    double worst = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        worst = std::max(worst, static_cast<double>(std::abs(a[i] - b[i])));
    }
    return worst;
}

float peak(const std::vector<float>& x, const size_t from = 0)
{
    float p = 0.f;
    for (size_t i = from; i < x.size(); ++i)
    {
        p = std::max(p, std::abs(x[i]));
    }
    return p;
}
}

TEST(RotaryPedal, EqualsTheModularChainWithTheSameSettings)
{
    const auto in = tone(2 * 48000);
    const auto out = run(in,
                         [](RotaryPedal& p)
                         {
                             p.setSpeed(2.f);
                             p.setRadius(0.2f);
                             p.setHornDepth(0.7f);
                             p.setDrumDepth(0.6f);
                             p.setMicAngle(120.f);
                             p.setCrosstalk(0.2f);
                             p.setAngleFilter(0.5f);
                             p.setReflections(1.f);
                             p.setDoppler(0.4f);
                             p.setLevel(-3.f);
                             p.setDrumLevel(-5.f);
                         });

    LinkwitzRileySplit split;
    split.setSampleRate(c_fs);
    split.setFrequency(800.f);
    RotaryHorn horn;
    horn.setRadius(0.2f);
    horn.setDepth(0.7f);
    horn.setMicAngle(120.f);
    horn.setCrosstalk(0.2f);
    horn.setAngleFilter(0.5f);
    horn.setReflections(1.f);
    horn.setSampleRate(c_fs);
    RotaryDrum drum;
    drum.setDepth(0.6f);
    drum.setMicAngle(120.f);
    drum.setCrosstalk(0.2f);
    drum.setDoppler(0.4f);
    drum.setSampleRate(c_fs);
    RotorMotor hornMotor;
    RotorMotor drumMotor;
    for (auto* m : {&hornMotor, &drumMotor})
    {
        m->setSampleRate(c_fs);
        m->setMode(RotorMotor::Mode::Fast);
    }
    hornMotor.setSlowHz(0.8f);
    hornMotor.setFastHz(6.7f);
    hornMotor.setAccelSeconds(1.2f);
    hornMotor.setBrakeSeconds(1.8f);
    drumMotor.setSlowHz(0.67f);
    drumMotor.setFastHz(5.7f);
    drumMotor.setAccelSeconds(6.f);
    drumMotor.setBrakeSeconds(7.f);
    hornMotor.reset();
    drumMotor.reset();
    horn.reset();
    drum.reset();

    const float level = std::pow(10.f, -3.f / 20.f);
    const float drumLevel = std::pow(10.f, -5.f / 20.f);
    std::vector<float> left(in.size());
    std::vector<float> right(in.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        const auto bands = split.step(in[i]);
        const auto h = horn.step(bands.high, hornMotor.step());
        const auto d = drum.step(bands.low, drumMotor.step());
        left[i] = level * (h.left + drumLevel * d.left);
        right[i] = level * (h.right + drumLevel * d.right);
    }
    EXPECT_GT(peak(out.left), 0.1f);
    EXPECT_LT(peakDifference(out.left, left), 1e-4);
    EXPECT_LT(peakDifference(out.right, right), 1e-4);
}

TEST(RotaryPedal, ALevelAtOrBelowMinusSixtyIsExactlySilent)
{
    const auto out = run(tone(24000), [](RotaryPedal& p) { p.setLevel(-60.f); });
    EXPECT_EQ(peak(out.left), 0.f);
    EXPECT_EQ(peak(out.right), 0.f);
}

TEST(RotaryPedal, AStoppedRotorHoldsTheOutputStill)
{
    // a 3 kHz tone is all horn; with both rotors stopped the output is a steady tone, its level does not move
    std::vector<float> in(48000);
    for (size_t i = 0; i < in.size(); ++i)
    {
        in[i] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 3000.0 * static_cast<double>(i) / c_fs));
    }
    const auto out = run(in, [](RotaryPedal& p) { p.setSpeed(0.f); });
    const float first = peak({out.left.begin() + 4800, out.left.begin() + 4800 + 480});
    const float last = peak({out.left.end() - 480, out.left.end()});
    EXPECT_NEAR(first, last, 1e-3f);
    const auto turning = run(in, [](RotaryPedal& p) { p.setSpeed(2.f); });
    float low = 1e9f;
    float high = 0.f;
    for (size_t i = 4800; i + 480 < turning.left.size(); i += 240)
    {
        const float p =
            peak({turning.left.begin() + static_cast<long>(i), turning.left.begin() + static_cast<long>(i) + 480});
        low = std::min(low, p);
        high = std::max(high, p);
    }
    EXPECT_GT(high - low, 0.05f);
}

TEST(RotaryPedal, TheDepthsActOnTheirOwnBand)
{
    std::vector<float> bass(48000);
    std::vector<float> treble(48000);
    for (size_t i = 0; i < bass.size(); ++i)
    {
        const double t = static_cast<double>(i) / c_fs;
        bass[i] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 100.0 * t));
        treble[i] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 4000.0 * t));
    }
    const auto swing = [](const std::vector<float>& in, const float hornDepth, const float drumDepth)
    {
        const auto out = run(in,
                             [&](RotaryPedal& p)
                             {
                                 p.setSpeed(2.f);
                                 p.setHornDepth(hornDepth);
                                 p.setDrumDepth(drumDepth);
                                 p.setCrosstalk(0.f);
                             });
        float low = 1e9f;
        float high = 0.f;
        for (size_t i = 9600; i + 480 < out.left.size(); i += 240)
        {
            const float p =
                peak({out.left.begin() + static_cast<long>(i), out.left.begin() + static_cast<long>(i) + 480});
            low = std::min(low, p);
            high = std::max(high, p);
        }
        return high - low;
    };
    // the bass moves with the drum depth only, the treble with the horn depth only (the Doppler shift alone does not
    // change the level of a tone)
    EXPECT_GT(swing(bass, 0.f, 1.f), 0.05f);
    EXPECT_LT(swing(bass, 1.f, 0.f), 0.01f);
    EXPECT_GT(swing(treble, 1.f, 0.f), 0.05f);
    EXPECT_LT(swing(treble, 0.f, 1.f), 0.01f);
}

TEST(RotaryPedal, EveryExtremeTogetherStaysFinite)
{
    const auto in = tone(48000);
    const auto out = run(in,
                         [](RotaryPedal& p)
                         {
                             p.setSpeed(2.f);
                             p.setCrossover(200.f);
                             p.setRadius(0.3f);
                             p.setHornDepth(1.f);
                             p.setDrumDepth(1.f);
                             p.setMicAngle(180.f);
                             p.setCrosstalk(1.f);
                             p.setAngleFilter(1.f);
                             p.setReflections(1.f);
                             p.setDoppler(0.75f);
                             p.setHornFast(16.f);
                             p.setDrumFast(10.f);
                             p.setRampCurve(1.f);
                             p.setLevel(12.f);
                             p.setDrumLevel(12.f);
                         });
    for (const auto* channel : {&out.left, &out.right})
    {
        for (const float v : *channel)
        {
            ASSERT_TRUE(std::isfinite(v));
        }
        EXPECT_LT(peak(*channel), 30.f);
    }
}

}
