// Charts of Jays Horsekick for documentation/JaysHorsekick (plugins/jayshorsekick, dsp/Sequencing/BarClock.h,
// dsp/Sampler/): where the clicks fall against theory, which accents a bar has, how they follow a transport that
// behaves like mod-host's, the takes at other sample rates and before and after they were prepared. For the timing the
// pedal plays takes of one sample each, so a click is exactly one sample of the output and its value is its level.
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as first argument; the
// second argument is the plugin's folder (for its takes), the third the folder of the original recordings, which are
// not in the repository: without it their chart is not written.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "dsp/Sequencing/Meter.h"
#include "plugins/jayshorsekick/JaysHorsekickPedal.h"

namespace
{
constexpr double c_fs{48000.0};
constexpr float c_impulse{0.5f};
const std::vector<std::string> c_codes{"bd", "sd", "hhsoft", "wood"};
const std::vector<std::string> c_names{"Bass drum", "Snare", "Soft hi-hat", "Wood block"};

double toDb(const double x)
{
    return 20.0 * std::log10(std::max(std::abs(x), 1e-12));
}

void put(std::ofstream& out, const uint32_t value, const int bytes)
{
    for (int i = 0; i < bytes; ++i)
    {
        out.put(static_cast<char>(value >> (8 * i)));
    }
}

/// A bundle folder whose takes are one sample of c_impulse.
std::string impulseBundle(const std::string& dir)
{
    const std::string bundle = dir + "/impulses";
    std::filesystem::create_directories(bundle + "/samples");
    for (const std::string& code : c_codes)
    {
        for (int take = 1; take <= 4; ++take)
        {
            std::ofstream out(bundle + "/samples/" + code + "_" + std::to_string(take) + ".wav", std::ios::binary);
            out << "RIFF";
            put(out, 38, 4);
            out << "WAVEfmt ";
            put(out, 16, 4);
            put(out, 1, 2);
            put(out, 1, 2);
            put(out, 48000, 4);
            put(out, 96000, 4);
            put(out, 2, 2);
            put(out, 16, 2);
            out << "data";
            put(out, 2, 4);
            put(out, static_cast<uint32_t>(c_impulse * 32768.0f), 2);
        }
    }
    return bundle;
}

/// The samples of a WAV file as peak of both channels: 16 bit integer or 32 bit float, as the originals are.
struct Sound
{
    double rate{0.0};
    std::vector<float> peak;
};

Sound readAny(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Sound sound;
    uint16_t channels = 0;
    uint16_t bits = 0;
    for (size_t i = 12; i + 8 <= data.size();)
    {
        uint32_t size = 0;
        std::memcpy(&size, &data[i + 4], 4);
        if (std::strncmp(&data[i], "fmt ", 4) == 0)
        {
            uint32_t rate = 0;
            std::memcpy(&channels, &data[i + 10], 2);
            std::memcpy(&rate, &data[i + 12], 4);
            std::memcpy(&bits, &data[i + 22], 2);
            sound.rate = rate;
        }
        else if (std::strncmp(&data[i], "data", 4) == 0 && channels > 0 && (bits == 16 || bits == 32))
        {
            const size_t width = bits / 8;
            const size_t frames = std::min<size_t>(size, data.size() - i - 8) / (width * channels);
            for (size_t f = 0; f < frames; ++f)
            {
                float peak = 0.0f;
                for (size_t c = 0; c < channels; ++c)
                {
                    const char* at = &data[i + 8 + width * (f * channels + c)];
                    float value = 0.0f;
                    if (bits == 32)
                    {
                        std::memcpy(&value, at, 4);
                    }
                    else
                    {
                        int16_t sample = 0;
                        std::memcpy(&sample, at, 2);
                        value = static_cast<float>(sample) / 32768.0f;
                    }
                    peak = std::max(peak, std::abs(value));
                }
                sound.peak.push_back(peak);
            }
        }
        i += 8 + size + (size & 1u);
    }
    return sound;
}

struct Click
{
    size_t frame;
    float value;
};

struct Player
{
    jp::JaysHorsekickPedal pedal;
    size_t frame{0};
    std::vector<float> left;
    std::vector<float> right;

    Player(const std::string& bundle, const double rate)
    {
        pedal.setBundlePath(bundle.c_str());
        pedal.setSampleRate(static_cast<float>(rate));
        pedal.reset();
    }

    bool sounding{false};

