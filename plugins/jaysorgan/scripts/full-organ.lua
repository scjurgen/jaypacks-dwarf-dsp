-- Full organ: every drawbar out on both manuals, in groups. 50 is 6 steps, 100 is 8.
-- User 1: low, 16' and 5 1/3'
-- User 2: middle, 8' and 4'
-- User 3: high, 2 2/3' to 1'
-- User 4: key click, 50 as recorded, 0 none
-- User 5: bass, 0 off to 100 full
import "organ"

LinkManuals(true)
local bass = Organ.set(Area.Pedal, "88 8800 000")

local function group(names)
    return function(value)
        local at = value <= 50 and value * 6 / 50 or 6 + (value - 50) / 25
        local bars = {}
        for _, name in ipairs(names) do
            bars[name] = at
        end
        SetDrawbars(Area.Upper, bars)
    end
end

local knobs = {
    group({"d1", "d2"}),
    group({"d3", "d4"}),
    group({"d5", "d6", "d7", "d8"}),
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
