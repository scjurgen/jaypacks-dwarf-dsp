// Charts of jp::PeakNoteReader (dsp/Analysis/PeakNoteReader.h) on the peaks of
// jp::PhaseVocoderPitchShifter for documentation/PeakPitch: the peaks of a low and a middle note,
// the pitch error over the range, weak fundamentals and a strong 3rd harmonic, broadband noise,
// note changes with a pick attack and the time they take to be read.
// Then guitar recordings against their reference notes.
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given
// as first argument; the second and third are the folders with the recordings (samples/ here
// and of documentation/Chronochroma).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Analysis/PeakNoteReader.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Spectral/PhaseVocoderPitchShifter.h"
#include "tests/unit/TestHelpers.h"

namespace
{
using jp::test::c_pi;
using Shifter = jp::PhaseVocoderPitchShifter<1>;
constexpr double c_fs{48000.0};
constexpr size_t c_hop{Shifter::c_hop};
constexpr std::array<size_t, 2> c_frames{8, 10};

double noteHz(const double note)
{
    return 440.0 * std::exp2((note - 69.0) / 12.0);
}

double toMs(const size_t samples)
{
    return 1000.0 * static_cast<double>(samples) / c_fs;
}

/// Adds a harmonic tone with random phases; amplitudes[h] is harmonic h + 1.
void addTone(std::vector<float>& x, const size_t from, const size_t to, const double hz,
             const std::vector<double>& amplitudes, jp::Random& random, const double decaySeconds = 0.0)
{
    for (size_t h = 0; h < amplitudes.size(); ++h)
    {
        const double frequency = hz * static_cast<double>(h + 1);
        const double phase = 2.0 * c_pi * random.uniform();
        if (frequency >= c_fs / 2.0)
        {
            continue;
        }
        for (size_t n = from; n < to && n < x.size(); ++n)
        {
            const double t = static_cast<double>(n - from) / c_fs;
            const double envelope = decaySeconds > 0.0 ? std::exp(-t / decaySeconds) : 1.0;
            x[n] += static_cast<float>(amplitudes[h] * envelope * std::sin(2.0 * c_pi * frequency * t + phase));
        }
    }
}

/// Harmonics 1 to 8 falling with 1/h.
std::vector<double> sawPartials(const double level = 0.2)
{
    std::vector<double> a;
    for (int h = 1; h <= 8; ++h)
    {
        a.push_back(level / h);
    }
    return a;
}

struct Hop
{
    size_t end; ///< samples consumed when the frame was analysed
    float reading;
    int note;
};

std::vector<Hop> readNotes(const std::vector<float>& x, const size_t frames,
                           const jp::PeakNoteReaderSettings& settings = {})
{
    Shifter shifter(frames);
    jp::PeakNoteReader reader(static_cast<float>(c_fs), settings);
    std::vector<Hop> hops;
    for (size_t n = 0; n < x.size(); ++n)
    {
        if (shifter.push(x[n]))
        {
            shifter.analyseHop();
            const int note = reader.update(shifter);
            hops.push_back({n + 1, reader.reading(), note});
        }
    }
    return hops;
}

/// Distance of a reading from the note in cent, without the octave.
double centsOff(const double reading, const double note)
{
    const double semitones = reading - note;
    return 100.0 * (semitones - 12.0 * std::round(semitones / 12.0));
}

struct Accuracy
{
    double rightPercent;
    double medianCents;
    double worstCents;
};

/// Readings of a steady signal after the window has filled; "right" is within 50 cent of the note name.
Accuracy accuracy(const std::vector<float>& x, const size_t frames, const double note)
{
    std::vector<double> errors;
    size_t right = 0;
    size_t count = 0;
    for (const Hop& hop : readNotes(x, frames))
    {
        if (hop.end < c_hop * frames)
        {
            continue;
        }
        ++count;
        if (hop.reading < 0.f)
        {
            continue;
        }
        const double cents = std::abs(centsOff(hop.reading, note));
        errors.push_back(cents);
        right += cents < 50.0 ? 1 : 0;
    }
    std::sort(errors.begin(), errors.end());
    return {100.0 * static_cast<double>(right) / static_cast<double>(count),
            errors.empty() ? 600.0 : errors[errors.size() / 2], errors.empty() ? 600.0 : errors.back()};
}

/// The share of right readings over several sets of phases.
template <typename MakeSignal>
double rightShare(const size_t frames, const double note, const MakeSignal& make)
{
    double sum = 0.0;
    constexpr int c_seeds{5};
    for (int seed = 1; seed <= c_seeds; ++seed)
    {
        jp::Random random(static_cast<uint32_t>(seed));
        sum += accuracy(make(random), frames, note).rightPercent;
    }
    return sum / c_seeds;
}

void writeSpectrum(const std::string& dir)
{
    constexpr size_t c_size{1280};
    constexpr size_t c_padded{16384};
    std::ofstream file(dir + "/peak_spectrum.txt");
    for (const int note : {40, 45, 57})
    {
        jp::Random random(1);
        std::vector<float> x(c_hop * 40, 0.f);
        addTone(x, 0, x.size(), noteHz(note), sawPartials(), random);
        Shifter shifter(10);
        for (const float v : x)
        {
            if (shifter.push(v))
            {
                shifter.analyseHop();
            }
        }
        // the frame the last analysis saw
        std::vector<double> frame(x.end() - c_size, x.end());
        for (size_t n = 0; n < c_size; ++n)
        {
            frame[n] *= 0.5 - 0.5 * std::cos(2.0 * c_pi * static_cast<double>(n) / (c_size - 1));
        }
        file << "@New plot: title=\"MIDI note " << note << " (" << std::lround(noteHz(note))
             << " Hz), harmonics 1/h, 10 frames: dB over Hz, peaks as lines\" miny=-60 maxy=0\n#spectrum\n";
        for (size_t k = 1; static_cast<double>(k) * c_fs / c_padded < 1000.0; ++k)
        {
            const double hz = static_cast<double>(k) * c_fs / c_padded;
            double re = 0.0;
            double im = 0.0;
            for (size_t n = 0; n < c_size; ++n)
            {
                const double phase = 2.0 * c_pi * hz * static_cast<double>(n) / c_fs;
                re += frame[n] * std::cos(phase);
                im -= frame[n] * std::sin(phase);
            }
            file << hz << " " << std::max(-60.0, jp::test::toDb(std::hypot(re, im) * 4.0 / c_size)) << "\n";
        }
        for (size_t i = 0; i < shifter.peakCount(); ++i)
        {
            const jp::SpectralPeak peak = shifter.peak(i);
            const double hz = peak.frequency * c_fs / (2.0 * c_pi);
            const double db = jp::test::toDb(std::sqrt(peak.power));
            if (hz < 1000.0 && db > -60.0)
            {
                file << "#peaks\n" << hz << " -60\n" << hz << " " << db << "\n";
            }
        }
    }
}

void writeError(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/peak_error.txt");
    std::array<std::string, 3> series;
    for (const size_t frames : c_frames)
    {
        for (auto& s : series)
        {
            s += "#" + std::to_string(frames) + "_frames\n";
        }
        double lastWrong = 37.75;
        double worstAbove = 0.0;
        for (int step = 0; step <= 200; ++step)
        {
            const double note = 38.0 + 0.25 * step;
            double worst = 0.0;
            double median = 0.0;
            double right = 0.0;
            for (int seed = 1; seed <= 3; ++seed)
            {
                jp::Random random(static_cast<uint32_t>(seed));
                std::vector<float> x(24000, 0.f);
                addTone(x, 0, x.size(), noteHz(note), sawPartials(), random);
                const Accuracy a = accuracy(x, frames, note);
                worst = std::max(worst, a.worstCents);
                median += a.medianCents / 3.0;
                right += a.rightPercent / 3.0;
            }
            if (right < 99.999)
            {
                lastWrong = note;
            }
            if (note >= 50.0)
            {
                worstAbove = std::max(worstAbove, worst);
            }
            series[0] += std::to_string(note) + " " + std::to_string(std::min(worst, 150.0)) + "\n";
            series[1] += std::to_string(note) + " " + std::to_string(std::min(median, 150.0)) + "\n";
            series[2] += std::to_string(note) + " " + std::to_string(right) + "\n";
        }
        summary << frames << " frames: every frame right from MIDI note " << lastWrong + 0.25 << " ("
                << noteHz(lastWrong + 0.25) << " Hz) up to 88; largest error from note 50 up " << worstAbove
                << " cent\n";
    }
    file << "@New plot: title=\"largest error in cent over MIDI note, harmonics 1/h\" miny=0 maxy=150\n"
         << series[0] << "@New plot: title=\"median error in cent over MIDI note\" miny=0 maxy=50\n"
         << series[1] << "@New plot: title=\"frames with the right note name in percent\" miny=0 maxy=105\n"
         << series[2];
}

void writeWeakFundamental(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/peak_weak_fundamental.txt");
    for (const size_t frames : c_frames)
    {
        for (const bool third : {false, true})
        {
            file << "@New plot: title=\"" << frames << " frames: right in percent, "
                 << (third ? "harmonic 3 against 1 and 2 in dB" : "harmonic 1 against 2 and 3 in dB")
                 << "\" miny=0 maxy=105\n";
            for (const int note : {40, 45, 50, 57, 64})
            {
                file << "#note_" << note << "\n";
                for (int db = third ? -10 : -40; db <= (third ? 36 : 10); db += 2)
                {
                    const double gain = std::pow(10.0, db / 20.0);
                    const std::vector<double> partials = third ? std::vector<double>{0.01, 0.01, 0.01 * gain}
                                                               : std::vector<double>{0.1 * gain, 0.1, 0.1};
                    const double share = rightShare(frames, note,
                                                    [&](jp::Random& random)
                                                    {
                                                        std::vector<float> x(12000, 0.f);
                                                        addTone(x, 0, x.size(), noteHz(note), partials, random);
                                                        return x;
                                                    });
                    file << db << " " << share << "\n";
                    if (frames == 10 && note == 57 && (third ? db == 16 || db == 24 : db == -30 || db == -16))
                    {
                        summary << "10 frames, note 57, harmonic " << (third ? "3" : "1") << " at " << db
                                << " dB: right " << share << " %\n";
                    }
                }
            }
        }
    }
}

void writeNoise(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/peak_noise.txt");
    for (const size_t frames : c_frames)
    {
        file << "@New plot: title=\"" << frames
             << " frames: right note name in percent over SNR in dB (white noise)\" miny=0 maxy=105\n";
        for (const int note : {40, 45, 50, 57, 64})
        {
            file << "#note_" << note << "\n";
            for (int snr = -6; snr <= 40; snr += 2)
            {
                const double share =
                    rightShare(frames, note,
                               [&](jp::Random& random)
                               {
                                   std::vector<float> x(12000, 0.f);
                                   addTone(x, 0, x.size(), noteHz(note), sawPartials(), random);
                                   double energy = 0.0;
                                   for (const float v : x)
                                   {
                                       energy += static_cast<double>(v) * v;
                                   }
                                   const double sigma =
                                       std::sqrt(energy / static_cast<double>(x.size()) * std::pow(10.0, -snr / 10.0));
                                   for (float& v : x)
                                   {
                                       v += static_cast<float>(sigma) * random.gaussian();
                                   }
                                   return x;
                               });
                file << snr << " " << share << "\n";
                if (frames == 10 && (note == 40 || note == 57) && (snr == 0 || snr == 10))
                {
                    summary << "10 frames, note " << note << ", SNR " << snr << " dB: right " << share << " %\n";
                }
            }
        }
    }
}

/// A plucked note with a 4 ms burst of noise at its start.
void pluck(std::vector<float>& x, const size_t from, const size_t to, const int note, jp::Random& random)
{
    addTone(x, from, to, noteHz(note), sawPartials(), random, 0.6);
    for (size_t n = from; n < from + 192 && n < x.size(); ++n)
    {
        x[n] += 0.1f * random.gaussian();
    }
}

void writeNoteChange(const std::string& dir)
{
    jp::Random random(3);
    constexpr size_t c_note{9600};
    const std::array<int, 4> notes{52, 55, 45, 64};
    std::vector<float> x(c_note * notes.size(), 0.f);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        pluck(x, i * c_note, (i + 1) * c_note, notes[i], random);
    }
    const auto hops = readNotes(x, 10);
    std::ofstream file(dir + "/peak_note_change.txt");
    file << "@New plot: title=\"MIDI note over ms, 10 frames: E3, G3, A2, E4, each with a pick attack\" miny=40 "
            "maxy=80\n#reading\n";
    for (const Hop& hop : hops)
    {
        if (hop.reading >= 0.f)
        {
            file << toMs(hop.end) << " " << hop.reading << "\n";
        }
    }
    file << "#held_note\n";
    for (const Hop& hop : hops)
    {
        if (hop.note >= 0)
        {
            file << toMs(hop.end) << " " << hop.note << "\n";
        }
    }
}

