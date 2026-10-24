-- Interval: the carrier is the pitch of the note you play times a ratio, and every note starts the carrier at the same
-- phase (ResetPhase), so the attack repeats. Until a note is played the carrier follows A3 (220 Hz).
-- X: the ratio, eight zones from 0 to 100: 1/2, 1, 3/2, 2, 5/2, 3, 4, 5 (see below what each sounds like)
-- Y: shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100)
--
-- What the ratios sound like, measured on a harmonic tone of twelve partials of 1 / n (documentation/Dissanova/README.md):
-- the partials of the product lie at (n +- ratio) times the pitch f0 of the note.
--   1, 2, 3, 4, 5      every partial stays on the harmonic series of the note (100 % of the power on integer multiples of
--                      f0): the pitch stays. The line at f0 is 2.5 dB (ratio 1), 0 dB (2), 4.1 dB (3), 6.6 dB (4) and
--                      8.5 dB (5) below the strongest line: the higher the ratio, the weaker the line at f0 against the
--                      rest. Ratio 1 turns the first partial into DC.
--   1/2, 3/2, 5/2      every partial lies on an odd multiple of f0 / 2 (100 %) and there is no line at f0 at all: the
--                      lowest strong line is at f0 / 2: the spectrum is that of a note an octave lower with its odd harmonics
--                      only.
-- Any ratio in between (5/4, 7/4, 3.25 ...) puts the power on neither series (inharmonic): not offered here.
local move = { ms = 20, glide = 1 } -- a move of a knob takes 20 ms, whatever the tempo
local ratios = { 0.5, 1, 1.5, 2, 2.5, 3, 4, 5 }
local played = 220 -- Hz

local function ratio(x)
    return ratios[math.min(#ratios, math.floor(x / 100 * #ratios) + 1)]
end

function OnStart()
    SetShape(GetY(), move)
    SetFrequency(played * ratio(GetX()), move)
end

function OnControl(x, y)
    SetShape(y, move)
    SetFrequency(played * ratio(x), move)
end

function OnNewPitch(note, hz, pitch, periodicity, level)
    played = hz
    ResetPhase()
    SetFrequency(played * ratio(GetX()), { glide = 0 })
end
