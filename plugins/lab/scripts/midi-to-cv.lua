-- MIDI to CV: the newest held note gives pitch on CV 1 (1 V per octave, 0 V at middle C), gate on CV 2 (10 V) and
-- velocity on CV 3 (0 to 10 V); the mod wheel (controller 1) gives 0 to 10 V on CV 4. The audio goes through.
Connect("in1", "out1")
Connect("in2", "out2")

NoteCv("keys")
CcCv("wheel", { controller = 1 })

Connect("keys.pitch", "cv1")
Connect("keys.gate", "cv2")
Connect("keys.velocity", "cv3")
Connect("wheel", "cv4")

Read(1, "keys.pitch")
Read(2, "keys.gate")
Read(3, "keys.velocity")
Read(4, "wheel")
