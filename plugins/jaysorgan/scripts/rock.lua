-- Rock: 77 8600 000 with a hard click, for an overdriven amplifier behind it.
-- Colour: bite, brings in 2 2/3' and 2'; 0 none, 50 a little, 100 full
-- Shape: body, 16' and 5 1/3', 0 off, 50 as intended, 100 full
-- Percussion: percussion on the 2nd harmonic, 0 off, 50 a little, 100 6 dB more
-- Click: key click, 0 none, 50 twice the recorded one
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

Organ.set(Area.Upper, "77 8600 000")
LinkManuals(true)
SetClick({brightness = 5000})
SetPercussion({harmonic = 12, ms = 200})
local bass = Organ.set(Area.Pedal, "85 8000 000")

local knobs = {
    function(value) SetDrawbars(Area.Upper, {d5 = value * 0.08, d6 = value * 0.06}) end,
    function(value)
        local low = Organ.level({d1 = 7, d2 = 7}, value)
        SetDrawbars(Area.Upper, {d1 = low.d1, d2 = low.d2})
    end,
    function(value) Organ.percussion(value, 0.5) end,
    function(value) Organ.click(value, 200) end,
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
