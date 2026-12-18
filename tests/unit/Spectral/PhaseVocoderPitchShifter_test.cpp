#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>

#include "dsp/Analysis/ToneFit.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Spectral/PhaseVocoderPitchShifter.h"
#include "tests/unit/TestHelpers.h"

namespace
{

constexpr double c_sampleRate{48000.0};
constexpr size_t c_hop{jp::PhaseVocoderPitchShifter<1>::c_hop};

/// One hop in, one hop out: the output of the hop before, so c_hop behind the analysis.
void hopThrough(jp::PhaseVocoderPitchShifter<1>& shifter, const float* in, const float semitones, float* out)
{
    shifter.setSemitones(0, semitones);
    shifter.process(in, {out}, c_hop);
}

/// Sine of amplitude 0.5 through one voice, the first quarter second dropped.
std::vector<float> shiftSine(const size_t frames, const double hz, const float semitones, const size_t blocks = 500)
{
    jp::PhaseVocoderPitchShifter<1> shifter(frames);
    std::vector<float> out;
    std::array<float, c_hop> in{};
    std::array<float, c_hop> block{};
    size_t n = 0;
    for (size_t b = 0; b < blocks; ++b)
    {
        for (float& x : in)
        {
            x = static_cast<float>(0.5 * std::sin(2.0 * jp::test::c_pi * hz * static_cast<double>(n++) / c_sampleRate));
        }
        hopThrough(shifter, in.data(), semitones, block.data());
        if (b >= 94)
        {
            out.insert(out.end(), block.begin(), block.end());
        }
    }
    return out;
}

/// The method written out bin by bin, without the shortcuts of the header: phase and frequency of
/// every bin, a synthesis phase per bin and a cosine and sine for each.
class ReferenceVocoder
{
  public:
    explicit ReferenceVocoder(const size_t frames)
        : m_size(c_hop * frames)
        , m_hops(frames, c_hop)
        , m_previous(m_size / 2, 0.f)
        , m_synthesis(m_size / 2, 0.f)
        , m_history(m_size, 0.f)
        , m_overlapAdd(m_size * 3, 0.f)
        , m_setup(pffft_new_setup(static_cast<int>(m_size), PFFFT_REAL))
        , m_time(static_cast<float*>(pffft_aligned_malloc(m_size * sizeof(float))))
        , m_spectrum(static_cast<float*>(pffft_aligned_malloc(m_size * sizeof(float))))
    {
    }

    ~ReferenceVocoder()
    {
        pffft_aligned_free(m_spectrum);
        pffft_aligned_free(m_time);
        pffft_destroy_setup(m_setup);
    }

    ReferenceVocoder(const ReferenceVocoder&) = delete;
    ReferenceVocoder& operator=(const ReferenceVocoder&) = delete;

