-- A ducking voltage from the input level
-- The louder In 1 is, the higher CV 1 (0 to 10 V): patch it into a plugin with a CV input to duck or to sweep it.
-- Change attack and release for how fast it follows, and the factor for how much.
Envelope("level", { attack = 5, release = 200 })
ScaleOffset("volts", { scale = 20 })
Clamp("limit", { min = 0, max = 10 })
Connect("in1", "level")
Connect("level", "volts")
Connect("volts", "limit")
Connect("limit", "cv1")
Connect("in1", "out1")
