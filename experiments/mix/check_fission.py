# SPDX-License-Identifier: AGPL-3.0-or-later
"""Optional separator checks. Run with the isolated stem environment's Python."""
from io import BytesIO
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

import torch

import separate as helper


class TestProvider(unittest.TestCase):
    def setUp(self):
        torch.set_num_threads(2)
        self.audio = torch.randn(2, 2, 1200) / 10
        context = patch.dict(os.environ, LIMUSIC_STEM_PROVIDER=helper.FISSION_PROVIDER)
        context.start()
        self.addCleanup(context.stop)

    def test_default(self):
        with patch.object(helper, 'fission_parts') as fission, patch.object(helper, 'umx_parts') as umx:
            for value in ('', 'umxhq', 'unrecognized'):
                os.environ['LIMUSIC_STEM_PROVIDER'] = value
                self.assertEqual(helper.separate(self.audio)[0], b'UMX')
            self.assertEqual(umx.call_count, 3)
            fission.assert_not_called()

    def test_no_download_or_bad_weights(self):
        with tempfile.TemporaryDirectory() as root, patch.object(helper, '__file__', str(Path(root)/'separate.py')):
            with patch.object(torch.hub, 'load_state_dict_from_url') as network:
                with self.assertRaises(FileNotFoundError):
                    helper.fission_files()
                folder = Path(root)/helper.FISSION_PROVIDER
                folder.mkdir()
                (folder/'stem-fission-v1-Small-encoder-da2aaa09.pt').write_bytes(b'wrong')
                with self.assertRaises(ValueError):
                    helper.fission_files()
                network.assert_not_called()

    def test_deck_order_and_alignment(self):
        def predict(track, rate):
            self.assertEqual(rate, 48000)
            return dict(other=track, bass=track * .25, drums=track * .5, vocals=track * .125)
        with patch.object(helper, 'load_fission') as load:
            load.return_value.separate.side_effect = predict
            name, result = helper.separate(self.audio)
            load.assert_called_once()
            self.assertEqual(name, b'SFN')
            for index, scale in enumerate((.125, .5, .25)):
                torch.testing.assert_close(result[:, index], self.audio * scale)

    def test_fallback_on_failed_or_invalid_inference(self):
        with patch.object(helper, 'load_fission') as load, patch.object(helper, 'umx_parts') as umx:
            for bad in (self.audio[0, :, :-1], self.audio[0]*float('nan'),
                        torch.zeros_like(self.audio[0]), self.audio[0]+6):
                load.return_value.separate.return_value = {name: bad for name in helper.PARTS}
                self.assertEqual(helper.separate(self.audio)[0], b'UMX')
            load.side_effect = RuntimeError('GPU unavailable')
            self.assertEqual(helper.separate(self.audio)[0], b'UMX')
            self.assertEqual(umx.call_count, 5)

    def test_protocol(self):
        frames = helper.RATE * 3
        for name in (b'UMX', b'SFN'):
            for suffix, timings, decks in [(b'1', [[], []], 2), (b'2', [[], [], 150, [[0, []]]], 3),
                                            (b'3', [[], [], 150, [], 480], 2)]:
                output = BytesIO()
                parts = torch.zeros(decks, 3, 2, frames)
                with patch.object(helper, 'separate', return_value=(name, parts)), \
                     patch.object(torch, 'set_num_interop_threads'), patch.object(sys, 'stdout') as pipe:
                    pipe.buffer = output
                    helper.split(bytearray(decks * frames * 8), frames, 1.5, .5, timings)
                self.assertEqual(output.getvalue()[:4], name + suffix)
                self.assertEqual(len(output.getvalue()), (20 if decks == 3 else 16) + frames * 48)

    @unittest.skipUnless(os.getenv('LIMUSIC_TEST_FISSION'), 'Set LIMUSIC_TEST_FISSION to the package root')
    def test_installed_gpu(self):
        root = Path(os.environ['LIMUSIC_TEST_FISSION']).resolve()
        frames = 8 * helper.RATE
        # Broadband noise alone belongs to the residual and can leave every requested stem empty.
        at = (torch.arange(frames) % (helper.RATE // 2)) / helper.RATE
        pulse = .6 * torch.sin(2 * torch.pi * 77 * at) * torch.exp(-24 * at)
        pulse += .21 * torch.cos(2 * torch.pi * 3027 * at) * torch.exp(-115 * at)
        audio = torch.stack([pulse, pulse.roll(2400)]).unsqueeze(-1).repeat(1, 1, 2)
        start = time.monotonic()
        reply = subprocess.run([sys.executable, '-I', '-B', str(root/'separate.py'), str(frames), '4', '.5'],
                               input=audio.numpy().tobytes(), capture_output=True, timeout=90, check=True)
        print(f"Separated 2 x 8s in {time.monotonic()-start:.2f}s including process startup")
        name, stop, entry, flags = struct.unpack('<4siiI', reply.stdout[:16])
        self.assertEqual(name, b'SFN1', reply.stderr)
        self.assertTrue(0 < stop <= entry < frames and 0 <= flags <= 3)
        self.assertEqual(len(reply.stdout), 16 + frames*48)
        stems = torch.frombuffer(bytearray(reply.stdout[16:]), dtype=torch.float32).reshape(2, 3, frames, 2)
        self.assertTrue(torch.isfinite(stems).all())
        self.assertTrue((stems.square().mean(dim=(1, 2, 3)) > 1e-8).all())


if __name__ == '__main__':
    unittest.main()
