#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "plugins/jaysdrive/JaysDrivePedal.h"

/// What the explore programs of this folder share.
namespace jpdocs
{

using Pedal = jp::JaysDrivePedal;

constexpr double c_fs{48000.0};
constexpr double c_pi{3.14159265358979323846};

using Complex = std::complex<double>;
using Curve = std::vector<std::pair<double, double>>;

struct Pots
{
    float gain{5.0f};
    float treble{5.0f};
    float output{5.0f};
};

/// The pedal's signal path from the same blocks with another oversampling factor (1, 2 or 4) and another way to solve
/// the diodes. With 4 and jp::DriveDiodeSolve its output is the pedal's bit for bit.
template <typename Solve>
class BasicChain
{
  public:
    BasicChain(const size_t factor, const Pots& pots)
        : m_factor{factor}
        , m_kernel{jp::designHalfband<Pedal::c_halfbandTaps>(Pedal::c_halfbandAttenuationDb)}
        , m_up{m_kernel}
        , m_upTwice{m_kernel}
        , m_down{m_kernel}
        , m_downTwice{m_kernel}
    {
        const jp::JaysDriveValues values;
        m_buffer.setValues(values);
        m_input.setValues(values);
        m_stage.setValues(values);
        m_clipper.setValues(values);
        m_summing.setValues(values);
        m_tone.setValues(values);
        m_out.setValues(values);
        const double high = static_cast<double>(factor) * c_fs;
        m_buffer.setSampleRate(c_fs);
        m_input.setSampleRate(high);
        m_stage.setSampleRate(high);
        m_clipper.setSampleRate(high);
        m_summing.setSampleRate(high);
        m_tone.setSampleRate(c_fs);
        m_out.setSampleRate(c_fs);
        const double gain = pots.gain / 10.0f;
        m_input.setGain(gain);
        m_input.update();
        m_stage.setGain(gain);
        m_clipper.setGain(gain);
        m_clipper.update();
        m_tone.setTreble(pots.treble / 10.0f);
        m_out.setLevel(pots.output / 10.0f);
        m_out.update();
        // in base rate samples: none, the pedal's, and that of two pairs of filters plus one sample at twice the rate
        const size_t centre = jp::HalfbandKernel<Pedal::c_halfbandTaps>::c_centre;
        m_dry.assign(factor == 1 ? 0 : factor == 2 ? centre : centre + (centre + 1) / 2, 0.0);
    }

    [[nodiscard]] float process(const float in)
    {
        const double buffered = m_buffer.process(static_cast<double>(in * Pedal::c_inputVolts));
        double summed = 0.0;
        if (m_factor == 1)
        {
            summed = drive(static_cast<float>(buffered));
        }
        else
        {
            float first = 0.0f;
            float second = 0.0f;
            m_up.process(static_cast<float>(buffered), first, second);
            const float a = m_factor == 2 ? drive(first) : twice(first);
            const float b = m_factor == 2 ? drive(second) : twice(second);
            summed = m_down.process(m_held, a);
            m_held = b;
        }
        double dry = buffered;
        if (!m_dry.empty())
        {
            dry = m_dry[m_dryPos];
            m_dry[m_dryPos] = buffered;
            m_dryPos = (m_dryPos + 1) % m_dry.size();
        }
        return static_cast<float>(m_out.process(m_tone.process(summed), dry)) / Pedal::c_outputVolts;
    }

  private:
    [[nodiscard]] float drive(const float buffered)
    {
        const jp::DriveInputNetwork::Out in = m_input.process(buffered);
        const double amplified = m_stage.process(in.gainStageVolts);
        return static_cast<float>(m_summing.process(in.sumAmps + m_clipper.process(buffered, amplified)));
    }

    /// One sample at twice the rate through the second pair of filters, the drive at four times the rate.
    [[nodiscard]] float twice(const float sample)
    {
        float first = 0.0f;
        float second = 0.0f;
        m_upTwice.process(sample, first, second);
        const float a = drive(first);
        const float b = drive(second);
        const float out = m_downTwice.process(m_heldTwice, a);
        m_heldTwice = b;
        // one more sample at twice the rate makes the whole delay a whole number of base rate samples
        const float late = m_late;
        m_late = out;
        return late;
    }

    size_t m_factor;
    jp::HalfbandKernel<Pedal::c_halfbandTaps> m_kernel;
    jp::HalfbandInterpolator<Pedal::c_halfbandTaps> m_up;
    jp::HalfbandInterpolator<Pedal::c_halfbandTaps> m_upTwice;
    jp::HalfbandDecimator<Pedal::c_halfbandTaps> m_down;
    jp::HalfbandDecimator<Pedal::c_halfbandTaps> m_downTwice;
    jp::DriveInputBuffer m_buffer;
    jp::DriveInputNetwork m_input;
    jp::DriveGainStage m_stage;
    jp::BasicDriveClipper<Solve> m_clipper;
    jp::DriveSummingStage m_summing;
    jp::DriveToneStage m_tone;
    jp::DriveOutputNetwork m_out;
    float m_held{0.0f};
    float m_heldTwice{0.0f};
    float m_late{0.0f};
    std::vector<double> m_dry;
    size_t m_dryPos{0};
};

inline double db(const double x)
{
    return 20.0 * std::log10(std::max(x, 1e-12));
}

/// In place radix-2 transform; the size is a power of two.
inline void fft(std::vector<Complex>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
        {
            j ^= bit;
        }
        j ^= bit;
        if (i < j)
        {
            std::swap(a[i], a[j]);
        }
    }
    for (size_t length = 2; length <= n; length <<= 1)
    {
        const Complex step = std::polar(1.0, -2.0 * c_pi / static_cast<double>(length));
        for (size_t start = 0; start < n; start += length)
        {
            Complex w{1.0, 0.0};
            for (size_t k = 0; k < length / 2; ++k)
            {
                const Complex even = a[start + k];
                const Complex odd = a[start + k + length / 2] * w;
                a[start + k] = even + odd;
                a[start + k + length / 2] = even - odd;
                w *= step;
            }
        }
    }
}

inline void plot(std::ofstream& out, const std::string& title, const std::string& labelx, const std::string& labely,
                 const std::string& options = "")
{
    out << "@New plot: title=\"" << title << "\" labelx=\"" << labelx << "\" labely=\"" << labely << "\" " << options
        << "\n";
}

inline void curve(std::ofstream& out, const std::string& name, const Curve& points)
{
    out << "#" << name << "\n";
    for (const auto& [x, y] : points)
    {
        out << x << " " << y << "\n";
    }
}

}
