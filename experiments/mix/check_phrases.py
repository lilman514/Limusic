# SPDX-License-Identifier: AGPL-3.0-or-later
"""Timing checks on level envelopes only. No model or audio is needed."""
import unittest
from separate import activity, choose_entry, handoff, RATE, TICK


def voice(*spans):
    levels = [.09 if any(a <= i*TICK < b for a, b in spans) else 0. for i in range(500)]
    return activity(levels, [.3] * len(levels))


def exchange(outgoing, incoming):
    stop, start, flags = handoff(outgoing, incoming, 4., .5)
    return stop/RATE, start/RATE, flags


def backing(beat=.5, center=4., held=(), end=10.):
    notes = voice(*held)[0]
    drums = [0.] * len(notes)
    for i in range(len(drums)):
        phase = (i*TICK - center) / beat
        if i*TICK < end and abs(phase - round(phase)) < .01/beat:
            drums[i] = .15
    return notes, drums, [.11 if i*TICK < end else .0 for i in range(len(notes))]


class VocalReturnTest(unittest.TestCase):
    def test_layered_return_and_incoming_gap_beyond_search_window(self):
        center, beat = 2.421, .461
        a = voice((0, 2.98), (3.62, 6.44))
        b = voice((.4, 6.84), (7.24, 10))
        stop, start, flags = handoff(a, b, center, beat, [[], [], 369], backing(beat, center))
        self.assertTrue(6.44 <= stop/RATE < 6.84)
        self.assertTrue(6.84 < start/RATE < 7.24)
        self.assertEqual(flags, 3)

    def test_pause_before_last_held_note_without_backing(self):
        a = voice((0, 3.7), (6.8, 8.6))
        ctx = backing(held=[(7.1, 8.45)], end=4.)
        stop, start, flags = handoff(a, voice(), 4., .5, [[(0, 3800)], [], 340], ctx)
        self.assertTrue(8.6 < stop/RATE <= start/RATE < 9.)
        self.assertEqual(flags, 3)

    def test_detached_speech_after_music_stops(self):
        a, b = voice((0, 3.7), (5., 8.1)), voice()
        ctx = backing(held=[(5.5, 5.68), (6.8, 6.96)], end=4.)
        self.assertEqual(handoff(a, b, 4., .5, [[(5000, 8100)], [], 330], ctx),
                         handoff(a, b, 4., .5))

    def test_ignore_short_bleed_and_unfinished_edge(self):
        for tail in [(4.72, 4.88), (5., 10.)]:
            a, b = voice((0, 3.7), tail), voice()
            ctx = backing(held=[tail])
            self.assertEqual(handoff(a, b, 4., .5, context=ctx), handoff(a, b, 4., .5))

    def test_multiple_replies_before_outro(self):
        a = voice((0, 3.7), (4.6, 5.7), (6.1, 7.3), (7.9, 9.3))
        ctx = backing(held=[(4.75, 5.5), (6.3, 7.)], end=7.4)
        stop, start, flags = handoff(a, voice(), 4., .5, context=ctx)
        self.assertTrue(7.3 <= stop/RATE <= start/RATE < 7.9)
        self.assertEqual(flags, 3)


