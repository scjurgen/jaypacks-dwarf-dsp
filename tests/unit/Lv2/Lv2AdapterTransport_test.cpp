// The transport input of lv2/Lv2Adapter.h without a plugin binary: what of a time:Position object reaches the pedal,
// and that it does before the audio of the block.

#include <array>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>
#include <limits>
#include <string>
#include <vector>

#include "lv2/Lv2Adapter.h"
#include "lv2/PortTable.h"

namespace jp::test
{

namespace
{
std::vector<std::string> g_calls;
std::vector<TransportPosition> g_positions;

class RecordingPedal
{
  public:
    void setSampleRate(float) noexcept {}
    void reset() noexcept {}

    void transport(const TransportPosition& position)
    {
        g_calls.emplace_back("transport");
        g_positions.push_back(position);
    }

    void process(float* out, const size_t n)
    {
        g_calls.emplace_back("process");
        std::memset(out, 0, n * sizeof(float));
    }
};

struct TransportPorts
{
    using Pedal = RecordingPedal;
    static constexpr const char* c_uri{"urn:test:transport"};
    static constexpr uint32_t c_audioInputs{0};
    static constexpr uint32_t c_audioOutputs{1};
    static constexpr std::array<ControlInput<Pedal>, 0> c_controlInputs{};
    static constexpr std::array<ControlOutput<Pedal>, 0> c_controlOutputs{};
    static constexpr bool c_midiInput{false};
    static constexpr uint32_t c_midiIndex{0};
    static constexpr bool c_midiOutput{false};
    static constexpr uint32_t c_midiOutIndex{0};
    static constexpr bool c_worker{false};
    static constexpr bool c_timeInput{true};
    static constexpr uint32_t c_timeIndex{1};
};

std::vector<std::string> g_uris;

LV2_URID mapUri(LV2_URID_Map_Handle, const char* uri)
{
    for (size_t i = 0; i < g_uris.size(); ++i)
    {
        if (g_uris[i] == uri)
        {
            return static_cast<LV2_URID>(i + 1);
        }
    }
    g_uris.emplace_back(uri);
    return static_cast<LV2_URID>(g_uris.size());
}

LV2_URID urid(const char* uri)
{
    return mapUri(nullptr, uri);
}

/// An atom sequence of objects, built by hand (lv2/atom/forge.h is not vendored).
class Sequence
{
  public:
    Sequence()
    {
        header()->atom.type = urid(LV2_ATOM__Sequence);
        header()->atom.size = sizeof(LV2_Atom_Sequence_Body);
    }

    void object(const char* kind, const char* type = LV2_ATOM__Object)
    {
        m_event = end();
        auto* event = reinterpret_cast<LV2_Atom_Event*>(bytes() + m_event);
        event->time.frames = 0;
        event->body.type = urid(type);
        event->body.size = sizeof(LV2_Atom_Object_Body);
        auto* body = reinterpret_cast<LV2_Atom_Object_Body*>(bytes() + m_event + sizeof(LV2_Atom_Event));
        body->id = 0;
        body->otype = urid(kind);
        header()->atom.size += sizeof(LV2_Atom_Event) + sizeof(LV2_Atom_Object_Body);
    }

    template <typename Value>
    void property(const char* key, const char* type, const Value value)
    {
        const size_t at = end();
        auto* entry = reinterpret_cast<LV2_Atom_Property_Body*>(bytes() + at);
        entry->key = urid(key);
        entry->context = 0;
        entry->value.size = sizeof(Value);
        entry->value.type = urid(type);
        std::memcpy(bytes() + at + sizeof(LV2_Atom_Property_Body), &value, sizeof(Value));
        const auto added = static_cast<uint32_t>(sizeof(LV2_Atom_Property_Body) + ((sizeof(Value) + 7u) & ~7u));
        header()->atom.size += added;
        reinterpret_cast<LV2_Atom_Event*>(bytes() + m_event)->body.size += added;
    }

    [[nodiscard]] void* data()
    {
        return m_buffer.data();
    }

  private:
    [[nodiscard]] uint8_t* bytes()
    {
        return reinterpret_cast<uint8_t*>(m_buffer.data());
    }

    [[nodiscard]] LV2_Atom_Sequence* header()
    {
        return reinterpret_cast<LV2_Atom_Sequence*>(m_buffer.data());
    }

    [[nodiscard]] size_t end()
    {
        return sizeof(LV2_Atom) + header()->atom.size;
    }

