-- Morph square: two knobs move between four sounds in the corners of a square, on both manuals.
-- User 1: from left (flute, brass) to right (clarinet, whistle)
-- User 2: from bottom (flute, clarinet) to top (brass, whistle)
-- User 3: key click, 50 as recorded, 0 none
-- User 4: level of the whole registration, 50 as it is, 0 off, 100 every sounding drawbar full
-- User 5: bass, 0 off to 100 full
import "organ"

local flute = Organ.parse("00 8400 000")
local clarinet = Organ.parse("00 8080 800")
local brass = Organ.parse("04 7878 600")
local whistle = Organ.parse("80 0008 008")
LinkManuals(true)
local bass = Organ.set(Area.Pedal, "80 6000 000")

local function morph()
    local x, y = GetUser1() / 100, GetUser2() / 100
    local bars = Organ.mix(Organ.mix(flute, clarinet, x), Organ.mix(brass, whistle, x), y)
    SetDrawbars(Area.Upper, Organ.level(bars, GetUser4()))
end

local knobs = {
    morph,
    morph,
    Organ.click,
    morph,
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
