# SPDX-License-Identifier: AGPL-3.0-or-later
"""Check DJ groove detection and kick handoff across short breaks."""
import argparse
import array
import math
import os
from pathlib import Path
import tempfile
from unittest.mock import patch
import wave

from check import check_output, evaluate
from check_overlap import kick
from fixtures import RATE, SECONDS, request

BPM = 128
BEAT = RATE * 60 // BPM
BAR = 4 * BEAT


def render_bar(channel, mode="full"):
    data = array.array("h", [0]) * (2 * BAR)
    # Opposite channels isolate each deck. Add offbeat ticks and an end-of-bar fill.
    for frame in range(BAR):
        beat, offset = divmod(frame, BEAT)
        t = offset / RATE
        tone = 224 if channel == 0 else 288
        x = .12 * math.sin(math.tau * tone * t)
        if mode == "full":
            x += (.62 if beat != 1 else .52) * math.sin(math.tau * 77 * t) * math.exp(-24 * t)
            x += .20 * math.cos(math.tau * 3027 * t) * math.exp(-115 * t)
        elif mode == "sustained":
            x += .60 * math.cos(math.tau * 3027 * t) * math.exp(-115 * t)
            x += .15 * math.sin(math.tau * 64 * t)
        for at in ((.5, .75) if beat == 3 else (.5,)):
            dt = t - at * BEAT / RATE
            if dt >= 0:
                x += .45 * math.exp(-100 * dt) * math.cos(math.tau * 4150 * dt)
        data[2 * frame + channel] = round(32767 * x)
    return data.tobytes()


def fixtures(root):
    active = render_bar(1)
    gap = render_bar(1, "break")
    count = math.ceil(SECONDS * RATE / BAR)
    bars = {
        "left": render_bar(0) * count,
        "right": active * count,
        "early": active + 2 * gap + active * (count - 3),
        "late": 4 * gap + active + 2 * gap + active * (count - 7),
        "sustained": render_bar(1, "sustained") * count,
    }
    for name, data in bars.items():
        with wave.open(str(root / (name + ".wav")), "wb") as dst:
            dst.setparams((2, 2, RATE, 0, "NONE", ""))
            dst.writeframes(data[:4 * RATE * SECONDS])


def check(root, worker):
    fixtures(root)
    # The first strong bar may be followed immediately by two bars without kicks.
    return_bar = {"sustained": None, "early": 3, "late": 7, "right": 0}
    rows = [dict(djScanUrl=(root / (name + ".wav")).as_uri(), duration=SECONDS)
            for name in ("left", *return_bar)]
    batch, legacy = evaluate(worker, [dict(djBatch=rows, houseGrooves=True), dict(djBatch=rows)])
    links = {link[1]: link for link in batch[0]["pairs"] if link[0] == 0}
    assert [edge[:8] for edge in batch[0]["pairs"]] == legacy[0]["pairs"]
    jobs = [dict(request(root, "left", name), style="dj", measureTiming=True) for name in return_bar]
    for (name, resume), (info, pcm) in zip(return_bar.items(), evaluate(worker, jobs), strict=True):
        samples = check_output(root, "left", name, info, pcm)
        index = list(return_bar).index(name) + 1
        if info["earlyBeatmatch"]:
            link = links[index]
            assert (len(link) == 9 and link[8] is True) == info["houseGroove"], info
        else:
            assert index not in links
        swap = info["exchange"]
        entry = info["incomingCue"] + swap
        print(f"{name}: incoming handoff {entry:.3f}s, {info.get('mixMethod')}, "
              f"houseGroove={info.get('houseGroove')}, locked run {info.get('lockedRun', 0):.1f}s")
        assert abs(info["nextBpm"] - BPM) < .2, info
        if resume is None:
            # The clicks mark the tempo but the 64 Hz sub never pulses.
            assert not info.get("houseGroove", False), info
            continue

        assert info["beats"] >= 8 and abs(info["targetBpm"] - BPM) < .2, info
        assert entry >= resume * BAR / RATE - .02, (name, entry, "premature bass handoff")
        assert abs(math.remainder(entry, BEAT / RATE)) < .02, (name, entry, "off grid")
        for n in range(-4, 8):
            frame = round(swap * RATE) + n * BEAT
            if frame < 0 or frame + RATE // 20 > len(samples) // 2:
                assert n not in (-1, 0), (name, n)
                continue
            level = kick(samples, frame, int(n >= 0))
            assert level > .18, (name, n, level, "weak kick at exchange")
        if name == "right":
            assert info.get("houseGroove") is True, info
            assert info["lockedRun"] >= 2 * BAR / RATE - .1, info
    print("PASS steady groove, sustained sub and delayed kick handoffs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True)
    args = parser.parse_args()
    if not __debug__ or not args.worker.is_file():
        parser.error("Provide an executable worker and enable Python assertions")
    with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ, {"LIMUSIC_STEMS_DIR": "off"}):
        check(Path(folder).resolve(), args.worker.resolve())
