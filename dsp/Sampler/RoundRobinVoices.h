#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "dsp/Numbers/Interpolation.h"
#include "dsp/Sampler/WavFile.h"

namespace jp
{

/**
 * @brief Plays one-shot sounds in banks: every trigger of a bank takes its next take in turn, and takes ring out
 * over each other.
 *
 * Up to Voices takes sound at their full level. A further trigger lets the oldest one fade over 2 ms, so it is not
 * cut off with a step; c_spare voices beyond Voices hold those fading tails, and only when they are all busy too is
 * the oldest voice reused at once. A take is read with cubic Hermite interpolation at the ratio of its sample rate to
 * the output's, without a filter against aliasing: for hosts near the rate of the takes. At the same rate every
 * sample comes out unchanged (times the trigger's gain).
 *
 * addTake() allocates and is not for the audio thread; everything else is real-time safe.
 */
template <size_t Banks, size_t Voices>
class RoundRobinVoices
{
  public:
    static constexpr size_t c_spare{2};
    static constexpr float c_fadeSeconds{0.002f};

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_fadeStep = 1.0f / std::max(1.0f, c_fadeSeconds * sampleRate);
        clear();
    }

    void addTake(const size_t bank, StereoSound sound)
    {
        clear();
        m_takes[bank].push_back(std::move(sound));
    }

    [[nodiscard]] size_t takes(const size_t bank) const noexcept
    {
        return m_takes[bank].size();
    }

    /// The next trigger of every bank takes its first take again.
    void restartOrder() noexcept
    {
        m_next.fill(0);
    }

    /// Silences every voice at once.
    void clear() noexcept
    {
        for (auto& voice : m_voices)
        {
            voice.sound = nullptr;
        }
    }

    /// Starts the bank's next take at this sample. Nothing for a bank without takes.
    void trigger(const size_t bank, const float gain) noexcept
    {
        if (bank >= Banks || m_takes[bank].empty())
        {
            return;
        }
        const StereoSound& sound = m_takes[bank][m_next[bank] % m_takes[bank].size()];
        m_next[bank] = (m_next[bank] + 1) % m_takes[bank].size();
        fadeSurplus();
        Voice& voice = freeVoice();
        voice.sound = &sound;
        voice.phase = 0.0;
        voice.step = static_cast<double>(sound.sampleRate) / static_cast<double>(m_sampleRate);
        voice.gain = gain;
        voice.fade = 1.0f;
        voice.fading = false;
        voice.started = ++m_triggers;
    }

    /// Adds one sample of every sounding voice to left and right.
    void process(float& left, float& right) noexcept
    {
        for (auto& voice : m_voices)
        {
            if (voice.sound == nullptr)
            {
                continue;
            }
            const auto index = static_cast<size_t>(voice.phase);
            const auto fraction = static_cast<float>(voice.phase - static_cast<double>(index));
            const float gain = voice.gain * voice.fade;
            left += gain * read(voice.sound->left, index, fraction);
            right += gain * read(voice.sound->right, index, fraction);
            voice.phase += voice.step;
            if (voice.fading)
            {
                voice.fade -= m_fadeStep;
            }
            if (voice.fade <= 0.0f || voice.phase >= static_cast<double>(voice.sound->frames()))
            {
                voice.sound = nullptr;
            }
        }
    }

    [[nodiscard]] size_t sounding() const noexcept
    {
        return static_cast<size_t>(
            std::count_if(m_voices.begin(), m_voices.end(), [](const Voice& voice) { return voice.sound != nullptr; }));
    }

  private:
    struct Voice
    {
        const StereoSound* sound{nullptr};
        double phase{0.0};
        double step{1.0};
        float gain{0.0f};
        float fade{1.0f};
        bool fading{false};
        uint64_t started{0};
    };

    [[nodiscard]] static float read(const std::vector<float>& samples, const size_t index,
                                    const float fraction) noexcept
    {
        const auto at = [&samples](const size_t i) { return i < samples.size() ? samples[i] : 0.0f; };
        const float window[4]{index > 0 ? at(index - 1) : 0.0f, at(index), at(index + 1), at(index + 2)};
        return hermite43x(window, fraction);
    }

    /// Lets the oldest voice at full level fade if a new one would be one too many.
    void fadeSurplus() noexcept
    {
        size_t full = 0;
        Voice* oldest = nullptr;
        for (auto& voice : m_voices)
        {
            if (voice.sound == nullptr || voice.fading)
            {
                continue;
            }
            ++full;
            if (oldest == nullptr || voice.started < oldest->started)
            {
                oldest = &voice;
            }
        }
        if (full >= Voices && oldest != nullptr)
        {
            oldest->fading = true;
        }
    }

    [[nodiscard]] Voice& freeVoice() noexcept
    {
        Voice* oldest = &m_voices.front();
        for (auto& voice : m_voices)
        {
            if (voice.sound == nullptr)
            {
                return voice;
            }
            if (voice.started < oldest->started)
            {
                oldest = &voice;
            }
        }
        return *oldest;
    }

    std::array<std::vector<StereoSound>, Banks> m_takes{};
    std::array<size_t, Banks> m_next{};
    std::array<Voice, Voices + c_spare> m_voices{};
    float m_sampleRate{48000.0f};
    float m_fadeStep{1.0f / 96.0f};
    uint64_t m_triggers{0};
};

}
