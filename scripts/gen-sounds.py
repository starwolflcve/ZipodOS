#!/usr/bin/env python3
"""Sons générés pour ZipodOS (aucun fichier audio tiers dans le dépôt).

  gen-sounds.py test FICHIER.wav   son de test : 3 s à 440 Hz
  gen-sounds.py demo DOSSIER       3 morceaux de démo originaux (WAV 44,1 kHz)
"""
import math
import os
import struct
import sys
import wave

RATE = 44100


def write_wav(path, samples, channels=1):
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(s * 32767))))
                               for s in samples))


def test_tone(path):
    n = 3 * RATE
    fade = RATE // 50
    out = []
    for i in range(n):
        env = min(1.0, i / fade, (n - i) / fade)
        out.append(0.5 * env * math.sin(2 * math.pi * 440 * i / RATE))
    write_wav(path, out)


def note_freq(name):
    """'A4' -> 440 Hz ; '-' = silence."""
    if name == "-":
        return 0.0
    names = {"C": -9, "D": -7, "E": -5, "F": -4, "G": -2, "A": 0, "B": 2}
    semis = names[name[0]]
    rest = name[1:]
    if rest.startswith("#"):
        semis += 1
        rest = rest[1:]
    elif rest.startswith("b"):
        semis -= 1
        rest = rest[1:]
    return 440.0 * 2 ** ((semis + 12 * (int(rest) - 4)) / 12)


def render(lead, bass, bpm, wave_lead="tri", loops=2):
    """Deux voix (mélodie + basse) ; chaque note dure un temps de croche."""
    step = 60.0 / bpm / 2
    total = int(len(lead) * step * RATE) * loops
    buf = [0.0] * (total + RATE)
    for loop in range(loops):
        for voice, notes, vol, shape in ((0, lead, 0.32, wave_lead), (1, bass, 0.28, "sin")):
            per = len(lead) / len(notes)
            for k, name in enumerate(notes):
                f = note_freq(name)
                if not f:
                    continue
                start = int((loop * len(lead) + k * per) * step * RATE)
                length = int(per * step * RATE * (0.9 if voice == 0 else 1.0))
                for i in range(length):
                    t = i / RATE
                    ph = (f * t) % 1.0
                    if shape == "tri":
                        s = 4 * abs(ph - 0.5) - 1
                    elif shape == "sq":
                        s = 0.6 if ph < 0.5 else -0.6
                    else:
                        s = math.sin(2 * math.pi * ph)
                    env = min(1.0, i / 200) * math.exp(-3.0 * t / (per * step))
                    buf[start + i] += vol * env * s
    # fondu final
    fade = RATE // 2
    for i in range(fade):
        buf[total - fade + i] *= 1 - i / fade
    return buf[:total]


SONGS = [
    ("1.wav", 112, "tri",
     "C5 E5 G5 E5 A5 G5 E5 D5 C5 D5 E5 G5 E5 D5 C5 - "
     "F5 A5 C6 A5 G5 E5 D5 E5 C5 D5 E5 D5 C5 - C5 -".split(),
     "C3 C3 A2 A2 F2 F2 G2 G2".split()),
    ("2.wav", 96, "sq",
     "A4 C5 E5 A5 G5 E5 D5 C5 D5 E5 C5 A4 G4 A4 - - "
     "A4 C5 E5 G5 A5 G5 E5 D5 C5 D5 E5 G5 A5 - - -".split(),
     "A2 A2 F2 F2 C3 C3 G2 E2".split()),
    ("3.wav", 132, "tri",
     "G4 B4 D5 G5 F#5 D5 B4 D5 E5 C5 A4 C5 D5 B4 G4 - "
     "G4 B4 D5 G5 A5 G5 F#5 E5 D5 E5 F#5 A5 G5 - G5 -".split(),
     "G2 G2 E2 E2 C3 C3 D3 D3".split()),
]


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("test", "demo"):
        print(__doc__.strip(), file=sys.stderr)
        sys.exit(1)
    if sys.argv[1] == "test":
        test_tone(sys.argv[2])
    else:
        for name, bpm, shape, lead, bass in SONGS:
            write_wav(os.path.join(sys.argv[2], name), render(lead, bass, bpm, shape, loops=3))


if __name__ == "__main__":
    main()
