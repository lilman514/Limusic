# SPDX-License-Identifier: AGPL-3.0-or-later
"""Check DJ drop selection on isolated decks, including the dry continuation."""
import argparse
import array
import math
import os
from pathlib import Path
import tempfile
from unittest.mock import patch
import wave

import check_house as house
from check import check_output, evaluate
from check_overlap import kick
from fixtures import RATE, request

SECONDS = 180
BPM = 160
PERIOD = 60 / BPM
DROP = 48


def bar(channel, bpm=BPM, mode="full"):
    beat = round(RATE * 60 / bpm)
    with patch.multiple(house, BPM=bpm, BEAT=beat, BAR=4 * beat):
        return house.render_bar(channel, mode)


def fixtures(root):
    full = bar(1)
    soft = array.array("h", (round(.32 * x) for x in array.array("h", full))).tobytes()
    intro = round(DROP / (4 * PERIOD))
    # A single loud bar at 24 seconds should lose to sustained kicks at 48.
    patterns = {
        "left": [bar(0)],
        "slower": [bar(0, 156)],
        "build": [soft] * intro + [full],
        "decoy": [soft] * 16 + [full] + [soft] * (intro - 17) + [full],
        "sub": [soft] * intro + [bar(1, mode="sustained")],
        "strong": [full],
        "quiet": [bar(0, 96, "break")],
        "nondance": [bar(1, 96, "break")],
    }
    for name, bars in patterns.items():
        with wave.open(str(root / (name + ".wav")), "wb") as out:
            out.setparams((2, 2, RATE, 0, "NONE", ""))
            remaining = SECONDS * RATE * 4
            for block in bars[:-1]:
                out.writeframesraw(block)
                remaining -= len(block)
            while remaining > 0:
                out.writeframesraw(bars[-1][:remaining])
                remaining -= len(bars[-1])
    return list(patterns)


def match(root, pair, info, samples):
    left, right = pair
    assert info.get("dropMatch") and info["earlyBeatmatch"], (pair, "no drop selected")
    assert info["beats"] >= 8 and abs(info["nextBpm"] - BPM) < .2, pair
    source_bpm = 156 if left == "slower" else BPM
    assert info["tempoRamp"] == (source_bpm != BPM), pair
    assert abs(info["inputBpm"] - source_bpm) < .2, pair
    assert source_bpm - .2 <= info["targetBpm"] <= BPM + .2, pair
    take, swap = info["dropAt"], info["exchange"]
    assert info["mixDiagram"]["dropAt"] == take, pair
    assert info["mixDiagram"]["tempoRamp"] == info["tempoRamp"], pair
    assert DROP - .02 <= take < DROP + 8 * PERIOD + .02, (pair, take)
    assert abs(math.remainder(take, PERIOD)) < .02, (pair, take, "off grid")
    assert info["postDb"] > -2.5, (pair, info["postDb"], "soft continuation")

    # Integrate the smooth change in beat length. A single middle tempo
    # would miss the exchange by about 30 ms on the 156 to 160 BPM pair.
    beats = info["beats"]
    first, last = 60 / info["inputBpm"], 60 / info["nextBpm"]

    def clock(index):
        u = index / beats
        return beats * (first * u + (last - first) * u**3 * (1 - .5 * u))

    pivot = min(range(beats), key=lambda i: abs(clock(i) - swap))
    assert abs(clock(pivot) - swap) < .001, (pair, "tempo ramp", clock(pivot), swap)
    expected = take + (beats - pivot) * last
    assert abs(expected - info["incomingCue"] - info["duration"]) < 1 / RATE, (pair, expected)

    # Keep testing the kick after the player returns to the incoming stream.
    resume = round((info["incomingCue"] + info["duration"]) * RATE)
    with wave.open(str(root / (right + ".wav")), "rb") as src:
        src.setpos(resume)
        samples.extend(x / 32768 for x in array.array("h", src.readframes(8 * RATE)))
    for n in range(-4, 16):
        t = clock(pivot + n) if pivot + n < beats else take + n * PERIOD - info["incomingCue"]
        start = round(t * RATE)
        assert 0 <= start <= len(samples) // 2 - RATE // 20, (pair, n, t)
        level = kick(samples, start, int(n >= 0))
        assert level > .18, (pair, n, level, "missing kick")


