#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "dsp/Delays/ParticleDelay.h"
#include "dsp/Filters/Biquad.h"
#include "dsp/Filters/RampedBiquad.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "lv2/PedalServices.h"
#include "plugins/particklelay/ParticklelayScript.h"
#include "scripting/ScriptDirectory.h"
#include "scripting/ScriptHost.h"

namespace jp
{

/// The entries of the Script port: the plugin's own scripts, then user-1 to user-8 of the user's folder.
struct ParticklelayScriptEntry
{
    script::Origin origin;
    const char* name;
};

inline constexpr std::array<ParticklelayScriptEntry, 16> c_particklelayScriptEntries{{
    {script::Origin::Factory, "dense-cloud"},
    {script::Origin::Factory, "occasional"},
    {script::Origin::Factory, "reverse"},
    {script::Origin::Factory, "pitch-layers"},
    {script::Origin::Factory, "chaos"},
    {script::Origin::Factory, "spread"},
    {script::Origin::Factory, "converge"},
    {script::Origin::Factory, "ping-pong-grid"},
    {script::Origin::User, "user-1"},
    {script::Origin::User, "user-2"},
    {script::Origin::User, "user-3"},
    {script::Origin::User, "user-4"},
    {script::Origin::User, "user-5"},
    {script::Origin::User, "user-6"},
    {script::Origin::User, "user-7"},
    {script::Origin::User, "user-8"},
}};

/**
 * @brief The Particklelay plugin: a mono input into a 16 s write-only delay line that up to 64 particles read (see
 * ParticleDelay), stereo out, with a dry and a wet level and a highpass and a lowpass on the wet. A Lua script decides
 * every particle.
 *
 * Every tap asks the script for its next particle when its last one has finished (hook assignNextTap) and is silent
 * until the answer (SetTap) has come back, a block or two later. The pedal handles the answers at the start of a block,
 * so a particle starts at a block boundary (or after its wait). An answer is accepted only for a tap that waits for
 * one and is below the Taps setting; any other is ignored and counted. A tap whose request has had no answer for half a
 * second is asked again, which also covers a lost event or a hook that failed once.
 *
 * Taps: lowering it lets the particles above fade out (10 ms) and not ask again; raising it asks for the new ones. A
 * script that has been selected or reloaded is asked again for every waiting tap; the particles that are playing
 * finish and ask the new script. A script without the hook assignNextTap is never asked: what its top level and
 * OnStart said is all there is.
 *
 * Delay In off writes zeros into the line (ramped like Dry and Wet): the particles go on reading what was written
 * before, so the wet rings out until the line has emptied (16 s), and the dry signal stays.
 *
 * Wet level: the Wet setting divided by the square root of Taps, so the loudness does not follow the number of taps
 * (uncorrelated particles add in power, documentation/Particklelay/). Dry is the Dry setting. Neither is gated by
 * the script. The highpass and the lowpass are second order Butterworth (Q = 1/sqrt(2)) on the wet only, smoothed in
 * the log of their cutoff and switched off, with no state to carry, at their ends (20 Hz and 20 kHz).
 *
 * The silence gate holds for the length of the line: until that long after the input has stopped, the particles may
 * still read what it wrote.
 */
class ParticklelayPedal
{
  public:
    static constexpr float c_maxDelaySeconds{static_cast<float>(c_particklelayMaxDelaySeconds)};
    static constexpr size_t c_controlInterval{16};
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_retrySeconds{0.5f};
    static constexpr float c_releaseSeconds{0.01f};
    static constexpr float c_silenceMarginSeconds{0.1f};
    static constexpr float c_butterworthQ{0.70710678f};
    static constexpr float c_lowpassOpenHz{19990.0f};
    static constexpr float c_highpassOpenHz{20.5f};
    static constexpr float c_lowestCutoffHz{20.0f};
    static constexpr float c_highestCutoffHz{20000.0f};
    static constexpr float c_defaultDelayIn{1.0f};

