#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Numbers/FastTrig.h"

#include "pffft.h"

namespace jp
{

/**
 * @brief Phase vocoder pitch shifter, an octave down to an octave up: one analysis of the input
 * feeds any number of voices.
 *
 * Every c_hop samples PhaseVocoderAnalysis takes a Hann-windowed FFT of the newest
 * c_hop * frames samples and derives the true frequency of each bin from its phase advance
 * (Flanagan and Golden 1966; Dolson 1986). A PhaseVocoderVoice writes frames at the distance
 * c_hop * 2^(semitones / 12), overlap-adds them and reads that stretched signal back at
 * 2^(semitones / 12) samples per output sample (linear interpolation). Only spectral peaks advance their phase; every
 * other bin keeps its analysis phase relation to the nearest peak (identity phase locking, Laroche and Dolson 1999).
 *
 * ## Cost
 *
 * Locked to its peak, every bin of a region is the analysis bin turned by the same angle
 * (synthesis phase of the peak minus its analysis phase). So the analysis finds the peaks once
 * for all voices and derives phase and frequency there only, and a voice needs one cosine and
 * sine per peak and one complex multiplication per bin. The angle only needs the phase advance
 * of the peak, one arctangent of this bin times the conjugate of the one before. Arctangents,
 * sines and cosines are polynomials over all peaks at once (dsp/Numbers/FastTrig.h). The angle
 * each bin was turned by is kept: with the analysis phase of the frame before it is the synthesis phase of whichever
 * bin is a peak next.
 *
 * ## Fractional frame distance
 *
 * Frames start on whole samples, the wanted distance is not whole. Rounding it once per setting
 * would quantise the pitch (13.5 cents around unison), and reading each rounded distance back as
 * one block would make the pitch jump between two values from frame to frame. So the voice reads
 * at the exact ratio from a fractional position, and places each frame on the whole sample next
 * to that position. The phase of a frame advances by the distance from the frame before it, which
 * is the distance chosen for that frame before, not the one chosen now. The level is normalised by
 * the exact distance, so it does not ripple with the rounding.
 *
 * ## Latency and range
 *
 * The output lags the input by c_hop * (frames - 1) samples. The shift is clamped to
 * PhaseVocoderVoice::c_minSemitones .. c_maxSemitones. DC and Nyquist are discarded. Shifting up,
 * the bins that would land above Nyquist are left out, so they cannot fold back.
 *
 * Real-time: construction allocates, process() does not.
 */
class PhaseVocoderAnalysis
{
  public:
    static constexpr size_t c_hop{128};
    static constexpr size_t c_maxFrames{10};

    /// @param frames overlapping frames, the FFT size is c_hop * frames: 6, 8 or 10
    explicit PhaseVocoderAnalysis(const size_t frames)
        : m_frames(frames)
        , m_size(c_hop * frames)
        , m_bins(m_size / 2)
        , m_history(m_size, 0.f)
        , m_window(m_size)
        , m_bin(2 * m_bins, 0.f)
        , m_previous(2 * m_bins, 0.f)
        , m_power(m_bins, 0.f)
        , m_setup(pffft_new_setup(static_cast<int>(m_size), PFFFT_REAL))
        , m_time(allocate(m_size))
        , m_spectrum(allocate(m_size))
        , m_work(allocate(m_size))
    {
        const float step = c_twoPi / static_cast<float>(m_size - 1);
        for (size_t n = 0; n < m_size; ++n)
        {
            m_window[n] = 0.5f * (1.f - std::cos(step * static_cast<float>(n)));
        }
        m_peaks.reserve(m_bins);
        m_delta.resize(m_bins);
        m_cross.resize(2 * m_bins);
    }

    ~PhaseVocoderAnalysis()
    {
        pffft_aligned_free(m_work);
        pffft_aligned_free(m_spectrum);
        pffft_aligned_free(m_time);
        pffft_destroy_setup(m_setup);
    }

