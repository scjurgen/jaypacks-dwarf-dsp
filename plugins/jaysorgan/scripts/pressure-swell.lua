-- Pressure swell: a light touch gives 16' and 8' alone, pressing brings in the harmonics one after another, for each
-- key.
-- Best with an MPE controller (setting MPE on); channel or poly pressure of any keyboard works too.
-- Colour: how far pressure opens, 0 not at all, 100 to the full organ
-- Shape: order, 0 all harmonics together, 100 one after another
-- Percussion: percussion on the 3rd harmonic, up to 50 off, 75 as on the instrument, 100 6 dB more
-- Click: key click, 0 none, 50 as recorded
-- Bass: pedal, 0 off, 50 as intended, 100 full
import "organ"

LinkManuals(true)
SetPercussion({harmonic = 19})
local bass = Organ.set(Area.Pedal, "80 6000 000")

-- the order in which the drawbars come, 0 first to 1 last
local order = {d4 = 0, d2 = 0.2, d5 = 0.4, d6 = 0.6, d7 = 0.8, d8 = 1}

local function sound()
    local amount = GetUser1() * 0.08
    local bars, pressure = {d1 = 4, d3 = 8}, {}
    for name, rank in pairs(order) do
        -- silent up to the pressure `start` (at most half), then a straight way to `amount` at full pressure
        local start = rank * GetUser2() / 200
        bars[name] = -amount * start / (1 - start)
        pressure[name] = amount / (1 - start)
    end
    SetDrawbars(Area.Upper, bars)
    SetPressure(Area.Upper, pressure)
end

local knobs = {
    sound,
    sound,
    Organ.addedPercussion,
    Organ.click,
    function(value) Organ.bass(bass, value) end,
}

function OnStart()
    for knob, value in ipairs({GetUser1(), GetUser2(), GetUser3(), GetUser4(), GetUser5()}) do
        knobs[knob](value)
    end
end

function OnControl(knob, value)
    knobs[knob](value)
end
