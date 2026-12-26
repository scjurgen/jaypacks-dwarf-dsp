-- Morph AB: one knob fades between two registrations, a hollow one and a bright one, on both manuals.
-- Colour: morph, 0 hollow (80 8080 000), 100 bright (00 8888 808)
-- Shape: 16' on top of both, 0 none, 50 as the registrations have it, 100 full
-- Percussion: percussion on the 3rd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

local a = Organ.parse("80 8080 000")
local b = Organ.parse("00 8888 808")
LinkManuals(true)
SetPercussion({harmonic = 19})
local bass = Organ.set(Area.Pedal, "80 6000 000")

local function morph()
    local bars = Organ.mix(a, b, GetUser1() / 100)
    local low = GetUser2()
    bars.d1 = low <= 50 and bars.d1 * low / 50 or bars.d1 + (8 - bars.d1) * (low - 50) / 50
    SetDrawbars(Area.Upper, bars)
end

local knobs = {
    morph,
    morph,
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
