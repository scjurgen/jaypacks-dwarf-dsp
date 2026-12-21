-- Read X and Y
-- The hook gets the two knobs as its last arguments (0 to 100): here X is the distance and Y the life. GetX(), GetY()
-- and GetTaps() give the same values anywhere in the script. The script is asked again for every particle, so a knob
-- change is heard when the particles that play have finished.
function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    SetTap(tap, {
        distance = 0.05 + x / 100 * 3,
        life = 0.1 + y / 100 * 2,
        pan = math.random() * 2 - 1,
    })
end
