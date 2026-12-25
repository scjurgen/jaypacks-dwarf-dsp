#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace jp
{

/**
 * @brief Gears, wiring and levels of the tone generator of a drawbar organ.
 *
 * Wheels count from 1 (C at 32.69 Hz) to 91, keys of a manual from 1 to 61, as in the service documents. A drawbar
 * is a distance in semitones; wheels the manual does not reach are replaced by octaves (foldback). The level of a
 * contact is that of the wheel divided by the resistor of the key (taper).
 * @see https://www.goodeveca.net/RotorOrgan/ToneWheelSpec.html
 * @see https://electricdruid.net/technical-aspects-of-the-hammond-organ/
 * @see https://hammond-leslie.info/KonsTGandTaperingData/KonsData-20171011.xls
 */
namespace Tonewheel
{
inline constexpr int c_wheels{91};
inline constexpr int c_lowestManualWheel{13};
inline constexpr int c_keys{61};
inline constexpr int c_fullDrawbar{8};
/// Semitones from the key: 16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'.
inline constexpr std::array<int, 9> c_drawbarOffsets{-12, 7, 0, 12, 19, 24, 28, 31, 36};

namespace Detail
{
struct Point
{
    int at;
    float value;
};

struct Gear
{
    int driving;
    int driven;
};

inline constexpr double c_shaftRevolutions{20.0};
inline constexpr int c_topWheelTeeth{192};
/// The top wheels run on the gears of F to B and make up for it with 192 instead of 256 teeth.
inline constexpr int c_topGearShift{5};
/// C to B.
inline constexpr std::array<Gear, 12> c_gears{{{85, 104},
                                               {71, 82},
                                               {67, 73},
                                               {105, 108},
                                               {103, 100},
                                               {84, 77},
                                               {74, 64},
                                               {98, 80},
                                               {96, 74},
                                               {88, 64},
                                               {67, 46},
                                               {108, 70}}};

/// dB against wheel 37, mean of four organs, measured behind the preamplifier with the taper divided out.
inline constexpr std::array<Point, 14> c_wheelLevels{{{13, 3.6f},
                                                      {19, 3.0f},
                                                      {25, 2.5f},
                                                      {31, 1.7f},
                                                      {37, 0.0f},
                                                      {43, -1.0f},
                                                      {49, -4.2f},
                                                      {55, -5.5f},
                                                      {61, -5.8f},
                                                      {67, -7.6f},
                                                      {73, -9.0f},
                                                      {79, -11.8f},
                                                      {85, -14.1f},
                                                      {91, -16.6f}}};

/// Per drawbar: from this key on, this many ohms. Unused entries repeat the last one.
inline constexpr std::array<std::array<Point, 7>, 9> c_taper{{
    {{{1, 100.f}, {12, 80.f}, {13, 50.f}, {17, 34.f}, {25, 24.f}, {37, 15.f}, {49, 10.f}}},
    {{{1, 34.f}, {15, 24.f}, {39, 15.f}, {51, 10.f}, {51, 10.f}, {51, 10.f}, {51, 10.f}}},
    {{{1, 50.f}, {16, 34.f}, {24, 24.f}, {38, 15.f}, {50, 10.f}, {50, 10.f}, {50, 10.f}}},
    {{{1, 34.f}, {14, 24.f}, {40, 34.f}, {40, 34.f}, {40, 34.f}, {40, 34.f}, {40, 34.f}}},
    {{{1, 10.f}, {13, 15.f}, {21, 24.f}, {41, 34.f}, {53, 50.f}, {53, 50.f}, {53, 50.f}}},
    {{{1, 10.f}, {12, 15.f}, {20, 24.f}, {42, 34.f}, {56, 50.f}, {56, 50.f}, {56, 50.f}}},
    {{{1, 15.f}, {19, 24.f}, {43, 34.f}, {52, 50.f}, {52, 50.f}, {52, 50.f}, {52, 50.f}}},
    {{{1, 24.f}, {44, 34.f}, {49, 50.f}, {49, 50.f}, {49, 50.f}, {49, 50.f}, {49, 50.f}}},
    {{{1, 24.f}, {44, 50.f}, {44, 50.f}, {44, 50.f}, {44, 50.f}, {44, 50.f}, {44, 50.f}}},
}};

[[nodiscard]] inline float decibelToGain(const float db) noexcept
{
    return std::pow(10.f, db / 20.f);
}

/// Straight lines between the points, constant outside.
template <size_t N>
[[nodiscard]] constexpr float interpolate(const std::array<Point, N>& points, const int at) noexcept
{
    if (at <= points.front().at)
    {
        return points.front().value;
    }
    for (size_t i = 1; i < N; ++i)
    {
        if (at <= points[i].at)
        {
            const auto& [x0, y0] = points[i - 1];
            const auto& [x1, y1] = points[i];
            return y0 + (y1 - y0) * static_cast<float>(at - x0) / static_cast<float>(x1 - x0);
        }
    }
    return points.back().value;
}
}

/// Frequency in Hz with the shaft at its nominal 1200 rpm, which puts A at exactly 440 Hz.
[[nodiscard]] constexpr double frequency(const int wheel) noexcept
{
    const int octave = (wheel - 1) / 12;
    const int pitchClass = (wheel - 1) % 12;
    const bool isTop = octave == 7;
    const auto& gear = Detail::c_gears[static_cast<size_t>(isTop ? pitchClass + Detail::c_topGearShift : pitchClass)];
    const int teeth = isTop ? Detail::c_topWheelTeeth : 2 << octave;
    return Detail::c_shaftRevolutions * gear.driving / gear.driven * teeth;
}

/// The wheel that sounds for any wheel number: by octaves into 13 to 91.
[[nodiscard]] constexpr int foldBack(int wheel) noexcept
{
    while (wheel < c_lowestManualWheel)
    {
        wheel += 12;
    }
    while (wheel > c_wheels)
    {
        wheel -= 12;
    }
    return wheel;
}

/// The wheel of a key (1 to 61) at a distance in semitones.
[[nodiscard]] constexpr int wheelOf(const int key, const int semitones) noexcept
{
    return foldBack(key + 12 + semitones);
}

/// Resistor between the wheel and the busbar of a drawbar (0 to 8).
[[nodiscard]] constexpr float taperOhms(const size_t drawbar, const int key) noexcept
{
    float ohms = Detail::c_taper[drawbar].front().value;
    for (const auto& [from, value] : Detail::c_taper[drawbar])
    {
        ohms = key >= from ? value : ohms;
    }
    return ohms;
}

[[nodiscard]] inline float wheelGain(const int wheel) noexcept
{
    return Detail::decibelToGain(Detail::interpolate(Detail::c_wheelLevels, wheel));
}

/// Gain of a closed contact with the drawbar full out; 1 for the 8' drawbar at key 25 (middle C of a manual from C2).
[[nodiscard]] inline float contactGain(const size_t drawbar, const int key) noexcept
{
    constexpr float c_referenceOhms = taperOhms(2, 25);
    return wheelGain(wheelOf(key, c_drawbarOffsets[drawbar])) * c_referenceOhms / taperOhms(drawbar, key);
}

/// 3 dB per step, 8 is full, 0 is off.
[[nodiscard]] inline float drawbarGain(const float position) noexcept
{
    constexpr float c_stepDb{3.f};
    return position <= 0.f ? 0.f : Detail::decibelToGain((position - static_cast<float>(c_fullDrawbar)) * c_stepDb);
}
}

/**
 * @brief The 91 free-running tonewheels of a drawbar organ, mixed into several busses.
 *
 * Wheels never start or stop. A note is a set of gains, so the cost does not grow with the notes, a new note starts at
 * whatever phase its wheels have, and two contacts on one wheel add in phase. Gains ramp over one block.
 *
 * Each wheel is a rotating sine/cosine pair, corrected to unit length once per block. Eight wheels run together; groups
 * without any gain only turn on. Overtones and leakage are gains on other wheels of the bank, set by fixed tables, and
 * need no oscillators of their own; the 3rd and 5th overtone are therefore a few cents off, as the wheels are.
 *
 * The lanes are vector types of GCC and clang, since GCC does not vectorise the same loops over arrays.
 * Tuning 2 at 44.1 kHz is the limit of the rotation formula. Real-time safe.
 * @see https://en.wikipedia.org/wiki/Rotation_matrix
 */
template <size_t BlockSize, size_t NumBusses>
class TonewheelBank
{
    static_assert(BlockSize > 0 && (BlockSize & (BlockSize - 1)) == 0, "the block size must be a power of two");
    static_assert(NumBusses > 0);

  public:
    using Block = std::array<std::array<float, BlockSize>, NumBusses>;

    explicit TonewheelBank(const float sampleRate) noexcept
    {
        Slots halfStep{};
        for (size_t i = 0; i < Tonewheel::c_wheels; ++i)
        {
            const double turn = c_pi * Tonewheel::frequency(wheelAt(i)) / static_cast<double>(sampleRate);
            halfStep[i] = static_cast<float>(turn);
        }
        m_halfStep = toBank(halfStep);
        fillOvertones();
        fillLeakage();
        setTuning(1.f);
        reset();
    }

    /// Opens every contact at once and puts the wheels in their starting positions.
    void reset() noexcept
    {
        // The golden angle spreads the starting phases, so that no chord starts with all wheels aligned.
        constexpr double c_startStep{2.399963229728653};
        Slots sine{};
        Slots cosine{};
        for (size_t i = 0; i < c_slots; ++i)
        {
            const double phase = static_cast<double>(i) * c_startStep;
            sine[i] = static_cast<float>(std::sin(phase));
            cosine[i] = static_cast<float>(std::cos(phase));
        }
        m_sine = toBank(sine);
        m_cosine = toBank(cosine);
        m_contacts = {};
        m_gain = {};
        m_target = {};
        m_changed = {};
        m_isTargetOpen = {};
        m_isGainOpen = {};
    }

    /// Speed of the shaft against nominal, for tuning and pitch bend. Phases continue.
    void setTuning(const float ratio) noexcept
    {
        for (size_t g = 0; g < c_groups; ++g)
        {
            // Series up to x^7 and x^8, below 1e-9 for x < 0.5; the double angle keeps x small.
            const Lanes x = m_halfStep[g] * ratio;
            const Lanes y = x * x;
            const Lanes s = x * (1.f - y * (1.f / 6.f) * (1.f - y * (1.f / 20.f) * (1.f - y * (1.f / 42.f))));
            const Lanes c =
                1.f - y * 0.5f * (1.f - y * (1.f / 12.f) * (1.f - y * (1.f / 30.f) * (1.f - y * (1.f / 56.f))));
            Rotation rotation{s, c};
            rotation.doubleAngle();
            m_step[g] = rotation;
            for (size_t n = BlockSize; n > 1; n /= 2)
            {
                rotation.doubleAngle();
            }
            m_jump[g] = rotation;
        }
    }

    void clearContacts(const size_t bus) noexcept
    {
        m_contacts[bus] = {};
        m_changed[bus] = true;
    }

    /// Adds a closed contact between a wheel (1 to 91) and a bus. Contacts on the same wheel add up.
    void addContact(const size_t bus, const int wheel, const float gain) noexcept
    {
        assert(bus < NumBusses && wheel >= 1 && wheel <= Tonewheel::c_wheels);
        m_contacts[bus][c_padding + static_cast<size_t>(wheel - 1)] += gain;
        m_changed[bus] = true;
    }

    /// Renders the next block, replacing out. Gains reach the current contacts at its end.
    void process(Block& out) noexcept
    {
        for (size_t bus = 0; bus < NumBusses; ++bus)
        {
            if (m_changed[bus])
            {
                updateTargets(bus);
                m_changed[bus] = false;
            }
        }
        std::array<std::array<Lanes, NumBusses>, BlockSize> sum{};
        for (size_t g = 0; g < c_groups; ++g)
        {
            if (isSilent(g))
            {
                turn(g);
            }
            else
            {
                render(g, sum);
            }
        }
        for (size_t bus = 0; bus < NumBusses; ++bus)
        {
            for (size_t n = 0; n < BlockSize; ++n)
            {
                out[bus][n] = sum[n][bus].total();
            }
        }
    }

  private:
    static constexpr double c_pi{3.14159265358979323846};
    static constexpr size_t c_lanes{8};
    static constexpr size_t c_slots{96};
    static constexpr size_t c_groups{c_slots / c_lanes};
    static constexpr int c_second{12};
    static constexpr int c_third{19};
    static constexpr int c_fifth{28};
    /// Room below wheel 1 and above slot 96, so that overtones and leakage need no range checks.
    static constexpr size_t c_padding{c_fifth};

    using Quad [[gnu::vector_size(16)]] = float;

    struct Lanes
    {
        Quad low;
        Quad high;

        [[nodiscard]] friend Lanes operator+(const Lanes& a, const Lanes& b) noexcept
        {
            return {a.low + b.low, a.high + b.high};
        }

        [[nodiscard]] friend Lanes operator-(const Lanes& a, const Lanes& b) noexcept
        {
            return {a.low - b.low, a.high - b.high};
        }

        [[nodiscard]] friend Lanes operator-(const float a, const Lanes& b) noexcept
        {
            return {a - b.low, a - b.high};
        }

        [[nodiscard]] friend Lanes operator*(const Lanes& a, const Lanes& b) noexcept
        {
            return {a.low * b.low, a.high * b.high};
        }

        [[nodiscard]] friend Lanes operator*(const Lanes& a, const float b) noexcept
        {
            return {a.low * b, a.high * b};
        }

        [[nodiscard]] float total() const noexcept
        {
            const Quad half = low + high;
            return half[0] + half[1] + half[2] + half[3];
        }
    };
    static_assert(sizeof(Lanes) == c_lanes * sizeof(float));

    struct Rotation
    {
        Lanes sine;
        Lanes cosine;

        void doubleAngle() noexcept
        {
            const Lanes doubled = sine * cosine * 2.f;
            cosine = 1.f - sine * sine * 2.f;
            sine = doubled;
        }
    };

    using Bank = std::array<Lanes, c_groups>;
    using Slots = std::array<float, c_slots>;
    using Padded = std::array<float, c_slots + 2 * c_padding>;

    [[nodiscard]] static constexpr int wheelAt(const size_t slot) noexcept
    {
        return static_cast<int>(slot) + 1;
    }

    [[nodiscard]] static Lanes toLanes(const Slots& slots, const size_t group) noexcept
    {
        Lanes lanes;
        std::memcpy(&lanes, slots.data() + group * c_lanes, sizeof(lanes));
        return lanes;
    }

    [[nodiscard]] static Bank toBank(const Slots& slots) noexcept
    {
        Bank bank;
        for (size_t g = 0; g < c_groups; ++g)
        {
            bank[g] = toLanes(slots, g);
        }
        return bank;
    }

    void fillOvertones() noexcept
    {
        using Tonewheel::Detail::Point;
        constexpr std::array<Point, 5> c_secondDb{{{13, -12.f}, {25, -26.f}, {37, -33.f}, {49, -40.f}, {58, -45.f}}};
        constexpr std::array<Point, 2> c_thirdDb{{{13, -27.f}, {25, -53.f}}};
        for (int wheel = 1; wheel <= Tonewheel::c_wheels; ++wheel)
        {
            const bool isComplex = wheel < Tonewheel::c_lowestManualWheel;
            const auto gainAt = [wheel](const auto& table)
            { return Tonewheel::Detail::decibelToGain(Tonewheel::Detail::interpolate(table, wheel)); };
            addOvertone(m_second, wheel, c_second, isComplex ? 0.f : gainAt(c_secondDb));
            addOvertone(m_third, wheel, c_third, isComplex ? 1.f / 3.f : gainAt(c_thirdDb));
            addOvertone(m_fifth, wheel, c_fifth, isComplex ? 1.f / 5.f : 0.f);
        }
    }

    static void addOvertone(Padded& table, const int wheel, const int distance, const float gain) noexcept
    {
        if (wheel + distance <= Tonewheel::c_wheels)
        {
            table[c_padding + static_cast<size_t>(wheel - 1)] = gain;
        }
    }

    /// How much of a played wheel is heard from each of its two neighbours.
    void fillLeakage() noexcept
    {
        constexpr std::array<Tonewheel::Detail::Point, 2> c_neighbourDb{{{42, -35.f}, {54, -51.f}}};
        for (int wheel = 1; wheel <= Tonewheel::c_wheels; ++wheel)
        {
            m_leakage[c_padding + static_cast<size_t>(wheel - 1)] =
                Tonewheel::Detail::decibelToGain(Tonewheel::Detail::interpolate(c_neighbourDb, wheel));
        }
    }

    void updateTargets(const size_t bus) noexcept
    {
        const Padded& contacts = m_contacts[bus];
        Slots target{};
        for (size_t i = 0; i < Tonewheel::c_wheels; ++i)
        {
            const size_t p = c_padding + i;
            const auto from = [&contacts](const Padded& table, const size_t at) { return contacts[at] * table[at]; };
            target[i] = contacts[p] + from(m_second, p - c_second) + from(m_third, p - c_third) +
                        from(m_fifth, p - c_fifth) + from(m_leakage, p - 1) + from(m_leakage, p + 1);
        }
        for (size_t g = 0; g < c_groups; ++g)
        {
            m_target[g][bus] = toLanes(target, g);
            const auto first = target.begin() + static_cast<std::ptrdiff_t>(g * c_lanes);
            m_isTargetOpen[g][bus] = std::any_of(first, first + c_lanes, [](const float x) { return x != 0.f; });
        }
    }

    [[nodiscard]] bool isSilent(const size_t g) const noexcept
    {
        constexpr std::array<bool, NumBusses> c_none{};
        return m_isGainOpen[g] == c_none && m_isTargetOpen[g] == c_none;
    }

    void turn(const size_t g) noexcept
    {
        Lanes sine = m_sine[g];
        Lanes cosine = m_cosine[g];
        rotate(sine, cosine, m_jump[g]);
        store(g, sine, cosine);
    }

    void render(const size_t g, std::array<std::array<Lanes, NumBusses>, BlockSize>& sum) noexcept
    {
        Lanes sine = m_sine[g];
        Lanes cosine = m_cosine[g];
        const Rotation step = m_step[g];
        std::array<Lanes, NumBusses> gain = m_gain[g];
        std::array<Lanes, NumBusses> slope;
        for (size_t bus = 0; bus < NumBusses; ++bus)
        {
            slope[bus] = (m_target[g][bus] - gain[bus]) * (1.f / static_cast<float>(BlockSize));
        }
        for (size_t n = 0; n < BlockSize; ++n)
        {
            rotate(sine, cosine, step);
            for (size_t bus = 0; bus < NumBusses; ++bus)
            {
                gain[bus] = gain[bus] + slope[bus];
                sum[n][bus] = sum[n][bus] + sine * gain[bus];
            }
        }
        store(g, sine, cosine);
        m_gain[g] = m_target[g];
        m_isGainOpen[g] = m_isTargetOpen[g];
    }

    static void rotate(Lanes& sine, Lanes& cosine, const Rotation& by) noexcept
    {
        const Lanes turned = sine * by.cosine + cosine * by.sine;
        cosine = cosine * by.cosine - sine * by.sine;
        sine = turned;
    }

    /// One Newton step of 1 / sqrt(s^2 + c^2) around 1 removes the drift of the length.
    void store(const size_t g, const Lanes& sine, const Lanes& cosine) noexcept
    {
        const Lanes correction = 1.5f - (sine * sine + cosine * cosine) * 0.5f;
        m_sine[g] = sine * correction;
        m_cosine[g] = cosine * correction;
    }

    Bank m_sine{};
    Bank m_cosine{};
    Bank m_halfStep{};
    std::array<Rotation, c_groups> m_step{};
    std::array<Rotation, c_groups> m_jump{};
    std::array<std::array<Lanes, NumBusses>, c_groups> m_gain{};
    std::array<std::array<Lanes, NumBusses>, c_groups> m_target{};
    std::array<std::array<bool, NumBusses>, c_groups> m_isGainOpen{};
    std::array<std::array<bool, NumBusses>, c_groups> m_isTargetOpen{};
    std::array<Padded, NumBusses> m_contacts{};
    std::array<bool, NumBusses> m_changed{};
    Padded m_second{};
    Padded m_third{};
    Padded m_fifth{};
    Padded m_leakage{};
};

}
