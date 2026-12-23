-- Envelope: the level of In 1 as a voltage on CV 1 and a gate on CV 2. X sets how long the release is (10 ms to
-- 2 s), Y the voltage a full scale input gives (up to 20 V). The audio goes through.
Connect("in1", "out1")
Connect("in2", "out2")

Envelope("level", { attack = 2 })
ExpMap("releaseMs", { inMin = 0, inMax = 100, outMin = 10, outMax = 2000 })
ScaleOffset("range", { scale = 0.2 })
Multiply("volts")
Threshold("gate", { on = 1, off = 0.5 })

Connect("x", "releaseMs")
Connect("releaseMs", "level.release")
Connect("y", "range")
Connect("in1", "level")
Connect("level", "volts.a")
Connect("range", "volts.b")
Connect("volts", "cv1")
Connect("volts", "gate")
Connect("gate", "cv2")

Read(1, "volts", { what = Reading.Largest })
Read(2, "gate", { what = Reading.Largest })
