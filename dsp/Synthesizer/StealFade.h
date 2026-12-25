#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief Plays the end of stolen voices: a stereo ring buffer of FadeSamples that takes what a voice would have played
 * next, faded to 0, and gives it back block by block like one more voice.
 *
 * With it a stolen voice can start its new note at once and from zero: its old sound goes on here, from the very next
 * sample, and ends within FadeSamples. Fades that overlap add up in the one buffer, so any number of voices can be
 * stolen at any time. The fade is half a raised cosine: 1 at the first sample (no step against what was played before),
 * flat at both ends.
 *
 * The cost of a steal falls into one moment: add() renders FadeSamples of the voice at once. No allocation.
 */
template <size_t BlockSize, size_t FadeSamples>
class StealFade
{
    static_assert(BlockSize > 0 && FadeSamples >= BlockSize && FadeSamples % BlockSize == 0,
                  "the fade is a whole number of blocks");

  public:
    static constexpr size_t c_blocks{FadeSamples / BlockSize};

    StealFade() noexcept
    {
        constexpr float pi = 3.14159265358979f;
        for (size_t i = 0; i < FadeSamples; ++i)
        {
            m_gain[i] = 0.5f + 0.5f * std::cos(pi * static_cast<float>(i) / static_cast<float>(FadeSamples));
        }
    }

    /// Takes the next FadeSamples of a voice: calls render(left, right) for each of the c_blocks blocks (BlockSize
    /// samples each, to be overwritten). The first of them is heard with the next call of play().
    template <typename Render>
    void add(Render&& render) noexcept
    {
        std::array<float, BlockSize> left{};
        std::array<float, BlockSize> right{};
        for (size_t block = 0; block < c_blocks; ++block)
        {
            render(left.data(), right.data());
            const float* gain = m_gain.data() + block * BlockSize;
            const size_t start = ((m_block + block) % c_blocks) * BlockSize;
            for (size_t i = 0; i < BlockSize; ++i)
            {
                m_left[start + i] += left[i] * gain[i];
                m_right[start + i] += right[i] * gain[i];
            }
        }
        m_blocksLeft = c_blocks;
    }

    /// Adds the next BlockSize samples to left and right. Nothing while no fade is playing.
    void play(float* left, float* right) noexcept
    {
        if (m_blocksLeft == 0)
        {
            return;
        }
        const size_t start = m_block * BlockSize;
        for (size_t i = 0; i < BlockSize; ++i)
        {
            left[i] += m_left[start + i];
            right[i] += m_right[start + i];
            m_left[start + i] = 0.0f;
            m_right[start + i] = 0.0f;
        }
        m_block = (m_block + 1) % c_blocks;
        --m_blocksLeft;
    }

    /// True while a fade is still to be played.
    [[nodiscard]] bool isActive() const noexcept
    {
        return m_blocksLeft > 0;
    }

    void reset() noexcept
    {
        m_left.fill(0.0f);
        m_right.fill(0.0f);
        m_block = 0;
        m_blocksLeft = 0;
    }

  private:
    std::array<float, FadeSamples> m_gain{};
    std::array<float, FadeSamples> m_left{};
    std::array<float, FadeSamples> m_right{};
    size_t m_block{0};
    size_t m_blocksLeft{0};
};

}
