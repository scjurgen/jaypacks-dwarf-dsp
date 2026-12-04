"""Analysis of a recorded exponential (log) sweep: deconvolution, frequency response, harmonics, SNR.

Method (Farina 2000, AES preprint 5093): the recording is divided in the frequency domain by
the spectrum of the ideal sweep, H = R S* / (|S|^2 + eps), with eps tiny inside [f0, f1],
rising as a raised cosine over c_edgeOctaves below f0 and above f1 to the peak of |S|^2. A
regularisation that jumps at f0 acts as a brick-wall band edge: its ringing at f0 decays as
1 / t on both sides of the IR, and a window of 0.5 s lost up to 1.3 dB below 2 f0, 1.1 dB
at 2 f0 and 0.2 dB at 4 f0 (sweep from 20 Hz). The result is the impulse response of the chain: the linear IR at the lag
where the sweep starts in the recording, and the IR of harmonic n earlier by

    dt_n = T ln(n) / ln(f1 / f0)

because the n-th harmonic of an exponential sweep is the sweep itself, dt_n earlier. The
sweep and every harmonic spend the same time per hertz at a given frequency F (T / (F ln(f1 /
f0))), so the spectrum of the n-th harmonic IR at F = n f is the amplitude of harmonic n of a
fundamental at f relative to the sweep's amplitude; divided by the linear response at f it is
the harmonic relative to the fundamental, with no further correction.

The ideal sweep is the continuous one that siggen samples (plugins/siggen/SigGenPedal.h):
frequency f0 (f1 / f0)^(t / T), phase 2 pi f0 T / L (exp(t L / T) - 1), L = ln(f1 / f0),
synthesised at the recording rate. siggen accumulates its phase per sample (a left Riemann
sum), which lags the integral by half a generator sample at every frequency: a constant
delay of 10 us at 48 kHz, invisible in magnitudes. siggen's sweep starts at phase 0 instead
of the synchronized phase of Novak et al. (2015), so the harmonic IRs carry a constant phase
rotation; only their magnitudes are used.

Windows around each IR start s_n = p - dt_n (p the linear IR's peak) split the time axis
without overlap: window n begins min(c_preMaxS, half the gap to harmonic n + 1) before s_n
(the band edges ring before the IR as well; 100 ms keep the response within 0.005 dB from
1.5 f0 on) and ends where window n - 1 begins; the linear window ends c_linearWindowS after p.
Half-Hann fades over the part before s_n and over the last c_fadeFraction. Values are read at
24 points per octave as the mean power of the bins within 1/48 octave of the point (linear
interpolation where no bin falls in it).

Impulse response (IR mode): the linear IR of every channel from c_preMaxS (or half the gap
to harmonic 2) before the peak of the louder channel to the last lag at which the whole sweep
overlaps the recording (the tail after the sweep sets the length), with the same fades. Both
channels share the time reference, so their relative delay stays. Its unit is the chain's
gain: the division uses the sweep at the generator's amplitude.

SNR: the linear response's power against the power of the deconvolved output in a window of
the same length and shape that holds no IR (after the linear window, at lags where the whole
sweep overlaps the recording). It is the SNR of the measurement: it grows with the sweep time
and the level.
"""

import math
import re

import numpy as np

c_pointsPerOctave = 24
c_linearWindowS = 0.5
c_preMaxS = 0.1
c_edgeOctaves = 1.0
c_noiseGapS = 0.1
c_fadeFraction = 0.1
c_epsInBand = 1e-8
c_maxHarmonic = 9


def parse_distortion_mode(text):
    """'SNR' -> ('snr', None); 'harmonics-N' (N from 2 to c_maxHarmonic) -> ('harmonics', N).
    Raises ValueError for anything else."""
    if text == "SNR":
        return "snr", None
    match = re.fullmatch(r"harmonics-(\d+)", text)
    if match and 2 <= int(match.group(1)) <= c_maxHarmonic:
        return "harmonics", int(match.group(1))
    raise ValueError(f"'{text}': expected SNR or harmonics-N with N from 2 to {c_maxHarmonic}")


def ideal_sweep(f0, f1, sweep_time, fs, amplitude=1.0):
    """The continuous exponential sweep sampled at fs, length round(sweep_time fs)."""
    log_ratio = math.log(f1 / f0)
    t = np.arange(int(round(sweep_time * fs))) / fs
    phase = 2.0 * math.pi * f0 * sweep_time / log_ratio * np.expm1(t * log_ratio / sweep_time)
    return amplitude * np.sin(phase)


