"""Check DJ layering against the contributions in the rendered audio."""
import array
import math
import wave

import fixtures
from fixtures import RATE, SECONDS


def _isolated_decks(root):
    # Pan the decks apart so each output channel measures exactly one source.
    with wave.open(str(root / "steady.wav"), "rb") as src:
        pulse = array.array("h", src.readframes(RATE // 2))[::2]
    for channel, hz in enumerate((220, 294)):
        beat = array.array("h", [0]) * RATE
        for i, value in enumerate(pulse):
            beat[2 * i + channel] = value + round(4000 * math.sin(math.tau * hz * i / RATE))
        with wave.open(str(root / f"deck-{channel}.wav"), "wb") as out:
            out.setparams((2, 2, RATE, 0, "NONE", ""))
            out.writeframes(beat.tobytes() * (2 * SECONDS))


def _overlap(samples):
    frames = RATE // 10
    total = run = longest = 0
    for start in range(0, len(samples) - 2 * frames + 1, 2 * frames):
        window = samples[start:start + 2 * frames]
        low, high = sorted(sum(v * v for v in window[c::2]) / (2 * frames) for c in (0, 1))
        if low >= max(1e-4, high * 10 ** (-12 / 10)):
            total += 1
            run += 1
            longest = max(longest, run)
        else:
            run = 0
    return total / 10, longest / 10


def drive(root, worker, evaluate, check_output):
    # Both decks pulse at 120 BPM. The incoming build has an audible beat for
    # twelve seconds, then a stronger bar before its first full kick at 14 s.
    with wave.open(str(root / "steady.wav"), "rb") as src:
        pulse = array.array("h", src.readframes(RATE // 2))[::2]
    for channel in (0, 1):
        beat = array.array("h", [0]) * RATE
        beat[channel::2] = array.array("h", (round(1.37 * v) for v in pulse))
        levels = [(12, .45), (2, .63), (SECONDS - 14, 1)] if channel else [(SECONDS, 1)]
        with wave.open(str(root / f"drive-{channel}.wav"), "wb") as out:
            out.setparams((2, 2, RATE, 0, "NONE", ""))
            for seconds, level in levels:
                data = array.array("h", (round(level * v) for v in beat))
                out.writeframes(data.tobytes() * (2 * seconds))
    job = dict(fixtures.request(root, "drive-0", "drive-1"), style="dj", measureTiming=True)
    (info, pcm), = evaluate(worker, [job])
    samples = check_output(root, "drive-0", "drive-1", info, pcm)
    assert info["earlyBeatmatch"] and info["beats"] == 8 and info["strategy"] == "bass swap", info
    assert info["incomingCue"] < .01 and abs(info["bassSwap"] - 14) < .02, info
    assert info["outgoingStart"] + info["bassSwap"] <= SECONDS - 3, info
    # Measure each isolated deck. The build must be present beneath every
    # outgoing beat, and the incoming deck must take over on the full kick.
    for n in range(2, 32):
        beat = samples[n * RATE:(n + 1) * RATE]
        left, right = (sum(x * x for x in beat[c::2]) for c in (0, 1))
        if n < 28:
            assert .001 * left < right < .25 * left, (n, left, right)
        else:
            assert right > 4 * left, (n, left, right)
    print("DJ build pickup", info["pickup"], "s, full kick and bass swap", info["bassSwap"], "s")
    return 1


def layers(root, worker, evaluate, check_output):
    _isolated_decks(root)
    cases = [("steady", "steady", "dj"), ("steady", "steady", "balanced"),
             ("steady", "far", "dj"), ("deck-0", "deck-1", "dj")]
    jobs = [dict(fixtures.request(root, a, b), style=style, measureTiming=True)
            for a, b, style in cases]
    for (a, b, style), (info, pcm) in zip(cases, evaluate(worker, jobs), strict=True):
        samples = check_output(root, a, b, info, pcm)
        if style != "dj" or b == "far":
            assert info.get("technique") != "layered_mix", info
            if b == "far":
                assert not info["earlyBeatmatch"] and not info["beats"], info
            continue
        assert info["strategy"] == "bass swap" and info["targetBpm"] > 0, info
        beat = 60 / info["targetBpm"]
        total, longest = info["overlapSeconds"], info["longestOverlap"]
        assert 0 <= longest <= total <= info["duration"] + .001, info
        if a == "steady":
            # Identical isolated kicks should splice cleanly without a doubled hit.
            assert total == 0 and info.get("technique") != "layered_mix", info
            pulses = []
            for start in range(0, len(samples), 480):
                t = start / (2 * RATE)
                peak = max(samples[start:start + 480])
                if peak > .17 and (not pulses or t - pulses[-1][0] > .16):
                    pulses.append((t, peak))
            assert len(pulses) == info["beats"] == 32, pulses
            assert all(abs(t - i * beat) < .012 for i, (t, _) in enumerate(pulses)), pulses
            peaks = [peak for _, peak in pulses]
            assert min(peaks) >= .9 * max(peaks), peaks
        else:
            measured, sustained = _overlap(samples)
            # The first new kick can briefly dominate the supporting deck.
            assert measured > .90 * info["duration"] and sustained >= .45 * info["duration"], info
            cut = round(info["exchange"] * RATE)

            def levels(ms):
                i = cut + round(ms * RATE / 1000)
                return [math.sqrt(sum(x*x for x in samples[2*i+c:2*(i+1152):2]) / 1152) for c in (0, 1)]

            reference, _ = levels(-650)
            outgoing, pickup = levels(-55)
            leaving, kick = levels(0)
            assert outgoing >= .94 * reference and outgoing > 1.6 * pickup, (reference, outgoing, pickup)
            assert kick > 3.5 * leaving and kick > 3 * reference, (leaving, kick)
            print("Last 55 ms vs steady deck", round(20 * math.log10(outgoing / reference), 2), "dB")
            assert abs(total - measured) <= .11 and abs(longest - sustained) <= .11, info
            assert info["technique"] == "layered_mix", info
            print("DJ isolated decks within 12 dB for", sustained, "continuous seconds")
    with wave.open(str(root / "deck-1.wav"), "rb") as src:
        quiet = array.array("h", (v // 2 for v in array.array("h", src.readframes(src.getnframes()))))
        with wave.open(str(root / "quieter.wav"), "wb") as dst:
            dst.setparams(src.getparams())
            dst.writeframes(quiet.tobytes())
    job = dict(fixtures.request(root, "deck-0", "quieter"), style="dj", measureTiming=True)
    (info, pcm), = evaluate(worker, [job])
    samples = check_output(root, "deck-0", "quieter", info, pcm)
    cut, span = round(info["exchange"] * RATE), round(60 / info["targetBpm"] * RATE)
    before = sum(x*x for x in samples[2*(cut-span):2*cut])
    after = sum(x*x for x in samples[2*cut:2*(cut+span)])
    assert abs(10 * math.log10(after/before)) < 1, (before, after)
    return len(jobs) + 1 + drive(root, worker, evaluate, check_output)
