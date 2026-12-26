#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <memory>
#include <utility>
#include <vector>

#include "plugins/jaysorgan/JaysOrganEngine.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_rate{48000.0f};
constexpr size_t c_settle{960};
constexpr size_t c_window{24000};

/// An organ without click whose three areas have one full 8' drawbar each.
class Organ
{
  public:
    explicit Organ(const float sampleRate = c_rate)
        : m_engine(std::make_unique<JaysOrganEngine>())
    {
        m_engine->setSampleRate(sampleRate);
        for (const auto area : {OrganArea::Upper, OrganArea::Lower, OrganArea::Pedal})
        {
            registration(area, {{0, 8.0f}});
        }
        m_engine->setClickLevel(0.0f);
        m_engine->reset();
    }

    struct Bar
    {
        int semitones;
        float position;
    };

    void registration(const OrganArea area, const std::vector<Bar>& bars)
    {
        for (size_t i = 0; i < JaysOrganEngine::c_drawbars; ++i)
        {
            const Bar bar = i < bars.size() ? bars[i] : Bar{0, 0.0f};
            m_engine->setDrawbar(area, i, bar.semitones, bar.position);
        }
    }

    JaysOrganEngine& engine()
    {
        return *m_engine;
    }

    void midi(const int status, const int data1, const int data2)
    {
        const std::array<uint8_t, 3> message{static_cast<uint8_t>(status), static_cast<uint8_t>(data1),
                                             static_cast<uint8_t>(data2)};
        m_engine->midi(message.data(), 3);
    }

    void on(const int note)
    {
        midi(0x90, note, 100);
    }

    void off(const int note)
    {
        midi(0x80, note, 64);
    }

    std::vector<float> render(const size_t numSamples, const size_t blockSize = 128)
    {
        std::vector<float> out(numSamples);
        for (size_t pos = 0; pos < numSamples; pos += blockSize)
        {
            m_engine->process(out.data() + pos, std::min(blockSize, numSamples - pos));
        }
        return out;
    }

    /// Level of a wheel in dB against a full 8' drawbar at middle C, over half a second.
    double wheelDb(const int wheel)
    {
        return levelDb(render(c_window), wheel);
    }

    static double levelDb(const std::vector<float>& signal, const int wheel)
    {
        return toDb(std::abs(toneAmplitude(signal, Tonewheel::frequency(wheel), static_cast<double>(c_rate))) /
                    static_cast<double>(JaysOrganEngine::c_outputGain));
    }

  private:
    std::unique_ptr<JaysOrganEngine> m_engine;
};

float peak(const std::vector<float>& x)
{
    float largest = 0.0f;
    for (const float v : x)
    {
        largest = std::max(largest, std::fabs(v));
    }
    return largest;
}

double largestStep(const std::vector<float>& x)
{
    double largest = 0.0;
    for (size_t n = 1; n < x.size(); ++n)
    {
        largest = std::max(largest, static_cast<double>(std::fabs(x[n] - x[n - 1])));
    }
    return largest;
}
}

TEST(JaysOrganEngineTest, SilentUntilPlayedAndExactlySilentAfterwards)
{
    Organ organ;
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
    organ.on(60);
    EXPECT_GT(peak(organ.render(4800)), 0.05f);
    organ.off(60);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
    EXPECT_EQ(organ.engine().activeKeys(), 0u);
}

TEST(JaysOrganEngineTest, MiddleCIsWheel37AndA4Is440)
{
    Organ organ;
    organ.on(60);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.05);
    organ.off(60);
    organ.on(69);
    organ.render(c_settle);
    const auto signal = organ.render(c_window);
    EXPECT_NEAR(toDb(std::abs(toneAmplitude(signal, 440.0, 48000.0)) / 0.08), toDb(Tonewheel::contactGain(2, 34)),
                0.05);
}

TEST(JaysOrganEngineTest, EveryContactHasTheLevelOfTheInstrument)
{
    // Every drawbar the areas can hold, at both ends and in the middle of a manual, foldback included.
    for (const int key : {1, 13, 25, 40, 61})
    {
        for (size_t d = 0; d < Tonewheel::c_drawbarOffsets.size(); ++d)
        {
            Organ organ;
            const int offset = Tonewheel::c_drawbarOffsets[d];
            organ.engine().setSplits(0, 0);
            organ.registration(OrganArea::Upper, {{offset, 8.0f}});
            organ.engine().reset();
            organ.on(key + 35);
            organ.render(c_settle);
            EXPECT_NEAR(organ.wheelDb(Tonewheel::wheelOf(key, offset)), toDb(Tonewheel::contactGain(d, key)), 0.1)
                << key << " drawbar " << d + 1;
        }
    }
}

TEST(JaysOrganEngineTest, SplitsDivideTheKeyboard)
{
    Organ organ;
    organ.engine().setSplits(40, 60);
    organ.registration(OrganArea::Pedal, {{-12, 8.0f}});
    organ.registration(OrganArea::Lower, {{12, 8.0f}});
    organ.registration(OrganArea::Upper, {{24, 8.0f}});
    organ.engine().reset();
    struct Case
    {
        int note;
        int wheel;
    };
    // The pedal reaches the wheels below 13, the manuals do not.
    constexpr std::array<Case, 5> c_cases{{{28, 5}, {39, 4}, {40, 29}, {59, 48}, {60, 61}}};
    for (const auto& [note, wheel] : c_cases)
    {
        organ.on(note);
        organ.render(c_settle);
        EXPECT_GT(organ.wheelDb(wheel), -12.0) << note;
        organ.off(note);
        organ.render(c_settle);
    }
}

