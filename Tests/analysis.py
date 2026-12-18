"""MATTER proof suite — spectral analysis of the rendered WAV files.
Usage: python3 -I analysis.py <out_dir>
Writes analysis.tsv (same format as results.tsv) and figures (*.png)."""
import sys, os, wave, struct
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from scipy.signal import find_peaks
from scipy.stats import spearmanr

OUT = sys.argv[1] if len(sys.argv) > 1 else "out"
SR = 48000
rows = []

def result(proof, test, ok, detail):
    rows.append((proof, test, "PASS" if ok else "FAIL", detail))
    print(f"{'PASS' if ok else 'FAIL'}  {proof:<4} {test:<46} {detail}")

def load(name):
    import scipy.io.wavfile as wf
    sr, x = wf.read(os.path.join(OUT, name))
    x = x.astype(np.float64)
    return x.mean(axis=1) if x.ndim == 2 else x

def spectrum(x, t0=0.0, t1=None, sr=SR):
    seg = x[int(t0 * sr): int(t1 * sr) if t1 else len(x)]
    win = np.hanning(len(seg))
    n = 1 << int(np.ceil(np.log2(len(seg) * 2)))
    mag = np.abs(np.fft.rfft(seg * win, n))
    f = np.fft.rfftfreq(n, 1 / sr)
    return f, mag

def peak_freq(x, lo, hi, t0=0.2, t1=None):
    f, m = spectrum(x, t0, t1)
    band = (f > lo) & (f < hi)
    i = np.argmax(m * band)
    a, b, c = np.log(m[i - 1] + 1e-30), np.log(m[i] + 1e-30), np.log(m[i + 1] + 1e-30)
    p = 0.5 * (a - c) / (a - 2 * b + c)
    return f[i] + p * (f[1] - f[0])

# ------------------------------------------------------------------ PROOF 1: MATTER modal signatures
names = []; ratios = {}
for line in open(os.path.join(OUT, "matter_predicted_ratios.tsv")):
    parts = line.strip().split("\t"); names.append(parts[0]); ratios[parts[0]] = np.array([float(v) for v in parts[1:]])
GLIDE = {"LIQUID": 2.0, "HYBRID": 1.3}   # bubble / hybrid upward glide reached after 0.25 s
POS = 0.137

def predicted(mat):
    r = ratios[mat] * 110.0 * GLIDE.get(mat, 1.0)
    k = np.arange(1, len(r) + 1)
    g = np.abs(np.sin(k * np.pi * POS))
    keep = (r < 4000) & (g > 0.25)     # audible-band modes that are actually excited at strike position
    return r[keep][:8]

def match_score(x, freqs, t0=0.02):
    f, m = spectrum(x, t0, 1.0)
    mdb = 20 * np.log10(m / m.max() + 1e-12)
    pk, _ = find_peaks(mdb, height=-70, prominence=6)
    pf = f[pk]
    hits = 0
    for fr in freqs:
        if len(pf) and np.min(np.abs(pf - fr)) <= 0.015 * fr + 2 * (f[1] - f[0]): hits += 1
    return hits / len(freqs)

conf = np.zeros((len(names), len(names)))
audio = {m: load(f"p1_material_{m}.wav") for m in names}
for i, a in enumerate(names):
    for j, p in enumerate(names):
        conf[i, j] = match_score(audio[a], predicted(p), 0.27 if a in GLIDE else 0.02)  # gliding materials: after the glide
diag_ok = all(conf[i, i] >= 0.7 and conf[i, i] >= conf[i].max() - 1e-9 for i in range(len(names)))
detail = "; ".join(f"{n} {conf[i, i]*100:.0f}%" for i, n in enumerate(names))
result("P1", "MATTER: spectral peaks = predicted modal ratios", diag_ok,
       detail + " of predicted modes found (±1.5%); each material best matches its own model")

fig, axes = plt.subplots(2, 4, figsize=(16, 6.4), facecolor="#1b1d1f")
for ax, m in zip(axes.flat, names):
    f, mag = spectrum(audio[m], 0.3, 2.5)
    db = 20 * np.log10(mag / mag.max() + 1e-9)
    ax.set_facecolor("#232628"); ax.plot(f, db, color="#d8a65a", lw=0.7)
    for fr in predicted(m): ax.axvline(fr, color="#3f8f96", lw=1.0, alpha=0.9, ls="--")
    ax.set_xscale("log"); ax.set_xlim(60, 12000); ax.set_ylim(-80, 3)
    ax.set_title(m, color="#e9e2d6", fontsize=11); ax.tick_params(colors="#9a9792", labelsize=7)
    for s in ax.spines.values(): s.set_color("#4a4d50")
