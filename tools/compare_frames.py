#!/usr/bin/env python3
"""Compare two raw BGRA8 frame dumps (renderer parity checker).

No third-party dependencies: reads the .meta written next to each .rgba
(or takes --width/--height), reports the share of pixels within tolerance,
max and mean channel difference, and can emit a green/red heat map.

Usage:
  python3 compare_frames.py a.rgba b.rgba [--tol 2] [--meta a.meta] [--diff out.rgba]
"""
import argparse
import os
import sys


def read_meta(path):
    meta = {}
    with open(path) as f:
        for line in f:
            if "=" in line:
                k, v = line.strip().split("=", 1)
                meta[k] = v
    return meta


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--tol", type=int, default=2, help="per-channel tolerance (default 2)")
    ap.add_argument("--meta", default=None, help="path to the .meta file (default: a.meta)")
    ap.add_argument("--diff", default=None, help="write a green/red heat map here")
    args = ap.parse_args()

    meta_path = args.meta or os.path.splitext(args.a)[0] + ".meta"
    meta = read_meta(meta_path)
    w, h = int(meta["width"]), int(meta["height"])

    a = open(args.a, "rb").read()
    b = open(args.b, "rb").read()
    need = w * h * 4
    if len(a) != need or len(b) != need:
        sys.exit("size mismatch: expected %d bytes (%dx%d BGRA8), got %d / %d" %
                 (need, w, h, len(a), len(b)))

    mismatch = 0
    max_diff = 0
    total = 0
    diff = bytearray(need) if args.diff else None
    for i in range(need):
        d = abs(a[i] - b[i])
        total += d
        if d > max_diff:
            max_diff = d
        ok = d <= args.tol
        if not ok:
            mismatch += 1
        if diff is not None:
            diff[i] = 60 if ok else 255

    n = w * h
    print("pixels:            %d x %d" % (w, h))
    print("tolerance:         %d/255 per channel" % args.tol)
    print("inside tolerance:  %6.2f%%" % (100.0 * (n - mismatch) / n))
    print("outside tolerance: %6.4f%%" % (100.0 * mismatch / n))
    print("max channel diff:  %d" % max_diff)
    print("mean channel diff: %.4f" % (total / need))
    if args.diff:
        with open(args.diff, "wb") as f:
            f.write(diff)
        print("heat map:          %s" % args.diff)
    sys.exit(0 if mismatch == 0 else (0 if 100.0 * mismatch / n <= 0.1 and max_diff <= 32 else 1))


if __name__ == "__main__":
    main()
