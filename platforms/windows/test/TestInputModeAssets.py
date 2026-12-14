#!/usr/bin/env python3
"""Verify both palettes, native ICO frames and visual glyph coverage."""
import struct
from math import ceil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sizes = {16, 20, 24, 32, 40, 48, 64}
palettes = {"": (77, 129, 73), "_dark": (170, 199, 168)}  # BGR
icons = {}
heights = {}
for suffix, color in palettes.items():
    for name in ("zh", "en", "en_upper"):
        resource = name + suffix
        data = (ROOT / "resource" / (resource + ".ico")).read_bytes()
        assert struct.unpack_from("<HHH", data) == (0, 1, len(sizes)), resource
        seen = set()
        for i in range(len(sizes)):
            w, h, _, _, planes, bits, length, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
            assert w == h and w in sizes and bits == 32 and planes == 1, (resource, w)
            assert offset + length <= len(data), resource
            assert struct.unpack_from("<IiiHH", data, offset) == (40, w, 2 * h, 1, 32), resource
            pixels = data[offset + 40:offset + 40 + w * h * 4]
            alpha = pixels[3::4]
            assert 0 in alpha and 255 in alpha, (resource, w)
            assert all(tuple(pixels[j:j + 3]) == color
                       for j in range(0, len(pixels), 4) if pixels[j + 3]), (resource, w)
            assert all(alpha[j] < 128 for j in (0, w - 1, w * (h - 1), w * h - 1)), (resource, w)
            # Measure the glyph inside the common hollow frame.
            inset = ceil(w * 0.10)
            occupied_rows = {
                y for y in range(inset, h - inset)
                if any(alpha[y * w + x] >= 128
                       for x in range(inset, w - inset))
            }
            assert int(w * 0.46) <= len(occupied_rows) <= ceil(w * 0.72), (resource, w)
            for x, y in ((w // 2, 0), (w // 2, h - 1),
                         (0, h // 2), (w - 1, h // 2)):
                assert alpha[y * w + x] >= 192, (resource, w, "missing frame")
            # Clear inner margin at all four sides.
            for x, y in ((w // 2, inset - 1), (w // 2, h - inset),
                         (inset - 1, h // 2), (w - inset, h // 2)):
                assert alpha[y * w + x] < 128, (resource, w, "frame touches glyph")
            stride = ((w + 31) // 32) * 4
            mask_offset = offset + 40 + w * h * 4
            mask = data[mask_offset:mask_offset + stride * h]
            assert len(mask) == stride * h, (resource, w)
            for j, a in enumerate(alpha):
                y, x = divmod(j, w)
                assert bool(mask[y * stride + x // 8] & (128 >> (x % 8))) == (a == 0), (resource, w)
            key = (name, w)
            if suffix:
                assert alpha == icons[key], (resource, w, "theme changed glyph geometry")
            else:
                icons[key] = alpha
                heights[key] = len(occupied_rows)
            seen.add(w)
        assert seen == sizes, resource
for w in sizes:
    assert heights["en", w] < heights["en_upper", w], (w, "lowercase proportion")
    assert heights["en", w] < heights["zh", w], (w, "lowercase proportion")
    assert len({icons[name, w] for name in ("zh", "en", "en_upper")}) == 3, w
# Floating tips must have a solid rounded backing, while the original
# hollow taskbar/TSF resources keep their exact shape and theme palettes.
ink = palettes[""]
backing = (227, 236, 226)  # #E2ECE3, BGR
for name in ("zh", "en", "en_upper"):
    resource = name + "_status"
    data = (ROOT / "resource" / (resource + ".ico")).read_bytes()
    assert struct.unpack_from("<HHH", data) == (0, 1, len(sizes)), resource
    seen = set()
    for i in range(len(sizes)):
        w, h, _, _, planes, bits, length, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        assert w == h and w in sizes and bits == 32 and planes == 1, (resource, w)
        assert offset + length <= len(data), resource
        assert struct.unpack_from("<IiiHH", data, offset) == (40, w, 2 * h, 1, 32), resource
        pixels = data[offset + 40:offset + 40 + w * h * 4]
        alpha = pixels[3::4]
        original = icons[name, w]
        stride = ((w + 31) // 32) * 4
        mask_offset = offset + 40 + w * h * 4
        mask = data[mask_offset:mask_offset + stride * h]
        assert length == 40 + w * h * 4 + stride * h, (resource, w)
        assert len(mask) == stride * h, (resource, w)
        assert all(alpha[j] == original[j]
                   for j in (0, w - 1, w * (h - 1), w * h - 1)), (resource, w)
        assert sum(a == 255 for a in alpha) >= w * h * 0.85, (resource, w)
        filled = 0
        for j, (a, fg) in enumerate(zip(alpha, original)):
            assert a >= fg, (resource, w, "clipped glyph or frame")
            y, x = divmod(j, w)
            assert bool(mask[y * stride + x // 8] & (128 >> (x % 8))) == (a == 0), (resource, w)
            if not a:
                continue
            expected = tuple(
                (c * fg + bg * (a - fg) + a // 2) // a
                for c, bg in zip(ink, backing)
            )
            assert tuple(pixels[4 * j:4 * j + 3]) == expected, (resource, w)
            if a == 255 and fg == 0:
                filled += 1
        assert filled > 0, (resource, w, "missing backing color")
        inset = ceil(w * 0.10)
        for y in range(inset, h - inset):
            for x in range(inset, w - inset):
                assert alpha[y * w + x] == 255, (resource, w, "transparent interior")
        seen.add(w)
    assert seen == sizes, resource

for project in ("WeaselTSF", "WeaselServer"):
    rc = (ROOT / project / (project + ".rc")).read_text(encoding="utf-16")
    for name in ("zh_dark", "en_dark", "en_upper_dark",
                 "zh_status", "en_status", "en_upper_status"):
        assert name + ".ico" in rc, (project, name)
    for icon_id in ("IDI_ZH_DARK", "IDI_EN_DARK", "IDI_EN_UPPER_DARK",
                    "IDI_ZH_STATUS", "IDI_EN_STATUS", "IDI_EN_UPPER_STATUS"):
        assert icon_id in rc, (project, icon_id)
print("Verified 63 native-size frames, hollow taskbar icons and solid floating tips.")
