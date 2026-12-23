// Charts of the signal graph behind the lab plugin for documentation/Lab (dsp/Graph/): the LFO waveforms, a timeline
// with what slew and threshold make of it, the envelope follower on a tone burst, and the controller to voltage map.
// The summary checks the sources against theory and that a graph with a wire into a parameter does not depend on how
// the samples are cut into calls. Writes documentation/Plot/PyConPlot.py text files and summary.txt into the
// directory given as first argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Graph/GraphCompiler.h"
#include "dsp/Graph/Nodes/StandardNodes.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr size_t c_tick{32};
constexpr double c_pi{3.14159265358979323846};

const jp::graph::NodeRegistry c_registry = jp::graph::standardNodes();

/// Runs a graph without inputs for length samples, in calls of at most chunk samples that never cross a tick.
std::vector<std::vector<float>> render(const jp::graph::GraphDescription& description, const size_t length,
                                       const size_t chunk = c_tick)
{
    jp::graph::CompileResult result = jp::graph::GraphCompiler::compile(description, c_registry, c_tick, c_fs);
    if (result.graph == nullptr)
    {
        std::cerr << result.error << "\n";
        std::exit(1);
    }
    std::vector<std::vector<float>> out(description.outputs.size(), std::vector<float>(length));
    for (size_t done = 0; done < length;)
    {
        const size_t toTick = c_tick - done % c_tick;
        const size_t n = std::min({chunk, toTick, length - done});
        std::vector<float*> to;
        for (auto& channel : out)
        {
            to.push_back(channel.data() + done);
        }
        result.graph->process(nullptr, to.data(), n, done % c_tick == 0);
        done += n;
    }
    return out;
}

void curve(std::ofstream& out, const std::string& name, const std::vector<float>& signal, const size_t step)
{
    out << "#" << name << "\n";
    for (size_t i = 0; i < signal.size(); i += step)
    {
        out << static_cast<double>(i) * 1000.0 / c_fs << " " << signal[i] << "\n";
    }
}

jp::graph::GraphDescription single(const std::string& type, std::vector<std::pair<std::string, float>> parameters)
{
    jp::graph::GraphDescription d;
    d.outputs = {"out"};
    d.nodes = {{"node", type, std::move(parameters), {}}};
    d.connections = {{"node", "out"}};
    return d;
}

void writeLfo(const std::string& dir)
{
    const std::array<std::string, 8> names{"Sine",  "Triangle",   "Saw",      "Square",
                                           "Noise", "SampleHold", "FlipFlop", "Brown"};
    std::ofstream out(dir + "/lab_lfo.txt");
    for (const int wave : {0, 1, 2, 3, 5, 7})
    {
        out << "@New plot: title=\"" << names[static_cast<size_t>(wave)]
            << " at 5 Hz\" labelx=\"ms\" labely=\"output\"\n";
        curve(out, names[static_cast<size_t>(wave)],
              render(single("Lfo", {{"rate", 5.0f}, {"wave", static_cast<float>(wave)}}), 19200)[0], 48);
    }
}

jp::graph::GraphDescription shaped()
{
    jp::graph::GraphDescription d;
    d.outputs = {"o1", "o2", "o3"};
    d.nodes = {{"line", "Timeline", {}, {{0.0f, 0.0f}, {50.0f, 0.0f}, {50.0f, 8.0f}, {200.0f, 8.0f}, {400.0f, 0.0f}}},
               {"slewed", "Slew", {{"ms", 40.0f}}, {}},
               {"gate", "Threshold", {{"on", 6.0f}, {"off", 2.0f}, {"high", 10.0f}}, {}}};
    d.connections = {{"line", "o1"}, {"line", "slewed"}, {"slewed", "o2"}, {"slewed", "gate"}, {"gate", "o3"}};
    return d;
}

