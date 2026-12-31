# Copyright 2026 Jason H (JasonHEngineering). SPDX-License-Identifier: Apache-2.0
"""Lists surfaces that hang over empty space, for each shell lying on its outside face (rear: back down, front: face down).
Run with FreeCAD's python.exe. Ignores surfaces steeper than 45 degrees and anything on the print bed."""
import os, struct, sys, numpy as np
V = sys.argv[1] if len(sys.argv) > 1 else "A2_resin"
HERE = os.path.dirname(os.path.abspath(__file__))
for name, up in (("rear", 1), ("front", -1)):
    raw = open(os.path.join(HERE, "print", "%s_%s_shell.stl" % (V, name)), "rb").read()
    n = struct.unpack("<I", raw[80:84])[0]
    d = np.frombuffer(raw[84:], dtype=np.dtype([("n", "<3f4"), ("v", "<9f4"), ("a", "<u2")]), count=n)
    v = d["v"].reshape(-1, 3, 3).astype(float)
    c = np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0]); area = np.linalg.norm(c, axis=1) / 2
    nz = up * c[:, 2] / np.maximum(2 * area, 1e-12); h = up * v[:, :, 2]; bed = h.min()
    bad = np.where((nz < -0.75) & (h.min(axis=1) > bed + 0.05) & (area > 1e-4))[0]
    left = set(bad.tolist()); groups = []
    keys = {k: {tuple(np.round(p, 3)) for p in v[k]} for k in left}
    while left:
        st = [left.pop()]; g = list(st); pts = set(keys[st[0]])
        while True:
            m = [k for k in left if keys[k] & pts]
            if not m: break
            for k in m: left.discard(k); g.append(k); pts |= keys[k]
        groups.append(g)
    print("%s: %d overhanging surface(s)" % (name, len(groups)))
    for g in sorted(groups, key=lambda g: -area[g].sum()):
        p = v[g].reshape(-1, 3)
        print("   %.1f mm2  x %.1f..%.1f  y %.1f..%.1f  z %.1f..%.1f" % (area[g].sum(), p[:, 0].min(), p[:, 0].max(), p[:, 1].min(), p[:, 1].max(), p[:, 2].min(), p[:, 2].max()))