    void process(const float* input, const float semitones, float* output)
    {
        constexpr float pi = 3.14159265358979323846f;
        const auto window = [this](const size_t n)
        { return 0.5f * (1.f - std::cos(2.f * pi / static_cast<float>(m_size - 1) * static_cast<float>(n))); };
        const auto wrap = [](const float a) { return a - 2.f * pi * std::round(a / (2.f * pi)); };

        std::copy(m_history.begin() + c_hop, m_history.end(), m_history.begin());
        std::copy(input, input + c_hop, m_history.end() - c_hop);
        for (size_t n = 0; n < m_size; ++n)
        {
            m_time[n] = m_history[n] * window(n);
        }
        pffft_transform_ordered(m_setup, m_time, m_spectrum, nullptr, PFFFT_FORWARD);

        const size_t bins = m_size / 2;
        std::vector<float> magnitude(bins, 0.f);
        std::vector<float> phase(bins, 0.f);
        std::vector<float> frequency(bins, 0.f);
        for (size_t k = 1; k < bins; ++k)
        {
            magnitude[k] = std::hypot(m_spectrum[2 * k], m_spectrum[2 * k + 1]);
            phase[k] = std::atan2(m_spectrum[2 * k + 1], m_spectrum[2 * k]);
            const float centre = 2.f * pi * static_cast<float>(k) / static_cast<float>(m_size);
            frequency[k] = centre + wrap(phase[k] - m_previous[k] - centre * c_hop) / c_hop;
            m_previous[k] = phase[k];
        }

        const double exact = c_hop * std::exp2(static_cast<double>(semitones) / 12.0);
        const auto lead = static_cast<float>(m_fraction);
        m_fraction += exact;
        const auto hop = static_cast<size_t>(std::lround(m_fraction));
        m_fraction -= static_cast<double>(hop);
        const size_t advance = m_hops.back();
        m_hops.erase(m_hops.begin());
        m_hops.push_back(hop);
        size_t offset = 0;
        for (size_t i = 0; i + 1 < m_hops.size(); ++i)
        {
            offset += m_hops[i];
        }

        std::vector<size_t> peaks;
        for (size_t k = 1; k < bins; ++k)
        {
            if (magnitude[k] > magnitude[k - 1] && magnitude[k] >= (k + 1 < bins ? magnitude[k + 1] : 0.f))
            {
                peaks.push_back(k);
            }
        }
        const std::vector<float> before = m_synthesis;
        std::fill(m_spectrum, m_spectrum + m_size, 0.f);
        size_t k = 1;
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const size_t peak = peaks[i];
            const size_t last = i + 1 < peaks.size() ? (peak + peaks[i + 1]) / 2 : bins - 1;
            const float peakPhase = before[peak] + static_cast<float>(advance) * frequency[peak];
            for (; k <= last; ++k)
            {
                m_synthesis[k] = wrap(peakPhase + phase[k] - phase[peak]);
                m_spectrum[2 * k] = magnitude[k] * std::cos(m_synthesis[k]);
                m_spectrum[2 * k + 1] = magnitude[k] * std::sin(m_synthesis[k]);
            }
        }
        for (size_t bin = 1; bin < bins; ++bin)
        {
            if (static_cast<double>(bin) * exact / c_hop >= static_cast<double>(bins))
            {
                m_spectrum[2 * bin] = 0.f;
                m_spectrum[2 * bin + 1] = 0.f;
            }
        }
        pffft_transform_ordered(m_setup, m_spectrum, m_time, nullptr, PFFFT_BACKWARD);
        const auto scale = static_cast<float>(8.0 * exact / (3.0 * static_cast<double>(m_size * m_size)));
        for (size_t n = 0; n < m_size; ++n)
        {
            m_overlapAdd[offset + n] += m_time[n] * window(n) * scale;
        }
        const auto ratio = static_cast<float>(exact / c_hop);
        for (size_t n = 0; n < c_hop; ++n)
        {
            const float position = static_cast<float>(offset) + lead + static_cast<float>(n) * ratio;
            const auto index = static_cast<size_t>(position);
            const float fraction = position - static_cast<float>(index);
            output[n] = m_overlapAdd[index] + (m_overlapAdd[index + 1] - m_overlapAdd[index]) * fraction;
        }
        m_overlapAdd.erase(m_overlapAdd.begin(), m_overlapAdd.begin() + static_cast<std::ptrdiff_t>(m_hops.front()));
        m_overlapAdd.resize(m_size * 3, 0.f);
    }

  private:
    size_t m_size;
    std::vector<size_t> m_hops;
    std::vector<float> m_previous;
    std::vector<float> m_synthesis;
    std::vector<float> m_history;
    std::vector<float> m_overlapAdd;
    double m_fraction{0.0};
    PFFFT_Setup* m_setup;
    float* m_time;
    float* m_spectrum;
};

struct Tone
{
    double cents;   ///< error against the wanted frequency
    double levelDb; ///< of the whole output against the input
    double snrDb;   ///< fitted sine against everything else
};

