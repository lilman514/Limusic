# Optional on-device stems for Auto Mix

The Limusic mix worker can use [Open-Unmix HQ](https://zenodo.org/records/3370489)
for the two stereo transition windows. The UMX-HQ record lists the four weights under
the MIT license. [Open-Unmix for PyTorch](https://github.com/sigsep/open-unmix-pytorch)
is copyright 2019 Inria (Fabian-Robert Stöter, Antoine Liutkus). The setup script
copies its MIT notice into the local model folder. Install these weights and the Python environment separately on each computer.

## Playlist playback

Turn on **Auto Mix** in the queue or Playback settings to plan a transition
for each pair in the existing order. This uses the same Limusic worker and optional
stem model as a live session. A pair can use a simpler blend when a beat match
would sound forced. Missing analysis falls back to ordinary playback.

**Mix order** looks for compatible neighbors among the next 50 tracks. It keeps
the current song, preserves duplicate entries and leaves later tracks in place.
A successful sort enables Auto Mix. **Restore order** returns the remaining
tracks to their prior order and leaves Auto Mix on. Only a live Auto Mix session
searches for additional songs.

For a pair without a reliable full-track tempo match, the worker checks local
kick patterns around the exit and entry. A trustworthy track tempo constrains
these local fits. A separate **Vocal bridge** can carry the last vocal over
incoming backing when the two drum patterns cannot safely play together.
It needs measured vocal gaps and an incoming hit with adequate support.
It does not count as a beatmatch or a live remix.

The queue names the selected method and reports estimated overlap in 100 ms
intervals. Both decks must clear the energy floor and be within 12 dB of each
other. The full transition can be longer, and some of it may be a single deck.

## Local Windows setup

Use 64-bit Python 3.11. From the repository root, choose a new folder outside the player directory so app updates leave it intact. The setup script accepts `-Python` to point to a Python 3.11 executable if your build environment uses another version.

```powershell
.\experiments\mix\setup-stems.ps1 -Destination "$PWD\build\LocalStems"
$env:LIMUSIC_STEMS_DIR = "$PWD\build\LocalStems"
.\build\Limusic\Limusic.exe
```

The install needs internet access and about 3.6 GB of disk space for the CPU
environment and four model files. Keep the base Python installation in place.
The environment is machine-specific. A player started from this PowerShell session inherits
`LIMUSIC_STEMS_DIR`. Without that variable the worker checks `dj-stems` next to its executable. Set it to `off` before launching the player to use the DSP path.
Only use an environment you control. The worker starts its local Python interpreter.

## Playback

On an eligible beatmatched DJ transition, the worker sends two aligned 48 kHz
stereo windows to a local subprocess. For a full analysis it also shortlists up to
three later entries spaced in whole bars, within 24 seconds of the initial cue.
The batch stays within 48 seconds of combined audio when it includes alternatives. UMX-HQ estimates vocals, drums, bass and
other instruments at 44.1 kHz. The four estimates form soft masks. The mixer uses
the original signal minus the other three separated parts for the backing, which
keeps the dry edges aligned. The helper checks SHA-256 before loading the models.
It uses local files only. It never saves audio, looks up songs or downloads weights.

Vocal release and entry have independent timings. The helper merges short breaks
within a line. Before accepting a pause it checks the separated audio for a
returning lead over the next few beats. Sustained pitch can support a solo
ending. Recurring drum hits and continuing bass can support a layered or rhythmic
line. A clearly finished return can delay the vocal exchange. The search needs
an audible release within the available audio. Speech over a beat, echoes and quiet singing can still fool it.

When a singer would obscure the next song's opening, the helper compares the
drums, bass and remaining backing under the outgoing line. A later entry needs
audible support and a pause followed by a fresh attack in the isolated vocal.
A dip inside an active phrase cannot authorize a jump to a later bar.
When cached line timings are available, the worker checks for starts and ends
within 200 ms of vocal gaps. Those two flags are diagnostic. A separate
comparison of the cached lines can help rank a vocal reply as described below.
No lyric text leaves the app and the mixer triggers no new lyrics lookup.

When both leads are active for several beats after the planned bass change,
the mixer checks later beats on the same grid. It keeps the outgoing groove
while it has enough energy and looks for strong incoming backing. A short
arrangement opens the new backing one beat before the revised bass change.
A compatible, clocked drum part can enter earlier under the isolated lead.
The audible blend can be shorter than the prepared window. The outgoing vocal
keeps its release point, and the next player resumes at the chosen cue plus
the rendered length.

The separator has up to 55 seconds when the track has enough time left.
A near deadline shortens that budget. The DSP mixer handles an expired
deadline or an unavailable model.

## Drop selection

The DJ queue and renderer use the same deterministic drop search. They keep
the opening 42-second beat estimate and can inspect up to 84 seconds of an
incoming recording with a known duration. A candidate leaves at least 40
seconds of source audio from the exchange and stays within the first 55
percent of the recording. The selector can move the exit up to seven bars
earlier when the groove has faded. It checks for a returning lead before
skipping a bar. These tests estimate vocal activity from the waveform.

The search checks low-band attacks on the local beat grid and the weakest
two-beat intervals over four bars. It compares these with the outgoing bass
and full-band energy. It also checks pattern similarity and pitch conflicts.
On a strong opening the normal mix can stay in place. Half-time estimates
need evidence of kicks on the faster grid. Track titles and genre tags are
irrelevant to this decision. A selected drop fixes the bass handoff while
the AI computes the vocal gates independently. The batch can request
`energyFit` to prefer pairs that also retain their drive on the first dry bar.

On a drop with a tempo gap, both decks share a smooth change of beat period.
Short stereo grains preserve the original pitch. The edge samples stay dry.
A failed alignment, an unsuitable entry or a missing clock leaves the
standard DJ choices available. The search does not transpose either key.

When a recurring melody establishes the clock, the early handoff search can
try up to three more bars of the incoming song. The original approach gets
first choice. The same vocal, pulse, lead-in, level and timing checks apply.
If only two other songs match one another, the queue can show that a pair
is ready for the natural track boundary while it keeps looking for an earlier mix.

## House transitions

For a matched groove between 105 and 145 BPM, the worker checks low-frequency
attacks on at least six of eight beats on each deck. It compares the weakest
two-beat intervals in the incoming two bars with the stronger of the last
two outgoing bars. If the first kick leads into a break, it can search up
to eight bars ahead on the same phase. The outgoing beat stays put.
Both preview and Live DJ favor verified grooves when ranking similar pairs.
The bonus is capped to preserve the preference for early exits.
A longer locked section can include more of an instrumental pickup when
the kicks, vocal activity, stretch and available audio allow it.

For these pairs the longer arrangements introduce percussion before the
harmonic backing, swap the sub on the beat and release the outgoing percussion
last. The normal overlap, vocal and mix quality checks still apply. A short
handoff can still win. `houseGroove` records a verified rhythm and entry.
`houseShiftBars` counts the bar shift in that search, before any additional
vocal adjustment. `mixBeats` identifies the arrangement that actually won.

## Choosing a transition

Only a beatmatched DJ window of at least eight beats enters this comparison.
The renderer compares up to eight base arrangements in a fixed order. The beat cut
finishes a 20 ms splice just before the kick. A bass handoff crosses the upper
parts over two or four beats and switches subs over 34 ms. A drum bridge
sustains a second kit. A vocal overlay trades the backing over a beat while
keeping independent vocal gates. A harmonic blend crosses the whole spectrum
over four or eight beats. The three-beat EQ sweep thins the quieter side.

The strongest base arrangement competes with drum bridges or vocal overlays
lasting 8, 12 or 16 beats. These variants keep the second rhythm and backing
in the mix across the aligned bars. One deck carries the low end at a time.
A limited gain adjustment supports quieter parts. The chosen voice release,
incoming vocal gate, beat grid and dry resume stay fixed. A delayed bass
exchange needs a detected outgoing vocal gap and supporting percussion.
A one-bar arrangement can compete at any tempo if longer mixes lose.

A stem exchange can compete over two to eight bars with real separated parts.
For a verified drop the worker can add whole bars before the handoff if
the outgoing groove remains strong and the incoming track has a pulse.
It keeps the original source downbeats and the end of the beat lock. The vocal
protection step can still add a natural tail. A shared tempo ramp
can change the elapsed time to that downbeat. A late request can give up
the added bars to preserve preparation time. When overlap falls below eight
beats and time permits, the mixer compares the original approach as well.
For that version to win it needs a better score and at least half a beat
more continuous overlap. It must retain detected vocal gaps, protect the
outgoing line and pass the level, bass and peak checks.
It measures drum accents and spectral balance across the handoff. If the
incoming kit is active before the handoff and the outgoing instruments have
enough energy after it, upper drums can change first and the backing later.
The opposite order can win when the other parts provide stronger support.
The kick's low end always moves with the bass. The voice follows the same
independent gates as other separated arrangements. The queue marks the
three instrument changes in render seconds. The drop time refers to the
incoming recording. A closely matched exchange can qualify with similar
coverage when it sustains the continuous run and protects level and bass.

When more than 12 seconds remain, a newly selected beat-locked stem exchange,
live remix or percussion relay of at least eight beats gets a timing check.
The worker repeats the winning audition and reuses the separation when
the input windows match. It compares the two kits and the two backing
tracks in 5 ms stereo windows, including cancellation and transient peaks.
It adjusts the faders near their original beats while keeping both source
clocks, vocal cues and the bass downbeat fixed. For a loop it can move the
start of the final backing fade while keeping its endpoint fixed.

`timingChecks` counts envelope evaluations. `timingGain` measures the larger
relative reduction in local error across the two faders, with a penalty for
moving farther from the grid. It cannot predict listener preference.
A change needs a measurable improvement, the same arrangement, an intact
continuous beat run and acceptable dynamics. Timing checks do not advance
the cue and loop search. Jump to mix freezes the selected render.

Revision 9 also tries two arrangements over the staggered exchange.

* **Live remix** opens an incoming line over the outgoing instrumental
  during a measured vocal gap. The other direction keeps the current singer
  and briefly brings in two or four beats of the next track’s backing.
  Both use local pitch comparisons of the separated voice and accompaniment.
  Tempo fitting preserves pitch. A pitch clash rules out the candidate.
  The queue displays the actual window and which singer is heard.
* **Percussion relay** brings in two or four beats of upper drums, returns
  to the current kit, then hands off the full kit. A sparse build can borrow
  an accented pattern from the upcoming drop. The sub stays with the bass.

Both need a measurable change from the plain stem exchange at the same
length. The rendered parts must be audible and meet the existing limits
for harmony, level, bass and peaks. Only the winning arrangement gets
markers. All times on the diagram are relative to the rendered transition
except for the drop cue.

The post-limiter meter compares both contributions in 100 ms windows. Both
must clear a noise floor and stay within 12 dB. The sustained arrangement
normally needs coverage for 62 percent of its span and an extra beat of overlap.
A continuous run through the exchange that beats the short mix by at least
half a beat can qualify at 58 percent coverage and half an extra beat. Each shared beat
needs two thirds of its windows to qualify. Short gaps from a strong kick
can pass this beat test. The meter also measures uninterrupted time. A
harmonic clash in the audible parts, excess limiting or a marked regression
in level or bass can disqualify the longer arrangement.

The lead can bypass a backing fade or EQ sweep when separation is available.
A pickup outside the locked beats needs a layered arrangement. Insufficient
room, overlapping leads, strong low ends or harmonic clashes rule out other
unsafe candidates. The chooser measures quarter beats of the stereo sum
over four beats either side of the exchange or the full sustained span when longer. Loudness dips, bass loss,
abrupt changes and limiter stress add to the musical cost. The score rewards
verified time together on the beat grid, including continuous runs. The lowest score
rounded to a thousandth wins, with listed order breaking ties. Scores compare
alternatives for one pair only.

The same ordered audio, settings, engine, models and completed analysis are
required for a repeatable decision. A late request or unavailable model can
produce a different DSP result. The queue checks eligibility using lightweight
beat analysis. It does not run separation on every proposed pair.

The queue shows the winning render's two post-limiter levels on a common
scale. Each of the 72 columns includes the fraction of time both tracks
qualified. The cue identifies the handoff technique. An isolated vocal
overlay marks its measured release separately from the bass change.
The reported shared time may include several intervals. Hover for the
longest uninterrupted interval and vocal timings.

In worker output, `separator=umxhq` confirms analysis. `stemMix=true` records that the render used layers. Both are needed for the AI stems
label. A pair can use UMX-HQ to choose a safe point and still play the full
tracks. `measureTiming` includes each trial, component penalties and veto reason.
`mixBeats` is the proposed length. Zero denotes a variable length or a
microsplice. `lockedOverlap` sums time within 12 dB over the aligned beats.
`lockedRun` is the longest uninterrupted stretch there. `sharedBeats` counts
the connected beats near the handoff. `overlapSeconds` and `longestOverlap`
also include any intro and vocal extension. Quiet singing, speech over a beat and bleed can still
confuse the detector.

## Extended sections

With Auto Mix enabled, Limusic prepares a playable transition first. When
more than 22 seconds remain before that transition, every third search round
on a shared beat grid can try a **Loop remix**. The worker tests sections
of 4, 8 and 16 bars in 4/4. It can shorten a section when the source audio
or the 30-second render limit leaves less room.

The model separates earlier bars from the outgoing recording. Those bars
supply upper drums and accompaniment. The original vocal follows its own
release and never enters the repeat buffer. The new kick and bass take
over first, the upper drums move halfway through and the accompaniment
finishes last. The next vocal follows a separate phrase boundary. A
complete line with rests on both sides may move by one or two semitones
only if a second pitch check confirms the improvement. Tempo fitting
alone keeps the original pitch.

The outgoing instrumental can outlast the original track. The incoming
recording continues on its native clock after the tempo ramp. Its player
resumes at the incoming cue plus the full rendered duration. The worker
measures both contributions after limiting and can reject a loop for loss
of pulse, a weak part, poor harmonic fit, excessive peaks or too little
audible overlap. The player compares each successful render with its
current choice. Jump to mix locks the selected version.

The diagram uses blue for the outgoing part and red for the incoming part.
Both **Loop remix** and **Stem interlude** report the arranged span in
`interludeFrom` and `interludeTo`. The latter borrows the next upper drums
to play under the current lead before the bass changes. For a loop,
`loopBeats` counts the arranged beats, `cycleBeats` counts the source beats
and `loopExtension` measures additional rendered seconds. Use
`overlapSeconds` and `lockedRun` to check audible time together.

## Local ratings

The feedback card accepts independent one-to-five scores for timing,
energy, vocals and stem blend. Clicking the selected star clears that
factor. An unrated factor has no entry in the local `factors` map.
The optional overall score remains the input to pair preferences.
The app keeps the latest scores per profile and ordered track pair.

## Phrasing and wordplay

For a conventional handoff the worker can also compare three variations.
Each needs actual separated parts. All three preserve the underlying bass
change and independent lead timing. Each competes on the limited stereo mix
using the same meters as the base arrangement, plus local checks for audible
change, cancellation, pitch conflict, bass loss and excessive level.

* A vocal reply fits one complete incoming phrase between two outgoing lines.
  The incoming singer then takes over normally. The phrase can come from the
  same place on the grid or a later cue advanced by whole beats. The mixer
  checks silent edges and rejects tempo changes that move the phrase off beat.
  To verify the next lead, it can inspect the selected incoming recording and
  its isolated vocal for up to three extra seconds already analyzed by the
  separator. Playback length stays unchanged. The inserted phrase must fit
  entirely inside the original beat grid. With `measureTiming` enabled,
  `replySecondsAfterGate` reports how much aligned audio was available after
  the vocal cue, `replyGaps` counts suitable rests and `replyCheck` gives the
  screening result. Only `mixMethod` identifies the selected mix.

  A sustained outgoing voice follows the backing release for 1.6 beats
  (440 to 850 ms) where space permits. Held voices at the same cue use one
  equal-power curve. Breaths, fresh attacks and dry edges bound that
  exchange. The kick and bass keep their own timing. The optional timing
  report includes `leadRise20ms` and `leadFall20ms`, the largest incoming
  rise and outgoing fall over 20 ms with measurable voice. The latter
  accompanies `exitFadeSeconds` and `exitLevelAtCue` on isolated beat-locked
  mixes. Both gains include deck balance before limiting. `cueChangeDb`
  compares stereo level in 50 ms windows on either side of the incoming cue.
* A hook tease previews two or four beats of the incoming backing, then
  returns to the outgoing groove for the same number of beats. The preview
  leaves out the estimated vocals, drums and bass.
* A drum tease uses the same timing to preview a rhythm with distinct accents.
  It filters out the kit's sub and leaves the existing bassline in charge.

Cached synchronized lines can identify a distinctive repeated word or a
simple English question and possible answer. Both measured boundaries must
fall within 180 ms of their source timestamps. The app passes at most six
numeric hints to the worker. A hint can break a close tie. It cannot authorize
a vocal cut, force a transition or change the queue. A reply without a lyric
match is labeled by its sound alone. These rules do not infer lyrical meaning.

The diagram reports the underlying method in `baseMethod`. The insert spans
`replyFrom` to `replyTo` and starts at `replySource` on the aligned incoming
deck. All three times use the render clock. `lyricLink` is 0 for no match,
1 for a shared word and 2 for a question and answer pattern.

## DJ references

* [DJ Trayze at Beat Refinery](https://news.djcity.com/how-to-incorporate-word-play-into-live-mixes/) demonstrates joining recordings through related words and phrases.
* [DJ Lawrence at Crossfader](https://wearecrossfader.co.uk/blog/12-high-energy-dj-transitions/) demonstrates vocal wordplay and previewing an incoming melody.
* [Crossfader’s mixing guide](https://blog.wearecrossfader.co.uk/blog/learn-to-dj-the-complete-beginners-guide/) demonstrates introducing high hats ahead of the full track.
* Phil Morse explains phrase timing and exchanging basslines in [Rock the Dancefloor!, chapter on five transitions](https://www.digitaldjtips.com/app/uploads/delightful-downloads/2017/07/Rock-The-Dancefloor-by-Phil-Morse.pdf#page=144).
* [Beyond Beatmatching](https://mixedinkey.com/book/control-the-energy-level-of-your-dj-sets/) discusses programming a set around energy.
* [Crossfader’s EDM guide](https://wearecrossfader.co.uk/blog/how-to-mix-edm/) shows how to time a drop swap.
* [Digital DJ Tips on stems](https://www.digitaldjtips.com/reviews/stems-traktor-2-9-kontrol-s8-d2-f1/) describes moving the beat and melody at separate points.
* The [automated drum and bass DJ study](https://link.springer.com/article/10.1186/s13636-018-0134-8) distinguishes high and low energy sections when selecting cue points.

The thresholds, window lengths and candidate scores are Limusic design choices.

## Checks

```powershell
meson test -C build/desktop limusic_wordplay limusic_reply limusic_variation
.\build\venv\Scripts\python.exe -B experiments\mix\check_drops.py --worker build\Limusic\limusic-mix-preview.exe
.\build\venv\Scripts\python.exe -B experiments\mix\check_house.py --worker build\Limusic\limusic-mix-preview.exe
.\build\venv\Scripts\python.exe -B experiments\mix\check_overlap.py --worker build\Limusic\limusic-mix-preview.exe
.\build\venv\Scripts\python.exe -B experiments\mix\check_methods.py --worker build\Limusic\limusic-mix-preview.exe --stems build\LocalStems
.\build\venv\Scripts\python.exe -B experiments\mix\check_phrases.py
.\build\venv\Scripts\python.exe -B experiments\mix\check_stems.py --worker build\Limusic\limusic-mix-preview.exe --stems build\LocalStems
```

These checks exercise synthetic test signals and timing envelopes. A detected
gap measures estimated vocal activity. A singer may resume after a pause.

For a local playback check set `LIMUSIC_LOOP_CHECK_FOLDER` to a folder
containing a known compatible pair ordered by filename. Run the
`playlistDjLoopPlayback` case of `orchard_playback_recovery_tests` with
the worker and separator installed. Set `LIMUSIC_LOOP_CHECK_BEATS=32` to
wait for at least eight bars. The test mutes its own output and waits for
natural selection before jumping to the transition. It checks playback
progress, the incoming position, continued playback and feedback metadata.
