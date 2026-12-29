---
title: Manage the queue
summary: Open the queue, add songs, reorder, remove, clear, show played songs, turn Autoplay on or off, and use Auto Mix.
group: Basics
icon: list-music
keywords:
  - queue
  - up next
  - play next
  - add to queue
  - reorder queue
  - clear queue
  - auto mix
  - mix order
  - saved sets
  - limix
  - autoplay
  - continuous
  - queue style
  - history
platforms:
  - desktop
order: 30
---

# Manage the queue

The queue is the list of songs that play after the current song. The queue panel shows it and lets you change it.

## Open the queue panel

Select the **Queue** button in the player bar. Select it again to close the panel. In the fullscreen player, the queue button shows or hides the **Up next** list.

The panel header shows the number of songs and their total length, for example "12 songs · 45 min". The current song sits at the top and is labeled NOW PLAYING, PAUSED, or MIXING. The songs after it sit under **UP NEXT**.

## Show played songs in the queue

Scroll up from **Up next** to see played songs. Limusic adds older songs as you scroll and the scrollbar adjusts to the longer list. Up to 50 played songs are available. Choose **Continuous** in Settings under Playback to include the current song in the list and show the full history immediately.

Click a played song to go back to it. The songs between it and the current song return to the front of the queue. Played songs cannot be dragged or removed.

## Play an artist’s top songs

Choose **Play all** beside **Top Songs** on an artist page. The number shows how many songs are available. For YouTube Music, Limusic orders the artist’s Top Songs by reported play count. Ties and songs with no readable count keep the service’s order, with uncounted songs at the end. Selecting a song in the preview starts the list at that song.

## Add a song to the queue

1. Right-click a song (or press the Menu key on a focused card).
2. Select **Add to queue** to put the song at the end, or **Play next** to put it right after the current song.

The song menu is also available from the **More** button in the fullscreen player and the "More options" button on search results.

## Start a mix from a song

1. Right-click a song.
2. Select **Start mix**.

The queue is replaced with that song followed by similar songs from YouTube Music. For an Apple Music song, the similar songs come from the song's Apple Music station instead, and no YouTube Music sign-in is needed. This works with Autoplay off. It needs a connection, and a YouTube Music sign-in for YouTube Music songs.

## Play a song from the queue

Click the song in the queue panel.

## Reorder the queue

Hover over the queue to reveal the dotted grips. Drag a grip to move its song. The preview shows its new position. Hold it near the top or bottom to scroll, or press Escape to cancel. With the grip focused, use **Alt+Up** and **Alt+Down**.

Moving a song to the front, choosing **Play next**, selecting **Reorder** or restoring the original order updates the next transition. Check the [mix time](crossfade.md#check-the-next-transition-on-windows) in the queue. While two songs are already mixing, **Play next** puts your pick immediately after the incoming song.

## Remove one song from the queue

Select the **X** button on the song's row in the queue panel.

## Clear the queue

Select **Clear** at the top of the queue panel. Clear removes every upcoming song. The current song keeps playing, and Autoplay does not refill the queue while that song plays. The Clear button is disabled when the queue is empty.

## Turn Autoplay on or off in the queue panel

Use the **Autoplay** switch at the bottom of the queue panel. Its caption reads "Keep the music going". While Limusic looks for songs, the caption reads "Finding more music…". If the lookup fails, select **Retry**.

The same setting is in Settings, Playback, Autoplay. Autoplay is on by default. An empty queue with Autoplay on shows "Autoplay will keep things going."

## Sort the queue for Auto Mix

Play a song and add at least two upcoming songs. Select **Reorder** to check up to 50 upcoming songs for compatible transitions. Limusic keeps the current song playing, preserves repeated entries and leaves later songs in place. A successful sort on a supported track turns on [Auto Mix](crossfade.md#turn-on-auto-mix). To keep your playlist order, use **Auto Mix** on its own.

Analysis can use local files or download audio at your playback quality. Songs that cannot be analyzed keep their positions. If there are no suitable transitions, the queue stays in its original order.

## Cancel a queue reorder

Click the progress button to cancel while Limusic checks the mix order. Editing the songs being checked can also stop the sort.

## Restore the original order

Select **Restore order** while the sorted songs are still in sequence. The remaining songs return to their original order. Auto Mix stays on.

## Start an Auto Mix session

1. Sign in to YouTube Music. Right-click a song and choose **Start Auto Mix session** to keep that song first. From a playlist, choose **Auto Mix session** and then **Find songs**.
2. Use **Filters** to narrow the search by up to three genres or change **Include YouTube Music suggestions**. Genres are optional.
3. Review the opening. **Suggestions** shows other candidates the player can check. Only verified matches follow the first song in the opening.
4. Choose **Start Auto Mix session** when a match is ready. **Play while searching** starts with an empty queue. The first song may play to the end while Limusic checks more songs.

The live queue grows as Limusic finds matches for the last song in the queue. These checks can use data. Use **Sessions** or **Auto Mix live** to see the set. Select **End session** to return to your regular settings.

## Save or share a set

Open **Playing** in the session panel. Name the set and select **Save on this device**. This saves the songs played so far, the current song and the upcoming queue in order. Limusic leaves your YouTube Music playlists alone.

Under **Saved sets**, select **Play** to replay that order or **Export** to share a small `.limix` file. The file contains the set name and song details. The recipient needs access to the recordings through YouTube Music. Choose **Import .limix** to review and save a shared set.

## Fix a queue that fails to load

Select **Retry loading queue** when the queue panel shows that button.