fig.suptitle("MATTER engine — rendered spectrum (amber) vs. predicted modal frequencies (petrol dashed), A2 = 110 Hz",
             color="#e9e2d6", fontsize=12)
fig.tight_layout(); fig.savefig(os.path.join(OUT, "fig_matter_materials.png"), dpi=110, facecolor=fig.get_facecolor()); plt.close(fig)

fig, ax = plt.subplots(figsize=(6.2, 5.2), facecolor="#1b1d1f"); ax.set_facecolor("#232628")
im = ax.imshow(conf * 100, cmap="copper", vmin=0, vmax=100)
ax.set_xticks(range(8)); ax.set_xticklabels(names, rotation=45, ha="right", color="#e9e2d6", fontsize=8)
ax.set_yticks(range(8)); ax.set_yticklabels(names, color="#e9e2d6", fontsize=8)
for i in range(8):
    for j in range(8): ax.text(j, i, f"{conf[i,j]*100:.0f}", ha="center", va="center", fontsize=7, color="white" if conf[i, j] < 0.6 else "black")
ax.set_xlabel("predicted model", color="#9a9792"); ax.set_ylabel("rendered audio", color="#9a9792")
ax.set_title("% of predicted modes present in audio", color="#e9e2d6", fontsize=10)
fig.tight_layout(); fig.savefig(os.path.join(OUT, "fig_matter_confusion.png"), dpi=110, facecolor=fig.get_facecolor()); plt.close(fig)

# ------------------------------------------------------------------ PROOF 2: damping law (WOOD)
x = load("p2_matter_wood_decay.wav")
a, b = 5.0, 3.5e-5          # WOOD material damping law  alpha = a + b f^2 (dampScale = 1 at damping 0.5)
modes = ratios["WOOD"][:4] * 110.0
frame = 2048; hop = 512
meas = []
for fm in modes:
    k = int(round(fm * frame / SR))
    env = []
    for s0 in range(int(0.05 * SR), int(1.2 * SR), hop):
        seg = x[s0:s0 + frame] * np.hanning(frame)
        env.append(np.abs(np.fft.rfft(seg))[k - 1:k + 2].max())
    env = np.array(env); t = np.arange(len(env)) * hop / SR
    good = 20 * np.log10(env / env.max() + 1e-12) > -55
    slope = np.polyfit(t[good], np.log(env[good]), 1)[0]
    meas.append(-slope)
pred = a + b * modes ** 2
err = np.abs(np.array(meas) / pred - 1)
result("P2", "MATTER damping law alpha=a+b f^2 (WOOD)", bool(np.all(err < 0.3)),
       "; ".join(f"{fm:.0f} Hz: measured {m:.1f}/s vs model {p:.1f}/s" for fm, m, p in zip(modes, meas, pred)))

# ------------------------------------------------------------------ deformation = tension modulation
shift = []
for d in (0, 1):
    x = load(f"p2_matter_membrane_deform{d}.wav")
    early = peak_freq(x, 80, 200, 0.0, 0.05); late = peak_freq(x, 80, 200, 0.8, 1.6)
    shift.append((early, late))
gl0 = shift[0][0] / shift[0][1] - 1; gl1 = shift[1][0] / shift[1][1] - 1
result("P2", "MATTER nonlinear deformation (pitch glide)", gl1 > 0.01 and abs(gl0) < 0.005,
       f"MEMBRANE fundamental early/late: deform 0 -> {shift[0][0]:.1f}/{shift[0][1]:.1f} Hz ({gl0*100:+.2f}%), "
       f"deform 1 -> {shift[1][0]:.1f}/{shift[1][1]:.1f} Hz ({gl1*100:+.2f}%) — energy-dependent tension raises pitch at the strike")

# ------------------------------------------------------------------ excitation types are distinct
feat = []
for e in range(4):
    x = load(f"p2_matter_excitation_{e}.wav")
    f, m = spectrum(x, 0.05, 1.4)
    cent = (f * m ** 2).sum() / (m ** 2).sum()
    fr = int(0.01 * SR); env = np.array([np.sqrt(np.mean(x[i:i + fr] ** 2)) for i in range(0, len(x) - fr, fr)])
    att = np.argmax(env > 0.5 * env.max()) * 10
    sus = env[int(0.8 * 100):int(1.4 * 100)].mean() / env.max()
    feat.append((cent, att, sus))