TEST(JaysOrganEngineTest, AKeyKeepsItsAreaWhenTheSplitMoves)
{
    Organ organ;
    organ.registration(OrganArea::Lower, {{12, 8.0f}});
    organ.engine().reset();
    organ.on(62);
    organ.render(c_settle);
    organ.engine().setSplits(36, 72);
    EXPECT_GT(organ.wheelDb(39), -3.0);
    organ.off(62);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(480)), 0.0f);
    organ.on(62);
    organ.render(c_settle);
    EXPECT_GT(organ.wheelDb(51), -10.0);
}

TEST(JaysOrganEngineTest, AKeyStruckAgainInAnotherAreaWhileItFadesLeavesNothingBehind)
{
    Organ organ;
    organ.on(62);
    organ.render(c_settle);
    organ.off(62);
    organ.render(16);
    organ.engine().setSplits(36, 72);
    organ.on(62);
    organ.render(c_settle);
    organ.off(62);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
}

TEST(JaysOrganEngineTest, DrawbarsStepByThreeDecibelAndGlide)
{
    Organ organ;
    organ.on(60);
    organ.render(c_settle);
    const auto held = organ.render(4800);
    organ.registration(OrganArea::Upper, {{0, 4.0f}});
    const auto moving = organ.render(2400);
    EXPECT_NEAR(organ.wheelDb(37), -12.0, 0.05);
    EXPECT_LT(largestStep(moving), 1.05 * largestStep(held));
    organ.registration(OrganArea::Upper, {{0, 0.0f}});
    organ.render(2400);
    EXPECT_EQ(peak(organ.render(480)), 0.0f);
}

TEST(JaysOrganEngineTest, ANewDistanceFadesOutAndIn)
{
    Organ organ;
    organ.on(60);
    organ.render(c_settle);
    organ.registration(OrganArea::Upper, {{12, 8.0f}});
    const auto moving = organ.render(4800);
    // The steepest slope of the new wheel, at its own level.
    const double slope =
        2.0 * c_pi * Tonewheel::frequency(49) / 48000.0 * 0.08 * static_cast<double>(Tonewheel::contactGain(3, 25));
    EXPECT_LT(largestStep(moving), 1.3 * slope);
    const auto after = organ.render(c_window);
    EXPECT_NEAR(Organ::levelDb(after, 49), toDb(Tonewheel::contactGain(3, 25)), 0.05);
    EXPECT_LT(Organ::levelDb(after, 37), -50.0);
}

TEST(JaysOrganEngineTest, KeysOnOneWheelAddInPhase)
{
    // 8' of C5 and 4' of C4 are both wheel 49.
    Organ organ;
    organ.registration(OrganArea::Upper, {{0, 8.0f}, {12, 8.0f}});
    organ.engine().reset();
    organ.on(60);
    organ.on(72);
    organ.render(c_settle);
    // The second overtone of wheel 37 (-33 dB) sounds on wheel 49 too.
    const double sum = static_cast<double>(Tonewheel::contactGain(3, 25) + Tonewheel::contactGain(2, 37)) +
                       std::pow(10.0, -33.0 / 20.0);
    EXPECT_NEAR(organ.wheelDb(49), toDb(sum), 0.1);
}

TEST(JaysOrganEngineTest, KeysStartWithinSevenMillisecondsAndEndWithoutAClick)
{
    Organ organ;
    organ.on(48);
    organ.render(static_cast<size_t>(0.0075f * c_rate));
    const auto held = organ.render(4800);
    EXPECT_NEAR(peak(held), peak(organ.render(4800)), 1e-3f);
    organ.off(48);
    EXPECT_LT(largestStep(organ.render(480)), 1.2 * largestStep(held));
    EXPECT_EQ(peak(organ.render(480)), 0.0f);
}

TEST(JaysOrganEngineTest, SustainPedalHoldsAndReleases)
{
    Organ organ;
    organ.midi(0xB0, 64, 127);
    organ.on(60);
    organ.off(60);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.05);
    EXPECT_EQ(organ.engine().activeKeys(), 1u);
    organ.midi(0xB0, 64, 63);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(480)), 0.0f);
}

TEST(JaysOrganEngineTest, AllNotesOffAndAllSoundOffEndEverything)
{
    for (const int controller : {120, 123})
    {
        Organ organ;
        organ.engine().setPercussionOn(true);
        organ.midi(0xB0, 64, 127);
        for (int note = 0; note < 128; ++note)
        {
            organ.on(note);
        }
        organ.render(c_settle);
        EXPECT_EQ(organ.engine().activeKeys(), static_cast<size_t>(JaysOrganEngine::c_highestNote + 1));
        organ.midi(0xB0, controller, 0);
        organ.render(c_settle);
        EXPECT_EQ(peak(organ.render(480)), 0.0f) << controller;
        EXPECT_EQ(organ.engine().activeKeys(), 0u);
    }
}

TEST(JaysOrganEngineTest, NoteOnWithVelocityZeroIsNoteOffAndVelocityDoesNothing)
{
    Organ soft;
    Organ loud;
    soft.midi(0x90, 60, 1);
    loud.midi(0x90, 60, 127);
    EXPECT_EQ(soft.render(4800), loud.render(4800));
    soft.midi(0x90, 60, 0);
    soft.render(c_settle);
    EXPECT_EQ(peak(soft.render(480)), 0.0f);
}

