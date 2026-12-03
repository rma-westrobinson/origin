#!/usr/bin/env python3
"""Generates the Origin Plus icon art from vector geometry: assets/icon.png (256),
assets/logo.png (512), assets/splashicon.png (400), packaging/webos/icon.png (80)
and packaging/webos/largeIcon.png (130). Run tools/gen-icon.py afterwards for the
TV banner. Needs Pillow and numpy.

The diamond and the play button are G2 curves: every corner is a curvature-bump
blend (sin^2 curvature profile integrated numerically), so curvature is
continuous at the joins and throughout, where a circular arc would jump. The
diamond's edges carry a gentle constant curvature into wider corners (the
full-continuous treatment picked Dec 2, 2026), and the play button's edges bow
the same way at a subtler strength. The play triangle sits at its
optical centre (incentre on the orb centre), not its bounding-box centre.
Proportions and the ring's neon colours were measured from the previous icon
art. This generator supersedes the tools/recolor-gold.py pipeline for these
files: edit the geometry here, never the PNGs."""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SS = 4            # supersample factor
U = 1024          # design units
C = U / 2

def corner_blend(V, d1, d2, t, k_edge=0.0):
    """G2 corner at vertex V via a curvature-bump profile: curvature rises
    smoothly from k_edge to a peak and back (sin^2 bump), so curvature is
    continuous at both joins and everywhere between. d1 into V, d2 out of V,
    t = tangent length. Returns polyline T1 -> T2."""
    V = np.array(V, float); d1 = np.array(d1, float); d2 = np.array(d2, float)
    cross = d1[0] * d2[1] - d1[1] * d2[0]
    tau = np.arctan2(cross, float(np.dot(d1, d2)))
    sgn = 1.0 if tau >= 0 else -1.0
    atau = abs(tau)
    T1 = V - d1 * t
    D_target = 2 * t * np.cos(atau / 2)
    ke = abs(k_edge)
    def displacement(S):
        km = 2 * atau / S - ke
        s = np.linspace(0, S, 400)
        th = ke * s + (km - ke) * (s / 2 - S * np.sin(2 * np.pi * s / S) / (4 * np.pi))
        x = np.concatenate([[0], np.cumsum((np.cos(th[1:]) + np.cos(th[:-1])) / 2 * np.diff(s))])
        y = np.concatenate([[0], np.cumsum((np.sin(th[1:]) + np.sin(th[:-1])) / 2 * np.diff(s))])
        return np.hypot(x[-1], y[-1]), x, y
    lo, hi = 1e-3, 50 * t
    for _ in range(70):
        mid = (lo + hi) / 2
        dm, _, _ = displacement(mid)
        if dm < D_target:
            lo = mid
        else:
            hi = mid
    S = (lo + hi) / 2
    _, x, y = displacement(S)
    perp = np.array([-d1[1], d1[0]]) * sgn
    return T1 + x[:, None] * d1 + (y * sgn)[:, None] * perp

