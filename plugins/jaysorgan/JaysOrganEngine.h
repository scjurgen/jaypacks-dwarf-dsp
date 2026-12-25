#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "dsp/Generators/KeyClick.h"
#include "dsp/Generators/PercussionDecay.h"
#include "dsp/Generators/TonewheelBank.h"
#include "dsp/Numbers/Convert.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/SynthHandling/SustainPedalHandler.h"

namespace jp
{

/// The three keyboard areas; the numbers are the busses of the tonewheel bank.
enum class OrganArea : size_t
{
    Upper,
    Lower,
    Pedal
};

/**
 * @brief The sound of Jays Organ, without ports and script: MIDI in, one channel out.
 *
 * Areas: two split points divide one keyboard into pedal, lower and upper. A key belongs to the area it was struck in
 * until it is released. All MIDI channels are one keyboard.
 *
 * Contacts: every area has eight drawbars, each a distance in semitones and a position of 0 to 8. A key closes one
 * contact per drawbar, each at its own moment within c_contactSpread, over c_contactSeconds; it opens them together,
 * over the same time, without a click. The level of a contact follows the taper of the nearest real drawbar
 * (Tonewheel::taperOhms). The pedal has no taper table and is the only area that reaches wheels 1 to 12. Velocity does
 * nothing, as on the instrument.
 *
 * Percussion: a further contact of the upper area on a bus of its own with a decaying gain. It starts with a key only
 * if no other key of the area sounds, and all keys share the decay, as on the instrument; or with every key, each with
 * its own decay. Harmonic, level and time hold from the next key on.
 *
 * Click: one KeyClick for all areas. A strike is as loud as the drawbars of its area together, so a key without
 * drawbars has no click.
 *
 * Changes: drawbars move at most by their full range in c_drawbarSeconds; a drawbar that gets another distance first
 * goes to 0. Contacts are only computed for areas in which something moves. The output is linear up to c_knee and then
 * bends towards 1, because many keys on one wheel add up in phase.
 *
 * Rendered in blocks of 16 samples that do not depend on the host's block size. setSampleRate() must come first.
 * Everything but setSampleRate() is real-time safe.
 * @see https://doi.org/10.1121/1.5003796 (contact order and times)
 * @see https://archive.org/details/HSM4952016 (percussion)
 * @see https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html
 */
class JaysOrganEngine : private NoteListener
{
  public:
    static constexpr size_t c_areas{3};
    static constexpr size_t c_drawbars{8};
    static constexpr size_t c_blockSize{16};
    static constexpr int c_defaultPedalSplit{36};
    static constexpr int c_defaultLowerSplit{60};
    static constexpr float c_contactSeconds{0.004f};
    static constexpr float c_contactSpread{0.003f};
    static constexpr float c_percussionAttack{0.002f};
    static constexpr float c_drawbarSeconds{0.02f};
    static constexpr float c_bendSemitones{2.0f};
    static constexpr float c_volumeSmoothingMs{5.0f};
    static constexpr float c_knee{0.7f};
    /// A full drawbar at middle C with the volume at 0 dB.
    static constexpr float c_outputGain{0.08f};
    /// The percussion against a full drawbar in the recordings (docs/references.md, "Tonewheel organ").
    static constexpr float c_defaultPercussionDb{5.5f};
    /// Strike against a full drawbar; chosen so that the click is about 30 dB below the tone above 3 kHz.
    static constexpr float c_defaultClick{0.1f};

    explicit JaysOrganEngine(const uint64_t seedValue = Random::c_defaultSeed)
        : m_seed(seedValue)
        , m_random(seedValue)
    {
        fillTables();
        constexpr std::array<int, c_drawbars> c_distances{-12, 7, 0, 12, 19, 24, 28, 36};
        constexpr std::array<std::array<float, c_drawbars>, c_areas> c_positions{
            {{8.0f, 8.0f, 8.0f}, {0.0f, 0.0f, 8.0f, 4.0f}, {8.0f, 0.0f, 5.0f}}};
        for (size_t area = 0; area < c_areas; ++area)
        {
            for (size_t i = 0; i < c_drawbars; ++i)
            {
                setDrawbar(static_cast<OrganArea>(area), i, c_distances[i], c_positions[area][i]);
            }
        }
        m_volume.snapTo(1.0f);
        setSampleRate(48000.0f);
    }

    JaysOrganEngine(const JaysOrganEngine&) = delete;
    JaysOrganEngine& operator=(const JaysOrganEngine&) = delete;

