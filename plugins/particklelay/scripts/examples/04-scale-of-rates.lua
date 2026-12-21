-- A scale of rates
-- The rate of a particle is a transposition: 2 is an octave up, 0.5 an octave down, 2 ^ (n / 12) is n semitones. Each
-- tap plays one note of a major scale. A particle at a rate above 1 catches up with the newest sound, so its
-- distance is at least life * (rate - 1); the plugin shortens the life if it is not.
local scale = { 0, 2, 4, 5, 7, 9, 11, 12 }

function assignNextTap(tap)
    local rate = 2 ^ (scale[tap % #scale + 1] / 12)
    local life = 0.8
    SetTap(tap, {
        distance = 0.1 + life * math.max(rate - 1, 0),
        rate = rate,
        life = life,
        pan = (tap % #scale) / #scale * 2 - 1,
    })
end
