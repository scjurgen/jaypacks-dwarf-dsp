-- Pitch layers: every tap keeps one interval of a scale and plays long layers at that pitch (a read rate is a
-- transposition, 12 semitones = 2). Low layers are panned left and high layers right.
-- X: how many different intervals, 0 to 100 (0 = octaves only, 100 = eight intervals)
-- Y: the share of layers above the played pitch, 0 to 100 (0 = all below, 100 = all above)
local intervals = { 12, 7, 5, 4, 9, 2, 10, 3 }

function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local count = 1 + math.floor(x / 100 * 7)
    local size = intervals[tap % count + 1]
    local semitones = math.random() * 100 < y and size or -size
    local layerRate = 2 ^ (semitones / 12)
    local life = 0.6 + math.random() * 0.8
    SetTap(tap, {
        distance = 0.2 + life * math.max(layerRate - 1, 0),
        rate = layerRate,
        life = life,
        fadeIn = 0.3,
        fadeOut = 0.3,
        pan = math.max(-1, math.min(1, semitones / 14)),
        level = 0.9,
        wait = cycle == 0 and math.random() * 0.5 or 0,
    })
end
