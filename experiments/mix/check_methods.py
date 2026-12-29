# SPDX-License-Identifier: AGPL-3.0-or-later
"""Exercise the DJ method chooser with local deterministic signals."""
import argparse
import math
import os
from pathlib import Path
import tempfile
from unittest.mock import patch

import fixtures
from check import check_output, evaluate
from check_layers import _isolated_decks

VARIANTS = {"vocal_reply", "hook_tease", "drum_tease"}
LAYERS = {"drum_bridge", "vocal_carry", "stem_exchange", "live_remix", "percussion_relay", "melody_swap"} | VARIANTS
METHODS = LAYERS | {"beat_cut", "bass_trade", "harmonic_blend", "eq_sweep"}
PAIRS = (("steady", "steady"), ("deck-0", "deck-1"))


def verify(info, separator):
    assert info["beats"] >= 8 and info["separator"] == separator, info
    assert info["mixRevision"] == 9, info
    trials = info["mixTrials"]
    assert len(trials) == info["mixCandidates"] > 0, info
    assert len({(t["method"], t["beats"], t.get("melodyOutgoing", False),
                 t["drumsAt"], t["musicAt"], t["hybrid"], t["tradePart"], t["interludeBeats"]) for t in trials}) == len(trials), trials
    for trial in trials:
        assert trial["method"] in METHODS and math.isfinite(trial["score"]), trial
        loop = trial["loopBeats"]
        if loop:
            assert trial["method"] == "stem_exchange" and loop == trial["interludeBeats"] == trial["beats"]
            assert loop in (16, 32, 64) and trial["cycleBeats"] in (4, 8, 16, 32, 64)
            assert 1 <= loop / trial["cycleBeats"] <= 8
        else:
            assert 0 <= trial["beats"] <= info["beats"], trial
        assert 0 <= trial["lockedRun"] <= trial["lockedOverlap"] <= trial["overlapSeconds"], trial
        assert trial["lockedRun"] <= trial["longestOverlap"] <= trial["overlapSeconds"], trial
        if trial["method"] == "stem_exchange":
            assert separator == "umxhq"
            start, stop = sorted((trial["drumsAt"], trial["musicAt"]))
            if loop:
                assert 0 < info["exchange"] < start < stop < info["duration"], trial
            else:
                assert 0 < start < info["exchange"] < stop < info["duration"], trial
        if trial["veto"]:
            assert trial["method"] in LAYERS, trial
            assert trial["method"] in VARIANTS or trial["beats"] in (4, 8, 12, 16, 20, 24, 28, 32), trial
    best = min((t for t in trials if not t["veto"]), key=lambda t: t["score"])
    assert not best["veto"]
    for key in ("lockedRun", "lockedOverlap", "sharedBeats", "overlapSeconds", "longestOverlap"):
        assert info[key] == best[key], (key, info[key], best[key])
    assert (info["mixMethod"], info["mixScore"]) == (best["method"], best["score"]), info
    diagram = info["mixDiagram"]
    assert diagram["method"] == best["method"] and diagram["beats"] == best["beats"]
    assert abs(diagram["exchange"] - info["exchange"]) < 1 / fixtures.RATE
    assert diagram["overlap"] == info["overlapSeconds"] and diagram["longest"] == info["longestOverlap"]
    for key in ("outgoing", "incoming", "shared"):
        assert len(diagram[key]) == 72
        assert all(type(v) is int and 0 <= v <= 100 for v in diagram[key])
    assert diagram["outgoing"][0] > 0 and diagram["incoming"][-1] > 0
    shared = sum(diagram["shared"]) * info["duration"] / 7200
    assert abs(shared - info["overlapSeconds"]) <= .005 * info["duration"] + .0001
    if best["method"] in VARIANTS:
        assert separator == "umxhq" and info["baseMethod"] in METHODS - VARIANTS
        assert 0 < diagram["replyFrom"] < diagram["replyTo"] < info["duration"]
        assert diagram["lyricLink"] in (0, 1, 2)
    for modes, tag in (({"live_remix", "melody_swap"}, "remix"), ({"percussion_relay"}, "preview")):
        if best["method"] in modes:
            assert 0 < diagram[tag+"From"] < diagram[tag+"To"] < info["duration"]
            assert all(info[tag+k] == diagram[tag+k] for k in ("From","To"))
            assert not info.get("baseMethod")
            if tag == "remix":
                assert type(diagram["remixOutgoing"]) is bool
                assert diagram["remixOutgoing"] == info["remixOutgoing"]
                if best["hybrid"]:
                    assert best["method"] == "live_remix" and diagram["hybrid"] and info["hybrid"]
                    assert -2 <= best["vocalShift"] == info["vocalShift"] == diagram["vocalShift"] <= 2
                    assert 0 < diagram["vocalSource"] < info["duration"]
                if best["method"] == "melody_swap":
                    assert best["melodyOutgoing"] == diagram["remixOutgoing"]
                    assert separator == "umxhq" and info["stemAffinity"] >= .56
                    assert best["beats"] >= 8 and best["lockedRun"] > 0
                    if diagram["remixOutgoing"]:
                        assert diagram["drumsAt"] < info["exchange"] < diagram["remixFrom"]
                        assert diagram["leadSwap"] < diagram["remixFrom"] < diagram["remixTo"] < diagram["musicAt"]
                    else:
                        assert diagram["musicAt"] < diagram["remixFrom"] < diagram["remixTo"]
                        assert diagram["remixTo"] < min(diagram["drumsAt"], info["exchange"], diagram["vocalIn"])
                elif diagram["remixOutgoing"]:
                    assert diagram["remixTo"] <= diagram["leadSwap"]
                else:
                    assert diagram["remixFrom"] < diagram["vocalIn"]
        else:
            assert tag+"From" not in diagram and tag+"To" not in info
    if info.get("baseMethod", best["method"]) in {"stem_exchange","live_remix","percussion_relay"}:
        assert separator == "umxhq" and info["stemAffinity"] >= .65
        markers = [diagram[k] for k in ("drumsAt", "musicAt")]
        assert markers == [best["drumsAt"], best["musicAt"]]
        if best["loopBeats"]:
            assert 0 < diagram["exchange"] < min(markers) < max(markers) < info["duration"]
            for key in ("interludeFrom", "interludeTo", "interludeBeats", "loopBeats", "cycleBeats"):
                assert info[key] == diagram[key]
            assert info["loopExtension"] > 0 and "vocalExtension" not in info
            assert abs(info["exchange"] - diagram["interludeFrom"]) <= .006
            assert info["musicAt"] == diagram["interludeTo"]
            assert diagram.get("vocalShift", 0) == best["vocalShift"] == info.get("vocalShift", 0)
        else:
            assert 0 < min(markers) < diagram["exchange"] < max(markers) < info["duration"]
    if best["tradePart"]:
        part = best["tradePart"]
        assert part == diagram["tradePart"] == info["tradePart"] and part in ("drums", "music")
        assert 0 < diagram["tradeFrom"] < diagram["tradeTo"] < diagram[part+"At"]
    layered = info["stemMix"]
    if best["method"] in LAYERS:
        assert layered, info
    elif separator == "dsp" or best["method"] == "beat_cut":
        assert not layered, info
    assert (info.get("technique") == "ai_stems") == (layered and separator == "umxhq"), info


