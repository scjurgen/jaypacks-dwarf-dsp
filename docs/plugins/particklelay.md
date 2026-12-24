# particklelay: a delay made of particles, placed by scripts

`plugins/particklelay/` (plugin `jp::ParticklelayPedal`, DSP `jp::ParticleDelay` in `dsp/Delays/ParticleDelay.h`), bundle
`jaypacks-particklelay.lv2`, URI `https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/particklelay`.
Mono in, stereo out. Everything you play is written into one line of 16 seconds that is never fed back. Up to 64
particles (the Taps knob) read that line, each for a short life: it fades in, plays, fades out, and then a Lua script says
where the next one goes. The name is on purpose: particle, to tickle, a fragment of delay. The face has six knobs:
Taps, Script, X, Y, Dry and Wet. X and Y have no meaning of their own, each script says what they do.

![particklelay pedal face in mod-ui](images/particklelay.png)

Status: alpha (0.1.0), experimental. The scripts have not been listened to on the Dwarf yet.

## How it works

- **The line.** One mono line of 16 s (768000 samples at 48 kHz), written by the input and only read. There is no
  feedback, so the sound ends 16 s plus the longest life after the input stops (the silence tail of the plugin is 16.1 s).
- **Delay In** is a switch for the footswitches, on by default. Off writes silence into the line instead of the input
  (ramped in 20 ms): the particles go on reading what was written before, so the wet keeps playing, thinning out as the
  old material is left behind, and is gone when the line has emptied (16 s at the latest, plus the life of the last
  particle). The dry signal stays.
- **A particle** has a *distance* (how far behind the write head it starts, 4 samples to 16 s), a *rate* (how fast the read
  position moves through the sound for the whole life: 1 as played, 0.5 an octave down, 2 an octave up, negative
  backwards; the rate never changes during a life, so there is no modulated read), a *life*, a *fade in* and a *fade out*
  (raised cosine, exactly 0 at the first and last sample), a *level* and a *pan* that moves from a start to an end
  position with constant power. The read is a 4-point Hermite interpolation.
- **The guard.** The read position moves by `1 - rate` samples per sample against the write head. A request that would
  carry it out of the line is changed before it plays: the distance is clamped, the life is shortened to the time the
  path reaches the bound, and if that is under 64 samples the life is 64 and the rate is limited to the nearest one that
  fits. A rate of 1 always fits, so a request is never refused. A million random requests kept the path between 4 and
  768000 samples (`documentation/Particklelay/`).
- **The script is asked** when a particle has finished (its fade out is nearly silent, so the gap is not heard), and
  again for every tap that waits for an answer after half a second. It answers with `SetTap(tap, { ... })`. The answer
  is applied at the start of the next block, so a particle starts a block (3 ms at 128 frames) after its tap finished.
  A new script that takes over (a first load, a reload after a save, a new selection) ends the particles that play with a 10 ms fade and asks every tap again, so it is heard at once and a user script with long lives does not have to wait for the old ones; an answer that arrives while the old particle fades out starts when it is over.
- **Taps.** Lowering the knob lets the taps above it finish with a short fade (10 ms) and not ask again; raising it
  asks the idle ones.
- **Wet.** The sum of the particles, divided by the square root of Taps (particles add in power, so the loudness does
  not follow the number of taps; the cloud chart in `documentation/Particklelay/` shows 0.03 dB over 1 to 64 taps), then
  a lowpass and a highpass (12 dB per octave, cutoff only), off at 20 kHz and 20 Hz. Dry is the input, untouched.
- **Rates and aliasing.** Rates are limited to -4 to 4. There is no oversampling: a tone is clean at every rate for what
  was written below about 4 kHz (-91 dB residual at 1 kHz, -55 dB at 4 kHz, -35 dB at 8 kHz at a non-integer rate);
  broadband material above 24 kHz / rate folds back at a rate above 1. Whole-number rates have no residual.

## Scripting

Select the script with the Script knob (eight factory scripts, then User 1 to 8); a user script is a file `user-1.lua` to
`user-8.lua` in `/data/jaypacks/scripts/particklelay/` on the Dwarf (`tools/jp.py push-script particklelay user-1
my.lua`, `tools/jp.py script-log particklelay user-1`), reloaded within a second of every save. The bundle's
`scripts/API.md` lists everything a script can do (and is what to hand an LLM that writes scripts), `scripts/AGENTS.md`
is the guide for an assistant, `scripts/examples/` has seven small scripts that run as they are (copy one to a user
slot). The sandbox, the budgets and the logs are those of the other scripted plugins (`docs/scripting.md`). The Lua
editor (`lua-editor/`, `apis/particklelay/api.json`) completes and checks the command, the hook and the getters.

