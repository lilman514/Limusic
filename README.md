<img src="app/qml/assets/limusic.png" width="80" alt="Limusic">

# Limusic

A Windows music player with automatic transitions, animated artwork and local queues. Limusic is an independent fork of [Orchard](https://github.com/SFG5453/Orchard) by [lilman514](https://github.com/lilman514).

[**Download Limusic.exe for Windows x64**](https://github.com/lilman514/Limusic/releases/latest/download/Limusic.exe) · [Portable ZIP](https://github.com/lilman514/Limusic/releases/latest/download/Limusic-Windows-x64.zip) · [Release notes](https://github.com/lilman514/Limusic/releases/latest)

Run **Limusic.exe** once, then open **Limusic** from Start. The player automatically checks GitHub for updates when it starts. Choose **Skip update** to use your installed version, which also opens if GitHub is unavailable. Manage updates in **Settings → General → Updates**.

**Upgrading from 1.1.x or earlier?** Quit Limusic from the tray and run the new download once. Replace shortcuts to the old launcher with the Limusic app. [How built-in updates work](docs/LIMUSIC-LAUNCHER.md)

## Auto Mix

![Auto Mix queue showing a stem exchange](docs/screenshots/auto-mix.png)

- Turn on **Auto Mix** in the queue to plan transitions while music plays. The sparkle in the player shows its status.
- [See how Auto Mix chooses a handoff](docs/AUTO-MIX.md), including how it checks the bass after an extended remix.
- Keep your playlist in order, or choose **Reorder** to arrange upcoming songs for smoother transitions. Start an Auto Mix session from a song or a playlist to find more music as you listen. With the [local stem model](experiments/mix/STEMS.md), generated sessions queue a song only after its stem mix is ready. Playback can stop if no match is ready in time.
- Open the mix visualizer to see the current track in blue and the next in red. Hide it without changing playback. Rate a transition after you hear it.
- Give a stem exchange or loop remix one or two stars overall to skip that family of mixes for those two songs in that order. Ratings stay on this device.
- Choose **Smart fade**, a **Fixed** crossfade or **Off** in Playback settings if you prefer simpler transitions.
- With animated art enabled, the player bar, queue and full player share one continuous loop, even when you expand or collapse the cover. The Limusic logo, background, cover glow, synced lyrics and player controls follow its colors. The progress bar, volume slider and active buttons stay in sync even with the immersive background off.

## Optional local AI stems

The base player can mix tracks without a model. To separate vocals, drums, bass and accompaniment, follow the [local AI setup instructions](experiments/mix/STEMS.md). The optional Python environment and UMX-HQ weights take several GB. Separation runs on your computer. Playback and recommendations use online music services.

## Build from source

See [development](docs/DEVELOPMENT.md) and [Windows packaging](docs/LIMUSIC-LAUNCHER.md#prepare-release-files). The Windows build requires Git, 64-bit Python 3.11, Node.js and npm, Rust for MSVC, Visual Studio 2022 with x64 C++ tools, Windows SDK, WebView2 and the x64 Visual C++ runtime.

```powershell
.\scripts\build-limusic.ps1 -Setup -Test
.\build\Limusic\Limusic.exe
```

## Credits and license

Thank you to **SFG545, Julian-FF2000 and the [Orchard contributors](https://github.com/SFG5453/Orchard/graphs/contributors)** for the original desktop player, interface, provider integration and audio pipeline. This fork is independent of the upstream project and its maintainers.

Limusic uses the open-source desktop code from [Orchard cb002cfe](https://github.com/SFG5453/Orchard/commit/cb002cfe54939ad16679f54cc0d164257f5091ec). Playback integration also uses the AGPL versions from [Orchard 51e0b944](https://github.com/SFG5453/Orchard/commit/51e0b944108d0b14abe543e026b85dfd30416973). The Limusic transition worker lives in [experiments/mix](experiments/mix). Orchard’s separately licensed Adaptive Mix engine and its models are excluded.

**Modified by lilman514, December 29, 2026.** Limusic changes the Windows identity, startup and update flow, video and playback controls, onboarding, appearance, queue, mix planning, rendering, local sets and feedback. This project is available under the [GNU AGPL version 3 or later](LICENSE). Third-party components keep their own licenses. See [notices and component sources](THIRD_PARTY_NOTICES.md).
