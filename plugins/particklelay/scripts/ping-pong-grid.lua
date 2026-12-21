-- Ping-pong grid: the taps sit on multiples of one base time (a delay with up to eight steps), odd steps left, even
-- steps right, each step a little softer. Particles live long, so the grid holds still.
-- X: the base time, 0 to 100 (0 = 0.06 s, 100 = 0.48 s, logarithmic)
-- Y: swing, 0 to 100 (0 = even steps, 100 = every even step half a base time late)
function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local base = 0.06 * 8 ^ (x / 100)
    local step = tap % 8 + 1
    local late = step % 2 == 0 and y / 100 * 0.5 or 0
    SetTap(tap, {
        distance = base * (step + late),
        life = 6,
        fadeIn = 0.03,
        fadeOut = 0.03,
        pan = step % 2 == 1 and -0.8 or 0.8,
        level = 1 - 0.07 * (step - 1),
    })
end
