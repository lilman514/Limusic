# Limusic Launcher

Build the Windows x64 launcher from PowerShell. It uses the .NET Framework and embeds the Limusic logo and interface in one executable.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build-limusic-launcher.ps1
```

Open `build/launcher/LimusicLauncher.exe` to check for updates and start the player. The small launcher built without a version needs a public release on first run. The bundled launcher below can install offline. Subsequent runs offer **Skip update** during the check and download. Use **Open installed version** if GitHub is unavailable. The launcher verifies the GitHub asset checksum, extracts the package into a staging folder, and activates it by moving the complete folder into `%LOCALAPPDATA%\Limusic\Launcher\versions`. Version folders are retained. Limusic uses its existing settings and library.

## Prepare release files

With the Windows build tools from the [README](../README.md), stage and archive the app locally.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build-limusic.ps1 -ReleaseArchive build/release/Limusic-Windows-x64.zip
```

Build a self-contained launcher using that archive and the numeric version of your release tag.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build-limusic-launcher.ps1 -ReleaseVersion 1.1.3
```

The bundled EXE verifies its embedded ZIP and uses it if GitHub is unavailable or has no newer public release. It never downgrades a newer installation.

The launcher reads the latest full release from [Limusic Releases](https://github.com/lilman514/Limusic/releases). Use increasing tags in the form `limusic-v1.1.3`. Attach `LimusicLauncher.exe` and `Limusic-Windows-x64.zip` to the same release. The launcher uses the tag to compare versions and requires the SHA-256 digest GitHub reports for the ZIP asset. The package must contain `Limusic.exe` and its deployed dependencies at the archive root.

## Verify a published release

Run the integration check with a launcher built without a bundled ZIP so it must reach the public feed. It installs into a unique test directory, checks the version and compares both player binaries with the local build. The test leaves the real installation and playback untouched.

```powershell
.\scripts\build-limusic-launcher.ps1 -Output build\OnlineLauncher.exe
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $compiler /nologo /platform:x64 /out:build\PublishedRelease.exe launcher\tests\PublishedRelease.cs
.\build\PublishedRelease.exe build\OnlineLauncher.exe 1.1.3 build\release-check online build\desktop
```