TEST(JaysOrganEngineTest, PitchBendMovesEveryWheelByTwoSemitones)
{
    struct Case
    {
        int lsb;
        int msb;
        double semitones;
    };
    constexpr std::array<Case, 3> c_cases{{{127, 127, 2.0}, {0, 0, -2.0}, {0, 64, 0.0}}};
    for (const auto& [lsb, msb, semitones] : c_cases)
    {
        Organ organ;
        organ.engine().setBendRange(2);
        organ.on(60);
        organ.midi(0xE0, lsb, msb);
        organ.render(c_settle);
        const double hz = Tonewheel::frequency(37) * std::exp2(semitones / 12.0);
        EXPECT_NEAR(toDb(std::abs(toneAmplitude(organ.render(c_window), hz, 48000.0)) / 0.08), 0.0, 0.05) << semitones;
    }
}

TEST(JaysOrganEngineTest, PercussionFollowsItsDecay)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {});
    organ.engine().setPercussionOn(true);
    organ.engine().setPercussionHarmonic(19);
    organ.engine().setPercussionTime(0.31f);
    organ.engine().reset();
    organ.on(60);
    const auto out = organ.render(48000);
    // Windows of 20 ms, the level of the wheel in the middle of each against law and drawbar.
    constexpr size_t c_short{960};
    for (const size_t start : {size_t{960}, size_t{7200}, size_t{14400}})
    {
        const std::vector<float> part(out.begin() + static_cast<std::ptrdiff_t>(start),
                                      out.begin() + static_cast<std::ptrdiff_t>(start + c_short));
        const double t = static_cast<double>(start + c_short / 2) / 48000.0;
        const double law = -8.686 * std::pow(t / 0.31, 1.75);
        EXPECT_NEAR(Organ::levelDb(part, 56), toDb(Tonewheel::contactGain(4, 25)) + 5.5 + law, 0.2) << t;
    }
    // -100 dB after 4 T, 1.25 s.
    organ.render(14400);
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
}

TEST(JaysOrganEngineTest, PercussionAttackIsQuick)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {});
    organ.engine().setPercussionOn(true);
    organ.engine().setPercussionTime(1.0f);
    organ.engine().reset();
    organ.on(84);
    const float early = peak(organ.render(static_cast<size_t>(0.003f * c_rate)));
    EXPECT_GT(early, 0.9f * peak(organ.render(2400)));
}

TEST(JaysOrganEngineTest, PercussionOnlyFromAllKeysUp)
{
    // Peak of the second key's percussion while the first key is held, released, or in another area.
    const auto secondKey = [](const bool isEveryKey, const int firstNote, const bool isReleased)
    {
        Organ organ;
        for (const auto area : {OrganArea::Upper, OrganArea::Lower, OrganArea::Pedal})
        {
            organ.registration(area, {});
        }
        organ.engine().setPercussionOn(true);
        organ.engine().setPercussionOnEveryKey(isEveryKey);
        organ.engine().reset();
        organ.on(firstNote);
        organ.render(48000);
        if (isReleased)
        {
            organ.off(firstNote);
        }
        organ.on(67);
        return peak(organ.render(2400));
    };
    EXPECT_EQ(secondKey(false, 60, false), 0.0f);
    EXPECT_GT(secondKey(false, 60, true), 0.05f);
    EXPECT_GT(secondKey(false, 48, false), 0.05f);
    EXPECT_GT(secondKey(true, 60, false), 0.05f);
}

TEST(JaysOrganEngineTest, ALateKeyJoinsTheSharedDecay)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {});
    organ.engine().setPercussionOn(true);
    organ.engine().setPercussionTime(0.31f);
    organ.engine().reset();
    organ.on(60);
    organ.render(14400);
    organ.on(67);
    const auto out = organ.render(960);
    const double law = -8.686 * std::pow((0.3 + 0.01) / 0.31, 1.75);
    EXPECT_NEAR(Organ::levelDb(out, 56), toDb(Tonewheel::contactGain(3, 32)) + 5.5 + law, 1.5);
}

TEST(JaysOrganEngineTest, PercussionCanMuteTheLastDrawbarOfTheUpperArea)
{
    // Level of the 1' (3 octaves up) of a held key long after the percussion (2nd harmonic) has gone.
    const auto topOf = [](const int note, const bool isOn, const bool isMuting, const float slide)
    {
        Organ organ;
        for (const auto area : {OrganArea::Upper, OrganArea::Lower})
        {
            organ.registration(area, {{-12, 8.0f}});
            organ.engine().setDrawbar(area, 7, 36, 8.0f);
            organ.engine().setDrawbarExpression(area, 7, 0.0f, slide);
        }
        organ.engine().setPercussionMutesLast(isMuting);
        organ.engine().reset();
        organ.engine().setPercussionOn(isOn);
        organ.midi(0xB0, 74, 127);
        organ.on(note);
        organ.render(48000);
        return Organ::levelDb(organ.render(9600), note + 36 - 60 + 37);
    };
    const double upper = topOf(60, false, true, 0.0f);
    EXPECT_GT(upper, -40.0);
    EXPECT_NEAR(topOf(60, true, false, 0.0f), upper, 0.05);
    EXPECT_LT(topOf(60, true, true, 0.0f), upper - 40.0);
    EXPECT_LT(topOf(60, true, true, 8.0f), upper - 40.0);
    EXPECT_NEAR(topOf(48, true, true, 0.0f), topOf(48, false, false, 0.0f), 0.05);
}

TEST(JaysOrganEngineTest, TheMutedDrawbarComesBackUnderAHeldKey)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {});
    organ.engine().setDrawbar(OrganArea::Upper, 7, 36, 8.0f);
    organ.engine().setClickLevel(0.0f);
    organ.engine().setPercussionMutesLast(true);
    organ.engine().setPercussionOn(true);
    organ.engine().reset();
    organ.on(60);
    organ.render(48000);
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
    organ.engine().setPercussionOn(false);
    organ.render(2400);
    EXPECT_GT(peak(organ.render(4800)), 0.02f);
}

