-- Four corners: pressure and Y move every key between four sounds: flute at rest, reed with pressure, whistle with Y,
-- all with both.
-- Colour: reed, how much pressure brings in, 0 none to 100 full
-- Shape: whistle, how much Y brings in, 0 none to 100 full
-- Percussion: percussion on the 3rd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

LinkManuals(true)
SetPercussion({harmonic = 19})
SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 8, d4 = 3, d5 = 0, d6 = 1.5, d7 = 0, d8 = 0})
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
