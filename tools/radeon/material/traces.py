# SPDX-License-Identifier: GPL-3.0-only
"""Spatial features for paired Veyra NrStackQualityProbe captures."""

import json
from pathlib import Path

import numpy as np

L = np.array([0.2126, 0.7152, 0.0722], np.float32)


def frame(folder, f, layer):
    p = folder / f"frame{f}-{layer}.rgba16f"
    m = json.loads(Path(str(p) + ".json").read_bytes())
    return (
        np.fromfile(p, np.float16)
        .reshape(m["height"], m["width"], 4)[:, :, :3]
        .astype(np.float32)
    )


def get(a, b, i):
    raw = frame(a, i, "input1")
    if np.max(np.abs(raw - frame(b, i, "input1"))) > 0.001:
        raise ValueError(f"different downsampled input at {a} {i}")
    return [
        np.sqrt(np.maximum(t, 0))
        for t in (raw, frame(a, i, "neural2"), frame(b, i, "neural2"))
    ]


train = {"indoor": list(range(22, 64, 2)), "outdoor": list(range(0, 39, 2))}
val = {"indoor": [16, 18, 20], "outdoor": [39, 41, 43]}


def sample(archive, scene, i, k, rng):
    a, b = archive[scene]
    # Compare the complete stored input tile at display resolution before
    # either adapter's half precision resampling.
    if not np.array_equal(frame(a, i, "base"), frame(b, i, "base")):
        raise ValueError((scene, i))
    S, M, T = get(a, b, i)
    # Sample neighbouring pairs to supervise the slope across a patch too.
    row = rng.integers(48, S.shape[0] - 48, k)
    col = rng.integers(48, S.shape[1] - 48, k)
    off = rng.integers(-4, 5, (2, k))
    row = np.r_[row, row + off[0]]
    col = np.r_[col, col + off[1]]
    s = S[row, col]
    m = M[row, col]
    t = T[row, col]
    sy = s @ L
    delta = m - s
    dy = delta @ L

    def take(x, y, scale):
        q = S[row + y, col + x]
        v = M[row + y, col + x] - q
        a = q - s
        w = 1 / (1 + (a * a).sum(1) / (scale * scale))
        return a, v, w

    wsum = 0
    sm = 0
    var = 0
    varSrc = 0
    h = 0
    for j in range(-1, 2):
        for dx in range(-1, 2):
            gap = 5 if j and dx else 3
            a, v, w = take(gap * dx, gap * j, 0.06)
            w = w * (1 if j else 2) * (1 if dx else 2)
            wsum += w
            sm += v * w[:, None]
            var += w * (v @ L) ** 2
            varSrc += w * (abs(a) @ L)
            h -= a * w[:, None]
    low = sm / wsum[:, None]
    ll = low @ L
    scatter = np.sqrt(np.maximum(0, var / wsum - ll**2))
    variation = varSrc / wsum
    detail = (h @ L) / wsum
    dl = []
    sl = []
    noise = []
    for j in [1, 2]:
        wt, lt = (
            (np.ones_like(ll), ll.copy())
            if j == 1
            else (np.zeros_like(ll), np.zeros_like(ll))
        )
        sq = 0
        src = 0
        srcW = 0
        for x, y in [
            (21, 0),
            (-21, 0),
            (0, 21),
            (0, -21),
            (15, 15),
            (-15, -15),
            (15, -15),
            (-15, 15),
        ]:
            a, v, w = take(x * j, y * j, 0.12)
            lt += (v @ L) * w
            wt += w
            sq += w * (v @ L) ** 2
            sw = w / (0.22 + 0.78 * w)
            src += (a @ L) * sw
            srcW += sw
        dl.append(lt / np.maximum(wt, 1e-5))
        sl.append(src / np.maximum(srcW, 1e-5))
        noise.append(np.sqrt(np.maximum(0, sq / np.maximum(wt, 1e-5) - dl[-1] ** 2)))
    near, far = dl
    # Features exactly mirror the linear-light shared HLSL gather.
    q = np.stack(
        [
            2 * sy - 1,
            6 * (s[:, 0] - sy),
            6 * (s[:, 2] - sy),
            12 * dy,
            40 * detail,
            36 * variation,
            45 * (dy - ll),
            45 * scatter,
            16 * sl[0],
            16 * sl[1],
            26 * (ll - near),
            20 * (near - far),
            12 * far,
            20 * noise[1],
            24 * (delta[:, 0] - dy),
            24 * (delta[:, 2] - dy),
        ],
        1,
    )
    lumas = np.stack([dy - ll, ll - near, near - far, far], axis=1)
    chroma0 = low - ll[:, None]
    chroma1 = delta - dy[:, None] - chroma0
    # Orthogonal colour and luma components keep a constant RGB patch flat.
    bands = np.concatenate(
        [
            np.repeat(lumas[:, :, None], 3, axis=2),
            chroma1[:, None, :],
            chroma0[:, None, :],
        ],
        axis=1,
    )
    target = t - s
    x = np.concatenate([np.clip(q, -3, 3), bands.reshape(-1, 18) * 64, target * 64], 1)
    if not np.isfinite(x).all():
        raise ValueError(f"nonfinite trace {scene} {i}")
    return x.reshape(2, k, -1).transpose(1, 0, 2).astype("float32")


def build(archive, home):
    """Export training tensors to a scratch directory outside the source tree."""
    rng = np.random.default_rng(1212)
    for tag, groups in [("val", val), ("train", train)]:
        parts = []
        for sc, nums in groups.items():
            for i in nums:
                parts.append(sample(archive, sc, i, 12000, rng))
            print(sc, tag, len(nums), "matching 4K crops", flush=True)
        np.save(home / (tag + ".npy"), np.concatenate(parts, axis=0))
