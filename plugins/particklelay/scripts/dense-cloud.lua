-- Dense cloud: many short, overlapping particles of the last second or so, scattered around a distance, so the
-- layers blend into a wash that follows what you play.
-- X: the centre distance, 0 to 100 (50 is about 0.45 s, 100 about 4 s; logarithmic)
-- Y: the scatter around it, 0 to 100 (0 = a tight cluster, 100 = from almost nothing to twice the centre)
function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local centre = 0.05 * 80 ^ (x / 100)
    local scatter = 0.1 + 0.9 * y / 100
    local spread = (math.random() * 2 - 1) * scatter
    SetTap(tap, {
        distance = centre * (1 + spread),
        rate = 1 + (math.random() - 0.5) * 0.04,
        life = 0.08 + math.random() * 0.32,
        pan = math.random() * 2 - 1,
        panEnd = math.random() * 2 - 1,
        level = 0.6 + math.random() * 0.4,
        wait = cycle == 0 and math.random() * 0.2 or 0,
    })
end