    PhaseVocoderAnalysis(const PhaseVocoderAnalysis&) = delete;
    PhaseVocoderAnalysis& operator=(const PhaseVocoderAnalysis&) = delete;

    /// Push c_hop samples and analyse the newest size() samples.
    void process(const float* input) noexcept
    {
        std::copy(m_history.begin() + c_hop, m_history.end(), m_history.begin());
        std::copy(input, input + c_hop, m_history.end() - c_hop);
        for (size_t n = 0; n < m_size; ++n)
        {
            m_time[n] = m_history[n] * m_window[n];
        }
        pffft_transform_ordered(m_setup, m_time, m_spectrum, m_work, PFFFT_FORWARD);

        m_previous.swap(m_bin);
        std::copy(m_spectrum, m_spectrum + m_size, m_bin.begin());
        for (size_t k = 1; k < m_bins; ++k)
        {
            m_power[k] = m_bin[2 * k] * m_bin[2 * k] + m_bin[2 * k + 1] * m_bin[2 * k + 1];
        }
        findPeaks();
    }

    void reset() noexcept
    {
        std::fill(m_history.begin(), m_history.end(), 0.f);
        std::fill(m_bin.begin(), m_bin.end(), 0.f);
        std::fill(m_previous.begin(), m_previous.end(), 0.f);
        std::fill(m_power.begin(), m_power.end(), 0.f);
        m_peaks.clear();
    }

    [[nodiscard]] size_t frames() const noexcept
    {
        return m_frames;
    }
    [[nodiscard]] size_t size() const noexcept
    {
        return m_size;
    }
    [[nodiscard]] size_t bins() const noexcept
    {
        return m_bins;
    }

  private:
    friend class PhaseVocoderVoice;

    static constexpr float c_pi{3.14159265358979323846f};
    static constexpr float c_twoPi{6.28318530717958647693f};

    /// A local maximum of the magnitude and the bins nearer to it than to the next one.
    struct Peak
    {
        size_t bin;
        size_t last;     ///< last bin of the region, which starts after the region before
        float advance;   ///< analysis phase of this frame less that of the frame before, -pi .. pi
        float frequency; ///< instantaneous, radians per sample
    };

    void findPeaks() noexcept
    {
        m_peaks.clear();
        for (size_t k = 1; k < m_bins; ++k)
        {
            const float right = k + 1 < m_bins ? m_power[k + 1] : 0.f;
            if (m_power[k] > m_power[k - 1] && m_power[k] >= right)
            {
                if (!m_peaks.empty())
                {
                    m_peaks.back().last = (m_peaks.back().bin + k) / 2;
                }
                // this bin times the conjugate of the frame before: its angle is the phase advance
                const float re = m_bin[2 * k];
                const float im = m_bin[2 * k + 1];
                const float oldRe = m_previous[2 * k];
                const float oldIm = m_previous[2 * k + 1];
                const size_t n = m_peaks.size();
                m_cross[n] = re * oldRe + im * oldIm;
                m_cross[m_bins + n] = im * oldRe - re * oldIm;
                m_peaks.push_back({k, m_bins - 1, 0.f, 0.f});
            }
        }
        for (size_t n = 0; n < m_peaks.size(); ++n)
        {
            m_delta[n] = fastAtan2(m_cross[m_bins + n], m_cross[n]);
        }
        const float binWidth = c_twoPi / static_cast<float>(m_size);
        for (size_t n = 0; n < m_peaks.size(); ++n)
        {
            Peak& peak = m_peaks[n];
            const float expected = binWidth * static_cast<float>(peak.bin);
            float deviation = m_delta[n] - expected * static_cast<float>(c_hop);
            deviation -= c_twoPi * std::floor((deviation + c_pi) / c_twoPi);
            peak.advance = m_delta[n];
            peak.frequency = expected + deviation / static_cast<float>(c_hop);
        }
    }

