// Charts of jp::StrangersGhostPedal (plugins/strangersghost/StrangersGhostPedal.h) for documentation/StrangersGhost:
// what an impulse on the aux gives at its three entry points (response and echo density), and a change of the entry
// point under a held tone. Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory
// given as argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "plugins/strangersghost/StrangersGhostPedal.h"
#include "tests/unit/TestHelpers.h"

namespace
{
using Pedal = jp::StrangersGhostPedal;
constexpr double c_pi{3.14159265358979323846};
constexpr float c_fs{48000.0f};
constexpr std::array<const char*, 3> c_names{"before the pre-delay", "before the diffuser", "into the tank"};

/// Left output for a signal on the aux alone; `before` is called ahead of every block of 128.
template <typename Before>
std::vector<float> run(Pedal& pedal, const std::vector<float>& aux, Before&& before)
{
    const std::vector<float> silent(aux.size(), 0.0f);
    std::vector<float> left(aux.size());
    std::vector<float> right(aux.size());
    pedal.reset();
    for (size_t pos = 0; pos < aux.size(); pos += 128)
    {
        before(pos / 128);
        const float* in[3] = {silent.data() + pos, silent.data() + pos, aux.data() + pos};
        float* out[2] = {left.data() + pos, right.data() + pos};
        pedal.process(in, out, std::min<size_t>(128, aux.size() - pos));
    }
    return left;
}

std::unique_ptr<Pedal> wetOnly(const int point)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setDry(Pedal::c_muteDb);
    pedal->setWet(0.0f);
    pedal->setAuxInto(static_cast<float>(point));
    return pedal;
}

/// Normalised echo density (Abel and Huang) in a window of 2 * half samples around centre.
double echoDensity(const std::vector<float>& x, const size_t centre, const size_t half)
{
    double power = 0.0;
    for (size_t i = centre - half; i < centre + half; ++i)
    {
        power += static_cast<double>(x[i]) * x[i];
    }
    const double deviation = std::sqrt(power / static_cast<double>(2 * half));
    size_t outside = 0;
    for (size_t i = centre - half; i < centre + half; ++i)
    {
        outside += std::abs(static_cast<double>(x[i])) > deviation ? 1 : 0;
    }
    return static_cast<double>(outside) / static_cast<double>(2 * half) / 0.3173;
}
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "usage: StrangersGhostExplore OUTPUT_DIR\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(1);
    std::ofstream response(dir + "/sg_impulse.txt");
    std::ofstream density(dir + "/sg_density.txt");
    density << "@New plot: title=\"Normalised echo density of the aux's response\" labelx=\"time (ms)\" "
               "labely=\"echo density\" miny=0 maxy=1.2\n";
    std::vector<float> click(48000, 0.0f);
    click[0] = 1.0f;
    for (int point = 0; point < 3; ++point)
    {
        const std::string name = c_names[static_cast<size_t>(point)];
        const auto pedal = wetOnly(point);
        const auto out = run(*pedal, click, [](size_t) {});
        const auto first = std::find_if(out.begin(), out.end(), [](const float y) { return y != 0.0f; });
        double peak = 0.0;
        for (const float y : out)
        {
            peak = std::max(peak, std::abs(static_cast<double>(y)));
        }
        response << "@New plot: title=\"Impulse on the aux " << name
                 << "\" labelx=\"time (ms)\" labely=\"left\" miny=-0.3 maxy=0.3\n#" << name << "\n";
        for (size_t i = 0; i < 9600; ++i)
        {
            response << 1000.0 * static_cast<double>(i) / c_fs << " " << out[i] << "\n";
        }
        density << "#" << name << "\n";
        double reached = -1.0;
        for (size_t centre = 480; centre < 24000; centre += 120)
        {
            const double d = echoDensity(out, centre, 480);
            density << 1000.0 * static_cast<double>(centre) / c_fs << " " << d << "\n";
            if (reached < 0.0 && d >= 0.9)
            {
                reached = 1000.0 * static_cast<double>(centre) / c_fs;
            }
        }
        summary << name << ": first sample at " << 1000.0 * static_cast<double>(first - out.begin()) / c_fs
                << " ms, peak " << 20.0 * std::log10(peak) << " dBFS, echo density 0.9 at " << reached << " ms\n";
    }

    // a 237 Hz tone on the aux, the entry point changed every second
    std::vector<float> tone(48000 * 4);
    for (size_t i = 0; i < tone.size(); ++i)
    {
        tone[i] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 237.0 * static_cast<double>(i) / c_fs));
    }
    const auto pedal = wetOnly(0);
    const auto changed = run(*pedal, tone,
                             [&pedal](const size_t block)
                             {
                                 if (block % 375 == 0)
                                 {
                                     pedal->setAuxInto(static_cast<float>((block / 375) % 3));
                                 }
                             });
    std::ofstream change(dir + "/sg_switch.txt");
    change << "@New plot: title=\"237 Hz on the aux, entry point changed every second\" labelx=\"time (s)\" "
              "labely=\"left\"\n#output\n";
    for (size_t i = 0; i < changed.size(); i += 16)
    {
        change << static_cast<double>(i) / c_fs << " " << changed[i] << "\n";
    }
    const std::vector<float> part(changed.begin() + 48000, changed.begin() + 48000 + 131072);
    summary << "Energy above 5 kHz through two changes of the entry point: "
            << jp::test::highBandEnergyDb(part, 5000.0, c_fs) << " dB\n";
    return 0;
}
