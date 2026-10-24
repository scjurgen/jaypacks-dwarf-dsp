-- Dive: every note you play starts the carrier above its pitch and drops it onto the pitch: a laser that lands in the
-- note. The sidebands fall with it and end on the sum and the difference of the played note and itself.
-- X: dive time, 50 ms to 2 s on a logarithmic scale (about 40 is 220 ms)
-- Y: start height, 0 to 100 (0 = it starts on the pitch, 100 = three octaves above it)
local function diveMs(x)
    return 50 * 40 ^ (x / 100)
end

function OnStart()
    SetShape(50, { glide = 0 }) -- a triangle
end

function OnNewPitch(note, hz, pitch, periodicity, level)
    SetFrequency(hz * 2 ^ (3 * GetY() / 100), { glide = 0 })
    SetFrequency(hz, { ms = diveMs(GetX()), glide = 1 })
end
