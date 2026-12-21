-- Converge: the opposite of spread. It starts scattered over a wide range and collapses to one rhythmic echo, then
-- scatters again. Each tap has a fixed place in the scatter; the pans sweep to the centre as the scatter closes.
-- X: how fast it breathes, 0 to 100 (0 = a round trip of 32 cycles, 100 = 4 cycles)
-- Y: the widest scatter, 0 to 100 (0 = 0.05 s, 100 = 3 s, logarithmic)
local base = 0.25

function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local period = 32 - 28 * x / 100
    local widest = 0.05 * 60 ^ (y / 100)
    local place = (tap * 0.6180339887) % 1
    local function closing(c)
        return 0.5 + 0.5 * math.cos(2 * math.pi * c / period)
    end
    SetTap(tap, {
        distance = base + place * widest * closing(cycle),
        life = 0.4,
        fadeIn = 0.15,
        fadeOut = 0.15,
        pan = (place * 2 - 1) * closing(cycle),
        panEnd = (place * 2 - 1) * closing(cycle + 1),
    })
end
