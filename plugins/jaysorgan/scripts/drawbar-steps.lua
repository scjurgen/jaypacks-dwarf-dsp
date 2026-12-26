-- Drawbar steps: a pattern moves the drawbars of the upper area in time with the board's tempo while chords are held.
-- User 1: pattern, four of them from left to right
-- User 2: length of a step, 1/4, 1/8, 1/8 triplet, 1/16 from left to right
-- User 3: depth, 0 no movement, 100 the full pattern
-- User 4: left hand, 0 off to 100 full
-- User 5: bass, 0 off to 100 full
import "organ"

local base = Organ.parse("80 8000 000")
local lower = Organ.set(Area.Lower, "00 8400 000")
local bass = Organ.set(Area.Pedal, "80 6000 000")

local patterns = {
    {"80 8000 000", "80 8800 000", "80 8080 000", "80 8008 000",
     "80 8000 800", "80 8008 000", "80 8080 000", "80 8800 000"},
    {"88 8000 000", "00 0008 008", "80 8000 000", "00 0080 800"},
    {"80 8888 808", "80 2000 000", "80 5000 000", "80 8880 000",
     "80 2000 000", "80 8888 000", "80 3000 000", "80 5500 000"},
    {"00 8000 000", "80 0000 000", "00 0800 000", "00 0008 000", "00 0000 008"},
}
for _, pattern in ipairs(patterns) do
    for i, text in ipairs(pattern) do
        pattern[i] = Organ.parse(text)
    end
end
local lengths = {Ticks.Quarter, Ticks.Eighth, Ticks.EighthTriplet, Ticks.Sixteenth}
local step = 0

local function choice(list, value)
    return list[math.min(#list, math.floor(value * #list / 100) + 1)]
end

local function sound()
    local pattern = choice(patterns, GetUser1())
    SetDrawbars(Area.Upper, Organ.mix(base, pattern[step % #pattern + 1], GetUser3() / 100))
end

function OnTick(tick)
    if tick % choice(lengths, GetUser2()) == 0 then
        step = step + 1
        sound()
    end
end

local knobs = {
    sound,
    function() end,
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
