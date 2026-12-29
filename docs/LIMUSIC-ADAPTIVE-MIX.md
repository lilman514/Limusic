# Song transitions in Limusic

Open **Settings → Playback → Transitions**. The same **Song transitions** choices appear during first-run setup.

| Choice | What you hear |
| --- | --- |
| Off | Each song plays without an overlap. **Gapless playback** can still preload the next track. |
| Fixed | A fade of 1 to 12 seconds, set by **Crossfade length**. |
| Smart fade | Limusic fits the timing and length to each pair. **Natural** keeps changes small. **Balanced** gives the mixer more room. |
| Auto Mix | Limusic looks for a shared pulse and can blend individual parts of the recordings when the optional stem model is available. |

**Mix intensity** adjusts how far Smart fade and Auto Mix can take the blend. A high value allows longer blends and stronger bass changes. It does not guarantee a specific length.

## Play a playlist in order

Turn on **Auto Mix** in the queue, then play a playlist in its usual order. Limusic prepares a transition between the current song and the next one. Moving another song to the front changes the pair. Select **Reorder** to arrange upcoming songs for smoother transitions. For discovery, [start a live session](LIMUSIC-DJ-SESSIONS.md).

## Preview the next transition

1. Open **Up next**. A time with **~** is an estimate. **Mix at** marks a prepared blend and **Fade at** marks a timed fade.
2. In the visualizer, blue represents the current song and red the next one. The waveforms show the estimated contribution of each song. Separate lanes can show drums, bass, accompaniment and vocals changing at different times.
3. Check the **s together** value. A 12-second transition can include just a few seconds of audible overlap. A long transition can include several separate stretches of both songs playing together.
4. Select **Jump to mix** to keep the current plan and listen from four seconds before the start. Otherwise Limusic can compare more arrangements until eight seconds before the chosen start.
5. When the pair control is available, click **Auto** to cycle through **Short fade**, **Full ending** and the automatic plan. The choice applies to this pair.

The **Mix visualizer** setting controls the illustration independently of playback. After an Auto Mix transition, rate the whole blend or individual factors from one to five stars. Ratings stay on this device.

## Requirements and limits

The Windows player uses the bundled Limusic mixer and FFmpeg. AI separation requires the [optional local stem package](../experiments/mix/STEMS.md#local-windows-setup). The player can use simpler blends without it. Stem estimates can contain traces of other parts.

Play on this computer and choose a streaming quality below MAX for Auto Mix. Apple Music songs do not support Auto Mix. An unavailable stream, a very short clip, spoken content or consecutive album tracks can leave a song to play through. See [Crossfade and gapless playback](app/crossfade.md) for controls and [how Limusic chooses a mix](dj-mixing.md) for technical details.
