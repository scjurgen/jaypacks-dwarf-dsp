// Trigger ports in lv2/Lv2Adapter.h without a plugin binary: mod-host writes a press from another thread at any
// time and returns a trigger port to its default right after the run, so the adapter also reads trigger ports at the
// end of run(). The pedal below writes to the port buffers from process(), standing in for a host write that lands
// while the pedal runs.

#include <array>
#include <cstdint>
#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "lv2/Lv2Adapter.h"
#include "lv2/PortTable.h"

namespace jp::test
{

namespace
{
std::vector<std::string> g_log;
float* g_kickPort{nullptr};
float* g_levelPort{nullptr};
float g_kickDuringRun{-1.0f};
float g_levelDuringRun{-1.0f};

class TriggerPedal
{
  public:
    void setSampleRate(float) noexcept {}
    void reset() noexcept {}

    void setKick(const float value) noexcept
    {
        g_log.push_back("kick " + std::to_string(static_cast<int>(value)));
    }

    void setLevel(const float value) noexcept
    {
        g_log.push_back("level " + std::to_string(static_cast<int>(value)));
    }

    void process(const float*, float*, const size_t) noexcept
    {
        g_log.emplace_back("process");
        if (g_kickDuringRun >= 0.0f)
        {
            *g_kickPort = g_kickDuringRun;
        }
        if (g_levelDuringRun >= 0.0f)
        {
            *g_levelPort = g_levelDuringRun;
        }
    }
};

struct TriggerPorts
{
    using Pedal = TriggerPedal;
    static constexpr const char* c_uri{"urn:test:trigger"};
    static constexpr uint32_t c_audioInputs{1};
    static constexpr uint32_t c_audioOutputs{1};
    static constexpr std::array<ControlInput<Pedal>, 2> c_controlInputs{{
        {2, "level", 0.0f, 10.0f, 5.0f, &Pedal::setLevel},
        {3, "kick", 0.0f, 1.0f, 0.0f, &Pedal::setKick, true},
    }};
    static constexpr std::array<ControlOutput<Pedal>, 0> c_controlOutputs{};
    static constexpr bool c_midiInput{false};
    static constexpr uint32_t c_midiIndex{0};
    static constexpr bool c_midiOutput{false};
    static constexpr uint32_t c_midiOutIndex{0};
    static constexpr bool c_worker{false};
};

class Adapted
{
  public:
    using Adapter = Lv2Adapter<TriggerPorts>;

    Adapted()
    {
        g_log.clear();
        g_kickPort = &m_kick;
        g_levelPort = &m_level;
        g_kickDuringRun = -1.0f;
        g_levelDuringRun = -1.0f;
        m_descriptor = Adapter::descriptor();
        const LV2_Feature* features[1]{nullptr};
        m_handle = m_descriptor->instantiate(m_descriptor, 48000.0, ".", features);
        m_descriptor->connect_port(m_handle, 0, m_audio.data());
        m_descriptor->connect_port(m_handle, 1, m_audio.data() + 64);
        m_descriptor->connect_port(m_handle, 2, &m_level);
        m_descriptor->connect_port(m_handle, 3, &m_kick);
        m_descriptor->activate(m_handle);
    }

    ~Adapted()
    {
        m_descriptor->cleanup(m_handle);
    }

    /// One run; afterwards the host returns the trigger to its default, as mod-host does.
    std::vector<std::string> run()
    {
        g_log.clear();
        m_descriptor->run(m_handle, 64);
        m_kick = 0.0f;
        return g_log;
    }

    float m_kick{0.0f};
    float m_level{5.0f};

  private:
    std::array<float, 128> m_audio{};
    const LV2_Descriptor* m_descriptor{nullptr};
    LV2_Handle m_handle{nullptr};
};

using Log = std::vector<std::string>;
}

TEST(Lv2AdapterTrigger, APressBeforeTheRunReachesTheSetterBeforeProcessing)
{
    Adapted adapted;
    adapted.m_kick = 1.0f;
    EXPECT_EQ(adapted.run(), (Log{"kick 1", "process"}));
    EXPECT_EQ(adapted.run(), (Log{"kick 0", "process"}));
}

TEST(Lv2AdapterTrigger, APressDuringTheRunIsReadAtItsEnd)
{
    // without the second read the host's reset after the run would hide the press from the pedal
    Adapted adapted;
    g_kickDuringRun = 1.0f;
    EXPECT_EQ(adapted.run(), (Log{"process", "kick 1"}));
    g_kickDuringRun = -1.0f;
    EXPECT_EQ(adapted.run(), (Log{"kick 0", "process"}));
}

TEST(Lv2AdapterTrigger, OtherControlsAreReadOncePerRun)
{
    Adapted adapted;
    g_levelDuringRun = 7.0f;
    EXPECT_EQ(adapted.run(), (Log{"process"}));
    g_levelDuringRun = -1.0f;
    EXPECT_EQ(adapted.run(), (Log{"level 7", "process"}));
}

}