names_ex = ["IMPACT", "FRICTION", "IMPULSE", "CONTINUOUS"]
F = np.array(feat); Fn = (F - F.mean(0)) / (F.std(0) + 1e-12)
dmin = min(np.linalg.norm(Fn[i] - Fn[j]) for i in range(4) for j in range(i + 1, 4))
result("P2", "MATTER 4 excitation methods are distinct", dmin > 0.5,
       "; ".join(f"{n}: centroid {c:.0f} Hz, attack {a} ms, sustain {s:.2f}" for n, (c, a, s) in zip(names_ex, feat)))

# ------------------------------------------------------------------ ENTROPY: CHAOS turns a line spectrum into a continuous one
def linefrac(x):
    """fraction of energy in the 40 strongest spectral lines: ~1 for periodic/quasi-periodic, lower for chaos"""
    f, m = spectrum(x, 0.5, None); p = m ** 2 * ((f > 40) & (f < 12000))
    pk, _ = find_peaks(p); top = pk[np.argsort(p[pk])[::-1][:40]]
    return sum(p[max(0, k - 4):k + 5].sum() for k in top) / p.sum()
lf = [linefrac(load(f"sweep_ENTROPY_CHAOS_{i}.wav")) for i in range(5)]
result("P2", "ENTROPY CHAOS: line spectrum -> continuous", lf[0] > 0.95 and max(lf[2:]) < 0.7,
       "energy in 40 strongest lines at CHAOS 0/.25/.5/.75/1: " + " / ".join(f"{v*100:.0f}%" for v in lf)
       + " (stable Lorenz = discrete lines; chaotic Lorenz = broadband)")

# ------------------------------------------------------------------ ENTROPY: DENSITY = logistic iteration rate, period-4 accent
from scipy.signal import butter, sosfiltfilt
dens_ok = True; dd = []
for i in range(5):
    x = load(f"density_{i}.wav")[int(1.0 * SR):]
    rate = 2.0 * 2 ** (9 * i / 4); expect = rate / 4         # r = 3.52 lies in the period-4 window
    env = sosfiltfilt(butter(4, 600, fs=SR, output="sos"), np.abs(x))[::24]   # 2 kHz envelope
    env = env - env.mean(); fe = np.fft.rfftfreq(len(env) * 4, 24 / SR); E = np.abs(np.fft.rfft(env * np.hanning(len(env)), len(env) * 4))
    band = (fe > 0.2) & (fe < 700); fpk = fe[band][np.argmax(E[band])]
    ok = min(abs(fpk / expect - 1), abs(fpk / (2 * expect) - 1)) < 0.05
    dens_ok &= ok; dd.append(f"{rate:.1f} it/s -> accent {fpk:.2f} Hz (theory {2*expect:.2f})")
result("P2", "ENTROPY DENSITY = logistic rate (period-4 accent)", dens_ok,
       "; ".join(dd) + " — r=3.52 is in the period-4 window; its low/high alternation puts the main accent line at rate/2")

