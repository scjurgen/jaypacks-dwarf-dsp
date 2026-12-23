#!/usr/bin/env python3
"""Reference solution of the Jays Drive circuit (the schematic of the Klon Centaur) in numpy.

The whole schematic is one netlist, solved by modified nodal analysis
(https://en.wikipedia.org/wiki/Modified_nodal_analysis): the exact small signal response in the
frequency domain, and the nonlinear waveforms by the trapezoidal rule at c_rate. It is the yardstick
for the C++ blocks and owes them nothing.

Sources (docs/references.md): M. Chittum's trace of unit S698 (2009) for topology and values, Aion FX
"Refractor" documentation 2.0.1 (2026) as a second transcription, TI TL07xx data sheet SLOS080W for
the output swing. Antiparallel diodes: Shockley, i = 2 Is sinh(v / (n Vt)).

Node "0" is the 4.5 V reference and, for the audio, also ground (every path to the real ground is
behind a capacitor). Pot positions are 0 to 1, clockwise.

Usage: reference.py OUTDIR   writes the chart data and summary.txt into OUTDIR
"""

import sys
from pathlib import Path

import numpy as np

c_rate = 768000.0
c_vt = 0.02585  # thermal voltage at 300 K
c_minOhm = 1.0  # a pot at its end

# Output swing relative to the 4.5 V reference: TL07x stops 1.5 V (typ.) short of each rail.
c_headroom = 1.5
c_railsGain = (0.0 - 4.5 + c_headroom, 9.0 - 4.5 - c_headroom)  # first TL072, 0 to 9 V
c_railsSum = (-8.6 - 4.5 + c_headroom, 16.2 - 4.5 - c_headroom)  # second TL072, charge pump

# (saturation current per diode, emission coefficient)
c_anchorVolts = 0.35  # measured on the original's diodes ...
c_anchorAmps = 5e-3  # ... at this current (Chittum's note, Aion FX build notes)
c_assumedN = 1.6  # assumed, germanium
c_diodes = {
    "anchored": (c_anchorAmps / (np.exp(c_anchorVolts / (c_assumedN * c_vt)) - 1.0), c_assumedN),
    "klonCentaur": (15e-6, 1.0),  # J. Chowdhury, KlonCentaur, ClippingStage.h
}

c_gains = (0.0, 0.25, 0.5, 0.75, 1.0)


class Netlist:
    """Resistors, capacitors, one input source, ideal op-amps with rails and one diode pair to ground."""

    def __init__(self):
        self.nodes = {}
        self.resistors = []  # (name, a, b, ohm)
        self.capacitors = []  # (name, a, b, farad)
        self.opamps = []  # (plus, minus, out, (low, high))
        self.inputNode = None
        self.diodeNode = None

    def node(self, name):
        if name == "0":
            return -1
        return self.nodes.setdefault(name, len(self.nodes))

    def r(self, name, a, b, ohm):
        self.resistors.append((name, self.node(a), self.node(b), max(ohm, c_minOhm)))

    def c(self, name, a, b, farad):
        self.capacitors.append((name, self.node(a), self.node(b), farad))

    def source(self, a):
        self.inputNode = self.node(a)

    def opamp(self, plus, minus, out, rails):
        self.opamps.append((self.node(plus), self.node(minus), self.node(out), rails))

    def diodes(self, a):
        self.diodeNode = self.node(a)

    def size(self):
        return len(self.nodes) + 1 + len(self.opamps)

    def matrix(self, admittances, states, dtype=float):
        """admittances: (a, b, y) of every two terminal part. states: per op-amp 0 linear, else at a rail."""
        n = len(self.nodes)
        matrix = np.zeros((self.size(), self.size()), dtype=dtype)
        for a, b, y in admittances:
            for i, j, sign in ((a, a, 1.0), (b, b, 1.0), (a, b, -1.0), (b, a, -1.0)):
                if i >= 0 and j >= 0:
                    matrix[i, j] += sign * y
        matrix[self.inputNode, n] = 1.0
        matrix[n, self.inputNode] = 1.0
        for k, ((plus, minus, out, _), state) in enumerate(zip(self.opamps, states)):
            row = n + 1 + k
            matrix[out, row] = 1.0
            if state == 0:
                if plus >= 0:
                    matrix[row, plus] += 1.0
                if minus >= 0:
                    matrix[row, minus] -= 1.0
            else:
                matrix[row, out] = 1.0
        return matrix


