"""Check the Limusic worker output and transition timing."""
import argparse
import array
import json
import math
from pathlib import Path
import random
import subprocess
import tempfile
import wave

import fixtures
from check_layers import layers
from check_drums import drums
from check_lead import leads
from fixtures import RATE, SECONDS
from proxy import serve

BUILD = Path(__file__).resolve().parents[2] / "build"
PREVIEW = BUILD / "mix-preview" / "limusic-mix-preview.exe"


def evaluate(exe, jobs):
    commands = b"".join(json.dumps(job).encode() + b"\n" for job in jobs)
    process = subprocess.run([exe], input=commands, capture_output=True,
                             timeout=110, cwd=exe.parent, check=True)
    cursor = 0
    for job in jobs:
        end = process.stdout.index(b"\n", cursor)
        info = json.loads(process.stdout[cursor:end])
        size = info.get("bytes", 0)
        pcm = process.stdout[end + 1:end + 1 + size]
        assert len(pcm) == size and size % 8 == 0
        cursor = end + 1 + size
        yield info, pcm
    assert cursor == len(process.stdout)


def source(path, start, length):
    with wave.open(str(path), "rb") as f:
        f.setpos(start)
        return [v / 32768 for v in array.array("h", f.readframes(length))]


def check_output(root, a, b, info, pcm, seconds=SECONDS):
    assert info["rate"] == info["incomingRate"] == RATE
    samples = array.array("f", pcm)
    assert samples and all(math.isfinite(s) and abs(s) <= 1 for s in samples)
    frames = len(samples) // 2
    assert RATE <= frames == round(info["duration"] * RATE) <= 30 * RATE
    assert info["incomingCue"] >= 0 and info["outgoingStart"] > 5
    levels = info["overview"]
    assert len(levels) == 72 and max(levels) > 0
    assert all(type(level) is int and 0 <= level <= 100 for level in levels)
    assert info["reason"] in {"vocal", "key", "energy", "tempo", "lowConfidence",
                              "gentle", "quiet", "beat", "phrase", "outro"}
    assert type(info["beats"]) is int and (info["beats"] > 0) == (info["targetBpm"] > 0)
    if info["strategy"] == "bass swap":
        assert 0 < info["bassSwap"] < info["duration"]
    else:
        assert info["bassSwap"] == 0
    # Check both channels of the dry 80 ms at each handoff, including stretched pairs.
    size = round(0.08 * RATE)
    first = round(info["outgoingStart"] * RATE)
    last = round((info["incomingCue"] + info["duration"]) * RATE)
    assert first < RATE * seconds and last <= RATE * seconds
    assert list(samples[:size * 2]) == source(root / (a + ".wav"), first, size), (a, b, "opening")
    assert list(samples[-size * 2:]) == source(root / (b + ".wav"), last - size, size), (a, b, "ending")
    return samples


def check_audio(root, a, b, info, pcm):
    samples = check_output(root, a, b, info, pcm)
    reasons = {"far": "tempo", "middle": "vocal", "bed": "quiet"}
    assert info["reason"] == reasons.get(b, "beat")
    if b in ("steady", "near", "slow", "intro", "loud"):
        expected = {"near": 124, "slow": 116}.get(b, 120)
        assert abs(info["inputBpm"] - 120) < 0.3 and abs(info["nextBpm"] - expected) < 0.3
        assert info["strategy"] == "bass swap" and info["targetBpm"] > 0
    if b in ("steady", "near", "slow"):
        pulses = []
        for i in range(0, len(samples), 480):
            t = i / (RATE * 2)
            if max(samples[i:i + 480]) > 0.17 and (not pulses or t - pulses[-1] > 0.16):
                pulses.append(t)
        assert len(pulses) == info["beats"] == 16, pulses
        interval = 60 / info["targetBpm"]
        assert max(abs(v - u - interval) for u, v in zip(pulses, pulses[1:])) < 0.012
    if b == "intro":
        assert 1.5 < info["incomingCue"] <= 1.75 and info["outgoingStart"] + info["duration"] < 49
    if b in ("far", "middle"):
        assert info["targetBpm"] == 0 and info["duration"] <= 2.5
    if b == "bed":
        assert info["targetBpm"] == 0 and info["duration"] > 3


