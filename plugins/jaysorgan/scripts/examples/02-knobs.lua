-- Knobs that do something
-- Colour moves the 4' drawbar, Click the key click. OnControl is not called at the start, so OnStart reads the knobs.
local function apply()
    SetDrawbars(Area.Upper, {d4 = GetUser1() * 8 / 100})
    SetClick({level = GetUser4() * 2})
end

function OnStart()
    apply()
end

function OnControl(knob, value)
    apply()
end