def circuit(gain, treble, level, split=False):
    """The schematic. split=True is KlonCentaur's reading: C11/R15 does not load the clipper node but has its
    own copy of R16 into the summing node."""
    net = Netlist()
    # input buffer
    net.source("in")
    net.r("R1", "in", "i1", 10e3)
    net.c("C1", "i1", "i2", 100e-9)
    net.r("R2", "i2", "0", 1e6)
    net.opamp("i2", "buf", "buf", c_railsGain)
    # input network and first feed forward path
    net.c("C3", "buf", "n1", 100e-9)
    net.r("R7", "n1", "n7", 1.5e3)
    net.c("C16", "n7", "0", 1e-6)
    net.r("R19", "n7", "sum", 15e3)
    net.c("C5", "n1", "p5", 68e-9)
    net.r("R6", "n1", "p5", 10e3)
    net.r("gainA_p5", "p5", "0", gain * 100e3)
    # gain stage
    net.r("gainA_q", "q", "0", (1.0 - gain) * 100e3)
    net.r("R10", "q", "q2", 2e3)
    net.r("R11", "q2", "m", 15e3)
    net.c("C7", "q2", "m", 82e-9)
    net.r("R12", "m", "va", 422e3)
    net.c("C8", "m", "va", 390e-12)
    net.opamp("p5", "m", "va", c_railsGain)
    # second feed forward path
    net.r("R5", "buf", "n2", 5.1e3)
    net.c("C4", "buf", "n2", 68e-9)
    net.r("R8", "n2", "0", 1.5e3)
    net.c("C6", "n2", "x1", 390e-9)
    net.r("R9", "x1", "0", 1e3)
    net.r("gainB_top", "n2", "n3", gain * 100e3)
    net.r("gainB_bottom", "n3", "0", (1.0 - gain) * 100e3)
    net.r("R17", "n3", "sum", 27e3)
    net.c("C12", "n3", "x2", 27e-9)
    net.r("R18", "x2", "sum", 12e3)
    # clipper
    net.c("C9", "va", "x4", 1e-6)
    net.r("R13", "x4", "nd", 1e3)
    net.diodes("nd")
    net.c("C10", "nd", "n4", 1e-6)
    net.r("R16", "n4", "sum", 47e3)
    net.c("C11", "n3", "x3", 2.2e-9)
    if split:
        net.r("R15", "x3", "n5", 22e3)
        net.r("R16b", "n5", "sum", 47e3)
    else:
        net.r("R15", "x3", "n4", 22e3)
    # summing amplifier
    net.r("R20", "sum", "vs", 392e3)
    net.c("C13", "sum", "vs", 820e-12)
    net.opamp("0", "sum", "vs", c_railsSum)
    # tone
    net.r("R22", "vs", "inv", 100e3)
    net.r("R24", "inv", "vo", 100e3)
    net.r("R21", "vs", "w", 1.8e3 + (1.0 - treble) * 10e3)
    net.r("R23", "w", "vo", 4.7e3 + treble * 10e3)
    net.c("C14", "w", "inv", 3.9e-9)
    net.opamp("0", "inv", "vo", c_railsSum)
    # output, with the bleed of the buffered signal through R26
    net.c("C15", "vo", "o1", 4.7e-6)
    net.r("R25", "o1", "o2", 560.0)
    net.r("level_top", "o2", "out", (1.0 - level) * 10e3)
    net.r("level_bottom", "out", "0", level * 10e3)
    net.c("C2", "buf", "b1", 4.7e-6)
    net.r("R3", "b1", "0", 100e3)
    net.r("R4", "b1", "b2", 560.0)
    net.r("R26", "b2", "out", 68e3)
    net.r("R28", "out", "0", 100e3)
    return net


def smallSignal(net, freqs, diode):
    """Node voltages per volt at the input, diodes replaced by their conductance at 0 V."""
    Is, n = c_diodes[diode]
    out = np.zeros((len(freqs), net.size()), dtype=complex)
    rhs = np.zeros(net.size(), dtype=complex)
    rhs[len(net.nodes)] = 1.0
    for k, f in enumerate(freqs):
        s = 2j * np.pi * f
        parts = [(a, b, 1.0 / ohm) for _, a, b, ohm in net.resistors]
        parts += [(a, b, s * farad) for _, a, b, farad in net.capacitors]
        parts.append((net.diodeNode, -1, 2.0 * Is / (n * c_vt)))
        out[k] = np.linalg.solve(net.matrix(parts, [0] * len(net.opamps), complex), rhs)
    return out


