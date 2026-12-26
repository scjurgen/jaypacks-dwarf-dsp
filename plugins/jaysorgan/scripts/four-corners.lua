-- Four corners: pressure and Y move every key between four sounds: flute at rest, reed with pressure, whistle with Y,
-- all with both.
-- User 1: reed, how much pressure brings in, 0 none to 100 full
-- User 2: whistle, how much Y brings in, 0 none to 100 full
-- User 3: key click, 50 as recorded, 0 none
-- User 4: flute at rest, 0 thin (8' alone), 100 with 4' and 2'
-- User 5: bass, 0 off to 100 full
import "organ"

LinkManuals(true)
local bass = Organ.set(Area.Pedal, "80 6000 000")

local knobs = {
    function(value)
        local x = value / 100
        SetPressure(Area.Upper, {d2 = 5 * x, d4 = 4 * x, d5 = 8 * x, d7 = 7 * x})
    end,
    function(value)
        local x = value / 100
        SetSlide(Area.Upper, {d1 = 6 * x, d3 = -5 * x, d6 = 5 * x, d8 = 8 * x})
    end,
    Organ.click,
    function(value)
        SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 8, d4 = value * 0.06, d5 = 0, d6 = value * 0.03, d7 = 0, d8 = 0})
    end,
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
