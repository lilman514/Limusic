# Limusic on Windows

## Live video resize follow-up

The follow-up used the 1080p YouTube Music stream of Lil Peep's *Awful Things (feat. Lil Tracy)* on the same PC. The test player used the normal provider, decoder, audio clock and video controls with its output volume at zero. It requested window sizes from 960 × 610 to 1430 × 825 on a 16 ms timer, alternating steady playback and 6.4 seconds of continuous resizing. The test kept video active even if another window covered it. This measures programmatic resize responsiveness. A physical mouse drag and monitor scanout can differ.

| Median of four resize passes per setting | Default presentation | Video resize adjustment |
|---|---:|---:|
| 95th percentile gap between resize callbacks | 33.1 ms | 17.8 ms |
| Resize requests handled per second | 51.5 | 62.2 |
| 95th percentile gap between decoded frames | 42.9 ms | 43.0 ms |
| 95th percentile gap between Qt swap notifications | 17.3 ms | 16.3 ms |
| CPU time per second during drag | 408 ms | 391 ms |

The controls included a build without the adjustment and the final build with it disabled. The four adjusted runs had 95th-percentile resize intervals of 18.0, 17.6, 17.1 and 37.2 ms. One interval reached 83 ms. The stream reported no stalls and kept its roughly 24 fps cadence. The largest repeatable delay was in scheduling window updates. The experiment points to display synchronization as a contributor, though it does not explain every long gap.