    static float* allocate(const size_t count)
    {
        return static_cast<float*>(pffft_aligned_malloc(count * sizeof(float)));
    }

    size_t m_frames;
    size_t m_size;
    size_t m_bins;
    std::vector<float> m_history;
    std::vector<float> m_window;
    std::vector<float> m_bin;      // spectrum of this frame, real and imaginary part per bin
    std::vector<float> m_previous; // and of the frame before
    std::vector<float> m_power;    // squared magnitude
    std::vector<float> m_cross;    // per peak: real parts, then imaginary parts from m_bins on
    std::vector<float> m_delta;    // per peak: phase advance
    std::vector<Peak> m_peaks;
    PFFFT_Setup* m_setup;
    float* m_time;
    float* m_spectrum;
    float* m_work;
};


/// One shifted voice of a PhaseVocoderAnalysis (see there for the method).
class PhaseVocoderVoice
{
  public:
    static constexpr float c_minSemitones{-12.f};
    static constexpr float c_maxSemitones{12.f};

    /// @param frames as of the analysis that will drive this voice
    explicit PhaseVocoderVoice(const size_t frames)
        : m_size(c_hop * frames)
        , m_bins(m_size / 2)
        , m_hops(frames, c_hop)
        , m_angle(m_bins, 0.f)
        , m_overlapAdd(3 * m_size, 0.f) // frames are up to 2 * c_hop apart
        , m_turn(m_bins, 0.f)
        , m_cos(m_bins, 0.f)
        , m_sin(m_bins, 0.f)
        , m_setup(pffft_new_setup(static_cast<int>(m_size), PFFFT_REAL))
        , m_spectrum(PhaseVocoderAnalysis::allocate(m_size))
        , m_time(PhaseVocoderAnalysis::allocate(m_size))
        , m_work(PhaseVocoderAnalysis::allocate(m_size))
    {
    }

    ~PhaseVocoderVoice()
    {
        pffft_aligned_free(m_work);
        pffft_aligned_free(m_time);
        pffft_aligned_free(m_spectrum);
        pffft_destroy_setup(m_setup);
    }

    PhaseVocoderVoice(const PhaseVocoderVoice&) = delete;
    PhaseVocoderVoice& operator=(const PhaseVocoderVoice&) = delete;

    /// Write the next c_hop output samples from the latest analysis.
    void process(const PhaseVocoderAnalysis& analysis, const float semitones, float* output) noexcept
    {
        const float clamped = std::clamp(semitones, c_minSemitones, c_maxSemitones);
        const double exact = static_cast<double>(c_hop) * std::exp2(static_cast<double>(clamped) / 12.0);
        const auto lead = static_cast<float>(m_fraction); // read position minus frame start, -0.5 .. 0.5
        m_fraction += exact;
        const auto hop = static_cast<size_t>(std::lround(m_fraction));
        m_fraction -= static_cast<double>(hop);

        const size_t previousHop = m_hops.back();
        std::rotate(m_hops.begin(), m_hops.begin() + 1, m_hops.end());
        m_hops.back() = hop;
        size_t offset = 0; // the newest frame starts after the distances of all older ones
        for (size_t i = 0; i + 1 < m_hops.size(); ++i)
        {
            offset += m_hops[i];
        }

        // bins from here on would land above Nyquist
        const auto limit = static_cast<size_t>(std::ceil(static_cast<double>(m_bins * c_hop) / exact));
        synthesise(analysis, previousHop, std::min(limit, m_bins));
        add(analysis, offset, static_cast<float>(exact));
        resample(static_cast<float>(offset) + lead, static_cast<float>(exact / c_hop), output);
        discard(offset + m_size, m_hops.front());
    }

    void reset() noexcept
    {
        std::fill(m_hops.begin(), m_hops.end(), c_hop);
        std::fill(m_angle.begin(), m_angle.end(), 0.f);
        std::fill(m_overlapAdd.begin(), m_overlapAdd.end(), 0.f);
        m_fraction = 0.0;
    }

