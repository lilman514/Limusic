# Limusic mix worker

The Windows player runs `limusic-mix-preview.exe` beside FFmpeg. The worker analyzes song boundaries and renders short stereo transitions. Smart fade and Auto Mix use this worker. [Optional local stems](STEMS.md) enable additional Auto Mix arrangements.

## Requests

The player writes a JSON object followed by a newline. The worker replies with one JSON line and then exactly `bytes` bytes of audio. Read the complete payload before handling the next reply.

- A pair request supplies outgoing and incoming audio URLs, durations and the playback position. Rendered samples are interleaved stereo float32 at 48 kHz. `outgoingStart` is the playback cue. The incoming song continues at `incomingCue + duration`.
- `djBatch` measures available local recordings and returns clocks and directional links. Slot zero is the current song and the remaining slots are candidates. Missing rows preserve the input positions. Batch requests have no audio payload.
- `djScanUrl` measures the entry and exit of a single local song. Input must be a local file URL. A refusal carries an `error` field.

See [how Limusic chooses a mix](../../docs/dj-mixing.md) for the difference between a queue match and a rendered transition.

## Checks

From the project root, after staging the Windows player, run the following checks with the bundled worker.

```powershell
.\build\venv\Scripts\python.exe -B experiments\mix\check.py --worker build\Limusic\limusic-mix-preview.exe
.\build\venv\Scripts\python.exe -B experiments\mix\check_methods.py --worker build\Limusic\limusic-mix-preview.exe
```

The fixtures exercise timing, decoding, audio handoffs and fallback behavior. For a listening comparison using your own recordings, follow the [local library checks](../../docs/LIMUSIC-DJ-SESSIONS.md#listening-checks). The [stem tests](STEMS.md#checks) also cover the optional separator.
