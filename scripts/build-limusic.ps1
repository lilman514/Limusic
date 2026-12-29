# Run with PowerShell from any folder.
[CmdletBinding()]
param(
    [switch]$Setup, [switch]$Test, [switch]$NoPackage,
    [ValidateRange(1,64)][int]$Jobs = 12,
    [string]$ReleaseArchive
)

$ErrorActionPreference = 'Stop'
if ($ReleaseArchive -and $NoPackage) { throw 'Use either -ReleaseArchive or -NoPackage.' }
if ($ReleaseArchive) {
    $ReleaseArchive = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ReleaseArchive)
}
function Invoke-BuildCommand($Program) {
    & $Program @args
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code $LASTEXITCODE" }
}

$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build'
$desktop = Join-Path $build 'desktop'
$python = Join-Path $build 'venv\Scripts\python.exe'
$qt = Join-Path $root '.qt\6.12.0\msvc2022_64'
$ffmpeg = Join-Path $build 'ffmpeg\ffmpeg-9.1-essentials_build'
$libs = Join-Path $build 'msvc-14.52'

function Get-CheckedPackage([string]$Url, [string]$Hash, [string]$File) {
    if (!(Test-Path -LiteralPath $File) -or (Get-FileHash $File).Hash -ne $Hash) {
        Invoke-BuildCommand curl.exe --fail --silent --show-error --location --retry 3 $Url --output $File
        if ((Get-FileHash $File).Hash -ne $Hash) { throw "Unexpected download checksum for $File" }
    }
}

function Initialize-Limusic {
    New-Item -ItemType Directory -Force -Path $build, $libs | Out-Null
    Invoke-BuildCommand git submodule update --init --depth 1
    Invoke-BuildCommand git submodule update --init --recursive --depth 1 third_party/mbedtls third_party/libdatachannel
    Invoke-BuildCommand npm.cmd ci --prefix providers/youtube --no-audit --no-fund
    if (!(Test-Path $python)) { Invoke-BuildCommand python.exe -m venv build/venv }
    Invoke-BuildCommand $python -m pip install meson==1.12.1 ninja 'cmake>=3.24,<4' libclang==18.1.1 'cryptography>=45,<51' 'git+https://github.com/miurahr/aqtinstall@076e1659807d0b362a3ed684d54c2e9c775eb9c7'
    if (!(Test-Path "$qt\bin\qsb.exe") -or !(Test-Path "$qt\bin\qt.conf")) {
        Push-Location $build
        try {
            Invoke-BuildCommand $python -m aqt install-qt windows desktop 6.12.0 win64_msvc2022_64 -m qtmultimedia qtshadertools qtserialport qtwebsockets -O "$root\.qt"
        } finally { Pop-Location }
    }
    if (!(Test-Path "$ffmpeg\bin\ffprobe.exe")) {
        Get-CheckedPackage 'https://www.gyan.dev/ffmpeg/builds/packages/ffmpeg-9.1-essentials_build.zip' 'b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd' "$build\ffmpeg.zip"
        Expand-Archive "$build\ffmpeg.zip" -DestinationPath "$build\ffmpeg" -Force
    }
    # ONNX Runtime references newer STL exports than the VS 2022 import library provides.
    if (!(Test-Path "$libs\msvcprt.lib")) {
        $hash = 'b42af543b1261f0fce5b88fb9fe876c1e3d7579cf768f37cbd676aa571942a07'
        Get-CheckedPackage "https://download.visualstudio.microsoft.com/download/pr/aad09a18-fd5d-45d3-91e5-9fc87e932d9f/$hash/Microsoft.VC.14.52.CRT.x64.Store.base.vsix" $hash "$build\crt.vsix"
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [IO.Compression.ZipFile]::OpenRead("$build\crt.vsix")
        try {
            $entry = $archive.Entries | Where-Object FullName -like '*/lib/x64/msvcprt.lib'
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, "$libs\msvcprt.lib")
        } finally { $archive.Dispose() }
    }
}

