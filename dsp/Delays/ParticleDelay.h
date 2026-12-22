#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "dsp/Numbers/Approximation.h"
#include "dsp/Numbers/Interpolation.h"

namespace jp
{

/// What a caller asks of one particle (a tap). All times are in samples. A negative fade means the default of a
/// quarter of the life. See ParticleDelay::resolve() for what the engine makes of it.
struct ParticleRequest
{
    double distance{4800.0};
    double rate{1.0};
    double life{4800.0};
    double fadeIn{-1.0};
    double fadeOut{-1.0};
    double wait{0.0};
    float level{1.0f};
    float pan{0.0f};
    float panEnd{0.0f};
};

/// A request after the guard has dealt with it: every number is inside the engine's limits and the read path of the
/// whole life lies inside the line.
struct ParticlePlan
{
    double distance{0.0};
    double rate{1.0};
    uint32_t life{0};
    uint32_t fadeIn{0};
    uint32_t fadeOut{0};
    uint32_t wait{0};
    float level{1.0f};
    float pan{0.0f};
    float panEnd{0.0f};
    bool distanceClamped{false};
    bool rateClamped{false};
    bool lifeShortened{false};
};

/**
 * @brief Mono to stereo delay line read by up to 64 independent particles, each with its own distance, signed rate,
 * life, raised-cosine fades, level and a pan that moves over its life. Write only: nothing is fed back.
 *
 * A particle reads the line at a distance d samples behind the write head and moves its read position with a
 * constant rate r (1 = same speed as the write head, 0.5 = an octave down, 2 = an octave up, negative = reversed):
 * per sample d changes by (1 - r), because the write head moves by 1 and the read head by r. The rate never changes
 * during a life, so a particle is a straight line through the history, read with 4-point Hermite interpolation
 * (no oversampling: rates above 1 alias, rates below 1 are smoothed by the kernel).
 *
 * Guard: the read head must never get closer to the write head than c_minDistance (the interpolator reads up to
 * two samples nearer and the write head must not overtake it), nor further away than maxDelay(). resolve() makes
 * every request satisfy this for the whole life, in this order: the distance is clamped into the range and the rate
 * into [-c_maxRate, c_maxRate]; if the straight path d + (1 - r) t leaves the range before the life is over, the
 * life is shortened to the time of arrival at the bound (so the fade out ends the particle there); if that would be
 * shorter than c_minLife, the life stays at c_minLife and the rate is limited to the nearest one that fits (rate 1
 * always fits, so a request is never refused). Both fades are at least c_minFade samples, so no particle starts or
 * ends with a step; the sum of the fades is at most the life, the fade out has the priority. The fade shape is the
 * raised cosine (Hann), from remezCosP4 at the ends of linear runs of at most c_fadeRun samples (at least c_fadeRuns
 * runs per fade): per sample the gain is one addition, the shape is within 1.2e-3 and the runs within 1e-2 of the
 * cosine. The gain is exactly 0 at the first and at the last sample of a life and exactly 1 where a fade ends.
 *
 * Lifecycle: a particle is Inactive, Waiting for its start (the request's wait), Playing, or Pending (its life is
 * over and it waits for its next request). A particle that has finished is queued once in finished(); the caller
 * answers with assign(), which starts it. setTaps(n) sets how many particles run: a Pending particle with an index
 * below n is requested, one that is playing at an index of n or more is released with a linear fade of
 * releaseSamples() and not requested again. A caller must answer each request; a particle without an answer stays
 * silent.
 *
 * Pan is constant power (cos, sin of a quarter circle over -1 to 1, by the minimax polynomials remezCosP4 and
 * remezSinP3 of dsp/Numbers/Approximation.h: errors 6e-4 and 4.5e-3, the sum of the squares is within 1 % of 1). The
 * position on the quarter circle moves by one step per block, so there is no division and no double per update. The
 * gains are computed every c_panBlock samples and ramped linearly between, so there is no trigonometry per sample.
 *
 * The line is a ring of maxDelay + 4 samples followed by a copy of the first c_guard samples (the technique of
 * AbacDsp's mirrored buffers): a write to one of the first c_guard positions is also made after the end of the ring, so
 * the four samples of a Hermite window are contiguous wherever it starts and a read needs neither a copy nor a wrap
 * check per sample, only one for the start index.
 *
 * Per particle one countdown runs to the next event (the next pan block, the end of a linear run of the fades, the end
 * of the life; every sample while a release or its fade back in changes the gain), so a sample costs the read, the
 * gains and one decrement. process() walks the slots up to the highest tap that waits or plays.
 *
 * process() reads before it writes: a particle at distance d returns the input given d calls ago. Nothing allocates
 * after construction; process(), assign(), setTaps(), popFinished() are real-time safe. reset() clears the line and
 * touches all of it, so it belongs outside the audio callback.
 * @see http://yehar.com/blog/wp-content/uploads/2009/08/deip.pdf (the Hermite kernel)
 */
class ParticleDelay
{
  public:
    static constexpr size_t c_maxTaps{64};
    static constexpr double c_minDistance{4.0};
    static constexpr double c_maxRate{4.0};
    static constexpr uint32_t c_minFade{32};
    static constexpr uint32_t c_minLife{64};
    static constexpr uint32_t c_panBlock{32};
    static constexpr double c_defaultFadeShare{0.25};