On the pinned Windows Qt 6.12.0 Direct3D 11 build, Limusic requests immediate presentation only while the video is ready and the swap chain has changed size in the last 75 ms. It restores the interval after each frame and leaves swap chain flags alone. This uses a [Qt implementation detail](https://github.com/qt/qtbase/blob/v6.12.0/src/gui/rhi/qrhid3d11.cpp) and is guarded by the compile-time and runtime Qt versions. Recheck the integration on any Qt update. Set `LIMUSIC_DISABLE_VIDEO_RESIZE_PACING=1` before launching to compare with default presentation.

## Initial local test pattern

The largest measured improvement came during continuous video resizing. In this local test, median CPU time fell by **38%** and committed private memory fell by **172 MiB** at the end of the drag. Resident memory fell by about **5 MiB**. The runs do not establish a consistent frame rate improvement.

| Median across four runs per build | Original | Updated renderer |
|---|---:|---:|
| Signed-out working set | 127 MiB | 119 MiB |
| Steady video CPU time per second | 129 ms | 95 ms |
| Steady video working set | 209 MiB | 212 MiB |
| Resize CPU time per second | 423 ms | 261 ms |
| Resize working set | 220 MiB | 214 MiB |
| Resize private bytes | 579 MiB | 407 MiB |
| Decoded frames during resize | 183 | 183 |
| 95th percentile interval between swap notifications during resize | 19.6 ms | 24.6 ms |
| Longest interval per run, median | 49.4 ms | 38.7 ms |

One fully occupied CPU core uses 1,000 ms per second. Working set counts resident pages, including shared pages. Private bytes measure committed private memory and can include graphics allocations. The memory readings are end-of-phase snapshots. They cannot establish peak use or a leak.

### How the comparison was made

Windows 11, Intel Core i9-12900K, RTX 3080, Qt 6.12 release build. An isolated local harness alternated the original renderer at `4f20406c` and the updated theater renderer. It loaded the app's QML, an empty home view and a silent 854 × 480 H.264 test pattern at 30 fps. After warm-up it measured 3.2 seconds of steady playback, 6.1 seconds of repeated resizes between 960 × 610 and 1290 × 752, then 2.1 seconds at rest. A 16 ms timer requested window changes. Process CPU came from GetProcessTimes and memory from GetProcessMemoryInfo.

The harness kept video active for comparison and bypassed sign-in, online resolution, soundtrack sync and network services. The measurements cover the theater changes before final PiP and playback refinements. Background load and window coverage varied during the runs. Qt swap callbacks include UI repaints and event delivery delay. Their intervals should not be read as video frame times. The higher overall 95th percentile warrants further profiling. In the subset reporting an active window at the initial check, that interval was about 25 ms for both builds.

## Changes and checks

- **Starting a track.** A video soundtrack could arrive before the song and inherit a false pause. Playback now keeps the requested state across the switch and disregards stale resolutions. A click can reuse an already prepared next song. Opening Watch starts the current song, while expanding a paused mini player preserves pause. Tests use a real Qt decoder and scripted stream delivery in both orders, including intentional pauses.
- **Resizing.** The covered home view keeps its size until the theater recedes. The video uses one scale for both axes, filling the window by cropping around the center of the detected image. Animated resizing temporarily bypasses FSR, then restores it after 150 ms at rest when appropriate. Extreme crops skip the oversized FSR layer. Dark scenes, titles and bars embedded in a changing edit can still affect bar detection.
- **Picture-in-picture.** The rounded player shares the main window and video decoder. Drag it to any corner. Minimize to hide the picture and keep audio playing. Restoring resynchronizes the picture. Local checks included rendering the rounded player, transferring a paused frame, minimizing and restoring, and inspecting wide and tall video edges.
- **Idle work.** Audio feed and meter timers stop when playback stops. The local API publishes only with an authenticated subscriber. Video drift checks run during active playback. Full-frame detection ends repeated frame readbacks, and identical timestamped frames are skipped. The preload path avoids repeated decoder resets early in a track.
- **Memory.** The home scene loads on sign-in. The theater queue loads when opened. The covered page stays in memory to preserve navigation and scroll position. Steady playback working set was essentially unchanged.

## Narrow video borders

At 0:27 of Lady Gaga’s “Just Dance” in 1080p, the source had 40 black columns on each side. At a 2498 × 1083 playback size, the rendered strip measured 52 pixels per side with the 3% cutoff and zero with the 0.4% cutoff. The detector samples at 384 pixels wide and leaves half a sample inside each detected edge to avoid a dark fringe. The player keeps the source proportions.

## PiP during a glide

The video URL has its own notification so moving the player cannot reassign the source and stop Qt’s decoder. To check this, play “Just Dance” at 1080p and drag the mini player between opposite corners three times. Monitor both the decoder frame and the rendered picture during release. In a 1400 × 860 window, sampling about every 40 ms gave 17 black images with invalid frames out of 90 samples with the shared notification and zero out of 90 with the separate notification.

## Now Playing artwork

The Windows check used the actual player bar with local artwork and a silent track. It sampled animation progress and cover geometry on the UI thread after frame swaps. Across three round trips from a 1998 × 866 window to a 2752 × 1152 fullscreen view, the largest step between samples fell from 35.4% to 5.6% on entry and from 9.0% to 3.5% on exit. The cover requested one resolution throughout each flight, down from up to 18. These samples describe the motion of the cover, not monitor frame times or network latency.

To repeat the visual check, open the player from the artwork, close with Escape or the back arrow and check that the circle returns to the same screen location. Repeat with the windowed player option, from fullscreen and with a reversal partway through opening. The first opening can still incur window and shader setup time.

## Repeat on a real library

With the packaged app running, sample a steady state from PowerShell in the project root.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts\measure-limusic.ps1 -Seconds 30
```

Compare the same playlist, video quality, monitor, window size and foreground state. Measure paused, playing audio, watching a video, resizing, and minimized separately. The script reads process counters only. It excludes child processes and dedicated GPU memory.

For further work, capture Windows presentation timing during a real edge drag, compare long sessions with a populated library, and measure click-to-first-audio on repeatable network conditions. The existing `ORCHARD_PLAYBACK_TIMING` diagnostic separates resolver time from timeline progress. No live service startup time is inferred from the local fixtures.