def current(net, voltages, name):
    """Current a -> b through the resistor of this name, from smallSignal()."""
    for part, a, b, ohm in net.resistors:
        if part == name:
            va = voltages[:, a] if a >= 0 else 0.0
            vb = voltages[:, b] if b >= 0 else 0.0
            return (va - vb) / ohm
    raise KeyError(name)


def diodeVolts(p, k, Is, nvt):
    """Root of v + k 2 Is sinh(v / nvt) = p. For p > 0 the function is convex and increasing, and Newton from
    an upper bound of the root comes down to it without overshoot."""
    if p == 0.0:
        return 0.0
    target = abs(p)
    v = min(target, nvt * np.arcsinh(target / (2.0 * Is * k)))
    for _ in range(60):
        step = (v + k * 2.0 * Is * np.sinh(v / nvt) - target) / (1.0 + k * 2.0 * Is / nvt * np.cosh(v / nvt))
        v -= step
        if abs(step) < 1e-12:
            break
    return np.copysign(v, p)


def transient(net, vin, rate, diode, probe="out"):
    """Waveform at the node probe for the input waveform vin (volts), from the circuit at rest."""
    Is, n = c_diodes[diode]
    nvt = n * c_vt
    size = net.size()
    nodes = len(net.nodes)
    gc = np.array([2.0 * farad * rate for _, _, _, farad in net.capacitors])
    ca = np.array([a if a >= 0 else size for _, a, _, _ in net.capacitors])
    cb = np.array([b if b >= 0 else size for _, _, b, _ in net.capacitors])
    parts = [(a, b, 1.0 / ohm) for _, a, b, ohm in net.resistors]
    parts += [(a, b, g) for (_, a, b, _), g in zip(net.capacitors, gc)]
    cache = {}

    def solver(states):
        if states not in cache:
            inverse = np.linalg.inv(net.matrix(parts, states))
            cache[states] = (inverse, inverse[:, net.diodeNode].copy())
        return cache[states]

    history = np.zeros(len(net.capacitors))  # g v + i of the last step
    states = (0,) * len(net.opamps)
    result = np.zeros(len(vin))
    target = net.node(probe)
    for t, u in enumerate(vin):
        rhs = np.zeros(size + 1)
        np.add.at(rhs, ca, history)
        np.add.at(rhs, cb, -history)
        rhs[nodes] = u
        for _ in range(8):
            for k, state in enumerate(states):
                rhs[nodes + 1 + k] = 0.0 if state == 0 else net.opamps[k][3][0 if state < 0 else 1]
            inverse, column = solver(states)
            x = inverse @ rhs[:size]
            v = diodeVolts(x[net.diodeNode], column[net.diodeNode], Is, nvt)
            x -= column * (2.0 * Is * np.sinh(v / nvt))
            wanted = list(states)
            for k, (plus, minus, out, (low, high)) in enumerate(net.opamps):
                difference = (x[plus] if plus >= 0 else 0.0) - (x[minus] if minus >= 0 else 0.0)
                if states[k] == 0:
                    if x[out] > high:
                        wanted[k] = 1
                    elif x[out] < low:
                        wanted[k] = -1
                elif states[k] * difference < 0.0:
                    wanted[k] = 0
            if tuple(wanted) == states:
                break
            states = tuple(wanted)
        full = np.append(x[:size], 0.0)
        history = 2.0 * gc * (full[ca] - full[cb]) - history
        result[t] = x[target]
    return result


def sine(hz, volts, seconds, rate):
    t = np.arange(int(round(seconds * rate))) / rate
    return volts * np.sin(2.0 * np.pi * hz * t)


def steady(wave, hz, rate, cycles):
    """The last whole cycles of a sine response."""
    return wave[-int(round(cycles * rate / hz)):]


def harmonics(wave, cycles, count):
    """Amplitudes of harmonics 1..count of a waveform of whole cycles."""
    spectrum = np.abs(np.fft.rfft(wave)) * 2.0 / len(wave)
    return np.array([spectrum[h * cycles] for h in range(1, count + 1)])


def db(x):
    return 20.0 * np.log10(np.maximum(np.abs(x), 1e-12))


