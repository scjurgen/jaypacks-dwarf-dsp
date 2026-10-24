-- Gate: a stutter or a tremolo from the same engine: a slow carrier of the Pulse family with the offset at 1, so the
-- carrier is 0 or 1 and the input is switched on and off, whatever you play. The gate keeps time with the Tempo knob
-- and the Step setting (1/16 by default): every cycle starts on a step.
-- X: length of a cycle in steps, six zones from 0 to 100: 16, 8, 4, 2, 1, 1/2 (a bar down to a 32nd at 1/16; 55 is 2 steps)
-- Y: how short the gate is, 0 to 100 (0 = open for half of each cycle, 100 = open for a twentieth of it: staccato)
local move = { ms = 20, glide = 1 } -- a move of the Y knob takes 20 ms, whatever the tempo
local cycles = { 16, 8, 4, 2, 1, 0.5 } -- steps per cycle

local function cycleSteps(x)
    return cycles[math.min(#cycles, math.floor(x / 100 * #cycles) + 1)]
end

-- the tempo can change at any time: the frequency is set again on every step
local function setRate()
    SetFrequency(GetStepRate() / cycleSteps(GetX()), { glide = 0 })
end

function OnStart()
    SetFamily(Family.Pulse)
    SetDCOffset(1, { glide = 0 })
    SetShape(GetY(), move)
    setRate()
end

function OnControl(x, y)
    SetShape(y, move)
    setRate()
end

function OnStep(step)
    setRate()
    local n = cycleSteps(GetX())
    if n >= 1 and step % n == 0 then
        ResetPhase() -- a cycle starts on a step: the gate cannot drift against the tempo
    end
end