    enum class State : uint8_t
    {
        Inactive,
        Waiting,
        Playing,
        Pending
    };

    struct Stereo
    {
        float left;
        float right;
    };

    explicit ParticleDelay(const size_t maxDelay)
        : m_maxDelay(std::max<size_t>(maxDelay, static_cast<size_t>(c_minDistance) + 8))
        , m_ring(m_maxDelay + 4)
        , m_buffer(m_ring + c_guard, 0.0f)
    {
    }

    [[nodiscard]] size_t maxDelay() const noexcept
    {
        return m_maxDelay;
    }

    /// Length of the release fade of a particle that is dropped by setTaps(), at least 1.
    void setReleaseSamples(const uint32_t samples) noexcept
    {
        m_releaseSamples = std::max<uint32_t>(samples, 1);
        m_releaseStep = 1.0f / static_cast<float>(m_releaseSamples);
    }

    [[nodiscard]] uint32_t releaseSamples() const noexcept
    {
        return m_releaseSamples;
    }

    /// The guard, see the class comment. A pure function of the request and the line length.
    [[nodiscard]] ParticlePlan resolve(const ParticleRequest& request) const noexcept
    {
        constexpr double c_maxSamples = 2147483647.0;
        const double lo = c_minDistance;
        const double hi = static_cast<double>(m_maxDelay);
        ParticlePlan plan;
        const double wantedDistance = std::isfinite(request.distance) ? request.distance : lo;
        plan.distance = std::clamp(wantedDistance, lo, hi);
        plan.distanceClamped = plan.distance != wantedDistance;
        const double wantedRate = std::isfinite(request.rate) ? request.rate : 1.0;
        plan.rate = std::clamp(wantedRate, -c_maxRate, c_maxRate);
        plan.rateClamped = plan.rate != wantedRate;
        double life = std::isfinite(request.life) ? request.life : static_cast<double>(c_minLife);
        life = std::clamp(life, static_cast<double>(c_minLife), c_maxSamples);

        const double slope = 1.0 - plan.rate;
        if (slope != 0.0)
        {
            const double room = slope < 0.0 ? plan.distance - lo : hi - plan.distance;
            const double reach = room / std::abs(slope);
            if (reach < life)
            {
                if (reach >= static_cast<double>(c_minLife))
                {
                    life = std::floor(reach);
                    plan.lifeShortened = true;
                }
                else
                {
                    life = static_cast<double>(c_minLife);
                    const double limited = room / life;
                    plan.rate = 1.0 - (slope < 0.0 ? -limited : limited);
                    plan.rateClamped = true;
                }
            }
        }
        plan.life = static_cast<uint32_t>(life);

        const double share = c_defaultFadeShare * life;
        double fadeIn = std::isfinite(request.fadeIn) && request.fadeIn >= 0.0 ? request.fadeIn : share;
        double fadeOut = std::isfinite(request.fadeOut) && request.fadeOut >= 0.0 ? request.fadeOut : share;
        const double minFade = static_cast<double>(c_minFade);
        fadeOut = std::clamp(fadeOut, minFade, life - minFade);
        fadeIn = std::clamp(fadeIn, minFade, life - fadeOut);
        plan.fadeOut = static_cast<uint32_t>(fadeOut);
        plan.fadeIn = static_cast<uint32_t>(fadeIn);
        plan.wait =
            static_cast<uint32_t>(std::isfinite(request.wait) ? std::clamp(request.wait, 0.0, c_maxSamples) : 0.0);
        plan.level = std::isfinite(request.level) ? request.level : 0.0f;
        plan.pan = std::isfinite(request.pan) ? std::clamp(request.pan, -1.0f, 1.0f) : 0.0f;
        plan.panEnd = std::isfinite(request.panEnd) ? std::clamp(request.panEnd, -1.0f, 1.0f) : 0.0f;
        return plan;
    }