    void setSampleRate(const float sampleRate)
    {
        const float blocksPerSecond = sampleRate / static_cast<float>(c_blockSize);
        m_contactStep = 1.0f / (c_contactSeconds * blocksPerSecond);
        m_percussionStep = 1.0f / (c_percussionAttack * blocksPerSecond);
        m_drawbarStep = 1.0f / (c_drawbarSeconds * blocksPerSecond);
        m_spreadBlocks = c_contactSpread * blocksPerSecond;
        m_volume.setSampleRate(sampleRate);
        m_volume.setTimeMs(c_volumeSmoothingMs);
        m_bank.emplace(sampleRate);
        m_click.emplace(sampleRate, m_seed);
        m_click->setLength(m_clickSeconds);
        m_click->setBrightness(m_clickHz);
        m_sharedDecay = PercussionDecay{sampleRate};
        for (Key& key : m_keys)
        {
            key.decay = PercussionDecay{sampleRate};
        }
        m_sustain.setListener(this);
        reset();
    }

    /// Silence at once, no key down, the drawbars and the volume at their targets, the random sequences restarted.
    void reset() noexcept
    {
        m_sustain.allNotesOff();
        for (Key& key : m_keys)
        {
            key.contacts = {};
            key.percussion = 0.0f;
            key.isDown = false;
            key.isSounding = false;
            key.decay.reset();
        }
        m_keysDown = {};
        m_sharedDecay.reset();
        for (auto& area : m_drawbars)
        {
            for (Drawbar& drawbar : area)
            {
                drawbar.semitones = drawbar.wantedSemitones;
                drawbar.taper = nearestDrawbar(drawbar.semitones);
                drawbar.gain = drawbar.wantedGain;
            }
        }
        m_volume.snapTo(m_volume.getTarget());
        m_isMoving = {};
        m_isPercussionOpen = false;
        m_bank->reset();
        m_bank->setTuning(1.0f);
        m_click->reset();
        m_random.seed(m_seed);
        m_position = c_blockSize;
    }

    /// Notes below pedalSplit play the pedal, below lowerSplit the lower area, the others the upper. For new keys.
    void setSplits(const int pedalSplit, const int lowerSplit) noexcept
    {
        m_pedalSplit = pedalSplit;
        m_lowerSplit = lowerSplit;
    }

    /// Distance from the key in semitones and position 0 (off) to 8 (full), 3 dB per step.
    void setDrawbar(const OrganArea area, const size_t index, const int semitones, const float position) noexcept
    {
        if (index >= c_drawbars)
        {
            return;
        }
        Drawbar& drawbar = m_drawbars[static_cast<size_t>(area)][index];
        drawbar.wantedSemitones = std::clamp(semitones, -c_farthest, c_farthest);
        drawbar.wantedGain =
            Tonewheel::drawbarGain(std::clamp(position, 0.0f, static_cast<float>(Tonewheel::c_fullDrawbar)));
        m_isMoving[static_cast<size_t>(area)] = true;
    }

    void setPercussionOn(const bool isOn) noexcept
    {
        m_isPercussionOn = isOn;
    }

    /// Distance from the key, 12 for the 2nd and 19 for the 3rd harmonic.
    void setPercussionHarmonic(const int semitones) noexcept
    {
        m_percussionSemitones = std::clamp(semitones, -c_farthest, c_farthest);
    }

    /// Against a full drawbar.
    void setPercussionLevel(const float decibels) noexcept
    {
        m_percussionGain = dbToGain(decibels);
    }

    void setPercussionTime(const float seconds) noexcept
    {
        m_percussionSeconds = seconds;
    }

    /// true: every key starts it. false: only a key struck while no other key of the upper area sounds.
    void setPercussionOnEveryKey(const bool isEveryKey) noexcept
    {
        m_isPercussionOnEveryKey = isEveryKey;
    }

    /// Strike against a full drawbar, 0 for no click.
    void setClickLevel(const float gain) noexcept
    {
        m_clickGain = std::max(gain, 0.0f);
    }

    void setClickLength(const float seconds) noexcept
    {
        m_clickSeconds = seconds;
        m_click->setLength(seconds);
    }

    void setClickBrightness(const float hz) noexcept
    {
        m_clickHz = hz;
        m_click->setBrightness(hz);
    }

    void setVolume(const float decibels) noexcept
    {
        m_volume.setTarget(dbToGain(decibels));
    }

