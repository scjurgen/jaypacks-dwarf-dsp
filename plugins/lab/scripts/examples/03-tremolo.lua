-- Tremolo from an oscillator
-- In 1 is multiplied by an Lfo that swings between 0 and 1. X sets the rate from 0 to 10 Hz. Try wave = Wave.Square
-- for a chopper.
Lfo("swing", { amplitude = 0.5, offset = 0.5, wave = Wave.Triangle })
ScaleOffset("hz", { scale = 0.1 })
Multiply("tremolo")
Connect("x", "hz")
Connect("hz", "swing.rate")
Connect("in1", "tremolo.a")
Connect("swing", "tremolo.b")
Connect("tremolo", "out1")