TEST(JaysOrganEngineTest, OtherAreasHaveNoPercussion)
{
    Organ organ;
    organ.registration(OrganArea::Lower, {});
    organ.registration(OrganArea::Pedal, {});
    organ.engine().setPercussionOn(true);
    organ.engine().reset();
    organ.on(48);
    organ.on(30);
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
}

TEST(JaysOrganEngineTest, PressureMovesOnlyTheDrawbarsOfItsOwnKey)
{
    // MPE: C4 on channel 2, E4 on channel 3; the 4' drawbar (wheels 49 and 53) comes with pressure.
    Organ organ;
    organ.engine().setMpe(true);
    organ.registration(OrganArea::Upper, {{0, 8.0f}, {12, 0.0f}});
    organ.engine().setDrawbarExpression(OrganArea::Upper, 1, 8.0f, 0.0f);
    organ.engine().reset();
    organ.midi(0x91, 60, 100);
    organ.midi(0x92, 64, 100);
    organ.render(c_settle);
    EXPECT_LT(organ.wheelDb(53), -35.0);
    organ.midi(0xD2, 127, 0);
    organ.render(2 * c_settle);
    const auto out = organ.render(c_window);
    EXPECT_NEAR(Organ::levelDb(out, 53), toDb(static_cast<double>(Tonewheel::contactGain(3, 29)) + 0.018), 0.3);
    EXPECT_LT(Organ::levelDb(out, 49), -30.0);
    organ.midi(0xD2, 0, 0);
    organ.render(2 * c_settle);
    EXPECT_LT(organ.wheelDb(53), -35.0);
}

TEST(JaysOrganEngineTest, ExpressionAddsPositions)
{
    // From position 2, pressure 64 of 127 (half) adds 4 of 8, Y at full takes 3 away: 2, 6, 3; clamped at 0 and 8.
    struct Case
    {
        int pressure;
        int slide;
        double db;
    };
    constexpr std::array<Case, 4> c_cases{{{0, 0, -18.0}, {64, 0, -6.0}, {64, 127, -15.0}, {127, 0, 0.0}}};
    for (const auto& [pressure, slide, db] : c_cases)
    {
        Organ organ;
        organ.registration(OrganArea::Upper, {{0, 2.0f}});
        organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 8.0f, -3.0f);
        organ.engine().reset();
        organ.on(60);
        organ.midi(0xD0, pressure, 0);
        organ.midi(0xB0, 74, slide);
        organ.render(2 * c_settle);
        EXPECT_NEAR(organ.wheelDb(37), db, 0.05) << pressure << " " << slide;
    }
}

TEST(JaysOrganEngineTest, ADrawbarBelowZeroWaitsForItsPressure)
{
    // Position -8 with 16 on pressure: silent up to 64 of 127 (one half), full at 127.
    struct Case
    {
        int pressure;
        double db;
    };
    constexpr std::array<Case, 3> c_cases{{{50, -240.0}, {96, -11.9}, {127, 0.0}}};
    for (const auto& [pressure, db] : c_cases)
    {
        Organ organ;
        organ.registration(OrganArea::Upper, {{0, -8.0f}});
        organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 16.0f, 0.0f);
        organ.engine().reset();
        organ.on(60);
        organ.midi(0xD0, pressure, 0);
        organ.render(2 * c_settle);
        EXPECT_NEAR(organ.wheelDb(37), db, 0.3) << pressure;
    }
}

TEST(JaysOrganEngineTest, WithoutMpeChannelsAreOneKeyboardAndPolyPressureIsPerKey)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {{0, 2.0f}});
    organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 6.0f, 6.0f);
    organ.engine().reset();
    organ.midi(0x94, 60, 100);
    organ.midi(0x94, 67, 100);
    organ.midi(0xA4, 67, 127);
    organ.render(2 * c_settle);
    auto out = organ.render(c_window);
    EXPECT_NEAR(Organ::levelDb(out, 37), -18.0, 0.1);
    EXPECT_NEAR(Organ::levelDb(out, 44), toDb(Tonewheel::contactGain(2, 32)), 0.1);
    organ.midi(0xB7, 1, 127);
    organ.render(2 * c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.1);
    organ.midi(0x81, 60, 0);
    organ.midi(0x81, 67, 0);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(480)), 0.0f);
}

TEST(JaysOrganEngineTest, MpeMasterMovesAllKeysAndAloneGlides)
{
    Organ organ;
    organ.engine().setMpe(true);
    organ.registration(OrganArea::Upper, {{0, 2.0f}});
    organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 0.0f, 6.0f);
    organ.engine().reset();
    organ.midi(0x91, 60, 100);
    organ.midi(0xE1, 8192 % 128 + 80, 64); // far too little for a step, and no glide
    organ.midi(0xB0, 1, 127);
    organ.render(2 * c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.05);
    organ.midi(0xE0, 127, 127);
    organ.render(c_settle);
    EXPECT_LT(organ.wheelDb(37), -30.0);
}

/// A pitch bend of so many semitones with the range of 24.
void slide(Organ& organ, const int channel, const double semitones)
{
    const int value = 8192 + static_cast<int>(std::lround(semitones / 24.0 * (semitones < 0.0 ? 8192.0 : 8191.0)));
    organ.midi(0xE0 | channel, value & 0x7F, value >> 7);
}

