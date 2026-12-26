-- Y colour: the mod wheel, CC 74 or the Y of an MPE finger moves each key from hollow (odd
-- harmonics) to bright (octaves).
-- Pressure adds some 16'.
-- Colour: how far Y goes, 0 not at all, 100 all the way
-- Shape: hollow sound, level of 2 2/3' and 1 3/5' at rest, 0 none to 100 full
-- Percussion: percussion on the 2nd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

LinkManuals(true)
SetPressure(Area.Upper, {d1 = 4})
local bass = Organ.set(Area.Pedal, "80 6000 000")

local function sound()
    local way = GetUser1() / 100
    local hollow = GetUser2() * 0.08
    SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 8, d4 = 0, d5 = hollow, d6 = 0, d7 = hollow * 0.8, d8 = 0})
    SetSlide(Area.Upper, {d4 = 8 * way, d5 = -hollow * way, d6 = 7 * way, d7 = -hollow * 0.8 * way, d8 = 6 * way})
end

local knobs = {
    sound,
    sound,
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
