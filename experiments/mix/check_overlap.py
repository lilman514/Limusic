# SPDX-License-Identifier: AGPL-3.0-or-later
"""Measure sustained DJ overlap and kick ownership in rendered PCM."""
import argparse
import array
import math
import os
from pathlib import Path
import tempfile
from unittest.mock import patch
import wave

from check import check_output, evaluate
from check_layers import _isolated_decks, _overlap
from fixtures import RATE, SECONDS, probe, request


def accented(root):
    # Same grid and sub, different offbeats and accents.
    with wave.open(str(root / "deck-1.wav"), "rb") as src:
        bar = array.array("h", src.readframes(2 * RATE))
    for beat in range(4):
        for i in range(RATE // 2):
            off = i / RATE - .25
            click = 0.
            if off >= 0 and beat != 2:
                click = .60 * math.exp(-110 * off) * math.cos(math.tau * 4200 * off)
            j = beat * RATE + 2 * i + 1
            bar[j] = round((bar[j] + 32767 * click) * (.78 if beat == 1 else 1))
    with wave.open(str(root / "accented.wav"), "wb") as dst:
        dst.setparams((2, 2, RATE, 0, "NONE", ""))
        dst.writeframes(bar.tobytes() * (SECONDS // 2))

    # A sparse kit and an intermittent semitone clash share the same tempo.
    # Neither has enough compatible material for the sustained arrangement.
    for name in ("sparse", "clash"):
        data = bar[:]
        for i in range(2*RATE):
            if name == "clash" and i < RATE//2:
                data[2*i+1] += round(4000 * (math.sin(math.tau * 234 * i/RATE)
                                             - math.sin(math.tau * 294 * i/RATE)))
            if name == "sparse" and i % (RATE//2) > RATE//12:
                data[2*i+1] = round(.015 * data[2*i+1])
        with wave.open(str(root / (name+".wav")), "wb") as dst:
            dst.setparams((2, 2, RATE, 0, "NONE", ""))
            dst.writeframes(data.tobytes() * (SECONDS // 2))


def kick(samples, start, channel):
    # Measure the 77 Hz attack over the first 50 ms of the beat.
    window = samples[2 * start + channel:2 * (start + RATE // 20):2]
    a = sum(v * math.sin(math.tau * 77 * i / RATE) for i, v in enumerate(window))
    b = sum(v * math.cos(math.tau * 77 * i / RATE) for i, v in enumerate(window))
    return 2 * math.hypot(a, b) / len(window)


def layered(name, info, samples):
    assert info["beats"] >= 8 and abs(info["targetBpm"] - 120.) < .2, info
    beat = 60 / info["targetBpm"]
    total, run = _overlap(samples)
    print(name, "within 12 dB for", total, "s total,", run, "s continuously")
    assert abs(info["overlapSeconds"] - total) <= .11, (info["overlapSeconds"], total)
    assert abs(info["longestOverlap"] - run) <= .11, (info["longestOverlap"], run)
    for n in range(-4, 4):
        at = round((info["exchange"] + n * beat) * RATE)
        assert 0 <= at <= len(samples) // 2 - RATE // 20, at
        main = kick(samples, at, int(n >= 0))
        other = kick(samples, at, int(n < 0))
        assert .18 < main < .48 and other < .50 * main, (name, n, main, other)
    assert run >= 8 * beat - .001, (name, run, "expected two continuous bars")


def unclocked(root, worker):
    # Separate channels give an independent reading of each deck after the fade.
    for name, channel, peak in (("left", 0, 5000), ("right", 1, 5000), ("quiet", 1, 250)):
        data = array.array("h", [0]) * (2 * RATE)
        for i in range(RATE):
            data[2*i+channel] = round(peak * math.sin(math.tau * 180 * i / RATE))
        with wave.open(str(root / (name + ".wav")), "wb") as dst:
            dst.setparams((2, 2, RATE, 0, "NONE", ""))
            dst.writeframes(data.tobytes() * SECONDS)
    cases = ["right", "quiet"]
    jobs = [dict(request(root, "left", name), style="dj") for name in cases]
    for name, (info, pcm) in zip(cases, evaluate(worker, jobs), strict=True):
        samples = check_output(root, "left", name, info, pcm)
        assert not info["beats"] and not info["earlyBeatmatch"], info
        assert not {"lockedRun", "lockedOverlap", "mixMethod", "separator", "stemMix"}.intersection(info), info
        total, longest = _overlap(samples)
        assert (0 < total < info["duration"]) if name == "right" else total == 0
        assert abs(info["overlapSeconds"] - total) < .001, info
        assert abs(info["longestOverlap"] - longest) < .001, info
        diagram = info["mixDiagram"]
        assert diagram["method"] == info["strategy"].replace(" ", "_").replace("-", "_")
        assert diagram["overlap"] == info["overlapSeconds"] and diagram["beats"] == 0
        for key in ("outgoing", "incoming", "shared", "outGain", "inGain"):
            assert len(diagram[key]) == 72 and all(0 <= value <= 100 for value in diagram[key])
        assert diagram["outGain"][0] == diagram["inGain"][-1] > 0
        assert diagram["outGain"][-1] == diagram["inGain"][0] == 0
        # Independently reconstruct the two visible waveforms from the isolated channels.
        energy = [[0.] * 72 for _ in range(2)]
        for i, value in enumerate(samples):
            energy[i%2][(i//2)*72//(len(samples)//2)] += value*value
        peak = max(map(max, energy))
        for plotted, levels in zip(("outgoing", "incoming"), energy, strict=True):
            expected = [round(100*(power/peak)**.34) for power in levels]
            assert max(abs(a-b) for a,b in zip(diagram[plotted], expected, strict=True)) <= 1
        assert abs(sum(diagram["shared"]) * info["duration"] / 7200 - total) < .01
        print(name, "unclocked overlap", total, "s total,", longest, "s continuously")


def check(root, worker):
    unclocked(root, worker)
    probe(root / "steady.wav", 120)
    probe(root / "far.wav", 157)
    _isolated_decks(root)
    accented(root)
    pairs = [("steady", "steady"), ("steady", "far"), ("deck-0", "deck-1"), ("deck-0", "accented")]
    pairs.extend([("deck-0", "sparse"), ("deck-0", "clash")])
    jobs = [dict(request(root, *pair), style="dj", measureTiming=True) for pair in pairs]
    for (a, b), (info, pcm) in zip(pairs, evaluate(worker, jobs), strict=True):
        samples = check_output(root, a, b, info, pcm)
        if b == "steady":
            with wave.open(str(root / "steady.wav"), "rb") as src:
                src.setpos(round(info["outgoingStart"] * RATE))
                dry = array.array("h", src.readframes(len(samples) // 2))
            assert info["beats"] >= 8 and info["overlapSeconds"] <= .1
            assert max(abs(v - x / 32768) for v, x in zip(samples, dry, strict=True)) < 1e-4
        elif b == "far":
            assert not info["beats"] and not info.get("mixCandidates") and not info.get("stemMix")
        elif b in ("sparse", "clash"):
            assert info["beats"] >= 8 and info["mixBeats"] < 8, info
            assert _overlap(samples)[1] < 4., info
        else:
            layered(b, info, samples)
            if b == "accented":
                assert info["mixBeats"] >= 8 and info["sharedBeats"] >= 8
                assert info["lockedOverlap"] <= info["overlapSeconds"]
                assert any(t["beats"] == 0 for t in info["mixTrials"])
    print("PASS sustained overlap, single kick, sparse kit, harmonic clash and timing guards")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    args = parser.parse_args()
    if not __debug__ or not args.worker.is_file():
        parser.error("Provide an executable worker and enable Python assertions")
    with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": "off"}):
        check(Path(folder).resolve(), args.worker.resolve())