def polygon_g2(vertices, tangents, k_edge=0.0, sagitta=0.0):
    """Closed polygon through vertices with G2 corners. sagitta>0 bows each
    edge outward with constant curvature k_edge; corners blend from k_edge."""
    V = [np.array(v, float) for v in vertices]
    n = len(V)
    pts = []
    for i in range(n):
        prev, cur, nxt = V[i - 1], V[i], V[(i + 1) % n]
        d1 = (cur - prev); d1 = d1 / np.linalg.norm(d1)
        d2 = (nxt - cur); d2 = d2 / np.linalg.norm(d2)
        pts.append(corner_blend(cur, d1, d2, tangents[i], k_edge=k_edge))
        nd1 = (nxt - cur); nd1 = nd1 / np.linalg.norm(nd1)
        T2 = cur + d2 * tangents[i]
        T1n = nxt - nd1 * tangents[(i + 1) % n]
        if sagitta > 0:
            chord = T1n - T2
            cl = np.linalg.norm(chord)
            if cl > 1:
                R = ((cl / 2) ** 2 + sagitta ** 2) / (2 * sagitta)
                mid = (T2 + T1n) / 2
                nrm = np.array([-chord[1], chord[0]]) / cl
                cen = np.mean(V, axis=0)
                if np.dot(mid + nrm * sagitta - cen, nrm) < np.dot(mid - cen, nrm):
                    nrm = -nrm
                ctr = mid + nrm * (sagitta - R)
                a1 = np.arctan2(T2[1] - ctr[1], T2[0] - ctr[0])
                a2 = np.arctan2(T1n[1] - ctr[1], T1n[0] - ctr[0])
                am = np.arctan2(mid[1] + nrm[1] * sagitta - ctr[1], mid[0] + nrm[0] * sagitta - ctr[0])
                def norm_ang(a):
                    while a <= -np.pi: a += 2 * np.pi
                    while a > np.pi: a -= 2 * np.pi
                    return a
                d_am = norm_ang(am - a1); d_a2 = norm_ang(a2 - a1)
                if (d_am > 0) != (d_a2 > 0):
                    d_a2 = d_a2 - 2 * np.pi if d_a2 > 0 else d_a2 + 2 * np.pi
                angs = a1 + np.linspace(0, d_a2, 60)
                arc = np.stack([ctr[0] + R * np.cos(angs), ctr[1] + R * np.sin(angs)], axis=1)
                pts.append(arc[1:])
        else:
            pts.append(np.array([T1n]))
    return np.vstack(pts)

def k_from_sagitta(edge_len, sag):
    R = ((edge_len / 2) ** 2 + sag ** 2) / (2 * sag)
    return 1.0 / R

# ---------- geometry (1024 units, measured from the previous icon) ----------
R_D = 440
diamond_v = [(C, C - R_D), (C + R_D, C), (C, C + R_D), (C - R_D, C)]
# play triangle at its optical centre: incentre on (512, 512)
play_v = [(434, 380), (662, 512), (434, 644)]
ORB_R = 250
RING_W = 21

def lerp_col(c1, c2, t):
    return tuple(int(round(c1[i] + (c2[i] - c1[i]) * t)) for i in range(3))

def grad_diamond(w, h):
    yy, xx = np.mgrid[0:h, 0:w].astype(float)
    t = np.clip((yy / h) * 0.92 + (xx / w) * 0.08, 0, 1)
    stops = [(0.0, (148, 112, 255)), (0.4, (96, 94, 238)), (0.75, (52, 84, 222)), (1.0, (10, 63, 168))]
    out = np.zeros((h, w, 3))
    for i in range(len(stops) - 1):
        t0, c0 = stops[i]; t1, c1 = stops[i + 1]
        m = (t >= t0) & (t <= t1)
        f = np.where(m, (t - t0) / max(t1 - t0, 1e-9), 0)
        for ch in range(3):
            out[:, :, ch] = np.where(m, c0[ch] + (c1[ch] - c0[ch]) * f, out[:, :, ch])
    return out

RING_STOPS = [(0, (255, 41, 255)), (30, (255, 24, 239)), (60, (255, 51, 255)), (90, (154, 54, 255)),
              (120, (36, 84, 255)), (150, (43, 91, 230)), (180, (2, 181, 255)), (210, (96, 116, 249)),
              (225, (26, 223, 255)), (240, (42, 254, 255)), (255, (34, 228, 255)), (270, (116, 128, 255)),
              (300, (132, 94, 255)), (330, (129, 82, 248)), (345, (212, 33, 255)), (360, (255, 41, 255))]

def ring_color(deg):
    deg = deg % 360
    for i in range(len(RING_STOPS) - 1):
        d0, c0 = RING_STOPS[i]; d1, c1 = RING_STOPS[i + 1]
        if d0 <= deg <= d1:
            return lerp_col(c0, c1, (deg - d0) / (d1 - d0))
    return RING_STOPS[0][1]