def toneFromFormula(freqs, treble, feedbackSign):
    """Tone stage, |Vout / Vin|. feedbackSign +1 is the schematic, -1 is the formula in KlonCentaur's
    ToneFilterProcessor (denominator C (G3 - G4) s - G4 (G2 + G3))."""
    g = 1.0 / 100e3
    ga = 1.0 / (1.8e3 + (1.0 - treble) * 10e3)
    gb = 1.0 / (4.7e3 + treble * 10e3)
    s = 2j * np.pi * freqs
    top = 3.9e-9 * (g + ga) * s + g * (ga + gb)
    bottom = 3.9e-9 * (gb + feedbackSign * g) * s + feedbackSign * g * (ga + gb)
    return np.abs(top / bottom)


def curve(out, name, x, y):
    out.write(f"#{name}\n")
    for a, b in zip(x, y):
        out.write(f"{a:.6g} {b:.6g}\n")


def plot(out, title, labelx, labely, options=""):
    out.write(f'@New plot: title="{title}" labelx="{labelx}" labely="{labely}" {options}\n')


def diodeChart(data, summary):
    with (data / "jd_diodes.txt").open("w") as out:
        amps = np.logspace(-7, np.log10(8e-3), 120)
        plot(out, "Diode pair, forward voltage", "current (mA)", "volts", "logx=true")
        for name, (Is, n) in c_diodes.items():
            curve(out, name, amps * 1e3, n * c_vt * np.log(amps / Is + 1.0))
        curve(out, "measured, original diodes", [c_anchorAmps * 1e3 * 0.9, c_anchorAmps * 1e3 * 1.1],
              [c_anchorVolts, c_anchorVolts])
    summary.append("Diodes (name, Is, n, forward volts at 0.1 / 1 / 5 mA, resistance at 0 V):")
    for name, (Is, n) in c_diodes.items():
        volts = [n * c_vt * np.log(i / Is + 1.0) for i in (1e-4, 1e-3, 5e-3)]
        summary.append(f"  {name}: {Is:.3g} A, {n}, {volts[0]:.3f} / {volts[1]:.3f} / {volts[2]:.3f} V, "
                       f"{n * c_vt / (2.0 * Is):.0f} ohm")


def responseChart(data, summary):
    freqs = np.logspace(np.log10(20.0), np.log10(20000.0), 200)
    with (data / "jd_response.txt").open("w") as out:
        for diode in c_diodes:
            plot(out, f"Small signal, Treble and Output mid, {diode}", "frequency (Hz)", "dB",
                 "logx=true hzticks=true miny=-15 maxy=45")
            for gain in c_gains:
                net = circuit(gain, 0.5, 0.5)
                curve(out, f"gain {gain:g}", freqs, db(smallSignal(net, freqs, diode)[:, net.node("out")]))
        plot(out, "Treble, Gain and Output mid, anchored", "frequency (Hz)", "dB",
             "logx=true hzticks=true miny=-15 maxy=45")
        for treble in (0.0, 0.5, 1.0):
            net = circuit(0.5, treble, 0.5)
            curve(out, f"treble {treble:g}", freqs, db(smallSignal(net, freqs, "anchored")[:, net.node("out")]))
    summary.append("Small signal gain at 1 kHz, Treble and Output mid, dB (gain 0 / 0.25 / 0.5 / 0.75 / 1):")
    for diode in c_diodes:
        values = []
        for gain in c_gains:
            net = circuit(gain, 0.5, 0.5)
            values.append(db(smallSignal(net, [1000.0], diode)[0, net.node("out")]))
        summary.append(f"  {diode}: " + " / ".join(f"{v:.2f}" for v in values))
    bleed = 0.0
    for gain in c_gains:
        net = circuit(gain, 0.5, 0.5)
        without = circuit(gain, 0.5, 0.5)
        without.resistors = [p if p[0] != "R26" else ("R26", p[1], p[2], 1e12) for p in without.resistors]
        a = db(smallSignal(net, freqs, "anchored")[:, net.node("out")])
        b = db(smallSignal(without, freqs, "anchored")[:, without.node("out")])
        bleed = max(bleed, np.max(np.abs(a - b)))
    summary.append(f"Clean bleed through R26, largest effect on the response: {bleed:.2f} dB")


