-- Plain manual control: the drawbars of the upper and lower area in five groups. Pedal: 16' and 8'.
-- The one script in which the names of the knobs do not count.
-- Colour: 16' and 5 1/3', 0 off to 100 full
-- Shape: 8'
-- Percussion: 4' and 2 2/3'
-- Click: 2' and 1 3/5'
-- Bass: 1'
LinkManuals(true)
SetDrawbars(Area.Pedal, {d1 = 8, d3 = 5})

local groups = {{"d1", "d2"}, {"d3"}, {"d4", "d5"}, {"d6", "d7"}, {"d8"}}

local function move(knob, value)
    local bars = {}
    for _, name in ipairs(groups[knob]) do
        bars[name] = value * 8 / 100
    end
    SetDrawbars(Area.Upper, bars)
end

function OnStart()
    for knob, value in ipairs({GetUser1(), GetUser2(), GetUser3(), GetUser4(), GetUser5()}) do
        move(knob, value)
    end
end

function OnControl(knob, value)
    move(knob, value)
end
