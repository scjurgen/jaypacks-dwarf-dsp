-- Patches by program change
-- Program change 8 gives a bright saw, 9 a dark square with a long release (0 to 7 select the user slots and do not
-- reach a script). Shows OnProgramChange and that the commands work from a hook too. Add a table entry for each patch.
local patches = {
    [8] = function()
        SetOscillator(0, { waveform = OscWaveform.Saw, level = 0.6 })
        SetAmpEnvelope({ attackMs = 3, decayMs = 150, sustainLevel = 0.7, releaseMs = 120 })
        SetFilter({ cutoff = 90, resonance = 0.2 })
    end,
    [9] = function()
        SetOscillator(0, { waveform = OscWaveform.Square, level = 0.6, pwm = 0.3 })
        SetAmpEnvelope({ attackMs = 40, decayMs = 400, sustainLevel = 0.6, releaseMs = 900 })
        SetFilter({ cutoff = 50, resonance = 0.3 })
    end,
}

function OnStart()
    SetVolume(-6)
    patches[8]()
end

function OnProgramChange(channel, program)
    local patch = patches[program]
    if patch then
        patch()
    end
end
