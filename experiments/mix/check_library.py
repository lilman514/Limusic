"""Compare anonymous transition timings on an explicitly supplied local library. No sound is saved."""
import argparse
import array
import collections
import json
import math
from pathlib import Path
import statistics
import subprocess


def duration(probe, song):
    result = subprocess.run([str(probe), "-v", "error", "-protocol_whitelist", "file", "-show_entries",
                             "format=duration", "-of", "default=nw=1:nk=1", str(song)],
                            capture_output=True, timeout=10)
    try:
        return float(result.stdout.strip())
    except ValueError:
        return 0.


def test_pair(proc, songs, lengths, i, j, early=False):
    req = {"outgoingUrl": songs[i].as_uri(), "incomingUrl": songs[j].as_uri(),
           "outgoingDuration": lengths[i], "incomingDuration": lengths[j],
           "style": "dj", "fadeSeconds": 6, "intensity": 50, "measureTiming": True}
    if early:
        req.update(refinePass=0, compareEarlyBlend=True)
    proc.stdin.write(json.dumps(req).encode() + b"\n")
    proc.stdin.flush()
    result = json.loads(proc.stdout.readline())
    size = result.get("bytes", 0)
    if not size:
        return {"i": i, "j": j, "declined": result.get("error", "declined")}
    samples = array.array("f", proc.stdout.read(size))
    assert len(samples) == size // 4
    # 250 ms stereo levels. The rendered buffer is discarded after each request.
    levels = []
    for pos in range(0, len(samples) - 23999, 24000):
        energy = sum(x*x for x in samples[pos:pos+24000]) / 24000
        levels.append(round(10 * math.log10(energy + 1e-10), 1))
    lead = lengths[i] - result["outgoingStart"]
    assert lead > 0 and result["incomingCue"] >= 0
    return {"i": i, "j": j, "lead": round(lead, 2), "cue": round(result["incomingCue"], 2),
            "length": round(result["duration"], 2), "strategy": result["strategy"], "reason": result["reason"],
            "bpm": round(result["inputBpm"], 1), "next": round(result["nextBpm"], 1),
            "drop": round(result.get("dropLead", 0), 2), "pickup": result.get("pickup", -1),
            "postDb": round(result.get("postDb", 0), 1),
            "longestOverlap": result.get("longestOverlap"), "overlapSeconds": result.get("overlapSeconds"),
            "eligible": result.get("earlyBeatmatch", False),
            "exchange": round(lead - result.get("exchange", result["duration"] / 2), 2),
            "leadEnd": round(result.get("leadEnd", 0), 2),
            "confidence": round(result["confidence"], 2), "levels": levels}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--worker", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--offset", type=int, default=1)
    parser.add_argument("--order", type=Path, help="Auto Mix test output with anonymous library indices")
    parser.add_argument("--strict", action="store_true", help="Validate a verified subset from a live DJ test")
    parser.add_argument("--early-blend", action="store_true", help="Request the unclocked Early Blend reference")
    args = parser.parse_args()
    if args.early_blend and args.strict:
        parser.error("A clock-free reference cannot validate a beatmatched queue")
    worker = args.worker.resolve()
    songs = sorted(f for f in args.folder.resolve().iterdir() if not f.is_symlink() and f.is_file() and
                   f.suffix.lower() in {".audio", ".wav", ".flac", ".m4a", ".mp3", ".opus", ".ogg"})
    lengths = [duration(worker.with_name("ffprobe.exe"), f) for f in songs]
    valid = [i for i, length in enumerate(lengths) if 45 <= length <= 900]
    if args.order:
        line = next(line for line in args.order.read_text(encoding="utf-8").splitlines() if "Local DJ order [" in line)
        ordered = json.loads(line.split("Local DJ order ")[-1])
        if (not args.strict and sorted(ordered) != valid[:51]) or len(set(ordered)) != len(ordered) or not set(ordered) <= set(valid):
            parser.error("Test order does not match the supplied library")
        valid = ordered
    if len(valid) < 2 or args.offset % len(valid) == 0:
        parser.error("Need distinct playable pairs")
    with subprocess.Popen([str(worker)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, cwd=worker.parent) as proc:
        try:
            rows = [test_pair(proc, songs, lengths, i, valid[(k+args.offset) % len(valid)], args.early_blend)
                    for k, i in enumerate(valid) if not args.order or k < len(valid) - 1]
        finally:
            proc.stdin.close()
            proc.wait(timeout=10)
    args.report.write_text(json.dumps(rows), encoding="utf-8")
    if args.strict and not all(row.get("eligible") for row in rows):
        raise RuntimeError("Live planner selected a pair without a rendered early beatmatch")
    print(len(rows), "pairs", collections.Counter(r.get("strategy", "declined") for r in rows))
    print(collections.Counter(r.get("reason", "declined") for r in rows))
    good = [r["lead"] for r in rows if "lead" in r]
    if good:
        print("Median time before end", round(statistics.median(good), 2), "s")


if __name__ == "__main__":
    main()
