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
#include "dsp/Synthesizer/MpeCurve.h"
#include "dsp/Synthesizer/MpeZone.h"

namespace jp
{

/// The three keyboard areas; the numbers are the busses of the tonewheel bank.
enum class OrganArea : size_t
{
    Upper,
    Lower,
    Pedal
};

/// What pitch bend (without MPE: of any channel, with MPE: of a member channel) and CC 2 do.
enum class OrganSlide
{
    Off,      ///< a key plays the note it was struck as; without MPE pitch bend glides the whole organ
    Snap,     ///< moves the key in semitones, the percussion goes on
    Retrigger ///< moves the key in semitones, the percussion starts as with a key struck anew
};

/**
 * @brief The sound of Jays Organ, without ports and script: MIDI in, one channel out.
 *
 * Areas: two split points divide one keyboard into pedal, lower and upper. A key belongs to the area it was struck in
 * until it is released. Notes above c_highestNote are ignored: foldback would only repeat the octave below.
 *
 * Contacts: every area has eight drawbars, each a distance in semitones and a position of 0 to 8. A key closes one
 * contact per drawbar, each at its own moment within c_contactSpread, over c_contactSeconds; it opens them together,
 * over the same time, without a click. The level of a contact follows the taper of the nearest real drawbar
 * (Tonewheel::taperOhms). The pedal has no taper table and is the only area that reaches wheels 1 to 12. Velocity does
 * nothing, as on the instrument.
 *
 * Expression: pressure and Y (CC 74 or the mod wheel), 0 to 1 each, move the drawbars of a single key: every drawbar
 * has an amount for each, in positions, added to its own position. Without MPE all channels are one keyboard and only
 * poly pressure is per key. With MPE a key follows its own channel, or the master channel of the MPE zone where
 * that is higher; a key whose finger is up under the sustain pedal keeps the values it had.
 *
 * Pitch bend: on one shaft a single key cannot glide, so OrganSlide chooses. Off: the bend turns the shaft and
 * everything glides; with MPE only the master channel does that and the bend of a finger is ignored. Snap and
 * Retrigger: the keys of the channel (without MPE all of them) step in semitones. A key lets go and plays the
 * neighbour, as a player does who slides from a wrong note to the right one. The new contacts click and the key keeps
 * its area. A step comes when the finger or wheel is c_slideHysteresis past the middle between two semitones, so a
 * vibrato around the middle does not trill. The master channel always turns the shaft. One range holds for all of it
 * (setBendRange()), but the shaft turns at most at double speed, the limit of TonewheelBank.
 *
 * CC 2 stands in for the bend of a finger where a controller sends no pitch bend, with the law of Morphexsynth: upwards
 * only, 127 is 2 semitones at the range of 12. It follows OrganSlide on every channel, so without MPE and on the master
 * channel it steps all keys of the channel together; it never turns the shaft.
 *
 * Percussion: a further contact of the upper area on a bus of its own with a decaying gain. It starts with a key only
 * if no other key of the area sounds, and all keys share the decay, as on the instrument; or with every key, each with
 * its own decay. Harmonic, level and time hold from the next key on.
 *
 * Click: one KeyClick for all areas. A strike is as loud as the drawbars of its area together, so a key without
 * drawbars has no click.
 *
 * Changes: drawbars and expression move at most by their full range in c_drawbarSeconds; a drawbar that gets another
 * distance first goes to 0. Between 0 and 1 a drawbar fades in linearly, so that it does not jump to -21 dB. Contacts
 * are only computed for areas in which something moves. The output is linear up to c_knee and then bends towards 1,
 * because many keys on one wheel add up in phase.
 *
 * Rendered in blocks of 16 samples that do not depend on the host's block size. setSampleRate() must come first.
 * Everything but setSampleRate() is real-time safe.
 * @see https://doi.org/10.1121/1.5003796 (contact order and times)
 * @see https://archive.org/details/HSM4952016 (percussion)
 * @see https://midi.org/mpe-midi-polyphonic-expression
 * @see https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html
 */
class JaysOrganEngine : private NoteListener
{
  public:
    static constexpr size_t c_areas{3};
    static constexpr size_t c_drawbars{8};
    static constexpr size_t c_blockSize{16};
    /// The key whose 8' is the highest wheel; a key slides no further either.
    static constexpr int c_highestNote{114};
    static constexpr int c_defaultPedalSplit{36};
    static constexpr int c_defaultLowerSplit{60};
    static constexpr float c_contactSeconds{0.004f};
    static constexpr float c_contactSpread{0.003f};
    static constexpr float c_percussionAttack{0.002f};
    static constexpr float c_drawbarSeconds{0.02f};
    /// The shaft glides up by an octave at most.
    static constexpr float c_highestGlide{12.0f};
    /// As in Morphexsynth; the default of the MPE specification for a finger is 48.
    static constexpr int c_defaultBendRange{12};
    static constexpr int c_widestBendRange{24};
    static constexpr float c_slideHysteresis{0.1f};
    static constexpr float c_volumeSmoothingMs{5.0f};
    static constexpr float c_knee{0.7f};
    /// A full drawbar at middle C with the volume at 0 dB.
    static constexpr float c_outputGain{0.08f};
    /// The percussion against a full drawbar in the recordings (docs/references.md, "Tonewheel organ").
    static constexpr float c_defaultPercussionDb{5.5f};
    static constexpr int c_defaultPercussionHarmonic{12};
    /// Strike against a full drawbar; chosen so that the click is about 30 dB below the tone above 3 kHz.
    static constexpr float c_defaultClick{0.1f};

