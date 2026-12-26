-- Swell in: every phrase starts dark and opens up while keys of the upper area are held; it starts
-- again when all are up.
-- User 1: time to open, 0 0.2 s, 50 1.3 s, 100 8 s
-- User 2: where it ends, 0 stays dark, 100 full organ
-- User 3: key click, 50 as recorded, 0 none
-- User 4: left hand, 0 off to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

local dark = Organ.parse("80 3000 000")
local open = Organ.parse("88 8888 808")
local lower = Organ.set(Area.Lower, "00 8400 000")
local bass = Organ.set(Area.Pedal, "80 6000 000")
local position = 0

local function sound()
    SetDrawbars(Area.Upper, Organ.mix(dark, open, position * GetUser2() / 100))
end

function OnNoteOn(area, note, keys)
    if area == Area.Upper and keys == 1 then
        position = 0
        sound()
        SetTimer(0, {ms = 20, repeating = true})
    end
end

function OnTimer(id)
    position = math.min(1, position + 0.02 / (0.2 * 40 ^ (GetUser1() / 100)))
    sound()
    if position == 1 then
        StopTimer(0)
    end
end

local knobs = {
    function() end,
    sound,
    Organ.click,
    function(value) SetDrawbars(Area.Lower, Organ.level(lower, value)) end,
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