    /// Notes, sustain pedal (CC 64), pitch bend, all sound off (CC 120) and all notes off (CC 123), on any channel.
    void midi(const uint8_t* msg, const uint32_t size) noexcept
    {
        if (size < 3)
        {
            return;
        }
        switch (msg[0] & 0xF0)
        {
            case 0x90:
                if (msg[2] > 0)
                {
                    m_sustain.noteOn(0, msg[1] & 0x7F, msg[2]);
                    break;
                }
                [[fallthrough]];
            case 0x80:
                m_sustain.noteOff(0, msg[1] & 0x7F, msg[2]);
                break;
            case 0xB0:
                controller(msg[1], msg[2]);
                break;
            case 0xE0:
                bend((static_cast<int>(msg[2]) << 7) | msg[1]);
                break;
            default:
                break;
        }
    }

    void process(float* out, const size_t numSamples) noexcept
    {
        for (size_t n = 0; n < numSamples; ++n)
        {
            if (m_position == c_blockSize)
            {
                renderBlock();
            }
            out[n] = soften(m_out[m_position] * m_volume.next());
            ++m_position;
        }
    }

    /// Keys that are down or held by the sustain pedal.
    [[nodiscard]] size_t activeKeys() const noexcept
    {
        return m_sustain.activeCount();
    }

  private:
    static constexpr size_t c_notes{128};
    static constexpr size_t c_percussionBus{c_areas};
    static constexpr int c_farthest{48};
    /// Key 1 of a manual is C2, MIDI note 36; at 8' it plays wheel 13.
    static constexpr int c_noteOfKeyZero{35};
    static constexpr uint8_t c_ccSustainPedal{64};
    static constexpr uint8_t c_ccAllSoundOff{120};
    static constexpr uint8_t c_ccAllNotesOff{123};
    static constexpr int c_bendCentre{8192};

    using Bank = TonewheelBank<c_blockSize, c_areas + 1>;

    struct Drawbar
    {
        int semitones{0};
        int wantedSemitones{0};
        size_t taper{0};
        float gain{0.0f};
        float wantedGain{0.0f};
    };

    struct Key
    {
        /// Per drawbar how far the contact is closed, 0 to 1; negative while it waits.
        std::array<float, c_drawbars> contacts{};
        OrganArea area{OrganArea::Upper};
        bool isDown{false};
        bool isSounding{false};
        bool hasOwnDecay{false};
        float percussion{0.0f};
        float percussionGain{0.0f};
        int percussionWheel{1};
        PercussionDecay decay{48000.0f};
    };

    static float approach(const float value, const float target, const float step) noexcept
    {
        return value < target ? std::min(value + step, target) : std::max(value - step, target);
    }

    static float soften(const float x) noexcept
    {
        const float size = std::fabs(x);
        if (size <= c_knee)
        {
            return x;
        }
        constexpr float c_room{1.0f - c_knee};
        return std::copysign(c_knee + c_room * std::tanh((size - c_knee) / c_room), x);
    }

    [[nodiscard]] OrganArea areaOf(const int note) const noexcept
    {
        if (note < m_pedalSplit)
        {
            return OrganArea::Pedal;
        }
        return note < m_lowerSplit ? OrganArea::Lower : OrganArea::Upper;
    }

    [[nodiscard]] static int wheelOf(const OrganArea area, const int note, const int semitones) noexcept
    {
        const int key = note - c_noteOfKeyZero;
        if (area != OrganArea::Pedal)
        {
            return Tonewheel::wheelOf(key, semitones);
        }
        int wheel = key + Tonewheel::c_lowestManualWheel - 1 + semitones;
        while (wheel < 1)
        {
            wheel += 12;
        }
        return wheel < Tonewheel::c_lowestManualWheel ? wheel : Tonewheel::foldBack(wheel);
    }

    /// The real drawbar nearest to a distance; its taper is used.
    [[nodiscard]] static size_t nearestDrawbar(const int semitones) noexcept
    {
        size_t nearest = 0;
        for (size_t i = 1; i < Tonewheel::c_drawbarOffsets.size(); ++i)
        {
            if (std::abs(Tonewheel::c_drawbarOffsets[i] - semitones) <
                std::abs(Tonewheel::c_drawbarOffsets[nearest] - semitones))
            {
                nearest = i;
            }
        }
        return nearest;
    }

    void fillTables() noexcept
    {
        for (size_t wheel = 1; wheel <= Tonewheel::c_wheels; ++wheel)
        {
            m_wheelGain[wheel] = Tonewheel::wheelGain(static_cast<int>(wheel));
        }
        constexpr float c_referenceOhms = Tonewheel::taperOhms(2, 25);
        for (size_t row = 0; row < m_taperGain.size(); ++row)
        {
            for (size_t note = 0; note < c_notes; ++note)
            {
                m_taperGain[row][note] =
                    c_referenceOhms / Tonewheel::taperOhms(row, static_cast<int>(note) - c_noteOfKeyZero);
            }
        }
    }