def harmonic_offsets(f0, f1, sweep_time, count):
    """dt_n in seconds for n = 1 .. count (dt_1 = 0)."""
    log_ratio = math.log(f1 / f0)
    return [sweep_time * math.log(n) / log_ratio for n in range(1, count + 1)]


def log_points(fmin, fmax):
    """Frequencies from fmin to fmax (inclusive where it falls on the grid), c_pointsPerOctave per octave."""
    count = int(math.floor(c_pointsPerOctave * math.log2(fmax / fmin) + 1e-9)) + 1
    return fmin * 2.0 ** (np.arange(count) / c_pointsPerOctave)


def deconvolve(recording, sweep, f0, f1, fs):
    """Impulse response of one channel, length nfft (negative lags wrap to the end)."""
    nfft = 1 << int(math.ceil(math.log2(len(recording) + len(sweep))))
    spectrum_r = np.fft.rfft(recording, nfft)
    spectrum_s = np.fft.rfft(sweep, nfft)
    power = np.abs(spectrum_s) ** 2
    freqs = np.fft.rfftfreq(nfft, 1.0 / fs)
    with np.errstate(divide="ignore"):
        below = np.clip(np.log2(f0 / freqs) / c_edgeOctaves, 0.0, 1.0)
        above = np.clip(np.log2(freqs / f1) / c_edgeOctaves, 0.0, 1.0)
    edge = np.maximum(0.5 - 0.5 * np.cos(np.pi * below), 0.5 - 0.5 * np.cos(np.pi * above))
    eps = (c_epsInBand + edge) * np.max(power)
    return np.fft.irfft(spectrum_r * np.conj(spectrum_s) / (power + eps), nfft)


def window_segment(ir, start, pre, post):
    """Samples ir[start - pre : start + post] (circular) with half-Hann fades over the pre part
    and over the last c_fadeFraction of the post part."""
    indices = (np.arange(-pre, post) + start) % len(ir)
    segment = ir[indices].copy()
    if pre > 0:
        segment[:pre] *= 0.5 - 0.5 * np.cos(np.pi * np.arange(pre) / pre)
    fade = max(1, int(post * c_fadeFraction))
    segment[-fade:] *= 0.5 + 0.5 * np.cos(np.pi * np.arange(1, fade + 1) / fade)
    return segment


def band_power(segment, fs, points):
    """Mean power |FFT|^2 of the segment within 1/48 octave of each point."""
    nfft = 1 << int(math.ceil(math.log2(max(len(segment), int(fs)) * 2)))
    power = np.abs(np.fft.rfft(segment, nfft)) ** 2
    freqs = np.fft.rfftfreq(nfft, 1.0 / fs)
    half = 2.0 ** (1.0 / (2 * c_pointsPerOctave))
    result = np.empty(len(points))
    for i, f in enumerate(points):
        lo, hi = np.searchsorted(freqs, [f / half, f * half])
        result[i] = np.mean(power[lo:hi]) if hi > lo else np.interp(f, freqs, power)
    return result


def to_db(power):
    with np.errstate(divide="ignore"):
        return 10.0 * np.log10(power)


