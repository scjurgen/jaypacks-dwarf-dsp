-- Morph between two sounds
-- User 1 blends the positions of a and b. Keep the distances of both equal: only positions glide.
import "organ"

local a = Organ.parse("80 0000 008")
local b = Organ.parse("88 8888 000")
LinkManuals(true)

local function morph()
    SetDrawbars(Area.Upper, Organ.mix(a, b, GetUser1() / 100))
end

function OnStart()
    morph()
end

function OnControl(knob, value)
    morph()
end
