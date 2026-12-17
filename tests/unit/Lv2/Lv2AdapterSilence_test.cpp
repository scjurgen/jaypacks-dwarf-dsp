// The silence gate in lv2/Lv2Adapter.h without a plugin binary: a pedal that doubles its input and counts what it
// is asked to process, at a sample rate of 1 kHz so that a hold of 10 ms is 10 samples.

#include <array>
#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

#include "lv2/Lv2Adapter.h"
#include "lv2/PortTable.h"

namespace jp::test
{

namespace
{
size_t g_processedFrames{0};
size_t g_processCalls{0};
float g_dcOutput{0.0f};
float g_tailSeconds{0.02f};

class DoublerPedal
{
  public:
    void setSampleRate(float) noexcept {}
    void reset() noexcept {}
    void setKick(float) noexcept {}

    void process(const float* in, float* out, const size_t n) noexcept
    {
        ++g_processCalls;
        g_processedFrames += n;
        for (size_t i = 0; i < n; ++i)
        {
            out[i] = 2.0f * in[i] + g_dcOutput;
        }
    }
};

class DoublerWithTailPedal : public DoublerPedal
{
  public:
    float silenceTail() const noexcept
    {
        return g_tailSeconds;
    }
};

template <typename PedalType>
struct PortsBase
{
    using Pedal = PedalType;
    static constexpr const char* c_uri{"urn:test:silence"};
    static constexpr uint32_t c_audioInputs{1};
    static constexpr uint32_t c_audioOutputs{1};
    static constexpr std::array<ControlInput<Pedal>, 0> c_controlInputs{};
    static constexpr std::array<ControlOutput<Pedal>, 0> c_controlOutputs{};
    static constexpr bool c_midiInput{false};
    static constexpr uint32_t c_midiIndex{0};
    static constexpr bool c_midiOutput{false};
    static constexpr uint32_t c_midiOutIndex{0};
    static constexpr bool c_worker{false};
};

struct GatedPorts : PortsBase<DoublerPedal>
{
    static constexpr float c_silenceTail{0.01f};
};

struct PlainPorts : PortsBase<DoublerPedal>
{
};

struct TriggerPorts : PortsBase<DoublerPedal>
{
    static constexpr float c_silenceTail{0.01f};
    static constexpr std::array<ControlInput<DoublerPedal>, 1> c_controlInputs{{
        {2, "kick", 0.0f, 1.0f, 0.0f, &DoublerPedal::setKick, true},
    }};
};

struct PedalTailPorts : PortsBase<DoublerWithTailPedal>
{
    static constexpr float c_silenceTail{0.01f}; // the pedal's silenceTail() wins
};

constexpr uint32_t c_block{8};

template <typename Ports>
class Adapted
{
  public:
    using Adapter = Lv2Adapter<Ports>;

    explicit Adapted(const bool inPlace = false)
    {
        g_processedFrames = 0;
        g_processCalls = 0;
        g_dcOutput = 0.0f;
        g_tailSeconds = 0.02f;
        m_descriptor = Adapter::descriptor();
        const LV2_Feature* features[1]{nullptr};
        m_handle = m_descriptor->instantiate(m_descriptor, 1000.0, ".", features);
        m_descriptor->connect_port(m_handle, 0, m_in.data());
        m_descriptor->connect_port(m_handle, 1, inPlace ? m_in.data() : m_out.data());
        m_descriptor->connect_port(m_handle, 2, &m_control);
        m_descriptor->activate(m_handle);
        m_result = inPlace ? m_in.data() : m_out.data();
    }

    ~Adapted()
    {
        m_descriptor->cleanup(m_handle);
    }

    void activate()
    {
        m_descriptor->activate(m_handle);
    }

    /// Runs one block of c_block frames with the current content of in(); a pressed trigger returns to its default
    /// right after the run, as mod-host does it.
    void run()
    {
        m_descriptor->run(m_handle, c_block);
        m_control = 0.0f;
    }

    /// The trigger port (the third port of a table with one control) is pressed for the next run.
    void press()
    {
        m_control = 1.0f;
    }

    /// Runs `blocks` blocks of silence.
    void runSilence(const int blocks)
    {
        for (int block = 0; block < blocks; ++block)
        {
            in().fill(0.0f);
            run();
        }
    }

    std::array<float, c_block>& in()
    {
        return m_in;
    }

    const float* out() const
    {
        return m_result;
    }

