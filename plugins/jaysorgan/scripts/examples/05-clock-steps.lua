-- Steps in time
-- Every eighth note the next drawbar comes out. The clock follows the tempo of the board.
local names = {"d4", "d5", "d6", "d7", "d8"}

function OnTick(tick)
    if tick % Ticks.Eighth == 0 then
        local step = tick // Ticks.Eighth % #names + 1
        local bars = {}
        for i, name in ipairs(names) do
            bars[name] = i == step and 7 or 0
        end
        SetDrawbars(Area.Upper, bars)
    end
end
