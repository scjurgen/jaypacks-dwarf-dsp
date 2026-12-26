-- React to keys
-- A chord makes the sound softer: the more keys of the upper area are down, the less 4' and 2' there is.
local function sound(area, keys)
    if area == Area.Upper then
        local x = math.max(0, 7 - keys)
        SetDrawbars(Area.Upper, {d4 = x, d6 = x})
    end
end

function OnNoteOn(area, note, keys)
    sound(area, keys)
end

function OnNoteOff(area, note, keys)
    sound(area, keys)
end
