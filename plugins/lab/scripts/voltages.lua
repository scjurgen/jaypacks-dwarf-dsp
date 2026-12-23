-- Voltages: a control voltage source. CV 1 and CV 2 are the X and Y knobs (0 to 10 V), CV 3 a ramp from 0 to 10 V
-- in 4 s that starts again (from the start after a Restart), CV 4 a sine of 0.5 Hz between 0 and 10 V.
-- Read 1 to Read 4 report the four outputs; the audio goes through.
Connect("in1", "out1")
Connect("in2", "out2")

ScaleOffset("xVolts", { scale = 0.1 })
ScaleOffset("yVolts", { scale = 0.1 })
Connect("x", "xVolts")
Connect("y", "yVolts")

Timeline("ramp", { loop = true })
Point("ramp", 0, 0)
Point("ramp", 4000, 10)

Lfo("swing", { rate = 0.5, amplitude = 5, offset = 5 })

local outputs = { "xVolts", "yVolts", "ramp", "swing" }
for i, name in ipairs(outputs) do
    Connect(name, "cv" .. i)
    Read(i, name)
end
