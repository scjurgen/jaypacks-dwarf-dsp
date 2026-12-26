-- Plain manual control: the drawbars of the upper and lower area in five groups. Pedal: 16' and 8'.
-- User 1: 16' and 5 1/3', 0 off to 100 full
-- User 2: 8'
-- User 3: 4' and 2 2/3'
-- User 4: 2' and 1 3/5'
-- User 5: 1'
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
