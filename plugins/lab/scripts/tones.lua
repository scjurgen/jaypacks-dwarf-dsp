-- Tones: a sine on Out 1 and white noise on Out 2. X sets the frequency of the sine (50 Hz to 5 kHz, in equal
-- ratios), Y the level of both (-60 to 0 dB). CV 1 is the frequency as 0 to 10 V.
Sine("tone")
Noise("hiss")

ExpMap("pitch", { inMin = 0, inMax = 100, outMin = 50, outMax = 5000 })
Map("loudness", { inMin = 0, inMax = 100, outMin = -60, outMax = 0 })
ScaleOffset("xVolts", { scale = 0.1 })
Connect("x", "pitch")
Connect("y", "loudness")
Connect("x", "xVolts")

Connect("pitch", "tone.freq")
Connect("loudness", "tone.level")
Connect("loudness", "hiss.level")
Connect("tone", "out1")
Connect("hiss", "out2")
Connect("xVolts", "cv1")

Read(1, "tone", { what = Reading.Rms })
Read(2, "hiss", { what = Reading.Rms })
