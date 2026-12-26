-- Odd intervals: drawbars on distances no organ has, fourths, sevenths and ninths, for glass and bell sounds.
-- Colour: fourths and sevenths, 0 none to 100 full
-- Shape: glass, the high ninth and eleventh, 0 none to 100 full
-- Percussion: strike, two octaves and a major seventh up, on every key; 0 none, 50 as intended, 100 6 dB more
-- Click: key click, 0 none, 50 soft
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

SetHarmonics(Area.Upper, {d1 = -12, d2 = 5, d3 = 0, d4 = 10, d5 = 17, d6 = 26, d7 = 30, d8 = 35})
SetDrawbars(Area.Upper, {d1 = 3, d2 = 0, d3 = 8, d4 = 0, d5 = 0, d6 = 0, d7 = 0, d8 = 0})
SetPercussion({harmonic = 35, ms = 500, everyKey = true})
Organ.set(Area.Lower, "06 7000 000")
local bass = Organ.set(Area.Pedal, "80 4000 000")

local knobs = {
    function(value) SetDrawbars(Area.Upper, {d2 = value * 0.05, d4 = value * 0.08, d5 = value * 0.06}) end,
    function(value) SetDrawbars(Area.Upper, {d6 = value * 0.08, d7 = value * 0.07, d8 = value * 0.05}) end,
    function(value) Organ.percussion(value, -6) end,
    function(value) Organ.click(value, 40) end,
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
