-- Bell touch: pressure fades in drawbars at sevenths, ninths and tritones above the key, so a pressed key turns
-- to metal.
-- User 1: metal, how much pressure brings in, 0 none to 100 full
-- User 2: air, how much Y brings in of the high octave, 0 none to 100 full
-- User 3: strike, a percussion on every key at the same odd distance, 0 none
-- User 4: body at rest, 16' and 4' beside the 8', 0 none to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

SetHarmonics(Area.Upper, {d1 = -12, d2 = 11, d3 = 0, d4 = 12, d5 = 18, d6 = 26, d7 = 34, d8 = 36})
SetPercussion({harmonic = 34, ms = 700, everyKey = true})
SetClick({level = 30})
SetDrawbars(Area.Upper, {d2 = 0, d3 = 8, d5 = 0, d6 = 0, d7 = 0, d8 = 0})
LinkManuals(true)
local bass = Organ.set(Area.Pedal, "80 4000 000")

local knobs = {
    function(value)
        local x = value / 100
        SetPressure(Area.Upper, {d2 = 5 * x, d5 = 7 * x, d6 = 7 * x, d7 = 6 * x})
    end,
    function(value) SetSlide(Area.Upper, {d8 = value * 0.08}) end,
    function(value) SetPercussion({on = value > 0, level = -8 + (value - 50) * 0.24}) end,
    function(value) SetDrawbars(Area.Upper, {d1 = value * 0.06, d4 = value * 0.05}) end,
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
