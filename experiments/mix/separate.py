# SPDX-License-Identifier: AGPL-3.0-or-later
"""Local stem separation for Auto Mix. Only PCM goes through the pipes."""
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import sys

WEIGHTS = {
    "vocals": "b62c91cedbc7a066f1778ead5b5cecb377aa3a46a31af1cce7c5c8769339d083",
    "drums": "9619578f885c54737cb0234f9f9a4a679ee4f31438fd77fd1dbe02bb16c2da0a",
    "bass": "8d85a5bd3f996a8867fca0e8442e077e5a3f5ec747a6112742452a8f347b39c8",
    "other": "b52fbbf76479e752bd72e02304c602ac7802aa5bfbfb9cd12054b2695d5093ab",
}
FISSION = {
    "encoder": "da2aaa09c546e89a4cb7329797e0dc8c7430befb42652e62fe184f6b71b3ceee",
    "separator": "967e9642af28005e741453542be00846cccb0dbd58bff67c0164514f60ebcef3",
}
FISSION_PROVIDER = "stem-fission-small"
PARTS = ("vocals", "drums", "bass")
RATE = 48000
TICK = .02


def verified_files():
    root = Path(__file__).resolve().parent / "umxhq"
    files = {}
    for name, digest in WEIGHTS.items():
        path = root / f"{name}-{digest[:8]}.pth"
        if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise ValueError(f"Invalid {name} model")
        files[name] = path
    return files


def activity(voice, mix):
    """Estimate phrase activity in 20 ms windows, filling brief gaps inside words."""
    reference = max(.012, sorted(voice)[int(.90 * len(voice))])
    # Low-level instrumental bleed can fill a pause. Require a drop relative
    # to both the voice on this deck and the simultaneous backing.
    ratios = [v / max(.009, .15 * reference, .10 * m) for v, m in zip(voice, mix)]
    active = [sum(v >= 1 for v in ratios[max(0, i-2):i+3]) >= 3 for i in range(len(ratios))]
    last = None
    for i, on in enumerate(active):
        if on:
            if last is not None and i-last <= 12:
                active[last:i] = [True] * (i-last)
            last = i
    return active, ratios, voice


def steady_notes(voice):
    """Mark sustained pitched regions, discounting short voiced sounds."""
    import torch
    from torchaudio.functional import resample

    mono = resample(voice.mean(0), RATE, 8000)
    frames = torch.nn.functional.pad(mono, (160, 160)).unfold(0, 480, 160)
    frames = frames - frames.mean(1, keepdim=True)
    spectrum = torch.fft.rfft(frames, n=1024)
    corr = torch.fft.irfft(spectrum.abs().square(), n=1024)
    energy = torch.nn.functional.pad(frames.square().cumsum(1), (1, 0))
    lag = torch.arange(10, 110)
    norm = (energy[:, 480-lag] * (energy[:, -1:] - energy[:, lag])).clamp_min(1.e-12).sqrt()
    strength = corr[:, lag] / norm
    peak = strength[:, 1:-1]
    local = (peak > strength[:, :-2]) & (peak >= strength[:, 2:])
    clear = local & (peak >= .67) & (peak >= .90 * peak.amax(1, keepdim=True))
    periods = ((clear.int().argmax(1) + 11) * clear.any(1)).tolist()
    notes = [False] * len(periods)
    for i in range(7, len(periods)+1):
        window = periods[i-7:i]
        if min(window) and max(window) <= min(window)*1.08:
            notes[i-7:i] = [True] * 7
    return notes


