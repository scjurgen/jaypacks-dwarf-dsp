// Integration tests of jayshorsekick through the built LV2 binary (<build>/lv2/jaypacks-jayshorsekick.lv2): which take
// sounds where and how loud, running free and on a transport that behaves like mod-host's. The expected audio is built
// from the takes the bundle ships, so every click is checked for its sample, its take and its level.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Sampler/WavFile.h"
#include "dsp/Sequencing/Meter.h"

namespace jp::host
{

namespace
{
constexpr double c_fs{48000.0};
constexpr float c_strong{0.0f};
constexpr float c_medium{-6.0f};
constexpr float c_weak{-12.0f};
const std::vector<std::string> c_codes{"bd", "sd", "hhsoft", "wood"};
constexpr size_t c_wood{3};

using Stereo = std::vector<std::vector<float>>;

/// One click the output is expected to hold.
struct Click
{
    size_t frame;
    size_t take; ///< 0 to 3
    float db;
    size_t instrument{c_wood};
};

/**
 * The board's transport as the Dwarf sends it (docs/device.md): a position in every block while it rolls and one when
 * it stops; the beat position runs on through a change of tempo.
 */
struct Board
{
    size_t startAt{0};
    size_t stopAt{SIZE_MAX};
    double bpm{120.0};
    float beatsPerBar{4.0f};
    size_t changeAt{SIZE_MAX}; ///< from here on newBpm and newBeatsPerBar
    double newBpm{120.0};
    float newBeatsPerBar{4.0f};
    int64_t bar{0}; ///< kept when the beats per bar change, as the Dwarf does
    double barBeat{0.0};
    bool wasRolling{false};
    bool sentAny{false};

