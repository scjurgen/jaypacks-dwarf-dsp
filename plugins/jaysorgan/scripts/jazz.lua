-- Jazz: 88 8000 000 with a short percussion on the 3rd harmonic, a soft left hand and a round bass.
-- User 1: level of the percussion, 0 off, 50 as on the instrument, 100 6 dB more
-- User 2: its decay, 50 fast (0.1 s), 100 slow (0.4 s)
-- User 3: key click, 50 as recorded, 0 none
-- User 4: left hand, 0 off to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

Organ.set(Area.Upper, "88 8000 000")
local lower = Organ.set(Area.Lower, "00 8300 000")
local bass = Organ.set(Area.Pedal, "80 5000 000")
SetPercussion({harmonic = 19})

local knobs = {
    function(value) SetPercussion({on = value > 0, level = 5.5 + (value - 50) * 0.12}) end,
    function(value) SetPercussion({ms = 100 * 2 ^ ((value - 50) / 25)}) end,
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
