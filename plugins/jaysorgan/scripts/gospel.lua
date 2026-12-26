-- Gospel: from 80 0000 008 up to the full organ with one knob.
-- User 1: build-up, 0 whistle and rumble, 50 88 8000 008, 100 everything
-- User 2: the 1' on top, 50 follows the build-up, 0 none, 100 full
-- User 3: key click, 50 as recorded, 0 none
-- User 4: left hand, 0 off to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

local quiet = Organ.parse("80 0000 008")
local middle = Organ.parse("88 8000 008")
local full = Organ.parse("88 8888 808")
local lower = Organ.set(Area.Lower, "00 8654 000")
local bass = Organ.set(Area.Pedal, "80 8000 000")

local function build()
    local x = GetUser1() / 50
    local bars = x <= 1 and Organ.mix(quiet, middle, x) or Organ.mix(middle, full, x - 1)
    local top = GetUser2()
    bars.d8 = Organ.level({d8 = bars.d8}, top).d8
    SetDrawbars(Area.Upper, bars)
end

local knobs = {
    build,
    build,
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
