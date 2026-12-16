#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

#include "dsp/Filters/SpectralDelayFilter.h"

namespace jp
{

namespace detail
{
/// Width floats as one value, in the vector extensions of GCC and clang: the same source gives NEON on the device
/// and the host's vector unit. https://gcc.gnu.org/onlinedocs/gcc/Vector-Extensions.html
template <size_t Width>
struct FloatVector;
template <>
struct FloatVector<2>
{
    typedef float Type __attribute__((vector_size(8)));
};
template <>
struct FloatVector<4>
{
    typedef float Type __attribute__((vector_size(16)));
};
}

/**
 * @brief Up to Lanes independent SpectralDelayFilter cascades, run section by section side by side.
 *
 * A section waits for the one before it in its own lane only, so the lanes of one section run together, as one
 * vector of 2 or 4 floats: stepStretched() and stepUnit() take Active 2 or 4. Each lane has its own coefficient,
 * stretch and section count, taken from a configured SpectralDelayFilter; its output is that filter's. There is no
 * path for a stretch in (1, 2): stepStretched() needs every active lane at 2 or above, stepUnit() at 1. A lane
 * without sections returns 0. Call reset() after changing lanes. The constructor allocates, the steps do not. State
 * is stored as [time][section][lane].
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
        using Vec = typename detail::FloatVector<Active>::Type;
        const size_t stride = m_maxSections * Lanes;
        std::array<size_t, Lanes> read{};
        for (size_t lane = 0; lane < Active; ++lane)
        {
            read[lane] = ((m_write - m_whole[lane]) & (m_capacity - 1)) * stride + lane;
        }
        const Vec a = load<Vec>(m_a.data());
        const Vec a2 = load<Vec>(m_a2.data());
        const Vec oneMinusA2 = load<Vec>(m_oneMinusA2.data());
        float* const line = m_line.data();
        float* const written = line + m_write * stride;
        State* const states = m_state.data();
        const Frame out = cascade<Active>(load<Vec>(in.data()),
                                          [=](const size_t s, Vec& x) noexcept
                                          {
                                              Vec v{};
                                              for (size_t lane = 0; lane < Active; ++lane)
                                              {
                                                  v[lane] = line[read[lane] + s * Lanes];
                                              }
                                              State& state = states[s];
                                              const Vec carry =
                                                  load<Vec>(state.in.data()) - a2 * load<Vec>(state.out.data());
                                              const Vec inner = a2 * v + carry;
                                              const Vec held = oneMinusA2 * inner;
                                              const Vec u = x - a * inner;
                                              store(state.in.data(), v);
                                              store(state.out.data(), inner);
                                              x = a * x + held;
                                              store(written + s * Lanes, u);
                                          });
        m_write = (m_write + 1) & (m_capacity - 1);
        return out;
    }

    /// One sample through the first Active lanes, each at stretch 1.
    template <size_t Active>
    [[nodiscard]] Frame stepUnit(const Frame& in) noexcept
    {
        using Vec = typename detail::FloatVector<Active>::Type;
        const Vec a = load<Vec>(m_a.data());
        const Vec oneMinusA2 = load<Vec>(m_oneMinusA2.data());
        State* const states = m_state.data();
        return cascade<Active>(load<Vec>(in.data()),
                               [=](const size_t s, Vec& x) noexcept
                               {
                                   const Vec state = load<Vec>(states[s].in.data());
                                   const Vec held = oneMinusA2 * state;
                                   const Vec u = x - a * state;
                                   x = a * x + held;
                                   store(states[s].in.data(), u);
                               });
    }

    void reset() noexcept
    {
        std::fill(m_line.begin(), m_line.end(), 0.f);
        std::fill(m_state.begin(), m_state.end(), State{});
        m_write = 0;
    }

  private:
    template <typename Vec>
    [[nodiscard]] static Vec load(const float* from) noexcept
    {
        Vec v;
        std::memcpy(&v, from, sizeof(Vec));
        return v;
    }

    template <typename Vec>
    static void store(float* to, const Vec v) noexcept
    {
        std::memcpy(to, &v, sizeof(Vec));
    }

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
    template <size_t Active, typename Values, typename Section>
    [[nodiscard]] Frame cascade(Values x, const Section section) noexcept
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
