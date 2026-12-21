-- Chaos: a logistic map z = r z (1 - z) decides everything for each particle (distance, rate, pan); the particles are
-- grains of a few milliseconds, so the result is a noisy texture that follows the input's loudness.
-- X: the chaos parameter r, 0 to 100 (0 = r 2.9, a steady value; 100 = r 4, full chaos)
-- Y: the grain length, 0 to 100 (0 = 5 ms, 100 = 60 ms, logarithmic)
local z = 0.37

local function nextValue(r)
    z = r * z * (1 - z)
    return z
end

function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local r = 2.9 + 1.1 * x / 100
    local grain = 0.005 * 12 ^ (y / 100)
    local a = nextValue(r)
    local b = nextValue(r)
    local c = nextValue(r)
    SetTap(tap, {
        distance = 0.02 + a * 1.5,
        rate = (b * 2 - 1) * 3,
        life = grain * (0.5 + c),
        fadeIn = 0.5,
        fadeOut = 0.5,
        pan = c * 2 - 1,
        level = 0.7 + 0.3 * a,
    })
end