/// Fits the strongest sine within 30 cents of the wanted frequency.
Tone measure(const std::vector<float>& signal, const double wantedHz)
{
    const auto fit = [&signal](const double hz)
    {
        jp::ToneFit tone(hz, c_sampleRate);
        tone.add(signal.data(), signal.size());
        return tone.result();
    };
    double best = 0.0;
    double bestAmplitude = -1.0;
    for (double cents = -30.0; cents <= 30.0; cents += 0.25)
    {
        const double amplitude = fit(wantedHz * std::exp2(cents / 1200.0)).amplitude;
        if (amplitude > bestAmplitude)
        {
            bestAmplitude = amplitude;
            best = cents;
        }
    }
    double energy = 0.0;
    for (const float x : signal)
    {
        energy += static_cast<double>(x) * x;
    }
    const auto r = fit(wantedHz * std::exp2(best / 1200.0));
    return {best, jp::test::toDb(std::sqrt(energy / static_cast<double>(signal.size())) / (0.5 / std::sqrt(2.0))),
            jp::test::toDb(r.amplitude / std::sqrt(2.0) / r.residualRms)};
}

}

TEST(PhaseVocoder, PitchLevelAndResidual)
{
    for (const size_t frames : {6u, 8u, 10u})
    {
        for (const double hz : {110.0, 440.0, 3000.0})
        {
            for (const float semitones : {0.f, -0.05f, -0.1f, -5.f, -7.f, -11.99f, -12.f, 0.1f, 5.f, 7.f, 12.f})
            {
                const Tone t = measure(shiftSine(frames, hz, semitones), hz * std::exp2(semitones / 12.0));
                std::printf("[ vocoder  ] frames %2zu %6.0f Hz %7.2f st: %6.2f cents %6.2f dB SNR %5.1f dB\n", frames,
                            hz, semitones, t.cents, t.levelDb, t.snrDb);
                // measured: at least 40.3 dB (3 kHz, linear interpolation), the pitch to the 0.25 cent step
                EXPECT_LE(std::abs(t.cents), 0.25);
                EXPECT_GT(t.snrDb, 38.0);
                EXPECT_GT(t.levelDb, -0.3);
                EXPECT_LT(t.levelDb, 0.1);
            }
        }
    }
}

TEST(PhaseVocoder, SilenceStaysSilent)
{
    jp::PhaseVocoderPitchShifter<1> shifter(6);
    const std::array<float, c_hop> in{};
    std::array<float, c_hop> out{};
    for (int b = 0; b < 100; ++b)
    {
        hopThrough(shifter, in.data(), -7.f, out.data());
        for (const float y : out)
        {
            ASSERT_EQ(y, 0.f);
        }
    }
}

TEST(PhaseVocoder, ShiftOutsideTheRangeIsClamped)
{
    EXPECT_EQ(shiftSine(6, 440.0, 30.f, 200), shiftSine(6, 440.0, 12.f, 200));
    EXPECT_EQ(shiftSine(6, 440.0, -30.f, 200), shiftSine(6, 440.0, -12.f, 200));
}

TEST(PhaseVocoder, VoicesShareOneAnalysisAndResetRepeats)
{
    jp::PhaseVocoderPitchShifter<2> both(8);
    jp::PhaseVocoderPitchShifter<1> alone(8);
    both.setSemitones(0, -3.f);
    both.setSemitones(1, -8.f);
    std::array<float, c_hop> in{};
    std::array<float, c_hop> a{};
    std::array<float, c_hop> b{};
    std::array<float, c_hop> c{};
    std::array<std::vector<float>, 2> runs;
    for (auto& run : runs)
    {
        jp::Random random(7);
        for (int i = 0; i < 200; ++i)
        {
            for (float& x : in)
            {
                x = random.uniform() - 0.5f;
            }
            both.process(in.data(), {a.data(), b.data()}, c_hop);
            hopThrough(alone, in.data(), -8.f, c.data());
            ASSERT_EQ(b, c);
            run.insert(run.end(), a.begin(), a.end());
        }
        both.reset();
        alone.reset();
    }
    EXPECT_EQ(runs[0], runs[1]);
}

