# SPDX-License-Identifier: AGPL-3.0-or-later
"""Exercise progressive cue selection without a model, a library or audio playback."""
import argparse
import math
import os
from pathlib import Path
import tempfile
from unittest.mock import patch

from check import evaluate, check_output
from check_drops import BPM, PERIOD, SECONDS, fixtures
from fixtures import RATE, request


def pair(root, left, right):
    return dict(request(root, left, right), outgoingDuration=SECONDS, incomingDuration=SECONDS,
                style="dj", intensity=0, measureTiming=True)


def check(root, worker):
    fixtures(root)
    job = pair(root, "left", "strong")
    rows = [dict(djScanUrl=job[key], duration=SECONDS) for key in ("outgoingUrl", "incomingUrl")]
    batch = dict(djBatch=rows, energyFit=True, intensity=job["intensity"])
    steps = [dict(job, refinePass=i) for i in range(4)]
    late = dict(steps[2], position=SECONDS-3)
    unclocked = pair(root, "left", "nondance")
    local = dict(unclocked, refinePass=3)
    requests = [batch, job, *steps, late, local, dict(steps[2], assessmentOnly=True), steps[2], job, batch]
    scan, legacy, quick, full, extended, different, expired, free, probe, repeat, reset, rescan = evaluate(worker, requests)
    assert probe == (dict(extended[0], bytes=0), b""), "An audition should retain the analysis without PCM"
    assert scan == rescan and legacy == reset and extended == repeat
    assert "refinePass" not in legacy[0]
    benchmark = dict(steps[0], compareEarlyBlend=True)
    early, ordinary, later = evaluate(worker, [benchmark, dict(benchmark, measureTiming=False),
                                                dict(benchmark, refinePass=1)])
    assert early[0]["strategy"] == "energy blend" and early[0]["targetBpm"] == 0
    assert early[1] and early[1] != quick[1]
    assert ordinary[1] == quick[1] and later[1] == full[1]
    assert quick[1] == full[1] == legacy[1]
    assert quick[0]["stemFallback"] == "quick" and quick[0]["separator"] == "dsp"
    link = next(v for v in scan[0]["pairs"] if v[:2] == [0, 1])
    assert link[3] == quick[0]["beats"], (link, quick[0]["beats"])
    assert abs(link[6] - (SECONDS - quick[0]["outgoingStart"])) < 1/RATE

    for i, (info, pcm) in enumerate((quick, full, extended, different)):
        assert "error" not in info, (i, info.get("error"))
        check_output(root, "left", "strong", info, pcm, SECONDS)
        assert info["refinePass"] == i and info["earlyBeatmatch"]
        assert abs(info["targetBpm"] - BPM) < 1.
        assert .6 < info["energyFit"] <= 1. and info["drumSimilarity"] > .50
        assert info["mixDiagram"]["method"] == info["mixMethod"]
        assert info["mixDiagram"]["overlap"] == info["overlapSeconds"]
        assert any(t["method"] == info["mixMethod"] and t["score"] == info["mixScore"]
                   for t in info["mixTrials"])
        if i >= 2:
            assert info["dropFloor"] >= .47
            assert abs(math.remainder(info["dropAt"], PERIOD)) < .035
            assert info["postDb"] > -2.5
        print(f"pass {i}: {info['beats']} beats, {info['outgoingStart']:.3f} -> {info['incomingCue']:.3f}, "
              f"{info['longestOverlap']:.1f}s shared")

    additional = [dict(job, refinePass=i, bestCuePass=2) for i in range(4, 8)]
    later = list(evaluate(worker, additional))
    assert any(h.get("beats") for h, _ in later)
    assert extended[0]["beats"] >= max(16, quick[0]["beats"] + 4)
    def handoff(info):
        return info["outgoingStart"] + info["exchange"], info["incomingCue"] + info["exchange"]

    seen = [handoff(s[0]) for s in (full, extended, different)]
    for info, pcm in later:
        assert not info.get("error") and info["refinePass"] >= 4, info.get("error")
        check_output(root, "left", "strong", info, pcm, SECONDS)
        if info["localSearch"]:
            assert info["cuePass"] == 2 and handoff(info) == handoff(extended[0])
            continue
        assert info["cuePass"] == info["refinePass"]
        point = handoff(info)
        assert all(max(abs(x-y) for x, y in zip(prev, point)) > 3*PERIOD for prev in seen)
        seen.append(point)
    for previous in (full, extended):
        delta = [abs(x-y) for x, y in zip(handoff(previous[0]), handoff(different[0]))]
        assert max(delta) > 3 * PERIOD, delta
    assert not expired[1] and expired[0]["bytes"] == 0 and expired[0]["refinePass"] == 2
    assert expired[0]["error"] == "Too late to refine"
    # A short runway or a finite supply of alternate phrases must still
    # allow more work on the best render without moving its vocal and beat anchors.
    short = dict(job, refinePass=7, bestCuePass=2, remaining=4.)
    far = dict(job, refinePass=100_003, bestCuePass=2)
    tune, continued, replay, after_seek = evaluate(worker, [short, far, far, dict(far, position=SECONDS-3)])
    for (info, pcm), req in ((tune, short), (continued, far)):
        assert not info.get("error") and info["localSearch"] and info["cuePass"] == 2
        assert info["refinePass"] == req["refinePass"] and not info["reusedStems"]
        assert info["stageTrials"] == 0 and info["earlyBeatmatch"]
        assert handoff(info) == handoff(extended[0])
        check_output(root, "left", "strong", info, pcm, SECONDS)
    assert continued == replay and continued[1] != tune[1]
    assert not after_seek[1] and after_seek[0]["error"] == "Too late to refine"

    # Without a reliable clock, only the backing envelope can move.
    distant = dict(unclocked, refinePass=203)
    slow, again = evaluate(worker, [distant, distant])
    for info, pcm in (free, slow):
        assert not info.get("error") and info["localSearch"] and info["cuePass"] == 0
        assert not info["earlyBeatmatch"] and info["beats"] == 0 and info["stageTrials"] == 0
        assert handoff(info) == handoff(free[0])
        check_output(root, "left", "nondance", info, pcm, SECONDS)
    assert slow == again and slow[1] != free[1]
    print("PASS verified queue head, alternate cues, late passes, local refinement, dry seams and seek protection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    args = parser.parse_args()
    if not __debug__ or not args.worker.is_file():
        parser.error("Provide an executable worker and enable Python assertions")
    with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": "off"}):
        check(Path(folder).resolve(), args.worker.resolve())
