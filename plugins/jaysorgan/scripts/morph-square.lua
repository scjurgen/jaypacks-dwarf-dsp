-- Morph square: two knobs move between four sounds in the corners of a square, on both manuals.
-- Colour: from left (flute, brass) to right (clarinet, whistle)
-- Shape: from bottom (flute, clarinet) to top (brass, whistle)
-- Percussion: percussion on the 3rd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

local flute = Organ.parse("00 8400 000")
local clarinet = Organ.parse("00 8080 800")
local brass = Organ.parse("04 7878 600")
local whistle = Organ.parse("80 0008 008")
LinkManuals(true)
SetPercussion({harmonic = 19})
local bass = Organ.set(Area.Pedal, "80 6000 000")

local function morph()
    local x, y = GetUser1() / 100, GetUser2() / 100
    local bars = Organ.mix(Organ.mix(flute, clarinet, x), Organ.mix(brass, whistle, x), y)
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
