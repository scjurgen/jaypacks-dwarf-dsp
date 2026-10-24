-- Classic: a free ring modulator. The carrier does what the knobs say; no steps, no notes, no clock.
-- X: carrier frequency, 20 Hz to 5 kHz on a logarithmic scale (about 56 is 440 Hz)
-- Y: shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100)
local move = { ms = 20, glide = 1 } -- a move of the knob takes 20 ms, whatever the tempo

local function apply(x, y)
    SetFrequency(20 * 250 ^ (x / 100), move)
    SetShape(y, move)
end

function OnStart()
    apply(GetX(), GetY())
end

function OnControl(x, y)
    apply(x, y)
end