TEST(PhaseVocoder, NoiseKeepsItsLevelAndStaysBounded)
{
    for (const size_t frames : {6u, 8u, 10u})
    {
        jp::PhaseVocoderPitchShifter<1> shifter(frames);
        jp::Random random(3);
        std::array<float, c_hop> in{};
        std::array<float, c_hop> out{};
        double inEnergy = 0.0;
        double outEnergy = 0.0;
        float peak = 0.f;
        for (int b = 0; b < 4000; ++b)
        {
            for (float& x : in)
            {
                x = random.uniform() - 0.5f;
            }
            hopThrough(shifter, in.data(), -5.f, out.data());
            for (size_t i = 0; i < c_hop; ++i)
            {
                inEnergy += static_cast<double>(in[i]) * in[i];
                outEnergy += static_cast<double>(out[i]) * out[i];
                peak = std::max(peak, std::abs(out[i]));
            }
        }
        const double level = 10.0 * std::log10(outEnergy / inEnergy);
        std::printf("[ vocoder  ] frames %2zu noise -5 st: %6.2f dB peak %5.2f\n", frames, level, peak);
        EXPECT_LT(peak, 2.f);
        EXPECT_GT(level, -12.0);
        EXPECT_LT(level, 3.0);
    }
}

TEST(PhaseVocoder, LatencyIsTheWindow)
{
    for (const size_t frames : {6u, 8u, 10u})
    {
        jp::PhaseVocoderPitchShifter<1> shifter(frames);
        jp::Random random(11);
        std::vector<float> in(c_hop * 400);
        std::vector<float> out(in.size());
        for (float& x : in)
        {
            x = random.uniform() - 0.5f;
        }
        for (size_t at = 0; at < in.size(); at += c_hop)
        {
            hopThrough(shifter, in.data() + at, 0.f, out.data() + at);
        }
        size_t best = 0;
        double bestSum = 0.0;
        for (size_t lag = 0; lag < 2000; ++lag)
        {
            double sum = 0.0;
            for (size_t i = 4000; i < 40000; ++i)
            {
                sum += static_cast<double>(out[i + lag]) * in[i];
            }
            if (sum > bestSum)
            {
                bestSum = sum;
                best = lag;
            }
        }
        std::printf("[ vocoder  ] frames %2zu latency %4zu samples\n", frames, best);
        EXPECT_EQ(best, c_hop * frames);
        EXPECT_EQ(shifter.latency(), c_hop * frames);
    }
}

TEST(PhaseVocoder, WhatWouldLandAboveNyquistDoesNotFoldBack)
{
    for (const size_t frames : {8u, 10u})
    {
        for (const double hz : {13000.0, 15000.0, 20000.0})
        {
            const std::vector<float> out = shiftSine(frames, hz, 12.f, 200);
            double energy = 0.0;
            for (size_t i = out.size() / 2; i < out.size(); ++i)
            {
                energy += static_cast<double>(out[i]) * out[i];
            }
            const double db = 10.0 * std::log10(energy / (static_cast<double>(out.size() / 2) * 0.125) + 1e-30);
            std::printf("[ vocoder  ] frames %2zu %6.0f Hz up an octave: %6.1f dB\n", frames, hz, db);
            EXPECT_LT(db, -50.0);
        }
    }
}

TEST(PhaseVocoder, SweepingThePitchStaysBounded)
{
    jp::PhaseVocoderPitchShifter<1> shifter(6);
    std::array<float, c_hop> in{};
    std::array<float, c_hop> out{};
    size_t n = 0;
    for (int b = 0; b < 3000; ++b)
    {
        for (float& x : in)
        {
            x = static_cast<float>(0.5 * std::sin(2.0 * jp::test::c_pi * 440.0 * static_cast<double>(n++) / 48000.0));
        }
        hopThrough(shifter, in.data(), 12.f * std::sin(static_cast<float>(b) * 0.02f), out.data());
        for (const float y : out)
        {
            ASSERT_LT(std::abs(y), 1.f);
        }
    }
}

