-- Pentatonic Hop: on every step the carrier jumps to a random note of the minor pentatonic scale of A, over three
-- octaves (A2 to G5), and glides there. A ring modulator on a scale: the sidebands of a chord land on its notes.
-- X: glide in percent of the step, 1 to 100 (5 = a short glide, 100 = arrives as the step ends)
-- Y: shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100)
import "notes"

local move = { ms = 20, glide = 1 } -- a move of the Y knob takes 20 ms, whatever the tempo
local degrees = { 0, 3, 5, 7, 10 } -- minor pentatonic above the root
local lowest = 45 -- A2

local function randomNote()
    return lowest + 12 * math.random(0, 2) + degrees[math.random(#degrees)]
end

function OnStart()
    SetShape(GetY(), move)
end

function OnControl(x, y)
    SetShape(y, move)
end

function OnStep(step)
    SetFrequency(Notes.hz(randomNote()), { glide = math.max(0.01, GetX() / 100) })
end
