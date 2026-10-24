-- Noise Breath: every note you play starts as a burst of noise that settles into a tone: the carrier is a sine at the
-- pitch of the note and its shape falls from noise (Noise family) to the sine. The ring modulator speaks, then sings.
-- X: settle time, 50 ms to 3 s on a logarithmic scale (about 50 is 390 ms)
-- Y: how much noise the note starts with, 0 to 100 (0 = no breath, 50 = pink noise, 100 = white noise)
local function settleMs(x)
    return 50 * 60 ^ (x / 100)
end

function OnStart()
    SetFamily(Family.Noise)
    SetShape(0, { glide = 0 })
end

function OnNewPitch(note, hz, pitch, periodicity, level)
    SetFrequency(hz, { glide = 0 })
    SetShape(GetY(), { glide = 0 })
    SetShape(0, { ms = settleMs(GetX()), glide = 1 })
end
