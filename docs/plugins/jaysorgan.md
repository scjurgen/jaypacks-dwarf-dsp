# jaysorgan: a tonewheel organ played by Lua scripts

`plugins/jaysorgan/` (plugin `jp::JaysOrganPedal`, sound `jp::JaysOrganEngine`, DSP in `dsp/Generators/TonewheelBank.h`,
`KeyClick.h` and `PercussionDecay.h`), bundle `jaypacks-jaysorgan.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysorgan`. MIDI in, mono out.
A drawbar organ with three keyboard areas, eight drawbars each, key click and percussion. The sound comes from a Lua script,
which also decides what the five User knobs do. There is no rotary speaker and no reverb in it: put [rotary](rotary.md)
or another plugin behind it.

![jaysorgan pedal face in mod-ui](images/jaysorgan.png)

Status: alpha (0.1.0). The sound has not been judged by ear yet.

## How it works

- **One set of tonewheels.** 91 wheels in the gear ratios of the Hammond run all the time, with the overtones of the low ones
  and a little leakage from their neighbours. A key starts nothing, it closes contacts to wheels. So there is no limit on
  the notes held, two keys on one wheel add up as on the instrument, and no two attacks are the same.
- **Drawbars.** Each has a distance from the key in whole semitones and a position from 0 to 8, 3 dB per step. The wheels
  end at both ends of the keyboard, there a drawbar folds back by octaves. Which level a key gets follows the
  taper of a real manual, so low keys are rich in high drawbars and high keys in low ones.
- **Areas.** Pedal below C2, lower manual from C2, upper manual from C4; a script can move the splits. With `LinkManuals`
  the lower manual follows the upper one.
- **Key click.** The contacts of a key close at random moments within 3 ms, and a short burst of noise goes with them, each time
  a different one.
- **Percussion.** One more contact of the upper manual with a decaying level: on the first key of a legato phrase as on the
  instrument, or on every key. On the Hammond it takes the 1' drawbar of that manual; `mutesD8` does the same.
- **Pressure and Y** move the drawbars of a single key, as far as the script says. A drawbar may wait below 0 and only
  come in when the finger presses hard enough.
- **Velocity** does nothing, as on the instrument.
- **Loudness.** Every drawbar and every key adds level, there is no automatic gain. Peaks above 0.7 are bent softly towards 1:
  with all drawbars full out that happens with two or three low keys already (`documentation/JaysOrgan/`). Turn Vol
  down for a clean full organ.

## Playing it

| MIDI | What it does |
|---|---|
| Notes | play; the area is decided when the key goes down |
| Sustain pedal (CC 64) | holds |
| Program change 0 to 7 | selects the scripts User 1 to User 8 (below) |
| Pitch bend | without MPE, and on the master channel with it: bends the whole organ, up to 2 semitones |
| Channel or poly pressure | what the script gives to pressure |
| CC 74 or mod wheel (CC 1) | Y: what the script gives to it |

Without MPE all MIDI channels are one keyboard. With the MPE setting on, every key follows pressure and Y of its own channel.
MPE master is the channel that bends and moves all keys; MPE lower and MPE upper are the first and the last channel of
the fingers. Notes on other channels are ignored. The defaults (1, 2, 16) are the lower zone of the MPE specification.

**The bend of a finger.** All keys share the wheels, so a single key cannot glide. MPE bend chooses what happens instead:

| MPE bend | What a sliding finger does |
|---|---|
| Off (default) | nothing: the key plays the note it was struck as, vibrato and sliding are harmless |
| Snap | moves its key in semitones: a little past the middle between two tones the key lets go and plays the neighbour, with a click; the percussion goes on |
| Snap with retrigger | the same, and the percussion starts as if the key were struck anew: on the first key of a phrase, or with every key, as the script has it |

With Snap a wrong note can be corrected by sliding to the right one, as LinnStrument players do. Bend range must then be the
per-note bend range set in the controller; 48 is the default of the MPE specification.

## The factory scripts

Select one with Script. With all User knobs in the middle each sounds as intended. The table is generated from the scripts
(`tools/script_headers.py update jaysorgan`, checked by `tools/test_script_headers.py`):

