# Documentation index

| File | Content |
|---|---|
| `architecture.md` | JSON -> generator -> adapter -> pedal, naming and URIs, versions, builds, directory map |
| `building.md` | Prerequisites, the daily loop, Mac bundles, the Dwarf build in docker, deploy |
| `testing.md` | Test layers L0 to L3, generic host tests, thresholds, adding tests |
| `device.md` | MOD Dwarf facts, ssh, the mod-ui HTTP API and websocket, logs, pedalboards |
| `test-plugins.md` | probe, siggen, meter and lab: readback through mod-ui, the measure protocol, writing a device test |
| `caveats-and-limits.md` | Compiler, floating point, real time, mod-ui and device pitfalls |
| `plugin-json.md` | Reference of the plugin JSON format, what the generator writes, adding a plugin |
| `effects-coverage.md` | The classic effect types against the plugins: what covers each, how it deviates from the classic form, what is not covered (slicer, flanger, ...) |
| `plugins/shipahoy.md` | shipahoy: background, how it works, techniques, controls, the "Ship Ahoy" sound, performance |
| `plugins/eigenghost.md` | eigenghost: how the reverb works, techniques, controls, using it, performance |
| `plugins/strangersghost.md` | strangersghost: the reverb of eigenghost with an aux input, controls, using it |
| `plugins/chronochroma.md` | chronochroma: background, how the tempo delay and its colour modules work, note values, techniques, controls, presets, using it |
| `plugins/jayscopycat.md` | jayscopycat: hold delay for solo playing: how it works, Hold and Feed, Loop FX, controls, presets, limits |
| `plugins/midiscript.md` | midiscript: a MIDI effect in Lua: how the timing works, controls, the shipped scripts, tests |
| `plugins/siggen.md`, `plugins/meter.md`, `plugins/probe.md` | The test plugins' ports, behaviour and techniques |
| `plugins/lab.md` | lab: a test and utility plugin scripted in Lua: audio, CV and MIDI, its scripts and tests |
| `plugins/jplr4.md` | jplr4: the Linkwitz-Riley band split with low and high outputs, controls, using it around an effect |
| `plugins/rotormotor.md` | rotormotor: the motor of a rotary speaker as two control voltages, ramp curve, the four plugins together |
| `plugins/rotorhorn.md` | rotorhorn: the treble horn, Doppler shift, amplitude modulation, angle filter, reflections, controls |
| `plugins/rotordrum.md` | rotordrum: the bass drum, amplitude modulation, optional Doppler, controls |
| `plugins/rotary.md` | rotary: the whole rotary speaker in one plugin, face and settings |
| `plugins/particklelay.md` | particklelay: a particle delay placed by Lua scripts: the line, the particle and the guard, scripting, factory scripts, controls, cost |
| `plugins/dissanova.md` | dissanova: ring modulator steered by Lua scripts: how it works, timing, scripting, controls |
| `plugins/jaysbasement.md` | jaysbasement: phase vocoder pitch shifter, mainly an octaver: controls, presets, limits |
| `plugins/khansvoice.md` | khansvoice: four voice pitch shifter after Steve Khan's chords: controls, presets, limits |
| `plugins/jaystetrachoir.md` | jaystetrachoir: four voice scale harmonizer: controls, just intonation, presets, limits |
| `plugins/jayschorus.md` | jayschorus: stereo chorus after the Dimension D: how it works, controls, using it |
| `plugins/jaysbman.md` | jaysbman: Fender Bassman amp and cabinet for bass: how it works, techniques, controls, aliasing |
| `plugins/jayscomp.md` | jayscomp: guitar compressor with side chain, blend and CV outputs: how it works, controls, using it |
| `plugins/jaysgate.md` | jaysgate: mono noise gate with Threshold and Release: how it works, setting it, coming from abGate |
| `plugins/jaysvca.md` | jaysvca: stereo gain steered by a control voltage, for ducking a wet signal: how to patch it, the three gains |
| `plugins/jaysdrive.md` | jaysdrive: germanium overdrive computed from its circuit: how it works, controls, levels, limits |
| `plugins/jayswah.md` | jayswah: resonant four pole filter swept by a control voltage or a MIDI controller: auto-wah, tapers, filter types |
| `plugins/jaystwin.md` | jaystwin: Fender Twin Reverb amp and cabinet: how it works, techniques, controls, aliasing |
| `plugins/jaystwinpreamp.md` | jaystwinpreamp: the preamp of jaystwin as a plugin of its own: controls, using it |
| `plugins/jaysspringtank.md` | jaysspringtank: the spring reverb of jaystwin as a plugin of its own: controls, using it |
| `plugins/jaystwincab.md` | jaystwincab: stereo power amp and speakers of jaystwin: controls, using it |
| `plugins/jayshorsekick.md` | jayshorsekick: metronome with round robin drum takes: meters and accents, the board's transport or its own tempo, controls, limits |
| `plugins/jaysorgan.md` | jaysorgan: tonewheel organ with drawbars, click and percussion: how it works, MIDI and MPE, the factory scripts, writing scripts, controls |
| `plugins/morphexsynth.md` | morphexsynth: MPE subtractive synth: how it works, controls, scripts, MIDI, using it |
| `plugins/morphexsynth-patches.md` | morphexsynth-patches: the ten factory patches of morphexsynth: controllers and measured effect |
| `plugins/images/` | Pedal face snapshots (`tools/jp.py snapshot`) |
| `midi-sysex.md` | The SysEx messages between the test plugins and the Mac: frame, packing, message table, golden messages, the C++ and Python codec |
| `reaper.md` | Listening and testing in REAPER on the Mac, null tests between builds |
| `genai-development.md` | How the project is developed with an LLM: the repository as memory, the loop, gates, traps |
| `working-with-claude-code.md` | How an LLM session continues the work: rules, techniques, traps |
| `scripting.md` | The scripting core: sandbox, commands, host, hot reload, logs, API description, the user's loop (guide for an AI assistant, examples, the brief) |
| `scripting-plugins.md` | Checklist for adding scripting to a plugin (examples and guide included), with Morphexsynth as the example |
| `outlook-lua.md` | Lua scripting on the Dwarf: AbacDsp's engine, LV2 options, what was measured on the device, the decided design |
| `roadmap.md` | Status index of all plans, the active plans, what is next |
| `plans/` | Finished plans, one file each: steps, decisions, measured findings, risks |
| `plugin-playbook.md` | How a plugin is made from idea to device: phases, checks, traps, other targets |
| `references.md` | AbacDsp (where to look, pinned commit, provenance of ported files) and external references |
| `DOCSTYLE.md` | How header comments are written |

Algorithm charts and analysis are in `../documentation/` (same layout as AbacDsp, see its
README).
