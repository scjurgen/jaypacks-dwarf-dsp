#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <vector>

#include "dsp/Filters/SpectralDelayFilter.h"

namespace jp
{

/**
 * @brief Up to Lanes independent SpectralDelayFilter cascades, run section by section side by side.
 *
 * A section waits for the one before it in its own lane only, so the lanes' chains overlap in the CPU. Each
 * lane has its own coefficient, stretch and section count, taken from a configured SpectralDelayFilter; its
 * output is that filter's. There is no path for a stretch in (1, 2): stepStretched() needs every active lane
 * at 2 or above, stepUnit() at 1. A lane without sections returns 0. Call reset() after changing lanes. The
 * constructor allocates, the steps do not. State is stored as [time][section][lane].
 */
template <size_t Lanes>
class SpectralDelayBank
{
  public:
    using Frame = std::array<float, Lanes>;

    SpectralDelayBank(const size_t maxSections, const float maxStretch)
        : m_maxSections{std::max<size_t>(maxSections, 1)}
        , m_capacity{nextPowerOfTwo(static_cast<size_t>(std::max(maxStretch, 1.f)))}
        , m_line(m_maxSections * m_capacity * Lanes, 0.f)
        , m_state(m_maxSections)
    {
        m_whole.fill(1);
    }

    void setLane(const size_t lane, const SpectralDelayFilter& filter) noexcept
    {
        const float a = filter.coefficient();
        m_a[lane] = a;
        m_oneMinusA2[lane] = 1.f - a * a;
        m_a2[lane] = filter.thiranCoefficient();
        m_whole[lane] = std::clamp<size_t>(filter.wholeSamples(), 1, m_capacity);
        m_sections[lane] = std::min(filter.sections(), m_maxSections);
    }

    void clearLane(const size_t lane) noexcept
    {
        m_sections[lane] = 0;
    }

    /// One sample through the first Active lanes, each at a stretch of 2 or above.
    template <size_t Active>
    [[nodiscard]] Frame stepStretched(const Frame& in) noexcept
    {
        const size_t stride = m_maxSections * Lanes;
        std::array<size_t, Lanes> read{};
        for (size_t lane = 0; lane < Active; ++lane)
        {
            read[lane] = ((m_write - m_whole[lane]) & (m_capacity - 1)) * stride + lane;
        }
        const Frame a = m_a;
        const Frame a2 = m_a2;
        const Frame oneMinusA2 = m_oneMinusA2;
        float* const line = m_line.data();
        float* const written = line + m_write * stride;
        State* const states = m_state.data();
        const Frame out = cascade<Active>(in,
                                          [=](const size_t s, Frame& x) noexcept
                                          {
                                              Frame v{};
                                              for (size_t lane = 0; lane < Active; ++lane)
                                              {
                                                  v[lane] = line[read[lane] + s * Lanes];
                                              }
                                              State state = states[s];
                                              Frame u{};
                                              for (size_t lane = 0; lane < Active; ++lane)
                                              {
                                                  const float carry = state.in[lane] - a2[lane] * state.out[lane];
                                                  const float inner = a2[lane] * v[lane] + carry;
                                                  const float held = oneMinusA2[lane] * inner;
                                                  u[lane] = x[lane] - a[lane] * inner;
                                                  state.in[lane] = v[lane];
                                                  state.out[lane] = inner;
                                                  x[lane] = a[lane] * x[lane] + held;
                                              }
                                              for (size_t lane = 0; lane < Active; ++lane)
                                              {
                                                  written[s * Lanes + lane] = u[lane];
                                              }
                                              states[s] = state;
                                          });
        m_write = (m_write + 1) & (m_capacity - 1);
        return out;
    }

    /// One sample through the first Active lanes, each at stretch 1.
    template <size_t Active>
    [[nodiscard]] Frame stepUnit(const Frame& in) noexcept
    {
        const Frame a = m_a;
        const Frame oneMinusA2 = m_oneMinusA2;
        State* const states = m_state.data();
        return cascade<Active>(in,
                               [=](const size_t s, Frame& x) noexcept
                               {
                                   Frame state = states[s].in;
                                   for (size_t lane = 0; lane < Active; ++lane)
                                   {
                                       const float held = oneMinusA2[lane] * state[lane];
                                       const float u = x[lane] - a[lane] * state[lane];
                                       x[lane] = a[lane] * x[lane] + held;
                                       state[lane] = u;
                                   }
                                   states[s].in = state;
                               });
    }

    void reset() noexcept
    {
        std::fill(m_line.begin(), m_line.end(), 0.f);
        std::fill(m_state.begin(), m_state.end(), State{});
        m_write = 0;
    }

  private:
    struct State
    {
        Frame in{};
        Frame out{};
    };

    /// The ring buffer is indexed with a mask (C++20 has std::bit_ceil for this).
    [[nodiscard]] static size_t nextPowerOfTwo(const size_t n) noexcept
    {
        size_t power{1};
        while (power < n)
        {
            power *= 2;
        }
        return power;
    }

    /// Runs the sections of the longest active lane and taps each lane after its own last one.
    template <size_t Active, typename Section>
    [[nodiscard]] Frame cascade(Frame x, const Section section) noexcept
    {
        static_assert(Active <= Lanes);
        constexpr size_t c_none{std::numeric_limits<size_t>::max()};
        Frame out{};
        size_t s{0};
        while (true)
        {
            size_t tap{c_none};
            for (size_t lane = 0; lane < Active; ++lane)
            {
                tap = m_sections[lane] > s ? std::min(tap, m_sections[lane]) : tap;
            }
            if (tap == c_none)
            {
                return out;
            }
            for (; s < tap; ++s)
            {
                section(s, x);
            }
            for (size_t lane = 0; lane < Active; ++lane)
            {
                out[lane] = m_sections[lane] == tap ? x[lane] : out[lane];
            }
        }
    }

    size_t m_maxSections;
    size_t m_capacity;
    std::vector<float> m_line;
    std::vector<State> m_state;
    std::array<size_t, Lanes> m_sections{};
    std::array<size_t, Lanes> m_whole{};
    Frame m_a{};
    Frame m_a2{};
    Frame m_oneMinusA2{};
    size_t m_write{0};
};

}