TEST(JaysOrganEngineTest, ASlidingMpeFingerMovesItsKeyInSemitones)
{
    Organ organ;
    organ.engine().setMpe(true);
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.engine().setBendRange(24);
    organ.midi(0x91, 60, 100);
    organ.midi(0x92, 67, 100);
    // Position of the finger and the wheel that sounds, in this order: the step comes 0.1 past the middle.
    struct Case
    {
        double semitones;
        int wheel;
    };
    constexpr std::array<Case, 8> c_cases{
        {{0.4, 37}, {0.55, 37}, {0.65, 38}, {0.45, 38}, {0.35, 37}, {2.0, 39}, {-12.0, 25}, {0.0, 37}}};
    for (const auto& [semitones, wheel] : c_cases)
    {
        slide(organ, 1, semitones);
        organ.render(c_settle);
        const auto out = organ.render(c_window);
        const int key = wheel - 12;
        EXPECT_NEAR(Organ::levelDb(out, wheel), toDb(Tonewheel::contactGain(2, key)), 0.1) << semitones;
        EXPECT_NEAR(Organ::levelDb(out, 44), toDb(Tonewheel::contactGain(2, 32)), 0.1) << semitones;
        if (wheel != 37)
        {
            // wheel 25 has an overtone 30 dB down there
            EXPECT_LT(Organ::levelDb(out, 37), -25.0) << semitones;
        }
    }
    slide(organ, 1, 5.0);
    organ.midi(0x81, 60, 0);
    organ.midi(0x82, 67, 0);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(4800)), 0.0f);
    EXPECT_EQ(organ.engine().activeKeys(), 0u);
    EXPECT_EQ(organ.engine().keysDown(OrganArea::Upper), 0);
}

TEST(JaysOrganEngineTest, ABendBeforeTheNoteAndTheRangeOfTheControllerCount)
{
    Organ organ;
    organ.engine().setMpe(true);
    organ.engine().setSlideMode(OrganSlide::Snap);
    slide(organ, 1, 4.0); // a sixth of the way: 2 semitones of the default of 12
    organ.midi(0x91, 60, 100);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(39), toDb(Tonewheel::contactGain(2, 27)), 0.1);
    organ.engine().setBendRange(24);
    slide(organ, 1, 4.0);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(41), toDb(Tonewheel::contactGain(2, 29)), 0.1);
}

TEST(JaysOrganEngineTest, NotesAboveTheHighestWheelAreSilent)
{
    for (const int note : {114, 115, 127})
    {
        Organ organ;
        organ.midi(0x90, note, 100);
        organ.render(c_settle);
        const bool isPlayable = note <= JaysOrganEngine::c_highestNote;
        EXPECT_EQ(peak(organ.render(c_window)) > 0.0f, isPlayable) << note;
        EXPECT_EQ(organ.engine().keysDown(OrganArea::Upper), isPlayable ? 1 : 0) << note;
        organ.midi(0x80, note, 0);
        EXPECT_EQ(organ.engine().keysDown(OrganArea::Upper), 0) << note;
    }
}

TEST(JaysOrganEngineTest, ASlideStopsAtTheHighestWheel)
{
    Organ organ;
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.midi(0x90, 110, 100);
    organ.midi(0xE0, 127, 127); // an octave up, only 4 semitones are left
    organ.render(c_settle);
    const auto out = organ.render(c_window);
    EXPECT_NEAR(Organ::levelDb(out, 91), toDb(Tonewheel::contactGain(2, 79)), 0.1);
    EXPECT_LT(Organ::levelDb(out, 87), -30.0) << "the wheel it was struck on";
    organ.midi(0xE0, 0, 64);
    organ.render(c_settle);
    EXPECT_NEAR(Organ::levelDb(organ.render(c_window), 87), toDb(Tonewheel::contactGain(2, 75)), 0.1);
}

TEST(JaysOrganEngineTest, WithoutMpeThePitchWheelStepsAllKeys)
{
    Organ organ;
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.engine().setBendRange(24);
    organ.midi(0x90, 60, 100);
    organ.midi(0x90, 67, 100);
    for (const int steps : {2, -12, 0})
    {
        slide(organ, 0, steps);
        organ.render(c_settle);
        const auto out = organ.render(c_window);
        for (const int wheel : {37 + steps, 44 + steps})
        {
            EXPECT_NEAR(Organ::levelDb(out, wheel), toDb(Tonewheel::contactGain(2, wheel - 12)), 0.1) << steps;
        }
    }
}

TEST(JaysOrganEngineTest, TheBendModeCanChangeWhileTheWheelIsUp)
{
    Organ organ;
    organ.midi(0xE0, 127, 127); // Off: glides
    organ.midi(0x90, 60, 100);
    organ.render(c_settle);
    EXPECT_LT(organ.wheelDb(37), -30.0);
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.1) << "the shaft is back at its speed";
    organ.midi(0xE0, 0, 64);
    organ.engine().setSlideMode(OrganSlide::Off);
    organ.midi(0xE0, 127, 127);
    organ.midi(0xE0, 0, 64);
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.midi(0x80, 60, 0);
    organ.midi(0x90, 60, 100);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.1) << "no bend is left over";
}

