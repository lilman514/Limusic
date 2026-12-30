# Comparing five-second stem windows

[COCOLA](https://github.com/gladia-research-group/cocola/tree/b3ac9480cd1594d990a1d2dfabbab7cf15af8dfa) estimates whether two short audio windows fit together. Use this optional CPU probe to compare the same vocal over several possible backings. The Windows player and Auto Mix worker do not load this probe, its dependencies or the model.

## Setup

Use an isolated Python 3.11 environment. From the repository root in PowerShell, run

```powershell
py -3.11 -m venv build/cocola-probe
$py = '.\build\cocola-probe\Scripts\python.exe'
& $py -m pip install --index-url https://download.pytorch.org/whl/cpu torch==2.8.0
& $py -m pip install efficientnet_pytorch==0.7.1 librosa==0.10.2.post1 numpy==2.2.6 scipy==1.15.3 numba==0.61.2
```

Download [COCOLA_HP_v1 from the authors](https://drive.google.com/file/d/1S-_OvnDwNFLNZD5BmI1Ouck_prutRVWZ/view) as `build/cocola-probe/cocola_hp_v1.ckpt`. The probe checks the SHA-256 digest of the file tested here, then loads tensors with PyTorch's restricted weights-only loader. It accepts only the three expected training metadata enum values. Stop if verification fails.

The [source license](https://github.com/gladia-research-group/cocola/blob/b3ac9480cd1594d990a1d2dfabbab7cf15af8dfa/LICENSE) is MIT. The authors list MoisesDB, Slakh2100 and CocoChorales as training sets. Keep this an optional local research evaluation. Review model and dataset permissions separately before redistributing weights.

## Run locally

Use authorized local files. Align both stems to the intended tempo, pitch and beat grid first. Offsets in seconds identify corresponding instants on those aligned stems. The probe reads five complete seconds from each 16 kHz, signed 16-bit mono or stereo PCM WAV.

```powershell
& $py -I -B experiments/mix/check_cocola.py build/cocola-probe/cocola_hp_v1.ckpt vocal.wav backing.wav --vocal-start 4 --backing-start 8
```

To call it directly from a test helper in `experiments/mix`, supply one-dimensional normalized PyTorch tensors with 80,000 samples per stem. Reuse the model for a series of comparisons.

```python
from check_cocola import Cocola

probe = Cocola(checkpoint)
one = probe.score(vocal, backing)
several = probe.compare(vocal, [backing, alternative])
```

The CLI prints only the joint, harmonic and percussive scores as JSON. Higher scores suggest better compatibility under the selected measurement. These raw scores are directional. Always place the vocal first and compare like measurements. A score is neither a probability nor evidence that a rendered transition sounds natural. Check timing, lyrics, level, and the music after the handoff separately. The probe rejects silent or near-silent stems and writes no audio.

## Small local control experiment

The experiment used four authorized cached hardstyle recordings. For each, decode 16 seconds from 0:40 at 44.1 kHz stereo. Run Limusic's four-target UMX-HQ separator, subtract its vocal estimate from the dry track, then downmix and resample both parts to 16 kHz. On a 250 ms grid from 1.00 s to 9.75 s inside that excerpt, pick the five-second window with the highest mean-square vocal level.

Compare the selected vocal to its own backing, the same backing starting 200 ms later in the source, and the three other recordings' selected backing windows. The other backings are deliberately unaligned controls. No audio or song identifiers are included.

| Score | Mean aligned | Mean shifted | Mean other | Aligned higher than shifted | Aligned higher than other |
| --- | ---: | ---: | ---: | ---: | ---: |
| Joint | 58.21 | 57.71 | 50.37 | 3/4 | 12/12 |
| Harmonic | 57.31 | 57.48 | 54.03 | 1/4 | 10/12 |
| Percussive | 59.36 | 58.58 | 52.27 | 3/4 | 10/12 |

There were four vocal windows. The twelve cross-track comparisons reuse those windows. Stem bleed and shared recording characteristics can favor the original backing. This control cannot establish that the scores predict listening preferences among beat-aligned remixes. For that, compare several real candidate backings per vocal with matched timing and loudness, then measure agreement with blinded ratings.

In this CPU run, the first comparison of one vocal and five backings took about 60 seconds with cold imports and compilation. Warm comparisons took 1.38–1.47 seconds each, excluding decoding, separation and checkpoint loading. Keep this work outside startup and playback.
