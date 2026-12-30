# Stem Fission Small for Auto Mix

Limusic can run [Meta's Stem Fission v1-Small](https://github.com/facebookresearch/stem-fission) in the local transition helper. It separates short stereo windows for both decks. The mixer gets vocals, drums and bass and reconstructs the backing as the residual of the original audio. The model does not choose the transition or create new audio.

## Install a separate test package

Use Windows x64, Python 3.11 x64, an NVIDIA GPU with native BF16 support and a CUDA 13 compatible driver. Allow at least 4 GiB of free VRAM when running the helper. Setup downloads several GB including the CUDA runtime, UMX-HQ and two Stem Fission checkpoints. Keep the package outside the player and source distributions.

From the project root, run these commands in PowerShell. Use an empty destination that does not yet exist. Pass `-Python` if the project's Python is unavailable.

```powershell
$package = Join-Path $PWD 'build\stems-cuda'
.\experiments\mix\setup-stems.ps1 -Destination $package -StemFission
$env:LIMUSIC_TEST_FISSION = $package
& "$package\env\Scripts\python.exe" -B .\experiments\mix\check_fission.py
```

The GPU check uses generated test pulses, measures elapsed time including process startup, and requires a successful Stem Fission response. It does not assess musical quality. The other checks run without GPU inference or installed checkpoints.

## Try it

Set both variables in the same PowerShell session before starting a fresh player or mix worker. An existing player keeps its own environment.

```powershell
$env:LIMUSIC_STEMS_DIR = $package
$env:LIMUSIC_STEM_PROVIDER = 'stem-fission-small'
```

The default is UMX-HQ. To return to the existing installation, close the test player and launch normally outside that shell. The optional package includes UMX-HQ for fallback. Playback never fetches weights. Missing or invalid checkpoints, insufficient GPU memory and failed inference trigger a UMX attempt within the same worker deadline. A timeout or failed helper leaves the ordinary fallback available. Check the reported separator to confirm the provider that actually ran.

## Source and licenses

- [Inference code at the pinned revision](https://github.com/facebookresearch/stem-fission/tree/68b464ecb92f6d6b60747e52a46279b77e401db5) and [weights](https://huggingface.co/facebook/stem-fission/tree/42d524af9997186360cc6a5dcc227c6100ac178a) are MIT licensed. Keep both the Stem Fission and PupuM2D notices with them. The setup script pins the archive digest, and the helper checks the two full SHA-256 digests before loading checkpoints.
- This package uses the tensor interface only. TorchCodec is omitted because the helper receives raw PCM over a pipe.
- See [UMX-HQ setup and licensing](STEMS.md) for the default model.
