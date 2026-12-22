#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Double-precision reference for the Xenosynth dissonance graph (docs/xenosynth/SPEC.md).

Sethares' sensory dissonance (min of amplitudes; constants as in endolith's port,
https://gist.github.com/endolith/3066664) between two notes of the same 16-partial timbre,
cross pairs only, one value per screen column from 1:1 to the period R. The fixed-point
version in the firmware is tested against this (tests/xen_diss_test.c, milestone 2).

    python3 tools/xen/dissonance_reference.py                      # 12-EDO, harmonic, 1/n
    python3 tools/xen/dissonance_reference.py --R 3 --N 13 --S 3 --p 0.8 > bp.csv

Output: CSV `column,cents,dissonance` (normalised to the curve's peak), then `# dip` lines
(column, cents) and `# step` lines (step, cents, in_dip) as the screen would accent them.
Needs numpy.
"""
import argparse
import math

import numpy as np

D_STAR, S1, S2, C1, C2, A1, A2 = 0.24, 0.0207, 18.96, 5.0, -5.0, -3.51, -5.75


def pair(f1, f2, a1, a2):
    lo, hi = np.minimum(f1, f2), np.maximum(f1, f2)
    s = D_STAR / (S1 * lo + S2)
    df = hi - lo
    return np.minimum(a1, a2) * (C1 * np.exp(A1 * s * df) + C2 * np.exp(A2 * s * df))


def curve(R, S, p, f0, cols, partials=16):
    n = np.arange(1, partials + 1)
    f = f0 * n ** math.log2(S)
    a = n ** -p
    period = 1200 * math.log2(R)
    cents = np.array([period * x / (cols - 1) for x in range(cols)])
    d = np.array([pair(f[:, None], f[None, :] * 2 ** (c / 1200), a[:, None], a[None, :]).sum() for c in cents])
    return cents, d / d.max(), period


def dips(cents, d, window=12.0, depth=0.02):
    """the spec's rule: lowest within +-window cents and depth below the higher window edge"""
    out = []
    for x in range(1, len(d) - 1):
        near = np.abs(cents - cents[x]) <= window
        idx = np.nonzero(near)[0]
        if d[x] > d[idx].min():
            continue
        edge = max(d[idx[0]], d[idx[-1]])
        if edge - d[x] >= depth:
            out.append(x)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--R", type=float, default=2.0, help="octave ratio (period)")
    ap.add_argument("--N", type=int, default=12, help="divisions of the period (EDO)")
    ap.add_argument("--S", type=float, default=2.0, help="overtone ratio")
    ap.add_argument("--p", type=float, default=1.0, help="spectral tilt: a_n = n^-p")
    ap.add_argument("--f0", type=float, default=261.6256, help="reference (track root) in Hz")
    ap.add_argument("--cols", type=int, default=224, help="screen columns")
    a = ap.parse_args()
    cents, d, period = curve(a.R, a.S, a.p, a.f0, a.cols)
    print("column,cents,dissonance")
    for x, (c, v) in enumerate(zip(cents, d)):
        print(f"{x},{c:.2f},{v:.5f}")
    dl = dips(cents, d)
    for x in dl:
        print(f"# dip,{x},{cents[x]:.2f}")
    for k in range(a.N + 1):
        c = k * period / a.N
        hit = k in (0, a.N) or any(abs(cents[x] - c) <= 6.0 for x in dl)
        print(f"# step,{k},{c:.2f},{int(hit)}")


if __name__ == "__main__":
    main()
