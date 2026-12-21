-- A pan sweep
-- pan is the position at the start of the particle and panEnd the position at its end, with constant power between:
-- here each particle crosses from one side to the other, in the direction that alternates with the cycle.
function assignNextTap(tap, cycle)
    local side = cycle % 2 == 0 and 1 or -1
    SetTap(tap, {
        distance = 0.3 + 0.1 * tap,
        life = 1.5,
        pan = -side,
        panEnd = side,
    })
end
