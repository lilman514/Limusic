"""Measure the foreground and rhythm from each deck separately in the DJ render."""
import array
import math
import wave

from fixtures import RATE, SECONDS, request

NOTES = ((420, 510), (630, 760))
ATTACKS = (4600, 5300)


def _deck(path, deck):
    # Shared bass and centered lead, with an isolated transient on each deck's side.
    beats = {}
    for hz in (0, *NOTES[deck]):
        samples = array.array("h")
        for i in range(RATE // 2):
            t = i / RATE
            phase = math.tau * t
            lead = .04 * (math.sin(phase * hz) + .22 * math.sin(phase * 2 * hz))
            kick = .56 * math.sin(phase * 77) * math.exp(-24 * t)
            body = kick + .18 * math.sin(phase * 70) + lead
            attack = .18 * math.sin(phase * ATTACKS[deck]) * math.exp(-78 * t)
            for channel in (0, 1):
                samples.append(round(32767 * (body + (channel == deck) * attack)))
        beats[hz] = samples.tobytes()
    with wave.open(str(path), "wb") as out:
        out.setparams((2, 2, RATE, 0, "NONE", ""))
        center = 2 * (8 if deck else SECONDS - 8)
        for n in range(2 * SECONDS):
            hz = NOTES[deck][n % 2] if center - 4 <= n < center + 4 else 0
            out.writeframes(beats[hz])


def _magnitude(values, hz):
    phase = math.tau * hz / RATE
    s = sum(x * math.sin(phase * i) for i, x in enumerate(values))
    c = sum(x * math.cos(phase * i) for i, x in enumerate(values))
    return 2 * math.hypot(s, c) / len(values)


def leads(root, worker, evaluate, check_output):
    names = ("lead-a", "lead-b")
    for deck, name in enumerate(names):
        _deck(root / f"{name}.wav", deck)
    job = dict(request(root, *names), style="dj", measureTiming=True)
    (info, pcm), = evaluate(worker, [job])
    samples = check_output(root, *names, info, pcm)
    assert info["earlyBeatmatch"] and abs(info["targetBpm"] - 120) < .25, info
    exchange = info["exchange"]
    swap = info["leadSwap"]
    assert 1 < swap < info["duration"] - 1 and abs(swap - exchange) <= .751, info

    # Compare the two centered lines between attacks, then the two 25 ms
    # percussion tags at the beat. Muting the whole supporting deck must fail.
    for offset in (-1, -.5, .5):
        start = round((exchange + offset) * RATE)
        current = int(offset > 0)
        window = samples[2 * (start + RATE // 8):2 * (start + RATE // 8 + RATE // 5)]
        mid = [(l + r) * .5 for l, r in zip(window[::2], window[1::2])]
        tone = [max(_magnitude(mid, hz) for hz in pair) for pair in NOTES]
        attack = [_magnitude(samples[2 * start + c:2 * (start + RATE // 40):2], hz)
                  for c, hz in enumerate(ATTACKS)]
        assert tone[current] > max(.019, 3 * tone[1 - current]), (offset, tone)
        assert attack[1 - current] > max(.012, .25 * attack[current]), (offset, attack)
    print("DJ centered lead switches over two audible drum patterns at", round(swap, 3), "s")
    return 1
