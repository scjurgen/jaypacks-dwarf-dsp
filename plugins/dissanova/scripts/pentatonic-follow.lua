-- Pentatonic Follow: the carrier steps through the pentatonic degrees above the note you played (0, 3, 5, 7, 10 and 12
-- semitones, one per step, then again), so the sidebands stay in the key of the player. Until a note is played it
-- follows A3 (the fallback of notes.lua).
-- X: glide in percent of the step, 1 to 100 (70 is a flowing line)
-- Y: shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100)
import "notes"

local move = { ms = 20, glide = 1 } -- a move of the Y knob takes 20 ms, whatever the tempo
local degrees = { 0, 3, 5, 7, 10, 12 }

function OnStart()
    SetShape(GetY(), move)
end

function OnControl(x, y)
    SetShape(y, move)
end

function OnNewPitch(note, hz, pitch, periodicity, level)
    Notes.remember(note)
end

function OnStep(step)
    local root = Notes.last(1) or Notes.fallback[1]
    SetFrequency(Notes.hz(root + degrees[step % #degrees + 1]), { glide = math.max(0.01, GetX() / 100) })
end