def analyse_channel(recording, f0, f1, sweep_time, fs, amplitude, points, harmonics=0, snr=False):
    """Response of one channel at the points: dict with 'level_db' (gain in dB, not
    normalised), 'peak' (lag of the linear IR in samples), and per option 'h<n>_db' (relative
    to the fundamental, NaN where n f > f1 or n f >= fs / 2) or 'snr_db'."""
    sweep = ideal_sweep(f0, f1, sweep_time, fs, amplitude)
    ir = deconvolve(np.asarray(recording, dtype=np.float64), sweep, f0, f1, fs)
    peak = int(np.argmax(np.abs(ir[: len(recording)])))
    count = max(harmonics, 1)
    # offsets[k] is dt_(k + 1) in samples; pres[k] the part of window k + 1 before its IR
    offsets = [int(round(dt * fs)) for dt in harmonic_offsets(f0, f1, sweep_time, count + 1)]
    pre_max = int(round(c_preMaxS * fs))
    pres = [min(pre_max, (offsets[k + 1] - offsets[k]) // 2) for k in range(count)]
    linear_length = int(round(c_linearWindowS * fs))
    linear = band_power(window_segment(ir, peak, pres[0], linear_length), fs, points)
    result = {"level_db": to_db(linear), "peak": peak}
    for n in range(2, harmonics + 1):
        post = offsets[n - 1] - offsets[n - 2] - pres[n - 2]
        segment = window_segment(ir, peak - offsets[n - 1], pres[n - 1], post)
        harmonic = band_power(segment, fs, points * n)
        valid = (points * n <= f1) & (points * n < fs / 2)
        result[f"h{n}_db"] = np.where(valid, to_db(harmonic) - to_db(linear), np.nan)
    if snr:
        # lags where the whole sweep overlaps the recording end at len(recording) - len(sweep)
        start = peak + linear_length + int(round(c_noiseGapS * fs))
        if start + linear_length > len(recording) - len(sweep):
            raise ValueError("the recording is too short after the sweep for a noise window")
        noise = band_power(window_segment(ir, start, pres[0], linear_length), fs, points)
        result["snr_db"] = to_db(linear) - to_db(noise)
    return result


def impulse_response(recording, f0, f1, sweep_time, fs, amplitude):
    """The linear IR of each channel (frames x channels) and the index of the peak in it (the
    number of samples before the peak)."""
    data = np.asarray(recording, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, np.newaxis]
    sweep = ideal_sweep(f0, f1, sweep_time, fs, amplitude)
    irs = [deconvolve(data[:, c], sweep, f0, f1, fs) for c in range(data.shape[1])]
    valid = len(data) - len(sweep)
    peak = int(np.argmax(np.max([np.abs(ir[:valid]) for ir in irs], axis=0)))
    offsets = [int(round(dt * fs)) for dt in harmonic_offsets(f0, f1, sweep_time, 2)]
    pre = min(int(round(c_preMaxS * fs)), offsets[1] // 2)
    post = valid - peak
    if post <= 0:
        raise ValueError("the recording ends before the impulse response")
    return np.stack([window_segment(ir, peak, pre, post) for ir in irs], axis=1), pre


def write_ir_csv(path, ir, fs, peak_index):
    """time_s (0 at the peak) and amplitude (_l and _r for two channels)."""
    names = ["amplitude"] if ir.shape[1] == 1 else ["amplitude_l", "amplitude_r"]
    lines = [",".join(["time_s"] + names)]
    for i, row in enumerate(ir):
        lines.append(",".join([f"{(i - peak_index) / fs:.6f}"] + [f"{v:.9g}" for v in row]))
    with open(path, "w", encoding="ascii") as handle:
        handle.write("\n".join(lines) + "\n")


def reference_frequency(fmin, fmax):
    """1 kHz, clamped into the sweep range."""
    return min(max(1000.0, fmin), fmax)


def analyse(recording, f0, f1, sweep_time, fs, amplitude, harmonics=0, snr=False):
    """All channels (frames x channels). Returns (points, columns, gains): columns is a dict
    name -> values in csv order (level normalised to 0 dB at reference_frequency(), names with
    _l/_r for two channels), gains the unnormalised gain at the reference per channel in dB."""
    data = np.asarray(recording, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, np.newaxis]
    points = log_points(f0, f1)
    reference = reference_frequency(f0, f1)
    per_channel = [analyse_channel(data[:, c], f0, f1, sweep_time, fs, amplitude, points, harmonics, snr)
                   for c in range(data.shape[1])]
    gains = [float(np.interp(math.log(reference), np.log(points), r["level_db"])) for r in per_channel]
    suffixes = [""] if len(per_channel) == 1 else ["_l", "_r"]
    names = ["level_db"] + [f"h{n}_db" for n in range(2, harmonics + 1)] + (["snr_db"] if snr else [])
    columns = {}
    for name in names:
        for suffix, r, gain in zip(suffixes, per_channel, gains):
            columns[name + suffix] = r[name] - gain if name == "level_db" else r[name]
    return points, columns, gains


def write_csv(path, points, columns):
    """frequency_hz and the columns; NaN cells stay empty."""
    lines = [",".join(["frequency_hz"] + list(columns))]
    for i, f in enumerate(points):
        cells = [f"{f:.3f}"] + ["" if math.isnan(v[i]) else f"{v[i]:.3f}" for v in columns.values()]
        lines.append(",".join(cells))
    with open(path, "w", encoding="ascii") as handle:
        handle.write("\n".join(lines) + "\n")