TEST(PhaseVocoder, SameOutputAsTheMethodWrittenOutBinByBin)
{
    // a sine, a three note saw chord and noise; the pitch changes on the way
    for (const size_t frames : {6u, 8u, 10u})
    {
        for (int kind = 0; kind < 3; ++kind)
        {
            jp::PhaseVocoderPitchShifter<1> shifter(frames);
            ReferenceVocoder reference(frames);
            jp::Random random(5);
            std::array<float, c_hop> in{};
            std::array<float, c_hop> out{};
            std::array<float, c_hop> expected{};
            double difference = 0.0;
            double energy = 0.0;
            size_t n = 0;
            for (int b = 0; b < 1500; ++b)
            {
                for (float& x : in)
                {
                    const double seconds = static_cast<double>(n++) / c_sampleRate;
                    if (kind == 0)
                    {
                        x = static_cast<float>(0.5 * std::sin(2.0 * jp::test::c_pi * 440.0 * seconds));
                    }
                    else if (kind == 1)
                    {
                        x = 0.f;
                        for (const double hz : {146.83, 220.0, 369.99})
                        {
                            x += static_cast<float>(0.15 * (2.0 * std::fmod(hz * seconds, 1.0) - 1.0));
                        }
                    }
                    else
                    {
                        x = random.uniform() - 0.5f;
                    }
                }
                const float semitones = b < 500 ? -5.f : b < 1000 ? 7.f : -12.f + static_cast<float>(b % 100) * 0.24f;
                hopThrough(shifter, in.data(), semitones, out.data()); // the hop before
                for (size_t i = 0; i < c_hop; ++i)
                {
                    difference += std::pow(static_cast<double>(out[i]) - expected[i], 2);
                    energy += static_cast<double>(expected[i]) * expected[i];
                }
                reference.process(in.data(), semitones, expected.data());
            }
            const double db = 10.0 * std::log10(difference / energy + 1e-30);
            std::printf("[ vocoder  ] frames %2zu signal %d against the reference %6.1f dB\n", frames, kind, db);
            EXPECT_LT(db, -40.0);
        }
    }
}

TEST(PhaseVocoder, SweepingThePitchKeepsTheLevel)
{
    // a high sine and a fast sweep: a frame advancing by the wrong distance cancels its neighbours
    constexpr double c_hz{2000.0};
    constexpr size_t c_chunk{512};
    for (const size_t frames : {6u, 8u, 10u})
    {
        jp::PhaseVocoderPitchShifter<1> shifter(frames);
        std::vector<float> out(c_hop * 1500);
        std::array<float, c_hop> in{};
        size_t n = 0;
        for (size_t at = 0; at < out.size(); at += c_hop)
        {
            const double seconds = static_cast<double>(at) / c_sampleRate;
            for (float& x : in)
            {
                x = static_cast<float>(0.5 *
                                       std::sin(2.0 * jp::test::c_pi * c_hz * static_cast<double>(n++) / c_sampleRate));
            }
            const auto semitones = static_cast<float>(12.0 * std::sin(2.0 * jp::test::c_pi * 2.0 * seconds));
            hopThrough(shifter, in.data(), semitones, out.data() + at);
        }
        double lowest = 100.0;
        double highest = -100.0;
        float step = 0.f;
        for (size_t at = 24000; at + c_chunk < out.size(); at += c_chunk)
        {
            double energy = 0.0;
            for (size_t i = at; i < at + c_chunk; ++i)
            {
                energy += static_cast<double>(out[i]) * out[i];
                step = std::max(step, std::abs(out[i + 1] - out[i]));
            }
            const double db = jp::test::toDb(std::sqrt(energy / c_chunk) / (0.5 / std::sqrt(2.0)));
            lowest = std::min(lowest, db);
            highest = std::max(highest, db);
        }
        // the largest step of a sine of this amplitude an octave up
        const double allowed = 0.5 * 2.0 * jp::test::c_pi * 2.0 * c_hz / c_sampleRate;
        std::printf("[ vocoder  ] frames %2zu sweep: level %+5.2f to %+5.2f dB, step %4.2f\n", frames, lowest, highest,
                    step / allowed);
        EXPECT_GT(lowest, -1.0);
        EXPECT_LT(highest, 0.5);
        EXPECT_LT(step, 1.1 * allowed);
    }
}