TEST(JaysOrganEngineTest, CcTwoStepsUpToTwoSemitonesOnAnyChannel)
{
    // Without MPE, on the master channel and on a member channel.
    struct Case
    {
        bool isMpe;
        int channel;
    };
    for (const auto& [isMpe, channel] : {Case{false, 0}, Case{false, 4}, Case{true, 0}, Case{true, 4}})
    {
        Organ organ;
        organ.engine().setMpe(isMpe);
        organ.engine().setSlideMode(OrganSlide::Snap);
        organ.midi(0x90 | channel, 60, 100);
        for (const auto& [value, wheel] : {std::pair{30, 37}, {45, 38}, {127, 39}, {64, 38}, {0, 37}})
        {
            organ.midi(0xB0 | channel, 2, value);
            organ.render(c_settle);
            EXPECT_NEAR(organ.wheelDb(wheel), toDb(Tonewheel::contactGain(2, wheel - 12)), 0.1)
                << isMpe << " " << channel << " " << value;
        }
        organ.engine().setSlideMode(OrganSlide::Off);
        organ.midi(0xB0 | channel, 2, 127);
        organ.render(c_settle);
        EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.1) << "ignored when off";
    }
}

TEST(JaysOrganEngineTest, CcTwoWithMpeMovesOnlyItsOwnFinger)
{
    Organ organ;
    organ.engine().setMpe(true);
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.midi(0x91, 60, 100);
    organ.midi(0x92, 67, 100);
    organ.midi(0xB1, 2, 127);
    organ.render(c_settle);
    const auto out = organ.render(c_window);
    EXPECT_NEAR(Organ::levelDb(out, 39), toDb(Tonewheel::contactGain(2, 27)), 0.1);
    EXPECT_NEAR(Organ::levelDb(out, 44), toDb(Tonewheel::contactGain(2, 32)), 0.1);
}

TEST(JaysOrganEngineTest, ASlideHasNoGapAndNoJump)
{
    // While both tones cross, the steps between samples are at most those of the two together.
    Organ organ;
    organ.engine().setMpe(true);
    organ.engine().setSlideMode(OrganSlide::Snap);
    organ.engine().setBendRange(24);
    organ.midi(0x91, 72, 100);
    const auto struck = organ.render(4800);
    slide(organ, 1, 1.0);
    const auto slid = organ.render(4800);
    EXPECT_LT(largestStep(slid), 2.1 * largestStep(struck));
    // Two periods of C5 long windows never fall silent.
    for (size_t at = 0; at + 192 <= slid.size(); at += 96)
    {
        const std::vector<float> part(slid.begin() + static_cast<std::ptrdiff_t>(at),
                                      slid.begin() + static_cast<std::ptrdiff_t>(at + 192));
        EXPECT_GT(peak(part), 0.4f * peak(struck)) << at;
    }
}

TEST(JaysOrganEngineTest, PercussionFollowsASlideWithoutANewStart)
{
    for (const bool isEveryKey : {false, true})
    {
        Organ organ;
        organ.registration(OrganArea::Upper, {});
        organ.engine().setMpe(true);
        organ.engine().setSlideMode(OrganSlide::Snap);
        organ.engine().setBendRange(24);
        organ.engine().setPercussionOn(true);
        organ.engine().setPercussionHarmonic(12);
        organ.engine().setPercussionTime(0.31f);
        organ.engine().setPercussionOnEveryKey(isEveryKey);
        organ.engine().reset();
        organ.midi(0x91, 60, 100);
        organ.render(4800);
        slide(organ, 1, 2.0);
        organ.render(960);
        const auto out = organ.render(960);
        const double law = -8.686 * std::pow((4800.0 + 960.0 + 480.0) / 48000.0 / 0.31, 1.75);
        EXPECT_NEAR(Organ::levelDb(out, 51), toDb(Tonewheel::contactGain(3, 27)) + 5.5 + law, 0.3) << isEveryKey;
        organ.render(48000 * 3 / 2);
        slide(organ, 1, 3.0);
        EXPECT_EQ(peak(organ.render(4800)), 0.0f) << isEveryKey;
    }
}

TEST(JaysOrganEngineTest, TheBendOfAFingerIsIgnoredByDefault)
{
    Organ organ;
    organ.engine().setMpe(true);
    slide(organ, 1, 2.0);
    organ.midi(0x91, 60, 100);
    slide(organ, 1, 5.0);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.05);
}

TEST(JaysOrganEngineTest, ASlideWithRetriggerStartsThePercussionAsAKeyStruckAnew)
{
    // Alone, on the first key only; with another key held, on the first key only; the same on every key.
    struct Case
    {
        bool isEveryKey;
        bool isOtherHeld;
        bool isStartedAgain;
    };
    for (const auto& [isEveryKey, isOtherHeld, isStartedAgain] :
         {Case{false, false, true}, Case{false, true, false}, Case{true, true, true}})
    {
        Organ organ;
        organ.registration(OrganArea::Upper, {});
        organ.engine().setMpe(true);
        organ.engine().setSlideMode(OrganSlide::Retrigger);
        organ.engine().setBendRange(24);
        organ.engine().setPercussionOn(true);
        organ.engine().setPercussionHarmonic(12);
        organ.engine().setPercussionTime(0.31f);
        organ.engine().setPercussionOnEveryKey(isEveryKey);
        organ.engine().reset();
        if (isOtherHeld)
        {
            organ.midi(0x92, 72, 100);
        }
        organ.midi(0x91, 60, 100);
        organ.render(3 * 48000);
        ASSERT_EQ(peak(organ.render(480)), 0.0f);
        slide(organ, 1, 2.0);
        organ.render(960);
        const auto out = organ.render(960);
        if (isStartedAgain)
        {
            const double law = -8.686 * std::pow((960.0 + 480.0) / 48000.0 / 0.31, 1.75);
            EXPECT_NEAR(Organ::levelDb(out, 51), toDb(Tonewheel::contactGain(3, 27)) + 5.5 + law, 0.3) << isEveryKey;
        }
        else
        {
            EXPECT_EQ(peak(out), 0.0f);
        }
    }
}

