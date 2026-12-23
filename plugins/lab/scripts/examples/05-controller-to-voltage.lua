-- A MIDI controller as a voltage
-- Controller 11 (expression) on any channel gives 0 to 10 V on CV 1; 0, 64 and 127 give 0, 5 and 10 V exactly.
-- Change the controller number, or min and max for another range.
CcCv("pedal", { controller = 11 })
Connect("pedal", "cv1")
Read(1, "pedal")
function OnCC(channel, controller, value)
    Pass()
end
