-- The spread grows with the cycles
-- The cycle counts the particles of a tap from 0. The distances of all taps start equal and spread by 0.05 s with
-- each cycle, up to 16 cycles, then the cycle count starts the spread over from 0 with the modulo.
function assignNextTap(tap, cycle)
    local spread = (cycle % 16) * 0.05
    SetTap(tap, {
        distance = 0.3 + tap * spread,
        life = 0.4,
        fadeIn = 0.15,
        fadeOut = 0.15,
    })
end
