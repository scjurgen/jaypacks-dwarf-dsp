-- Organ: registrations as text, and what the scripts do with them.
-- import "organ"
--
--   Organ.parse(text)            "88 8000 008" (nine digits as on an organ, spaces are ignored) as positions, a table
--                                { d1 = 8, ... d8 = 8 } for SetDrawbars, and as second result the distances for
--                                SetHarmonics. There are eight drawbars: the 7th digit (1 3/5') and the 8th (1 1/3')
--                                share drawbar 7, the larger one gets it.
--   Organ.set(area, text)        parses the text and sets both; returns the positions
--   Organ.level(bars, knob)      the positions louder or softer: knob 50 as they are, 0 off, 100 all sounding ones full
--   Organ.mix(a, b, x)           between two sets of positions, x from 0 (a) to 1 (b)
--   Organ.around(a, b, c, knob)  from a (knob 0) over b (50) to c (100)
--   Organ.percussion(knob, level)  percussion of the upper area: 0 off, 50 at level (dB, 5.5 as on the instrument
--                                if left out), 100 6 dB more
--   Organ.addedPercussion(knob)  for sounds without percussion: off up to 50, 75 as on the instrument, 100 6 dB more
--   Organ.click(knob, level)     key click: 50 at level (percent, 100 as recorded from an organ if left out), 0 none,
--                                100 four times (12 dB more)
--   Organ.brightness(knob)       brightness of the click: 50 is 3200 Hz, 25 on the knob is an octave
--   Organ.bass(bars, knob)       the pedal with these positions at this level

Organ = {}

local names = {"d1", "d2", "d3", "d4", "d5", "d6", "d7", "d8"}
Organ.names = names

function Organ.parse(text)
    local digits = {}
    for digit in string.gmatch(text, "%d") do
        digits[#digits + 1] = math.min(tonumber(digit), 8)
    end
    for i = #digits + 1, 9 do
        digits[i] = 0
    end
    local bars = {}
    for i = 1, 6 do
        bars[names[i]] = digits[i]
    end
    bars.d7 = math.max(digits[7], digits[8])
    bars.d8 = digits[9]
    local distances = {d1 = -12, d2 = 7, d3 = 0, d4 = 12, d5 = 19, d6 = 24, d7 = 28, d8 = 36}
    if digits[8] > digits[7] then
        distances.d7 = 31
    end
    return bars, distances
end

function Organ.set(area, text)
    local bars, distances = Organ.parse(text)
    SetHarmonics(area, distances)
    SetDrawbars(area, bars)
    return bars
end

function Organ.level(bars, knob)
    local result = {}
    for _, name in ipairs(names) do
        local at = bars[name] or 0
        if knob <= 50 then
            result[name] = at * knob / 50
        elseif at > 0 then
            result[name] = at + (8 - at) * (knob - 50) / 50
        else
            result[name] = 0
        end
    end
    return result
end

function Organ.mix(a, b, x)
    local result = {}
    for _, name in ipairs(names) do
        result[name] = (a[name] or 0) * (1 - x) + (b[name] or 0) * x
    end
    return result
end

function Organ.around(a, b, c, knob)
    if knob <= 50 then
        return Organ.mix(a, b, knob / 50)
    end
    return Organ.mix(b, c, knob / 50 - 1)
end

function Organ.percussion(knob, level)
    if knob <= 0 then
        SetPercussion({on = false})
    else
        SetPercussion({on = true, level = (level or 5.5) + 20 * math.log(knob / 50, 10)})
    end
end

function Organ.addedPercussion(knob)
    Organ.percussion(2 * (knob - 50))
end

function Organ.click(knob, level)
    SetClick({level = (level or 100) * (knob / 50) ^ 2})
end

function Organ.brightness(knob)
    SetClick({brightness = 3200 * 2 ^ ((knob - 50) / 25)})
end

function Organ.bass(bars, knob)
    SetDrawbars(Area.Pedal, Organ.level(bars, knob))
end
