-- Fixed echoes
-- Every tap answers with one long particle at a distance of its own: tap 0 at a quarter second, tap 1 at half a
-- second, and so on. Shows the smallest answer to assignNextTap. Change the 0.25 to move the grid; the life must be
-- long, or the tap asks again after it.
function assignNextTap(tap)
    SetTap(tap, {
        distance = 0.25 * (tap + 1),
        life = 30,
        fadeIn = 0.001,
        fadeOut = 0.001,
        pan = tap % 2 == 0 and -0.5 or 0.5,
    })
end