TEST(JaysOrganEngineTest, ARetriggerInTheMiddleOfTheDecayDoesNotJump)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {});
    organ.engine().setMpe(true);
    organ.engine().setSlideMode(OrganSlide::Retrigger);
    organ.engine().setBendRange(24);
    organ.engine().setPercussionOn(true);
    organ.engine().setPercussionHarmonic(12);
    organ.engine().reset();
    organ.midi(0x91, 60, 100);
    const float struck = largestStep(organ.render(480));
    organ.render(9600);
    slide(organ, 1, 2.0);
    EXPECT_LT(largestStep(organ.render(480)), 1.3f * struck);
}

TEST(JaysOrganEngineTest, OnlyTheChannelsOfTheMpeZonePlay)
{
    Organ organ;
    organ.engine().setMpeZone(16, 9, 15);
    organ.midi(0x91, 60, 100);
    EXPECT_EQ(organ.engine().activeKeys(), 1u) << "without MPE every channel plays";
    organ.engine().setMpe(true);
    EXPECT_EQ(organ.engine().activeKeys(), 0u);
    for (int channel = 0; channel < 16; ++channel)
    {
        organ.midi(0x90 | channel, 60 + channel, 100);
    }
    EXPECT_EQ(organ.engine().activeKeys(), 8u);
    organ.engine().setMpeZone(16, 9, 15);
    EXPECT_EQ(organ.engine().activeKeys(), 8u) << "nothing changed";
    organ.midi(0xBF, 64, 127);
    organ.midi(0xEF, 127, 127);
    organ.engine().setMpeZone(1, 2, 8);
    EXPECT_EQ(organ.engine().activeKeys(), 0u) << "a change releases the keys";
    organ.midi(0x91, 60, 100);
    organ.midi(0xEF, 127, 127); // no longer the master
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.05);
    organ.midi(0x81, 60, 0);
    EXPECT_EQ(organ.engine().activeKeys(), 0u) << "the pedal of the old master is forgotten";
    organ.midi(0x91, 60, 100);
    organ.midi(0xE0, 127, 127);
    organ.render(c_settle);
    EXPECT_LT(organ.wheelDb(37), -30.0);
}

TEST(JaysOrganEngineTest, WithoutMpeTheBendGlidesOnEveryChannelOverTheBendRange)
{
    // Range, bend and the semitones it gives: up by an octave at most.
    struct Case
    {
        int range;
        double bend;
        double semitones;
    };
    for (const auto& [range, bend, semitones] : {Case{12, 0.5, 6.0}, Case{2, 0.25, 0.5}, Case{24, -1.0, -24.0},
                                                 Case{24, 0.25, 6.0}, Case{24, 1.0, 12.0}, Case{0, 1.0, 0.0}})
    {
        Organ organ;
        organ.engine().setBendRange(range);
        organ.midi(0x91, 60, 100);
        slide(organ, 1, 24.0 * bend);
        organ.render(c_settle);
        const auto out = organ.render(c_window);
        const double frequency = Tonewheel::frequency(37) * std::pow(2.0, semitones / 12.0);
        EXPECT_NEAR(toDb(std::abs(toneAmplitude(out, frequency, static_cast<double>(c_rate))) /
                         static_cast<double>(JaysOrganEngine::c_outputGain)),
                    0.0, 0.1)
            << range << " " << bend;
    }
}

TEST(JaysOrganEngineTest, ASustainedMpeKeyKeepsItsValuesWhenTheChannelIsUsedAgain)
{
    Organ organ;
    organ.engine().setMpe(true);
    organ.registration(OrganArea::Upper, {{0, 2.0f}});
    organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 6.0f, 0.0f);
    organ.engine().reset();
    organ.midi(0xB0, 64, 127);
    organ.midi(0x91, 60, 100);
    organ.midi(0xD1, 127, 0);
    organ.render(2 * c_settle);
    organ.midi(0x81, 60, 0);
    organ.midi(0xD1, 0, 0);
    organ.midi(0x91, 67, 100);
    organ.render(2 * c_settle);
    const auto out = organ.render(c_window);
    EXPECT_NEAR(Organ::levelDb(out, 37), 0.0, 0.1);
    EXPECT_NEAR(Organ::levelDb(out, 44), toDb(Tonewheel::contactGain(2, 32)) - 18.0, 0.1);
}

TEST(JaysOrganEngineTest, OneNoteOnTwoMpeChannelsIsTwoKeys)
{
    Organ organ;
    organ.engine().setMpe(true);
    organ.midi(0x91, 60, 100);
    organ.midi(0x92, 60, 100);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 6.02, 0.05);
    organ.midi(0x81, 60, 0);
    organ.render(c_settle);
    EXPECT_NEAR(organ.wheelDb(37), 0.0, 0.05);
    organ.engine().setMpe(false);
    organ.render(c_settle);
    EXPECT_EQ(peak(organ.render(480)), 0.0f);
}

TEST(JaysOrganEngineTest, SteppedExpressionIsSmooth)
{
    Organ organ;
    organ.registration(OrganArea::Upper, {{0, 0.0f}});
    organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 8.0f, 0.0f);
    organ.engine().reset();
    organ.on(48);
    organ.engine().setSplits(0, 0);
    organ.engine().reset();
    organ.on(48);
    organ.midi(0xD0, 127, 0);
    organ.render(2 * c_settle);
    const double held = largestStep(organ.render(4800));
    std::vector<float> all;
    for (const int pressure : {0, 127, 64, 65, 20, 1, 0})
    {
        organ.midi(0xD0, pressure, 0);
        const auto part = organ.render(1600);
        all.insert(all.end(), part.begin(), part.end());
    }
    EXPECT_LT(largestStep(all), 1.3 * held);
}

