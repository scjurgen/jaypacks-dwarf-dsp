#!/usr/bin/env python3
"""Static analysis of the gain stages of an AB763 Twin Reverb (vibrato channel) with Koren's tube models.

Targets for the overdrive of Jays Twin: the operating point, small-signal gain and headroom of every stage, the
static transfer curves, where each stage starts to distort (1 % THD of a 440 Hz sine) against the volume knob, the
harmonics of a triode stage against the current atan drive, and the time constants behind the bias shift.

Circuit values: R. Robinette, AB763 Twin Reverb layout V2.18 (see documentation/JaysTwin/README.md, "Overdrive").
Tube models: N. Koren, "Improved vacuum-tube models for SPICE simulations", Glass Audio 8(5), 1996, parameters from
his tube library (12AX7, 12AT7, 6L6GC). Grid current: Koren's RGI in series with an ideal diode (his diode model is
IS = 1 nA, so the knee near 0 V is ignored here).

Simplifications, each named where it is used: cathodes bypassed (audio frequencies; the cathode capacitors are a
slow state, listed among the time constants), coupling capacitors as ideal at 440 Hz except the phase inverter's
1 nF, AC load lines through the operating point, screens of the 6L6GC at their supply (no screen resistor drop, no
sag), an ideal output transformer, the long-tailed pair driven by the difference of its grids, the feedback taken
as 47 / (820 + 47) of the 4 ohm secondary.

Usage: twin_stages.py <output dir>   (numpy only; writes jt_od_*.txt for documentation/Plot/PyConPlot.py and
twin_stages_summary.txt)
"""
import math
import sys

import numpy as np

# --- Koren models (Tube.lib) -----------------------------------------------------------------------------------

TRIODES = {
    "12AX7": dict(mu=100.0, ex=1.4, kg1=1060.0, kp=600.0, kvb=300.0, rgi=2000.0),
    "12AT7": dict(mu=60.0, ex=1.35, kg1=460.0, kp=300.0, kvb=300.0, rgi=2000.0),
}
PENTODE_6L6GC = dict(mu=8.7, ex=1.35, kg1=1460.0, kg2=4500.0, kp=48.0, kvb=12.0, rgi=1000.0)


def triode_ip(vp, vgk, t):
    """Plate current (A) of a Koren triode at plate-cathode vp and grid-cathode vgk (V)."""
    if vp <= 0.0:
        return 0.0
    e1 = vp / t["kp"] * np.logaddexp(0.0, t["kp"] * (1.0 / t["mu"] + vgk / math.sqrt(t["kvb"] + vp * vp)))
    return 2.0 * e1 ** t["ex"] / t["kg1"] if e1 > 0.0 else 0.0


def pentode_ip(vp, vgk, vg2, p):
    """Plate current (A) of a Koren pentode (screen at vg2)."""
    if vp <= 0.0:
        return 0.0
    e1 = vg2 / p["kp"] * np.logaddexp(0.0, (1.0 / p["mu"] + vgk / vg2) * p["kp"])
    return 2.0 * e1 ** p["ex"] / p["kg1"] * math.atan(vp / p["kvb"]) if e1 > 0.0 else 0.0


def bisect(f, lo, hi, iterations=60):
    """Root of an increasing f in [lo, hi]."""
    for _ in range(iterations):
        mid = 0.5 * (lo + hi)
        if f(mid) < 0.0:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


# --- circuit values (Robinette, AB763 Twin Reverb layout V2.18) -------------------------------------------------

B_PLATES, B_SCREENS, B_PI, B_PREAMP = 460.0, 458.0, 450.0, 410.0
BIAS = -52.0
RAA, R_LOAD = 2000.0, 4.0          # OT 125A29A 2k:4 ohm, 2x12 8 ohm in parallel
R_NFB, R_NFB_TAIL = 820.0, 47.0
F_TEST = 440.0

# tone stack and volume (vibrato channel)
STACK = dict(r1=250e3, r2=250e3, r3=10e3, r4=100e3, c1=250e-12, c2=0.1e-6, c3=0.047e-6)
R_VOLUME = 1e6


