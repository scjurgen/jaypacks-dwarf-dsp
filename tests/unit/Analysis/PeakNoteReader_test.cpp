#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Analysis/PeakNoteReader.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Spectral/PhaseVocoderPitchShifter.h"
#include "tests/unit/TestHelpers.h"

namespace
{

constexpr float c_sampleRate{48000.f};
constexpr int c_none{jp::PeakNoteReader::c_none};

/// Peaks given in Hz and dBFS amplitude.
struct Peaks
{
    struct Entry
    {
        double hz;
        double db;
    };
    std::vector<Entry> entries;

    [[nodiscard]] size_t peakCount() const
    {
        return entries.size();
    }
    [[nodiscard]] jp::SpectralPeak peak(const size_t i) const
    {
        return {static_cast<float>(2.0 * jp::test::c_pi * entries[i].hz / c_sampleRate),
                static_cast<float>(std::pow(10.0, entries[i].db / 10.0))};
    }
};

Peaks one(const double note, const double db = -12.0)
{
    return {{{440.0 * std::exp2((note - 69.0) / 12.0), db}}};
}

/// The held note after `hops` frames of the same peaks.
int feed(jp::PeakNoteReader& reader, const Peaks& peaks, const size_t hops = 5)
{
    int note = reader.note();
    for (size_t i = 0; i < hops; ++i)
    {
        note = reader.update(peaks);
    }
    return note;
}

/// The note read from a steady tone through the shifter's analysis; amplitudes[h] is harmonic h + 1.
int readTone(const size_t frames, const double note, const std::vector<double>& amplitudes, const float noise = 0.f)
{
    jp::PhaseVocoderPitchShifter<1> shifter(frames);
    jp::PeakNoteReader reader(c_sampleRate);
    jp::Random random(5);
    const double hz = 440.0 * std::exp2((note - 69.0) / 12.0);
    for (size_t n = 0; n < 24000; ++n)
    {
        double x = noise * random.gaussian();
        for (size_t h = 0; h < amplitudes.size(); ++h)
        {
            x += amplitudes[h] * std::sin(2.0 * jp::test::c_pi * hz * static_cast<double>((h + 1) * n) / c_sampleRate +
                                          static_cast<double>(h));
        }
        if (shifter.push(static_cast<float>(x)))
        {
            shifter.analyseHop();
            reader.update(shifter);
        }
    }
    return reader.note();
}

TEST(PeakNoteReader, TakesANoteAfterTheConfirmingHops)
{
    jp::PeakNoteReader reader(c_sampleRate);
    EXPECT_EQ(feed(reader, one(57), 4), c_none);
    EXPECT_EQ(feed(reader, one(57), 1), 57);
    EXPECT_EQ(feed(reader, one(60), 4), 57);
    EXPECT_EQ(feed(reader, one(60), 1), 60);
}

TEST(PeakNoteReader, AnInterruptedCandidateStartsAgain)
{
    jp::PeakNoteReader reader(c_sampleRate);
    feed(reader, one(57));
    feed(reader, one(60), 4);
    feed(reader, one(62), 1);
    EXPECT_EQ(feed(reader, one(60), 4), 57);
    feed(reader, one(57), 1);
    EXPECT_EQ(feed(reader, one(60), 4), 57);
}

TEST(PeakNoteReader, HoldsWithin65Cent)
{
    jp::PeakNoteReader reader(c_sampleRate);
    feed(reader, one(57));
    EXPECT_EQ(feed(reader, one(57.6), 20), 57);
    EXPECT_EQ(feed(reader, one(57.7), 5), 58);
    EXPECT_EQ(feed(reader, one(57.4), 20), 58);
    EXPECT_EQ(feed(reader, one(57.3), 5), 57);
}

TEST(PeakNoteReader, HoldsTheNoteInSilenceAndOutOfRange)
{
    jp::PeakNoteReader reader(c_sampleRate);
    feed(reader, one(57));
    EXPECT_EQ(feed(reader, Peaks{}, 20), 57);
    EXPECT_EQ(feed(reader, one(64, -51.0), 20), 57);
    EXPECT_LT(reader.reading(), 0.f);
    EXPECT_EQ(feed(reader, one(96), 20), 57); // 2093 Hz
    EXPECT_EQ(feed(reader, Peaks{{{50.0, -6.0}}}, 20), 57);
    EXPECT_EQ(feed(reader, one(64, -49.0)), 64);
    reader.reset();
    EXPECT_EQ(reader.note(), c_none);
}

TEST(PeakNoteReader, ReadsTheLowestPeakWithin10Db)
{
    jp::PeakNoteReader reader(c_sampleRate);
    // a weak fundamental still counts, a weaker one does not; hum below the range never does
    EXPECT_EQ(feed(reader, Peaks{{{50.0, -6.0}, {110.0, -21.0}, {330.0, -12.0}}}), 45);
    reader.reset();
    EXPECT_EQ(feed(reader, Peaks{{{110.0, -23.0}, {330.0, -12.0}}}), 64);
}

TEST(PeakNoteReader, PrefersAStrongerPeakAnOctaveUp)
{
    jp::PeakNoteReader reader(c_sampleRate);
    feed(reader, Peaks{{{90.0, -20.0}, {165.0, -12.0}, {247.0, -12.0}}});
    EXPECT_EQ(reader.note(), 52); // the 2nd harmonic of E2, not the pulled fundamental
    reader.reset();
    feed(reader, Peaks{{{110.0, -12.0}, {220.0, -18.0}}});
    EXPECT_EQ(reader.note(), 45);
}

TEST(PeakNoteReader, ReadsSineAndHarmonicTonesThroughTheAnalysis)
{
    for (const size_t frames : {8u, 10u})
    {
        for (int note = 45; note <= 84; ++note)
        {
            EXPECT_EQ(readTone(frames, note, {0.3}), note) << frames;
            EXPECT_EQ(readTone(frames, note, {0.2, 0.1, 0.067, 0.05}), note) << frames;
        }
    }
    for (int note = 40; note < 45; ++note)
    {
        EXPECT_EQ(readTone(10, note, {0.2, 0.1, 0.067, 0.05}), note);
    }
}

TEST(PeakNoteReader, AMissingFundamentalGivesTheSameName)
{
    for (const int note : {45, 52, 57, 64})
    {
        EXPECT_EQ(readTone(10, note, {0.0, 0.2, 0.1}) % 12, note % 12) << note;
    }
}

TEST(PeakNoteReader, NoiseAloneUnderTheGateReadsNothing)
{
    EXPECT_EQ(readTone(10, 57, {0.0}, 1e-3f), c_none);
    EXPECT_EQ(readTone(10, 57, {0.2}, 0.05f), 57);
}

}