/// Random note changes: time from the onset to the held note being right, and changes to a wrong name.
void writeTiming(std::ofstream& summary)
{
    constexpr size_t c_note{7200};
    constexpr size_t c_changes{300};
    jp::Random random(7);
    std::vector<int> notes;
    int previous = -100;
    while (notes.size() <= c_changes)
    {
        const int note = 40 + static_cast<int>(random.uniform() * 37.f);
        if ((note - previous) % 12 != 0)
        {
            notes.push_back(note);
            previous = note;
        }
    }
    // onsets off the hop grid
    std::vector<size_t> onsets{0};
    for (size_t i = 0; i < notes.size(); ++i)
    {
        onsets.push_back(onsets.back() + c_note + static_cast<size_t>(random.uniform() * c_hop));
    }
    std::vector<float> x(onsets.back(), 0.f);
    for (size_t i = 0; i < notes.size(); ++i)
    {
        pluck(x, onsets[i], onsets[i + 1], notes[i], random);
    }
    summary << "Note changes (" << c_changes
            << " random, E2 to E5, pick attack): ms from onset to the right name, median / 95 % / largest; "
               "never right; wrong names taken\n";
    for (const size_t frames : c_frames)
    {
        for (const size_t confirm : {1u, 2u, 3u, 5u})
        {
            jp::PeakNoteReaderSettings settings;
            settings.confirmHops = confirm;
            std::vector<double> delays;
            std::vector<bool> found(notes.size(), false);
            size_t wrong = 0;
            size_t i = 0;
            int last = -1;
            for (const Hop& hop : readNotes(x, frames, settings))
            {
                while (hop.end > onsets[i + 1])
                {
                    ++i;
                }
                if (i > 0)
                {
                    const bool right = hop.note >= 0 && (hop.note - notes[i]) % 12 == 0;
                    const bool stillOld = hop.note >= 0 && (hop.note - notes[i - 1]) % 12 == 0;
                    if (right && !found[i])
                    {
                        found[i] = true;
                        delays.push_back(toMs(hop.end - onsets[i]));
                    }
                    wrong += hop.note != last && !right && !stillOld ? 1 : 0;
                }
                last = hop.note;
            }
            std::sort(delays.begin(), delays.end());
            summary << "  " << frames << " frames, " << confirm << " hops: " << delays[delays.size() / 2] << " / "
                    << delays[delays.size() * 95 / 100] << " / " << delays.back() << "; " << c_changes - delays.size()
                    << "; " << wrong << "\n";
        }
    }
}