def frame_rms(wave):
    frames = wave.unfold(-1, RATE // 50, RATE // 50)
    return frames.square().mean(dim=(0, 2)).sqrt().tolist()


def musical_context(parts):
    voice, drums, bass = parts
    return steady_notes(voice), frame_rms(drums), frame_rms(bass)


def musical_release(outgoing, context, stop, center, beat):
    """Look across a pause for a complete, prominent musical response."""
    active, _, levels = outgoing
    notes, drums, bass = context
    tick_beat = beat / TICK
    prior = max(0, stop - round(8 * tick_beat))
    nearby = [i for i in range(prior, stop) if active[i]]
    if len(nearby) < 12:
        return None

    def rms(values):
        return math.sqrt(sum(x*x for x in values) / len(values))

    reference = rms([levels[i] for i in nearby])
    kit = max(.014, .38 * rms(drums[prior:stop]))
    low = max(.012, .32 * rms(bass[prior:stop]))
    horizon = min(len(active) - 10, stop + round(6.5 / TICK))

    def musical(start, end):
        line = levels[start:end]
        if len(line) < 12 or rms(line) < max(.016, .32 * reference):
            return False
        held = sum(notes[start:end])
        # A sustained final note can continue after the band drops out.
        if held >= max(18, .50 * len(line)):
            return True
        # A rhythmic or layered lead can lack a clean pitch. Check the actual
        # backing for recurring drum attacks on the deck's locked beat grid.
        backed = rms(bass[start:end]) >= low
        hits = set()
        for i in range(start, end):
            beat_index = (i * TICK - center) / beat
            if (abs(beat_index - round(beat_index)) < .12
                    and drums[i] - drums[i-2] >= kit):
                hits.add(round(beat_index))
        return ((backed and len(hits) >= 2 and rms(line) >= .45 * reference)
                or (held >= max(7, .18 * len(line)) and (backed or hits)))

    cursor = stop
    release = None
    while cursor < horizon:
        start = next((i for i in range(cursor, horizon) if active[i]), horizon)
        if start - cursor > 8 * tick_beat or start == horizon:
            break
        end = next((i for i in range(start, horizon) if not active[i]), horizon)
        # An open right edge may simply be the end of the analysis buffer.
        if end + 4 > horizon or any(active[end:end+10]):
            break
        if musical(start, end):
            release = end + 4
        elif end - start >= 12:
            break
        cursor = end
    return release


def handoff(outgoing, incoming, center, beat, timings=((), ()), context=None):
    """End the previous line and unmute the next singer independently."""
    a, loud_a, rms_a = outgoing
    b, loud_b, rms_b = incoming
    steps = len(a)
    first = max(9, math.ceil((center - 3 * beat) / TICK))
    last = min(steps - 10, math.floor((center + min(4., 8 * beat)) / TICK))
    if last <= first:
        raise ValueError("Transition too short")
    at = min(last, max(first, round(center / TICK)))

    def score(mask, level, i, leaving):
        # A switch inside a sustained phrase is more costly than waiting several beats.
        before, after = mask[i-4:i], mask[i:i+4]
        singing = any(before) or any(after)
        risk = 15 * singing + 9 * (any(before) and any(after))
        if leaving:
            risk += 3 * any(after) + .65 * any(mask[i+4:i+9])
        else:
            risk += 3 * any(before) + .65 * any(mask[i-9:i-4])
        window = sum(level[i-3:i+3]) / 6
        return risk + min(6., window) * (1.25 if singing else .35)

    off = {i: score(a, loud_a, i, True) for i in range(first, steps-9)}
    on = {i: score(b, loud_b, i, False) for i in range(first, steps-9)}
    clear_exit = any(off[i] < 2 for i in range(first, last+1))

    def acoustic(i, j):
        if clear_exit and off[i] >= 2:
            return math.inf
        unfinished = 8 if a[at] and i < at and off[i] < 2 else 0
        distance = (abs(i-at) + abs(j-at) + .45 * (j-i)) * TICK / beat
        return 1.35 * (off[i] + unfinished) + on[j] + distance

    best, stop, start = min((acoustic(i, j), i, j)
                            for i in range(first, last+1) for j in range(i, last+1))
    if context is not None and clear_exit:
        release = musical_release(outgoing, context, stop, center, beat)
        if release is not None and off[release] < 2:
            # Finish the line over the incoming groove, then seek a clean entry.
            first = at = stop = release
            last = min(steps - 10, stop + round(3 * beat / TICK))
            best, start = min((acoustic(stop, j), j) for j in range(stop, last+1))
    flags = int(off[stop] < 2) | (int(on[start] < 2) << 1)

    # Only break a near tie on an uncertain deck. Verify the actual vocal
    # amplitude fell relative to its own phrase, independent of the backing.
    def alternatives(lines, base, certain, rms, leaving):
        yield base, 0.
        if certain or not lines:
            return
        edges = [r[1] for r in lines if r[1] > r[0]] if leaving else [r[0] for r in lines]
        if not edges:
            return
        for i in range(max(first, base-6), min(last, base+6)+1):
            if i == base:
                continue
            near = min(abs(i * 20 - edge) for edge in edges)
            if near > 100:
                continue
            flank = rms[max(0,i-13):i-4] if leaving else rms[i+4:i+13]
            level = sum(rms[i-2:i+2]) / 4
            if not flank or level > .60 * sum(flank)/len(flank):
                continue
            if level > sum(rms[base-2:base+2]) / 4:
                continue
            yield i, .34 * (1 - near/120)

    limit = timings[2] if len(timings) > 2 else steps
    ranked = (best, stop, start)
    for i, a_hint in alternatives(timings[0], stop, flags & 1, rms_a, True):
        for j, b_hint in alternatives(timings[1], start, flags & 2, rms_b, False):
            if i > j or (j != start and max(j, start) + 9 > limit):
                continue
            cost = acoustic(i, j)
            if cost <= best + .34 and cost - max(a_hint, b_hint) < ranked[0]:
                ranked = (cost - max(a_hint, b_hint), i, j)
    _, stop, start = ranked
    return stop * (RATE // 50), start * (RATE // 50), flags


def incoming_pickup(voice, lines, stop, beat, limit):
    """Find a breath and a new vocal attack before considering line or section timing."""
    mask, _, rms = voice
    last = min(len(mask)-14, stop+round(min(2., 4*beat)/TICK))
    scale = max(.02, sorted(rms)[int(.9*len(rms))])
    best = None
    for i in range(stop, last+1):
        quiet = sum(rms[i-2:i+2])/4
        attack = sum(rms[i+3:i+10])/7
        if attack < max(.02, .26*scale) or quiet > .35*attack or quiet > .21*scale:
            continue
        if sum(mask[i+3:i+14]) < 7:
            continue
        onset = next((k for k in range(i+1, i+8) if rms[k] > .48*attack), None)
        if onset is None:
            continue
        # A short valley inside a word must never justify skipping to a later bar.
        # The activity mask joins sub-syllabic dips before this check.
        if any(mask[i-4:i+4]):
            continue
        distance = (i-stop)*TICK/beat
        score = .48*(1-quiet/attack) + .20 + .18*min(1., attack/scale) - .075*distance
        bonus = 0.
        if i+9 <= limit:
            for row in lines:
                error = abs(row[0] - onset*20)
                if error <= 180:
                    section = len(row) > 2 and row[2]
                    bonus = max(bonus, (.23 if section else .13)*(1-error/220))
        candidate = (score+bonus, -i, score)
        if best is None or candidate > best:
            best = candidate
    return best


def support(levels, center, stop, beat):
    """Measure the accompaniment that survives muting the incoming singer."""
    backing, drum, bass = levels
    width = max(5, round(beat/TICK))
    first = round(center/TICK)
    last = min(len(drum), max(stop, first+3*width))

    def rms(v):
        return math.sqrt(sum(x*x for x in v) / max(1, len(v)))

    bars = [rms(backing[i:i+width]) for i in range(first, last-width+1, width)]
    floor = sorted(bars)[len(bars)//4] if bars else 0.
    hits = sum(max(drum[i:i+width]) >= .045 for i in range(first, last-width+1, width))
    return floor, rms(drum[first:last]), rms(bass[first:last]), hits


def choose_entry(voices, beds, timings, center, beat, decision):
    """Preserve the outgoing release and audition only complete incoming phrases."""
    off, start, flags = decision
    stop = off // (RATE//50)
    if not flags & 1 or not any(voices[0][0][:stop]):
        return 0, decision
    limit = timings[2]
    original = incoming_pickup(voices[1], timings[1], stop, beat, limit)
    baseline = support(beds[0], center, stop, beat)
    floor, drum, bass, _ = baseline
    # Do not skip an intact opening just to find a louder section.
    if not any(voices[1][0][:stop]) or (original and drum >= .055 and floor >= .09):
        return 0, decision

    chosen = 0
    best = 0.
    options = timings[3] if len(timings) > 3 else []
    for slot, (shift, lines) in enumerate(options, 1):
        pickup = incoming_pickup(voices[slot+1], lines, stop, beat, limit)
        if not pickup:
            continue
        strength, position, acoustic = pickup
        bed, kit, low, hits = support(beds[slot], center, stop, beat)
        if (hits < 2 or kit < max(.035, .83*drum) or low < max(.018, .55*bass)
                or bed < max(.055, .82*floor)):
            continue
        improves_bed = kit > max(.055, 1.45*drum) and bed >= .95*floor
        improves_entry = not original or acoustic > original[2]+.12
        if not improves_bed and not improves_entry:
            continue
        score = strength + .35*min(1., kit/.10) + .27*min(1., bed/.16) - .012*shift/RATE
        if score > best:
            chosen, best = slot, score
            decision = off, -position*(RATE//50), flags | 2
    return chosen, decision


def fission_files():
    directory = Path(__file__).resolve().parent / FISSION_PROVIDER
    paths = {}
    for name, digest in FISSION.items():
        path = directory / f"stem-fission-v1-Small-{name}-{digest[:8]}.pt"
        with path.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
                raise ValueError(f"Invalid Stem Fission {name}")
        paths[name] = path
    return paths


def load_fission():
    import torch
    from stem_fission import MODELS, StemSeparator
    from stem_fission.encoder import AudioEncoder
    from stem_fission.separator import Separator

    if not torch.cuda.is_available() or not torch.cuda.is_bf16_supported(including_emulation=False):
        raise RuntimeError("Stem Fission requires a CUDA GPU with BF16 support")
    if torch.cuda.mem_get_info()[0] < 4 * 1024**3:
        raise RuntimeError("Insufficient free GPU memory")
    paths = fission_files()
    spec = MODELS["v1-Small"]

    # Build directly from local files. The upstream convenience loader fetches missing files.
    def load(cls, config, key):
        state = torch.load(paths[key], weights_only=True, map_location="cpu", mmap=True)
        with torch.device("meta"):
            model = cls(config)
        model.load_state_dict(state, strict=True, assign=True)
        return model.eval().requires_grad_(False).to(device="cuda", dtype=torch.bfloat16)

    names, = spec.separator_weights
    encoder = load(AudioEncoder, spec.encoder, "encoder")
    network = load(Separator, spec.separator, "separator")
    return StemSeparator(encoder, {names: network}, PARTS, extend_edges=spec.extend_edges)


def fission_parts(audio):
    import torch
    model = load_fission()
    decks = []
    for track in audio:
        result = model.separate(track, RATE)
        parts = torch.stack([result[name] for name in PARTS])
        if parts.shape != (3, *track.shape) or parts.dtype != torch.float32 or not torch.isfinite(parts).all():
            raise ValueError("Malformed Stem Fission output")
        if parts.abs().max() > 4 or parts.square().sum() < 1e-8 * track.shape[-1]:
            raise ValueError("Invalid Stem Fission levels")
        decks.append(parts)
    return torch.stack(decks)


def umx_parts(audio):
    import openunmix
    import torch
    from torchaudio.functional import resample

    model = openunmix.umxhq(targets=list(WEIGHTS), pretrained=False, niter=0)
    model.softmask = True
    for key, path in verified_files().items():
        state = torch.load(path, weights_only=True, map_location="cpu")
        for training_key in ("sample_rate", "stft.window", "transform.0.window"):
            state.pop(training_key, None)
        model.target_models[key].load_state_dict(state, strict=True)
    model.eval()
    decks = model(resample(audio, RATE, 44100))
    return resample(decks[:, :3].contiguous(), 44100, RATE)[..., :audio.shape[-1]]


def separate(audio):
    if os.environ.get("LIMUSIC_STEM_PROVIDER") == FISSION_PROVIDER:
        try:
            return b"SFN", fission_parts(audio)
        except Exception as error:
            print(f"Stem Fission unavailable ({type(error).__name__}), trying UMX-HQ", file=sys.stderr)
    return b"UMX", umx_parts(audio)


def split(pcm, count, center, beat, timings):
    import torch

    torch.set_num_threads(4)
    # Subnormal values in quiet or isolated bands can stall CPU inference.
    # Limit the floating-point mode change to this short-lived model process.
    torch.set_flush_denormal(True)
    torch.set_num_interop_threads(1)
    with torch.inference_mode():
        size = len(pcm)//(count*8)
        audio = torch.frombuffer(pcm, dtype=torch.float32).reshape(size, count, 2).transpose(1, 2).contiguous()
        # Return three estimates. The mixer computes the residual from the dry track.
        provider, stems = separate(audio)
        if stems.shape != (size, 3, 2, count) or not torch.isfinite(stems).all():
            raise ValueError("Malformed stems")
        voices = [activity(frame_rms(stems[i, 0]), frame_rms(audio[i])) for i in range(size)]
        # A loop can reach back before the transition. Keep this history
        # for the instrumental only, outside both singers' decision window.
        history = timings[4] if len(timings) > 4 else 0
        current = stems[0]
        if history:
            if size != 2 or not isinstance(history, int) or not 0 < history <= count - RATE:
                raise ValueError("Invalid instrumental history")
            def align(track):
                return torch.nn.functional.pad(track[..., history:], (0, history))
            current = align(current)
            voices[0] = activity(frame_rms(current[0]), frame_rms(align(audio[0])))
        decision = handoff(*voices[:2], center, beat, timings, musical_context(current))
        selected = 0
        if size > 2:
            beds = [(frame_rms(audio[i]-stems[i, 0]), frame_rms(stems[i, 1]), frame_rms(stems[i, 2]))
                    for i in range(1, size)]
            selected, decision = choose_entry(voices, beds, timings, center, beat, decision)
            header = struct.pack("<4siiII", provider + b"2", *decision, selected)
        else:
            header = struct.pack("<4siiI", provider + (b"3" if history else b"1"), *decision)
        sys.stdout.buffer.write(header)
        for deck in (stems[0], stems[selected+1]):
            for part in deck:
                sys.stdout.buffer.write(part.T.contiguous().numpy().tobytes())


if __name__ == "__main__":
    if sys.argv[1:] == ["--verify-fission"]:
        load_fission()
    elif sys.argv[1:] == ["--verify"]:
        verified_files()
    else:
        frames = int(sys.argv[1])
        if not RATE <= frames <= 30 * RATE:
            raise ValueError("Invalid duration")
        timings = json.loads(sys.argv[4]) if len(sys.argv) > 4 else [[], []]
        size = 2 + (len(timings[3]) if len(timings) > 3 else 0)
        if size > 5 or size*frames > 60*RATE:
            raise ValueError("Excessive audio batch")
        length = size * 8 * frames
        data = bytearray(sys.stdin.buffer.read(length+1))
        if len(data) != length:
            raise ValueError("Truncated stereo input")
        split(data, frames, float(sys.argv[2]), float(sys.argv[3]), timings)