<!-- xy:begin -->
| Script | User 1 | User 2 | User 3 | User 4 | User 5 |
|---|---|---|---|---|---|
| Drawbars (`drawbars.lua`) | 16' and 5 1/3', 0 off to 100 full | 8' | 4' and 2 2/3' | 2' and 1 3/5' | 1' |
| Jazz (`jazz.lua`) | level of the percussion, 0 off, 50 as on the instrument, 100 6 dB more | its decay, 50 fast (0.1 s), 100 slow (0.4 s) | key click, 50 as recorded, 0 none | left hand, 0 off to 100 full | bass, 0 off to 100 full |
| Gospel (`gospel.lua`) | build-up, 0 whistle and rumble, 50 88 8000 008, 100 everything | the 1' on top, 50 follows the build-up, 0 none, 100 full | key click, 50 as recorded, 0 none | left hand, 0 off to 100 full | bass, 0 off to 100 full |
| Rock (`rock.lua`) | bite, brings in 2 2/3' and 2'; 0 none, 50 a little, 100 full | body, 16' and 5 1/3', 0 off to 100 full | key click, 50 twice the recorded one, 0 none | percussion on the 2nd harmonic, up to 25 off, then louder | bass, 0 off to 100 full |
| Ballad (`ballad.lua`) | shimmer, the drawbars from 1 1/3' up, 0 none to 100 full | warmth, 8' and 4', 0 none to 100 full | key click, 0 none, 50 a trace, 100 as recorded | left hand, 0 off to 100 full | bass, 0 off to 100 full |
| Reggae (`reggae.lua`) | balance, 50 both drawbars full, to the left without the 1', to the right without the 16' | body, up to 50 none, then 8' and 4' come in | key click, 50 as recorded, 0 none | percussion on the 2nd harmonic, up to 50 off, then louder | bass, 0 off to 100 full |
| Full organ (`full-organ.lua`) | low, 16' and 5 1/3' | middle, 8' and 4' | high, 2 2/3' to 1' | key click, 50 as recorded, 0 none | bass, 0 off to 100 full |
| Morph AB (`morph-ab.lua`) | morph, 0 hollow (80 8080 000), 100 bright (00 8888 808) | 16' on top of both, 0 none, 50 as the registrations have it, 100 full | key click, 50 as recorded, 0 none | percussion on the 3rd harmonic, up to 50 off, then louder | bass, 0 off to 100 full |
| Morph square (`morph-square.lua`) | from left (flute, brass) to right (clarinet, whistle) | from bottom (flute, clarinet) to top (brass, whistle) | key click, 50 as recorded, 0 none | level of the whole registration, 50 as it is, 0 off, 100 every sounding drawbar full | bass, 0 off to 100 full |
| Slow drift (`slow-drift.lua`) | speed, 0 stands still, 50 about 12 s per round, 100 about 3 s | depth, 0 none, 100 the full way of the drawbars | colour the drift moves around, 0 dark, 100 bright | left hand, 0 off to 100 full | bass, 0 off to 100 full |
| Swell in (`swell-in.lua`) | time to open, 0 0.2 s, 50 1.3 s, 100 8 s | where it ends, 0 stays dark, 100 full organ | key click, 50 as recorded, 0 none | left hand, 0 off to 100 full | bass, 0 off to 100 full |
| Drawbar steps (`drawbar-steps.lua`) | pattern, four of them from left to right | length of a step, 1/4, 1/8, 1/8 triplet, 1/16 from left to right | depth, 0 no movement, 100 the full pattern | left hand, 0 off to 100 full | bass, 0 off to 100 full |
| Odd intervals (`odd-intervals.lua`) | fourths and sevenths, 0 none to 100 full | glass, the high ninth and eleventh, 0 none to 100 full | strike, a percussion two octaves and a major seventh up, on every key; 0 none | left hand, plain fifths, 0 off to 100 full | bass, 0 off to 100 full |
| Pressure swell (`pressure-swell.lua`) | how far pressure opens, 0 not at all, 100 to the full organ | order, 0 all harmonics together, 100 one after another | key click, 50 as recorded, 0 none | 16' that is always there, 0 none to 100 full | bass, 0 off to 100 full |
| Y colour (`y-colour.lua`) | how far Y goes, 0 not at all, 100 all the way | hollow sound, level of 2 2/3' and 1 3/5' at rest, 0 none to 100 full | key click, 50 as recorded, 0 none | pressure adds 16', 0 not at all to 100 full | bass, 0 off to 100 full |
| Four corners (`four-corners.lua`) | reed, how much pressure brings in, 0 none to 100 full | whistle, how much Y brings in, 0 none to 100 full | key click, 50 as recorded, 0 none | flute at rest, 0 thin (8' alone), 100 with 4' and 2' | bass, 0 off to 100 full |
| Bell touch (`bell-touch.lua`) | metal, how much pressure brings in, 0 none to 100 full | air, how much Y brings in of the high octave, 0 none to 100 full | strike, a percussion on every key at the same odd distance, 0 none | body at rest, 16' and 4' beside the 8', 0 none to 100 full | bass, 0 off to 100 full |
<!-- xy:end -->

The last four are made for pressure and Y. They work with the pressure and mod wheel of any keyboard, and per finger with MPE.

## Writing scripts

A user script is a file `user-1.lua` to `user-8.lua` in `/data/jaypacks/scripts/jaysorgan/` on the Dwarf
(`tools/jp.py push-script jaysorgan user-1 my.lua`, `tools/jp.py script-log jaysorgan user-1`), reloaded within a second of every
save, under held keys too. Program change 0 to 7 (1 to 8 on a keyboard that counts from 1) selects User 1 to User 8. The Script setting follows on the
Dwarf; on a host that does not let a plugin move its own setting only the sound changes. The last of the two wins, held keys
go on, and an empty slot keeps the previous sound. The factory scripts have no program number. The smallest script:

```lua
import "organ"
Organ.set(Area.Upper, "88 8000 008")
```

| Command | What it sets |
|---|---|
| `SetDrawbars(area, {d1 = 8, ...})` | positions, -8 to 8; those left out stay |
| `SetHarmonics(area, {d1 = -12, ...})` | distances in semitones, -48 to 48 |
| `SetPressure(area, {...})`, `SetSlide(area, {...})` | how many positions full pressure and full Y add |
| `SetPercussion({on, harmonic, level, ms, everyKey, mutesD8})` | percussion of the upper area |
| `SetClick({level, ms, brightness})` | key click |
| `SetSplits(pedal, lower)`, `LinkManuals(on)` | the areas |
| `SetTimer(id, {...})`, `StopTimer(id)` | timers |

Hooks: `OnStart()`, `OnControl(knob, value)`, `OnNoteOn(area, note, keys)`, `OnNoteOff(area, note, keys)`, `OnTick(tick)` (96 per
quarter note at the tempo of the board) and `OnTimer(id)`; `GetUser1()` to `GetUser5()` read the knobs. In the bundle's
`scripts/` folder `API.md` lists everything with its ranges, `AGENTS.md` is the guide for an AI assistant and `examples/` has seven
small scripts that run as they are. The sandbox, the budgets and the logs are those of the other scripted plugins
(`docs/scripting.md`); the Lua editor (`lua-editor/`) knows the API.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Vol | -40 to 12 dB | 0 | On the pedal face |
| User 1 to User 5 | 0 to 100 % | 50 | On the pedal face; the script decides what they do (table above) |
| Script | the 17 factory scripts, User 1 to 8 | Drawbars | Settings |
| MPE | off, on | off | Settings; a change releases all keys |
| MPE master, lower, upper | channels 1 to 16 | 1, 2, 16 | Settings; the channels that play with MPE on; a change releases all keys |
| MPE bend | Off, Snap, Snap with retrigger | Off | Settings; what the bend of a finger does |
| Bend range | 1 to 96 semitones | 48 | Settings; for Snap, as set in the controller |
| Board tempo | input | | the tempo of the board, for `OnTick` |
| Script status | output | | 1 ok, 2 file missing, 3 compile error, 4 runtime error, 5 over the budget, 6 out of memory |
| Dropped | output | | events and commands lost because a queue was full |

## Performance on the Dwarf

<!-- perf:begin -->
<!-- perf:end -->

## Tests

`tests/unit/Generators/` (wheels, click, percussion decay), `tests/unit/Plugins/JaysOrganEngine_test.cpp` (areas, drawbars, contacts,
percussion, pressure, Y, MPE, slides), `JaysOrganPedal_test.cpp` (commands, hooks, every factory script and example),
`tests/host/JaysOrgan_test.cpp` (through the built plugin), `tools/device_tests/test_jaysorgan.py` (on the Dwarf, against the
same pedal on the Mac), `lua-editor/tests/`. Charts against theory: `documentation/JaysOrgan/`.

## Sources

In `docs/references.md` section 2, rows "Tonewheel organ" and "MPE": the wheels and contacts of measured organs, the Hammond
service manual, the author's own recordings, the MPE specification.
