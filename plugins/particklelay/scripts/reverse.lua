-- Reverse: phrases of what you played, read backwards, with a slow swell in and a short fade out. A particle starts
-- at the newest sound and runs back through the last stretch of the line; some run at half or double speed.
-- X: the length of a phrase, 0 to 100 (0 = 0.25 s, 100 = 4 s, logarithmic)
-- Y: how many particles play forward instead, 0 to 100 (0 = all reversed)
local rates = { -1, -1, -1, -0.5, -2 }

function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local length = 0.25 * 16 ^ (x / 100)
    local stagger = cycle == 0 and math.random() * length or 0
    if math.random() * 100 < y then
        SetTap(tap, {
            distance = length,
            rate = 1,
            life = length,
            fadeIn = 0.3,
            fadeOut = 0.3,
            pan = math.random() * 2 - 1,
            wait = stagger,
        })
    else
        SetTap(tap, {
            distance = 0.05,
            rate = rates[math.random(#rates)],
            life = length,
            fadeIn = 0.45,
            fadeOut = 0.1,
            pan = math.random() * 2 - 1,
            panEnd = math.random() * 2 - 1,
            wait = stagger,
        })
    end
end
