-- Morph A-B: one knob fades between two registrations, a hollow one and a bright one, on both manuals.
-- User 1: morph, 0 hollow (80 8080 000), 100 bright (00 8888 808)
-- User 2: 16' on top of both, 0 none, 50 as the registrations have it, 100 full
-- User 3: key click, 50 as recorded, 0 none
-- User 4: percussion on the 3rd harmonic, up to 50 off, then louder
-- User 5: bass, 0 off to 100 full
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
    Organ.click,
    function(value) SetPercussion({on = value > 50, level = 5.5 + (value - 75) * 0.24}) end,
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
