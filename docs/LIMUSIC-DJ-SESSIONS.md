# Auto Mix sessions in Limusic

## Start a live set

1. Sign in to YouTube Music on this computer. Right-click a song and choose **Start Auto Mix session** to preview matches with that song first. From a playlist, choose **Auto Mix session** and then **Find songs**.
2. Use **Filters** to narrow the results by up to three genres. Leave them empty to start with the sound of your selection. **Include YouTube Music suggestions** lets the player look beyond your starting selection and likes.
3. Review the opening and remove unwanted songs. **Suggestions** lists candidates for later checks. Choose **Start Auto Mix session** when an opening match is ready. **Play while searching** starts the first song with an empty queue.
4. Open **Up next** to follow the search. After a transition, choose one to five stars for **Overall**, **Timing**, **Energy**, **Vocals** or **Stem blend**. Click a selected star again to clear that score.
5. Open **Auto Mix live → Playing** and choose **Save on this device** before ending the session. **End session** restores your regular playback settings.

## How the queue grows

An opening marked **Beatmatched** has passed a check against the preceding song. For a playlist the player can choose a suitable opener. For a single-song start it keeps your choice first. Each time the queue grows, the last queued song becomes the starting point for the next search.

The player checks recordings in batches and widens the search after misses. It can use local or cached audio or download songs at your playback quality. This uses data. A live session aims for eight songs ahead. Pausing lets the current check finish and holds the next batch. The queue shows search progress while the player looks for matches.

Playback checks the next pair again. If the recording is unavailable or the transition fails, Limusic can try another song. If two candidates work together but neither fits the current song, they can start as a pair at the natural track boundary. That boundary has no overlap or rating. A narrow selection or unavailable recordings can still leave the queue empty.

Auto Mix stays on during the session. Repeat and shuffle stay off. For a regular playlist, [enable Auto Mix without starting a session](LIMUSIC-ADAPTIVE-MIX.md#play-a-playlist-in-order).

## Save and share

A save captures the played portion, the current song and the visible queue in order. It excludes unused candidates. Choose **Saved sets → Play** for a fixed replay without additional suggestions. Availability and your playback filters still apply. The mixer plans fresh transitions when you replay a set.

Use **Saved sets → Export** to share a `.limix` file. The recipient opens **Saved sets → Import .limix**, reviews the songs, then saves a local copy. The recipient needs access to the songs through YouTube Music. Availability can vary by account and region.

- A file holds 1 to 10,000 songs and at most 4,900,000 bytes. Long display labels can be shortened. Song identifiers, repeats and order are preserved.
- Version 1 stores a set name and ordered rows of YouTube video ID, title, artist and duration in compact UTF-8 JSON. Anyone with the file can read these details.
- Audio, cover art, streaming links, account information, listening measurements and ratings stay out of the file.
- Saved sets are local to the signed-in profile. Generating, saving and importing sets do not create a YouTube playlist or change likes. Normal playback history settings still apply.

## How Limusic chooses a match

With suggestions on, Limusic can combine song radio, related tracks and searches for similar edits. It uses the starting selection and likes to guide the search. Titles and artist credits can help distinguish a remix from the genre of its source. These hints can be incomplete.

The queue worker measures the opening and ending of each available recording. It can use a repeated melodic pattern when percussion is unclear. For a live match, it looks for at least eight synchronized beats, a start at least six seconds before the end and a handoff at least three seconds before the end. It also checks whether the incoming song can lead to another match. [How Limusic chooses a mix](dj-mixing.md) explains the difference between ordering and preparing the actual audio.

## Comparing mixes

The queue shows blue for the current song and red for the next. A **Music trade** or **Drum trade** previews the next part, returns to the current one and finally switches over. **Vocal mashup** shows which singer is over the other instrumental and any pitch change. [DJ techniques and listening notes](dj-set-craft.md) explains the different approaches and their sources.

The current plan stays ready while the worker checks alternatives in the background. **Jump to mix** commits to the current choice. Otherwise the player locks it eight seconds before the selected mix starts. With **Auto Mix** on, completed transitions in a regular playlist can also be rated from one to five stars. Ratings stay local.

## Listening checks

The debug log records separate steps. **Auto Mix scan** reports how many recordings were measured and how many directional links were found. **Early beatmatches** counts links added to the queue. Neither confirms playback.

Look for **Playback: transition started** followed by **Playback: transition finished**. Compare the selected plan's **overlap** and **sustained** values with the total transition duration. A seek beyond the cue or a missing stream can interrupt a planned mix.

For a local comparison, run `experiments/mix/check_library.py` with a folder of authorized recordings, `--worker` pointing to the packaged Limusic mix worker and `--report` pointing to a new JSON file. The report contains timing and level measurements by index. It omits song names and audio. The optional `--order` argument accepts a test log from `djSessionLibraryCheck` run with `LIMUSIC_DJ_CHECK_FOLDER` set to the same directory. Add `--strict` for a verified subset. Set `LIMUSIC_DJ_SEED_INDEX` to choose the starting file and `LIMUSIC_DJ_GROW_CHECK=1` to exercise the live batch size.

Try the same pair twice at the same volume. Listen for an empty beat, competing bass, clipped words and changes in loudness after the blend. Compare a steady dance pair, a quiet intro, a vocal pickup and a large tempo change. A steady test pulse checks timing but cannot judge how a real mix feels.

The design draws on [Vande Veire and De Bie's study of drum-and-bass transitions](https://link.springer.com/article/10.1186/s13636-018-0134-8), [Zehren and colleagues' work on cue points](https://arxiv.org/abs/2007.08411) and [Crossfader's examples of phrasing and bass swaps](https://wearecrossfader.co.uk/blog/3-ways-to-mix-house-music/). The weights and thresholds are Limusic experiments. Listening comparisons across genres are still needed.