    /// Starts a particle with the resolved request and returns the plan. The tap's previous life is replaced; the
    /// tap counts as requested no more. An index of c_maxTaps or more does nothing and returns an empty plan.
    ParticlePlan assign(const size_t tap, const ParticleRequest& request) noexcept
    {
        if (tap >= c_maxTaps)
        {
            return {};
        }
        const ParticlePlan plan = resolve(request);
        Particle& p = m_particles[tap];
        p = Particle{};
        p.plan = plan;
        p.distance = plan.distance;
        p.slope = 1.0 - plan.rate;
        p.invFadeIn = 1.0f / static_cast<float>(plan.fadeIn);
        p.invFadeOut = 1.0f / static_cast<float>(plan.fadeOut);
        const double from = (static_cast<double>(plan.pan) + 1.0) * 0.5;
        const double to = (static_cast<double>(plan.panEnd) + 1.0) * 0.5;
        p.panPosition = static_cast<float>(from);
        p.panStep = static_cast<float>((to - from) * static_cast<double>(c_panBlock) / static_cast<double>(plan.life));
        p.panLow = static_cast<float>(std::min(from, to));
        p.panHigh = static_cast<float>(std::max(from, to));
        startRun(p);
        panBorder(p);
        nextRun(p);
        p.remainingWait = plan.wait;
        p.state = plan.wait > 0 ? State::Waiting : State::Playing;
        m_activeEnd = std::max(m_activeEnd, tap + 1);
        return plan;
    }

    /// How many slots process() walks: one past the highest tap that waits for its start or plays.
    [[nodiscard]] size_t visitedSlots() const noexcept
    {
        return m_activeEnd;
    }

    /// How many particles run. The ones that are Inactive or Pending below n are requested, the ones playing at n
    /// or above are released and not requested again.
    void setTaps(const size_t taps) noexcept
    {
        m_taps = std::min(taps, c_maxTaps);
        for (size_t i = 0; i < c_maxTaps; ++i)
        {
            Particle& p = m_particles[i];
            if (i < m_taps)
            {
                if (p.state == State::Inactive)
                {
                    p.state = State::Pending;
                    pushFinished(i);
                }
                if (!p.restarting)
                {
                    p.releasing = false;
                }
            }
            else if (p.state == State::Playing || p.state == State::Waiting)
            {
                release(p);
            }
            else if (p.state == State::Pending)
            {
                p.state = State::Inactive;
                dropFinished(i);
            }
        }
        refreshActive();
    }

    /// Ends every particle of the taps that run with the release fade and then requests the tap again, as if its life
    /// had ended there (a new script takes over: its particles do not wait for the old ones to finish). A particle
    /// that has not started yet is requested at once. Pending taps stay as they are.
    void restartAll() noexcept
    {
        for (size_t i = 0; i < m_taps; ++i)
        {
            Particle& p = m_particles[i];
            if (p.state == State::Waiting)
            {
                p = Particle{};
                p.state = State::Pending;
                pushFinished(i);
            }
            else if (p.state == State::Playing)
            {
                startRelease(p);
                p.restarting = true;
            }
        }
        refreshActive();
    }

    /// True while the particle of the tap fades out because of restartAll(); its request follows when it is over.
    [[nodiscard]] bool restarting(const size_t tap) const noexcept
    {
        return tap < c_maxTaps && m_particles[tap].restarting;
    }

    [[nodiscard]] size_t taps() const noexcept
    {
        return m_taps;
    }

    /// The number of taps that wait for an answer.
    [[nodiscard]] size_t finishedCount() const noexcept
    {
        return m_finishedCount;
    }

    /// Takes the oldest request off the queue; false if there is none.
    bool popFinished(size_t& tap) noexcept
    {
        if (m_finishedCount == 0)
        {
            return false;
        }
        tap = m_finished[m_finishedHead];
        m_finishedHead = (m_finishedHead + 1) % c_maxTaps;
        --m_finishedCount;
        return true;
    }

