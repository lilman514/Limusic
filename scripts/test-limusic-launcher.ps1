[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$src = Join-Path $root 'launcher'
$framework = Join-Path $env:WINDIR Microsoft.NET/Framework64/v4.0.30319
$wpf = Join-Path $framework WPF
$temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$id = 'LimusicLauncherTests-' + [Guid]::NewGuid().ToString('N')
$work = [IO.Directory]::CreateDirectory((Join-Path $temp $id)).FullName
try {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $fixture = Join-Path $work 'sample'
    [IO.Directory]::CreateDirectory("$fixture\platforms") | Out-Null
    foreach ($file in 'Limusic.exe', 'Qt6Core.dll', 'platforms\qwindows.dll') {
        [IO.File]::WriteAllText("$fixture\$file", 'Inert test fixture')
    }
    $archive = Join-Path $work 'fixture.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory($fixture, $archive)

    $exe = Join-Path $work 'Limusic.exe'
    & "$PSScriptRoot\build-limusic-launcher.ps1" -Output $exe -Repository LauncherTest/Player `
        -ReleaseVersion 1.9.9 -ReleaseArchive $archive | Out-Null
    $launcher = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes($exe))
    $target = $launcher.GetCustomAttributesData() | Where-Object { $_.AttributeType.Name -eq 'TargetFrameworkAttribute' }
    if ($target.ConstructorArguments[0].Value -ne '.NETFramework,Version=v4.8') {
        throw 'The launcher needs modern TLS defaults.'
    }

    $options = @(
        "/reference:$wpf\PresentationFramework.dll", "/reference:$wpf\PresentationCore.dll",
        "/reference:$wpf\WindowsBase.dll", '/reference:System.Xaml.dll', '/reference:System.Net.Http.dll',
        '/reference:System.Web.Extensions.dll', '/reference:System.IO.Compression.dll',
        '/reference:System.IO.Compression.FileSystem.dll', '/reference:Microsoft.CSharp.dll'
    )
    foreach ($name in 'ReleaseRepository.txt', 'BundledRelease.json', 'Limusic-Windows-x64.zip', 'Launcher.xaml') {
        $inputStream = $launcher.GetManifestResourceStream($name)
        if (!$inputStream) { throw "Missing launcher resource $name" }
        $path = Join-Path $work $name
        $stream = [IO.File]::Create($path)
        try { $inputStream.CopyTo($stream) } finally { $stream.Dispose(); $inputStream.Dispose() }
        $options += "/resource:$path,$name"
    }

    $sources = (Get-ChildItem -LiteralPath $src -Filter '*.cs' -File).FullName
    $runner = Join-Path $work 'LauncherTests.exe'
    & "$framework\csc.exe" /nologo /platform:x64 /main:LimusicLauncher.LauncherTests @options `
        "/out:$runner" @sources "$src\tests\LauncherTests.cs"
    if ($LASTEXITCODE -ne 0) { throw "Test compilation failed ($LASTEXITCODE)" }
    & $runner
    if ($LASTEXITCODE -ne 0) { throw "Launcher tests failed ($LASTEXITCODE)" }
} finally {
    $resolved = (Resolve-Path -LiteralPath $work).ProviderPath
    if ($resolved -eq [IO.Path]::Combine($temp, $id)) {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
