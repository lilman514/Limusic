# Windows updates and packaging

## Install or upgrade

Download [Limusic.exe](https://github.com/lilman514/Limusic/releases/latest/download/Limusic.exe) and run it from Downloads. It includes the Windows x64 player, so it can install offline. After setup, open **Limusic** from Start. The shortcut opens the player directly.

If you're on 1.1.x or earlier, choose **Quit Limusic** from the tray first. Run the new download once and replace any taskbar or desktop shortcuts to the old launcher. Limusic keeps your settings and library.

For the [portable ZIP](https://github.com/lilman514/Limusic/releases/latest/download/Limusic-Windows-x64.zip), extract all files into a new folder and open `Limusic.exe` there. This player also checks for updates. The downloaded EXE is the installer, so keep it outside the extracted player folder.

## Built-in updates

Starting with 1.2.0, the Windows player checks the latest stable [GitHub release](https://github.com/lilman514/Limusic/releases/latest) at startup. When a newer version is available, Limusic downloads the ZIP, verifies its size and SHA-256 digest, checks the package and opens the new player.

- Choose **Skip update** or press **Esc** to open your current version. If GitHub is unavailable or the download fails verification, the installed player still opens.
- In **Settings → General → Updates**, turn off **Update on startup** to check manually. **Check for updates** downloads a new version while you listen. Choose **Restart** when ready, or use it on the next launch.
- Reopening a player running in the tray resumes the same session. Choose **Quit Limusic** in the tray to fully exit.

Both install methods put updates in `%LOCALAPPDATA%\Limusic\Launcher\versions`. Limusic keeps earlier versions and leaves extracted ZIP files in place. A shortcut to a 1.2.0 or later player opens the newest valid installed version even offline. Disabling startup checks does not undo an installed update.

## Prepare release files

Follow the [Windows development setup](DEVELOPMENT.md). Use the numeric version in `meson.build` for the bundled EXE and tag. From the repository root, run the following commands in PowerShell.

```powershell
.\scripts\build-limusic.ps1 -Test -ReleaseArchive build\release\Limusic-Windows-x64.zip
.\scripts\build-limusic-launcher.ps1 -ReleaseVersion 1.2.0 -Output build\release\Limusic.exe
.\scripts\test-limusic-launcher.ps1
```

Publish both files from `build\release` on the same stable release, using an increasing tag such as `limusic-v1.2.0`. Keep the filenames exact. The EXE embeds the ZIP for first use. The in-app updater and compatible older launchers download `Limusic-Windows-x64.zip` and require GitHub's SHA-256 digest. The archive must contain the matching `Limusic.exe`, mix worker and dependencies at its root.

## Verify a published release

This test uses an unbundled executable to fetch the public ZIP. It installs into an isolated test directory and compares the player and mix worker against the local build without starting playback.

```powershell
.\scripts\build-limusic-launcher.ps1 -Output build\OnlineLauncher.exe
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $compiler /nologo /platform:x64 /out:build\PublishedRelease.exe launcher\tests\PublishedRelease.cs
.\build\PublishedRelease.exe build\OnlineLauncher.exe 1.2.0 build\release-check online build\desktop
```
