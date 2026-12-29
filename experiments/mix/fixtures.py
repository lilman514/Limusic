"""Deterministic audio probes, no songs, accounts or external services."""
import array
import math
import wave
from pathlib import Path

RATE = 48000
SECONDS = 52
CLUB_SECONDS = 64
FADE_START = SECONDS - 14
LEAD_END = SECONDS - 3


def club_edges(root):
    # The tone keeps both edges above silence even after the drums disappear.
    def beat(kick=False, tone=180, amplitude=0.034):
        data = array.array("h")
        for i in range(RATE // 2):
            t = i / RATE
            v = amplitude * math.sin(math.tau * tone * t)
            if kick:
                v += 0.61 * math.sin(math.tau * 77 * t) * math.exp(-24 * t)
            data.extend((int(32767 * v), int(31500 * v)))
        return data.tobytes()

    active = beat(kick=True) * (2 * (CLUB_SECONDS - 12))
    quiet = beat() * 24
    lead = beat(tone=576, amplitude=0.11) * 12 + quiet[:6 * RATE * 4]
    melody = (beat(tone=180) + beat(tone=206)) * 12
    for name, data in (("exit", active + quiet), ("entry", quiet + active),
                       ("protected", lead + active), ("notes", melody + active)):
        with wave.open(str(root / (name + ".wav")), "wb") as out:
            out.setparams((2, 2, RATE, 0, "NONE", ""))
            out.writeframes(data)


def probe(path: Path, bpm: float, lead=0.0, tail=0.0, tone=0, level=1.0, phase=0.0):
    period = round(RATE * 60 / bpm) if bpm else RATE
    pattern = array.array("h")
    for i in range(period):
        t = i / RATE
        value = 0.
        if bpm:
            value = 0.61 * math.sin(math.tau * 77 * t) * math.exp(-24 * t)
            value += 0.21 * math.cos(math.tau * 3027 * t) * math.exp(-115 * t)
        if tone:
            value += 0.16 * math.sin(math.tau * round(tone * period / RATE) * i / period)
        value = min(0.999, max(-0.999, level * value))
        pattern.extend([int(32767 * value), int(31500 * value)])
    n = round((SECONDS - lead - tail) * RATE)
    offset = round(phase * RATE) % period
    pattern = pattern[-2 * offset:] + pattern[:-2 * offset]
    samples = (pattern * (1 + n // period))[:2 * n]
    with wave.open(str(path), "wb") as sink:
        sink.setparams((2, 2, RATE, 0, "NONE", ""))
        sink.writeframes(bytes(4 * round(lead * RATE)))
        sink.writeframes(samples.tobytes())
        sink.writeframes(bytes(4 * round(tail * RATE)))


def cases(root):
    signals = {
        "steady": dict(bpm=120),
        "near": dict(bpm=124, phase=0.115),
        "far": dict(bpm=157),
        "end": dict(bpm=120, tail=3.25),
        "intro": dict(bpm=120, lead=1.75),
        "bed": dict(bpm=0, tone=182),
        "slow": dict(bpm=116, phase=0.245),
        "middle": dict(bpm=120, tone=571),
        "loud": dict(bpm=120, level=2.0),
        "silent": dict(bpm=0)
    }
    for name, settings in signals.items():
        probe(root / (name + ".wav"), **settings)
    return [("steady", "steady"), ("steady", "near"), ("steady", "slow"),
            ("steady", "far"), ("end", "intro"), ("bed", "bed"),
            ("middle", "middle"), ("loud", "loud"), ("silent", "steady")]


def outro_edges(root):
    # A kick and low tone remain audible throughout a 20 dB fade.
    probe(root / "pulse.wav", 120, tone=180)
    with wave.open(str(root / "pulse.wav"), "rb") as f:
        intro = f.readframes(FADE_START * RATE)
        dry = array.array("h", f.readframes((SECONDS - FADE_START) * RATE))
    tail = array.array("h")
    for i in range(len(dry) // 2):
        gain = 10 ** (-i / ((SECONDS - FADE_START) * RATE))
        tail.extend((round(dry[2 * i] * gain), round(dry[2 * i + 1] * gain)))
    return_point = -6 * RATE * 2
    restored = tail[:return_point] + dry[return_point:]
    lead = tail[:]
    lead_end = (LEAD_END - FADE_START) * RATE
    for i in range(lead_end - 2 * RATE, lead_end):
        tone = round(0.18 * 32767 * math.sin(math.tau * 571 * i / RATE))
        lead[2 * i] += tone
        lead[2 * i + 1] += tone
    for name, outro in (("dying", tail), ("return", restored), ("late-lead", lead)):
        with wave.open(str(root / (name + ".wav")), "wb") as sink:
            sink.setparams((2, 2, RATE, 0, "NONE", ""))
            sink.writeframes(intro)
            sink.writeframes(outro.tobytes())


def request(root, a, b):
    return dict(outgoingUrl=(root / (a + ".wav")).as_uri(), incomingUrl=(root / (b + ".wav")).as_uri(),
                currentTrack=dict(id="out", title=a), nextTrack=dict(id="in", title=b),
                outgoingDuration=SECONDS, incomingDuration=SECONDS, position=5,
                fadeSeconds=6, albumSequential=False, adaptiveEdges=True, references=False)
