"""Compare DJ drum scores on equal-tempo synthetic pulse trains."""
import array
import math
import random
import wave

from fixtures import RATE, SECONDS, request


def _pulses(path, seed, quarter):
    rng = random.Random(seed)
    period = RATE // 2
    start = quarter * period // 4
    beat = array.array("h")
    previous = 0.
    for i in range(period):
        t = i / RATE
        value = .61 * math.sin(math.tau * 77 * t) * math.exp(-24 * t)
        if start <= i < start + RATE // 10:
            noise = rng.uniform(-1, 1)
            value += .34 * (noise - previous) * math.exp(-40 * (i - start) / RATE)
            previous = noise
        beat.extend((round(32767 * value), round(31500 * value)))
    with wave.open(str(path), "wb") as out:
        out.setparams((2, 2, RATE, 0, "NONE", ""))
        out.writeframes(beat.tobytes() * (2 * SECONDS))


def drums(root, worker, evaluate, check_output):
    # The incoming probes use identical noise. Only the hat placement changes.
    names = ["hats-source", "hats-match", "hats-shifted"]
    for name, seed, quarter in zip(names, (42, 17, 17), (2, 2, 1), strict=True):
        _pulses(root / (name + ".wav"), seed, quarter)
    rows = [{"djScanUrl": (root / (name + ".wav")).as_uri(), "duration": SECONDS}
            for name in names]
    jobs = [{"djBatch": rows, "fadeSeconds": 6, "intensity": 50}]
    jobs.extend(dict(request(root, names[0], name), style="dj", intensity=50, measureTiming=True) for name in names[1:])
    (batch, data), *renders = evaluate(worker, jobs)
    assert not data and batch["measured"] == [0, 1, 2], batch
    scores = {row[1]: row[7] for row in batch["pairs"] if row[0] == 0 and len(row) == 8}
    assert scores.keys() == {1, 2}, batch["pairs"]
    for i, (info, pcm) in enumerate(renders, 1):
        check_output(root, names[0], names[i], info, pcm)
        assert info["earlyBeatmatch"] and abs(info["targetBpm"] - 120) < .25, info
        similarity = info["drumSimilarity"]
        assert 0 <= similarity <= 1 and 0 <= scores[i] <= 1
        assert abs(similarity - scores[i]) < 1e-6, (similarity, scores[i])
    assert scores[1] > scores[2], scores
    print("DJ drum similarity, matched and shifted", round(scores[1], 3), round(scores[2], 3))
    return len(jobs)
