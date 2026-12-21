-- A random particle
-- Each time a tap finishes it gets a new distance between 0.1 and 2 seconds, a life of one second at most and a
-- random pan. The pause of the first cycle is spread with wait, so the taps do not all start together.
function assignNextTap(tap, cycle)
    SetTap(tap, {
        distance = 0.1 + math.random() * 1.9,
        life = 0.3 + math.random() * 0.7,
        pan = math.random() * 2 - 1,
        wait = cycle == 0 and math.random() or 0,
    })
end