$original = Get-ChildItem Env:
Push-Location $root
try {
    # Keep npm's cmd.exe subprocesses below the Windows command length limit.
    $localNode = Join-Path $build 'node-v26.15.1-win-x64'
    if (!(Get-Command npm.cmd -ErrorAction SilentlyContinue) -and (Test-Path "$localNode\npm.cmd")) {
        $env:Path = "$localNode;$env:Path"
    }
    $bins = Get-Command npm.cmd,git.exe,cargo.exe,python.exe | ForEach-Object { Split-Path $_.Source }
    $env:Path = ($bins + @("$env:WINDIR\System32", "$env:WINDIR", "$env:WINDIR\System32\WindowsPowerShell\v1.0")) -join ';'
    if ($Setup) { Initialize-Limusic }
    if (!(Test-Path $python)) { throw 'Run scripts/build-limusic.ps1 -Setup first.' }
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (!$vs) { throw 'MSVC x64 Build Tools and the Windows SDK are required.' }
    Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
    # Meson splits qmake's output at spaces, including spaces inside the Qt prefix.
    if ($qt.Contains(' ')) {
        $qt = (New-Object -ComObject Scripting.FileSystemObject).GetFolder($qt).ShortPath
    }
    $env:QTDIR = $qt
    $env:CMAKE_PREFIX_PATH = $qt
    $env:Path = "$build\venv\Scripts;$qt\bin;$env:Path"
    $env:LIBCLANG_PATH = "$build\venv\Lib\site-packages\clang\native"
    $env:LIMUSIC_FFMPEG_DIR = $ffmpeg
    $env:LIB = "$libs;$env:LIB"
    if (!(Test-Path "$desktop\build.ninja")) {
        Invoke-BuildCommand meson setup build/desktop --buildtype release -Dtests=true "-Dhost_rcc=$qt\bin\rcc.exe" "-Dhost_qsb=$qt\bin\qsb.exe"
    }
    $config = Join-Path $desktop 'meson-private\cmd_line.txt'
    if ((Test-Path $config) -and !((Get-Content $config) -contains "host_rcc = $qt\bin\rcc.exe")) {
        Invoke-BuildCommand meson configure build/desktop "-Dhost_rcc=$qt\bin\rcc.exe" "-Dhost_qsb=$qt\bin\qsb.exe"
    }
    $targets = @('Limusic.exe','orchard-auth-helper.exe','orchard-widevine-host.exe')
    $checks = @('orchard_qml_startup','orchard_startup_settings','orchard_artwork_pause','orchard_instance','orchard_fullscreen_backdrop')
    if ($Test) {
        $targets += @('orchard_qml_startup_test.exe','orchard_startup_settings_tests.exe','orchard_artwork_pause_tests.exe','orchard_instance_tests.exe','orchard_fullscreen_backdrop_tests.exe')
        foreach ($check in 'orchard_audio_pipeline_sink','orchard_letterbox','orchard_music_video_match','orchard_adaptive_mix_output','orchard_dj_set_file') {
            $checks += $check
            $targets += "${check}_tests.exe"
        }
        $targets += 'orchard_playback_recovery_tests.exe'
    }
    Invoke-BuildCommand ninja -C build/desktop -j $Jobs @targets
    if (!$NoPackage) {
        & "$PSScriptRoot\check-windows-player.ps1" -Player "$desktop\Limusic.exe"
    }
    if ($Test) {
        Invoke-BuildCommand meson test -C build/desktop --no-rebuild --print-errorlogs @checks
        Invoke-BuildCommand "$desktop\orchard_playback_recovery_tests.exe" djSessionQueue djSessionFrozen djSessionRatings djSessionPlayback djSessionAdaptivePlayback selectedTrackStarts djPlaylistKeepsPlannedOrder reorderingInvalidatesStalePreload playNextMixesTheNewHead adaptiveMixFollowsPlayNext adaptiveFallbackAfterBestMix migratesMixerPreference previewMixSelection previewMixPlayback previewMixFailure unavailableTracks unavailablePreload unavailableLastRow
        Invoke-BuildCommand $python experiments/mix/check.py --worker "$desktop\limusic-mix-preview.exe"
        $files = (Get-ChildItem providers/youtube/test -Filter '*.test.js').FullName
        Invoke-BuildCommand node.exe --test @files
    }
    if ($ReleaseArchive) {
        Invoke-BuildCommand $python scripts/package-windows-native.py --build-dir $desktop --qt-root $qt --output $ReleaseArchive
    } elseif (!$NoPackage) {
        Invoke-BuildCommand $python scripts/package-windows-native.py --build-dir $desktop --qt-root $qt --local
    }
} finally {
    Pop-Location
    Get-ChildItem Env: | Where-Object Name -notin $original.Name | ForEach-Object { Remove-Item -LiteralPath "Env:$($_.Name)" }
    foreach ($item in $original) { Set-Item -LiteralPath "Env:$($item.Name)" -Value $item.Value }
}