The hook and the command:

```lua
function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)
    SetTap(tap, {
        distance = 0.5,   -- seconds behind the write head
        rate = 1,         -- -4 to 4
        life = 0.5,       -- seconds
        fadeIn = 0.25,    -- share of the life
        fadeOut = 0.25,
        pan = -0.5,       -- -1 left to 1 right
        panEnd = 0.5,     -- left out: ends where pan starts
        level = 1,
        wait = 0,         -- seconds before it starts
    })
end
```

`cycle` counts the particles the tap has had (0 for the first), `distance`, `rate` and `pan` are where the last one ended.
`GetX()`, `GetY()` and `GetTaps()` read the knobs. A call for a tap that is playing, or above the Taps knob, is ignored
and counted. A script that does not load leaves the one before running; the Script status output shows 1 ok, 2 file
missing, 3 compile error, 4 runtime error, 5 over the budget, 6 out of memory.

What X and Y do in each factory script (generated from the scripts' header comments by `tools/script_headers.py update`,
checked by `tools/test_script_headers.py`):

<!-- xy:begin -->
| Script | X | Y |
|---|---|---|
| Dense cloud (`dense-cloud.lua`) | the centre distance, 0 to 100 (50 is about 0.45 s, 100 about 4 s; logarithmic) | the scatter around it, 0 to 100 (0 = a tight cluster, 100 = from almost nothing to twice the centre) |
| Occasional (`occasional.lua`) | how often an echo comes, 0 to 100 (0 = a pause of about 8 s per tap, 100 = about 0.5 s) | how unpredictable the distance is, 0 to 100 (0 = always 0.8 s, 100 = anywhere from 0.05 to 12 s) |
| Reverse (`reverse.lua`) | the length of a phrase, 0 to 100 (0 = 0.25 s, 100 = 4 s, logarithmic) | how many particles play forward instead, 0 to 100 (0 = all reversed) |
| Pitch layers (`pitch-layers.lua`) | how many different intervals, 0 to 100 (0 = octaves only, 100 = eight intervals) | the share of layers above the played pitch, 0 to 100 (0 = all below, 100 = all above) |
| Chaos (`chaos.lua`) | the chaos parameter r, 0 to 100 (0 = r 2.9, a steady value; 100 = r 4, full chaos) | the grain length, 0 to 100 (0 = 5 ms, 100 = 60 ms, logarithmic) |
| Spread (`spread.lua`) | how fast it breathes, 0 to 100 (0 = a round trip of 32 cycles, 100 = 4 cycles) | the widest spread, 0 to 100 (0 = 0.05 s, 100 = 3 s, logarithmic) |
| Converge (`converge.lua`) | how fast it breathes, 0 to 100 (0 = a round trip of 32 cycles, 100 = 4 cycles) | the widest scatter, 0 to 100 (0 = 0.05 s, 100 = 3 s, logarithmic) |
| Ping-pong grid (`ping-pong-grid.lua`) | the base time, 0 to 100 (0 = 0.06 s, 100 = 0.48 s, logarithmic) | swing, 0 to 100 (0 = even steps, 100 = every even step half a base time late) |
<!-- xy:end -->

| Example (`scripts/examples/`) | Shows |
|---|---|
| `01-fixed-echoes` | one long particle per tap at a distance of its own |
| `02-random-tap` | a random distance, life and pan for every particle, a staggered start |
| `03-reverse` | reading the line backwards with a swell |
| `04-scale-of-rates` | the rate as a transposition: one note of a scale per tap |
| `05-pan-sweep` | a pan that crosses from one side to the other |
| `06-spread-over-cycles` | distances that spread further with each cycle |
| `07-read-x-and-y` | the knobs X and Y as the arguments of the hook |

A tap asks once per particle: a life of 64 samples (the shortest) is 750 asks a second per tap, the `chaos` script at its
shortest grain (5 ms, about 200 asks a second per tap) is 12800 asks a second at 64 taps. The event and command queues
hold 512 and 1024; what the worker and the queues do at that rate is measured in step 7, until then use fewer taps with
`chaos`.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Taps | 1 to 64 | 16 | On the pedal face; the number of particles |
| Script | Dense cloud, Occasional, Reverse, Pitch layers, Chaos, Spread, Converge, Ping-pong grid, User 1 to 8 | Dense cloud | On the pedal face |
| X | 0 to 100 % | 50 | On the pedal face; what it does is decided by the script (table above) |
| Y | 0 to 100 % | 50 | On the pedal face; the same |
| Dry | 0 to 100 % | 100 | On the pedal face |
| Wet | 0 to 100 % | 50 | On the pedal face; the sum of the particles divided by the square root of Taps |
| Low pass | 500 to 20000 Hz | 20000 | Settings; off at 20 kHz |
| High pass | 20 to 2000 Hz | 20 | Settings; off at 20 Hz |
| Delay In | off, on | on | Settings, for a footswitch; off: nothing new is written, the particles play what is in the line |
| Script status | output | | See Scripting |