    /// count samples; the first one after silence starts a click.
    void run(const size_t count, std::vector<Click>& clicks)
    {
        left.resize(count);
        right.resize(count);
        float* out[]{left.data(), right.data()};
        pedal.process(nullptr, out, count);
        for (size_t i = 0; i < count; ++i, ++frame)
        {
            if (left[i] != 0.0f && !sounding)
            {
                clicks.push_back({frame, left[i]});
            }
            sounding = left[i] != 0.0f;
        }
    }
};

char letter(const float value)
{
    const double db = toDb(value / c_impulse);
    return db > -3.0 ? 'S' : db > -9.0 ? 'M' : 'w';
}

/// How late the clicks of a free run are, in samples: the most of 60 s.
double worstLateness(const std::string& bundle, const double rate, const size_t rhythm, const double bpm)
{
    Player player(bundle, rate);
    player.pedal.setSource(1.0f);
    player.pedal.setRhythm(static_cast<float>(rhythm));
    player.pedal.setTempo(static_cast<float>(bpm));
    player.pedal.setRun(1.0f);
    std::vector<Click> clicks;
    for (size_t block = 0; block < static_cast<size_t>(60.0 * rate) / 4096; ++block)
    {
        player.run(4096, clicks);
    }
    const double spacing = 60.0 * rate / (bpm * jp::meterAt(rhythm).clicksPerBeat);
    double worst = 0.0;
    for (size_t k = 0; k < clicks.size(); ++k)
    {
        const double late = static_cast<double>(clicks[k].frame) - static_cast<double>(k) * spacing;
        if (late < -0.01 || late >= 1.0)
        {
            std::cerr << "click " << k << " at " << bpm << " bpm is " << late << " samples late\n";
        }
        worst = std::max(worst, late);
    }
    return worst;
}

void writeTiming(const std::string& dir, const std::string& bundle, std::ofstream& summary)
{
    std::ofstream out(dir + "/jh_timing.txt");
    out << "@New plot: title=\"Running free: the latest click of 60 s against its ideal time (48 kHz)\" "
           "labelx=\"tempo (bpm)\" labely=\"samples late\" miny=0 maxy=1.1\n";
    for (const size_t rhythm : {size_t{2}, size_t{14}})
    {
        out << "#" << jp::meterAt(rhythm).label << "\n";
        double worst = 0.0;
        for (int bpm = 40; bpm <= 300; ++bpm)
        {
            const double late = worstLateness(bundle, c_fs, rhythm, bpm);
            worst = std::max(worst, late);
            out << bpm << " " << late << "\n";
        }
        summary << "free running " << jp::meterAt(rhythm).label << ", 40 to 300 bpm at 48 kHz: at most " << worst
                << " samples late\n";
    }
    for (const double rate : {44100.0, 96000.0})
    {
        double worst = 0.0;
        for (const double bpm : {40.0, 97.0, 120.0, 137.0, 300.0})
        {
            worst = std::max(worst, worstLateness(bundle, rate, 2, bpm));
        }
        summary << "free running 4/4 at " << rate << " Hz: at most " << worst << " samples late\n";
    }
}

/// A stem per click from the floor of the chart.
void stem(std::ofstream& out, const double time, const double level, const double floor)
{
    out << time << " " << floor << "\n" << time << " " << level << "\n" << time << " " << floor << "\n";
}

void writeAccents(const std::string& dir, const std::string& bundle, std::ofstream& summary)
{
    std::ofstream out(dir + "/jh_accents.txt");
    for (size_t rhythm = 0; rhythm < jp::c_meterCount; ++rhythm)
    {
        const jp::Meter& meter = jp::meterAt(rhythm);
        Player player(bundle, c_fs);
        player.pedal.setSource(1.0f);
        player.pedal.setRhythm(static_cast<float>(rhythm));
        player.pedal.setRun(1.0f);
        std::vector<Click> clicks;
        const size_t spacing = 24000 / meter.clicksPerBeat;
        const size_t bar = spacing * jp::clicksPerBar(meter);
        player.run(bar, clicks);
        std::string pattern;
        for (const Click& click : clicks)
        {
            pattern += letter(click.value);
        }
        summary << "accents " << meter.label << ": " << pattern << "\n";
        const std::string label = meter.label;
        if (label != "4/4" && label != "3+2/4" && label != "6/8" && label != "4+4+3/8")
        {
            continue;
        }
        out << "@New plot: title=\"" << label
            << " at 120 bpm: one bar\" labelx=\"time (s)\" "
               "labely=\"level (dB)\" miny=-18 maxy=3\n#"
            << label << "\n";
        for (const Click& click : clicks)
        {
            stem(out, static_cast<double>(click.frame) / c_fs, toDb(click.value / c_impulse), -18.0);
        }
    }
}

/// The board as mod-host runs it: positions in every block while it rolls; a new tempo computes the beat position anew
/// from the frame count and loses the fraction of the beat.
struct Board
{
    double bpm{120.0};
    bool rolling{false};
    size_t frame{0};
    double beats{0.0};

