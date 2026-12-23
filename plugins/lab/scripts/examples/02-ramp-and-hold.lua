-- A test sweep that runs once
-- CV 1 waits one second at 0 V, rises to 10 V in two seconds and stays there. A new value of Restart runs it again.
-- Change the points to draw any other shape; loop = true repeats it.
Timeline("sweep")
Point("sweep", 1000, 0)
Point("sweep", 3000, 10)
Connect("sweep", "cv1")
Read(1, "sweep")
