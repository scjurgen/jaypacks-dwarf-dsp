-- CV to MIDI: CV In 1 (0 to 10 V) is sent as controller 1; CV In 1 as pitch (1 V per octave, 0 V = middle C) and
-- CV In 2 as gate play notes on channel 2. The audio and both voltages go through.
Connect("in1", "out1")
Connect("in2", "out2")
Connect("cvin1", "cv1")
Connect("cvin2", "cv2")

CvCc("wheel", { controller = 1 })
CvNote("keys", { channel = 2 })

Connect("cvin1", "wheel")
Connect("cvin1", "keys.pitch")
Connect("cvin2", "keys.gate")
