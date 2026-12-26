-- Full organ: every drawbar out on both manuals, each at 6 steps while the knobs are in the middle.
-- Colour: balance, 0 low (16' and 5 1/3'), 50 all alike, 100 high (2 2/3' to 1')
-- Shape: middle, 8' and 4', 0 none to 100 full
-- Percussion: percussion on the 2nd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

LinkManuals(true)
local bass = Organ.set(Area.Pedal, "88 8800 000")

-- 50 on the knob is 6 steps, 100 is 8
local function steps(value)
    return value <= 50 and value * 6 / 50 or 6 + (value - 50) / 25
end

local knobs = {
    function(value)
        local low, high = steps(100 - value), steps(value)
        SetDrawbars(Area.Upper, {d1 = low, d2 = low, d5 = high, d6 = high, d7 = high, d8 = high})
    end,
    function(value) SetDrawbars(Area.Upper, {d3 = steps(value), d4 = steps(value)}) end,
    Organ.addedPercussion,
    Organ.click,
    function(value) Organ.bass(bass, value) end,
}

function OnStart()
    for knob, value in ipairs({GetUser1(), GetUser2(), GetUser3(), GetUser4(), GetUser5()}) do
        knobs[knob](value)
    end
end

function OnControl(knob, value)
    knobs[knob](value)
end
