# SPDX-License-Identifier: AGPL-3.0-or-later
"""Offline COCOLA_HP_v1 probe for aligned five-second vocal and backing windows."""

import argparse
from enum import Enum
import hashlib
import io
import json
import math
from pathlib import Path
import wave

import librosa
import numpy as np
import torch
from efficientnet_pytorch import EfficientNet


RATE = 16_000
LENGTH = 5 * RATE
CHECKSUM = "951b70bc787fcac489208a6b665d0d4e1375d6c0511a91eedad2814986bfb0aa"


def _weights(path):
    with Path(path).open("rb") as stream:
        data = stream.read(59_609_427)
    if hashlib.sha256(data).hexdigest() != CHECKSUM:
        raise ValueError("Expected the pinned COCOLA_HP_v1 checkpoint.")

    # Only the three training metadata values in this checkpoint are valid.
    allowed = {"Dataset": "mixed_contrastive", "EmbeddingMode": "random",
               "ModelInputType": "double_channel_harmonic_percussive"}
    placeholders = [(Enum(name, {"VALUE": value}), "contrastive_model.constants." + name)
                    for name, value in allowed.items()]
    with torch.serialization.safe_globals(placeholders):
        return torch.load(io.BytesIO(data), map_location="cpu", weights_only=True)["state_dict"]


def _features(window):
    if window.ndim != 1 or window.numel() != LENGTH:
        raise ValueError("Each stem must be five seconds of mono 16 kHz audio.")
    samples = window.detach().to(device="cpu", dtype=torch.float32)
    if not torch.isfinite(samples).all() or samples.abs().max() > 4.:
        raise ValueError("Expected finite normalized PCM.")
    if samples.square().mean() < 1.e-6:
        raise ValueError("Stem too quiet for an informative comparison.")
    spectrum = librosa.stft(samples.numpy(), n_fft=1024, hop_length=160, win_length=400)
    basis = librosa.filters.mel(sr=RATE, n_fft=1024, n_mels=64, fmin=60., fmax=7800.)
    bands = [basis @ np.square(np.abs(part)) for part in librosa.decompose.hpss(spectrum)]
    # Each channel uses its own peak, including when several pairs are scored.
    return torch.from_numpy(np.stack([librosa.power_to_db(b, ref=np.max) for b in bands]))


class Cocola:
    """CPU-only, directed scores. Keep the vocal on the left in each comparison."""

    def __init__(self, checkpoint):
        params = _weights(checkpoint)
        with torch.random.fork_rng(devices=[]):
            encoder = EfficientNet.from_name("efficientnet-b0", in_channels=2, include_top=False)
        prefix = "encoder.encoder.model.0."
        encoder.load_state_dict({k.removeprefix(prefix): v for k, v in params.items()
                                 if k.startswith(prefix)}, strict=True)
        self.encoder = encoder.eval()
        self.linear = params["encoder.projection.weight"], params["encoder.projection.bias"]
        self.norm = params["layer_norm.weight"], params["layer_norm.bias"]
        self.metric = params["similarity.w"]

    @torch.inference_mode()
    def _embed(self, windows):
        features = torch.stack([_features(w) for w in windows])
        masks = features.new_tensor([[1, 1], [1, 0], [0, 1]])
        batch = (features[None] * masks[:, None, :, None, None]).flatten(0, 1)
        encoded = self.encoder(batch).flatten(1)
        vectors = torch.nn.functional.linear(encoded, *self.linear)
        normalized = torch.nn.functional.layer_norm(vectors, (512,), *self.norm)
        return normalized.tanh().reshape(3, len(windows), 512)

    @torch.inference_mode()
    def compare(self, vocal, backings):
        """Compare one vocal against one to eight already aligned backing windows."""
        if not 1 <= len(backings) <= 8:
            raise ValueError("Pass between one and eight backing candidates.")
        vectors = self._embed([vocal, *backings])
        scores = torch.einsum("ci,ij,ckj->kc", vectors[:, 0], self.metric, vectors[:, 1:])
        if not torch.isfinite(scores).all():
            raise ValueError("Nonfinite score.")
        return [dict(zip(("joint", "harmonic", "percussive"), row)) for row in scores.tolist()]

    def score(self, vocal, backing):
        return self.compare(vocal, [backing])[0]


def _read(path, offset):
    if not math.isfinite(offset) or offset < 0 or not path.is_file():
        raise ValueError("Use a local PCM WAV and a nonnegative offset in seconds.")
    with wave.open(str(path), "rb") as stream:
        channels = stream.getnchannels()
        if channels not in (1, 2) or stream.getframerate() != RATE or stream.getsampwidth() != 2:
            raise ValueError("CLI input must be mono or stereo, 16 kHz, signed 16-bit PCM WAV.")
        stream.setpos(round(offset * RATE))
        raw = stream.readframes(LENGTH)
    if len(raw) != LENGTH * channels * 2:
        raise ValueError("Need five complete seconds after each offset.")
    pcm = np.frombuffer(raw, dtype="<i2").reshape(LENGTH, channels)
    return torch.from_numpy(pcm.astype(np.float32).mean(axis=1) / 32768.)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkpoint", type=Path)
    for role in ("vocal", "backing"):
        parser.add_argument(role, type=Path)
        parser.add_argument("--" + role + "-start", type=float, default=0.)
    args = parser.parse_args()
    torch.set_num_threads(min(4, torch.get_num_threads()))
    try:
        voice = _read(args.vocal, args.vocal_start)
        bed = _read(args.backing, args.backing_start)
        result = Cocola(args.checkpoint).score(voice, bed)
    except (OSError, EOFError, wave.Error):
        parser.error("Cannot read the checkpoint or PCM inputs.")
    except ValueError as exc:
        parser.error(str(exc))
    print(json.dumps(result, allow_nan=False))


if __name__ == "__main__":
    main()