void writeShaping(const std::string& dir)
{
    std::ofstream out(dir + "/lab_cv.txt");
    out << "@New plot: title=\"Timeline, Slew 40 ms, Threshold 6 and 2 V\" labelx=\"ms\" labely=\"V\"\n";
    const auto cv = render(shaped(), 24000);
    curve(out, "Timeline", cv[0], 48);
    curve(out, "Slew", cv[1], 48);
    curve(out, "Threshold", cv[2], 48);

    jp::graph::GraphDescription burst;
    burst.outputs = {"o1", "o2"};
    burst.nodes = {
        {"level", "Timeline", {}, {{0.0f, 0.0f}, {20.0f, 0.0f}, {20.0f, 1.0f}, {80.0f, 1.0f}, {80.0f, 0.0f}}},
        {"sine", "Sine", {{"freq", 200.0f}, {"level", -6.0f}}, {}},
        {"tone", "Multiply", {}, {}},
        {"envelope", "Envelope", {{"attack", 5.0f}, {"release", 100.0f}}, {}}};
    burst.connections = {
        {"sine", "tone.a"}, {"level", "tone.b"}, {"tone", "o1"}, {"tone", "envelope"}, {"envelope", "o2"}};
    out << "@New plot: title=\"Envelope, attack 5 ms, release 100 ms\" labelx=\"ms\" labely=\"full scale\"\n";
    const auto audio = render(burst, 9600);
    curve(out, "Tone", audio[0], 8);
    curve(out, "Envelope", audio[1], 8);
}

void writeController(const std::string& dir)
{
    std::ofstream out(dir + "/lab_midi.txt");
    out << "@New plot: title=\"Controller to voltage, 0 to 10 V\" labelx=\"controller value\" labely=\"V\"\n";
    out << "#CcCv\n";
    for (int v = 0; v < 128; ++v)
    {
        out << v << " " << 10.0 * jp::graph::positionOf7Bit(v) << "\n";
    }
    out << "#value / 128\n";
    for (int v = 0; v < 128; ++v)
    {
        out << v << " " << 10.0 * v / 128.0 << "\n";
    }
}

void writeSummary(const std::string& dir)
{
    std::ofstream summary(dir + "/summary.txt");

    const auto sine = render(single("Sine", {{"freq", 1000.0f}, {"level", 0.0f}}), 480000)[0];
    double error = 0.0;
    for (size_t i = 0; i < sine.size(); ++i)
    {
        error = std::max(error, std::abs(sine[i] - std::sin(2.0 * c_pi * 1000.0 * static_cast<double>(i) / c_fs)));
    }
    summary << "Sine 1 kHz, 10 s: largest difference from sin " << error << "\n";

    const auto noise = render(single("Noise", {{"level", 0.0f}}), 480000)[0];
    double sum = 0.0;
    double squares = 0.0;
    for (const float x : noise)
    {
        sum += x;
        squares += static_cast<double>(x) * x;
    }
    const double count = static_cast<double>(noise.size());
    summary << "Noise 0 dBFS, 10 s: mean " << sum / count << ", RMS " << std::sqrt(squares / count)
            << " (uniform: " << 1.0 / std::sqrt(3.0) << ")\n";

    const auto cv = render(shaped(), 24000);
    size_t reached = 2400; // the step of the timeline is at 50 ms
    while (reached < cv[1].size() && cv[1][reached] < 7.2f)
    {
        ++reached;
    }
    summary << "Slew 40 ms: 90 % of the step after " << static_cast<double>(reached - 2400) * 1000.0 / c_fs << " ms\n";

    jp::graph::GraphDescription swept = single("Sine", {{"level", 0.0f}});
    swept.nodes.push_back({"rate", "Lfo", {{"rate", 3.0f}, {"amplitude", 400.0f}, {"offset", 500.0f}}, {}});
    swept.connections.push_back({"rate", "node.freq"});
    const bool same = render(swept, 48000, c_tick)[0] == render(swept, 48000, 7)[0];
    summary << "Frequency of a sine wired to an LFO, calls of 32 and of 7 samples: "
            << (same ? "identical" : "different") << "\n";
}

}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: LabExplore OUTDIR\n";
        return 1;
    }
    const std::string dir = argv[1];
    writeLfo(dir);
    writeShaping(dir);
    writeController(dir);
    writeSummary(dir);
    return 0;
}
