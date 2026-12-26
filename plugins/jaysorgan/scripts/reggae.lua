-- Reggae: the bubble, 80 0000 008 on both manuals: heavy at the bottom, a thin top, nothing between.
-- Colour: balance, 50 both drawbars full, to the left without the 1', to the right without the 16'
-- Shape: body, up to 50 none, then 8' and 4' come in
-- Percussion: percussion on the 2nd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

Organ.set(Area.Upper, "80 0000 008")
LinkManuals(true)
SetPercussion({harmonic = 12, ms = 100})
local bass = Organ.set(Area.Pedal, "80 5000 000")

local knobs = {
    function(value)
        SetDrawbars(Area.Upper, {d1 = math.min(8, (100 - value) * 0.16), d8 = math.min(8, value * 0.16)})
    end,
    function(value)
        local x = math.max(0, value - 50) / 50
        SetDrawbars(Area.Upper, {d3 = 8 * x, d4 = 5 * x})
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