/// A mono 16-bit PCM WAV file as floats.
std::vector<float> readWav16Mono(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    for (size_t i = 12; i + 8 <= data.size();)
    {
        uint32_t size = 0;
        std::memcpy(&size, &data[i + 4], 4);
        if (std::strncmp(&data[i], "data", 4) == 0)
        {
            std::vector<float> out(std::min<size_t>(size, data.size() - i - 8) / 2);
            for (size_t f = 0; f < out.size(); ++f)
            {
                int16_t sample = 0;
                std::memcpy(&sample, &data[i + 8 + 2 * f], 2);
                out[f] = static_cast<float>(sample) / 32767.0f;
            }
            return out;
        }
        i += 8 + size + (size & 1u);
    }
    std::cerr << "no audio in " << path << "\n";
    std::exit(1);
}

/// Lines of "seconds note".
std::vector<std::pair<double, double>> readReference(const std::string& path)
{
    std::ifstream in(path);
    std::vector<std::pair<double, double>> out;
    double seconds = 0.0;
    double note = 0.0;
    while (in >> seconds >> note)
    {
        out.emplace_back(seconds, note);
    }
    if (out.empty())
    {
        std::cerr << "no reference in " << path << "\n";
        std::exit(1);
    }
    return out;
}

/// The reading moved by octaves next to the reference.
double fold(const double reading, const double reference)
{
    return reading - 12.0 * std::round((reading - reference) / 12.0);
}