    [[nodiscard]] State state(const size_t tap) const noexcept
    {
        return tap < c_maxTaps ? m_particles[tap].state : State::Inactive;
    }

    /// The read distance of a tap in samples at the next process() call (the start distance while waiting).
    [[nodiscard]] double distance(const size_t tap) const noexcept
    {
        return tap < c_maxTaps ? m_particles[tap].distance : 0.0;
    }

    /// Samples played of the tap's current life.
    [[nodiscard]] uint32_t position(const size_t tap) const noexcept
    {
        return tap < c_maxTaps ? m_particles[tap].position : 0;
    }

    /// The number of particles that are Playing.
    [[nodiscard]] size_t playingCount() const noexcept
    {
        size_t count = 0;
        for (const Particle& p : m_particles)
        {
            count += p.state == State::Playing ? 1 : 0;
        }
        return count;
    }

    /// The sum of all particles for this sample, then the input is written into the line.
    [[nodiscard]] Stereo process(const float input) noexcept
    {
        float left = 0.0f;
        float right = 0.0f;
        for (size_t i = 0; i < m_activeEnd; ++i)
        {
            Particle& p = m_particles[i];
            if (p.state == State::Waiting)
            {
                if (p.remainingWait > 0)
                {
                    --p.remainingWait;
                }
                if (p.remainingWait == 0)
                {
                    p.state = State::Playing;
                }
                continue;
            }
            if (p.state != State::Playing)
            {
                continue;
            }
            playOne(i, p, left, right);
        }
        if (m_activeDirty)
        {
            while (m_activeEnd > 0 && !isActive(m_particles[m_activeEnd - 1]))
            {
                --m_activeEnd; // the end only moves down here, from the top, so this is a step or two
            }
            m_activeDirty = false;
        }
        m_buffer[m_write] = input;
        if (m_write < c_guard)
        {
            m_buffer[m_write + m_ring] = input;
        }
        m_write = m_write + 1 < m_ring ? m_write + 1 : 0;
        return {left, right};
    }

    /// Empties the line and stops every particle, then requests the first taps() ones again.
    void reset() noexcept
    {
        std::fill(m_buffer.begin(), m_buffer.end(), 0.0f);
        m_write = 0;
        m_finishedHead = 0;
        m_finishedCount = 0;
        for (auto& p : m_particles)
        {
            p = Particle{};
        }
        setTaps(m_taps);
    }

  private:
    /// A fade is a chain of linear runs of at most this many samples, at least c_fadeRuns of them per fade.
    static constexpr uint32_t c_fadeRun{32};
    static constexpr uint32_t c_fadeRuns{8};
    /// remezCosP4 at 0: dividing by it makes the shape exactly 0 there.
    static constexpr float c_cosineAtZero{0.999403229f};
    /// Samples of the start of the ring that are repeated after its end: the window of the read has four.
    static constexpr size_t c_guard{4};

    struct Particle
    {
        ParticlePlan plan{};
        State state{State::Inactive};
        bool releasing{false};
        bool restarting{false};
        uint32_t position{0};
        uint32_t remainingWait{0};
        double distance{0.0};
        double slope{0.0};
        float invFadeIn{0.0f};
        float invFadeOut{0.0f};
        float releaseGain{1.0f};
        float envValue{0.0f}; // the gain of the fades at the next sample, a linear run of envCount samples
        float envStep{0.0f};
        uint32_t envCount{0};    // samples left in the linear run of the fades
        uint32_t runLength{0};   // samples from the last event to the next one
        uint32_t untilEvent{0};  // samples left until the next event: a pan block, the end of a fade run or of the life
        bool ramping{false};     // releasing, or fading back in from a release: the gain changes per sample
        float panPosition{0.0f}; // 0 (hard left) to 1 (hard right) at the start of the current block of c_panBlock
        float panStep{0.0f};     // its change over one block
        float panLow{0.0f};
        float panHigh{0.0f};
        float gainLeft{0.0f};
        float gainRight{0.0f};
        float stepLeft{0.0f};
        float stepRight{0.0f};
    };

    void release(Particle& p) noexcept
    {
        if (p.state == State::Waiting)
        {
            p.state = State::Inactive;
            return;
        }
        startRelease(p);
    }