  private:
    std::array<float, c_block> m_in{};
    std::array<float, c_block> m_out{};
    float* m_result{nullptr};
    float m_control{0.0f};
    const LV2_Descriptor* m_descriptor{nullptr};
    LV2_Handle m_handle{nullptr};
};
}

TEST(Lv2AdapterSilence, ProcessesUntilTheHoldHasPassedThenStops)
{
    Adapted<GatedPorts> adapted;
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, 8u) << "8 of 10 silent samples: still open";
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, 16u) << "the block that reaches the hold is still processed, then it closes";
    adapted.runSilence(5);
    EXPECT_EQ(g_processedFrames, 16u) << "closed: the pedal is not called";
}

TEST(Lv2AdapterSilence, ClosedGatePassesTheInputOn)
{
    Adapted<GatedPorts> adapted;
    adapted.runSilence(2);
    adapted.in().fill(5.0e-5f); // noise below -80 dBFS
    adapted.run();
    for (size_t i = 0; i < c_block; ++i)
    {
        EXPECT_EQ(adapted.out()[i], 5.0e-5f) << "frame " << i << " is the input, not the doubled input";
    }
}

TEST(Lv2AdapterSilence, WakesAtTheFirstLoudSampleOfTheBlock)
{
    Adapted<GatedPorts> adapted;
    adapted.runSilence(3);
    const size_t before = g_processedFrames;
    adapted.in().fill(0.0f);
    adapted.in()[5] = 0.25f;
    adapted.in()[6] = 0.5f;
    adapted.run();
    EXPECT_EQ(g_processedFrames - before, 3u) << "frames 5 to 7 are processed, 0 to 4 bypassed";
    EXPECT_EQ(adapted.out()[4], 0.0f);
    EXPECT_EQ(adapted.out()[5], 0.5f);
    EXPECT_EQ(adapted.out()[6], 1.0f);
}

TEST(Lv2AdapterSilence, WakesInPlace)
{
    Adapted<GatedPorts> adapted(true);
    adapted.runSilence(3);
    const size_t before = g_processedFrames;
    adapted.in().fill(0.0f);
    adapted.in()[2] = 0.25f;
    adapted.run();
    EXPECT_EQ(g_processedFrames - before, 6u);
    EXPECT_EQ(adapted.out()[1], 0.0f);
    EXPECT_EQ(adapted.out()[2], 0.5f);
}

TEST(Lv2AdapterSilence, SoundAtTheOutputKeepsTheGateOpen)
{
    Adapted<GatedPorts> adapted;
    g_dcOutput = 0.01f; // a tail: the output sounds although the input is silent
    adapted.runSilence(20);
    EXPECT_EQ(g_processedFrames, 160u);
    g_dcOutput = 0.0f;
    adapted.runSilence(1);
    adapted.runSilence(1);
    adapted.runSilence(3);
    EXPECT_EQ(g_processedFrames, 160u + 16u) << "closes after the output has been silent for the hold";
}

TEST(Lv2AdapterSilence, ASoundAtTheEndOfABlockRestartsTheHold)
{
    Adapted<GatedPorts> adapted;
    adapted.runSilence(1);
    adapted.in().fill(0.0f);
    adapted.in()[7] = 0.1f;
    adapted.run();
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, 24u) << "8 quiet samples after the sound: open";
    adapted.runSilence(1);
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, 32u);
}

TEST(Lv2AdapterSilence, WithoutASilenceTailTheGateNeverCloses)
{
    Adapted<PlainPorts> adapted;
    adapted.runSilence(50);
    EXPECT_EQ(g_processedFrames, 400u);
}

TEST(Lv2AdapterSilence, ThePedalsSilenceTailWinsOverThePortTable)
{
    Adapted<PedalTailPorts> adapted;
    adapted.runSilence(2);
    EXPECT_EQ(g_processedFrames, 16u) << "16 of 20 samples: open (the port table says 10)";
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, 24u);
    adapted.runSilence(2);
    EXPECT_EQ(g_processedFrames, 24u) << "closed";
}

TEST(Lv2AdapterSilence, ActivateOpensTheGate)
{
    Adapted<GatedPorts> adapted;
    adapted.runSilence(4);
    const size_t closed = g_processedFrames;
    adapted.runSilence(1);
    ASSERT_EQ(g_processedFrames, closed) << "closed";
    adapted.activate();
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, closed + 8u) << "open again after activate()";
}

TEST(Lv2AdapterSilence, ATriggerPressOpensTheGate)
{
    // a kick sounds without any input: with the gate closed the press must reach process()
    Adapted<TriggerPorts> adapted;
    adapted.runSilence(4);
    const size_t closed = g_processedFrames;
    adapted.runSilence(1);
    ASSERT_EQ(g_processedFrames, closed) << "closed";
    adapted.press();
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, closed + 8u) << "the block of the press is processed";
    adapted.runSilence(1);
    EXPECT_EQ(g_processedFrames, closed + 16u) << "and the gate stays open for the hold, as after any sound";
}

}