    ParticklelayPedal()
    {
        for (auto* smoother : {&m_dry, &m_wet, &m_delayIn})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_delayIn.snapTo(c_defaultDelayIn);
        m_lowpass.setTimeMs(c_smoothingMs);
        m_highpass.setTimeMs(c_smoothingMs);
        m_lowpass.snapTo(std::log2(c_highestCutoffHz));
        m_highpass.snapTo(std::log2(c_lowestCutoffHz));
        for (auto* filter : {&m_lowpassLeft, &m_lowpassRight, &m_highpassLeft, &m_highpassRight})
        {
            filter->setRampSamples(c_controlInterval);
        }
        setSampleRate(48000.0f);
    }

    ParticklelayPedal(const ParticklelayPedal&) = delete;
    ParticklelayPedal& operator=(const ParticklelayPedal&) = delete;

    // --- lifecycle ---

    /// Builds the delay line for the rate (allocates, 16 s) and the script host's configuration.
    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_engine = std::make_unique<ParticleDelay>(static_cast<size_t>(std::lround(c_maxDelaySeconds * sampleRate)));
        m_engine->setReleaseSamples(static_cast<uint32_t>(std::lround(c_releaseSeconds * sampleRate)));
        m_engine->setTaps(m_taps);
        m_dry.setSampleRate(sampleRate);
        m_wet.setSampleRate(sampleRate);
        m_delayIn.setSampleRate(sampleRate);
        const float controlRate = sampleRate / static_cast<float>(c_controlInterval);
        m_lowpass.setSampleRate(controlRate);
        m_highpass.setSampleRate(controlRate);
        updateGains();
        m_dry.snapTo(m_dry.getTarget());
        m_wet.snapTo(m_wet.getTarget());
        m_delayIn.snapTo(m_delayIn.getTarget());
        script::HostConfig config;
        config.factoryDir = m_factoryDirectory;
        config.userDir = m_userDirectory;
        config.sampleRate = static_cast<double>(sampleRate);
        m_script.configure(config);
    }

    /// Empties the line, starts every tap from silence, loads the selected script and asks it for the taps.
    void reset()
    {
        m_ready = true;
        m_engine->reset();
        m_dry.snapTo(m_dry.getTarget());
        m_wet.snapTo(m_wet.getTarget());
        m_delayIn.snapTo(m_delayIn.getTarget());
        m_lowpass.snapTo(m_lowpass.getTarget());
        m_highpass.snapTo(m_highpass.getTarget());
        m_lowOn = false;
        m_highOn = false;
        for (auto* filter : {&m_lowpassLeft, &m_lowpassRight, &m_highpassLeft, &m_highpassRight})
        {
            filter->reset();
        }
        m_controlCountdown = 0;
        m_now = 1;
        m_epoch = 1;
        m_seenGeneration = 0;
        m_ignored = 0;
        resetTaps();
        activateScript();
    }

    // --- face ---

    /// How many particles run, 1 to 64.
    void setTaps(const float taps) noexcept
    {
        m_taps = static_cast<size_t>(std::clamp(std::lround(taps), 1L, static_cast<long>(ParticleDelay::c_maxTaps)));
        m_script.setValue(particklelay_script::c_getTaps, static_cast<double>(m_taps));
        for (size_t tap = m_taps; tap < m_records.size(); ++tap)
        {
            m_records[tap].hasDeferred = false; // an answer kept for a tap that is gone must not start it later
        }
        if (m_engine)
        {
            m_engine->setTaps(m_taps);
        }
        updateGains();
    }

    /// The level of the input in the output, in percent.
    void setDry(const float percent) noexcept
    {
        m_drySetting = std::clamp(percent, 0.0f, 100.0f);
        updateGains();
    }

    /// The level of the particles in the output, in percent (before the division by the square root of Taps).
    void setWet(const float percent) noexcept
    {
        m_wetSetting = std::clamp(percent, 0.0f, 100.0f);
        updateGains();
    }

    /// 0 or 1: whether the input is written into the line.
    void setDelayIn(const float value) noexcept
    {
        m_delayIn.setTarget(value >= 0.5f ? 1.0f : 0.0f);
    }