    void send(Instance& instance, const size_t position, const size_t blockSize)
    {
        const bool rolling = position >= startAt && position < stopAt;
        TransportPosition event;
        event.speed = rolling ? 1.0f : 0.0f;
        if (rolling)
        {
            const size_t frame = position - startAt;
            const bool changed = position >= changeAt;
            const double tempo = changed ? newBpm : bpm;
            const float length = changed ? newBeatsPerBar : beatsPerBar;
            if (frame == 0)
            {
                bar = 0;
                barBeat = 0.0;
            }
            while (barBeat >= length - 1e-9)
            {
                barBeat -= length;
                ++bar;
            }
            event.frame = static_cast<int64_t>(frame);
            event.bar = bar;
            event.barBeat = barBeat;
            event.beatsPerBar = length;
            event.beatsPerMinute = static_cast<float>(tempo);
            barBeat += static_cast<double>(blockSize) * tempo / (60.0 * c_fs);
        }
        if (rolling || wasRolling || !sentAny)
        {
            instance.sendPosition(event);
        }
        wasRolling = rolling;
        sentAny = true;
    }
};
}

class JaysHorsekick : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jayshorsekick.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
        for (const std::string& code : c_codes)
        {
            std::vector<StereoSound> takes(4);
            for (size_t i = 0; i < takes.size(); ++i)
            {
                const auto path = s_bundle->dir / "samples" / (code + "_" + std::to_string(i + 1) + ".wav");
                ASSERT_TRUE(readWav16(path.string(), takes[i])) << path;
            }
            s_takes.push_back(std::move(takes));
        }
    }

    static void TearDownTestSuite()
    {
        s_takes.clear();
        s_library.reset();
        s_bundle.reset();
    }

    [[nodiscard]] static std::unique_ptr<Instance> instance()
    {
        return std::make_unique<Instance>(s_library->descriptor(), *s_bundle, c_fs);
    }

    [[nodiscard]] static std::unique_ptr<Instance> ownRunning(const size_t rhythm = 2)
    {
        auto plugin = instance();
        plugin->setControl("source", 1.0f);
        plugin->setControl("run", 1.0f);
        plugin->setControl("rhythm", static_cast<float>(rhythm));
        return plugin;
    }

    static Stereo render(Instance& plugin, const size_t length, const size_t blockSize = 128,
                         const std::function<void(size_t)>& beforeBlock = {})
    {
        return plugin.processAll({}, length, blockSize, false, beforeBlock);
    }

    static Stereo render(Instance& plugin, Board& board, const size_t length, const size_t blockSize = 128,
                         const std::function<void(size_t)>& also = {})
    {
        return render(plugin, length, blockSize,
                      [&](const size_t position)
                      {
                          board.send(plugin, position, std::min(blockSize, length - position));
                          if (also)
                          {
                              also(position);
                          }
                      });
    }

    /// The output is the clicks, each within slack samples of its frame, and nothing else.
    static void expectClicks(Stereo out, const std::vector<Click>& clicks, const int slack = 0)
    {
        ASSERT_EQ(out.size(), 2u);
        const size_t length = out[0].size();
        for (size_t k = 0; k < clicks.size(); ++k)
        {
            const Click& click = clicks[k];
            const StereoSound& take = s_takes[click.instrument][click.take];
            const float gain = std::pow(10.0f, click.db / 20.0f);
            const size_t next = k + 1 < clicks.size() ? clicks[k + 1].frame - static_cast<size_t>(slack) : length;
            float best = 1e9f;
            int bestShift = 0;
            for (int shift = -slack; shift <= slack; ++shift)
            {
                if (static_cast<int64_t>(click.frame) + shift < 0)
                {
                    continue;
                }
                const size_t at = click.frame + static_cast<size_t>(shift);
                float error = 0.0f;
                for (size_t i = 0; i < take.frames() && at + i < std::min(next, length); ++i)
                {
                    error = std::max({error, std::abs(out[0][at + i] - gain * take.left[i]),
                                      std::abs(out[1][at + i] - gain * take.right[i])});
                }
                if (error < best)
                {
                    best = error;
                    bestShift = shift;
                }
            }
            EXPECT_LT(best, 1e-5f) << "click " << k << " at " << click.frame << ", take " << click.take + 1 << ", "
                                   << click.db << " dB";
            const size_t at = click.frame + static_cast<size_t>(bestShift);
            for (size_t i = 0; i < take.frames() && at + i < length; ++i)
            {
                out[0][at + i] -= gain * take.left[i];
                out[1][at + i] -= gain * take.right[i];
            }
        }
        for (const auto& channel : out)
        {
            const auto loud =
                std::find_if(channel.begin(), channel.end(), [](const float x) { return std::abs(x) > 1e-5f; });
            EXPECT_TRUE(loud == channel.end())
                << "sound that is no expected click at " << std::distance(channel.begin(), loud);
        }
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
    static std::vector<std::vector<StereoSound>> s_takes;
};

std::unique_ptr<BundleInfo> JaysHorsekick::s_bundle;
std::unique_ptr<Library> JaysHorsekick::s_library;
std::vector<std::vector<StereoSound>> JaysHorsekick::s_takes;

TEST_F(JaysHorsekick, ThePortsAreInTheDocumentedOrder)
{
    const std::vector<std::string> symbols{"outL",   "outR", "instrument", "rhythm", "tempo", "strong",
                                           "medium", "weak", "run",        "source", "timeIn"};
    ASSERT_EQ(s_bundle->ports.size(), symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        EXPECT_EQ(s_bundle->ports[i].symbol, symbols[i]) << i;
    }
    EXPECT_TRUE(s_bundle->ports.back().time);
}

TEST_F(JaysHorsekick, TheRhythmListIsTheMeterList)
{
    const std::string ttl = readFile(s_bundle->dir / s_bundle->seeAlso.front());
    for (size_t i = 0; i < c_meterCount; ++i)
    {
        const std::string point =
            std::string{"rdfs:label \""} + c_meters[i].label + "\" ; rdf:value " + std::to_string(i) + " ]";
        EXPECT_NE(ttl.find(point), std::string::npos) << point;
    }
    EXPECT_EQ(s_bundle->ports[3].maximum, static_cast<float>(c_meterCount - 1));
}

TEST_F(JaysHorsekick, OffAndAtTheDefaultsItIsSilentEvenOnARollingBoard)
{
    auto plugin = instance();
    Board board;
    expectClicks(render(*plugin, board, 96000), {});
}

