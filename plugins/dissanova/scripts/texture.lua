-- Texture: every step moves to the next family of the carrier (Odd, Full, Pulse, Noise) and to a random note of the
-- minor pentatonic scale of A: the family changes crossfade in 15 ms, the notes glide, and the sound turns from smooth
-- to buzzing to hissing and round again.
-- X: glide of the note in percent of the step, 1 to 100 (the family always crossfades in 15 ms)
-- Y: shape of the carrier in the family of the step, 0 to 100 (the second anchor at 50, the third at 100)
import "notes"

local move = { ms = 20, glide = 1 } -- a move of the Y knob takes 20 ms, whatever the tempo
local families = { Family.Odd, Family.Full, Family.Pulse, Family.Noise }
local degrees = { 0, 3, 5, 7, 10 }

function OnStart()
    SetShape(GetY(), move)
end

function OnControl(x, y)
    SetShape(y, move)
end

function OnStep(step)
    SetFamily(families[step % #families + 1])
    SetFrequency(Notes.hz(45 + 12 * math.random(0, 2) + degrees[math.random(#degrees)]),
        { glide = math.max(0.01, GetX() / 100) })
end