/// Reading, held note and reference over seconds.
void plotRecording(std::ofstream& file, const std::string& title, const std::vector<Hop>& hops,
                   const std::vector<std::pair<double, double>>& reference, const bool stepped, const double from,
                   const double to)
{
    file << "@New plot: title=\"" << title << "\"\n";
    std::string reading;
    std::string held;
    std::string wanted;
    size_t r = 0;
    for (const Hop& hop : hops)
    {
        const double t = static_cast<double>(hop.end) / c_fs;
        while (r + 1 < reference.size() && reference[r + 1].first <= t)
        {
            ++r;
        }
        if (t < from || t > to || t < reference.front().first)
        {
            continue;
        }
        const std::string at = std::to_string(t) + " ";
        if (hop.reading >= 0.f)
        {
            reading += at + std::to_string(fold(hop.reading, reference[r].second)) + "\n";
        }
        if (hop.note >= 0)
        {
            held += at + std::to_string(fold(hop.note, reference[r].second)) + "\n";
        }
        if (stepped)
        {
            wanted += at + std::to_string(reference[r].second) + "\n";
        }
    }
    if (!stepped)
    {
        for (const auto& [t, note] : reference)
        {
            if (t >= from && t <= to)
            {
                wanted += std::to_string(t) + " " + std::to_string(note) + "\n";
            }
        }
    }
    file << "#reference\n" << wanted << "#reading\n" << reading << "#held_note\n" << held;
}

struct Recording
{
    std::string folder;
    std::string name;
    double plotTo;
};

/// Recordings of separate notes against the note of every onset.
void writeGuitarNotes(const std::string& dir, const std::string& samples, const std::vector<Recording>& recordings,
                      std::ofstream& summary)
{
    std::ofstream file(dir + "/peak_guitar.txt");
    summary << "Guitar recordings: ms from onset to the right name, median / 95 %; notes never right; third names "
               "taken; frames from 50 ms after an onset with the right held name in %\n";
    for (const Recording& recording : recordings)
    {
        const auto x = readWav16Mono(recording.folder + "/" + recording.name + ".wav");
        const auto notes = readReference(samples + "/" + recording.name + ".notes.txt");
        summary << recording.name << " (" << notes.size() << " onsets)\n";
        for (const size_t frames : c_frames)
        {
            for (const size_t confirm : {3u, 5u})
            {
                jp::PeakNoteReaderSettings settings;
                settings.confirmHops = confirm;
                const auto hops = readNotes(x, frames, settings);
                std::vector<double> delays;
                std::vector<bool> found(notes.size(), false);
                std::vector<bool> sounded(notes.size(), false);
                std::string missing;
                size_t wrong = 0;
                size_t steady = 0;
                size_t right = 0;
                size_t i = 0;
                int last = -1;
                for (const Hop& hop : hops)
                {
                    const double t = static_cast<double>(hop.end) / c_fs;
                    while (i + 1 < notes.size() && notes[i + 1].first <= t)
                    {
                        ++i;
                    }
                    const int wanted = static_cast<int>(notes[i].second);
                    const int before = static_cast<int>(notes[i > 0 ? i - 1 : 0].second);
                    const bool isRight = hop.note >= 0 && (hop.note - wanted) % 12 == 0;
                    const bool isOld = hop.note >= 0 && (hop.note - before) % 12 == 0;
                    if (t >= notes[i].first)
                    {
                        sounded[i] = true;
                        if (isRight && !found[i])
                        {
                            found[i] = true;
                            // a repeated note is right from the start and says nothing about the delay
                            if (i == 0 || (wanted - before) % 12 != 0)
                            {
                                delays.push_back(1000.0 * (t - notes[i].first));
                            }
                        }
                        wrong += hop.note != last && !isRight && !isOld ? 1 : 0;
                        if (t >= notes[i].first + 0.05 && hop.reading >= 0.f)
                        {
                            ++steady;
                            right += isRight ? 1 : 0;
                        }
                    }
                    last = hop.note;
                }
                for (size_t n = 0; n < notes.size(); ++n)
                {
                    if (sounded[n] && !found[n])
                    {
                        missing += " " + std::to_string(static_cast<int>(notes[n].second));
                    }
                }
                std::sort(delays.begin(), delays.end());
                summary << "  " << frames << " frames, " << confirm << " hops: " << delays[delays.size() / 2] << " / "
                        << delays[delays.size() * 95 / 100] << "; never:" << (missing.empty() ? " none" : missing)
                        << "; third " << wrong << "; right "
                        << 100.0 * static_cast<double>(right) / static_cast<double>(steady) << "\n";
                if (frames == 10 && confirm == 5)
                {
                    plotRecording(file, recording.name + ", 10 frames: MIDI note (octave folded) over s", hops, notes,
                                  true, 0.0, recording.plotTo);
                }
            }
        }
    }
}