TEST_F(JaysHorsekick, OnItsOwnItClicksAtOnceOnOne)
{
    auto plugin = ownRunning();
    expectClicks(
        render(*plugin, 120000),
        {{0, 0, c_strong}, {24000, 1, c_weak}, {48000, 2, c_medium}, {72000, 3, c_weak}, {96000, 0, c_strong}});
}

TEST_F(JaysHorsekick, OnItsOwnTempoIsItsKnobAndTheBoardIsNotHeard)
{
    auto plugin = ownRunning(0); // 2/4
    plugin->setControl("tempo", 240.0f);
    Board board;
    board.bpm = 90.0;
    expectClicks(render(*plugin, board, 36000), {{0, 0, c_strong}, {12000, 1, c_weak}, {24000, 2, c_strong}});
}

TEST_F(JaysHorsekick, WithTheTransportStoppedItIsSilent)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    Board board;
    board.startAt = SIZE_MAX;
    expectClicks(render(*plugin, board, 96000), {});
    // and without any position at all
    auto other = instance();
    other->setControl("run", 1.0f);
    expectClicks(render(*other, 96000), {});
}

TEST_F(JaysHorsekick, AnArmedPedalStartsOnOneWithTheTransport)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    Board board;
    board.startAt = 12800;
    expectClicks(
        render(*plugin, board, 120000),
        {{12800, 0, c_strong}, {36800, 1, c_weak}, {60800, 2, c_medium}, {84800, 3, c_weak}, {108800, 0, c_strong}}, 1);
}

TEST_F(JaysHorsekick, StartOnARollingBoardJoinsItsBar)
{
    auto plugin = instance();
    Board board;
    expectClicks(render(*plugin, board, 144000, 128,
                        [&](const size_t position)
                        {
                            if (position == 32000)
                            {
                                plugin->setControl("run", 1.0f);
                            }
                        }),
                 {{48000, 0, c_medium}, {72000, 1, c_weak}, {96000, 2, c_strong}, {120000, 3, c_weak}}, 1);
}

TEST_F(JaysHorsekick, AStoppedTransportLetsTheTakeRingAndStartsOnOneAgain)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    Board first;
    first.stopAt = 49920; // shortly after the third click
    Board second;
    second.startAt = 96000;
    second.sentAny = true;
    expectClicks(
        render(*plugin, 144000, 128,
               [&](const size_t position) { (position < 96000 ? first : second).send(*plugin, position, 128); }),
        {{0, 0, c_strong}, {24000, 1, c_weak}, {48000, 2, c_medium}, {96000, 3, c_strong}, {120000, 0, c_weak}}, 1);
}

TEST_F(JaysHorsekick, StopLetsTheTakeRingAndStartBeginsWithTheFirstTake)
{
    auto plugin = ownRunning();
    expectClicks(render(*plugin, 96000, 128,
                        [&](const size_t position)
                        {
                            if (position == 25600)
                            {
                                plugin->setControl("run", 0.0f);
                            }
                            if (position == 57600)
                            {
                                plugin->setControl("run", 1.0f);
                            }
                        }),
                 {{0, 0, c_strong}, {24000, 1, c_weak}, {57600, 0, c_strong}, {81600, 1, c_weak}});
}

TEST_F(JaysHorsekick, TheBoardsTempoCountsButNotItsBeatsPerBar)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    Board board;
    board.bpm = 90.0;
    board.beatsPerBar = 3.0f;
    expectClicks(
        render(*plugin, board, 160000),
        {{0, 0, c_strong}, {32000, 1, c_weak}, {64000, 2, c_medium}, {96000, 3, c_weak}, {128000, 0, c_strong}}, 1);
}

TEST_F(JaysHorsekick, EighthMetersGiveThreeClicksToABoardsBeat)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    plugin->setControl("rhythm", 14.0f); // 6/8
    Board board;
    expectClicks(render(*plugin, board, 56000),
                 {{0, 0, c_strong},
                  {8000, 1, c_weak},
                  {16000, 2, c_weak},
                  {24000, 3, c_medium},
                  {32000, 0, c_weak},
                  {40000, 1, c_weak},
                  {48000, 2, c_strong}},
                 1);
}

