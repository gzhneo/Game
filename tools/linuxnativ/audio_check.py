#!/usr/bin/env python3
# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Which tones of the test data set (generate.py --sound) a recording of the game contains.

    python3 tools/linuxnativ/audio_check.py <recording> [--expect <name>,...] [--absent <name>,...]
                                            [--left-then-right <name>] [--timeline]

The recording is what tools/linuxnativ/run_game.sh --record writes: raw 32 bit float, little endian, stereo,
44100 Hz. Each tone is looked for in windows of 100 ms (Goertzel); the output gives per tone when it was heard,
for how long and its loudest level on the left and the right channel (1.0 = full scale). Returns 1 if an expected
tone is missing (--expect), a tone that must not be there was heard (--absent), or a tone was not first mostly on
the left and later mostly on the right (--left-then-right: a source the view moves past).
"""
import argparse
import array
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'wine', 'testdaten'))
sys.dont_write_bytecode = True
import gen_sound  # noqa: E402

RATE = 44100
WINDOW = RATE // 10
TONES = {'click': gen_sound.CLICK, 'hum': gen_sound.HUM, 'music': gen_sound.MUSIC, 'speech': gen_sound.SPEECH,
         'video': gen_sound.VIDEO, 'shot': gen_sound.SHOT}
FLOOR = 0.005      # quieter than this counts as silence


def amplitude(samples, frequency):
    """Amplitude of the sine of this frequency in the window (Hann weighted)."""
    n = len(samples)
    coefficient = 2.0 * math.cos(2.0 * math.pi * frequency / RATE)
    s1 = s2 = 0.0
    step = 2.0 * math.pi / (n - 1)
    for i, x in enumerate(samples):
        s1, s2 = x * (0.5 - 0.5 * math.cos(step * i)) + coefficient * s1 - s2, s1
    power = max(s1 * s1 + s2 * s2 - coefficient * s1 * s2, 0.0)
    return 4.0 * math.sqrt(power) / n


def analyse(path):
    data = array.array('f')
    with open(path, 'rb') as f:
        raw = f.read()
    data.frombytes(raw[:len(raw) - len(raw) % 8])
    if sys.byteorder == 'big':
        data.byteswap()
    frames = len(data) // 2
    heard = {name: [] for name in TONES}    # (time, left, right)
    peak = 0
    for start in range(0, frames - WINDOW + 1, WINDOW):
        block = data[2 * start:2 * (start + WINDOW)]
        loudest = max(max(block), -min(block))
        peak = max(peak, loudest)
        if loudest < FLOOR:
            continue
        left, right = block[0::2], block[1::2]
        for name, frequency in TONES.items():
            a, b = amplitude(left, frequency), amplitude(right, frequency)
            if max(a, b) >= FLOOR:
                heard[name].append((start / RATE, a, b))
    return frames / RATE, peak, heard


def sounded(windows):
    """Heard in two adjacent windows. A single one can be the edge of another sound: a loud tone that is cut off
    spreads over all frequencies."""
    return any(b[0] - a[0] < 0.15 for a, b in zip(windows, windows[1:]))


def left_then_right(windows):
    """Half a second with the left channel at least twice the right one, and later the other way round."""
    left = [t for t, a, b in windows if a > 2.0 * b]
    if len(left) < 5:
        return False
    return len([t for t, a, b in windows if b > 2.0 * a and t > left[4]]) >= 5


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('recording')
    parser.add_argument('--expect', default='')
    parser.add_argument('--absent', default='')
    parser.add_argument('--left-then-right', default='')
    parser.add_argument('--timeline', action='store_true')
    args = parser.parse_args()
    seconds, peak, heard = analyse(args.recording)
    print('%.1f s recorded, peak %.3f' % (seconds, peak))
    for name, windows in heard.items():
        if not windows:
            print('  %-6s %4d Hz  not heard' % (name, TONES[name]))
            continue
        print('  %-6s %4d Hz  %5.1f .. %5.1f s, %5.1f s in all, left %.3f, right %.3f'
              % (name, TONES[name], windows[0][0], windows[-1][0] + 0.1, len(windows) / 10.0,
                 max(w[1] for w in windows), max(w[2] for w in windows)))
        if args.timeline:
            for t, a, b in windows:
                print('      %6.1f  %.3f %.3f' % (t, a, b))
    failed = 0
    for name in filter(None, args.expect.split(',')):
        if not sounded(heard[name]):
            print('FAIL: %s was not heard' % name)
            failed = 1
    for name in filter(None, args.absent.split(',')):
        if sounded(heard[name]):
            print('FAIL: %s was heard' % name)
            failed = 1
    if args.left_then_right and not left_then_right(heard[args.left_then_right]):
        print('FAIL: %s did not move from the left to the right' % args.left_then_right)
        failed = 1
    return failed


if __name__ == '__main__':
    sys.exit(main())