  private:
    static constexpr size_t c_hop{PhaseVocoderAnalysis::c_hop};

    static float wrap(const float phase) noexcept
    {
        return phase - PhaseVocoderAnalysis::c_twoPi * std::round(phase / PhaseVocoderAnalysis::c_twoPi);
    }

    void synthesise(const PhaseVocoderAnalysis& analysis, const size_t advance, const size_t limit) noexcept
    {
        std::fill(m_spectrum, m_spectrum + m_size, 0.f); // DC, Nyquist and silent bins
        // a region's angles are written while a later peak may still need the angle the frame before had at
        // its bin, which can lie in this region: so the angles of all peaks are taken first
        size_t count = 0;
        for (const auto& peak : analysis.m_peaks)
        {
            m_turn[count++] = wrap(m_angle[peak.bin] + static_cast<float>(advance) * peak.frequency - peak.advance);
        }
        for (size_t i = 0; i < count; ++i)
        {
            const SinCos turn = fastSinCos(m_turn[i]);
            m_cos[i] = turn.cosine;
            m_sin[i] = turn.sine;
        }
        size_t k = 1;
        for (size_t i = 0; i < count; ++i)
        {
            const float angle = m_turn[i];
            const float re = m_cos[i];
            const float im = m_sin[i];
            for (; k <= analysis.m_peaks[i].last; ++k)
            {
                const float x = analysis.m_bin[2 * k];
                const float y = analysis.m_bin[2 * k + 1];
                m_spectrum[2 * k] = x * re - y * im;
                m_spectrum[2 * k + 1] = x * im + y * re;
                m_angle[k] = angle;
            }
        }
        std::fill(m_spectrum + 2 * limit, m_spectrum + m_size, 0.f);
        pffft_transform_ordered(m_setup, m_spectrum, m_time, m_work, PFFFT_BACKWARD);
    }

    void add(const PhaseVocoderAnalysis& analysis, const size_t offset, const float exactHop) noexcept
    {
        // inverse(forward(x)) = size * x, and the squared Hann windows overlap-add to 3/8 * size / hop
        const float scale = 8.f * exactHop / (3.f * static_cast<float>(m_size) * static_cast<float>(m_size));
        for (size_t n = 0; n < m_size; ++n)
        {
            m_overlapAdd[offset + n] += m_time[n] * analysis.m_window[n] * scale;
        }
    }

    /// c_hop samples from the stretched signal, ratio samples apart, by linear interpolation.
    void resample(const float start, const float ratio, float* output) const noexcept
    {
        for (size_t n = 0; n < c_hop; ++n)
        {
            const float position = start + static_cast<float>(n) * ratio;
            const auto index = static_cast<size_t>(position);
            const float fraction = position - static_cast<float>(index);
            output[n] = m_overlapAdd[index] + (m_overlapAdd[index + 1] - m_overlapAdd[index]) * fraction;
        }
    }

    /// The oldest distance is complete: drop it.
    void discard(const size_t length, const size_t count) noexcept
    {
        const auto begin = m_overlapAdd.begin();
        std::copy(begin + static_cast<std::ptrdiff_t>(count), begin + static_cast<std::ptrdiff_t>(length), begin);
        std::fill(begin + static_cast<std::ptrdiff_t>(length - count), begin + static_cast<std::ptrdiff_t>(length),
                  0.f);
    }

    size_t m_size;
    size_t m_bins;
    std::vector<size_t> m_hops; // the frame distances of the last frames, newest last
    std::vector<float> m_angle; // per bin: what the last frame turned the analysis phase by
    std::vector<float> m_overlapAdd;
    std::vector<float> m_turn; // per peak of this frame
    std::vector<float> m_cos;  // of m_turn
    std::vector<float> m_sin;
    double m_fraction{0.0};
    PFFFT_Setup* m_setup;
    float* m_spectrum;
    float* m_time;
    float* m_work;
};

}