    [[nodiscard]] float contactGain(const OrganArea area, const size_t note, const int wheel,
                                    const size_t taper) const noexcept
    {
        const float level = m_wheelGain[static_cast<size_t>(wheel)];
        return area == OrganArea::Pedal ? level : level * m_taperGain[taper][note];
    }

    void controller(const uint8_t number, const uint8_t value) noexcept
    {
        if (number == c_ccSustainPedal)
        {
            m_sustain.setSustain(value >= 64);
        }
        else if (number == c_ccAllSoundOff || number == c_ccAllNotesOff)
        {
            m_sustain.allNotesOff();
        }
    }

    void bend(const int value) noexcept
    {
        const int span = value < c_bendCentre ? c_bendCentre : c_bendCentre - 1;
        const float position = static_cast<float>(value - c_bendCentre) / static_cast<float>(span);
        m_bank->setTuning(noteIntervalToRatio(position * c_bendSemitones));
    }

    void noteOn(const int /*channel*/, const int note, const int /*velocity*/) noexcept override
    {
        Key& key = m_keys[static_cast<size_t>(note)];
        const OrganArea area = areaOf(note);
        if (key.isSounding && key.area != area)
        {
            // The key still fades in its old area: that bus drops it within one block.
            m_isMoving[static_cast<size_t>(key.area)] = true;
            key.contacts = {};
        }
        key.area = area;
        key.isDown = true;
        key.isSounding = true;
        for (float& contact : key.contacts)
        {
            if (contact <= 0.0f)
            {
                contact = -m_random.uniform() * m_spreadBlocks * m_contactStep;
            }
        }
        key.percussion = 0.0f;
        key.percussionGain = 0.0f;
        const bool isFirst = m_keysDown[static_cast<size_t>(area)]++ == 0;
        if (area == OrganArea::Upper && m_isPercussionOn)
        {
            startPercussion(key, note, isFirst);
        }
        m_isMoving[static_cast<size_t>(area)] = true;
        strikeClick(area);
    }

    void noteOff(const int /*channel*/, const int note, const int /*velocity*/) noexcept override
    {
        Key& key = m_keys[static_cast<size_t>(note)];
        key.isDown = false;
        --m_keysDown[static_cast<size_t>(key.area)];
        m_isMoving[static_cast<size_t>(key.area)] = true;
    }

    void startPercussion(Key& key, const int note, const bool isFirst) noexcept
    {
        key.percussionWheel = wheelOf(OrganArea::Upper, note, m_percussionSemitones);
        key.percussionGain = m_percussionGain * contactGain(OrganArea::Upper, static_cast<size_t>(note),
                                                            key.percussionWheel, nearestDrawbar(m_percussionSemitones));
        key.hasOwnDecay = m_isPercussionOnEveryKey;
        if (key.hasOwnDecay || isFirst)
        {
            PercussionDecay& decay = key.hasOwnDecay ? key.decay : m_sharedDecay;
            decay.setTime(m_percussionSeconds);
            decay.trigger();
        }
        m_isPercussionOpen = true;
    }

    void strikeClick(const OrganArea area) noexcept
    {
        float power = 0.0f;
        for (const Drawbar& drawbar : m_drawbars[static_cast<size_t>(area)])
        {
            power += drawbar.wantedGain * drawbar.wantedGain;
        }
        if (area == OrganArea::Upper && m_isPercussionOn)
        {
            power += m_percussionGain * m_percussionGain;
        }
        if (m_clickGain > 0.0f && power > 0.0f)
        {
            m_click->strike(m_clickGain * std::sqrt(power));
        }
    }

    /// Moves the drawbars of an area by one block; true while one is on its way.
    bool moveDrawbars(const size_t area) noexcept
    {
        bool isMoving = false;
        for (Drawbar& drawbar : m_drawbars[area])
        {
            if (drawbar.semitones != drawbar.wantedSemitones && drawbar.gain == 0.0f)
            {
                drawbar.semitones = drawbar.wantedSemitones;
                drawbar.taper = nearestDrawbar(drawbar.semitones);
            }
            const float target = drawbar.semitones == drawbar.wantedSemitones ? drawbar.wantedGain : 0.0f;
            drawbar.gain = approach(drawbar.gain, target, m_drawbarStep);
            isMoving |= drawbar.gain != drawbar.wantedGain || drawbar.semitones != drawbar.wantedSemitones;
        }
        return isMoving;
    }