    /// Lowpass cutoff of the wet in Hz; 20 kHz switches it off.
    void setLowpass(const float hz) noexcept
    {
        m_lowpass.setTarget(std::log2(std::clamp(hz, c_lowestCutoffHz, c_highestCutoffHz)));
    }

    /// Highpass cutoff of the wet in Hz; 20 Hz switches it off.
    void setHighpass(const float hz) noexcept
    {
        m_highpass.setTarget(std::log2(std::clamp(hz, c_lowestCutoffHz, c_highestCutoffHz)));
    }

    /// The X knob, 0 to 100: stored for GetX() and given to the hook.
    void setX(const float percent) noexcept
    {
        m_x = std::clamp(percent, 0.0f, 100.0f);
        m_script.setValue(particklelay_script::c_getX, static_cast<double>(m_x));
    }

    /// The Y knob, 0 to 100 (see setX).
    void setY(const float percent) noexcept
    {
        m_y = std::clamp(percent, 0.0f, 100.0f);
        m_script.setValue(particklelay_script::c_getY, static_cast<double>(m_y));
    }

    /// The Script port: 0 the plugin's script(s), then the user's user-1 to user-8.
    void setScript(const float value)
    {
        const auto index = static_cast<size_t>(
            std::clamp(std::lround(value), 0L, static_cast<long>(c_particklelayScriptEntries.size() - 1)));
        const bool changed = index != m_scriptIndex;
        m_scriptIndex = index;
        if (!m_ready || !changed)
        {
            return;
        }
        const ParticklelayScriptEntry& entry = c_particklelayScriptEntries[index];
        m_script.select(entry.origin, entry.name);
    }

    // --- control outputs ---

    /// How the selected script is: 0 idle, 1 ok, 2 file missing, 3 compile error, 4 runtime error, 5 over the budget,
    /// 6 out of memory (script::ScriptState).
    [[nodiscard]] float getScriptStatus() const noexcept
    {
        return static_cast<float>(m_script.state());
    }

    // --- services of the adapter ---

    /// The folder of the bundle (with or without the trailing slash): the plugin's scripts are in its scripts folder.
    /// Before setSampleRate().
    void setBundlePath(const char* folder)
    {
        std::string base = folder != nullptr ? folder : "";
        while (base.size() > 1 && base.back() == '/')
        {
            base.pop_back();
        }
        setScriptDirectories(base + "/scripts", script::userScriptDirectory("particklelay"));
    }

    /// The folders of the plugin's and of the user's scripts. Before setSampleRate().
    void setScriptDirectories(const std::string& factory, const std::string& user)
    {
        m_factoryDirectory = factory;
        m_userDirectory = user;
    }

    void setWorkScheduler(WorkScheduler& scheduler) noexcept
    {
        m_script.setWorkScheduler(scheduler);
    }

    /// The host's worker thread: loads and reloads the script and runs its hooks (scripting/ScriptHost.h).
    void work(const void* /*data*/, const uint32_t /*size*/, WorkResponder& /*responder*/) noexcept
    {
        m_script.work();
    }

    void workResponse(const void* /*data*/, const uint32_t /*size*/) noexcept {}

    // --- audio thread ---