TEST_F(JaysHorsekick, ATempoChangeOfTheBoardKeepsTheBarGoing)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    Board board;
    // a quarter beat after the second click the board goes from 120 to 90 bpm: 0.752 beats to the third click
    board.changeAt = 29952;
    board.newBpm = 90.0;
    expectClicks(render(*plugin, board, 90000),
                 {{0, 0, c_strong}, {24000, 1, c_weak}, {54016, 2, c_medium}, {86016, 3, c_weak}}, 2);
}

TEST_F(JaysHorsekick, AChangeOfTheBoardsBeatsPerBarLeavesItsBarAlone)
{
    auto plugin = instance();
    plugin->setControl("run", 1.0f);
    plugin->setControl("rhythm", 3.0f); // 5/4
    plugin->setControl("medium", -60.0f);
    plugin->setControl("weak", -60.0f); // only the first click of a bar
    Board board;
    board.changeAt = 112000; // in the board's second bar
    board.newBeatsPerBar = 3.0f;
    expectClicks(render(*plugin, board, 250000), {{0, 0, c_strong}, {120000, 1, c_strong}, {240000, 2, c_strong}}, 1);
}

TEST_F(JaysHorsekick, BassDrumAndHiHatTakeTheirOwnTakesByTheAccent)
{
    auto plugin = ownRunning();
    plugin->setControl("instrument", 4.0f); // BD+HH
    expectClicks(render(*plugin, 120000), {{0, 0, c_strong, 0},
                                           {24000, 0, c_weak, 2},
                                           {48000, 1, c_medium, 0},
                                           {72000, 1, c_weak, 2},
                                           {96000, 2, c_strong, 0}});
}

TEST_F(JaysHorsekick, InstrumentAndLevelsActFromTheNextClick)
{
    auto plugin = ownRunning();
    plugin->setControl("instrument", 0.0f);
    plugin->setControl("strong", -60.0f); // off
    expectClicks(render(*plugin, 120000, 128,
                        [&](const size_t position)
                        {
                            if (position == 32000)
                            {
                                plugin->setControl("instrument", 1.0f);
                                plugin->setControl("medium", 6.0f);
                            }
                            if (position == 57600)
                            {
                                plugin->setControl("instrument", 2.0f);
                                plugin->setControl("weak", -3.0f);
                            }
                        }),
                 // the strong click of bar 2 at 96000 is off and takes no turn
                 {{24000, 0, c_weak, 0}, {48000, 0, 6.0f, 1}, {72000, 0, -3.0f, 2}});
}

TEST_F(JaysHorsekick, OnItsOwnTheOutputDoesNotDependOnTheBlockSize)
{
    Stereo reference;
    for (const size_t blockSize : {1u, 7u, 128u, 4096u})
    {
        auto plugin = ownRunning(16); // 4+4+3/8
        plugin->setControl("tempo", 137.0f);
        const Stereo out = render(*plugin, 96000, blockSize);
        if (reference.empty())
        {
            reference = out;
        }
        EXPECT_EQ(out, reference) << "block size " << blockSize;
    }
}

TEST_F(JaysHorsekick, OnABoardTheClicksStayPutWhateverTheBlockSize)
{
    for (const size_t blockSize : {16u, 128u, 1024u})
    {
        auto plugin = instance();
        plugin->setControl("run", 1.0f);
        Board board;
        board.bpm = 137.0;
        std::vector<Click> clicks;
        const std::vector<float> levels{c_strong, c_weak, c_medium, c_weak};
        for (size_t k = 0; k < 5; ++k)
        {
            clicks.push_back(
                {static_cast<size_t>(std::ceil(static_cast<double>(k) * c_fs * 60.0 / 137.0)), k % 4, levels[k % 4]});
        }
        SCOPED_TRACE(blockSize);
        expectClicks(render(*plugin, board, 100000, blockSize), clicks, 1);
    }
}

}
