-- A step sequence on the clock
-- Every quarter note OnTick sets the next voltage on CV 1 from the table. Change the steps, or Ticks.Quarter for
-- another length; Tempo is the board's tempo.
local steps = { 0, 3, 7, 10 }
Constant("step")
Connect("step", "cv1")
function OnTick(tick)
    if tick % Ticks.Quarter == 0 then
        local index = tick // Ticks.Quarter % #steps + 1
        Set("step", "value", steps[index])
    end
end