def splitChart(data, summary):
    freqs = np.logspace(np.log10(20.0), np.log10(20000.0), 200)
    hz, cycles, seconds = 1000.0, 10, 0.08
    summary.append("Coupled network against KlonCentaur's split (same diodes and rails):")
    with (data / "jd_split.txt").open("w") as out:
        for diode in c_diodes:
            plot(out, f"Small signal, split minus coupled, {diode}", "frequency (Hz)", "dB",
                 "logx=true hzticks=true")
            for gain in c_gains:
                net, other = circuit(gain, 0.5, 0.5), circuit(gain, 0.5, 0.5, split=True)
                a = smallSignal(net, freqs, diode)[:, net.node("out")]
                b = smallSignal(other, freqs, diode)[:, other.node("out")]
                curve(out, f"gain {gain:g}", freqs, db(b) - db(a))
                inBand = freqs <= 10000.0
                summary.append(f"  {diode}, gain {gain:g}, small signal to 10 kHz: level within "
                               f"{np.max(np.abs(db(b) - db(a))[inBand]):.2f} dB")
        for diode in c_diodes:
            for gain in (0.25, 0.75, 1.0):
                vin = sine(hz, 0.2, seconds, c_rate)
                a = steady(transient(circuit(gain, 0.5, 0.5), vin, c_rate, diode), hz, c_rate, cycles)
                b = steady(transient(circuit(gain, 0.5, 0.5, split=True), vin, c_rate, diode), hz, c_rate, cycles)
                rms = np.sqrt(np.mean((a - b) ** 2) / np.mean(a ** 2))
                h = harmonics(a, cycles, 5)
                g = harmonics(b, cycles, 5)
                summary.append(f"  {diode}, gain {gain:g}, 1 kHz 0.2 V: difference signal {db(rms):.1f} dB, "
                               f"level {db(g[0] / h[0]):+.2f} dB, H3 {db(h[2] / h[0]):.1f} coupled / "
                               f"{db(g[2] / g[0]):.1f} split dBc, H5 {db(h[4] / h[0]):.1f} / {db(g[4] / g[0]):.1f} dBc")


def waveformChart(data, summary):
    hz, cycles, seconds = 1000.0, 2, 0.08
    time = np.arange(int(round(cycles * c_rate / hz))) / c_rate * 1e3
    with (data / "jd_waveforms.txt").open("w") as out:
        for volts in (0.1, 0.5):
            for diode in c_diodes:
                plot(out, f"1 kHz {volts:g} V, {diode}, Treble and Output mid", "time (ms)", "volts")
                for gain in (0.0, 0.5, 1.0):
                    wave = transient(circuit(gain, 0.5, 0.5), sine(hz, volts, seconds, c_rate), c_rate, diode)
                    curve(out, f"gain {gain:g}", time[::4], steady(wave, hz, c_rate, cycles)[::4])
    summary.append("Largest output peak, Gain, Treble and Output at 1, input 1 V sine:")
    for diode in c_diodes:
        peaks = []
        for f in (100.0, 1000.0, 5000.0):
            wave = transient(circuit(1.0, 1.0, 1.0), sine(f, 1.0, seconds, c_rate), c_rate, diode)
            peaks.append(np.max(np.abs(wave)))
        summary.append(f"  {diode}: {peaks[0]:.2f} V at 100 Hz, {peaks[1]:.2f} V at 1 kHz, {peaks[2]:.2f} V at 5 kHz")
    loud = transient(circuit(0.0, 1.0, 1.0), sine(1500.0, 1.0, seconds, c_rate), c_rate, "anchored")
    summary.append(f"The loudest setting, Gain 0, Treble and Output 1, 1.5 kHz 1 V, anchored: {np.max(np.abs(loud)):.2f} V")


def toneChart(data, summary):
    freqs = np.logspace(np.log10(20.0), np.log10(20000.0), 200)
    with (data / "jd_tone.txt").open("w") as out:
        plot(out, "Tone stage: schematic and KlonCentaur's formula", "frequency (Hz)", "dB",
             "logx=true hzticks=true")
        for treble in (0.0, 0.5, 1.0):
            curve(out, f"schematic, treble {treble:g}", freqs, db(toneFromFormula(freqs, treble, 1.0)))
            curve(out, f"KlonCentaur, treble {treble:g}", freqs, db(toneFromFormula(freqs, treble, -1.0)))
    summary.append("Tone stage at 20 kHz, schematic / KlonCentaur's formula, dB:")
    for treble in (0.0, 0.5, 1.0):
        top = np.array([20000.0])
        summary.append(f"  treble {treble:g}: {db(toneFromFormula(top, treble, 1.0))[0]:.2f} / "
                       f"{db(toneFromFormula(top, treble, -1.0))[0]:.2f}")


