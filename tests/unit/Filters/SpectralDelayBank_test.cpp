#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <vector>

#include "dsp/Filters/SpectralDelayBank.h"

namespace jp::test
{

namespace
{
constexpr size_t c_maxSections{60};
constexpr float c_maxStretch{17.f};

struct Setting
{
    size_t sections;
    float coefficient;
    float stretch;
};

SpectralDelayFilter makeFilter(const Setting& setting)
{
    SpectralDelayFilter filter{c_maxSections, c_maxStretch};
    filter.setSections(setting.sections);
    filter.setCoefficient(setting.coefficient);
    filter.setStretch(setting.stretch);
    return filter;
}

float signal(const size_t n, const size_t lane)
{
    const auto t = static_cast<float>(n);
    return std::sin(0.031f * t * static_cast<float>(lane + 1)) + (n % 89 == lane ? 1.f : 0.f);
}

/// Runs the bank against one filter per active lane.
template <size_t Active, bool Unit>
void expectLanesToMatchFilters(const std::array<Setting, Active>& settings)
{
    SpectralDelayBank<4> sut{c_maxSections, c_maxStretch};
    std::vector<SpectralDelayFilter> filters;
    for (size_t lane = 0; lane < Active; ++lane)
    {
        filters.push_back(makeFilter(settings[lane]));
        sut.setLane(lane, filters[lane]);
    }
    for (size_t n = 0; n < 2000; ++n)
    {
        SpectralDelayBank<4>::Frame in{};
        for (size_t lane = 0; lane < Active; ++lane)
        {
            in[lane] = signal(n, lane);
        }
        SpectralDelayBank<4>::Frame out{};
        if constexpr (Unit)
        {
            out = sut.stepUnit<Active>(in);
        }
        else
        {
            out = sut.stepStretched<Active>(in);
        }
        for (size_t lane = 0; lane < Active; ++lane)
        {
            ASSERT_NEAR(out[lane], filters[lane].process(in[lane]), 1e-5f) << "sample " << n << ", lane " << lane;
        }
    }
}
}

TEST(SpectralDelayBankTest, StretchedLanesEqualTheirFilters)
{
    expectLanesToMatchFilters<4, false>(
        {Setting{60, 0.62f, 5.65f}, Setting{40, 0.5f, 2.f}, Setting{60, -0.6f, 16.f}, Setting{17, 0.7f, 7.3f}});
    expectLanesToMatchFilters<2, false>({Setting{30, 0.62f, 6.2f}, Setting{50, 0.62f, 3.4f}});
}

TEST(SpectralDelayBankTest, UnitLanesEqualTheirFilters)
{
    expectLanesToMatchFilters<4, true>(
        {Setting{60, -0.6f, 1.f}, Setting{40, 0.5f, 1.f}, Setting{1, -0.9f, 1.f}, Setting{33, 0.3f, 1.f}});
    expectLanesToMatchFilters<2, true>({Setting{20, -0.6f, 1.f}, Setting{20, -0.6f, 1.f}});
}

TEST(SpectralDelayBankTest, ClearedLaneReturnsZero)
{
    SpectralDelayBank<4> sut{c_maxSections, c_maxStretch};
    const auto filter = makeFilter({20, 0.6f, 4.3f});
    sut.setLane(0, filter);
    sut.setLane(1, filter);
    sut.clearLane(1);
    for (size_t n = 0; n < 200; ++n)
    {
        EXPECT_EQ(sut.stepStretched<2>({1.f, 1.f})[1], 0.f);
    }
}

TEST(SpectralDelayBankTest, ResetClearsTheState)
{
    SpectralDelayBank<4> sut{c_maxSections, c_maxStretch};
    const auto filter = makeFilter({30, 0.6f, 4.3f});
    sut.setLane(0, filter);
    sut.setLane(1, filter);
    for (size_t n = 0; n < 500; ++n)
    {
        static_cast<void>(sut.stepStretched<2>({signal(n, 0), signal(n, 1)}));
    }
    sut.reset();
    for (size_t n = 0; n < 500; ++n)
    {
        const auto out = sut.stepStretched<2>({});
        EXPECT_EQ(out[0], 0.f);
        EXPECT_EQ(out[1], 0.f);
    }
}

}