struct BendFigures
{
    double medianCents;
    double highCents; ///< 95 %
    double heldPercent;
    size_t changes;
};

/// Readings and held notes of the bends against the pitch track.
BendFigures bendFigures(const std::vector<Hop>& hops, const std::vector<std::pair<double, double>>& track,
                        const size_t frames)
{
    std::vector<double> errors;
    size_t held = 0;
    size_t heldRight = 0;
    size_t changes = 0;
    size_t r = 0;
    int last = -1;
    for (const Hop& hop : hops)
    {
        // the track is stamped like the frame's centre
        const double centre = (static_cast<double>(hop.end) - 64.0 * static_cast<double>(frames)) / c_fs;
        while (r + 1 < track.size() && track[r + 1].first <= centre)
        {
            ++r;
        }
        changes += last >= 0 && hop.note != last ? 1 : 0;
        last = hop.note;
        if (hop.reading < 0.f || std::abs(track[r].first - centre) > 0.02)
        {
            continue;
        }
        errors.push_back(100.0 * std::abs(fold(hop.reading, track[r].second) - track[r].second));
        if (hop.note >= 0)
        {
            ++held;
            heldRight += std::abs(fold(hop.note, track[r].second) - track[r].second) <= 1.0 ? 1 : 0;
        }
    }
    std::sort(errors.begin(), errors.end());
    return {errors[errors.size() / 2], errors[errors.size() * 95 / 100],
            100.0 * static_cast<double>(heldRight) / static_cast<double>(held), changes};
}

/// The window under the strongest peak against the recordings: what another value would give.
void writeWindowSweep(const std::string& samples, const std::string& shared, std::ofstream& summary)
{
    const auto bends = readWav16Mono(samples + "/guitar-bends.wav");
    const auto track = readReference(samples + "/guitar-bends.f0.txt");
    const std::array<std::pair<std::string, std::string>, 3> recordings{
        {{shared, "guitar-c-major-scale-c3-c5"},
         {shared, "guitar-a-minor-pentatonic-palm-muted"},
         {samples, "guitar-7-string-chromatic"}}};
    summary << "Window in dB (10 frames, 5 hops): frames with the right held name in % for scale, palm muted, "
               "7 string; bends held within a semitone in %\n";
    for (const float db : {6.f, 10.f, 15.f, 20.f, 30.f})
    {
        jp::PeakNoteReaderSettings settings;
        settings.windowDb = db;
        summary << "  " << db << " dB:";
        for (const auto& [folder, name] : recordings)
        {
            const auto notes = readReference(samples + "/" + name + ".notes.txt");
            size_t i = 0;
            size_t steady = 0;
            size_t right = 0;
            for (const Hop& hop : readNotes(readWav16Mono(folder + "/" + name + ".wav"), 10, settings))
            {
                const double t = static_cast<double>(hop.end) / c_fs;
                while (i + 1 < notes.size() && notes[i + 1].first <= t)
                {
                    ++i;
                }
                if (t >= notes[i].first + 0.05 && hop.reading >= 0.f)
                {
                    ++steady;
                    right += hop.note >= 0 && (hop.note - static_cast<int>(notes[i].second)) % 12 == 0 ? 1 : 0;
                }
            }
            summary << " " << 100.0 * static_cast<double>(right) / static_cast<double>(steady);
        }
        summary << "; " << bendFigures(readNotes(bends, 10, settings), track, 10).heldPercent << "\n";
    }
}