def selfChecks(summary):
    """The solver against itself: the closed form of the tone stage against the netlist, small transient
    against the frequency domain, and the step size."""
    freqs = np.array([50.0, 400.0, 3000.0, 12000.0])
    worst = 0.0
    for treble in (0.0, 0.3, 1.0):
        net = circuit(0.5, treble, 0.5)
        v = smallSignal(net, freqs, "anchored")
        stage = np.abs(v[:, net.node("vo")] / v[:, net.node("vs")])
        worst = max(worst, np.max(np.abs(db(stage) - db(toneFromFormula(freqs, treble, 1.0)))))
    assert worst < 1e-6, worst
    summary.append(f"Check, tone stage netlist against closed form: {worst:.1e} dB")

    net = circuit(0.5, 0.5, 0.5)
    hz, volts, cycles = 1000.0, 1e-5, 10
    wave = transient(net, sine(hz, volts, 0.3, c_rate), c_rate, "anchored")
    measured = db(harmonics(steady(wave, hz, c_rate, cycles), cycles, 1)[0] / volts)
    exact = db(smallSignal(net, [hz], "anchored")[0, net.node("out")])
    assert abs(measured - exact) < 0.05, (measured, exact)
    summary.append(f"Check, transient at 10 uV against the frequency domain at 1 kHz: {measured - exact:+.3f} dB")

    hz = 1000.0
    coarse = transient(circuit(1.0, 0.5, 0.5), sine(hz, 0.5, 0.05, c_rate), c_rate, "anchored")
    fine = transient(circuit(1.0, 0.5, 0.5), sine(hz, 0.5, 0.05, 2 * c_rate), 2 * c_rate, "anchored")[::2]
    a, b = steady(coarse, hz, c_rate, 10), steady(fine, hz, c_rate, 10)
    change = db(np.sqrt(np.mean((a - b) ** 2) / np.mean(b ** 2)))
    assert change < -40.0, change
    summary.append(f"Check, waveform at {c_rate / 1e3:g} kHz against twice the rate: difference {change:.1f} dB")


def testValues(summary):
    """What tests/unit/Plugins/JaysDrivePedal_test.cpp compares the pedal with (anchored diodes; volts out for
    volts in, pot positions 0 to 1)."""
    summary.append("Test values, small signal gain in dB at 100 / 400 / 1000 / 3000 / 8000 Hz (gain, treble, level):")
    freqs = [100.0, 400.0, 1000.0, 3000.0, 8000.0]
    for pots in ((0.0, 0.5, 0.5), (0.5, 0.5, 0.5), (1.0, 0.5, 0.5), (0.5, 0.0, 0.5), (0.5, 1.0, 0.5),
                 (0.5, 0.5, 1.0)):
        net = circuit(*pots)
        values = db(smallSignal(net, freqs, "anchored")[:, net.node("out")])
        phase = np.degrees(np.angle(smallSignal(net, [1000.0], "anchored")[0, net.node("out")]))
        summary.append(f"  {pots}: " + " / ".join(f"{v:.3f}" for v in values) + f"; phase at 1 kHz {phase:.3f} degrees")
    summary.append("Test values, harmonics 1 / 3 / 5 / 7 in dBV of a 0.2 V sine, Treble and Output mid (Hz, gain):")
    for hz, cycles in ((200.0, 20), (1000.0, 40)):
        for gain in (0.25, 0.75, 1.0):
            wave = transient(circuit(gain, 0.5, 0.5), sine(hz, 0.2, 0.3, c_rate), c_rate, "anchored")
            h = harmonics(steady(wave, hz, c_rate, cycles), cycles, 7)
            summary.append(f"  {hz:g} Hz, gain {gain:g}: " + " / ".join(f"{v:.2f}" for v in db(h[0::2])))


def main():
    data = Path(sys.argv[1])
    data.mkdir(parents=True, exist_ok=True)
    summary = []
    selfChecks(summary)
    diodeChart(data, summary)
    responseChart(data, summary)
    toneChart(data, summary)
    splitChart(data, summary)
    waveformChart(data, summary)
    testValues(summary)
    (data / "summary.txt").write_text("\n".join(summary) + "\n")


if __name__ == "__main__":
    main()