def adjustments(root, worker, base):
    # Exercise live controls on the same pair, including a late retry and a full reset.
    changes = [
        {}, {"style": "natural"}, {"style": "dj"}, {"style": "balanced"},
        {"intensity": 0}, {"intensity": 100}, {"fadeSeconds": 1},
        {"position": 44.1, "style": "dj"}, {"position": 44.1, "style": "natural"},
        {"style": "dj", "intensity": -1}, {"style": "dj", "intensity": 101}, {},
    ]
    jobs = [base | {"fadeSeconds": 7} | change for change in changes]
    outputs = list(evaluate(worker, jobs))
    for job, (info, pcm) in zip(jobs, outputs, strict=True):
        if job["position"] > 44 and job["style"] == "dj":
            assert info.get("error") and not pcm
            continue
        check_output(root, "steady", "steady", info, pcm)
        assert info["outgoingStart"] > job["position"] + 0.3
        assert info["incomingCue"] == 0
    stats = [info for info, _ in outputs]
    assert [stats[i]["beats"] for i in (1, 3, 2)] == [8, 16, 32]
    assert stats[4]["duration"] < stats[0]["duration"] < stats[5]["duration"]
    assert stats[6]["duration"] == 1 and stats[6]["beats"] == 0
    assert stats[9]["duration"] < stats[10]["duration"]
    assert outputs[0] == outputs[3] == outputs[-1]
    print("Styles, intensity, late change and reset passed")
    return len(jobs)


def compressed(root, worker):
    # Decoder overshoot at an otherwise dry seam must not invalidate a whole mix.
    fixtures.probe(root / "hot.wav", 120, level=2.5)
    for fmt, codec in [("mp3", "libmp3lame"), ("webm", "libopus"), ("m4a", "aac"), ("flac", "flac")]:
        subprocess.run([worker.parent / "ffmpeg.exe", "-nostdin", "-loglevel", "error",
                        "-i", root / "hot.wav", "-c:a", codec, root / f"{fmt}.{fmt}"],
                       timeout=20, check=True)
    with serve(root) as urls:
        pairs = [("mp3", "webm"), ("m4a", "flac"), ("webm", "m4a"), ("flac", "mp3")]
        jobs = [dict(fixtures.request(root, a, b), outgoingUrl=urls[a], incomingUrl=urls[b])
                for a, b in pairs]
        for pair, (info, pcm) in zip(pairs, evaluate(worker, jobs), strict=True):
            assert info.get("beats") == 16, (pair, info)
            assert pcm and all(math.isfinite(s) and abs(s) <= 1 for s in array.array("f", pcm)), pair
        print("Compressed audio handoffs passed")
        return len(jobs)


def club(root, worker):
    fixtures.club_edges(root)
    length = fixtures.CLUB_SECONDS
    jobs = [dict(fixtures.request(root, "exit", track), style=style,
                 outgoingDuration=length, incomingDuration=length)
            for track, style in (("entry", "balanced"), ("entry", "dj"), ("entry", "natural"),
                                 ("entry", "balanced"), ("protected", "dj"), ("notes", "dj"))]
    outputs = list(evaluate(worker, jobs))
    assert outputs[0] == outputs[3]
    for job, (info, pcm) in zip(jobs, outputs, strict=True):
        track = job["nextTrack"]["title"]
        samples = check_output(root, "exit", track, info, pcm, length)
        if job["style"] == "dj":
            start = round(info["outgoingStart"] * RATE)
            resume = round((info["incomingCue"] + info["duration"]) * RATE)
            for name, file, frame in (("djExit", "exit", start - 4 * RATE), ("djEntry", track, resume)):
                raw = source(root / (file + ".wav"), frame, 4 * RATE)
                rms = math.sqrt(sum(s * s for s in raw) / len(raw))
                assert abs(info[name]["energy"] - rms) < 1e-6
                assert info[name]["pulse"] == (1 if track == "entry" else 0)
                assert abs(info[name]["bpm"] - 120) < 0.01
        else:
            assert "djExit" not in info and "djEntry" not in info
        if job["style"] != "dj" or track != "entry":
            assert info["beats"] == 0 and info["incomingCue"] == 0
            assert abs(info["outgoingStart"] + info["duration"] - length) < 1 / RATE
            if track == "entry":
                expected = 1.54 if job["style"] == "natural" else 2.2
                assert abs(info["duration"] - expected) < 1 / RATE
            continue

        assert info["strategy"] == "bass swap" and info["confidence"] >= 0.78
        for trim in (length - info["outgoingStart"] - info["duration"], info["incomingCue"]):
            assert 0 < trim <= 8.001 and abs(trim - 2 * round(trim / 2)) < 0.01
        # Include the last unprocessed bar of A and two bars of B after resuming.
        joined = array.array("f", source(root / "exit.wav", start - 2 * RATE, 2 * RATE))
        joined.extend(samples)
        joined.extend(source(root / "entry.wav", resume, 4 * RATE))
        pulses = []
        for i in range(0, len(joined), 480):
            t = i / (2 * RATE)
            if max(joined[i:i + 480]) > 0.17 and (not pulses or t - pulses[-1] > 0.16):
                pulses.append(t)
        gaps = [v - u for u, v in zip(pulses, pulses[1:])]
        assert pulses[0] < 0.501 and pulses[-1] >= info["duration"] + 5.49
        assert all(abs(gap - 0.5) < 0.012 for gap in gaps), pulses
        print("DJ inactive edges, longest pulse interval", round(max(gaps), 3), "s")
    unknown = dict(fixtures.request(root, "bed", "bed"), style="dj")
    info, pcm = next(evaluate(worker, [unknown]))
    assert pcm and info["djExit"] == info["djEntry"] == {}
    return len(jobs) + 1