/// The bends against a continuous pitch track of the same recording.
void writeGuitarBends(const std::string& dir, const std::string& samples, std::ofstream& summary)
{
    const auto x = readWav16Mono(samples + "/guitar-bends.wav");
    const auto track = readReference(samples + "/guitar-bends.f0.txt");
    std::ofstream file(dir + "/peak_guitar_bends.txt");
    for (const size_t frames : c_frames)
    {
        const auto hops = readNotes(x, frames);
        const BendFigures f = bendFigures(hops, track, frames);
        summary << "Bends, " << frames << " frames: reading against the pitch track, median / 95 % " << f.medianCents
                << " / " << f.highCents << " cent; held note within a semitone of it " << f.heldPercent
                << " %; note changes " << f.changes << "\n";
        if (frames == 10)
        {
            plotRecording(file, "bends, 10 frames: MIDI note (octave folded) over s", hops, track, false, 0.0, 12.0);
            plotRecording(file, "bends, continued", hops, track, false, 12.0, 23.5);
        }
    }
}

// What a MIDI output of the read note would send: a trial of the note tracker (NoteOn, NoteOff, octave, level).

/// The octave of the NoteOn: from the reader's note (window 0), or the lowest peak of the same name that is within
/// this many dB of the strongest.
constexpr std::array<float, 5> c_octaveWindows{0.f, 10.f, 20.f, 30.f, 40.f};

std::string octaveName(const float window)
{
    return window == 0.f ? std::string("reader") : "lowest_" + std::to_string(static_cast<int>(window)) + "_dB";
}

int noteToSend(const Shifter& shifter, const int held, const float window)
{
    if (window == 0.f)
    {
        return held;
    }
    const jp::PeakNoteReaderSettings defaults;
    const auto hzPerRadian = static_cast<float>(c_fs / (2.0 * c_pi));
    float strongest = 0.f;
    for (size_t i = 0; i < shifter.peakCount(); ++i)
    {
        const auto peak = shifter.peak(i);
        const float hz = peak.frequency * hzPerRadian;
        if (hz >= defaults.minHz && hz <= defaults.strongestMaxHz)
        {
            strongest = std::max(strongest, peak.power);
        }
    }
    float lowest = defaults.strongestMaxHz;
    int note = held;
    for (size_t i = 0; i < shifter.peakCount(); ++i)
    {
        const auto peak = shifter.peak(i);
        const float hz = peak.frequency * hzPerRadian;
        if (hz < defaults.minHz || hz >= lowest || peak.power < strongest * std::pow(10.f, -window / 10.f))
        {
            continue;
        }
        const double reading = 69.0 + 12.0 * std::log2(hz / 440.0);
        const double octaves = std::round((reading - held) / 12.0);
        if (std::abs(reading - held - 12.0 * octaves) <= 1.0)
        {
            lowest = hz;
            note = held + 12 * static_cast<int>(octaves);
        }
    }
    return note;
}

struct NoteOn
{
    double seconds;
    int note;
    double levelDb; ///< largest input sample of the last c_levelHops hops
    double off;     ///< seconds of the NoteOff
};

constexpr size_t c_levelHops{16};

/**
 * NoteOn after 5 readings in a row of one note, a new one when the reader's note changes, NoteOff after gapHops
 * hops without a reading.
 */
std::vector<NoteOn> trackNotes(const std::vector<float>& x, const size_t frames, const float window,
                               const size_t gapHops, const size_t confirm = 5)
{
    Shifter shifter(frames);
    jp::PeakNoteReaderSettings settings;
    settings.confirmHops = confirm;
    jp::PeakNoteReader reader(static_cast<float>(c_fs), settings);
    std::vector<NoteOn> out;
    std::array<float, c_levelHops> levels{};
    size_t hop = 0;
    float level = 0.f;
    int sounding = -1;
    int candidate = -1;
    int previousHeld = -1;
    size_t count = 0;
    size_t silent = 0;
    for (size_t n = 0; n < x.size(); ++n)
    {
        level = std::max(level, std::abs(x[n]));
        if (!shifter.push(x[n]))
        {
            continue;
        }
        shifter.analyseHop();
        const int held = reader.update(shifter);
        const float reading = reader.reading();
        levels[hop++ % c_levelHops] = level;
        level = 0.f;
        int send = -1;
        if (sounding >= 0)
        {
            silent = reading < 0.f ? silent + 1 : 0;
            if (silent >= gapHops)
            {
                sounding = -1;
                count = 0;
                out.back().off = static_cast<double>(n + 1) / c_fs;
            }
            else if (held != previousHeld && noteToSend(shifter, held, window) != sounding)
            {
                send = noteToSend(shifter, held, window);
            }
        }
        else if (reading >= 0.f)
        {
            const auto note = static_cast<int>(std::lround(reading));
            count = note == candidate && count > 0 ? count + 1 : 1;
            candidate = note;
            if (count >= confirm && held >= 0)
            {
                send = noteToSend(shifter, held, window);
                silent = 0;
            }
        }
        else
        {
            count = 0;
        }
        if (send >= 0)
        {
            if (sounding >= 0)
            {
                out.back().off = static_cast<double>(n + 1) / c_fs;
            }
            sounding = send;
            const double peak = *std::max_element(levels.begin(), levels.end());
            out.push_back(
                {static_cast<double>(n + 1) / c_fs, send, jp::test::toDb(peak), static_cast<double>(x.size()) / c_fs});
        }
        previousHeld = held;
    }
    return out;
}

