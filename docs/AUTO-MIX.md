# How Auto Mix chooses a handoff

A strong downbeat can introduce two bars of drums followed by a quiet breakdown. Auto Mix compares what happens after the outgoing music disappears, as well as what happens during the overlap.

## What gets compared

1. Start with a playable transition. As time permits, try other phrase boundaries, instrumental loops, and stem arrangements in the background. Keep the last safe render available for a jump to the mix.
2. For a timed transition, map the bass swap or blend center to both recordings. The tempo can change during the overlap. Measure eight beats before the outgoing change and eight beats from the incoming change. Use separate measurements for overall level and bass.
3. Estimate the return to ordinary playback while ranking cues. After rendering, repeat the measurement using the selected entry and actual output frame count. A vocal tail or a repeated instrumental phrase can move that point several seconds. The incoming song advances at native speed after the time fit ends.
4. Check the first complete bar after the return, then look through up to four complete bars. For each consecutive pair, take the stronger bar in each band and compare it with the outgoing reference. Use the weakest such result to cap the energy score. A one-bar fill with an immediate recovery escapes the sustained-loss penalty. A quiet first bar still affects the immediate handoff score.
5. Prefer a shorter complete loop when a longer one leaves two consecutive weak bars. The loop needs room to observe at least two bars after the return. If none qualifies, other arrangements remain available.
6. Compare the result with the current winner. The vocal, tempo, overload, timing and listener-rating safeguards still apply. A stronger bass reading alone cannot authorize cutting off a vocal.

The check uses the existing local analysis in 125 ms slices. The return frame is sample-accurate. The energy measurements are coarser. A missing or bass-light reference gives a neutral score. A free-time Early Blend needs no invented beat grid. These rules assume four beats per bar on the timed paths.

The worker reports `landingBars` for timed comparisons. When at least two bars are measured, `landingHold` is a ratio capped at one. It measures sustained energy relative to the outgoing track. It is neither a probability nor a listening score. The queue can use the estimated energy even when percussion similarity is unknown. Manual playlist order stays intact unless the listener chooses Reorder or starts a session.

## Reviewing a whole playlist

Reorder compares possible sequences of the upcoming tracks. It then keeps the opening pair and tries moving one later song at a time inside each stretch of movable tracks. Accepting a move requires better average energy fit and protects the weakest measured link, the number of low-scoring links, the match count, measurement coverage and total transition score. Up to eight improvement passes use the same analysis without decoding the tracks again. Fixed rows stay put. This extra comparison applies only to Reorder.

## Repeated double hits

When a separated vocal remix plays both drum parts together, the mixer checks their high-passed attacks after time fitting. It accounts for channel gains and limiting. At least four consecutive clear attacks must split in a consistent direction by roughly 30–45 ms, within an eighth of a beat, to incur a small ranking penalty. The check skips ambiguous or quiet attacks, single-kit swaps, deliberate replies and percussion relays. It does not move the beat grid or shift the vocals.

These are engineering thresholds to test by ear. They do not follow from a universal rule about what DJs prefer.

## Why keep multiple cues

[Kuchi Chaitanya Krishna Deepak’s AI DJ Mixing System](https://github.com/kckDeepak/AI-DJ-Mixing-System/tree/d56bd28c772f713ae39fc9ac33d0b555b98e1ce4) is the reference project for this investigation. The source carries an [MIT license](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/d56bd28c772f713ae39fc9ac33d0b555b98e1ce4/LICENSE). Limusic implements its own checks in C++. The reference scripts, recordings and cloud services are outside the player.

- The [pipeline](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/d56bd28/run_pipeline.py#L60-L110) chooses tracks, estimates tempo and structure, writes a plan and renders a file. Its [structure detector](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/d56bd28/structure_detector.py#L416-L491) combines transcription, a beat grid, a proposed section ending and a separate energy analysis.
- The [default planner](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/d56bd28/generate_mixing_plan.py#L415-L476) specifies a three-second echo. The [renderer](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/d56bd28/mixing_engine.py#L1235-L1278) appends that tail before bringing in the next song. A plan timestamp alone can misrepresent when the listener hears the second track.
- The [earlier planner](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/cfabb406/generate_mixing_plan.py#L361-L411) considers several exits. Its [time-fitting code](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/cfabb406/mixing_engine.py#L911-L940) revisits timing after processing. These are useful principles for evaluating a concrete local render.
- The [seven informal timing notes](https://github.com/kckDeepak/AI-DJ-Mixing-System/blob/d56bd28/research_stuff/openai/where%20the%20transition%20should%20happen.txt) give a small illustration. One [single recommendation](https://github.com/kckDeepak/AI-DJ-Mixing-System/tree/d56bd28/research_stuff/openai/output_json) landed within two seconds. A boundary in the [section lists](https://github.com/kckDeepak/AI-DJ-Mixing-System/tree/d56bd28/research_stuff/openai/batch_output) was within two seconds on all seven when chosen with hindsight. Snapping each recommendation to its nearest boundary reached three of seven. That comparison treats 68 plus 2 as 70 seconds and accepts either listed cue for the song with two options. It measures candidate coverage on saved examples, with no independent ground truth.

## Related approaches

| Source | Useful distinction |
| --- | --- |
| [DJ.Studio](https://dj.studio/) | Starting on a musical phrase and tracking tempo drift are separate problems. Check timing again on the audio that plays. |
| [Crate Hackers](https://help.cratehackers.com/support/solutions/articles/69000883875-find-better-recommendations-in-banger-button) | BPM and key filters can narrow the search while missing energy and vocal conflicts. |
| [PulseDJ phrasing guide](https://pulsedj.com/dj-phrasing-for-beginners) | Confirm the change in the music. A fill or an extra two bars can upset an assumed phrase count. |
| [SetFlow’s generator](https://www.setflow.app/blog/ai-dj-set-generator) and [mix view](https://www.setflow.app/) | Compare several possible routes with explicit criteria. Distinguish the start cue, the bass handoff and the drop. |
| [Vande Veire and De Bie, sections 4.2.3–4](https://link.springer.com/article/10.1186/s13636-018-0134-8) | A drum and bass system uses the next drop to sustain the outgoing section and checks vocal conflicts separately. Its genre assumptions need testing on other music. |
| [DJ transition analysis, NIME 2021](https://nime.org/proc/nime2021_87/index.html) | Studying separate frequency bands can reveal a bass handoff hidden by an apparently steady overall level. |

The product links describe public workflows. The scoring rules here are Limusic design decisions. No private product algorithms were inspected.

## Verification

- [Landing tests](../experiments/mix/check_landing.h) cover competing cues, a short fill, sustained losses of bass or overall level, shorter loop selection, clipped analysis windows, quiet references and tempo ramps.
- [Attack tests](../experiments/mix/check_locked_exchange.h) distinguish consistent early or late attacks from offbeats, alternating delays, muted parts and short runs.
- For an offline comparison, keep ordered pairs, intensity, preferred order, local stem model, previous ratings and audition budget fixed. Record first-render success, final method, cue, longest audible overlap and energy after the actual resume. Keep preselected pairs separate from cases picked for a large score change.
- Compare the three seconds after the return with the three seconds before the mix. This level difference can change when either cue moves. It is not a measure of integrated loudness or listener preference. Use blind listening to evaluate phrasing, clarity and whether the transition feels natural.