class EntryTest(unittest.TestCase):
    def setUp(self):
        self.a = voice((0, 5.8))
        self.b = voice((.25, 6.25), (6.72, 10))
        self.next = voice((0, 6.1), (6.5, 10))
        self.plain = (round(5.88*RATE), round(6.44*RATE), 3)
        self.thin = ([.07]*500, [.01]*500, [.10]*500)
        self.full = ([.16]*500, [.09]*500, [.10]*500)

    def pick(self, candidate, lines, bed=None):
        return choose_entry([self.a, self.b, candidate], [self.thin, bed or self.full],
                            [[], [], 370, [[8*RATE, lines]]], 2.5, .5, self.plain)

    def test_full_backing_preserves_release_and_precedes_attack(self):
        choice, result = self.pick(self.next, [])
        self.assertEqual(choice, 1)
        self.assertEqual(self.plain[0], result[0])
        self.assertTrue(6.1 < result[1]/RATE < 6.5)

    def test_no_line_hint_can_create_a_break_or_supply_missing_drums(self):
        hints = [[6500, 8500, True]]
        self.assertEqual(self.pick(voice((0, 10)), hints), (0, self.plain))
        self.assertEqual(self.pick(self.next, hints, self.thin), (0, self.plain))

    def test_section_only_breaks_tie_between_verified_entries(self):
        def choose(lines):
            options = [[8*RATE, []], [10*RATE, lines]]
            return choose_entry([self.a, self.b, self.next, self.next],
                                [self.thin, self.full, self.full],
                                [[], [], 370, options], 2.5, .5, self.plain)[0]
        self.assertEqual(choose([]), 1)
        self.assertEqual(choose([[6000, 7800, True]]), 1)
        self.assertEqual(choose([[6500, 7800, True]]), 2)

    def test_louder_beat_and_line_hint_cannot_open_inside_a_word(self):
        # The incoming voice drops sharply for 80 ms, then continues.
        levels = [.14]*500
        levels[318:322] = [.012]*4
        dip = activity(levels, [.22]*500)
        self.assertTrue(all(dip[0][318:322]))
        hints = [[6440, 7500, True]]
        self.assertEqual(self.pick(dip, hints), (0, self.plain))

    def test_retain_verified_entry_after_last_vocal_return(self):
        a = voice((0, 2.98), (3.62, 6.44))
        b = voice((.40, 6.84), (7.24, 10.))
        beat, center = .461, 2.421
        late = voice((0, 7.18), (7.26, 10.))
        hints = [[], [], 369, [[round(36*beat*RATE), [[7260, 9000, True]]]]]
        plain = handoff(a, b, center, beat, hints, backing(beat, center))
        slot, (release, gate, flags) = choose_entry([a, b, late], [self.thin, self.full],
                                                   hints, center, beat, plain)
        self.assertEqual(slot, 0)
        self.assertEqual(flags, 3)
        self.assertTrue(6.44 < release/RATE < 6.84 < gate/RATE < 7.24)

    def test_keep_clean_intro(self):
        self.b = voice((6.72, 10))
        self.assertEqual(self.pick(self.next, [[6500, 8500, True]]), (0, self.plain))


class PhraseTest(unittest.TestCase):
    def test_breath_does_not_end_line(self):
        stop, start, flags = exchange(voice((0, 4.1), (4.24, 5.1)), voice((3, 4.5), (5.5, 10)))
        self.assertTrue(5.1 <= stop <= start < 5.5)
        self.assertEqual(flags, 3)

    def test_skip_partial_incoming_line(self):
        stop, start, flags = exchange(voice((0, 4.2)), voice((2.8, 5), (5.5, 10)))
        self.assertTrue(4.2 <= stop < 4.6 and 5 < start < 5.5)
        self.assertEqual(flags, 3)

    def test_long_line_over_new_drums(self):
        stop, start, flags = exchange(voice((0, 6.7)), voice((7.2, 10)))
        self.assertTrue(6.7 <= stop <= start < 7.2)
        self.assertEqual(flags, 3)

    def test_wrong_timestamps_cannot_override_a_clear_gap(self):
        a, b = voice((0, 3.75), (4.4, 4.9)), voice((5.6, 10))
        plain = handoff(a, b, 4., .5)
        hinted = handoff(a, b, 4., .5, [[(2500, 5020)], [(3500, 9000)]])
        self.assertEqual(hinted, plain)
        self.assertEqual(hinted[-1], 3)

    def test_flat_vocals_ignore_nearby_and_distant_timestamps(self):
        a = voice((0, 10))
        for delta in (20, 80, 120, 700):
            lines = [[(2000, 4000-delta)], [(4000+delta, 9000)]]
            self.assertEqual(handoff(a, a, 4., .5, lines), handoff(a, a, 4., .5))

    def test_near_tie_requires_an_independent_vocal_dip(self):
        # A quiet plateau between syllables within a continuous line.
        levels = [.09]*500
        levels[189:211] = [.033]*22
        singer = activity(levels, [.2]*500)
        plain = handoff(singer, singer, 4., .5)
        times = [[(0, 3920)], [(4080, 8000)]]
        stop, start, flags = handoff(singer, singer, 4., .5, times)
        self.assertEqual(flags, 0)
        self.assertTrue(stop < plain[0] or start > plain[1])
        self.assertTrue(0 <= plain[0]-stop <= .12*RATE and 0 <= start-plain[1] <= .12*RATE)
        self.assertEqual(handoff(singer, singer, 4., .5, [[], times[1], 209]), plain)

    def test_no_phantom_gaps(self):
        stop, start, flags = exchange(voice((0, 10)), voice((0, 10)))
        self.assertEqual(flags, 0)
        self.assertAlmostEqual(stop, 4.)
        self.assertAlmostEqual(start, 4.)

    def test_instrumental(self):
        self.assertEqual(exchange(voice(), voice()), (4., 4., 3))


if __name__ == "__main__":
    unittest.main()
