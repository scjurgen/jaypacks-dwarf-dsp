-- Thru: every input on its output, the X and Y knobs as 0 to 10 V on CV 3 and CV 4, and the MIDI input passed on.
-- Read 1 to Read 4 report the level of both audio inputs and the voltage of both CV inputs.
Connect("in1", "out1")
Connect("in2", "out2")
Connect("cvin1", "cv1")
Connect("cvin2", "cv2")

ScaleOffset("xVolts", { scale = 0.1 })
ScaleOffset("yVolts", { scale = 0.1 })
Connect("x", "xVolts")
Connect("y", "yVolts")
Connect("xVolts", "cv3")
Connect("yVolts", "cv4")

Read(1, "in1", { what = Reading.Rms })
Read(2, "in2", { what = Reading.Rms })
Read(3, "cvin1")
Read(4, "cvin2")

function OnNoteOn(channel, note, velocity) Pass() end
function OnNoteOff(channel, note, velocity) Pass() end
function OnCC(channel, controller, value) Pass() end
function OnPitchBend(channel, value) Pass() end
function OnProgramChange(channel, program) Pass() end
function OnOther(status, data1, data2) Pass() end