def outro(root, worker):
    fixtures.outro_edges(root)
    cases = [("dying", "far", "dj"), ("dying", "bed", "dj"),
             ("return", "far", "dj"), ("late-lead", "far", "dj"),
             ("dying", "far", "balanced"), ("dying", "far", "natural")]
    jobs = [dict(fixtures.request(root, a, b), style=style) for a, b, style in cases]
    for (a, b, style), (info, pcm) in zip(cases, evaluate(worker, jobs), strict=True):
        samples = check_output(root, a, b, info, pcm)
        start = info["outgoingStart"]
        end = start + info["duration"]
        assert info["targetBpm"] == 0, (a, b, style, info)
        if style != "dj":
            duration = 1.54 if style == "natural" else 2.2
            assert abs(end - SECONDS) < 1 / RATE and abs(info["duration"] - duration) < 1 / RATE
        elif a == "dying":
            assert fixtures.FADE_START - 8 <= start <= fixtures.FADE_START + 4, (a, b, info)
            assert info["reason"] == "outro", info
            print("DJ fade against", b, "begins", round(SECONDS - start, 2), "s before the end")
        elif a == "return":
            assert abs(end - SECONDS) < 1 / RATE, info
        else:
            # The last 100 ms of the centered 571 Hz lead must still be audible.
            assert end >= fixtures.LEAD_END, info
            frame = fixtures.LEAD_END * RATE - RATE // 10
            k = frame - round(start * RATE)
            if k > 0:
                lead = samples[2 * k:2 * (k + RATE // 10):2]
                level = sum(v * math.sin(math.tau * 571 * (frame + i) / RATE)
                            for i, v in enumerate(lead)) * 2 / len(lead)
                assert level > 0.09, (level, info)
    return len(jobs)


def dj_profiles(root, worker):
    jobs = [
        {"djScanUrl": (root / "steady.wav").as_uri(), "duration": SECONDS},
        {"djScanUrl": (root / "dying.wav").as_uri(), "duration": SECONDS},
        {"djScanUrl": "http://127.0.0.1:12345/unused", "duration": SECONDS},
        dict(fixtures.request(root, "dying", "steady"), style="dj"),
    ]
    results = list(evaluate(worker, jobs))
    for info, pcm in results[:2]:
        assert info["bytes"] == 0 and not pcm
        for tag in ("djEntry", "djExit"):
            edge = info[tag]
            assert abs(edge["bpm"] - 120) < .5 and edge["pulse"] > .6, edge
            assert edge["energy"] > .03 and 0 <= edge["voice"] <= 1 and 0 <= edge["bass"] <= 1
            assert len(edge["pitch"]) in (0, 12)
    assert "error" in results[2][0] and not results[2][1]
    info, pcm = results[3]
    check_output(root, "dying", "steady", info, pcm)
    assert info["strategy"] == "bass swap" and info["reason"] == "outro"
    assert info["outgoingStart"] + info["bassSwap"] < fixtures.FADE_START + 2
    print("Local measurements and early bass swap passed")
    return len(jobs)


def dj_batches(root, worker):
    songs = {0: "steady", 1: "steady", 5: "dying", 6: "far"}
    rows = [None, None, {}, {"djScanUrl": "http://127.0.0.1:12345/unused", "duration": SECONDS},
            None, None, None]
    for i, name in songs.items():
        rows[i] = {"djScanUrl": (root / (name + ".wav")).as_uri(), "duration": SECONDS}
    # Only the pinned opener can omit its duration. A conflicting listing still fails.
    rows[0]["duration"] = 0
    rows[2] = dict(rows[1], duration=SECONDS + 10)
    rows[4] = dict(rows[1], duration=0)
    runs = [(i, j) for i in songs for j in songs if i != j and j != 0]
    jobs = [{"djBatch": [None] * 101}, {"djBatch": [None] * 100},
            {"djBatch": rows, "fadeSeconds": 6, "intensity": 50}]
    jobs.extend(dict(fixtures.request(root, songs[i], songs[j]), style="dj", intensity=50)
                for i, j in runs)
    # A genuine beatmatch can still happen too late to qualify for a DJ queue.
    jobs.extend([{"djBatch": rows[:2], "fadeSeconds": 2, "intensity": 50},
                 dict(fixtures.request(root, "steady", "steady"), style="dj", fadeSeconds=2, intensity=50)])
    results = list(evaluate(worker, jobs))
    assert results[0][0].get("error") and not results[0][1]
    empty, pcm = results[1]
    assert not pcm and empty["bytes"] == 0 and not empty["measured"] and not empty["pairs"]
    assert empty["clocks"] == [[0, 0, 0, 0]] * 100
    batch, pcm = results[2]
    assert not pcm and batch["bytes"] == 0 and batch["measured"] == list(songs)
    assert len(batch["clocks"]) == len(rows)
    for i, clock in enumerate(batch["clocks"]):
        if i not in songs:
            assert clock == [0, 0, 0, 0]
            continue
        entry, exit_bpm, entry_conf, exit_conf = clock
        expected = 157 if songs[i] == "far" else 120
        assert max(abs(entry - expected), abs(exit_bpm - expected)) < .5
        assert 0 < entry_conf <= 1 and 0 < exit_conf <= 1
    pairs = {}
    for i, j, bpm, beats, swap, handoff, start, *drum in batch["pairs"]:
        assert not drum or (len(drum) == 1 and 0 <= drum[0] <= 1)
        assert (i, j) in runs and (i, j) not in pairs
        assert type(swap) is bool and type(beats) is int and beats >= 8 and bpm > 0
        assert start >= 6 and 3 <= handoff < start
        pairs[i, j] = bpm, beats, swap, handoff, start
    assert (5, 1) in pairs and (0, 1) in pairs and (5, 6) not in pairs
    for (i, j), (info, pcm) in zip(runs, results[3:-2], strict=True):
        check_output(root, songs[i], songs[j], info, pcm)
        start = SECONDS - info["outgoingStart"]
        handoff = start - info["exchange"]
        early = info["beats"] >= 8 and info["targetBpm"] > 0 and start >= 6 and handoff >= 3
        assert info["earlyBeatmatch"] is early and ((i, j) in pairs) == early
        if early:
            bpm, beats, swap, left, lead = pairs[i, j]
            assert (bpm, beats, swap) == (info["targetBpm"], info["beats"], info["strategy"] == "bass swap")
            assert max(abs(left - handoff), abs(lead - start)) < 1 / RATE
    late, pcm = results[-2]
    assert not pcm and late["bytes"] == 0 and late["measured"] == [0, 1] and not late["pairs"]
    info, pcm = results[-1]
    check_output(root, "steady", "steady", info, pcm)
    assert info["beats"] >= 8 and info["targetBpm"] > 0 and info["earlyBeatmatch"] is False
    assert SECONDS - info["outgoingStart"] < 6
    print("DJ batch eligibility agrees with rendered transitions")
    return len(jobs)


def earlier_exits(root, worker):
    # A tempo gap over 4.6% allows only an eight-beat overlap at these settings.
    fixtures.probe(root / "step.wav", 127)
    split = SECONDS - 18
    with wave.open(str(root / "steady.wav"), "rb") as source_wave:
        intro = source_wave.readframes(split * RATE)
        click = source_wave.readframes(RATE // 3)
    # Keep transient density but put every hit outside the outgoing beat tolerance.
    rng = random.Random(7)
    tail = bytearray((SECONDS - split) * RATE * 4)
    for n in range(2 * (SECONDS - split)):
        frame = n * (RATE // 2) + rng.randint(RATE // 6, RATE // 3)
        tail[4 * frame:4 * frame + len(click)] = click
    with wave.open(str(root / "loose.wav"), "wb") as out:
        out.setparams((2, 2, RATE, 0, "NONE", ""))
        out.writeframes(intro + tail[:(SECONDS - split) * RATE * 4])
    names = ["steady", "step", "loose", "late-lead"]
    rows = [{"djScanUrl": (root / (name + ".wav")).as_uri(), "duration": SECONDS} for name in names]
    cases = [0, 2, 3]
    jobs = [{"djBatch": rows}] + [dict(fixtures.request(root, names[i], "step"), style="dj") for i in cases]
    (batch, data), *rendered = evaluate(worker, jobs)
    assert not data and batch["measured"] == list(range(4))
    links = {entry[0]: entry for entry in batch["pairs"] if entry[1] == 1}
    for i, (info, pcm) in zip(cases, rendered, strict=True):
        check_output(root, names[i], "step", info, pcm)
        transfer = info["outgoingStart"] + info["exchange"]
        if names[i] == "late-lead":
            assert i not in links and not info["earlyBeatmatch"] and transfer >= fixtures.LEAD_END
            continue
        assert i in links and info["earlyBeatmatch"], (names[i], info)
        assert info["beats"] == 8 and abs(info["inputBpm"] - 120) < .5
        assert abs(links[i][5] - (SECONDS - transfer)) < 1 / RATE
        assert info["outgoingStart"] <= SECONDS - 6 and transfer <= SECONDS - 3
        if names[i] == "loose":
            assert transfer <= split + .5, info
    print("Early locked exits, irregular tail and protected lead passed")
    return len(jobs)


def melodic_timing(root, worker):
    # Smooth equal-power pitch changes without percussive attacks.
    waves = []
    for hz, prior in ((600, 840), (840, 600)):
        samples = array.array("h")
        for i in range(RATE // 2):
            t = math.tau * i / RATE
            angle = .5 * math.pi * max(0., 1 - i / (.08 * RATE))
            x = int(6200 * (math.sin(t * hz) * math.cos(angle) + math.sin(t * prior) * math.sin(angle)))
            samples.extend([x, x])
        waves.append(samples.tobytes())
    path = root / "pitch-step.wav"
    with wave.open(str(path), "wb") as out:
        out.setparams((2, 2, RATE, 0, "NONE", ""))
        out.writeframes((waves[0] + waves[1]) * SECONDS)
    rows = [{"djScanUrl": (root / name).as_uri(), "duration": SECONDS}
            for name in ("pitch-step.wav", "bed.wav")]
    (reply, data), = evaluate(worker, [{"djBatch": rows}])
    assert not data and reply["measured"] == [0, 1]
    assert reply["timing"][0][:2] == [True, True], reply
    assert all(abs(bpm - 120) < .25 for bpm in reply["clocks"][0][:2]), reply
    assert reply["clocks"][1][:2] == [0, 0], reply
    print("Repeated pitch changes tracked, sustained tone declined")
    return 1


def main(root, worker):
    pairs = fixtures.cases(root)
    with serve(root) as urls:
        jobs = [dict(fixtures.request(root, a, b), outgoingUrl=urls[a], incomingUrl=urls[b])
                for a, b in pairs]
        checks = [dict(jobs[0], **change) for change in (
            {"position": 51.9}, {"albumSequential": True}, {"references": True},
            {"outgoingUrl": "https://example.invalid/"}, {"incomingDuration": 2})]
        # A new request must still succeed after refusals on the same pipe.
        checks.append(fixtures.request(root, "steady", "steady"))
        for i, (info, pcm) in enumerate(evaluate(worker, jobs + checks)):
            is_refusal = i < len(pairs) and pairs[i][0] == "silent"
            if is_refusal or len(pairs) <= i < len(pairs) + len(checks) - 1:
                assert info.get("error") and not pcm, info
                print("Declined", info["error"])
                continue
            a, b = pairs[i] if i < len(pairs) else pairs[0]
            check_audio(root, a, b, info, pcm)
            print(a, b, info["strategy"], round(info["duration"], 3))
        extra = adjustments(root, worker, jobs[0])
    extra += compressed(root, worker)
    extra += club(root, worker)
    extra += outro(root, worker)
    extra += dj_profiles(root, worker)
    extra += dj_batches(root, worker)
    extra += earlier_exits(root, worker)
    extra += melodic_timing(root, worker)
    extra += layers(root, worker, evaluate, check_output)
    extra += drums(root, worker, evaluate, check_output)
    extra += leads(root, worker, evaluate, check_output)
    print("PASS", len(jobs) + len(checks) + extra, "requests")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, default=PREVIEW)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        main(Path(folder), args.worker.resolve())