/// Synthetic tones with a weak fundamental: the share of NoteOns in the right octave.
void writeMidiOctave(std::ofstream& file, std::ofstream& summary)
{
    for (const size_t frames : c_frames)
    {
        file << "@New plot: title=\"" << frames
             << " frames: NoteOn in the right octave in percent, harmonic 1 against 2 and 3 in dB; E2 to E4\" miny=0 "
                "maxy=105\n";
        for (const float window : c_octaveWindows)
        {
            file << "#" << octaveName(window) << "\n";
            for (int db = -40; db <= 10; db += 2)
            {
                const double gain = std::pow(10.0, db / 20.0);
                size_t right = 0;
                size_t all = 0;
                for (int note = 40; note <= 64; ++note)
                {
                    jp::Random random(static_cast<uint32_t>(note));
                    std::vector<float> x(12000, 0.f);
                    addTone(x, 0, x.size(), noteHz(note), {0.1 * gain, 0.1, 0.1}, random);
                    const auto notes = trackNotes(x, frames, window, 9);
                    ++all;
                    right += !notes.empty() && notes.back().note == note ? 1 : 0;
                }
                const double share = 100.0 * static_cast<double>(right) / static_cast<double>(all);
                file << db << " " << share << "\n";
                if (db == -30 || db == -10 || db == 0)
                {
                    summary << "MIDI octave, synthetic, " << frames << " frames, " << octaveName(window)
                            << ", harmonic 1 at " << db << " dB: " << share << " %\n";
                }
            }
        }
    }
}

