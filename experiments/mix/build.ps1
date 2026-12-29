$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
Set-Location -LiteralPath $root
$env:QTDIR = "$root\.qt\6.12.0\msvc2022_64"
$env:CMAKE_PREFIX_PATH = $env:QTDIR
$env:Path = "$root\build\venv\Scripts;$env:QTDIR\bin;$env:Path"
$out = 'build/mix-preview'
if (!(Test-Path "$out/build.ninja")) {
    meson setup $out experiments/mix --buildtype release
    if ($LASTEXITCODE) {throw 'Configuration failed'}
}
meson compile -C $out
if ($LASTEXITCODE) {throw 'Build failed'}
Copy-Item -LiteralPath 'build/Limusic/ffmpeg.exe',"$env:QTDIR\bin\Qt6Core.dll" -Destination $out