TEST(JaysOrganEngineTest, ClickComesAndGoesWithTheDrawbarsAndOnlyAtKeyDown)
{
    Organ with;
    Organ without;
    with.engine().setClickLevel(JaysOrganEngine::c_defaultClick);
    with.on(60);
    without.on(60);
    auto a = with.render(4800);
    const auto b = without.render(4800);
    std::vector<float> click(a.size());
    std::transform(a.begin(), a.end(), b.begin(), click.begin(), std::minus<float>{});
    const std::vector<float> start(click.begin(), click.begin() + 960);
    const std::vector<float> rest(click.begin() + 2400, click.end());
    EXPECT_GT(peak(start), 0.001f);
    EXPECT_LT(peak(start), 0.05f);
    EXPECT_LT(peak(rest), 1e-6f);
    with.off(60);
    without.off(60);
    a = with.render(960);
    const auto c = without.render(960);
    for (size_t n = 0; n < a.size(); ++n)
    {
        ASSERT_NEAR(a[n], c[n], 1e-6f);
    }
    with.registration(OrganArea::Upper, {});
    with.engine().reset();
    with.on(60);
    EXPECT_EQ(peak(with.render(960)), 0.0f);
}

TEST(JaysOrganEngineTest, VolumeIsSmoothedAndLoudChordsStayBelowOne)
{
    Organ organ;
    organ.on(60);
    organ.render(c_settle);
    organ.engine().setVolume(-20.0f);
    organ.render(24000);
    EXPECT_NEAR(organ.wheelDb(37), -20.0, 0.05);
    organ.engine().setVolume(12.0f);
    organ.engine().setSplits(0, 0);
    organ.registration(OrganArea::Upper, {{-12, 8.0f}, {0, 8.0f}, {12, 8.0f}, {24, 8.0f}});
    for (int note = 36; note < 97; ++note)
    {
        organ.on(note);
    }
    const float loudest = peak(organ.render(48000));
    EXPECT_LE(loudest, 1.0f);
    EXPECT_GT(loudest, 0.95f);
}

TEST(JaysOrganEngineTest, HostBlockSizeDoesNotMatter)
{
    const auto play = [](const size_t blockSize)
    {
        Organ organ;
        organ.engine().setClickLevel(0.2f);
        organ.engine().setPercussionOn(true);
        organ.on(60);
        auto out = organ.render(3360, blockSize);
        organ.on(64);
        organ.off(60);
        organ.registration(OrganArea::Upper, {{12, 5.0f}});
        const auto more = organ.render(6720, blockSize);
        out.insert(out.end(), more.begin(), more.end());
        return out;
    };
    const auto reference = play(128);
    for (const size_t blockSize : {size_t{1}, size_t{7}, size_t{16}, size_t{64}, size_t{1024}})
    {
        EXPECT_EQ(play(blockSize), reference) << blockSize;
    }
}

TEST(JaysOrganEngineTest, ResetRepeatsTheOutput)
{
    Organ organ;
    organ.engine().setClickLevel(0.2f);
    organ.engine().setPercussionOn(true);
    const auto play = [&organ]
    {
        organ.engine().reset();
        organ.on(60);
        organ.on(40);
        return organ.render(9600);
    };
    const auto first = play();
    organ.midi(0xE0, 0, 100);
    organ.midi(0xB0, 64, 127);
    EXPECT_EQ(play(), first);
}

TEST(JaysOrganEngineTest, AnyInputStaysFiniteAndEndsSilent)
{
    for (const float rate : {44100.0f, 48000.0f, 96000.0f})
    {
        Organ organ{rate};
        Random random{11};
        organ.engine().setClickLevel(1.0f);
        organ.engine().setPercussionOn(true);
        const auto below = [&random](const int limit)
        { return static_cast<int>(random.uniform() * static_cast<float>(limit)); };
        for (size_t i = 0; i < 4000; ++i)
        {
            organ.midi(0x80 | below(128), below(128), below(128));
            organ.engine().setDrawbar(static_cast<OrganArea>(below(3)), static_cast<size_t>(below(10)),
                                      below(400) - 200, static_cast<float>(below(20) - 5));
            organ.engine().setSplits(below(200) - 40, below(200) - 40);
            organ.engine().setDrawbarExpression(static_cast<OrganArea>(below(3)), static_cast<size_t>(below(10)),
                                                static_cast<float>(below(40) - 20), static_cast<float>(below(40) - 20));
            if (below(100) == 0)
            {
                organ.engine().setMpe(below(2) == 0);
                organ.engine().setSlideMode(static_cast<OrganSlide>(below(3)));
                organ.engine().setMpeZone(1 + below(3), 2 + below(3), 16 - below(3));
            }
            organ.engine().setPercussionOnEveryKey(below(2) == 0);
            organ.engine().setPercussionHarmonic(below(400) - 200);
            organ.engine().setPercussionTime(static_cast<float>(below(3)) - 1.0f);
            for (const float x : organ.render(48))
            {
                ASSERT_LE(std::fabs(x), 1.0f) << "step " << i;
            }
        }
        organ.engine().setMpeZone(1, 2, 16); // channel 1 is inside whatever came before
        organ.midi(0xB0, 123, 0);
        organ.render(static_cast<size_t>(rate) / 10);
        EXPECT_EQ(peak(organ.render(480)), 0.0f) << rate;
        EXPECT_EQ(organ.engine().activeKeys(), 0u);
    }
}

}
