"""Generate the Comet forecourt decal with Python 3, no packages required.

Coordinates are metres in build.py. Patina's +Y projection sees the street
along the bottom. The 4K smart atlas gives this slab about 47 texels/metre.
"""

import math
import random
import struct
import zlib
from pathlib import Path

W, H = 1024, 832
DX, DY = 20.92 / W, 16.92 / H
rng = random.Random(1957)
rubber, oil, fissure = (38, 36, 32), (51, 34, 23), (34, 27, 23)


def pixels(x, y, rx, ry):
    """Visit centres in the clipped bounding box of a mark."""
    col, row = W / 2 + x / DX, H / 2 - y / DY
    left = max(0, int(col - rx / DX))
    right = min(W, math.ceil(col + rx / DX))
    for j in range(max(0, int(row - ry / DY)), min(H, math.ceil(row + ry / DY))):
        for i in range(left, right):
            yield 4 * (j * W + i), (i + 0.5 - col) * DX, (row - j - 0.5) * DY


def mark(k, rgb, opacity):
    # Keep overlapping brush strokes from building up to a solid colour.
    a = min(255, round(opacity * 255))
    if a > rgba[k + 3]:
        rgba[k : k + 4] = bytes((*rgb, a))


def tracks(x, y, length, bend, strength, across=False):
    """Two tyre paths with soft shoulders, tread ribs and broken transfer."""
    for wheel in (-0.74, 0.74):
        phase = rng.uniform(0, 6)
        span = abs(bend) + 0.4
        band = (length / 2, span) if across else (span, length / 2)
        cx, cy = (x, y + wheel) if across else (x + wheel, y)
        for k, u, v in pixels(cx, cy, *band):
            along, side = (u, v) if across else (-v, u)
            t = 0.5 + along / length
            d = abs(side - bend * t**3 - 0.021 * math.sin(8 * t))
            if d > 0.31:
                continue
            shoulder = 0.22 * (1 - d / 0.31)
            tread = max(0, min(1, (0.118 - d) / 0.045))
            groove = 0.49 if 0.026 < d < 0.044 or math.cos(along * 78 + d * 24) > 0.89 else 1
            pressure = 0.82 + 0.24 * math.sin(phase + along * 3) + 0.1 * math.cos(along * 12)
            fade = min(1, t * 8, (1 - t) * 4)
            a = strength * pressure * fade * rng.uniform(0.44, 1.34)
            mark(k, rubber, (shoulder + tread * groove) * a)


def drop(x, y, r, strength):
    # A broken tide line, a soft outer stain and a darker wet interior.
    phase = rng.uniform(0, 6)
    for k, u, v in pixels(x, y, 1.8 * r, 1.8 * r):
        angle = math.atan2(v, u)
        d = math.hypot(u, 1.21 * v) / r
        d += 0.18 * math.cos(2 * angle + phase) + 0.12 * math.sin(3 * angle - 2 * phase)
        d += 0.07 * math.cos(5 * angle - phase) + 0.06 * math.sin(9 * angle + 3 * phase)
        d += rng.uniform(-0.135, 0.135)
        opacity = max(0, min(1, (1 - d) * 4.6)) + 0.26 * max(0, 1 - abs(d - 1) * 3)
        mark(k, oil, strength * opacity * rng.uniform(0.79, 1.16))


def spill(x, y, radius):
    drop(x, y, radius * 1.63, 0.29)
    drop(x, y, radius, 0.78)
    for _ in range(19):
        u, v = rng.gauss(0, radius * 1.6), rng.gauss(0, radius)
        drop(x + u, y + v, 0.016 + radius * rng.random() ** 3 * 0.54, rng.uniform(0.35, 0.93))


def crack(x, y, end_x, end_y, width=0.023, fork=True):
    """Fracture a slab along a jagged line, tapering at the free end."""
    length = math.hypot(end_x - x, end_y - y)
    if length > 0.071:
        offset = rng.uniform(-0.19, 0.19)
        u = (x + end_x) / 2 + offset * (end_y - y)
        v = (y + end_y) / 2 - offset * (end_x - x)
        if fork and length > 0.72:
            turn = rng.choice((-0.27, 0.27))
            crack(u, v, u + turn * (end_y - y), v - turn * (end_x - x), width * 0.7, False)
        crack(x, y, u, v, width, fork)
        crack(u, v, end_x, end_y, width * 0.84, fork)
        return
    n = max(1, math.ceil(length / 0.011))
    for i in range(n):
        t = i / n
        for k, u, v in pixels(x + t * (end_x - x), y + t * (end_y - y), 0.055, 0.055):
            d = math.hypot(u, v)
            core = min(1, max(0, 0.5 + (width - d) / DX))
            mark(k, fissure, max(core * 0.86, (1 - d / 0.055) * 0.29) * rng.uniform(0.55, 1.14))


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def save():
    header = struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0)
    rows = b"".join(b"\0" + rgba[i : i + 4 * W] for i in range(0, len(rgba), 4 * W))
    Path(__file__).with_suffix(".png").write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(rows, 9))
        + chunk(b"IEND", b"")
    )


if __name__ == "__main__":
    rgba = bytearray(W * H * 4)
    # The two service bays, then both sides of the east-west pump island.
    tracks(1.76, -2.82, 7.04, 0.77, 0.43)
    tracks(5.91, -3.98, 8.95, -0.71, 0.47)
    tracks(5.72, -2.1, 5.4, 0.75, 0.21)
    tracks(-4.53, -2.43, 11.45, 0.37, 0.31, across=True)
    tracks(-2.28, -7.08, 11.86, -0.52, 0.39, across=True)
    for spot in [
        (1.85, -0.69, 0.21),
        (1.69, -2.22, 0.124),
        (5.83, -1.44, 0.36),
        (6.13, -3.35, 0.155),
        (5.61, -3.91, 0.093),
        (8.67, 0.72, 0.104),
        (-5.29, -6.09, 0.188),
        (-2.57, -6.29, 0.14),
        (0.09, -6.05, 0.096),
        (-5.14, -3.80, 0.129),
        (-2.59, -3.52, 0.191),
        (-0.14, -3.85, 0.112),
    ]:
        spill(*spot)
    # Expansion joints from panel_m=3.58, panel_offset_m=[1.8,0,1.65].
    for ends in [
        (8.96, -1.65, 7.54, -2.76),
        (8.96, 5.51, 9.68, 4.59),
        (5.38, -5.23, 6.32, -6.77),
        (1.8, -5.23, 3.15, -4.24),
        (3.12, 0.28, 3.85, -1.65),
        (-1.78, -5.23, -0.82, -7.64),
        (-8.94, -1.65, -7.06, -3.71),
        (-5.36, -5.23, -6.81, -6.87),
        (-8.94, 5.51, -10.45, 4.92),
        (-1.78, -1.65, -3.06, -0.56),
    ]:
        crack(*ends)
    save()