def audio_taper(p):
    """Same law as audioTaper() in dsp/Filters/FenderToneStack.h: 10 % at mid travel."""
    return (81.0 ** p - 1.0) / 80.0


def tone_stack(f, treble, mid, bass, r_in, g_load):
    """Voltage transfer and input impedance of the TMB stack (nodes as in derive_tonestack.py of JaysBman)."""
    s = 2j * math.pi * f
    t, m, l = audio_taper(treble), audio_taper(mid), audio_taper(bass)
    st = STACK
    r_a, r_o = max((1 - t) * st["r1"], 1.0), max(t * st["r1"], 1.0)
    r_b = max(l * st["r2"], 1.0)
    r_mg, r_md = max(m * st["r3"], 1.0), max((1 - m) * st["r3"], 1.0)
    # unknowns X A O B C D W
    n = 7
    y = np.zeros((n, n), complex)
    rhs = np.zeros(n, complex)
    X, A, O, B, C, D, W = range(7)

    def admit(i, j, g):
        y[i, i] += g
        if j is not None:
            y[j, j] += g
            y[i, j] -= g
            y[j, i] -= g

    admit(X, None, 1.0 / r_in)
    rhs[X] = 1.0 / r_in
    admit(X, A, s * st["c1"])
    admit(A, O, 1.0 / r_a)
    admit(O, B, 1.0 / r_o)
    admit(X, C, 1.0 / st["r4"])
    admit(C, B, s * st["c2"])
    admit(B, D, 1.0 / r_b)
    admit(C, W, s * st["c3"])
    admit(W, None, 1.0 / r_mg)
    admit(W, D, 1.0 / r_md)
    admit(O, None, g_load)
    v = np.linalg.solve(y, rhs)
    i_in = (1.0 - v[X]) / r_in
    z_in = v[X] / i_in
    return v[O], z_in


# --- stages ---------------------------------------------------------------------------------------------------


class TriodeStage:
    """Common-cathode stage, cathode bypassed; the static curve maps the open-circuit grid drive to the plate swing."""

    def __init__(self, name, tube, b, rp, rk, r_ac, r_source):
        self.name, self.t, self.b, self.rp, self.rk = name, TRIODES[tube], b, rp, rk
        self.r_ac, self.r_source = r_ac, r_source
        self.ip0 = bisect(lambda i: i - triode_ip(b - i * rp - i * rk, -i * rk, self.t), 0.0, b / rp)
        self.vk0 = self.ip0 * rk
        self.vp0 = b - self.ip0 * rp

    def grid(self, v_drive):
        """Grid-cathode voltage for an open-circuit drive: grid current through RGI loads the source above 0 V."""
        vgk = -self.vk0 + v_drive
        if vgk > 0.0:
            vgk *= self.t["rgi"] / (self.t["rgi"] + self.r_source)
        return vgk

    def plate(self, v_drive):
        vgk = self.grid(v_drive)
        vmax = self.vp0 + self.ip0 * self.r_ac
        return bisect(lambda vp: triode_ip(vp - self.vk0, vgk, self.t) - self.ip0 - (self.vp0 - vp) / self.r_ac,
                      0.0, vmax)

    def out(self, v_drive):
        return self.plate(v_drive) - self.vp0

    def gain(self):
        h = 1e-3
        return (self.out(h) - self.out(-h)) / (2 * h)

    def plate_resistance(self):
        h = 1e-2
        vpk = self.vp0 - self.vk0
        di = triode_ip(vpk + h, -self.vk0, self.t) - triode_ip(vpk - h, -self.vk0, self.t)
        return 2 * h / di


