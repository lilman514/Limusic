---
title: Crossfade and gapless playback
summary: Choose a fixed crossfade, Smart fade or Auto Mix, preview the next transition and control gapless playback.
group: Sound
icon: audio-lines
keywords:
  - crossfade
  - auto mix
  - smart fade
  - beat matching
  - mix songs
  - gapless
  - transition length
  - fade between songs
  - stem exchange
platforms:
  - desktop
order: 90
---

# Crossfade and gapless playback

## Turn crossfade on or off

Open **Settings → Playback → Transitions**. Under **Song transitions**, choose how one song leads into the next. You can also choose a mode during setup.

- **Off** plays songs without overlap.
- **Fixed** uses the same crossfade length between tracks.
- **Smart fade** analyzes each pair on your computer and adjusts the timing and length of the blend.
- **Auto Mix** looks for beatmatches, stem exchanges and remixes while keeping your queue in order.

## Change the fixed crossfade length

Select **Fixed** and drag **Crossfade length** from 1 to 12 seconds. The default is 6 seconds. A shorter crossfade keeps more of each ending clear.

## Adjust Smart fade

Choose **Natural** under **Mix style** to keep blends short and close to the original tempo. Choose **Balanced** to give Limusic more room to adjust each blend. **Mix intensity** is available for Smart fade and Auto Mix. Higher values allow longer blends and stronger bass handoffs.

## Turn on Auto Mix

Choose **Auto Mix** under **Song transitions** or use the **Auto Mix** switch in the queue. Play a playlist as usual. Limusic checks the current song and the next song while you listen. For example, the next beat can come in under the current vocal, with bass and other parts changing later. The exact method depends on the recordings and available tools. Isolated AI stems require the optional local separation package.

To change the order as well, use [Mix order](queue.md#sort-the-queue-with-mix-order). To discover songs as you listen, [start an Auto Mix session](queue.md#start-an-auto-mix-session).

## Check the next transition on Windows

Open **Up next**. The time refers to the song playing now.

- **Mix ~3:27** is an estimate while the player checks the next transition.
- **Mix at 3:14** means the player has a blend ready. It can keep looking for a better fit.
- **Fade at 3:27** marks a timed crossfade.
- **Mixing** means the transition is playing.

Choose **Jump to mix** when available to keep the current plan and seek to four seconds before it starts. For a single pair outside a live search, the **Auto** button can cycle through **Short fade**, **Full ending** and automatic timing.

### Read the mix visualizer

Blue represents the song playing now. Red represents the next song. The waveforms show how much each track contributes. On a stem exchange, each lane shows when a part such as drums, bass or vocals changes hands. Dimmed parts contribute less. **Seconds together** estimates how long both tracks are audible. The total transition can be longer.

Turn off **Mix visualizer** in the Transitions settings to hide the illustration while keeping the mix playing.

## Why the Auto Mix button is disabled

Play a supported song on this computer. Auto Mix is unavailable for Apple Music tracks, remote playback and MAX streaming quality. Choose another [streaming quality](streaming-quality.md) if needed. The Windows player needs its Limusic mixer and FFmpeg beside the app. During an Auto Mix session, end the session to change the regular transition mode.

## Why some songs play through

A pair needs a playable next track. Repeating one song, spoken or live recordings and consecutive tracks from an album can keep their natural endings. A pair that cannot support a longer transition may use a short fade in an ordinary queue. A live session can continue searching for another match.

## Turn on gapless playback

Use **Gapless playback** in **Settings → Playback → Transitions** to preload the next song. Choose **Off** under **Song transitions** if you want consecutive songs to meet without an overlap. Gapless playback is off by default.