    /// Starts the release fade of a particle: it must look at every sample from now on.
    void startRelease(Particle& p) noexcept
    {
        p.releasing = true;
        if (!p.ramping)
        {
            p.ramping = true;
            p.envCount -= p.runLength - p.untilEvent;
            nextRun(p);
        }
    }

    [[nodiscard]] static bool isActive(const Particle& p) noexcept
    {
        return p.state == State::Waiting || p.state == State::Playing;
    }

    /// One past the highest tap that waits or plays: process() walks the slots up to it in order and skips the idle
    /// ones above it (the taps above the Taps setting), without an index list: on the Dwarf's in-order core a list of
    /// indices cost 20 % when every slot plays, a plain walk does not.
    void refreshActive() noexcept
    {
        m_activeEnd = 0;
        for (size_t i = 0; i < c_maxTaps; ++i)
        {
            if (isActive(m_particles[i]))
            {
                m_activeEnd = i + 1;
            }
        }
        m_activeDirty = false;
    }

    void pushFinished(const size_t tap) noexcept
    {
        m_finished[(m_finishedHead + m_finishedCount) % c_maxTaps] = static_cast<uint8_t>(tap);
        ++m_finishedCount;
    }

    void dropFinished(const size_t tap) noexcept
    {
        size_t kept = 0;
        for (size_t k = 0; k < m_finishedCount; ++k)
        {
            const uint8_t value = m_finished[(m_finishedHead + k) % c_maxTaps];
            if (value != tap)
            {
                m_finished[(m_finishedHead + kept) % c_maxTaps] = value;
                ++kept;
            }
        }
        m_finishedCount = kept;
    }

    /// The raised cosine 0.5 (1 - cos(pi x)) = 1 - cos(pi x / 2)^2 for x in 0 .. 1 from remezCosP4: exactly 0 at 0 and
    /// within 4e-7 of 1 at 1 (the callers set the end exactly), error of the shape about 1.2e-3.
    [[nodiscard]] static float fadeShape(const float x) noexcept
    {
        if (x <= 0.0f)
        {
            return 0.0f;
        }
        const float c = Approximation::remezCosP4<Approximation::DomainMinusOneToOne>(x) / c_cosineAtZero;
        return 1.0f - c * c;
    }

    [[nodiscard]] static uint32_t fadeRun(const uint32_t fade) noexcept
    {
        return std::min(c_fadeRun, std::max<uint32_t>(fade / c_fadeRuns, 1));
    }

    /// Sets the linear run of the envelope that starts at the sample p.position: the value there, the step per sample
    /// and the number of samples. Fade in: the shape at the run's ends (the end of the fade is exactly 1); hold: 1;
    /// fade out: the shape at the run's ends, the last sample of the life is a run of its own and exactly 0.
    static void startRun(Particle& p) noexcept
    {
        const uint32_t n = p.position;
        const uint32_t life = p.plan.life;
        if (n < p.plan.fadeIn)
        {
            const uint32_t length = std::min(fadeRun(p.plan.fadeIn), p.plan.fadeIn - n);
            const float from = fadeShape(static_cast<float>(n) * p.invFadeIn);
            const float to =
                n + length >= p.plan.fadeIn ? 1.0f : fadeShape(static_cast<float>(n + length) * p.invFadeIn);
            p.envValue = from;
            p.envStep = (to - from) / static_cast<float>(length);
            p.envCount = length;
        }
        else if (n + p.plan.fadeOut < life)
        {
            p.envValue = 1.0f;
            p.envStep = 0.0f;
            p.envCount = life - p.plan.fadeOut - n;
        }
        else
        {
            const uint32_t remaining = life - n;
            const uint32_t length = remaining == 1 ? 1 : std::min(fadeRun(p.plan.fadeOut), remaining - 1);
            const float from = fadeShape(static_cast<float>(life - 1 - n) * p.invFadeOut);
            const float to = fadeShape(static_cast<float>(life - 1 - n - length) * p.invFadeOut);
            p.envValue = from;
            p.envStep = remaining == 1 ? 0.0f : (to - from) / static_cast<float>(length);
            p.envCount = length;
        }
    }