class PowerAmp:
    """Long-tailed-pair phase inverter (12AT7) and push-pull 4 x 6L6GC, open loop and with the global feedback."""

    R_PLATE_A, R_PLATE_B = 82e3, 100e3    # input side 82k (assumed, see README), inverting side 100k
    R_CATH, R_TAIL = 470.0, 22e3
    R_POWER_GRID = 220e3

    def __init__(self):
        self.t = TRIODES["12AT7"]
        self.rac_a = 1.0 / (1.0 / self.R_PLATE_A + 1.0 / self.R_POWER_GRID)
        self.rac_b = 1.0 / (1.0 / self.R_PLATE_B + 1.0 / self.R_POWER_GRID)
        self.s0 = bisect(lambda s: s - sum(self._side_dc(s)), 0.0, 2 * B_PI / self.R_PLATE_A)
        self.ia0, self.ib0 = self._side_dc(self.s0)
        self.va0 = B_PI - self.ia0 * self.R_PLATE_A
        self.vb0 = B_PI - self.ib0 * self.R_PLATE_B
        self.vgk0 = -self.s0 * self.R_CATH
        self.beta = R_NFB_TAIL / (R_NFB + R_NFB_TAIL)
        self.sec_per_x = math.sqrt(RAA * R_LOAD) / 2.0
        self.idle = self._power_x_fixed(0.0, 0.0)

    def _cathode(self, s):
        return s * (self.R_CATH + self.R_TAIL + R_NFB_TAIL)

    def _side_dc(self, s):
        vgk = -s * self.R_CATH
        vk = self._cathode(s)
        ia = bisect(lambda i: i - triode_ip(B_PI - i * self.R_PLATE_A - vk, vgk, self.t), 0.0, B_PI / self.R_PLATE_A)
        ib = bisect(lambda i: i - triode_ip(B_PI - i * self.R_PLATE_B - vk, vgk, self.t), 0.0, B_PI / self.R_PLATE_B)
        return ia, ib

    def _plate(self, vgk, vk, i0, v0, rac):
        vmax = v0 + i0 * rac
        return bisect(lambda vp: triode_ip(vp - vk, vgk, self.t) - i0 - (v0 - vp) / rac, 0.0, vmax)

    def pi_out(self, v_diff):
        """Plate swings (A, B) for a difference v_diff between grid A and grid B (static, tail current solved)."""

        def sides(s):
            vk = self._cathode(s)
            dvk = vk - self._cathode(self.s0)
            vga = self.vgk0 + v_diff - dvk
            vgb = self.vgk0 - dvk
            va = self._plate(vga, vk, self.ia0, self.va0, self.rac_a)
            vb = self._plate(vgb, vk, self.ib0, self.vb0, self.rac_b)
            ia = self.ia0 + (self.va0 - va) / self.rac_a
            ib = self.ib0 + (self.vb0 - vb) / self.rac_b
            return va, vb, ia + ib

        s = bisect(lambda s: s - sides(s)[2], 0.0, 4 * self.s0)
        va, vb, _ = sides(s)
        return va - self.va0, vb - self.vb0

    def _power_x_fixed(self, drive1, drive2):
        """Push-pull current difference x = I1 - I2 for grid drives (two tubes per side, ideal OT)."""
        p = PENTODE_6L6GC
        rq = RAA / 4.0

        def grid(d):
            vg = BIAS + d
            return vg * p["rgi"] / (p["rgi"] + 30e3) if vg > 0.0 else vg   # source ~ PI plate (assumed 30k)

        g1, g2 = grid(drive1), grid(drive2)
        f = lambda x: x - 2.0 * pentode_ip(B_PLATES - rq * x, g1, B_SCREENS, p) + 2.0 * pentode_ip(
            B_PLATES + rq * x, g2, B_SCREENS, p)
        return bisect(f, -B_PLATES / rq, B_PLATES / rq)

    def open_loop(self, v_diff):
        """Secondary voltage for a PI grid difference, no feedback."""
        da, db = self.pi_out(v_diff)
        return (self._power_x_fixed(-da, -db) - self.idle) * self.sec_per_x

    def build(self, span=12.0, points=241):
        self.grid_v = np.linspace(-span, span, points)
        self.grid_out = np.array([self.open_loop(v) for v in self.grid_v])

    def open_tab(self, v):
        return float(np.interp(v, self.grid_v, self.grid_out))

    def closed(self, v_in):
        """Secondary voltage with the feedback: v = G(v_in - beta v), G increasing (sign chosen negative)."""
        sign = 1.0 if self.open_tab(1.0) > 0 else -1.0
        lo, hi = self.grid_out.min(), self.grid_out.max()
        return bisect(lambda v: v - self.open_tab(v_in - sign * self.beta * v), lo, hi)


