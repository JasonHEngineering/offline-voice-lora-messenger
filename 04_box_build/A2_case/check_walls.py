# Copyright 2026 Jason H (JasonHEngineering). SPDX-License-Identifier: Apache-2.0
"""Wall thickness and gap map for the print files (FreeCAD's python.exe).
From points on every surface a ray goes into the material (thickness) and out of it (gap to the next wall)."""
import os, struct, sys, numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); rng = np.random.default_rng(1)
def load(fn):
    raw = open(fn, "rb").read(); n = struct.unpack("<I", raw[80:84])[0]
    d = np.frombuffer(raw[84:], dtype=np.dtype([("n", "<3f4"), ("v", "<9f4"), ("a", "<u2")]), count=n)
    return d["v"].reshape(-1, 3, 3).astype(np.float64)
def cast(o, d, v, nrm):
    """distance to the first facet facing along the ray (dot > 0.5: the opposite, roughly parallel wall)"""
    out = np.full(len(o), np.inf); e1, e2 = v[:, 1] - v[:, 0], v[:, 2] - v[:, 0]
    for k in range(len(o)):
        h = np.cross(d[k], e2); a = (e1 * h).sum(1); ok = np.abs(a) > 1e-9; f = np.where(ok, 1 / np.where(ok, a, 1), 0)
        s = o[k] - v[:, 0]; u = f * (s * h).sum(1); q = np.cross(s, e1); w = f * (q @ d[k]); t = f * (e2 * q).sum(1)
        hit = ok & (u >= -1e-9) & (w >= -1e-9) & (u + w <= 1 + 1e-9) & (t > 1e-4)
        if hit.any():
            j = np.where(hit)[0][np.argmin(t[hit])]
            if abs(nrm[j] @ d[k]) > 0.5: out[k] = t[j]
    return out
name = sys.argv[1]; N = int(sys.argv[2]) if len(sys.argv) > 2 else 9000
v = load(os.path.join(HERE, "print", name + ".stl"))
c = np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0]); A = np.linalg.norm(c, axis=1); v, c, A = v[A > 1e-9], c[A > 1e-9], A[A > 1e-9]; nrm = c / A[:, None]
idx = np.concatenate([rng.choice(len(v), N, p=A / A.sum()), np.where(A / 2 > 0.02)[0]])     # area-weighted + one point on every facet
r = rng.random((len(idx), 2)); sw = r.sum(1) > 1; r[sw] = 1 - r[sw]
p = v[idx, 0] + r[:, :1] * (v[idx, 1] - v[idx, 0]) + r[:, 1:] * (v[idx, 2] - v[idx, 0])
th = cast(p - 1e-5 * nrm[idx], -nrm[idx], v, nrm); gp = cast(p + 1e-5 * nrm[idx], nrm[idx], v, nrm)
def report(title, val, lim):
    lo = np.where(val < lim)[0]; print("%s %s: min %.2f; %d of %d points under %.2f" % (name, title, val.min(), len(lo), len(val), lim))
    cells = {}
    for k in lo: cells.setdefault((round(val[k], 1), tuple(np.round(p[k] / 6).astype(int))), []).append(k)
    seen = {}
    for (t, cell), ks in cells.items(): seen.setdefault(t, []).extend(ks)
    for t in sorted(seen):
        ks = np.array(seen[t]); left = set(ks.tolist())
        while left:
            st = [left.pop()]; g = list(st)
            while st:
                a = st.pop(); near = [b for b in left if np.linalg.norm(p[a] - p[b]) < 5]
                for b in near: left.discard(b); st.append(b); g.append(b)
            q = p[g]; print("   %.1f mm (%d pts)  x %.1f..%.1f  y %.1f..%.1f  z %.1f..%.1f" % (t, len(g), *sum(([q[:, i].min(), q[:, i].max()] for i in range(3)), [])))
report("WALL", th, 1.55); report("GAP", gp, 1.0)
