// Particklelay's side of scripting: SetTap with its defaults, ranges and the pan that ends where it starts, the hook
// assignNextTap with its eight arguments, the getters and the generated API description.

#include <gtest/gtest.h>

#include <string>
#include <type_traits>
#include <vector>

#include "plugins/particklelay/ParticklelayScript.h"
#include "scripting/ApiDescription.h"
#include "scripting/BindingCheck.h"
#include "scripting/LuaRuntime.h"

namespace jp::test
{

namespace
{

using script::Runtime;
using script::Status;

/// What a script's commands become, in the order they were called.
class CollectingSink : public script::CommandSink
{
  public:
    bool onCommand(const script::CommandCall& call, char* error, const size_t errorSize) noexcept override
    {
        ParticleCommand command;
        if (!binder.makeCommand(call, command, error, errorSize))
        {
            return false;
        }
        commands.push_back(command);
        return true;
    }

    ParticklelayBinder binder;
    std::vector<ParticleCommand> commands;
};

struct Rig
{
    Rig()
        : runtime(particklelay_script::bindings(), sink, nullptr, script::Limits{}, 1)
    {
    }

    Status load(const std::string& text)
    {
        return runtime.load("test", text);
    }

    [[nodiscard]] bool logged(const std::string& fragment) const
    {
        for (const std::string& line : runtime.log())
        {
            if (line.find(fragment) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

    CollectingSink sink;
    Runtime runtime;
};
}

TEST(ParticklelayScript, TheBindingTablesHaveNoMistake)
{
    EXPECT_EQ(script::checkBindings(particklelay_script::bindings()), "");
}

TEST(ParticklelayScript, ACallWithOnlyTheTapGivesTheDefaults)
{
    Rig rig;
    ASSERT_EQ(rig.load("SetTap(5)"), Status::Ok) << rig.runtime.error();
    ASSERT_EQ(rig.sink.commands.size(), 1u);
    const ParticleCommand& c = rig.sink.commands[0];
    EXPECT_EQ(c.tap, 5u);
    EXPECT_FLOAT_EQ(c.distance, 0.5f);
    EXPECT_FLOAT_EQ(c.rate, 1.0f);
    EXPECT_FLOAT_EQ(c.life, 0.5f);
    EXPECT_FLOAT_EQ(c.fadeIn, 0.25f);
    EXPECT_FLOAT_EQ(c.fadeOut, 0.25f);
    EXPECT_FLOAT_EQ(c.pan, 0.0f);
    EXPECT_FLOAT_EQ(c.panEnd, 0.0f);
    EXPECT_FLOAT_EQ(c.level, 1.0f);
    EXPECT_FLOAT_EQ(c.wait, 0.0f);
}

TEST(ParticklelayScript, EveryFieldReachesItsPlaceInTheCommand)
{
    Rig rig;
    ASSERT_EQ(rig.load("SetTap(63, {distance = 2.5, rate = -1.5, life = 0.75, fadeIn = 0.1, fadeOut = 0.4, "
                       "pan = -0.5, panEnd = 0.75, level = 0.3, wait = 1.25})"),
              Status::Ok)
        << rig.runtime.error();
    ASSERT_EQ(rig.sink.commands.size(), 1u);
    const ParticleCommand& c = rig.sink.commands[0];
    EXPECT_EQ(c.tap, 63u);
    EXPECT_FLOAT_EQ(c.distance, 2.5f);
    EXPECT_FLOAT_EQ(c.rate, -1.5f);
    EXPECT_FLOAT_EQ(c.life, 0.75f);
    EXPECT_FLOAT_EQ(c.fadeIn, 0.1f);
    EXPECT_FLOAT_EQ(c.fadeOut, 0.4f);
    EXPECT_FLOAT_EQ(c.pan, -0.5f);
    EXPECT_FLOAT_EQ(c.panEnd, 0.75f);
    EXPECT_FLOAT_EQ(c.level, 0.3f);
    EXPECT_FLOAT_EQ(c.wait, 1.25f);
}

TEST(ParticklelayScript, PanEndLeftOutIsPanAndAnExplicitZeroIsZero)
{
    Rig rig;
    ASSERT_EQ(rig.load("SetTap(0, {pan = 0.7})\n"
                       "SetTap(1, {pan = 0.7, panEnd = 0})\n"
                       "SetTap(2, {panEnd = -1})\n"
                       "SetTap(3, {pan = -0.2, panEnd = -0.2})"),
              Status::Ok)
        << rig.runtime.error();
    ASSERT_EQ(rig.sink.commands.size(), 4u);
    EXPECT_FLOAT_EQ(rig.sink.commands[0].panEnd, 0.7f);
    EXPECT_FLOAT_EQ(rig.sink.commands[1].panEnd, 0.0f);
    EXPECT_FLOAT_EQ(rig.sink.commands[2].pan, 0.0f);
    EXPECT_FLOAT_EQ(rig.sink.commands[2].panEnd, -1.0f);
    EXPECT_FLOAT_EQ(rig.sink.commands[3].panEnd, -0.2f);
}

TEST(ParticklelayScript, ValuesAreClampedToTheirRanges)
{
    Rig rig;
    ASSERT_EQ(rig.load("SetTap(0, {distance = 99, rate = 9, life = 1000, fadeIn = 3, fadeOut = -1, pan = -5, "
                       "panEnd = 5, level = 10, wait = 999})\n"
                       "SetTap(1, {distance = -1, rate = -9, life = 0})"),
              Status::Ok)
        << rig.runtime.error();
    ASSERT_EQ(rig.sink.commands.size(), 2u);
    const ParticleCommand& high = rig.sink.commands[0];
    EXPECT_FLOAT_EQ(high.distance, 16.0f);
    EXPECT_FLOAT_EQ(high.rate, 4.0f);
    EXPECT_FLOAT_EQ(high.life, 60.0f);
    EXPECT_FLOAT_EQ(high.fadeIn, 1.0f);
    EXPECT_FLOAT_EQ(high.fadeOut, 0.0f);
    EXPECT_FLOAT_EQ(high.pan, -1.0f);
    EXPECT_FLOAT_EQ(high.panEnd, 1.0f);
    EXPECT_FLOAT_EQ(high.level, 4.0f);
    EXPECT_FLOAT_EQ(high.wait, 60.0f);
    const ParticleCommand& low = rig.sink.commands[1];
    EXPECT_FLOAT_EQ(low.distance, 0.0f);
    EXPECT_FLOAT_EQ(low.rate, -4.0f);
    EXPECT_FLOAT_EQ(low.life, 0.001f);
    EXPECT_TRUE(rig.logged("clamped"));
}

TEST(ParticklelayScript, ATapOutsideTheRangeOrANonFiniteValueDropsTheCall)
{
    Rig rig;
    ASSERT_EQ(rig.load("SetTap(64)\n"
                       "SetTap(-1)\n"
                       "SetTap(0, {rate = 0 / 0})\n"
                       "SetTap(0, {life = math.huge})\n"
                       "SetTap(2)"),
              Status::Ok)
        << rig.runtime.error();
    ASSERT_EQ(rig.sink.commands.size(), 1u);
    EXPECT_EQ(rig.sink.commands[0].tap, 2u);
    EXPECT_TRUE(rig.logged("'tap' = 64 is outside 0..63"));
    EXPECT_EQ(rig.runtime.log().size(), 4u);
}

TEST(ParticklelayScript, AWrongTypeStopsTheScriptAndAnUnknownFieldIsIgnored)
{
    Rig rig;
    EXPECT_NE(rig.load("SetTap(\"a\")"), Status::Ok);
    Rig second;
    EXPECT_NE(second.load("SetTap(0, {rate = \"fast\"})"), Status::Ok);
    Rig third;
    EXPECT_EQ(third.load("SetTap(0, {speed = 2})"), Status::Ok) << "a field the command does not have is ignored";
    EXPECT_TRUE(third.logged("unknown field 'speed' is ignored"));
    EXPECT_EQ(third.sink.commands.size(), 1u);
}

TEST(ParticklelayScript, AllSixtyFourTapsCanBeAnsweredWhileTheScriptLoads)
{
    Rig rig;
    ASSERT_EQ(rig.load("function OnStart()\n"
                       "  for tap = 0, 63 do SetTap(tap, {distance = 0.1 + tap * 0.1, wait = tap * 0.01}) end\n"
                       "end"),
              Status::Ok)
        << rig.runtime.error();
    ASSERT_EQ(rig.runtime.call("OnStart"), Status::Ok) << rig.runtime.error();
    ASSERT_EQ(rig.sink.commands.size(), 64u);
    EXPECT_EQ(rig.sink.commands[63].tap, 63u);
    EXPECT_NEAR(rig.sink.commands[63].distance, 6.4f, 1.0e-5f);
}

TEST(ParticklelayScript, TheHookGetsTheEightArgumentsInOrder)
{
    Rig rig;
    ASSERT_EQ(
        rig.load("function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)\n"
                 "  Log(tap, cycle, time, distance, rate, pan, x, y)\n"
                 "  SetTap(tap, {distance = distance * 2, rate = -rate, pan = -pan, level = x / 100 + y / 1000})\n"
                 "end"),
        Status::Ok)
        << rig.runtime.error();
    ParticleEvent event;
    event.tap = 7;
    event.cycle = 12;
    event.time = 3.5;
    event.distance = 0.25f;
    event.rate = 1.5f;
    event.pan = -0.5f;
    event.x = 40.0f;
    event.y = 50.0f;
    EXPECT_EQ(rig.sink.binder.dispatch(rig.runtime, event), Status::Ok);
    const std::vector<std::string> expected{"7 12 3.5 0.25 1.5 -0.5 40 50"};
    EXPECT_EQ(rig.runtime.log(), expected);
    ASSERT_EQ(rig.sink.commands.size(), 1u);
    const ParticleCommand& c = rig.sink.commands[0];
    EXPECT_EQ(c.tap, 7u);
    EXPECT_FLOAT_EQ(c.distance, 0.5f);
    EXPECT_FLOAT_EQ(c.rate, -1.5f);
    EXPECT_FLOAT_EQ(c.pan, 0.5f);
    EXPECT_FLOAT_EQ(c.panEnd, 0.5f);
    EXPECT_NEAR(c.level, 0.45f, 1.0e-6f);
}

TEST(ParticklelayScript, TheHooksAreOnStartAndAssignNextTapWithinTheRuntimesArgumentLimit)
{
    const script::BindingSet& set = particklelay_script::bindings();
    ASSERT_EQ(set.hookCount, 2u);
    EXPECT_STREQ(set.hooks[0].name, "OnStart");
    EXPECT_STREQ(set.hooks[particklelay_script::c_assignHook].name, "assignNextTap");
    EXPECT_EQ(set.hooks[particklelay_script::c_assignHook].argCount, 8u);
    EXPECT_LE(set.hooks[particklelay_script::c_assignHook].argCount, Runtime::c_maxHookArguments);
    ParticklelayBinder binder;
    Rig rig;
    ASSERT_EQ(rig.load("-- no hook at all"), Status::Ok);
    EXPECT_EQ(binder.dispatch(rig.runtime, ParticleEvent{}), Status::Ok) << "a script without the hook is not an error";
}

TEST(ParticklelayScript, AHookThatFailsReportsItAndKeepsTheRuntimeUsable)
{
    Rig rig;
    ASSERT_EQ(rig.load("local calls = 0\n"
                       "function assignNextTap(tap) calls = calls + 1; if calls == 1 then error('boom') end; "
                       "SetTap(tap) end"),
              Status::Ok);
    ParticleEvent event;
    EXPECT_EQ(rig.sink.binder.dispatch(rig.runtime, event), Status::RuntimeError);
    EXPECT_EQ(rig.sink.binder.dispatch(rig.runtime, event), Status::Ok);
    EXPECT_EQ(rig.sink.commands.size(), 1u);
}

TEST(ParticklelayScript, TheGettersAreTheKnobsAndTheNumberOfTaps)
{
    const script::BindingSet& set = particklelay_script::bindings();
    ASSERT_EQ(set.getterCount, 3u);
    EXPECT_STREQ(set.getters[particklelay_script::c_getX].name, "GetX");
    EXPECT_STREQ(set.getters[particklelay_script::c_getY].name, "GetY");
    EXPECT_STREQ(set.getters[particklelay_script::c_getTaps].name, "GetTaps");
    EXPECT_DOUBLE_EQ(set.getters[particklelay_script::c_getTaps].maximum, 64.0);
}

TEST(ParticklelayScript, TheCommandAndTheEventArePlainCopyableValues)
{
    EXPECT_TRUE(std::is_trivially_copyable_v<ParticleCommand>);
    EXPECT_TRUE(std::is_trivially_copyable_v<ParticleEvent>);
    EXPECT_LE(sizeof(ParticleCommand), 48u);
    EXPECT_LE(sizeof(ParticleEvent), 48u);
}

TEST(ParticklelayScript, TheLimitsOfTheTableAreTheEnginesLimits)
{
    const script::CommandSpec& setTap = particklelay_script::bindings().commands[0];
    EXPECT_DOUBLE_EQ(setTap.args[0].maximum, static_cast<double>(ParticleDelay::c_maxTaps - 1));
    for (size_t i = 0; i < setTap.fieldCount; ++i)
    {
        if (std::string(setTap.fields[i].name) == "rate")
        {
            EXPECT_DOUBLE_EQ(setTap.fields[i].minimum, -ParticleDelay::c_maxRate);
            EXPECT_DOUBLE_EQ(setTap.fields[i].maximum, ParticleDelay::c_maxRate);
        }
        if (std::string(setTap.fields[i].name) == "distance")
        {
            EXPECT_DOUBLE_EQ(setTap.fields[i].maximum, c_particklelayMaxDelaySeconds);
        }
    }
}

TEST(ParticklelayScript, TheApiDescriptionListsTheCommandTheHooksAndTheGetters)
{
    const std::string text = script::apiMarkdown(particklelay_script::bindings(), script::Limits{});
    for (const char* fragment : {"# Particklelay scripting API", "### SetTap(tap, { fields })", "assignNextTap",
                                 "OnStart", "GetX", "GetY", "GetTaps", "panEnd", "fadeOut"})
    {
        EXPECT_NE(text.find(fragment), std::string::npos) << fragment;
    }
    (void) script::constantsLua(particklelay_script::bindings());
}

}