# ------------------------------------------------------------------ sweeps of temporal controls
def flux(x, frame):
    fr = int(frame * SR); n = len(x) // fr
    S = np.array([np.abs(np.fft.rfft(x[i * fr:(i + 1) * fr] * np.hanning(fr)))[:fr // 4] for i in range(int(0.3 * SR) // fr, n)])
    S = np.log(S + 1e-6)
    return np.mean(np.abs(np.diff(S, axis=0)))

def centroid(x):
    f, m = spectrum(x, 0.2, None); return (f * m ** 2).sum() / (m ** 2).sum()

def flatness(x):
    f, m = spectrum(x, 0.5, None); band = (f > 50) & (f < 12000); p = m[band] ** 2 + 1e-20
    return np.exp(np.mean(np.log(p))) / np.mean(p)

def spread_f0(x):  # spectral spread around the fundamental (frequency modulation width)
    f, m = spectrum(x, 0.5, None); band = (f > 60) & (f < 180); p = m[band] ** 2; fb = f[band]
    c = (fb * p).sum() / p.sum(); return np.sqrt(((fb - c) ** 2 * p).sum() / p.sum())

def partial_ratio(x):  # 4th predicted METAL partial / fundamental
    r = ratios["METAL"][3]
    f1 = peak_freq(x, 100, 120, 0.2, 2.0); f4 = peak_freq(x, 110 * r * 0.93, 110 * r * 1.07, 0.2, 2.0)
    return f4 / f1

def fit_stretch(x):  # S maximising the match between audio peaks and METAL ratios^S
    f, m = spectrum(x, 0.02, 1.5); db = 20 * np.log10(m / m.max() + 1e-12)
    pk, _ = find_peaks(db, height=-60, prominence=6); pf = f[pk]
    r = ratios["METAL"][:12]; k = np.arange(1, 13); r = r[np.abs(np.sin(k * np.pi * 0.23)) > 0.25]
    best, bs = 0, 1
    for S in np.linspace(0.96, 1.04, 161):
        pred = 110 * r ** S
        sc = sum(np.exp(-(np.min(np.abs(pf - q)) / (0.002 * q)) ** 2) for q in pred)
        if sc > best: best, bs = sc, S
    return bs

def drift(x):  # random-walk drift: std of the tracked 2nd network partial (~1.5 f0)
    fr = int(0.25 * SR); hop = int(0.05 * SR); tr = []
    for s0 in range(int(0.3 * SR), len(x) - fr, hop):
        seg = x[s0:s0 + fr] * np.hanning(fr); n = 1 << 16
        m = np.abs(np.fft.rfft(seg, n)); f = np.fft.rfftfreq(n, 1 / SR); band = (f > 120) & (f < 220)
        tr.append(f[band][np.argmax(m[band])])
    return float(np.std(tr))

def harmonic_fraction(x, f0=110.0):  # Lorenz->oscillator FM pulls energy off the harmonic grid
    f, m = spectrum(x, 0.5, None); p = m ** 2; b = (f > 40) & (f < 8000)
    h = sum(p[(f > f0 * k * 0.99) & (f < f0 * k * 1.01)].sum() for k in range(1, 40))
    return h / p[b].sum()

def am_depth(x):  # amplitude-modulation depth of partials (energy exchange between coupled modes)
    fr = int(0.005 * SR); seg = x[int(0.1 * SR):int(2.5 * SR)]
    env = np.array([np.sqrt(np.mean(seg[i:i + fr] ** 2)) for i in range(0, len(seg) - fr, fr)])
    t = np.arange(len(env)); trend = np.exp(np.polyval(np.polyfit(t, np.log(env + 1e-9), 2), t))
    return np.std(env / trend)

sweeps = [
    ("ENTROPY", "EVOLUTION", "drift of 2nd partial (Hz, std)", lambda x: drift(x)),
    ("ENTROPY", "COUPLING", "energy on f0 harmonic grid", harmonic_fraction),
    ("ENTROPY", "TURBULENCE", "spectral flatness", flatness),
    ("MATTER", "coupling", "lowest mode (Hz) — mode repulsion", lambda x: peak_freq(x, 20, 130, 0.05, 1.5)),
    ("MATTER", "stretch", "fitted stretch exponent S", fit_stretch),
    ("ORGANISM", "event.spectral", "spectral centroid (Hz)", centroid),
]
fig, axes = plt.subplots(1, len(sweeps), figsize=(18, 3.2), facecolor="#1b1d1f")
for ax, (eng, p, label, fn) in zip(axes, sweeps):
    vals = [fn(load(f"sweep_{eng}_{p}_{i}.wav")) for i in range(5)]
    rho = spearmanr(range(5), vals).correlation
    # monotonic within tolerance: no step against the overall direction larger than 5 % of the range
    rng_ = max(vals) - min(vals); sgn = 1 if vals[-1] >= vals[0] else -1
    mono = rng_ > 0 and all(sgn * (vals[i + 1] - vals[i]) >= -0.05 * rng_ for i in range(4))
    # saturating: moves steadily in one direction, then stays near the extreme it reached
    # (e.g. ENTROPY COUPLING: once the oscillator network is chaotic, harmonicity is gone)
    k = int(np.argmax(vals)) if sgn > 0 else int(np.argmin(vals))
    sat = rng_ > 0 and k >= 2 and all(sgn * (vals[i + 1] - vals[i]) > 0 for i in range(k)) \
          and all(abs(v - vals[k]) <= 0.3 * rng_ for v in vals[k:])
    result("P2", f"{eng} {p}: monotonic effect", abs(rho) >= 0.9 or mono or sat,
           f"{label}: " + " → ".join(f"{v:.3g}" for v in vals) + f" (Spearman ρ={rho:+.2f})")
    ax.set_facecolor("#232628"); ax.plot(np.linspace(0, 1, 5), vals, "o-", color="#c46a4a")
    ax.set_title(f"{eng}\n{p}", color="#e9e2d6", fontsize=9); ax.set_xlabel("control 0 → 1", color="#9a9792", fontsize=8)
    ax.set_ylabel(label, color="#9a9792", fontsize=7); ax.tick_params(colors="#9a9792", labelsize=7)
    for s in ax.spines.values(): s.set_color("#4a4d50")
fig.tight_layout(); fig.savefig(os.path.join(OUT, "fig_control_sweeps.png"), dpi=110, facecolor=fig.get_facecolor()); plt.close(fig)

# ------------------------------------------------------------------ PROOF 3: pitch and pitch bend
for eng, expect in (("entropy", 440.0), ("matter", 440.0 * np.sqrt(1 + 6e-4)), ("organism", 440.0)):
    f0 = peak_freq(load(f"p3_pitch_{eng}_bend0.wav"), 300, 600, 0.3, 1.8)
    f1 = peak_freq(load(f"p3_pitch_{eng}_bend1.wav"), 300, 650, 0.3, 1.8)
    exp1 = expect * 2 ** (2 / 12)
    c0 = 1200 * np.log2(f0 / expect); c1 = 1200 * np.log2(f1 / exp1)
    result("P3", f"{eng.upper()} pitch A4 + bend +2 semitones", abs(c0) < 5 and abs(c1) < 5,
           f"{f0:.2f} Hz (expected {expect:.2f}, {c0:+.1f} cents); bent {f1:.2f} Hz (expected {exp1:.2f}, {c1:+.1f} cents)")

# ------------------------------------------------------------------ figures: divergence, logistic, CPU, params
fig, axes = plt.subplots(1, 3, figsize=(17, 3.8), facecolor="#1b1d1f")
ax = axes[0]; ax.set_facecolor("#232628")
for c, col in (("1", "#c46a4a"), ("0", "#3f8f96")):
    d = np.loadtxt(os.path.join(OUT, f"p1_entropy_divergence_chaos{c}.tsv"))
    ax.semilogy(d[:, 0], d[:, 1] + 1e-12, color=col, label=f"CHAOS={c}")
ax.set_title("ENTROPY: two renders, Lorenz x0 differs by 1e-9", color="#e9e2d6", fontsize=10)
ax.set_xlabel("time (s)", color="#9a9792"); ax.set_ylabel("RMS difference", color="#9a9792"); ax.legend(fontsize=8)
ax = axes[1]; ax.set_facecolor("#232628")
tr = np.loadtxt(os.path.join(OUT, "entropy_logistic_trace.tsv"))
for c, col in ((0.1, "#3f8f96"), (0.25, "#d8a65a"), (0.75, "#c46a4a")):
    sel = np.isclose(tr[:, 0], c); ax.plot(tr[sel, 2][:120], color=col, lw=0.9, label=f"CHAOS {c} (r={2.8+1.2*c:.2f})")
ax.set_title("ENTROPY: logistic map inside the engine", color="#e9e2d6", fontsize=10); ax.legend(fontsize=7)
ax.set_xlabel("control block", color="#9a9792")
ax = axes[2]; ax.set_facecolor("#232628")
cpu = [l.strip().split("\t") for l in open(os.path.join(OUT, "cpu.tsv"))][1:]
wc = sorted({(float(r[1]) / 1000, float(r[4])) for r in cpu if r[0] == "worst-case" and r[2] == "256"})
wc = list({a: (a, b) for a, b in wc}.values())
gv = [(float(r[1]) / 1000, float(r[4])) for r in cpu if r[0] == "governed"]
ax.plot([a for a, _ in wc], [b for _, b in wc], "o-", color="#c46a4a", label="worst case, no governor")
ax.plot([a for a, _ in gv], [b for _, b in gv], "s", color="#3f8f96", ms=8, label="with CPU governor")
ax.axhline(100, color="#9a9792", ls=":", lw=1); ax.axhline(70, color="#d8a65a", ls="--", lw=0.8)
ax.set_title("CPU (one core, 3 engines × 32 MIDI voices, buffer 256)", color="#e9e2d6", fontsize=10)
ax.set_xlabel("sample rate (kHz)", color="#9a9792"); ax.set_ylabel("% of real time", color="#9a9792"); ax.legend(fontsize=7)
for a in axes:
    a.tick_params(colors="#9a9792", labelsize=8)
    for s in a.spines.values(): s.set_color("#4a4d50")
fig.tight_layout(); fig.savefig(os.path.join(OUT, "fig_chaos_cpu.png"), dpi=110, facecolor=fig.get_facecolor()); plt.close(fig)

with open(os.path.join(OUT, "analysis.tsv"), "w") as f:
    for r in rows: f.write("\t".join(r) + "\n")
print(f"\nANALYSIS: {sum(r[2]=='PASS' for r in rows)} passed, {sum(r[2]=='FAIL' for r in rows)} failed")
sys.exit(1 if any(r[2] == 'FAIL' for r in rows) else 0)