    /// Moves the contacts of a key by one block; true while one is on its way.
    bool moveContacts(Key& key) const noexcept
    {
        const float target = key.isDown ? 1.0f : 0.0f;
        bool isMoving = false;
        bool isOpen = true;
        for (float& contact : key.contacts)
        {
            contact = key.isDown || contact > 0.0f ? approach(contact, target, m_contactStep) : 0.0f;
            isMoving |= contact != target;
            isOpen &= contact == 0.0f;
        }
        key.isSounding = key.isDown || !isOpen;
        return isMoving;
    }

    void updateArea(const size_t area) noexcept
    {
        bool isMoving = moveDrawbars(area);
        m_bank->clearContacts(area);
        const auto& drawbars = m_drawbars[area];
        for (size_t note = 0; note < c_notes; ++note)
        {
            Key& key = m_keys[note];
            if (!key.isSounding || key.area != static_cast<OrganArea>(area))
            {
                continue;
            }
            isMoving |= moveContacts(key);
            for (size_t i = 0; i < c_drawbars; ++i)
            {
                const float level = std::max(key.contacts[i], 0.0f) * drawbars[i].gain;
                if (level > 0.0f)
                {
                    const int wheel = wheelOf(key.area, static_cast<int>(note), drawbars[i].semitones);
                    m_bank->addContact(area, wheel, level * contactGain(key.area, note, wheel, drawbars[i].taper));
                }
            }
        }
        m_isMoving[area] = isMoving;
    }

    void updatePercussion() noexcept
    {
        m_bank->clearContacts(c_percussionBus);
        const float shared = m_sharedDecay.advance(c_blockSize);
        bool isOpen = false;
        for (Key& key : m_keys)
        {
            if (key.percussionGain == 0.0f)
            {
                continue;
            }
            const float decay = key.hasOwnDecay ? key.decay.advance(c_blockSize) : shared;
            key.percussion = approach(key.percussion, key.isDown ? 1.0f : 0.0f, m_percussionStep);
            const float level = key.percussion * decay;
            if (level > 0.0f)
            {
                m_bank->addContact(c_percussionBus, key.percussionWheel, level * key.percussionGain);
                isOpen = true;
            }
            else
            {
                key.percussionGain = 0.0f;
                key.percussion = 0.0f;
            }
        }
        m_isPercussionOpen = isOpen;
    }

    void renderBlock() noexcept
    {
        for (size_t area = 0; area < c_areas; ++area)
        {
            if (m_isMoving[area])
            {
                updateArea(area);
            }
        }
        if (m_isPercussionOpen)
        {
            updatePercussion();
        }
        m_bank->process(m_busses);
        for (size_t n = 0; n < c_blockSize; ++n)
        {
            m_out[n] = 0.0f;
            for (const auto& bus : m_busses)
            {
                m_out[n] += bus[n];
            }
        }
        m_click->processAdding(m_out.data(), c_blockSize);
        for (float& x : m_out)
        {
            x *= c_outputGain;
        }
        m_position = 0;
    }

    uint64_t m_seed;
    Random m_random;
    std::optional<Bank> m_bank;
    std::optional<KeyClick> m_click;
    SustainPedalHandler<c_notes> m_sustain;
    std::array<Key, c_notes> m_keys{};
    std::array<int, c_areas> m_keysDown{};
    std::array<std::array<Drawbar, c_drawbars>, c_areas> m_drawbars{};
    std::array<bool, c_areas> m_isMoving{};
    std::array<float, Tonewheel::c_wheels + 1> m_wheelGain{};
    std::array<std::array<float, c_notes>, Tonewheel::c_drawbarOffsets.size()> m_taperGain{};
    PercussionDecay m_sharedDecay{48000.0f};
    OnePoleSmoother m_volume;
    Bank::Block m_busses{};
    std::array<float, c_blockSize> m_out{};
    size_t m_position{c_blockSize};

    int m_pedalSplit{c_defaultPedalSplit};
    int m_lowerSplit{c_defaultLowerSplit};
    bool m_isPercussionOn{false};
    bool m_isPercussionOnEveryKey{false};
    bool m_isPercussionOpen{false};
    int m_percussionSemitones{12};
    float m_percussionGain{dbToGain(c_defaultPercussionDb)};
    float m_percussionSeconds{PercussionDecay::c_fastSeconds};
    float m_clickGain{c_defaultClick};
    float m_clickSeconds{KeyClick::c_defaultSeconds};
    float m_clickHz{KeyClick::c_defaultBrightness};
    float m_contactStep{1.0f};
    float m_percussionStep{1.0f};
    float m_drawbarStep{1.0f};
    float m_spreadBlocks{0.0f};
};

}