Presets: "Dense cloud" (Dense cloud, 32 taps, X 50, Y 50, Wet 60) and "Sparse" (Occasional, 8 taps, X 70, Y 90, Wet 50,
lowpass 8 kHz, highpass 100 Hz).

**Ducking:** with Dry 0 %, send both outputs through [Jays VCA](jaysvca.md), steered by Jays Comp's Reduction CV, and the particles step back while you play.

## Cost

Measured on the Dwarf for the engine alone (`documentation/Particklelay/ParticklelayBench.cpp`, per block of 128 frames,
budget 2666.7 us, median of three runs 2026-12-22; no filters, no scripting, no adapter): 64 playing particles take
945 us (35.4 %), 50 take 735 us (27.5 %) and 32 take 467 us (17.5 %) after step 4 of the optimization plan in
`docs/roadmap.md` (the baseline was 1318, 1045 and 659 us; step 1, the wrapped line, gave 1192, 954 and 627 us, the pan steps are inside
its noise, step 3, the fades, and step 4, the loop over the particles, took off the rest); particles of 64 samples (churn) add 35 % at 64
taps; the Mac is about 30 times faster. The steps and their figures are in `documentation/Particklelay/README.md`
(performance here is statistics only). The 16 and 32 tap settings are the ones to
start from on the device.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 9.7 | 9.5 to 9.7 |
| preset Dense cloud | 17.7 | 17.3 to 17.8 |
| preset Sparse | 4.8 | 4.5 to 5.0 |
| defaults, 8 taps | 5.7 | 5.5 to 5.8 |
| defaults, 64 taps | 33.4 | 33.3 to 33.5 |
| defaults, 64 taps, filters on | 34.8 | 34.2 to 34.8 |
| Reverse, 64 taps | 31.5 | 31.4 to 32.1 |
| Pitch layers, 64 taps | 33.1 | 32.9 to 33.3 |
| Chaos, 64 taps, X 100, Y 0 (grains of 5 ms) | 27.9 | 27.8 to 27.9 |
| silent input, defaults | 3.6 | 3.0 to 4.2 |

Memory: the plugin allocates 3116 kB when it is created (at 48 kHz, peak 6126 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 367 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Delays/ParticleDelay_test.cpp` (the engine: arrival to the sample, rate, reverse, fades, pan power, the guard
invariant sample by sample, the lifecycle, taps up and down; the guard tests fail without the life shortening),
`tests/unit/Plugins/ParticklelayScript_test.cpp` (the binding: ranges, defaults, `panEnd` left out, ignored fields),
`tests/unit/Plugins/ParticklelayPedal_test.cpp` (the pedal: arrival and pan, dry and wet, the 1/sqrt(Taps) scaling, ignored
and repeated answers, take-over, taps, reset, the filters on the wet only, a missing script, every factory script and
example runs clean at the corners of X and Y, `spread`, `converge` and the grid do what they say; mutation checks on the
scaling, the retry, the tap states and a filter channel), `tests/host/Particklelay_test.cpp` (through the binary: the bundle's
scripts and documents, a particle back at its distance on its side with the worker inline and on a thread, a broken and a
missing script), the generic host tests and the memory probe (no allocation in `run()`), `lua-editor/tests/` and
`tools/test_script_headers.py`. The generic `OutputDoesNotDependOnTheBlockSize` is skipped for this plugin: an answer is
applied at a block boundary, so which sample a particle starts at depends on the block size. The silence gate rig is not
used either: a closed gate freezes the particles and the script's random numbers, so a second burst meets other particles
than in a run that never stopped. Device test: step 7.

## Sources

1. Wikipedia, "Granular synthesis", https://en.wikipedia.org/wiki/Granular_synthesis (HTTP 200 on 2026-12-21): the idea of
   many short enveloped reads of one buffer.
2. Wikipedia, "Hann function", https://en.wikipedia.org/wiki/Hann_function (HTTP 200 on 2026-12-21): the fades.
3. Wikipedia, "Panning (audio)", https://en.wikipedia.org/wiki/Panning_(audio) (HTTP 200 on 2026-12-21): constant power pan.
4. The 4-point Hermite kernel of Niemitalo and the other sources are in `docs/references.md` section 2.
