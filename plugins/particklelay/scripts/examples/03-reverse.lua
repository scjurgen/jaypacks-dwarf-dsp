-- Reverse
-- A rate of -1 reads the line backwards. The particle starts at the newest sound (distance 0.05 s) and runs back for
-- its life, so one second of life plays the last second of sound reversed. Fade in long, fade out short for a swell.
function assignNextTap(tap)
    SetTap(tap, {
        distance = 0.05,
        rate = -1,
        life = 1,
        fadeIn = 0.5,
        fadeOut = 0.1,
        wait = tap / GetTaps(),
    })
end
