-- Ballad: a soft 16' and 8' with a shimmer of high drawbars, no click.
-- User 1: shimmer, the drawbars from 1 1/3' up, 0 none to 100 full
-- User 2: warmth, 8' and 4', 0 none to 100 full
-- User 3: key click, 0 none, 50 a trace, 100 as recorded
-- User 4: left hand, 0 off to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

Organ.set(Area.Upper, "80 0000 056")
local lower = Organ.set(Area.Lower, "00 7400 000")
local bass = Organ.set(Area.Pedal, "80 2000 000")

local knobs = {
    function(value) SetDrawbars(Area.Upper, {d7 = value * 0.07, d8 = value * 0.08}) end,
    function(value) SetDrawbars(Area.Upper, {d3 = value * 0.08, d4 = value * 0.04}) end,
    function(value) SetClick({level = 100 * (value / 100) ^ 2}) end,
    function(value) SetDrawbars(Area.Lower, Organ.level(lower, value)) end,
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
