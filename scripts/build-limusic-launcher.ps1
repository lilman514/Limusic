[CmdletBinding()]
param(
    [string]$Output,
    [ValidatePattern('\A(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\z')]
    [string]$ReleaseVersion,
    [ValidatePattern('\A[A-Za-z0-9][A-Za-z0-9-]{0,38}/[A-Za-z0-9_-][A-Za-z0-9_.-]{0,99}\z')]
    [string]$Repository = 'lilman514/Limusic',
    [string]$ReleaseArchive
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if ($ReleaseArchive -and !$ReleaseVersion) { throw 'Specify -ReleaseVersion to bundle a release archive.' }
if (!$Output) { $Output = Join-Path $root 'build/launcher/Limusic.exe' }
$src = Join-Path $root launcher
$assets = Join-Path $root app/qml/assets
$framework = Join-Path $env:WINDIR Microsoft.NET/Framework64/v4.0.30319
$wpf = Join-Path $framework WPF
$target = [IO.Path]::GetFullPath($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output))
[IO.Directory]::CreateDirectory((Split-Path $target)) | Out-Null
$refs = @(
    "$wpf/PresentationFramework.dll", "$wpf/PresentationCore.dll", "$wpf/WindowsBase.dll",
    'System.Xaml.dll', 'System.Net.Http.dll', 'System.Web.Extensions.dll',
    'System.IO.Compression.dll', 'System.IO.Compression.FileSystem.dll', 'Microsoft.CSharp.dll'
)
$options = $refs | ForEach-Object { "/reference:$_" }
$sources = (Get-ChildItem -LiteralPath $src -Filter '*.cs' -File).FullName
$pack = Join-Path (Split-Path $target) ([IO.Path]::GetRandomFileName() + '.resources')
$metadata = "$pack.json"
$versionSource = "$pack.cs"
$feed = "$pack.txt"
try {
    [IO.File]::WriteAllText($feed, $Repository, [Text.Encoding]::ASCII)
    $options += "/resource:$feed,ReleaseRepository.txt"
    if ($ReleaseVersion) {
        [void][Version]::Parse($ReleaseVersion)
        [IO.File]::WriteAllText($versionSource,
            "[assembly: System.Reflection.AssemblyFileVersion(`"$ReleaseVersion.0`")]`n" +
            "[assembly: System.Reflection.AssemblyInformationalVersion(`"$ReleaseVersion`")]")
        $sources += $versionSource
        $asset = 'Limusic-Windows-x64.zip'
        if (!$ReleaseArchive) { $ReleaseArchive = Join-Path $root "build/release/$asset" }
        $zip = Get-Item -LiteralPath $ReleaseArchive
        $hash = (Get-FileHash -LiteralPath $zip.FullName -Algorithm SHA256).Hash
        @{
            tag_name = "limusic-v$ReleaseVersion"
            assets = @(@{ name = $asset; size = $zip.Length; digest = "sha256:$hash" })
        } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $metadata -Encoding UTF8
        $options += "/resource:$metadata,BundledRelease.json"
        $options += "/resource:$($zip.FullName),$asset"
    }
    $writer = [Resources.ResourceWriter]::new($pack)
    $fontStreams = @()
    try {
        foreach ($style in 'Regular', 'Medium', 'Bold') {
            $name = "SpaceGrotesk-$style.ttf"
            $stream = [IO.File]::OpenRead("$assets/fonts/$name")
            $fontStreams += $stream
            $writer.AddResource("fonts/$name".ToLowerInvariant(), $stream)
        }
    } finally {
        try { $writer.Close() } finally { $fontStreams | ForEach-Object { $_.Dispose() } }
    }
    $assemblyName = [IO.Path]::GetFileNameWithoutExtension($target)
    & "$framework/csc.exe" /nologo /target:winexe /platform:x64 /optimize+ @options "/out:$target" `
        "/win32icon:$assets/limusic.ico" "/resource:$assets/limusic.png,Limusic.png" `
        "/resource:$src/Launcher.xaml,Launcher.xaml" "/resource:$pack,$assemblyName.g.resources" `
        "/resource:$assets/fonts/SpaceGrotesk-LICENSE.txt,SpaceGrotesk-LICENSE.txt" @sources
    if ($LASTEXITCODE -ne 0) { throw "Launcher compilation failed ($LASTEXITCODE)" }
} finally {
    [IO.File]::Delete($pack)
    [IO.File]::Delete($metadata)
    [IO.File]::Delete($versionSource)
    [IO.File]::Delete($feed)
}
Write-Output $target