    /// In: audio. Out: left and right.
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        const auto frames = static_cast<uint32_t>(numSamples);
        m_script.advance(frames);
        serviceScript();
        for (size_t i = 0; i < numSamples; ++i)
        {
            if (m_controlCountdown == 0)
            {
                updateFilters();
                m_controlCountdown = c_controlInterval;
            }
            --m_controlCountdown;
            const float x = in[0][i];
            const ParticleDelay::Stereo particles = m_engine->process(m_delayIn.next() * x);
            float left = particles.left;
            float right = particles.right;
            if (m_lowOn)
            {
                left = m_lowpassLeft.process(left);
                right = m_lowpassRight.process(right);
            }
            if (m_highOn)
            {
                left = m_highpassLeft.process(left);
                right = m_highpassRight.process(right);
            }
            const float dry = m_dry.next();
            const float wet = m_wet.next();
            out[0][i] = dry * x + wet * left;
            out[1][i] = dry * x + wet * right;
        }
        m_now += frames;
    }

    /// Hold time of the silence gate: the length of the line plus a margin.
    [[nodiscard]] float silenceTail() const noexcept
    {
        return c_maxDelaySeconds + c_silenceMarginSeconds;
    }

    // --- for tests and tools ---

    [[nodiscard]] const ParticleDelay& engine() const noexcept
    {
        return *m_engine;
    }

    [[nodiscard]] size_t taps() const noexcept
    {
        return m_taps;
    }

    [[nodiscard]] const script::ScriptHost<ParticleEvent, ParticleCommand, 512, 1024>& host() const noexcept
    {
        return m_script;
    }

    /// Answers of a script that were not used: for a tap that was not waiting or is above Taps.
    [[nodiscard]] uint32_t ignoredCommands() const noexcept
    {
        return m_ignored;
    }

    /// How many particles a tap has had since the script was loaded.
    [[nodiscard]] uint32_t cycle(const size_t tap) const noexcept
    {
        return tap < ParticleDelay::c_maxTaps ? m_records[tap].cycle : 0;
    }

  private:
    /// What the pedal remembers of a tap for the hook: how often it has run, the last particle's distance, rate and
    /// end pan, and when it was last asked.
    struct TapRecord
    {
        uint32_t cycle{0};
        float distance{0.0f};
        float rate{1.0f};
        float pan{0.0f};
        uint64_t askedAt{0};
        bool hasDeferred{false};
        ParticleCommand deferred{};
    };

    void resetTaps() noexcept
    {
        m_records.fill(TapRecord{});
    }

    /// The selected script at activation: not in the audio thread, so it is loaded here and now. What its top level and
    /// OnStart called is taken at the first block.
    void activateScript()
    {
        const ParticklelayScriptEntry& entry = c_particklelayScriptEntries[m_scriptIndex];
        m_script.select(entry.origin, entry.name);
        m_script.work();
    }

    void updateGains() noexcept
    {
        m_dry.setTarget(m_drySetting / 100.0f);
        m_wet.setTarget(m_wetSetting / 100.0f / std::sqrt(static_cast<float>(m_taps)));
    }

    /// Designs the filters from the smoothed cutoffs, every c_controlInterval samples; a filter that is switched on
    /// starts from an empty state at its cutoff.
    void updateFilters() noexcept
    {
        const float lowHz = std::exp2(m_lowpass.next());
        const bool lowOn = lowHz < c_lowpassOpenHz;
        if (lowOn)
        {
            m_design.coefficients(BiquadFilterType::LowPass, m_sampleRate, lowHz, c_butterworthQ, 0.0f);
            retarget(m_lowpassLeft, m_lowpassRight, m_design.getCoefficients(), !m_lowOn);
        }
        m_lowOn = lowOn;
        const float highHz = std::exp2(m_highpass.next());
        const bool highOn = highHz > c_highpassOpenHz;
        if (highOn)
        {
            m_design.coefficients(BiquadFilterType::HighPass, m_sampleRate, highHz, c_butterworthQ, 0.0f);
            retarget(m_highpassLeft, m_highpassRight, m_design.getCoefficients(), !m_highOn);
        }
        m_highOn = highOn;
    }

    static void retarget(RampedBiquad& left, RampedBiquad& right, const BiquadSection& section,
                         const bool fresh) noexcept
    {
        for (RampedBiquad* filter : {&left, &right})
        {
            if (fresh)
            {
                filter->reset();
                filter->setTarget(section);
                filter->snapToTarget();
            }
            else
            {
                filter->setTarget(section);
            }
        }
    }

    /// The script's side at the start of a block: a script that has taken over asks again for every waiting tap, the
    /// answers are applied, the taps that have finished are marked as in need of a request, and the requests go out.
    void serviceScript() noexcept
    {
        const uint32_t ready = m_script.readyGeneration();
        if (ready != m_seenGeneration)
        {
            m_seenGeneration = ready;
            m_epoch = m_now;
            resetTaps();
            m_engine->restartAll();
        }
        ParticleCommand command;
        uint32_t generation = 0;
        uint64_t time = 0;
        while (m_script.peekCommand(command, generation, time))
        {
            m_script.discardCommand();
            apply(command);
        }
        size_t tap = 0;
        while (m_engine->popFinished(tap))
        {
            TapRecord& record = m_records[tap];
            record.askedAt = 0;
            if (record.hasDeferred)
            {
                record.hasDeferred = false;
                apply(record.deferred);
            }
        }
        if (!m_script.wantsHook(particklelay_script::c_assignHook))
        {
            return;
        }
        const auto retryFrames = static_cast<uint64_t>(c_retrySeconds * m_sampleRate);
        for (size_t i = 0; i < m_taps; ++i)
        {
            TapRecord& record = m_records[i];
            if (m_engine->state(i) == ParticleDelay::State::Pending &&
                (record.askedAt == 0 || m_now - record.askedAt >= retryFrames) && ask(i, record))
            {
                record.askedAt = m_now;
            }
        }
    }

    bool ask(const size_t tap, const TapRecord& record) noexcept
    {
        ParticleEvent event;
        event.tap = static_cast<uint32_t>(tap);
        event.cycle = record.cycle;
        event.time = static_cast<double>(m_now - m_epoch) / static_cast<double>(m_sampleRate);
        event.distance = record.distance;
        event.rate = record.rate;
        event.pan = record.pan;
        event.x = m_x;
        event.y = m_y;
        return m_script.pushEvent(event, m_now);
    }

    /// Starts the particle of an answer: seconds to samples, the fades as shares of the life.
    void apply(const ParticleCommand& command) noexcept
    {
        const size_t tap = command.tap;
        if (tap < m_taps && m_engine->restarting(tap))
        {
            // the old particle of the tap is still fading out (a script took over): the answer starts when it is over
            m_records[tap].deferred = command;
            m_records[tap].hasDeferred = true;
            return;
        }
        if (tap >= m_taps || m_engine->state(tap) != ParticleDelay::State::Pending)
        {
            ++m_ignored;
            return;
        }
        const auto rate = static_cast<double>(m_sampleRate);
        ParticleRequest request;
        request.distance = static_cast<double>(command.distance) * rate;
        request.rate = static_cast<double>(command.rate);
        request.life = static_cast<double>(command.life) * rate;
        request.fadeIn = static_cast<double>(command.fadeIn) * request.life;
        request.fadeOut = static_cast<double>(command.fadeOut) * request.life;
        request.wait = static_cast<double>(command.wait) * rate;
        request.level = command.level;
        request.pan = command.pan;
        request.panEnd = command.panEnd;
        const ParticlePlan plan = m_engine->assign(tap, request);
        TapRecord& record = m_records[tap];
        ++record.cycle;
        record.distance = static_cast<float>(plan.distance / rate);
        record.rate = static_cast<float>(plan.rate);
        record.pan = plan.panEnd;
        record.askedAt = 0;
    }

    float m_sampleRate{48000.0f};
    bool m_ready{false};
    size_t m_taps{16};
    float m_drySetting{100.0f};
    float m_wetSetting{50.0f};
    size_t m_scriptIndex{0};
    float m_x{50.0f};
    float m_y{50.0f};
    std::string m_factoryDirectory;
    std::string m_userDirectory;
    uint64_t m_now{1};
    uint64_t m_epoch{1};
    uint32_t m_seenGeneration{0};
    uint32_t m_ignored{0};
    size_t m_controlCountdown{0};
    bool m_lowOn{false};
    bool m_highOn{false};
    OnePoleSmoother m_dry;
    OnePoleSmoother m_wet;
    OnePoleSmoother m_delayIn;
    OnePoleSmoother m_lowpass;
    OnePoleSmoother m_highpass;
    BiquadCoefficients m_design;
    RampedBiquad m_lowpassLeft;
    RampedBiquad m_lowpassRight;
    RampedBiquad m_highpassLeft;
    RampedBiquad m_highpassRight;
    std::array<TapRecord, ParticleDelay::c_maxTaps> m_records{};
    std::unique_ptr<ParticleDelay> m_engine;
    ParticklelayBinder m_binder;
    script::ScriptHost<ParticleEvent, ParticleCommand, 512, 1024> m_script{m_binder};
};

}