/// The NoteOns of the recordings against their onsets: octave, note ends and levels.
void writeMidiGuitar(std::ofstream& file, const std::string& samples, const std::vector<Recording>& recordings,
                     std::ofstream& summary)
{
    std::string levelPlot = "@New plot: title=\"level at the NoteOn in dBFS over onset number\" miny=-50 maxy=0\n";
    std::string confirmPlot =
        "@New plot: title=\"NoteOns with a wrong name in percent over confirm hops (2.7 ms each)\" "
        "miny=0 maxy=60\n";
    for (const Recording& recording : recordings)
    {
        const auto x = readWav16Mono(recording.folder + "/" + recording.name + ".wav");
        const auto reference = readReference(samples + "/" + recording.name + ".notes.txt");
        const auto intervalOf = [&reference](const double t)
        {
            size_t i = 0;
            while (i + 1 < reference.size() && reference[i + 1].first <= t)
            {
                ++i;
            }
            return i;
        };
        summary << "MIDI " << recording.name << " (" << reference.size() << " onsets)\n";
        for (const size_t frames : c_frames)
        {
            for (const float window : c_octaveWindows)
            {
                const auto notes = trackNotes(x, frames, window, 9);
                std::vector<bool> found(reference.size(), false);
                size_t scored = 0;
                size_t octave = 0;
                size_t wrongName = 0;
                size_t wrongOctave = 0;
                std::string misses;
                for (const NoteOn& on : notes)
                {
                    const size_t i = intervalOf(on.seconds);
                    const int wanted = static_cast<int>(reference[i].second);
                    if ((on.note - wanted) % 12 != 0)
                    {
                        ++wrongName;
                        continue;
                    }
                    wrongOctave += on.note != wanted ? 1 : 0;
                    if (!found[i] && noteHz(wanted) >= 70.0)
                    {
                        found[i] = true;
                        ++scored;
                        octave += on.note == wanted ? 1 : 0;
                        if (on.note != wanted)
                        {
                            misses += " " + std::to_string(wanted) + ">" + std::to_string(on.note);
                        }
                    }
                }
                summary << "  " << frames << " frames, " << octaveName(window) << ": first NoteOn of a note in the "
                        << "right octave " << octave << "/" << scored << "; NoteOns " << notes.size() << ", wrong name "
                        << wrongName << ", right name in a wrong octave " << wrongOctave
                        << "; misses (wanted>sent):" << (misses.empty() ? " none" : misses) << "\n";
            }
        }
        for (const size_t gap : {4u, 9u, 19u, 38u, 75u})
        {
            const auto notes = trackNotes(x, 10, 30.f, gap);
            size_t repeats = 0;
            size_t repeatsSent = 0;
            size_t again = 0;
            std::vector<size_t> perInterval(reference.size(), 0);
            for (size_t n = 0; n < notes.size(); ++n)
            {
                const size_t i = intervalOf(notes[n].seconds);
                ++perInterval[i];
                again += n > 0 && intervalOf(notes[n - 1].seconds) == i && notes[n - 1].note == notes[n].note ? 1 : 0;
            }
            for (size_t i = 1; i < reference.size(); ++i)
            {
                if (reference[i].second == reference[i - 1].second)
                {
                    ++repeats;
                    repeatsSent += perInterval[i] > 0 ? 1 : 0;
                }
            }
            summary << "  note end after " << toMs(gap * c_hop) << " ms: NoteOns " << notes.size()
                    << "; same note sent again within one onset " << again << "; repeated notes sent " << repeatsSent
                    << "/" << repeats << "\n";
        }
        summary << "  confirm hops: NoteOns; wrong name (the note before / another; shorter than 50 / 100 ms); onsets "
                   "with their note sent / in the right octave; ms from onset, median / 95 %\n";
        for (const size_t confirm : {5u, 8u, 11u, 15u, 19u})
        {
            const auto notes = trackNotes(x, 10, 10.f, 9, confirm);
            std::vector<bool> found(reference.size(), false);
            std::vector<double> delays;
            size_t before = 0;
            size_t other = 0;
            size_t under50 = 0;
            size_t under100 = 0;
            size_t octave = 0;
            for (const NoteOn& on : notes)
            {
                const size_t i = intervalOf(on.seconds);
                if ((on.note - static_cast<int>(reference[i].second)) % 12 == 0)
                {
                    if (!found[i])
                    {
                        found[i] = true;
                        delays.push_back(1000.0 * (on.seconds - reference[i].first));
                        octave += on.note == static_cast<int>(reference[i].second) ? 1 : 0;
                    }
                    continue;
                }
                const bool old = i > 0 && (on.note - static_cast<int>(reference[i - 1].second)) % 12 == 0;
                before += old ? 1 : 0;
                other += old ? 0 : 1;
                under50 += on.off - on.seconds < 0.05 ? 1 : 0;
                under100 += on.off - on.seconds < 0.1 ? 1 : 0;
            }
            std::sort(delays.begin(), delays.end());
            summary << "  " << confirm << ": " << notes.size() << "; " << before + other << " (" << before << " / "
                    << other << "; " << under50 << " / " << under100 << "); " << delays.size() << "/"
                    << reference.size() << " / " << octave << "; " << delays[delays.size() / 2] << " / "
                    << delays[delays.size() * 95 / 100] << "\n";
        }
        confirmPlot += "#" + recording.name + "\n";
        for (size_t confirm = 3; confirm <= 21; ++confirm)
        {
            const auto notes = trackNotes(x, 10, 10.f, 9, confirm);
            const auto wrong = std::count_if(notes.begin(), notes.end(),
                                             [&](const NoteOn& on)
                                             {
                                                 const size_t i = intervalOf(on.seconds);
                                                 return (on.note - static_cast<int>(reference[i].second)) % 12 != 0;
                                             });
            confirmPlot += std::to_string(confirm) + " " +
                           std::to_string(100.0 * static_cast<double>(wrong) / static_cast<double>(notes.size())) +
                           "\n";
        }
        std::vector<double> levels;
        std::vector<double> under;
        levelPlot += "#" + recording.name + "\n";
        std::vector<bool> found(reference.size(), false);
        for (const NoteOn& on : trackNotes(x, 10, 30.f, 9))
        {
            const size_t i = intervalOf(on.seconds);
            if (found[i])
            {
                continue;
            }
            found[i] = true;
            float peak = 0.f;
            const auto from = static_cast<size_t>(reference[i].first * c_fs);
            for (size_t n = from; n < std::min(x.size(), from + 4800); ++n)
            {
                peak = std::max(peak, std::abs(x[n]));
            }
            levels.push_back(on.levelDb);
            under.push_back(jp::test::toDb(peak) - on.levelDb);
            levelPlot += std::to_string(i) + " " + std::to_string(on.levelDb) + "\n";
        }
        std::sort(levels.begin(), levels.end());
        std::sort(under.begin(), under.end());
        summary << "  level at NoteOn, min / median / max: " << levels.front() << " / " << levels[levels.size() / 2]
                << " / " << levels.back()
                << " dBFS; under the peak of the first 100 ms, median / 95 %: " << under[under.size() / 2] << " / "
                << under[under.size() * 95 / 100] << " dB\n";
    }
    file << confirmPlot << levelPlot;
    const auto bends = readWav16Mono(samples + "/guitar-bends.wav");
    for (const size_t gap : {9u, 38u})
    {
        summary << "MIDI bends, note end after " << toMs(gap * c_hop) << " ms: NoteOns "
                << trackNotes(bends, 10, 30.f, gap).size() << "\n";
    }
}

}

int main(const int argc, char** argv)
{
    if (argc < 4)
    {
        std::cerr << "usage: PeakPitchExplore <output directory> <samples> <Chronochroma samples>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(1);
    writeSpectrum(dir);
    writeError(dir, summary);
    writeWeakFundamental(dir, summary);
    writeNoise(dir, summary);
    writeNoteChange(dir);
    writeTiming(summary);
    const std::string samples{argv[2]};
    const std::string shared{argv[3]};
    writeGuitarNotes(dir, samples,
                     {{shared, "guitar-c-major-scale-c3-c5", 11.0},
                      {shared, "guitar-a-minor-pentatonic-palm-muted", 16.0},
                      {samples, "guitar-7-string-chromatic", 27.0}},
                     summary);
    writeGuitarBends(dir, samples, summary);
    writeWindowSweep(samples, shared, summary);
    std::ofstream midi(dir + "/peak_midi.txt");
    writeMidiOctave(midi, summary);
    writeMidiGuitar(midi, samples,
                    {{shared, "guitar-c-major-scale-c3-c5", 11.0},
                     {shared, "guitar-a-minor-pentatonic-palm-muted", 16.0},
                     {samples, "guitar-7-string-chromatic", 27.0}},
                    summary);
    return 0;
}
