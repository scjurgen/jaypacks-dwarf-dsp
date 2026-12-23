-- Play a note with a voltage
-- A square oscillator is the gate, a slow ramp the pitch: one note per second, climbing. The notes leave on MIDI
-- out. Change rate for the speed and the points for the melody.
Lfo("clock", { rate = 1, wave = Wave.Square, amplitude = 5, offset = 5 })
Timeline("melody", { loop = true })
Point("melody", 0, 0)
Point("melody", 8000, 2)
CvNote("player", { channel = 1, velocity = 90 })
Connect("melody", "player.pitch")
Connect("clock", "player.gate")