TEST(PhaseVocoder, OutputDoesNotDependOnTheBlockSize)
{
    std::vector<float> in(20000);
    jp::Random random(13);
    for (float& x : in)
    {
        x = random.uniform() - 0.5f;
    }
    const auto run = [&in](const size_t block)
    {
        jp::PhaseVocoderPitchShifter<1> shifter(8);
        shifter.setSemitones(0, 7.f);
        std::vector<float> data = in; // in place
        for (size_t at = 0; at < data.size(); at += block)
        {
            const size_t count = std::min(block, data.size() - at);
            shifter.process(data.data() + at, {data.data() + at}, count);
        }
        return data;
    };
    const std::vector<float> expected = run(c_hop);
    for (const size_t block : {1u, 16u, 37u, 512u})
    {
        EXPECT_EQ(run(block), expected) << block;
    }
}

TEST(PhaseVocoder, PeaksGiveFrequencyAndPower)
{
    for (const size_t frames : {8u, 10u})
    {
        jp::PhaseVocoderPitchShifter<1> shifter(frames);
        const double bin = c_sampleRate / static_cast<double>(c_hop * frames);
        const double hz = 12.0 * bin;
        for (size_t n = 0; n < c_hop * 20; ++n)
        {
            if (shifter.push(static_cast<float>(
                    0.5 * std::sin(2.0 * jp::test::c_pi * hz * static_cast<double>(n) / c_sampleRate))))
            {
                shifter.analyseHop();
            }
        }
        jp::SpectralPeak strongest{0.f, 0.f};
        for (size_t i = 0; i < shifter.peakCount(); ++i)
        {
            if (shifter.peak(i).power > strongest.power)
            {
                strongest = shifter.peak(i);
            }
        }
        EXPECT_NEAR(strongest.frequency * c_sampleRate / (2.0 * jp::test::c_pi), hz, 0.05) << frames;
        EXPECT_NEAR(std::sqrt(strongest.power), 0.5, 0.005) << frames;
    }
}

TEST(PhaseVocoder, AnalyseAndSynthesiseEqualProcessHop)
{
    jp::PhaseVocoderPitchShifter<1> whole(10);
    jp::PhaseVocoderPitchShifter<1> halves(10);
    whole.setSemitones(0, 4.f);
    halves.setSemitones(0, 4.f);
    jp::Random random(23);
    for (size_t n = 0; n < c_hop * 40; ++n)
    {
        const float x = random.uniform() - 0.5f;
        ASSERT_EQ(whole.output(0), halves.output(0)) << n;
        const bool full = halves.push(x);
        ASSERT_EQ(whole.push(x), full);
        if (full)
        {
            whole.processHop();
            halves.analyseHop();
            halves.synthesiseHop();
        }
    }
}

TEST(PhaseVocoder, InactiveVoiceIsSilent)
{
    jp::PhaseVocoderPitchShifter<2> shifter(6);
    shifter.setActive(1, false);
    jp::Random random(17);
    std::array<float, c_hop> in{};
    std::array<float, c_hop> first{};
    std::array<float, c_hop> second{};
    float loudest = 0.f;
    for (int b = 0; b < 50; ++b)
    {
        for (float& x : in)
        {
            x = random.uniform() - 0.5f;
        }
        shifter.process(in.data(), {first.data(), second.data()}, c_hop);
        for (size_t i = 0; i < c_hop; ++i)
        {
            loudest = std::max(loudest, std::abs(first[i]));
            ASSERT_EQ(second[i], 0.f);
        }
    }
    EXPECT_GT(loudest, 0.1f);
}

TEST(PhaseVocoder, AdoptedInputContinuesTheStream)
{
    jp::PhaseVocoderPitchShifter<1> first(8);
    jp::PhaseVocoderPitchShifter<1> second(8);
    jp::PhaseVocoderPitchShifter<1> whole(8);
    std::vector<float> in(c_hop * 40);
    jp::Random random(19);
    for (float& x : in)
    {
        x = random.uniform() - 0.5f;
    }
    // hand over in the middle of the first hop: the second shifter must see that hop from its start
    std::vector<float> out(in.size());
    std::vector<float> expected(in.size());
    constexpr size_t c_split{50};
    first.process(in.data(), {out.data()}, c_split);
    second.adoptInput(first);
    second.process(in.data() + c_split, {out.data() + c_split}, in.size() - c_split);
    whole.process(in.data(), {expected.data()}, in.size());
    EXPECT_EQ(out, expected);
}
