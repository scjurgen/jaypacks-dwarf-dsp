-- Rock: 77 8600 000 with a hard click, for an overdriven amplifier behind it.
-- User 1: bite, brings in 2 2/3' and 2'; 0 none, 50 a little, 100 full
-- User 2: body, 16' and 5 1/3', 0 off to 100 full
-- User 3: key click, 50 twice the recorded one, 0 none
-- User 4: percussion on the 2nd harmonic, up to 25 off, then louder
-- User 5: bass, 0 off to 100 full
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
    function(value) SetClick({level = 200 * (value / 50) ^ 2}) end,
    function(value) SetPercussion({on = value > 25, level = 5.5 + (value - 75) * 0.2}) end,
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