# --- THD through a static curve -------------------------------------------------------------------------------


def harmonics(curve, amplitude, n=256, count=9):
    x = amplitude * np.sin(2 * math.pi * np.arange(n) / n)
    y = np.array([curve(v) for v in x])
    spec = np.abs(np.fft.rfft(y - y.mean())) / (n / 2)
    return spec[1:count + 1]


def thd(curve, amplitude):
    h = harmonics(curve, amplitude)
    return math.sqrt(float(np.sum(h[1:] ** 2))) / max(h[0], 1e-30)


def amplitude_for_thd(curve, target, lo=1e-3, hi=100.0):
    """Smallest drive amplitude (log bisection) that reaches the THD target."""
    for _ in range(40):
        mid = math.sqrt(lo * hi)
        if thd(curve, mid) < target:
            lo = mid
        else:
            hi = mid
    return math.sqrt(lo * hi)


def db(x):
    return 20.0 * math.log10(max(abs(x), 1e-12))


# --- the chain --------------------------------------------------------------------------------------------------


def main(out_dir):
    summary = []
    say = summary.append

    v2a = TriodeStage("V2A", "12AX7", B_PREAMP, 100e3, 1.5e3, r_ac=100e3, r_source=68e3)
    rout_v2a = 1.0 / (1.0 / v2a.plate_resistance() + 1.0 / 100e3)
    h_stack, z_stack = tone_stack(F_TEST, 0.5, 0.5, 0.5, rout_v2a, 1.0 / R_VOLUME)
    v2a.r_ac = 1.0 / (1.0 / 100e3 + 1.0 / abs(z_stack))
    # V2B: cathode 820 shared with the idle V1B (DC: 1640 each); AC load 100k || 3.3M mix path || 500 pF send
    v2b = TriodeStage("V2B", "12AX7", B_PREAMP, 100e3, 1640.0, r_ac=88e3, r_source=250e3)
    rout_v2b = 1.0 / (1.0 / v2b.plate_resistance() + 1.0 / 100e3)
    # dry path to V4B: 3.3M into 220k grid leak || 470k reverb attenuation (Reverb at 0)
    z_node = 1.0 / (1.0 / 220e3 + 1.0 / 470e3)
    k_dry = z_node / (3.3e6 + z_node + rout_v2b)
    v4b = TriodeStage("V4B", "12AX7", B_PREAMP, 100e3, 1640.0, r_ac=81e3,
                      r_source=1.0 / (1.0 / 3.3e6 + 1.0 / z_node))
    rout_v4b = 1.0 / (1.0 / v4b.plate_resistance() + 1.0 / 100e3)
    # channel mix: 220k from V4B, 220k to the idle V1B plate (same output resistance): half the voltage
    k_mix = 0.5
    r_thev = (220e3 + rout_v4b) / 2.0
    fc_pi = 1.0 / (2 * math.pi * (1e6 + r_thev) * 1e-9)
    k_pi = k_mix * 1e6 / (1e6 + r_thev) * (F_TEST / fc_pi) / math.sqrt(1 + (F_TEST / fc_pi) ** 2)

    amp = PowerAmp()
    amp.build()

    say("AB763 Twin Reverb, vibrato channel, Koren models, 440 Hz, tone stack 5/5/5, Reverb 0")
    for st in (v2a, v2b, v4b):
        say(f"{st.name}: Ip {st.ip0 * 1e3:.3f} mA, Vp {st.vp0:.1f} V (to ground), Vk {st.vk0:.2f} V, rp {st.plate_resistance() / 1e3:.1f} k, "
            f"AC load {st.r_ac / 1e3:.0f} k, gain {abs(st.gain()):.1f} ({db(st.gain()):.1f} dB), "
            f"swing to cutoff +{st.ip0 * st.r_ac:.0f} V")
    say(f"tone stack at 440 Hz with V2A's output resistance {rout_v2a / 1e3:.1f} k and the 1M volume pot: "
        f"{db(h_stack):.1f} dB, input impedance {abs(z_stack) / 1e3:.0f} k")
    say(f"dry path V2B -> V4B grid: {db(k_dry):.1f} dB; V4B -> PI grid (mix, 1 nF, 1M): {db(k_pi):.1f} dB, "
        f"highpass {fc_pi:.0f} Hz")
    say(f"PI: Ia {amp.ia0 * 1e3:.3f} mA, Ib {amp.ib0 * 1e3:.3f} mA, Va {amp.va0:.1f} V, Vb {amp.vb0:.1f} V, "
        f"Vk {amp._cathode(amp.s0):.1f} V, Vgk {amp.vgk0:.2f} V; feedback fraction {amp.beta:.4f}")
    g_open = (amp.open_tab(0.05) - amp.open_tab(-0.05)) / 0.1
    g_closed = (amp.closed(0.05) - amp.closed(-0.05)) / 0.1
    say(f"PI + power: open-loop gain {abs(g_open):.1f} ({db(g_open):.1f} dB) PI grid -> 4 ohm, closed loop "
        f"{abs(g_closed):.2f} ({db(g_closed):.1f} dB), loop gain {db(1 + abs(g_open) * amp.beta):.1f} dB")
    vmax = max(abs(amp.grid_out.min()), abs(amp.grid_out.max()))
    say(f"largest secondary swing {vmax:.1f} V peak = {vmax ** 2 / (2 * R_LOAD):.0f} W into 4 ohm (static, no sag, "
        "screens at their supply)")

    # 1 % and 10 % THD points of each stage, referred to its own grid and to the guitar input
    curves = {
        "V2A": v2a.out,
        "V2B": v2b.out,
        "V4B": v4b.out,
        "PI + power, open loop": amp.open_tab,
        "PI + power, with feedback": amp.closed,
    }
    onset = {name: amplitude_for_thd(c, 0.01) for name, c in curves.items()}
    driven = {name: amplitude_for_thd(c, 0.10) for name, c in curves.items()}
    for name in curves:
        say(f"{name}: 1 % THD at {onset[name]:.3g} V peak at its grid, 10 % at {driven[name]:.3g} V")

    # the phase inverter alone, and where its swing reaches the power grids' bias (grid current from there on)
    pi_a = lambda v: amp.pi_out(v)[0]
    pi_onset, pi_driven = amplitude_for_thd(pi_a, 0.01), amplitude_for_thd(pi_a, 0.10)
    pi_to_grid = bisect(lambda v: abs(pi_a(-v)) - abs(BIAS), 0.0, 20.0)
    say(f"PI alone (plate A): 1 % THD at {pi_onset:.3g} V peak at its grid, 10 % at {pi_driven:.3g} V; its swing "
        f"reaches the power grids' bias ({-BIAS:.0f} V) at {pi_to_grid:.3g} V: the power tubes clip first")

    # gain from the guitar input to each grid, by volume
    def to_grids(vol10):
        frac = audio_taper(vol10 / 10.0)
        to_v2b = abs(v2a.gain()) * abs(h_stack) * frac
        to_v4b = to_v2b * abs(v2b.gain()) * k_dry
        to_pi = to_v4b * abs(v4b.gain()) * k_pi
        return to_v2b, to_v4b, to_pi

    def input_levels(vol10, points):
        to_v2b, to_v4b, to_pi = to_grids(vol10)
        return {"V2A": points["V2A"], "V2B": points["V2B"] / to_v2b, "V4B": points["V4B"] / to_v4b,
                "PI + power (feedback)": points["PI + power, with feedback"] / to_pi}

    with open(f"{out_dir}/jt_od_levels.txt", "w") as f:
        for label, points in (("1 %", onset), ("10 %", driven)):
            f.write(f'@New plot: title="Guitar level (440 Hz) for {label} THD per stage" '
                    'labelx="volume knob" labely="dBV peak at the input" miny=-60 maxy=20\n')
            rows = {vol10: input_levels(vol10, points) for vol10 in range(1, 11)}
            for name in rows[1]:
                f.write(f"#{name}\n")
                for vol10 in range(1, 11):
                    f.write(f"{vol10} {db(rows[vol10][name]):.3f}\n")
    for label, points in (("1 %", onset), ("10 %", driven)):
        for vol10 in (3, 5, 7, 10):
            order = sorted(input_levels(vol10, points).items(), key=lambda kv: kv[1])
            say(f"volume {vol10}: {label} THD first in " + ", then ".join(f"{k} ({v * 1e3:.0f} mV)" for k, v in order))

    # static curves
    with open(f"{out_dir}/jt_od_stages.txt", "w") as f:
        f.write('@New plot: title="12AX7 stages: plate swing against grid drive" labelx="grid drive (V)" '
                'labely="plate swing (V)"\n')
        for st in (v2a, v2b, v4b):
            f.write(f"#{st.name}\n")
            for v in np.linspace(-6, 6, 241):
                f.write(f"{v:.4f} {st.out(v):.4f}\n")
        f.write('@New plot: title="Phase inverter and power amp: 4 ohm secondary against PI grid" '
                'labelx="PI grid drive (V)" labely="secondary (V)"\n')
        f.write("#open loop\n")
        for v, o in zip(amp.grid_v, amp.grid_out):
            f.write(f"{v:.4f} {o:.4f}\n")
        f.write("#with feedback\n")
        for v in np.linspace(-12, 12, 241):
            f.write(f"{v:.4f} {amp.closed(v):.4f}\n")

    # harmonics against level: V2B model against the current atan drive at gain 7 (d = 10^(36/20 * 0.7))
    d7 = 10 ** (36.0 / 20.0 * 0.7)
    atan_curve = lambda x: math.atan(d7 * x) / math.atan(d7)
    atan_onset = amplitude_for_thd(atan_curve, 0.01)
    with open(f"{out_dir}/jt_od_harmonics.txt", "w") as f:
        f.write('@New plot: title="2nd and 3rd harmonic against drive (0 dB = 1 % THD)" '
                'labelx="drive re 1 % THD (dB)" labely="dB re fundamental" miny=-80 maxy=0\n')
        rel = np.arange(-20.0, 30.1, 1.0)
        for label, curve, ref in (("V2B 12AX7", v2b.out, onset["V2B"]), ("atan gain 7", atan_curve, atan_onset)):
            h = [harmonics(curve, ref * 10 ** (r / 20.0)) for r in rel]
            f.write(f"#{label} H2\n")
            for r, hh in zip(rel, h):
                f.write(f"{r:.1f} {max(db(hh[1] / hh[0]), -80.0):.2f}\n")
            f.write(f"#{label} H3\n")
            for r, hh in zip(rel, h):
                f.write(f"{r:.1f} {max(db(hh[2] / hh[0]), -80.0):.2f}\n")
    for r in (0.0, 10.0, 20.0):
        hv = harmonics(v2b.out, onset["V2B"] * 10 ** (r / 20))
        ha = harmonics(atan_curve, atan_onset * 10 ** (r / 20))
        say(f"{r:+.0f} dB over the 1 % point: V2B H2 {db(hv[1] / hv[0]):.1f} dB, H3 {db(hv[2] / hv[0]):.1f} dB; "
            f"atan gain 7 H2 {db(ha[1] / ha[0]):.1f} dB, H3 {db(ha[2] / ha[0]):.1f} dB")

    # time constants of the states that make the response dynamic
    tau = [
        ("V2A cathode, 1.5k x 25 uF", 1.5e3 * 25e-6),
        ("V2B and V4B cathodes, 820 x 25 uF (shared)", 820 * 25e-6),
        ("V4B input, 22 nF through 3.3M + 220k (discharge)", 22e-9 * (3.3e6 + 220e3)),
        ("PI input, 1 nF through 1M + source", 1e-9 * (1e6 + r_thev)),
        ("power grids, 100 nF through 220k (discharge)", 100e-9 * 220e3),
        ("power grids, 100 nF through 1.5k + RGI 1k + PI plate ~30k (charge)", 100e-9 * (1.5e3 + 1e3 + 30e3)),
    ]
    for name, t in tau:
        say(f"tau {name}: {t * 1e3:.1f} ms")

    with open(f"{out_dir}/twin_stages_summary.txt", "w") as f:
        f.write("\n".join(summary) + "\n")
    print("\n".join(summary))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else ".")