def render(size):
    S = size * SS
    scale = S / U
    edge_len = R_D * np.sqrt(2)
    sag = 9.0
    ke = k_from_sagitta(edge_len, sag)
    dpoly = polygon_g2(diamond_v, [132, 132, 132, 132], k_edge=ke, sagitta=sag)
    pke = k_from_sagitta(264.0, 4.0)
    ppoly = polygon_g2(play_v, [56, 56, 56], k_edge=pke, sagitta=4.0)
    img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    mask = Image.new('L', (S, S), 0)
    md = ImageDraw.Draw(mask)
    md.polygon([(x * scale, y * scale) for x, y in dpoly], fill=255)
    grad = Image.fromarray(grad_diamond(S, S).astype(np.uint8)).convert('RGBA')
    img.paste(grad, (0, 0), mask)
    light = Image.new('L', (S, S), 0)
    ld = ImageDraw.Draw(light)
    ld.polygon([(x * scale, y * scale) for x, y in dpoly], fill=255)
    light = light.filter(ImageFilter.GaussianBlur(max(1, S // 24)))
    arr = np.array(img).astype(float)
    la = np.array(light).astype(float) / 255.0
    yy = np.linspace(1, 0, S)[:, None]
    arr[:, :, :3] += (la * yy * 42)[:, :, None]
    yy2, xx2 = np.mgrid[0:S, 0:S].astype(float)
    dist = np.sqrt((xx2 - C * scale * 1.28) ** 2 + (yy2 - C * scale * 1.30) ** 2) / (S * 0.42)
    bleed = np.clip(1 - dist, 0, 1) ** 2 * la
    arr[:, :, 0] += bleed * 66
    arr[:, :, 1] += bleed * 6
    arr[:, :, 2] += bleed * 52
    img = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(img)
    r = ORB_R * scale
    d.ellipse([C * scale - r, C * scale - r, C * scale + r, C * scale + r], fill=(10, 9, 27, 255))
    rr = r + 12 * scale
    glow = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    rw0 = RING_W * scale
    for deg in range(0, 360, 3):
        col = ring_color(deg + 1)
        gd.arc([C * scale - rr - rw0 / 2, C * scale - rr - rw0 / 2, C * scale + rr + rw0 / 2, C * scale + rr + rw0 / 2],
               start=deg, end=deg + 3.2, fill=col + (255,), width=max(1, int(rw0 * 1.9)))
    glow = glow.filter(ImageFilter.GaussianBlur(max(1, S // 90)))
    img.alpha_composite(glow)
    d = ImageDraw.Draw(img)
    rw = RING_W * scale
    for deg in range(0, 360, 2):
        col = ring_color(deg + 1)
        d.arc([C * scale - rr - rw / 2, C * scale - rr - rw / 2, C * scale + rr + rw / 2, C * scale + rr + rw / 2],
              start=deg, end=deg + 2.2, fill=col + (255,), width=max(1, int(rw)))
    pmask = Image.new('L', (S, S), 0)
    pd = ImageDraw.Draw(pmask)
    pd.polygon([(x * scale, y * scale) for x, y in ppoly], fill=255)
    pg = np.zeros((S, S, 3))
    t = np.linspace(0, 1, S)[:, None]
    for ch, (a, b) in enumerate([(250, 234), (249, 230), (254, 251)]):
        pg[:, :, ch] = a + (b - a) * t
    img.paste(Image.fromarray(pg.astype(np.uint8)).convert('RGBA'), (0, 0), pmask)
    return img.resize((size, size), Image.LANCZOS)

TARGETS = [('assets/icon.png', 256), ('assets/logo.png', 512), ('assets/splashicon.png', 400),
           ('packaging/webos/icon.png', 80), ('packaging/webos/largeIcon.png', 130)]

if __name__ == '__main__':
    for path, size in TARGETS:
        render(size).save(os.path.join(ROOT, path))
        print('wrote', path, size)