    std::array<uint64_t, 128> m_buffer{};
    size_t m_event{0};
};

/// One instance with a sequence on the transport port, run once.
void runWith(Sequence* sequence)
{
    g_calls.clear();
    g_positions.clear();
    const LV2_Descriptor* descriptor = Lv2Adapter<TransportPorts>::descriptor();
    LV2_URID_Map map{nullptr, mapUri};
    const LV2_Feature feature{LV2_URID__map, &map};
    const LV2_Feature* features[]{&feature, nullptr};
    LV2_Handle handle = descriptor->instantiate(descriptor, 48000.0, "", features);
    ASSERT_NE(handle, nullptr);
    std::array<float, 32> out{};
    descriptor->connect_port(handle, 0, out.data());
    if (sequence != nullptr)
    {
        descriptor->connect_port(handle, 1, sequence->data());
    }
    descriptor->activate(handle);
    descriptor->run(handle, static_cast<uint32_t>(out.size()));
    descriptor->cleanup(handle);
}
}

TEST(Lv2AdapterTransport, AFullPositionArrivesBeforeTheAudio)
{
    Sequence sequence;
    sequence.object(LV2_TIME__Position);
    sequence.property(LV2_TIME__speed, LV2_ATOM__Float, 1.0f);
    sequence.property(LV2_TIME__frame, LV2_ATOM__Long, int64_t{96000});
    sequence.property(LV2_TIME__bar, LV2_ATOM__Long, int64_t{2});
    sequence.property(LV2_TIME__barBeat, LV2_ATOM__Float, 2.5f);
    sequence.property(LV2_TIME__beatsPerBar, LV2_ATOM__Float, 4.0f);
    sequence.property(LV2_TIME__beatsPerMinute, LV2_ATOM__Float, 137.5f);
    runWith(&sequence);
    ASSERT_EQ(g_calls, (std::vector<std::string>{"transport", "process"}));
    const TransportPosition& p = g_positions[0];
    EXPECT_EQ(p.speed, 1.0f);
    EXPECT_EQ(p.frame, 96000);
    EXPECT_EQ(p.bar, 2);
    EXPECT_EQ(p.barBeat, 2.5);
    EXPECT_EQ(p.beatsPerBar, 4.0f);
    EXPECT_EQ(p.beatsPerMinute, 137.5f);
}

TEST(Lv2AdapterTransport, AMissingValueStaysEmptyAndAnyNumberTypeIsRead)
{
    Sequence sequence;
    sequence.object(LV2_TIME__Position, LV2_ATOM__Blank);
    sequence.property(LV2_TIME__speed, LV2_ATOM__Int, int32_t{0});
    sequence.property(LV2_TIME__beatsPerMinute, LV2_ATOM__Double, 90.0);
    sequence.property(LV2_TIME__barBeat, LV2_ATOM__Sequence, 1.0f); // not a number
    sequence.property(LV2_TIME__bar, LV2_ATOM__Float, std::numeric_limits<float>::quiet_NaN());
    runWith(&sequence);
    ASSERT_EQ(g_positions.size(), 1u);
    const TransportPosition& p = g_positions[0];
    EXPECT_EQ(p.speed, 0.0f);
    EXPECT_EQ(p.beatsPerMinute, 90.0f);
    EXPECT_FALSE(p.frame);
    EXPECT_FALSE(p.bar);
    EXPECT_FALSE(p.barBeat);
    EXPECT_FALSE(p.beatsPerBar);
}

TEST(Lv2AdapterTransport, EveryPositionInOrderAndNothingElse)
{
    Sequence sequence;
    sequence.object(LV2_TIME__Position);
    sequence.property(LV2_TIME__speed, LV2_ATOM__Float, 1.0f);
    sequence.object(LV2_ATOM__Object); // another kind of object
    sequence.property(LV2_TIME__speed, LV2_ATOM__Float, 5.0f);
    sequence.object(LV2_TIME__Position);
    sequence.property(LV2_TIME__speed, LV2_ATOM__Float, 0.0f);
    runWith(&sequence);
    ASSERT_EQ(g_positions.size(), 2u);
    EXPECT_EQ(g_positions[0].speed, 1.0f);
    EXPECT_EQ(g_positions[1].speed, 0.0f);
}

TEST(Lv2AdapterTransport, AnEmptySequenceAndAnUnconnectedPortSayNothing)
{
    Sequence sequence;
    runWith(&sequence);
    EXPECT_EQ(g_calls, (std::vector<std::string>{"process"}));
    runWith(nullptr);
    EXPECT_EQ(g_calls, (std::vector<std::string>{"process"}));
}

TEST(Lv2AdapterTransport, WithoutUridMapThereIsNoInstance)
{
    const LV2_Descriptor* descriptor = Lv2Adapter<TransportPorts>::descriptor();
    const LV2_Feature* features[]{nullptr};
    EXPECT_EQ(descriptor->instantiate(descriptor, 48000.0, "", features), nullptr);
}

}
