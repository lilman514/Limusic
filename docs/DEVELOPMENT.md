# Windows development

Use a recursive checkout of the tagged source, with the tools listed in the [README](../README.md). Setup initializes the submodules and installs project tools, Qt, a Visual C++ import library and FFmpeg under `build` and `.qt`.

```powershell
.\scripts\build-limusic.ps1 -Setup -Test
.\scripts\test-limusic-launcher.ps1
```

Omit `-Setup` on later runs. Use `-NoPackage` while the staged app is open or `-Jobs 4` to limit parallel compilation. Close the running player from the tray before replacing its files. See [Windows updates and packaging](LIMUSIC-LAUNCHER.md) for release instructions.

| Area | Files |
|---|---|
| Interface | `app/qml`, `meson/qml/meson.build`, `meson/qml_files.qrc` |
| Playback | `app/src/playback`, `crates/orchard-core-ffi` |
| Transition analysis and rendering | `experiments/mix` |
| Content providers | `providers`, `app/src/providers` |
| Built-in Windows updates | `app/src/update/windows_*`, `app/qml/StartupUpdate.qml` |
| Single-file Windows installer and Start shortcut | `launcher` |

The optional Discord module requires a separately obtained Discord Social SDK under `vendor/discord_social_sdk`. Configure Meson with `-Ddiscord_sdk=true` and build the `orchard-discord.dll` target if you have the SDK and appropriate rights. The default package omits it.
