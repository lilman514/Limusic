# How Limusic chooses an Auto Mix transition

A 128 BPM song with a lead vocal over its last eight bars can fit over drums at 126 BPM. A second voice entering halfway through can make the same pairing hard to follow. Limusic first checks whether the two recordings can share a pulse, then compares ways to bring the parts together.

## Ordering and playback

**Auto Mix** works on the current song and the next one in the queue. **Reorder** checks up to 50 upcoming songs for compatible transitions. A [live session](LIMUSIC-DJ-SESSIONS.md) can also look for new songs. These features share the Windows worker in [experiments/mix](../experiments/mix/README.md).

For ordering, the worker measures available recordings and returns directed links. A usable exit from A into B says nothing about B into A. The search looks for at least eight aligned beats, at least six seconds from the mix start to the end of the outgoing recording, and at least three seconds after the handoff. It also weighs drum similarity and energy through the incoming section when available. The [queue planner](../app/src/playback/dj_beat_order.h) can keep several possible sequences under consideration.

Playback prepares the actual audio. The worker normally checks the final 42 seconds and the opening 42 seconds. It can inspect an earlier section of a long outro or a later entry on a long incoming song. It considers changes in pulse, energy, bass and melody. When a usable transition is ready, playback can continue comparing alternative cues and arrangements until the listener selects **Jump to mix** or eight seconds remain before the selected start.

## What can change during a mix

- **Timing.** The incoming beat can arrive under the outgoing lead. A quieter intro may be skipped when the incoming groove has a stronger entry further in.
- **Arrangement.** With [optional local separation](../experiments/mix/STEMS.md), drums, bass, vocals and accompaniment can change at different points. A short instrumental section can repeat under the next lead. Poor separation or weak rhythmic support can rule out a longer arrangement.
- **Vocals.** Estimated vocal activity and rests help place line endings. Timed lyrics can suggest a phrase boundary. They cannot establish that a gap is safe by themselves.
- **Fallbacks.** An ordinary queue can use a short fade when a full blend is unavailable. A live search can look for another match or let the song finish.

## Research and listening references

The following sources suggest listening tests. Limusic's thresholds and scores are engineering choices.

| Source | Listening question |
| --- | --- |
| [Kim et al., ISMIR 2020, section 6.3](https://arxiv.org/pdf/2008.10267) analyzed 1,557 DJ mixes and found peaks in transition lengths at multiples of 32 beats. | Does the overlap land on a phrase boundary without delaying the next section? |
| [Vande Veire and De Bie, 2018, sections 4–5](https://backoffice.biblio.ugent.be/download/8577611/8577612) combine structure, style, cue placement, vocal checks and EQ in a drum and bass system. | Does one solid bassline carry the handoff as the song changes? |
| [Davies et al., AutoMashUpper, ISMIR 2013](https://archives.ismir.net/ismir2013/paper/000077.pdf) compare aligned chroma sequences within phrases. | Do the two leads remain compatible through chord changes? |
| [Automatic DJ Transitions with Differentiable Audio Effects](https://arxiv.org/pdf/2110.06525) describes separately controlled frequency bands for both decks. | What happens to the energy when the low and upper parts move at different times? |
| [Crossfader's house tutorial](https://wearecrossfader.co.uk/blog/3-ways-to-mix-house-music/) describes staged EQ changes. [Native Instruments](https://www.native-instruments.com/blogs/blog/dj-transitions) and [Digital DJ Tips](https://www.digitaldjtips.com/rock-the-dancefloor/five-basic-dj-transitions/) explain bass exchanges and the risk of stacking or losing basslines. | Can the incoming percussion establish the rhythm without doubling the kicks? |
| [Pioneer DJ's genre guide](https://blog.pioneerdj.com/djtips/we-uncover-the-mixing-techniques-behind-every-major-genre/) describes how techniques vary by style. | Does the transition respect the pacing of this style? |

## Validation

Use the [worker checks](../experiments/mix/README.md#checks) to verify timing, audio levels and handoffs. For listening tests, hold the recordings, direction, settings and listening volume fixed. Check for competing bass, doubled kicks, clipped vocal entries and abrupt level changes on either side. Listen to the next eight bars as well. A clean handoff can still leave the listener waiting for the beat to return.

Compare total rendered duration, cumulative audible overlap and the longest continuous overlap separately. Only the last two describe time shared by both recordings. [DJ set craft](dj-set-craft.md) collects further listening ideas by genre.
