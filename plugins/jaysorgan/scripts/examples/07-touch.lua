-- Pressure and Y for every key
-- Pressure brings in 4' and 2 2/3', Y (mod wheel, CC 74) takes away the 16'. The plugin
-- applies it to each key by itself.
SetDrawbars(Area.Upper, {d1 = 8, d2 = 0, d3 = 8, d4 = 0, d5 = 0})
SetPressure(Area.Upper, {d4 = 8, d5 = 6})
SetSlide(Area.Upper, {d1 = -8})