    void start()
    {
        rolling = true;
        frame = 0;
        beats = 0.0;
    }

    void setTempo(const double tempo)
    {
        bpm = tempo;
        beats = std::floor(static_cast<double>(frame) * bpm / (60.0 * c_fs));
    }

    void send(jp::JaysHorsekickPedal& pedal, const size_t block, std::vector<size_t>* beatSamples, const size_t at)
    {
        jp::TransportPosition position;
        position.speed = rolling ? 1.0f : 0.0f;
        if (rolling)
        {
            const double bar = std::floor(beats / 4.0);
            position.bar = static_cast<int64_t>(bar);
            position.barBeat = static_cast<double>(static_cast<float>(beats - 4.0 * bar));
            position.beatsPerBar = 4.0f;
            position.beatsPerMinute = static_cast<float>(bpm);
        }
        pedal.transport(position);
        if (rolling)
        {
            const double increment = bpm / (60.0 * c_fs);
            if (beatSamples != nullptr)
            {
                for (size_t i = 0; i < block; ++i)
                {
                    const double now = beats + static_cast<double>(i) * increment;
                    if (now - std::floor(now + 1e-9) < increment - 1e-9)
                    {
                        beatSamples->push_back(at + i);
                    }
                }
            }
            beats += static_cast<double>(block) * increment;
            frame += block;
        }
    }
};

void writeTransport(const std::string& dir, const std::string& bundle, std::ofstream& summary)
{
    constexpr size_t block{128};
    Player player(bundle, c_fs);
    Board board;
    std::vector<Click> clicks;
    std::vector<size_t> beats;
    std::vector<std::pair<double, double>> rolling;
    std::vector<std::pair<double, double>> run;
    const auto at = [](const double seconds) { return static_cast<size_t>(seconds * c_fs) / block; };
    bool on = true;
    player.pedal.setRun(1.0f);
    for (size_t b = 0; b < at(12.0); ++b)
    {
        if (b == at(0.6) || b == at(7.0))
        {
            board.start();
        }
        if (b == at(3.2))
        {
            board.setTempo(150.0);
        }
        if (b == at(5.6))
        {
            board.rolling = false;
        }
        if (b == at(8.5) || b == at(10.45))
        {
            on = !on;
            player.pedal.setRun(on ? 1.0f : 0.0f);
        }
        const double time = static_cast<double>(b * block) / c_fs;
        rolling.emplace_back(time, board.rolling ? 4.0 : -30.0);
        run.emplace_back(time, on ? 7.0 : -30.0);
        board.send(player.pedal, block, &beats, b * block);
        player.run(block, clicks);
    }
    std::ofstream out(dir + "/jh_transport.txt");
    out << "@New plot: title=\"Armed, started at 0.6 s, 120 to 150 bpm at 3.2 s, stopped 5.6 to 7 s, Stop 8.5 s, Start "
           "10.45 s\" labelx=\"time (s)\" labely=\"level (dB)\" miny=-30 maxy=9\n";
    out << "#click\n";
    for (const Click& click : clicks)
    {
        stem(out, static_cast<double>(click.frame) / c_fs, toDb(click.value / c_impulse), -30.0);
    }
    out << "#board beat\n";
    for (const size_t beat : beats)
    {
        stem(out, static_cast<double>(beat) / c_fs, -22.0, -30.0);
    }
    out << "#transport rolls\n";
    for (const auto& [time, value] : rolling)
    {
        out << time << " " << value << "\n";
    }
    out << "#Start on\n";
    for (const auto& [time, value] : run)
    {
        out << time << " " << value << "\n";
    }
    summary << "scenario clicks (s):";
    for (const Click& click : clicks)
    {
        summary << " " << static_cast<double>(click.frame) / c_fs << letter(click.value);
    }
    summary << "\n";
}

void writeLock(const std::string& bundle, std::ofstream& summary)
{
    for (const size_t block : {size_t{16}, size_t{128}, size_t{1024}})
    {
        double worst = 0.0;
        size_t count = 0;
        size_t expected = 0;
        for (const double bpm : {40.0, 97.0, 120.0, 137.3, 300.0})
        {
            Player player(bundle, c_fs);
            player.pedal.setRun(1.0f);
            Board board;
            board.bpm = bpm;
            board.start();
            std::vector<Click> clicks;
            const size_t blocks = static_cast<size_t>(120.0 * c_fs) / block;
            for (size_t b = 0; b < blocks; ++b)
            {
                board.send(player.pedal, block, nullptr, b * block);
                player.run(block, clicks);
            }
            const double spacing = 60.0 * c_fs / bpm;
            count += clicks.size();
            expected += static_cast<size_t>(std::ceil(static_cast<double>(blocks * block) / spacing - 1e-6));
            for (size_t k = 0; k < clicks.size(); ++k)
            {
                worst =
                    std::max(worst, std::abs(static_cast<double>(clicks[k].frame) - static_cast<double>(k) * spacing));
            }
        }
        summary << "on the board, blocks of " << block << ", 40 to 300 bpm, 120 s each: " << count << " of " << expected
                << " clicks, at most " << worst << " samples from the board's beat\n";
    }
}

void writeRates(const std::string& dir, const std::string& folder, std::ofstream& summary)
{
    std::ofstream out(dir + "/jh_rates.txt");
    out << "@New plot: title=\"Wood block, take 1: the first 4 ms at three sample rates\" labelx=\"time (ms)\" "
           "labely=\"sample\"\n";
    for (const double rate : {44100.0, 48000.0, 96000.0})
    {
        Player player(folder, rate);
        player.pedal.setSource(1.0f);
        player.pedal.setTempo(40.0f);
        player.pedal.setRun(1.0f);
        std::vector<Click> clicks;
        player.run(static_cast<size_t>(rate), clicks);
        out << "#" << rate / 1000.0 << " kHz\n";
        for (size_t i = 0; i < static_cast<size_t>(0.004 * rate); ++i)
        {
            out << 1000.0 * static_cast<double>(i) / rate << " " << player.left[i] << "\n";
        }
        size_t last = 0;
        for (size_t i = 0; i < player.left.size(); ++i)
        {
            last = player.left[i] != 0.0f ? i : last;
        }
        summary << "wood take 1 at " << rate << " Hz sounds for " << 1000.0 * static_cast<double>(last + 1) / rate
                << " ms\n";
    }
}

/// Peak per 5 ms in dB, as one line of a chart.
void envelope(std::ofstream& out, const Sound& sound)
{
    const auto window = static_cast<size_t>(0.005 * sound.rate);
    for (size_t at = 0; at < sound.peak.size(); at += window)
    {
        const auto end = sound.peak.begin() + static_cast<std::ptrdiff_t>(std::min(at + window, sound.peak.size()));
        const float peak = *std::max_element(sound.peak.begin() + static_cast<std::ptrdiff_t>(at), end);
        out << 1000.0 * static_cast<double>(at) / sound.rate << " " << std::max(toDb(peak), -80.0) << "\n";
    }
}

void writeEnvelopes(const std::string& dir, const std::string& folder, const std::string& originals,
                    std::ofstream& summary)
{
    std::ofstream out(dir + "/jh_takes.txt");
    for (size_t i = 0; i < c_codes.size(); ++i)
    {
        const Sound prepared = readAny(folder + "/samples/" + c_codes[i] + "_1.wav");
        const Sound original = readAny(originals + "/" + c_codes[i] + "_1.wav");
        if (original.peak.empty() || prepared.peak.empty())
        {
            std::cerr << "no originals in " << originals << ": jh_takes is not written\n";
            out.close();
            std::filesystem::remove(dir + "/jh_takes.txt");
            return;
        }
        out << "@New plot: title=\"" << c_names[i] << ", take 1\" labelx=\"time (ms)\" "
            << "labely=\"peak per 5 ms (dB)\" miny=-80 maxy=0\n#recording\n";
        envelope(out, original);
        out << "#prepared\n";
        envelope(out, prepared);
        const auto peakOf = [](const Sound& sound) { return *std::max_element(sound.peak.begin(), sound.peak.end()); };
        summary << c_names[i] << " take 1: recording " << 1000.0 * original.peak.size() / original.rate << " ms, "
                << toDb(peakOf(original)) << " dB peak; prepared " << 1000.0 * prepared.peak.size() / prepared.rate
                << " ms, " << toDb(peakOf(prepared)) << " dB peak\n";
    }
}
}

int main(int argc, char** argv)
{
    if (argc < 4)
    {
        std::cerr << "usage: JaysHorsekickExplore OUTDIR PLUGINDIR ORIGINALSDIR\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    summary.precision(4);
    const std::string impulses = impulseBundle(dir);
    writeTiming(dir, impulses, summary);
    writeAccents(dir, impulses, summary);
    writeTransport(dir, impulses, summary);
    writeLock(impulses, summary);
    writeRates(dir, argv[2], summary);
    writeEnvelopes(dir, argv[2], argv[3], summary);
    return 0;
}
