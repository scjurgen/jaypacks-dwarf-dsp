-- Spread: all taps start on the same distance (one tight echo); with every cycle the distances drift apart, up to a
-- maximum, then come back together, and again. Left and right take turns by tap.
-- X: how fast it breathes, 0 to 100 (0 = a round trip of 32 cycles, 100 = 4 cycles)
-- Y: the widest spread, 0 to 100 (0 = 0.05 s, 100 = 3 s, logarithmic)
local base = 0.25

function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local period = 32 - 28 * x / 100
    local widest = 0.05 * 60 ^ (y / 100)
    local open = 0.5 - 0.5 * math.cos(2 * math.pi * cycle / period)
    local count = math.max(GetTaps() - 1, 1)
    SetTap(tap, {
        distance = base + (tap / count) * widest * open,
        life = 0.4,
        fadeIn = 0.15,
        fadeOut = 0.15,
        pan = tap % 2 == 0 and -0.7 or 0.7,
    })
end
