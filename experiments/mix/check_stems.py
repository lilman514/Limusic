# SPDX-License-Identifier: AGPL-3.0-or-later
"""Opt-in local UMX-HQ integration checks using generated test signals only."""
import argparse
import os
from pathlib import Path
import tempfile
from unittest.mock import patch

import fixtures
from check import check_output, evaluate
from check_layers import _isolated_decks, drive

DECKS = ("deck-0", "deck-1")


def run(worker, package, jobs):
    with patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": str(package)}):
        return list(evaluate(worker, jobs))


def check_dsp(root, result):
    info, pcm = result
    assert info.get("separator") == "dsp" and info.get("technique") != "ai_stems", info
    assert info["earlyBeatmatch"] and info["beats"] >= 8, info
    check_output(root, *DECKS, info, pcm)


def check_stems(root, worker, package):
    fixtures.cases(root)
    _isolated_decks(root)
    dj = dict(fixtures.request(root, *DECKS), style="dj", measureTiming=True)
    balanced = dict(dj, style="balanced")
    unclocked = dict(fixtures.request(root, "steady", "far"), style="dj", measureTiming=True)

    missing = root / "missing"
    fallback, standard = run(worker, missing, [dj, balanced])
    check_dsp(root, fallback)
    timing, dry_mix = fallback
    assert not missing.exists()

    incomplete = root / "incomplete" / "umxhq"
    incomplete.mkdir(parents=True)
    (incomplete / "vocals-b62c91ce.pth").write_bytes(b"incomplete")
    partial, = run(worker, incomplete.parent, [dj])
    check_dsp(root, partial)
    assert partial[1] == dry_mix, "Incomplete package changed the DSP mix"

    late = dict(dj, position=timing["outgoingStart"] - 1.5)
    # Keep the worker alive so that a successful separation cannot leak into later jobs.
    ai, urgent, normal, unlocked = run(worker, package, [dj, late, balanced, unclocked])
    info, pcm = ai
    assert info.get("separator") == "umxhq" and info.get("technique") == "ai_stems", info
    assert type(info.get("stemMs")) is int and info["stemMs"] >= 0, info
    assert info["earlyBeatmatch"] and info["beats"] >= 8, info
    for key in ("outgoingStart", "incomingCue", "duration", "beats", "targetBpm", "exchange"):
        assert info[key] == timing[key], (key, info[key], timing[key])
    check_output(root, *DECKS, info, pcm)
    assert pcm != dry_mix, "AI metadata reported but the rendered mix is unchanged"

    check_dsp(root, urgent)
    assert urgent[1] == dry_mix, "Late request must use the DSP mix"
    for (header, data), names in ((normal, DECKS), (unlocked, ("steady", "far"))):
        assert header.get("separator") != "umxhq" and header.get("technique") != "ai_stems", header
        check_output(root, *names, header, data)
    assert normal[1] == standard[1], "Local stems changed balanced playback"
    assert unlocked[0]["beats"] == 0, unlocked[0]
    print(f"PASS UMX-HQ in {info['stemMs']} ms, DSP fallback, cue safety and playback isolation")

    # A false lyric timestamp alone cannot lengthen an instrumental mix.
    with patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": "off"}):
        drive(root, worker, evaluate, check_output)
    names = ("drive-0", "drive-1")
    job = dict(fixtures.request(root, *names), style="dj", measureTiming=True)
    (plan, _), = run(worker, missing, [job])
    release = plan["outgoingStart"] + plan["duration"] + .35
    job["outgoingLines"] = [[release - 6, release]]
    (extended, data), = run(worker, package, [job])
    assert extended["technique"] == "ai_stems" and extended["vocalExtension"] < .001
    assert extended["outgoingStart"] + extended["leadSwap"] < release
    assert extended["leadSwap"] <= extended["vocalIn"] < extended["duration"] - .1
    assert extended["exchange"] == plan["exchange"] and extended["incomingCue"] == plan["incomingCue"]
    check_output(root, *names, extended, data)
    print("PASS false lyric ignored, unchanged kick and exact dry resume")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    parser.add_argument("--stems", type=Path, required=True)
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without Python optimization so checks are enabled")
    if not args.worker.is_file() or not args.stems.is_dir():
        parser.error("Expected a worker executable and a local stems package directory")
    with tempfile.TemporaryDirectory() as folder:
        check_stems(Path(folder).resolve(), args.worker.resolve(), args.stems.resolve())
