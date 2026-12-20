// Control voltage ports in lv2/Lv2Adapter.h without a plugin binary: the port order (audio, then CV), what process()
// is given, and that the silence gate looks at audio ports only.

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
/// Output 0 is the audio input, output 1 the CV input plus 1.
class MixedPedal
{
  public:
    void setSampleRate(float) noexcept {}
    void reset() noexcept {}

    void process(const float* const* in, float* const* out, const size_t n) noexcept
    {
        for (size_t i = 0; i < n; ++i)
        {
            const float audio = in[0][i];
            const float cv = in[1][i];
            out[0][i] = audio;
            out[1][i] = cv + 1.0f;
        }
    }
};

/// Two CV outputs and nothing else.
class SourcePedal
{
  public:
    void setSampleRate(float) noexcept {}
    void reset() noexcept {}

    void process(const float* const*, float* const* out, const size_t n) noexcept
    {
        for (size_t i = 0; i < n; ++i)
        {
            out[0][i] = 2.0f;
            out[1][i] = 3.0f;
        }
    }
};

/// The audio input to the audio output; the CV input is not heard.
class GatedCvPedal : public MixedPedal
{
  public:
    void process(const float* const* in, float* const* out, const size_t n) noexcept
    {
        s_frames += n;
        for (size_t i = 0; i < n; ++i)
        {
            out[0][i] = in[0][i];
        }
    }
    static inline size_t s_frames{0};
};

template <typename PedalType>
struct PortsBase
{
    using Pedal = PedalType;
    static constexpr const char* c_uri{"urn:test:cv"};
    static constexpr std::array<ControlInput<Pedal>, 0> c_controlInputs{};
    static constexpr std::array<ControlOutput<Pedal>, 0> c_controlOutputs{};
    static constexpr bool c_midiInput{false};
    static constexpr uint32_t c_midiIndex{0};
    static constexpr bool c_midiOutput{false};
    static constexpr uint32_t c_midiOutIndex{0};
    static constexpr bool c_worker{false};
};

struct MixedPorts : PortsBase<MixedPedal>
{
    static constexpr uint32_t c_audioInputs{1};
    static constexpr uint32_t c_audioOutputs{1};
    static constexpr uint32_t c_cvInputs{1};
    static constexpr uint32_t c_cvOutputs{1};
};

struct SourcePorts : PortsBase<SourcePedal>
{
    static constexpr uint32_t c_audioInputs{0};
    static constexpr uint32_t c_audioOutputs{0};
    static constexpr uint32_t c_cvInputs{0};
    static constexpr uint32_t c_cvOutputs{2};
};

struct GatedPorts : PortsBase<GatedCvPedal>
{
    static constexpr uint32_t c_audioInputs{1};
    static constexpr uint32_t c_audioOutputs{1};
    static constexpr uint32_t c_cvInputs{1};
    static constexpr uint32_t c_cvOutputs{0};
    static constexpr float c_silenceTail{0.01f};
};

/// An instance with one buffer per port, run for `blocks` blocks.
template <typename Ports>
std::vector<std::vector<float>> runOnce(std::vector<std::vector<float>> buffers, const double rate = 48000.0,
                                        const int blocks = 1)
{
    const LV2_Descriptor* descriptor = Lv2Adapter<Ports>::descriptor();
    LV2_Handle handle = descriptor->instantiate(descriptor, rate, "", nullptr);
    for (uint32_t port = 0; port < buffers.size(); ++port)
    {
        descriptor->connect_port(handle, port, buffers[port].data());
    }
    descriptor->activate(handle);
    for (int block = 0; block < blocks; ++block)
    {
        descriptor->run(handle, static_cast<uint32_t>(buffers[0].size()));
    }
    descriptor->cleanup(handle);
    return buffers;
}
}

TEST(Lv2AdapterCv, PortsAreAudioInAudioOutCvInCvOut)
{
    const auto out = runOnce<MixedPorts>({{0.5f, 0.25f}, {0.0f, 0.0f}, {4.0f, 5.0f}, {0.0f, 0.0f}});
    EXPECT_EQ(out[1], (std::vector<float>{0.5f, 0.25f}));
    EXPECT_EQ(out[3], (std::vector<float>{5.0f, 6.0f}));
}

TEST(Lv2AdapterCv, APluginWithOnlyCvOutputsRuns)
{
    const auto out = runOnce<SourcePorts>({{0.0f, 0.0f}, {0.0f, 0.0f}});
    EXPECT_EQ(out[0], (std::vector<float>{2.0f, 2.0f}));
    EXPECT_EQ(out[1], (std::vector<float>{3.0f, 3.0f}));
}

TEST(Lv2AdapterCv, ACvSignalDoesNotOpenTheSilenceGate)
{
    GatedCvPedal::s_frames = 0;
    // silent audio, loud CV: the first block runs and closes the gate, the second must not reach process(); a gate
    // that listened to the CV would stay open
    std::ignore = runOnce<GatedPorts>(
        {std::vector<float>(64, 0.0f), std::vector<float>(64, 0.0f), std::vector<float>(64, 5.0f)}, 1000.0, 2);
    EXPECT_EQ(GatedCvPedal::s_frames, 64u);
}

}
