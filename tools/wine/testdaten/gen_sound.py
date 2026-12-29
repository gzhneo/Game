# Copyright (C) 2026 GZH Neo
# Part of GZH Neo, a modified version of Command & Conquer Generals / Zero Hour
# (Electronic Arts). Licensed under the GNU GPL v3 or later; see LICENSE.md and NOTICE.md.
"""Sounds, music, speech and a logo video of the test data set (generate.py --sound), computed at run time.

Every source is a pure tone of its own frequency, so that a recording of the game shows which of them played
(tools/linuxnativ/audio_check.py). PCM WAV is written here; ADPCM, MP3 and the video need the ffmpeg program.
"""
import math
import os
import struct
import subprocess
import tempfile

# Frequencies in Hz
CLICK = 1000        # 2D interface sound, PCM WAV: GUIClick of the menu buttons
HUM = 550           # positioned ambient sound of the headquarters, IMA ADPCM WAV
MUSIC = 220         # music track of the shell map, MP3
SPEECH = 330        # speech of the shell map, PCM WAV
VIDEO = 880         # sound track of the logo video
SHOT = 1600         # positioned weapon sound, 8 bit PCM WAV

RATE = 22050


def wav(frequency, seconds, amplitude=0.5, bits=16, rate=RATE):
    """A mono PCM WAV file with a sine, faded in and out over 5 ms."""
    n = int(seconds * rate)
    fade = max(1, rate // 200)
    samples = []
    for i in range(n):
        gain = amplitude * min(1.0, i / fade, (n - 1 - i) / fade)
        samples.append(gain * math.sin(2.0 * math.pi * frequency * i / rate))
    if bits == 8:
        data = bytes(int(round(128 + 127 * s)) for s in samples)
    else:
        data = struct.pack('<%dh' % n, *[int(round(32767 * s)) for s in samples])
    align = bits // 8
    fmt = struct.pack('<HHIIHH', 1, 1, rate, rate * align, align, bits)
    return (b'RIFF' + struct.pack('<I', 4 + 8 + len(fmt) + 8 + len(data)) + b'WAVE' +
            b'fmt ' + struct.pack('<I', len(fmt)) + fmt + b'data' + struct.pack('<I', len(data)) + data)


def ffmpeg(arguments, suffix):
    """The bytes of the file ffmpeg writes for the given arguments."""
    with tempfile.TemporaryDirectory() as folder:
        target = os.path.join(folder, 'out' + suffix)
        command = ['ffmpeg', '-nostdin', '-loglevel', 'error', '-y'] + arguments + [target]
        try:
            subprocess.run(command, check=True)
        except FileNotFoundError:
            raise SystemExit('--sound needs the ffmpeg program (tools/linux_einrichten.sh)')
        with open(target, 'rb') as f:
            return f.read()


def tone(frequency, seconds, amplitude, rate=RATE):
    return ['-f', 'lavfi', '-i', 'aevalsrc=%g*sin(2*PI*%d*t):s=%d:d=%g' % (amplitude, frequency, rate, seconds)]


def files():
    """rel path -> bytes"""
    return {
        'Data/Audio/Sounds/testclick.wav': wav(CLICK, 0.15),
        'Data/Audio/Sounds/testshot.wav': wav(SHOT, 0.08, 0.3, bits=8),
        'Data/Audio/Sounds/testhum.wav': ffmpeg(tone(HUM, 2.0, 0.5) + ['-c:a', 'adpcm_ima_wav'], '.wav'),
        'Data/Audio/Speech/testspeech.wav': wav(SPEECH, 3.0, 0.4),
        'Data/Audio/Tracks/testtrack.mp3': ffmpeg(tone(MUSIC, 20.0, 0.4, 44100) + ['-ac', '2', '-c:a', 'libmp3lame',
                                                                                  '-b:a', '128k'], '.mp3'),
        # FFmpeg tells the container by its content; the game asks for the name with .bik.
        'Data/Movies/testlogo.bik': ffmpeg(['-f', 'lavfi', '-i', 'testsrc=size=320x240:rate=25:duration=6'] +
                                           tone(VIDEO, 6.0, 0.4, 44100) +
                                           ['-c:v', 'mpeg4', '-q:v', '4', '-c:a', 'pcm_s16le', '-ac', '2', '-f', 'avi'],
                                           '.bik'),
    }


def sound_effects():
    def event(name, sound, extra):
        return 'AudioEvent %s\n  Sounds = %s\n  Volume = 100%%\n%sEnd\n\n' % (name, sound, extra)
    return (event('GUIClick', 'testclick', '  Type = UI PLAYER\n') +
            event('TestHum', 'testhum', '  Type = WORLD EVERYONE\n  Control = LOOP\n  MinRange = 150\n  MaxRange = 900\n') +
            event('TestShot', 'testshot', '  Type = WORLD EVERYONE\n  Limit = 4\n  MinRange = 150\n  MaxRange = 900\n'))


def music():
    return 'MusicTrack TestTrack\n  Filename = testtrack.mp3\n  Volume = 100%\nEnd\n'


def speech():
    return 'DialogEvent TestSpeech\n  Filename = testspeech.wav\n  Volume = 100%\n  Type = UI EVERYONE\nEnd\n'


def video():
    return 'Video EALogoMovie\n  Filename = testlogo\nEnd\n'