def exercise(root, worker, separator):
    jobs = [dict(fixtures.request(root, *pair), style="dj", measureTiming=True) for pair in PAIRS]
    first = list(evaluate(worker, jobs))
    # A fresh worker sees the pairs in reverse order with different metadata and cached cues.
    changed = [dict(job, currentTrack={"id": "new-a", "title": "X"},
                    nextTrack={"id": "new-b", "title": "Y"},
                    outgoingLines=[[25, 32], [33, 40], [43, 49]],
                    incomingLines=[[0, 6], [7, 8], [8.5, 16], [21, 25]])
               for job in reversed(jobs)]
    replay = list(evaluate(worker, changed))
    for pair, (info, pcm), (other, data) in zip(PAIRS, first, reversed(replay), strict=True):
        verify(info, separator)
        verify(other, separator)
        check_output(root, *pair, info, pcm)
        for key in ("mixMethod", "mixTrials", "mixDiagram", "outgoingStart", "incomingCue", "exchange", "duration"):
            assert info[key] == other[key], (pair, key, info[key], other[key])
        assert pcm == data, (pair, "Rendered samples changed on replay")
        print(separator, *pair, info["mixMethod"], "from", info["mixCandidates"], "trials")
    aligned, independent = (info for info, _ in first)
    assert aligned["mixMethod"] == "beat_cut" and not aligned["stemMix"], aligned
    assert independent["mixCandidates"] > 1 and independent["stemMix"], independent

    if separator == "umxhq":
        # A loop request cannot override the listener's choice on a later pass.
        retry = dict(jobs[1], refinePass=3, auditionRound=3, loopBars=4, avoidStemExchange=True)
        (alternate, audio), = evaluate(worker, [retry])
        assert audio and "mixMethod" in alternate and alternate["mixMethod"] != "stem_exchange", alternate
        assert not alternate.get("loopBeats")
        for trial in alternate["mixTrials"]:
            assert trial["method"] != "stem_exchange" or trial["veto"] == "listener rating", trial
        check_output(root, *PAIRS[1], alternate, audio)

    standard = dict(jobs[1], style="balanced")
    unlocked = dict(fixtures.request(root, "steady", "far"), style="dj", measureTiming=True)
    for dj, (info, pcm) in enumerate(evaluate(worker, [standard, unlocked])):
        assert pcm and not info.get("mixMethod") and not info.get("mixTrials"), info
        assert not info.get("stemMix"), info
        assert bool(info.get("mixDiagram")) == bool(dj), info
        if dj:
            assert info["mixDiagram"]["beats"] == 0
            assert len(info["mixDiagram"]["outGain"]) == len(info["mixDiagram"]["inGain"]) == 72
    print("PASS", separator, "winner, method diversity, sample replay and playback isolation")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    parser.add_argument("--stems", type=Path, help="Also test the local UMX-HQ package")
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without Python optimization so checks are enabled")
    if not args.worker.is_file() or (args.stems and not args.stems.is_dir()):
        parser.error("Expected an executable worker and an optional stems directory")
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder).resolve()
        fixtures.probe(root / "steady.wav", 120)
        fixtures.probe(root / "far.wav", 157)
        _isolated_decks(root)
        with patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": "off"}):
            exercise(root, args.worker.resolve(), "dsp")
        if args.stems:
            with patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": str(args.stems.resolve())}):
                exercise(root, args.worker.resolve(), "umxhq")