def check(root, worker):
    names = fixtures(root)
    rows = [dict(djScanUrl=(root / (name + ".wav")).as_uri(), duration=SECONDS) for name in names]
    pairs = [("left", "build"), ("slower", "build"), ("left", "decoy"),
             ("left", "sub"), ("left", "strong"), ("quiet", "nondance")]
    jobs = [dict(request(root, *pair), style="dj", measureTiming=True,
                 outgoingDuration=SECONDS, incomingDuration=SECONDS) for pair in pairs]
    balanced = dict(jobs[0], style="balanced")
    # Re-use the same worker across mode changes to exercise its intro cache.
    scan = dict(djBatch=rows, houseGrooves=True, energyFit=True)
    requests = [scan, dict(scan, remixFit=True), dict(djBatch=rows, remixFit=True),
                balanced, jobs[0], balanced, *jobs[1:]]
    (batch, _), (scored, data), again, before, first, after, *rest = evaluate(worker, requests)
    assert not data and (scored, data) == again
    assert "durations" not in batch and scored["durations"] == [SECONDS] * len(rows)
    if (worker.parent / ("ffprobe" + worker.suffix)).is_file():
        sample = [dict(rows[0], duration=0), None, dict(rows[1], duration=SECONDS-.4)]
        ((measured, _),) = evaluate(worker, [dict(djBatch=sample, remixFit=True)])
        assert measured["durations"] == [SECONDS, 0, SECONDS], measured
    assert all(len(row) == 10 for row in batch["pairs"])
    assert [row[:10] for row in scored["pairs"]] == batch["pairs"]
    assert all(len(row) == 11 and math.isfinite(row[10]) and 0 <= row[10] <= 1 for row in scored["pairs"])
    fit = {(names[row[0]], names[row[1]]): row[10] for row in scored["pairs"]}
    # Nearly identical tempo and percussion. One entry loses its low end.
    assert fit["left", "strong"] >= .70 and fit["left", "sub"] < .30, fit
    assert fit["slower", "strong"] > fit["slower", "sub"], fit
    assert before == after, "balanced audio changed after DJ mode"
    normal, pcm = before
    check_output(root, *pairs[0], normal, pcm, SECONDS)
    assert not normal.get("dropMatch") and normal["incomingCue"] < 1., normal
    assert batch["measured"] == list(range(len(rows))), batch
    links = {(names[row[0]], names[row[1]]): row for row in batch["pairs"]}
    for pair, (info, pcm) in zip(pairs, [first, *rest], strict=True):
        samples = check_output(root, *pair, info, pcm, SECONDS)
        print(f"{pair[0]} -> {pair[1]}: cue {info['incomingCue']:.3f}s, "
              f"drop {info.get('dropAt', 0):.3f}s, post {info['postDb']:+.2f} dB")
        assert info["earlyBeatmatch"] == (pair in links), pair
        if pair in links:
            link = links[pair]
            assert abs(info["targetBpm"] - link[2]) < .001 and info["beats"] == link[3], pair
            assert abs(SECONDS - info["outgoingStart"] - link[6]) < 1 / RATE, pair
            assert abs(SECONDS - info["outgoingStart"] - info["exchange"] - link[5]) < 1 / RATE, pair
            if len(link) > 7:
                assert abs(link[7] - info["drumSimilarity"]) < 1e-6, pair
        if pair[1] in {"build", "decoy"}:
            match(root, pair, info, samples)
            assert links[pair][9] > .8, (pair, "low energy after drop")
            assert links[pair][8] is True, (pair, "unmarked in queue scan")
        else:
            assert not info.get("dropMatch") and info["incomingCue"] < 1., pair
    print("PASS sustained drop, false peak, steady sub, intact entry, non-dance, scan and playback parity")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    args = parser.parse_args()
    if not __debug__ or not args.worker.is_file():
        parser.error("Provide an executable worker and enable Python assertions")
    with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": "off"}):
        check(Path(folder).resolve(), args.worker.resolve())
