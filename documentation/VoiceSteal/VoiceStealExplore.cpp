// How a stolen voice ends, for documentation/VoiceSteal (dsp/Synthesizer/StealFade.h with MorphexsynthVoice): a low
// bass note (the oscillators, envelopes and filter of the factory patch Warm Bass) is taken over by another note.
// 1. The output around the steal: with the voice triggered while it sounds (its filter is cleared and its gain jumps,
//    the state before StealFade), and with the old note fading out in a StealFade while the voice starts from zero.
// 2. The spectrum of the old note alone when it ends at once, or with fades of 128, 256 and 512 samples.
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Synthesizer/MorphexsynthVoice.h"
#include "dsp/Synthesizer/StealFade.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr size_t c_block{16};
constexpr size_t c_before{24000}; // the old note has settled
constexpr size_t c_after{9600};
constexpr int c_oldNote{40};
constexpr int c_newNote{52};

using Voice = jp::MorphexsynthVoice;

Voice makeVoice()
{
    static const jp::WaveTableBank bank{jp::BasicWave::Triangle, jp::BasicWave::SharkFin, jp::BasicWave::Saw,
                                        jp::BasicWave::Square, jp::BasicWave::White};
    static const jp::WaveShaperTableStore shaper;
    Voice voice(c_fs, bank, shaper, 1);
    voice.setWaveForm(0, 3);
    voice.setLevelOscillator(0, 0.7f);
    voice.setWaveForm(1, 2);
    voice.setLevelOscillator(1, 0.6f);
    voice.setPitchFactor(1, 0.5f);
    voice.setWaveForm(2, 0);
    voice.setLevelOscillator(2, 0.35f);
    voice.setPitchFactor(2, 0.25f);
    voice.setEnvelopeAttack(2.0f);
    voice.setEnvelopeDecay(40.0f);
    voice.setEnvelopeSustainLevel(0.85f);
    voice.setEnvelopeRelease(120.0f);
    voice.setEnvelopeAttackFilter(1.0f);
    voice.setEnvelopeDecayFilter(90.0f);
    voice.setEnvelopeSustainLevelFilter(0.2f);
    voice.setEnvelopeReleaseFilter(150.0f);
    voice.setContourF(2.6f);
    voice.setCutoff(46.0f);
    voice.setResonance(0.35f);
    return voice;
}

/// Appends numSamples (whole blocks) of the voice, and of the fade if there is one.
template <typename Fade>
void render(Voice& voice, Fade* fade, std::vector<float>& out, const size_t numSamples)
{
    for (size_t done = 0; done < numSamples; done += c_block)
    {
        std::array<float, c_block> left{};
        std::array<float, c_block> right{};
        voice.processBlock(left.data(), right.data(), c_block);
        if (fade != nullptr)
        {
            fade->play(left.data(), right.data());
        }
        out.insert(out.end(), left.begin(), left.end());
    }
}

enum class End
{
    Goes, // the old note goes on
    Cut,
    Fade
};

/// The old note, from c_before on ended in the given way, without a new note.
template <size_t FadeSamples>
std::vector<float> oldNote(const End end)
{
    auto voice = makeVoice();
    jp::StealFade<c_block, FadeSamples> fade;
    std::vector<float> out;
    voice.triggerVoice(c_oldNote, 110, c_oldNote);
    render(voice, &fade, out, c_before);
    if (end == End::Goes)
    {
        render(voice, &fade, out, c_after);
        return out;
    }
    if (end == End::Fade)
    {
        fade.add([&voice](float* left, float* right) { voice.processBlock(left, right, c_block); });
    }
    voice.silence();
    render(voice, &fade, out, c_after);
    return out;
}

/// The old note taken over by the new one.
std::vector<float> steal(const bool withFade)
{
    auto voice = makeVoice();
    jp::StealFade<c_block, 256> fade;
    std::vector<float> out;
    voice.triggerVoice(c_oldNote, 110, c_oldNote);
    render(voice, &fade, out, c_before);
    if (withFade)
    {
        fade.add([&voice](float* left, float* right) { voice.processBlock(left, right, c_block); });
        voice.silence();
    }
    voice.triggerVoice(c_newNote, 60, c_oldNote);
    render(voice, &fade, out, c_after);
    return out;
}

/// Level of one frequency in dB (a full-scale sine is 0) in a Hann window of 8192 samples around the steal.
double level(const std::vector<float>& x, const double frequency)
{
    constexpr size_t length = 8192;
    std::complex<double> sum = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        const double window = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / length);
        const double phase = 2.0 * M_PI * frequency / c_fs * static_cast<double>(i);
        sum += window * static_cast<double>(x[c_before - length / 2 + i]) * std::polar(1.0, -phase);
    }
    return 20.0 * std::log10(std::max(std::abs(sum) * 4.0 / length, 1.0e-9));
}

float largestStep(const std::vector<float>& x, const size_t from, const size_t to)
{
    float largest = 0.0f;
    for (size_t i = from; i < to; ++i)
    {
        largest = std::max(largest, std::abs(x[i] - x[i - 1]));
    }
    return largest;
}

void writeWaveform(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/vs_waveform.txt");
    out << "@New plot: title=\"A low bass note is stolen at 0 ms\" labelx=\"time (ms)\" labely=\"output\"\n";
    const std::array<std::pair<const char*, std::vector<float>>, 3> curves{
        {{"the old note goes on", oldNote<256>(End::Goes)},
         {"voice triggered while it sounds", steal(false)},
         {"fade of 256 samples, voice from zero", steal(true)}}};
    for (const auto& [name, x] : curves)
    {
        out << "#" << name << "\n";
        for (size_t i = c_before - 480; i < c_before + 960; ++i)
        {
            out << (static_cast<double>(i) - static_cast<double>(c_before)) / 48.0 << " " << x[i] << "\n";
        }
        summary << name << ": largest step from one sample to the next in the 10 ms before the steal "
                << largestStep(x, c_before - 480, c_before) << ", in the first ms after it "
                << largestStep(x, c_before, c_before + 48) << "\n";
    }
}

void writeSpectrum(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/vs_length.txt");
    out << "@New plot: title=\"The end of the old note alone\" labelx=\"frequency (Hz)\" labely=\"level (dB)\"\n";
    const std::array<std::pair<const char*, std::vector<float>>, 5> curves{{{"cut at once", oldNote<256>(End::Cut)},
                                                                            {"128 samples", oldNote<128>(End::Fade)},
                                                                            {"256 samples", oldNote<256>(End::Fade)},
                                                                            {"512 samples", oldNote<512>(End::Fade)},
                                                                            {"goes on", oldNote<256>(End::Goes)}}};
    for (const auto& [name, x] : curves)
    {
        out << "#" << name << "\n";
        for (double f = 20.0; f < 20000.0; f *= 1.03)
        {
            out << f << " " << level(x, f) << "\n";
        }
        summary << name << ":";
        for (const double from : {300.0, 1000.0, 3000.0})
        {
            double highest = -200.0;
            for (double f = from; f < 20000.0; f *= 1.01)
            {
                highest = std::max(highest, level(x, f));
            }
            summary << "  highest level from " << from << " Hz up " << highest << " dB";
        }
        summary << "\n";
    }
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: VoiceStealExplore DIRECTORY\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    writeWaveform(dir, summary);
    writeSpectrum(dir, summary);
    return 0;
}