    /// The pan gains at a position 0 (hard left) to 1 (hard right) on the quarter circle: constant power to within the
    /// error of the polynomials (6e-4 for the cosine, 4.5e-3 for the sine).
    static void quarterGains(const float position, float& left, float& right) noexcept
    {
        left = Approximation::remezCosP4<Approximation::DomainMinusOneToOne>(position);
        right = Approximation::remezSinP3<Approximation::DomainMinusOneToOne>(position);
    }

    /// The gains of the pan at the start of a block of c_panBlock samples and their step per sample over the block.
    void panBorder(Particle& p) const noexcept
    {
        float nextLeft = 0.0f;
        float nextRight = 0.0f;
        if (p.position == 0)
        {
            quarterGains(p.panPosition, p.gainLeft, p.gainRight);
        }
        p.panPosition = std::clamp(p.panPosition + p.panStep, p.panLow, p.panHigh);
        quarterGains(p.panPosition, nextLeft, nextRight);
        p.stepLeft = (nextLeft - p.gainLeft) / static_cast<float>(c_panBlock);
        p.stepRight = (nextRight - p.gainRight) / static_cast<float>(c_panBlock);
    }

    /// Plans the samples to the next event of a particle at p.position < life: the next pan block, the end of the run
    /// of the fades or the end of the life; while the gain of a release changes it is every sample.
    static void nextRun(Particle& p) noexcept
    {
        uint32_t run = std::min(p.envCount, c_panBlock - p.position % c_panBlock);
        run = std::min(run, p.plan.life - p.position);
        run = p.ramping ? 1 : run;
        p.runLength = run;
        p.untilEvent = run;
    }

    /// What happens when a run of samples is over, in the order that the checks had when they were made per sample.
    void atEvent(const size_t tap, Particle& p) noexcept
    {
        p.envCount -= p.runLength;
        if (p.envCount == 0 && p.position < p.plan.life)
        {
            startRun(p);
        }
        if (p.releasing && p.releaseGain <= 0.0f)
        {
            const bool again = p.restarting && tap < m_taps;
            m_activeDirty = true;
            p = Particle{};
            if (again)
            {
                p.state = State::Pending;
                pushFinished(tap);
            }
        }
        else if (p.position >= p.plan.life)
        {
            p.restarting = false; // it ended by itself while a restart was fading it: that is the request
            m_activeDirty = true;
            if (tap < m_taps)
            {
                p.state = State::Pending;
                pushFinished(tap);
            }
            else
            {
                p.state = State::Inactive;
            }
        }
        else
        {
            p.ramping = p.ramping && (p.releasing || p.releaseGain < 1.0f);
            if (p.position % c_panBlock == 0)
            {
                panBorder(p);
            }
            nextRun(p);
        }
    }

    void playOne(const size_t tap, Particle& p, float& left, float& right) noexcept
    {
        const float gain = p.plan.level * p.envValue * p.releaseGain;
        if (p.ramping)
        {
            p.releaseGain = p.releasing ? p.releaseGain - m_releaseStep : std::min(1.0f, p.releaseGain + m_releaseStep);
        }
        const float sample = read(p.distance) * gain;
        left += sample * p.gainLeft;
        right += sample * p.gainRight;
        p.gainLeft += p.stepLeft;
        p.gainRight += p.stepRight;
        p.distance += p.slope;
        p.envValue += p.envStep;
        ++p.position;
        if (--p.untilEvent == 0)
        {
            atEvent(tap, p);
        }
    }

    /// The line at a fractional distance d >= c_minDistance and <= maxDelay(): the samples at distance k and k + 1
    /// are interpolated, k = floor(d), with one neighbour on each side.
    [[nodiscard]] float read(const double d) const noexcept
    {
        const auto k = static_cast<size_t>(d);
        const auto fraction = static_cast<float>(d - static_cast<double>(k));
        size_t index = m_write + m_ring - (k + 2);
        index = index >= m_ring ? index - m_ring : index;
        return hermite43x(&m_buffer[index], 1.0f - fraction);
    }

    size_t m_maxDelay;
    size_t m_ring;
    std::vector<float> m_buffer;
    size_t m_write{0};
    size_t m_taps{0};
    uint32_t m_releaseSamples{480};
    float m_releaseStep{1.0f / 480.0f};
    std::array<Particle, c_maxTaps> m_particles{};
    size_t m_activeEnd{0};
    bool m_activeDirty{false};
    std::array<uint8_t, c_maxTaps> m_finished{};
    size_t m_finishedHead{0};
    size_t m_finishedCount{0};
};

}
