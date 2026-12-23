// The Lab bindings: the tables, the node commands against the node types of dsp/Graph, and the binder that turns the
// calls of a load into a graph.

#include <cstddef>
#include <gtest/gtest.h>
#include <string>

#include "plugins/lab/LabScript.h"
#include "scripting/BindingCheck.h"

namespace jp::test
{

TEST(LabBindings, TheTablesHaveNoMistake)
{
    EXPECT_EQ(script::checkBindings(lab_script::bindings()), "");
    EXPECT_STREQ(lab_script::c_commands[lab_script::c_pointCommand].name, "Point");
    EXPECT_STREQ(lab_script::c_commands[lab_script::c_connectCommand].name, "Connect");
    EXPECT_STREQ(lab_script::c_commands[lab_script::c_setCommand].name, "Set");
    EXPECT_STREQ(lab_script::c_commands[lab_script::c_readCommand].name, "Read");
    EXPECT_STREQ(lab_script::c_commands[lab_script::c_timerCommandBase].name, "SetTimer");
    EXPECT_EQ(lab_script::c_commands.size(), lab_script::c_timerCommandBase + 2);
}

TEST(LabBindings, TheMidiCommandsAreThoseOfMidiScriptInItsOrder)
{
    for (size_t i = 0; lab_script::c_midiCommandBase + i < lab_script::c_timerCommandBase; ++i)
    {
        const script::CommandSpec& mine = lab_script::c_commands[lab_script::c_midiCommandBase + i];
        const script::CommandSpec& theirs = midi_script::c_commands[i];
        EXPECT_STREQ(mine.name, theirs.name);
        EXPECT_EQ(mine.args, theirs.args) << mine.name;
        EXPECT_EQ(mine.argCount, theirs.argCount) << mine.name;
        EXPECT_EQ(mine.fields, theirs.fields) << mine.name;
        EXPECT_EQ(mine.fieldCount, theirs.fieldCount) << mine.name;
    }
}

TEST(LabBindings, TheHooksOfMidiScriptAreAtTheSameIndex)
{
    for (size_t i = 0; i < 7; ++i)
    {
        EXPECT_STREQ(lab_script::c_hooks[i].name, midi_script::c_hooks[i].name);
    }
}

TEST(LabBindings, EveryNodeTypeHasACommandWithItsParametersAndDefaults)
{
    const graph::NodeRegistry registry = graph::standardNodes();
    for (size_t command = 0; command < lab_script::c_pointCommand; ++command)
    {
        const script::CommandSpec& spec = lab_script::c_commands[command];
        const graph::NodeType* type = registry.find(spec.name);
        ASSERT_NE(type, nullptr) << spec.name;
        ASSERT_EQ(spec.fieldCount, type->parameters.size()) << spec.name;
        for (size_t field = 0; field < spec.fieldCount; ++field)
        {
            const int parameter = type->parameterIndex(spec.fields[field].name);
            ASSERT_GE(parameter, 0) << spec.name << "." << spec.fields[field].name;
            EXPECT_FLOAT_EQ(static_cast<float>(spec.fields[field].defaultValue),
                            type->parameters[static_cast<size_t>(parameter)].defaultValue)
                << spec.name << "." << spec.fields[field].name;
        }
    }
}

}
