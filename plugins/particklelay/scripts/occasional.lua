-- Occasional: single clear echoes after long, irregular pauses; the taps take turns, so most of the time only a few
-- sound. The pause before each echo and its distance, length and pan are drawn at random.
-- X: how often an echo comes, 0 to 100 (0 = a pause of about 8 s per tap, 100 = about 0.5 s)
-- Y: how unpredictable the distance is, 0 to 100 (0 = always 0.8 s, 100 = anywhere from 0.05 to 12 s)
function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    local pause = 8 * (1 / 16) ^ (x / 100)
    local luck = y / 100
    SetTap(tap, {
        distance = 0.8 * 15 ^ ((math.random() * 2 - 1) * luck),
        life = 0.6 + math.random() * 0.8,
        fadeIn = 0.3,
        fadeOut = 0.4,
        pan = math.random() * 2 - 1,
        level = 0.8 + math.random() * 0.2,
        wait = pause * (0.2 + 1.6 * math.random()),
    })
end