    explicit JaysOrganEngine(const uint64_t seedValue = Random::c_defaultSeed)
        : m_seed(seedValue)
        , m_random(seedValue)
    {
        fillTables();
        setDefaults();
        m_volume.snapTo(1.0f);
        setSampleRate(48000.0f);
    }

    JaysOrganEngine(const JaysOrganEngine&) = delete;
    JaysOrganEngine& operator=(const JaysOrganEngine&) = delete;

    /// The registration, splits, percussion and click of a new organ; the volume, MPE and the keys stay as they are.
    void setDefaults() noexcept
    {
        constexpr std::array<int, c_drawbars> c_distances{-12, 7, 0, 12, 19, 24, 28, 36};
        constexpr std::array<std::array<float, c_drawbars>, c_areas> c_positions{
            {{8.0f, 8.0f, 8.0f}, {0.0f, 0.0f, 8.0f, 4.0f}, {8.0f, 0.0f, 5.0f}}};
        for (size_t area = 0; area < c_areas; ++area)
        {
            for (size_t i = 0; i < c_drawbars; ++i)
            {
                setDrawbar(static_cast<OrganArea>(area), i, c_distances[i], c_positions[area][i]);
                setDrawbarExpression(static_cast<OrganArea>(area), i, 0.0f, 0.0f);
            }
        }
        setSplits(c_defaultPedalSplit, c_defaultLowerSplit);
        setPercussionOn(false);
        setPercussionHarmonic(c_defaultPercussionHarmonic);
        setPercussionLevel(c_defaultPercussionDb);
        setPercussionTime(PercussionDecay::c_fastSeconds);
        setPercussionOnEveryKey(false);
        setPercussionMutesLast(false);
        setClickLevel(c_defaultClick);
        setClickLength(KeyClick::c_defaultSeconds);
        setClickBrightness(KeyClick::c_defaultBrightness);
    }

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
            key.isDown = false;
            key.isSounding = false;
            key.contacts = {};
            key.percussion = 0.0f;
            key.percussionGain = 0.0f;
            key.decay.reset();
        }
        m_channels = {};
        m_slides = {};
        m_keysDown = {};
        m_sharedDecay.reset();
        for (auto& area : m_drawbars)
        {
            for (Drawbar& drawbar : area)
            {
                drawbar.now = drawbar.wanted;
                drawbar.fade = 1.0f;
                drawbar.taper = nearestDrawbar(drawbar.now.semitones);
            }
        }
        if (isLastMuted(static_cast<size_t>(OrganArea::Upper)))
        {
            m_drawbars[static_cast<size_t>(OrganArea::Upper)].back().fade = 0.0f;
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

    /// Distance from the key in semitones and position 0 (off) to 8 (full), 3 dB per step. Down to -8 it is off as well
    /// and expression has to lift it to 0 first.
    void setDrawbar(const OrganArea area, const size_t index, const int semitones, const float position) noexcept
    {
        if (index >= c_drawbars)
        {
            return;
        }
        Drawbar& drawbar = m_drawbars[static_cast<size_t>(area)][index];
        drawbar.wanted.semitones = std::clamp(semitones, -c_farthest, c_farthest);
        drawbar.wanted.position = std::clamp(position, -c_fullPosition, c_fullPosition);
        m_isMoving[static_cast<size_t>(area)] = true;
    }

    /// Positions that full pressure and full Y add to a drawbar for the key they belong to, -16 to 16.
    void setDrawbarExpression(const OrganArea area, const size_t index, const float pressure,
                              const float slide) noexcept
    {
        if (index >= c_drawbars)
        {
            return;
        }
        Drawbar& drawbar = m_drawbars[static_cast<size_t>(area)][index];
        drawbar.wanted.pressure = std::clamp(pressure, -c_farthestTravel, c_farthestTravel);
        drawbar.wanted.slide = std::clamp(slide, -c_farthestTravel, c_farthestTravel);
        m_isMoving[static_cast<size_t>(area)] = true;
    }

    /// Whether every key follows the pressure and Y of its own MIDI channel. A change releases all keys.
    void setMpe(const bool isMpe) noexcept
    {
        if (isMpe != m_isMpe)
        {
            forgetChannels();
            m_isMpe = isMpe;
        }
    }

    /// The channels that play with MPE on, 1 to 16; others are ignored. A change releases all keys.
    void setMpeZone(const int master, const int lower, const int upper) noexcept
    {
        const bool isSame = master == m_zone.masterChannel() && lower == m_zone.lowerMemberChannel() &&
                            upper == m_zone.upperMemberChannel();
        if (m_isMpe && !isSame)
        {
            forgetChannels();
        }
        m_zone.setMasterChannel(master);
        m_zone.setLowerMemberChannel(lower);
        m_zone.setUpperMemberChannel(upper);
    }

    /// For the next bend and the next key.
    void setSlideMode(const OrganSlide mode) noexcept
    {
        m_slideMode = mode;
        if (mode != OrganSlide::Off && !m_isMpe && m_bank)
        {
            m_bank->setTuning(1.0f); // from now on the wheel steps
        }
    }

    /// Semitones of a full pitch bend to each side, 0 (no bend) to c_widestBendRange. For the next bend.
    void setBendRange(const int semitones) noexcept
    {
        m_bendRange = std::clamp(semitones, 0, c_widestBendRange);
    }

    void setPercussionOn(const bool isOn) noexcept
    {
        m_isPercussionOn = isOn;
        m_isMoving[static_cast<size_t>(OrganArea::Upper)] = true;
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

    /// While the percussion is on, the last drawbar of the upper area (1') is silent, whatever its position and
    /// expression; it fades as the drawbars do. So on the Hammond, whose percussion is triggered by the contacts of
    /// that drawbar (service manual, "Percussion On-Off Tablet", d).
    void setPercussionMutesLast(const bool isMuting) noexcept
    {
        m_isPercussionMutingLast = isMuting;
        m_isMoving[static_cast<size_t>(OrganArea::Upper)] = true;
    }

    /// Strike against a full drawbar, 0 for no click.
    void setClickLevel(const float gain) noexcept
    {
        m_clickGain = std::max(gain, 0.0f);
    }

    void setClickLength(const float seconds) noexcept
    {
        m_clickSeconds = seconds;
        if (m_click)
        {
            m_click->setLength(seconds);
        }
    }

    void setClickBrightness(const float hz) noexcept
    {
        m_clickHz = hz;
        if (m_click)
        {
            m_click->setBrightness(hz);
        }
    }

    void setVolume(const float decibels) noexcept
    {
        m_volume.setTarget(dbToGain(decibels));
    }

    /// Notes, sustain pedal (CC 64), pitch bend, pressure (poly and channel), Y (CC 74, CC 1), finger bend (CC 2), all
    /// sound off (CC 120) and all notes off (CC 123).
    void midi(const uint8_t* msg, const uint32_t size) noexcept
    {
        const int status = size >= 2 ? msg[0] & 0xF0 : 0;
        const int channel = m_isMpe ? msg[0] & 0x0F : 0;
        const bool isNote = status == 0x80 || status == 0x90;
        if (!accepts(channel) || (isNote && (msg[1] & 0x7F) > c_highestNote))
        {
            return;
        }
        if (status == 0xD0)
        {
            setPressure(channel, toUnit(msg[1]));
        }
        if (size < 3)
        {
            return;
        }
        switch (status)
        {
            case 0x90:
                if (msg[2] > 0)
                {
                    m_sustain.noteOn(channel, msg[1] & 0x7F, msg[2]);
                    break;
                }
                [[fallthrough]];
            case 0x80:
                liftFinger(channel, msg[1] & 0x7F);
                m_sustain.noteOff(channel, msg[1] & 0x7F, msg[2]);
                break;
            case 0xA0:
                if (Key* key = findKey(channel, msg[1] & 0x7F))
                {
                    key->polyPressure = toUnit(msg[2]);
                    m_isMoving[static_cast<size_t>(key->area)] = true;
                }
                break;
            case 0xB0:
                controller(channel, msg[1], msg[2]);
                break;
            case 0xE0:
                pitchBend(channel, (static_cast<int>(msg[2]) << 7) | msg[1]);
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

    struct DrawbarSetting
    {
        int semitones{0};
        float position{0.0f};
        /// Positions that full pressure and full Y add.
        float pressure{0.0f};
        float slide{0.0f};
    };

    /// What a drawbar was last set to (it may still be on its way there).
    [[nodiscard]] const DrawbarSetting& getDrawbar(const OrganArea area, const size_t index) const noexcept
    {
        return m_drawbars[static_cast<size_t>(area)][index].wanted;
    }

    /// The area a key struck now would belong to.
    [[nodiscard]] OrganArea areaOf(const int note) const noexcept
    {
        if (note < m_pedalSplit)
        {
            return OrganArea::Pedal;
        }
        return note < m_lowerSplit ? OrganArea::Lower : OrganArea::Upper;
    }

    /// Whether a channel (0 to 15) plays: all without MPE, those of the zone with it.
    [[nodiscard]] bool accepts(const int channel) const noexcept
    {
        return !m_isMpe || m_zone.accepts(channel);
    }

    /// Keys of an area that are down or held by the sustain pedal.
    [[nodiscard]] int keysDown(const OrganArea area) const noexcept
    {
        return m_keysDown[static_cast<size_t>(area)];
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
    static constexpr uint8_t c_ccModWheel{1};
    static constexpr uint8_t c_ccTimbre{74};
    static constexpr uint8_t c_ccBreath{2};
    /// CC 2 at 127 as a pitch bend: a sixth of the way up, as in Morphexsynth.
    static constexpr int c_breathBendSpan{1365};
    static constexpr int c_bendCentre{8192};
    static constexpr size_t c_channels{16};
    static constexpr float c_fullPosition{static_cast<float>(Tonewheel::c_fullDrawbar)};
    static constexpr float c_farthestTravel{2.0f * c_fullPosition};
    static constexpr size_t c_stepsPerPosition{32};

    using Bank = TonewheelBank<c_blockSize, c_areas + 1>;

    struct Expression
    {
        float pressure{0.0f};
        float slide{0.0f};
    };

    struct Drawbar
    {
        DrawbarSetting now{};
        DrawbarSetting wanted{};
        /// Goes to 0 and back while the distance changes.
        float fade{1.0f};
        size_t taper{0};
    };

    struct Key
    {
        /// Per drawbar how far the contact is closed, 0 to 1; negative while it waits.
        std::array<float, c_drawbars> contacts{};
        OrganArea area{OrganArea::Upper};
        int channel{0};
        /// The note that was struck, and the one that sounds: another one after a slide.
        int note{0};
        int pitch{0};
        bool isDown{false};
        bool isSounding{false};
        bool isFingerUp{false};
        bool hasOwnDecay{false};
        /// The last values of the key's channel, and where the smoothed ones are.
        Expression own{};
        Expression expression{};
        float polyPressure{0.0f};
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

    [[nodiscard]] static int wheelOf(const OrganArea area, const int note, const int semitones) noexcept
    {
        static_assert(c_highestNote - c_noteOfKeyZero + 12 == static_cast<int>(Tonewheel::c_wheels));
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
        for (size_t i = 0; i < m_positionGain.size(); ++i)
        {
            const float position = static_cast<float>(i) / static_cast<float>(c_stepsPerPosition);
            m_positionGain[i] =
                position < 1.0f ? position * Tonewheel::drawbarGain(1.0f) : Tonewheel::drawbarGain(position);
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

    [[nodiscard]] static float toUnit(const uint8_t value) noexcept
    {
        return static_cast<float>(mpeValueFrom7Bit(value)) / static_cast<float>(c_mpeMaxValue);
    }

    /// Gain of a drawbar at any position.
    [[nodiscard]] float positionGain(const float position) const noexcept
    {
        const float at = std::clamp(position, 0.0f, c_fullPosition) * static_cast<float>(c_stepsPerPosition);
        const size_t index = std::min(static_cast<size_t>(at), m_positionGain.size() - 2);
        const float low = m_positionGain[index];
        return low + (m_positionGain[index + 1] - low) * (at - static_cast<float>(index));
    }

    [[nodiscard]] float gainFor(const DrawbarSetting& drawbar, const Expression& expression) const noexcept
    {
        return positionGain(drawbar.position + drawbar.pressure * expression.pressure +
                            drawbar.slide * expression.slide);
    }

    [[nodiscard]] bool isLastMuted(const size_t area) const noexcept
    {
        return area == static_cast<size_t>(OrganArea::Upper) && m_isPercussionOn && m_isPercussionMutingLast;
    }

    /// As in the status byte, 0 to 15; without MPE every channel is the first.
    [[nodiscard]] int masterChannel() const noexcept
    {
        return m_isMpe ? m_zone.masterChannel() - 1 : 0;
    }

    /// Releases the keys and everything a channel holds: the next message may come on another one.
    void forgetChannels() noexcept
    {
        m_sustain.setSustain(false);
        m_sustain.allNotesOff();
        m_channels = {};
        m_slides = {};
        if (m_bank)
        {
            m_bank->setTuning(1.0f);
        }
    }

    [[nodiscard]] Expression wantedExpression(const Key& key) const noexcept
    {
        const Expression& master = m_channels[static_cast<size_t>(masterChannel())];
        return {std::max({key.polyPressure, key.own.pressure, master.pressure}), std::max(key.own.slide, master.slide)};
    }

    [[nodiscard]] Key* findKey(const int channel, const int note) noexcept
    {
        for (Key& key : m_keys)
        {
            if (key.isDown && key.channel == channel && key.note == note)
            {
                return &key;
            }
        }
        return nullptr;
    }

    /// The slot of the same key if it still fades, else a free one, else one that fades; nullptr if all are down.
    [[nodiscard]] Key* slotFor(const int channel, const int note, const int pitch) noexcept
    {
        Key* best = nullptr;
        for (Key& key : m_keys)
        {
            if (key.isDown)
            {
                continue;
            }
            if (key.isSounding && key.channel == channel && key.note == note && key.pitch == pitch)
            {
                return &key;
            }
            if (best == nullptr || (best->isSounding && !key.isSounding))
            {
                best = &key;
            }
        }
        return best;
    }

    /// From now on the channel belongs to other fingers; a key that the sustain pedal holds keeps its values.
    void liftFinger(const int channel, const int note) noexcept
    {
        Key* key = findKey(channel, note);
        if (key != nullptr && m_isMpe)
        {
            key->isFingerUp = true;
        }
    }

    void updateChannel(const int channel) noexcept
    {
        for (Key& key : m_keys)
        {
            if (key.isDown && !key.isFingerUp && key.channel == channel)
            {
                key.own = m_channels[static_cast<size_t>(channel)];
            }
        }
        for (size_t area = 0; area < c_areas; ++area)
        {
            m_isMoving[area] = m_isMoving[area] || hasExpression(area);
        }
    }

    void setPressure(const int channel, const float pressure) noexcept
    {
        m_channels[static_cast<size_t>(channel)].pressure = pressure;
        updateChannel(channel);
    }

    void controller(const int channel, const uint8_t number, const uint8_t value) noexcept
    {
        if (number == c_ccSustainPedal)
        {
            m_sustain.setSustain(value >= 64);
        }
        else if (number == c_ccAllSoundOff || number == c_ccAllNotesOff)
        {
            m_sustain.allNotesOff();
        }
        else if (number == c_ccModWheel || number == c_ccTimbre)
        {
            m_channels[static_cast<size_t>(channel)].slide = toUnit(value);
            updateChannel(channel);
        }
        else if (number == c_ccBreath)
        {
            slideFingers(channel, c_bendCentre + ((value & 0x7F) * c_breathBendSpan + 63) / 127);
        }
    }

    [[nodiscard]] bool hasExpression(const size_t area) const noexcept
    {
        return std::any_of(m_drawbars[area].begin(), m_drawbars[area].end(),
                           [](const Drawbar& drawbar)
                           {
                               return drawbar.now.pressure != 0.0f || drawbar.now.slide != 0.0f ||
                                      drawbar.wanted.pressure != 0.0f || drawbar.wanted.slide != 0.0f;
                           });
    }

    [[nodiscard]] static float bendPosition(const int value) noexcept
    {
        const int span = value < c_bendCentre ? c_bendCentre : c_bendCentre - 1;
        return static_cast<float>(value - c_bendCentre) / static_cast<float>(span);
    }

    void pitchBend(const int channel, const int value) noexcept
    {
        const bool isMaster = m_isMpe && channel == masterChannel();
        if (isMaster || (!m_isMpe && m_slideMode == OrganSlide::Off))
        {
            bend(value);
        }
        if (!isMaster)
        {
            slideFingers(channel, value);
        }
    }

    void bend(const int value) noexcept
    {
        m_bank->setTuning(
            noteIntervalToRatio(std::min(bendPosition(value) * static_cast<float>(m_bendRange), c_highestGlide)));
    }

    [[nodiscard]] static int pitchOf(const int note, const float slide) noexcept
    {
        return std::clamp(note + static_cast<int>(std::lround(slide)), 0, c_highestNote);
    }

    /// Moves the keys whose finger is on the channel to the semitone where it is now.
    void slideFingers(const int channel, const int value) noexcept
    {
        const float slide = bendPosition(value) * static_cast<float>(m_bendRange);
        m_slides[static_cast<size_t>(channel)] = slide;
        if (m_slideMode == OrganSlide::Off)
        {
            return;
        }
        for (Key& key : m_keys)
        {
            const float distance = static_cast<float>(key.note) + slide - static_cast<float>(key.pitch);
            if (key.isDown && !key.isFingerUp && key.channel == channel &&
                std::fabs(distance) > 0.5f + c_slideHysteresis && pitchOf(key.note, slide) != key.pitch)
            {
                slideKey(key, pitchOf(key.note, slide));
            }
        }
    }

    /// The old contacts open while those of the new pitch close, each key in a slot of its own.
    void slideKey(Key& from, const int pitch) noexcept
    {
        Key* slot = slotFor(from.channel, from.note, pitch);
        if (slot == nullptr)
        {
            return;
        }
        Key& to = *slot;
        closeContacts(to, from.area, pitch);
        to.channel = from.channel;
        to.note = from.note;
        to.isFingerUp = false;
        to.polyPressure = from.polyPressure;
        to.own = from.own;
        to.expression = from.expression;
        to.percussion = from.percussion;
        to.percussionGain = 0.0f;
        if (m_slideMode == OrganSlide::Retrigger && from.area == OrganArea::Upper && m_isPercussionOn)
        {
            if (!from.hasOwnDecay)
            {
                // The shared decay may start again; the key that is let go fades out from where it is.
                from.decay = m_sharedDecay;
                from.hasOwnDecay = true;
            }
            to.percussion = 0.0f;
            startPercussion(to, m_keysDown[static_cast<size_t>(OrganArea::Upper)] == 1);
        }
        else if (from.percussionGain > 0.0f)
        {
            aimPercussion(to);
            to.hasOwnDecay = from.hasOwnDecay;
            to.decay = from.decay;
        }
        from.isDown = false;
        m_isMoving[static_cast<size_t>(from.area)] = true;
        strikeClick(to);
    }

    /// Gives the slot to a key that goes down: contacts that are still open wait for their moment.
    void closeContacts(Key& key, const OrganArea area, const int pitch) noexcept
    {
        if (key.isSounding && (key.area != area || key.pitch != pitch))
        {
            // The slot still fades as another contact: its bus drops that within one block.
            m_isMoving[static_cast<size_t>(key.area)] = true;
            key.contacts = {};
        }
        key.area = area;
        key.pitch = pitch;
        key.isDown = true;
        key.isSounding = true;
        for (float& contact : key.contacts)
        {
            if (contact <= 0.0f)
            {
                contact = -m_random.uniform() * m_spreadBlocks * m_contactStep;
            }
        }
    }

    void noteOn(const int channel, const int note, const int /*velocity*/) noexcept override
    {
        const OrganArea area = areaOf(note);
        const float slide = m_slideMode == OrganSlide::Off ? 0.0f : m_slides[static_cast<size_t>(channel)];
        const int pitch = pitchOf(note, slide);
        Key* slot = slotFor(channel, note, pitch);
        if (slot == nullptr)
        {
            return; // cannot happen: the handler keeps at most c_notes keys
        }
        Key& key = *slot;
        closeContacts(key, area, pitch);
        key.channel = channel;
        key.note = note;
        key.isFingerUp = false;
        key.polyPressure = 0.0f;
        key.own = m_channels[static_cast<size_t>(channel)];
        key.expression = wantedExpression(key);
        key.percussion = 0.0f;
        key.percussionGain = 0.0f;
        const bool isFirst = m_keysDown[static_cast<size_t>(area)]++ == 0;
        if (area == OrganArea::Upper && m_isPercussionOn)
        {
            startPercussion(key, isFirst);
        }
        m_isMoving[static_cast<size_t>(area)] = true;
        strikeClick(key);
    }

    void noteOff(const int channel, const int note, const int /*velocity*/) noexcept override
    {
        if (Key* key = findKey(channel, note))
        {
            key->isDown = false;
            --m_keysDown[static_cast<size_t>(key->area)];
            m_isMoving[static_cast<size_t>(key->area)] = true;
        }
    }

    /// Wheel and level of the percussion for the pitch of a key.
    void aimPercussion(Key& key) const noexcept
    {
        key.percussionWheel = wheelOf(OrganArea::Upper, key.pitch, m_percussionSemitones);
        key.percussionGain = m_percussionGain * contactGain(OrganArea::Upper, static_cast<size_t>(key.pitch),
                                                            key.percussionWheel, nearestDrawbar(m_percussionSemitones));
    }

    void startPercussion(Key& key, const bool isFirst) noexcept
    {
        aimPercussion(key);
        key.hasOwnDecay = m_isPercussionOnEveryKey;
        if (key.hasOwnDecay || isFirst)
        {
            PercussionDecay& decay = key.hasOwnDecay ? key.decay : m_sharedDecay;
            decay.setTime(m_percussionSeconds);
            decay.trigger();
        }
        m_isPercussionOpen = true;
    }

    void strikeClick(const Key& key) noexcept
    {
        const OrganArea area = key.area;
        float power = 0.0f;
        for (const Drawbar& drawbar : m_drawbars[static_cast<size_t>(area)])
        {
            const float gain = gainFor(drawbar.wanted, key.expression);
            power += gain * gain;
        }
        if (isLastMuted(static_cast<size_t>(area)))
        {
            const float gain = gainFor(m_drawbars[static_cast<size_t>(area)].back().wanted, key.expression);
            power = std::max(power - gain * gain, 0.0f);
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
        const float step = m_drawbarStep * c_fullPosition;
        bool isMoving = false;
        for (Drawbar& drawbar : m_drawbars[area])
        {
            DrawbarSetting& now = drawbar.now;
            const DrawbarSetting& wanted = drawbar.wanted;
            if (now.semitones != wanted.semitones)
            {
                drawbar.fade = approach(drawbar.fade, 0.0f, m_drawbarStep);
                if (drawbar.fade == 0.0f)
                {
                    now = wanted;
                    drawbar.taper = nearestDrawbar(now.semitones);
                }
                isMoving = true;
                continue;
            }
            const float fade = isLastMuted(area) && &drawbar == &m_drawbars[area].back() ? 0.0f : 1.0f;
            drawbar.fade = approach(drawbar.fade, fade, m_drawbarStep);
            now.position = approach(now.position, wanted.position, step);
            now.pressure = approach(now.pressure, wanted.pressure, step);
            now.slide = approach(now.slide, wanted.slide, step);
            isMoving |= drawbar.fade != fade || now.position != wanted.position || now.pressure != wanted.pressure ||
                        now.slide != wanted.slide;
        }
        return isMoving;
    }

    bool moveExpression(Key& key) const noexcept
    {
        const Expression wanted = wantedExpression(key);
        key.expression.pressure = approach(key.expression.pressure, wanted.pressure, m_drawbarStep);
        key.expression.slide = approach(key.expression.slide, wanted.slide, m_drawbarStep);
        return key.expression.pressure != wanted.pressure || key.expression.slide != wanted.slide;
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
        const bool isExpressive = hasExpression(area);
        std::array<float, c_drawbars> gains{};
        const auto fillGains = [&](const Expression& expression)
        {
            for (size_t i = 0; i < c_drawbars; ++i)
            {
                gains[i] = drawbars[i].fade * gainFor(drawbars[i].now, expression);
            }
        };
        fillGains(Expression{});
        for (Key& key : m_keys)
        {
            if (!key.isSounding || key.area != static_cast<OrganArea>(area))
            {
                continue;
            }
            isMoving |= moveContacts(key);
            isMoving |= moveExpression(key);
            if (isExpressive)
            {
                fillGains(key.expression);
            }
            for (size_t i = 0; i < c_drawbars; ++i)
            {
                const float level = std::max(key.contacts[i], 0.0f) * gains[i];
                if (level > 0.0f)
                {
                    const int wheel = wheelOf(key.area, key.pitch, drawbars[i].now.semitones);
                    m_bank->addContact(
                        area, wheel,
                        level * contactGain(key.area, static_cast<size_t>(key.pitch), wheel, drawbars[i].taper));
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
    /// Pressure and Y per channel; without MPE only the first is used.
    std::array<Expression, c_channels> m_channels{};
    /// Where the finger of a member channel is, in semitones from its key.
    std::array<float, c_channels> m_slides{};
    int m_bendRange{c_defaultBendRange};
    OrganSlide m_slideMode{OrganSlide::Off};
    MpeZone m_zone;
    bool m_isMpe{false};
    std::array<std::array<Drawbar, c_drawbars>, c_areas> m_drawbars{};
    std::array<bool, c_areas> m_isMoving{};
    std::array<float, Tonewheel::c_wheels + 1> m_wheelGain{};
    std::array<float, static_cast<size_t>(Tonewheel::c_fullDrawbar) * c_stepsPerPosition + 1> m_positionGain{};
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
    bool m_isPercussionMutingLast{false};
    bool m_isPercussionOpen{false};
    int m_percussionSemitones{c_defaultPercussionHarmonic};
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
