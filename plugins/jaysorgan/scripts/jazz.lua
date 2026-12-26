-- Jazz: 88 8000 000 with a short percussion on the 3rd harmonic, a soft left hand and a round bass.
-- Colour: dark to bright, 0 82 6000 000, 50 88 8000 000, 100 88 8864 000
-- Shape: decay of the percussion, 50 fast (0.1 s), 100 slow (0.4 s)
-- Percussion: percussion on the 3rd harmonic, 0 off, 50 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

local dark = Organ.parse("82 6000 000")
local middle = Organ.parse("88 8000 000")
local bright = Organ.parse("88 8864 000")
Organ.set(Area.Lower, "00 8300 000")
local bass = Organ.set(Area.Pedal, "80 5000 000")
SetPercussion({harmonic = 19})

local knobs = {
    function(value) SetDrawbars(Area.Upper, Organ.around(dark, middle, bright, value)) end,
    function(value) SetPercussion({ms = 100 * 2 ^ ((value - 50) / 25)}) end,
    Organ.percussion,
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
