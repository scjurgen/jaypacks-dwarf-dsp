-- Swell in: every phrase starts dark and opens up while keys of the upper area are held; it starts
-- again when all are up.
-- Colour: where it ends, 0 stays dark, 100 full organ
-- Shape: time to open, 0 0.2 s, 50 1.3 s, 100 8 s
-- Percussion: percussion on the 2nd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

local dark = Organ.parse("80 3000 000")
local open = Organ.parse("88 8888 808")
Organ.set(Area.Lower, "00 8400 000")
local bass = Organ.set(Area.Pedal, "80 6000 000")
local position = 0

local function sound()
    SetDrawbars(Area.Upper, Organ.mix(dark, open, position * GetUser1() / 100))
end

function OnNoteOn(area, note, keys)
    if area == Area.Upper and keys == 1 then
        position = 0
        sound()
        SetTimer(0, {ms = 20, repeating = true})
    end
end

function OnTimer(id)
    position = math.min(1, position + 0.02 / (0.2 * 40 ^ (GetUser2() / 100)))
    sound()
    if position == 1 then
        StopTimer(0)
    end
end

local knobs = {
    sound,
    function() end,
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
