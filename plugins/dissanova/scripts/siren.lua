-- Siren: the carrier swings between a low note (110 Hz) and a distant high one, a new target on every step, with a long
-- glide: a rising and falling whistle in the sidebands. Slow the tempo down for a slow siren.
-- X: glide in percent of the step, 1 to 100 (100 = it is always on its way)
-- Y: range of the swing, 0 to 100 (half an octave at 0, five octaves at 100)
local low = 110 -- Hz

function OnStart()
    SetShape(50, { glide = 0 }) -- a triangle
end

function OnStep(step)
    local target = low
    if step % 2 == 1 then
        target = low * 2 ^ (0.5 + 4.5 * GetY() / 100)
    end
    SetFrequency(target, { glide = math.max(0.01, GetX() / 100) })
end
