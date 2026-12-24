#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <tuple>
#include <vector>

#include "plugins/jayshorsekick/JaysHorsekickPedal.h"

namespace jp::test
{

namespace
{
const std::string c_bundle{std::string{JP_SOURCE_DIR} + "/plugins/jayshorsekick"};

/// The pedal at a sample rate, with the takes.
struct Player
{
    JaysHorsekickPedal pedal;
    size_t frame{0};
    bool loudBefore{false};
    size_t quiet{100000};

    explicit Player(const float rate = 48000.0f, const std::string& bundle = c_bundle)
    {
        pedal.setBundlePath(bundle.c_str());
        pedal.setSampleRate(rate);
        pedal.reset();
    }

    /// The samples of count frames at which a sound begins after at least 1000 quiet ones.
    std::vector<size_t> onsets(const size_t count)
    {
        std::vector<size_t> result;
        std::vector<float> left(count);
        std::vector<float> right(count);
        float* out[]{left.data(), right.data()};
        pedal.process(nullptr, out, count);
        for (size_t i = 0; i < count; ++i, ++frame)
        {
            const bool loud = std::abs(left[i]) > 1e-3f || std::abs(right[i]) > 1e-3f;
            if (loud && quiet >= 1000)
            {
                result.push_back(frame);
            }
            quiet = loud ? 0 : quiet + 1;
        }
        return result;
    }
};

TransportPosition rolling(const double beats, const float bpm = 120.0f)
{
    TransportPosition position;
    position.speed = 1.0f;
    position.bar = static_cast<int64_t>(beats / 4.0);
    position.barBeat = beats - 4.0 * static_cast<double>(*position.bar);
    position.beatsPerBar = 4.0f;
    position.beatsPerMinute = bpm;
    return position;
}

/// The board as the Dwarf runs it: the bar number stays when its beats per bar change.
struct HostBoard
{
    int64_t bar{0};
    double barBeat{0.0};
    float beatsPerBar{4.0f};

    void advance(const size_t samples)
    {
        barBeat += static_cast<double>(samples) / 24000.0; // 120 bpm at 48 kHz
        while (barBeat >= static_cast<double>(beatsPerBar) - 1e-9)
        {
            barBeat -= static_cast<double>(beatsPerBar);
            ++bar;
        }
    }

