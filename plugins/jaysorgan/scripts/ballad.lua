-- Ballad: a soft 16' and 8' with a shimmer of high drawbars, no click.
-- Colour: shimmer, the drawbars from 1 1/3' up, 0 none to 100 full
-- Shape: warmth, 8' and 4', 0 none to 100 full
-- Percussion: percussion on the 3rd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 a trace, 100 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

Organ.set(Area.Upper, "80 0000 056")
SetPercussion({harmonic = 19})
Organ.set(Area.Lower, "00 7400 000")
local bass = Organ.set(Area.Pedal, "80 2000 000")

local knobs = {
    function(value) SetDrawbars(Area.Upper, {d7 = value * 0.07, d8 = value * 0.08}) end,
    function(value) SetDrawbars(Area.Upper, {d3 = value * 0.08, d4 = value * 0.04}) end,
    Organ.addedPercussion,
    function(value) Organ.click(value, 25) end,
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
