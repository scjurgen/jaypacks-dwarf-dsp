-- A knob as a control voltage
-- X (0 to 100) becomes 0 to 5 V on CV 1, smoothed so that turning the knob does not step. Change the range in Map
-- or the time of the Slew; Read 1 shows the voltage.
Map("volts", { inMin = 0, inMax = 100, outMin = 0, outMax = 5 })
Slew("smooth", { ms = 50 })
Connect("x", "volts")
Connect("volts", "smooth")
Connect("smooth", "cv1")
Read(1, "smooth")