    [[nodiscard]] TransportPosition position() const
    {
        TransportPosition position;
        position.speed = 1.0f;
        position.bar = bar;
        position.barBeat = barBeat;
        position.beatsPerBar = beatsPerBar;
        position.beatsPerMinute = 120.0f;
        return position;
    }
};

/// Onsets while the board sends a position in every block of 128; change(sample) may alter the board, and returns
/// false where no position arrives (a bypassed plugin).
template <typename Change>
std::vector<size_t> onTheBoard(Player& player, HostBoard& board, const size_t blocks, Change change)
{
    std::vector<size_t> result;
    for (size_t block = 0; block < blocks; ++block)
    {
        if (change(block * 128))
        {
            player.pedal.transport(board.position());
        }
        const auto onsets = player.onsets(128);
        result.insert(result.end(), onsets.begin(), onsets.end());
        board.advance(128);
    }
    return result;
}

/// Only the first click of every bar of 5/4 sounds.
void armBarsOfFive(Player& player)
{
    player.pedal.setRhythm(3.0f);
    player.pedal.setMedium(-60.0f);
    player.pedal.setWeak(-60.0f);
    player.pedal.setRun(1.0f);
}

/// The output of 4 s on its own tempo.
std::vector<float> ownTempo(const float instrument, const float strong, const float medium, const float weak)
{
    Player player;
    player.pedal.setSource(1.0f);
    player.pedal.setRhythm(4.0f); // 3+2/4
    player.pedal.setInstrument(instrument);
    player.pedal.setStrong(strong);
    player.pedal.setMedium(medium);
    player.pedal.setWeak(weak);
    player.pedal.setRun(1.0f);
    std::vector<float> left(192000);
    std::vector<float> right(192000);
    float* out[]{left.data(), right.data()};
    player.pedal.process(nullptr, out, left.size());
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

/// The first sound of a click comes a little after the click: within 5 ms.
void expectOnsets(const std::vector<size_t>& onsets, const std::vector<size_t>& clicks)
{
    ASSERT_EQ(onsets.size(), clicks.size());
    for (size_t i = 0; i < clicks.size(); ++i)
    {
        EXPECT_GE(onsets[i], clicks[i]) << i;
        EXPECT_LT(onsets[i], clicks[i] + 240) << i;
    }
}
}

TEST(JaysHorsekickPedal, LoadsFourTakesOfEveryInstrumentWithOrWithoutASlash)
{
    for (const std::string& folder : {c_bundle, c_bundle + "/"})
    {
        const Player player(48000.0f, folder);
        for (size_t i = 0; i < JaysHorsekickPedal::c_instruments; ++i)
        {
            EXPECT_EQ(player.pedal.takes(i), 4u) << JaysHorsekickPedal::c_codes[i];
        }
    }
}

TEST(JaysHorsekickPedal, WithoutItsFilesItIsSilent)
{
    Player player(48000.0f, c_bundle + "/no-such-folder");
    player.pedal.setSource(1.0f);
    player.pedal.setRun(1.0f);
    EXPECT_TRUE(player.onsets(48000).empty());
}

TEST(JaysHorsekickPedal, TheTempoHoldsAtAnotherSampleRate)
{
    Player player(44100.0f);
    player.pedal.setSource(1.0f);
    player.pedal.setRun(1.0f);
    expectOnsets(player.onsets(80000), {0, 22050, 44100, 66150});
}

TEST(JaysHorsekickPedal, APositionWithoutBarAndBeatDoesNotStartIt)
{
    Player player;
    player.pedal.setRun(1.0f);
    TransportPosition position;
    position.speed = 1.0f;
    position.beatsPerMinute = 120.0f;
    player.pedal.transport(position);
    EXPECT_TRUE(player.onsets(48000).empty());
    // with them it clicks, and positions without them leave the clock running
    player.pedal.transport(rolling(0.0));
    expectOnsets(player.onsets(12000), {48000});
    player.pedal.transport(position);
    expectOnsets(player.onsets(24000), {72000});
}

TEST(JaysHorsekickPedal, ToItsOwnTempoItGoesOnWithTheBoardsBarLines)
{
    Player player;
    player.pedal.setTempo(60.0f);
    player.pedal.setRun(1.0f);
    player.pedal.transport(rolling(2.0));
    expectOnsets(player.onsets(36000), {0, 24000});
    player.pedal.setSource(1.0f); // half a beat before the board's beat 1 of the next bar
    player.pedal.setWeak(-60.0f);
    player.pedal.setMedium(-60.0f);
    // only the strong click is left: half a beat of 60 bpm on
    expectOnsets(player.onsets(96000), {60000});
}

TEST(JaysHorsekickPedal, BackOnTheBoardItWaitsForAPosition)
{
    Player player;
    player.pedal.setSource(1.0f);
    player.pedal.setRun(1.0f);
    expectOnsets(player.onsets(12000), {0});
    player.pedal.setSource(0.0f);
    EXPECT_TRUE(player.onsets(48000).empty());
    player.pedal.transport(rolling(8.0));
    expectOnsets(player.onsets(12000), {60000});
}

TEST(JaysHorsekickPedal, ANewMeterWaitsForTheBarLineOnItsOwn)
{
    Player player;
    player.pedal.setSource(1.0f);
    player.pedal.setMedium(-60.0f);
    player.pedal.setWeak(-60.0f); // only the first click of a bar sounds
    player.pedal.setRun(1.0f);
    expectOnsets(player.onsets(30000), {0});
    player.pedal.setRhythm(0.0f); // 2/4 after the running 4/4 bar
    expectOnsets(player.onsets(156000), {96000, 144000});
}

TEST(JaysHorsekickPedal, BassDrumAndHiHatPlayTheBassDrumOnEveryGroupStartAndTheHiHatElsewhere)
{
    const auto mix = ownTempo(4.0f, 0.0f, -6.0f, -3.0f);
    const auto bassDrum = ownTempo(0.0f, 0.0f, -6.0f, -60.0f);
    const auto hiHat = ownTempo(2.0f, -60.0f, -60.0f, -3.0f);
    float worst = 0.0f;
    float loudest = 0.0f;
    for (size_t i = 0; i < mix.size(); ++i)
    {
        worst = std::max(worst, std::abs(mix[i] - bassDrum[i] - hiHat[i]));
        loudest = std::max(loudest, std::abs(mix[i]));
    }
    EXPECT_LT(worst, 1e-6f);
    EXPECT_GT(loudest, 0.3f);
}

TEST(JaysHorsekickPedal, AChangeOfTheBoardsBeatsPerBarLeavesItsBarAlone)
{
    Player player;
    armBarsOfFive(player);
    HostBoard board;
    const auto onsets = onTheBoard(player, board, 2000,
                                   [&](const size_t at)
                                   {
                                       if (at == 83968) // 3.5 beats into a bar: more than the 3 it then has
                                       {
                                           board.beatsPerBar = 3.0f;
                                           board.advance(0);
                                       }
                                       if (at == 160000)
                                       {
                                           board.beatsPerBar = 7.0f;
                                       }
                                       return true;
                                   });
    expectOnsets(onsets, {0, 120000, 240000});
}

TEST(JaysHorsekickPedal, BeatsPerBarChangedWhileBypassedLeavesItsBarAlone)
{
    Player player;
    armBarsOfFive(player);
    HostBoard board;
    const auto onsets = onTheBoard(player, board, 2000,
                                   [&](const size_t at)
                                   {
                                       if (at == 160000)
                                       {
                                           board.beatsPerBar = 3.0f;
                                       }
                                       return at < 128000 || at >= 192000;
                                   });
    expectOnsets(onsets, {0, 120000, 240000});
}

TEST(JaysHorsekickPedal, AStoppedTransportForgetsAnEarlierChangeOfBeatsPerBar)
{
    Player player;
    armBarsOfFive(player);
    HostBoard board;
    std::ignore = onTheBoard(player, board, 1000,
                             [&](const size_t at)
                             {
                                 if (at == 64000)
                                 {
                                     board.beatsPerBar = 3.0f;
                                 }
                                 return true;
                             });
    TransportPosition stopped;
    stopped.speed = 0.0f;
    player.pedal.transport(stopped);
    std::ignore = player.onsets(48000);
    HostBoard restarted;
    restarted.beatsPerBar = 3.0f;
    const size_t start = player.frame;
    const auto onsets = onTheBoard(player, restarted, 1000, [](const size_t) { return true; });
    expectOnsets(onsets, {start, start + 120000});
}

TEST(JaysHorsekickPedal, ResetSilencesAndStartsOnOne)
{
    Player player;
    player.pedal.setSource(1.0f);
    player.pedal.setRun(1.0f);
    std::ignore = player.onsets(30000);
    player.pedal.reset();
    player.quiet = 100000;
    expectOnsets(player.onsets(1000), {30000});
}

}
