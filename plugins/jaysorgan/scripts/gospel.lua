-- Gospel: from 80 0000 008 up to the full organ with one knob.
-- Colour: build-up, 0 whistle and rumble, 50 88 8000 008, 100 everything
-- Shape: the 1' on top, 0 none, 50 follows the build-up, 100 full
-- Percussion: percussion on the 2nd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

local quiet = Organ.parse("80 0000 008")
local middle = Organ.parse("88 8000 008")
local full = Organ.parse("88 8888 808")
Organ.set(Area.Lower, "00 8654 000")
local bass = Organ.set(Area.Pedal, "80 8000 000")

local function build()
    local bars = Organ.around(quiet, middle, full, GetUser1())
    bars.d8 = Organ.level({d8 = bars.d8}, GetUser2()).d8
    SetDrawbars(Area.Upper, bars)
end

local knobs = {
    build,
    build,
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
