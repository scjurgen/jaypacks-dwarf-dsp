-- Slow drift: the drawbars of the upper area wander on their own, each at its own pace, never the same twice.
-- User 1: speed, 0 stands still, 50 about 12 s per round, 100 about 3 s
-- User 2: depth, 0 none, 100 the full way of the drawbars
-- User 3: colour the drift moves around, 0 dark, 100 bright
-- User 4: left hand, 0 off to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

local dark = Organ.parse("88 8300 000")
local bright = Organ.parse("40 8788 707")
local lower = Organ.set(Area.Lower, "00 8400 000")
local bass = Organ.set(Area.Pedal, "80 6000 000")

-- one phase and one pace per drawbar; no two paces have a simple ratio
local phase = {0.0, 0.31, 0.72, 0.13, 0.55, 0.89, 0.42, 0.64}
local pace = {0.61, 0.83, 0.47, 1.0, 1.21, 1.37, 1.53, 1.71}
local c_stepSeconds = 0.03

local function sound()
    local center = Organ.mix(dark, bright, GetUser3() / 100)
    local depth = GetUser2() * 0.08 / 2
    local bars = {}
    for i, name in ipairs(Organ.names) do
        bars[name] = math.max(0, math.min(8, center[name] + depth * math.sin(2 * math.pi * phase[i])))
    end
    SetDrawbars(Area.Upper, bars)
end

function OnTimer(id)
    local knob = GetUser1()
    if knob > 0 then
        local rounds = 4 ^ ((knob - 50) / 50) / 12
        for i = 1, 8 do
            phase[i] = (phase[i] + rounds * pace[i] * c_stepSeconds) % 1
        end
        sound()
    end
end

SetTimer(0, {ms = c_stepSeconds * 1000, repeating = true})

local knobs = {
    sound,
    sound,
    sound,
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
