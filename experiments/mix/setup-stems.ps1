# SPDX-License-Identifier: AGPL-3.0-or-later
# Use an empty package directory next to a staged player, or a dedicated external directory.
param(
    [Parameter(Mandatory=$true)][string]$Destination,
    [switch]$StemFission,
    [string]$Python = (Join-Path $PSScriptRoot '..\..\build\venv\Scripts\python.exe')
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath($Destination)
if (Test-Path -LiteralPath $root) { throw "Use a new directory for the optional AI package." }
& $Python -c "import sys; assert sys.version_info[:2] == (3, 11) and sys.maxsize > 2**32"
if ($LASTEXITCODE) { throw 'Use Python 3.11 x64' }
& $Python -m venv "$root\env"
if ($LASTEXITCODE) { throw 'Virtual environment creation failed' }
$exe = "$root\env\Scripts\python.exe"
$flavor = if ($StemFission) { 'cu130' } else { 'cpu' }
$version = if ($StemFission) { '2.11.0+cu130' } else { '2.8.0+cpu' }
$packages = @("torch==$version", "torchaudio==$version", 'numpy==2.2.6', 'openunmix==1.3.0')
& $exe -m pip --disable-pip-version-check install --no-cache-dir --only-binary=:all: `
    --index-url https://pypi.org/simple --extra-index-url "https://download.pytorch.org/whl/$flavor" @packages
if ($LASTEXITCODE) { throw 'Package installation failed' }

$models = Join-Path $root 'umxhq'
New-Item -ItemType Directory -Path $models | Out-Null
foreach ($name in 'vocals-b62c91ce','drums-9619578f','bass-8d85a5bd','other-b52fbbf7') {
    $url = "https://zenodo.org/records/3370489/files/$name.pth?download=1"
    & curl.exe --fail --location --proto '=https' --retry 2 --max-time 180 --output "$models\$name.pth" $url
    if ($LASTEXITCODE) { throw "Download failed for $name" }
}
Copy-Item -LiteralPath "$PSScriptRoot\separate.py" -Destination "$root\separate.py"
Copy-Item -LiteralPath "$root\env\Lib\site-packages\openunmix-1.3.0.dist-info\LICENSE" -Destination "$models\LICENSE"
& $exe -I -B "$root\separate.py" --verify
if ($LASTEXITCODE) { throw 'The UMX-HQ weights failed verification.' }
Write-Output "Verified offline UMX-HQ package in $root"

if ($StemFission) {
    $bundle = Join-Path $root 'stem-fission.zip'
    $commit = '68b464ecb92f6d6b60747e52a46279b77e401db5'
    & curl.exe -fsSL --proto '=https' --max-time 120 --output $bundle "https://codeload.github.com/facebookresearch/stem-fission/zip/$commit"
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $bundle).Hash -ne '41060c5819aa4d823958127f5e4199b481ca1b079464b0426414fd2e270dc78a') {
        throw 'Invalid Stem Fission source archive.'
    }
    # The PCM-only helper does not use TorchCodec or any audio file loaders.
    & $exe -m pip --disable-pip-version-check install --no-cache-dir --no-deps $bundle
    if ($LASTEXITCODE) { throw 'Stem Fission installation failed.' }
    & $exe -I -B -c "import torch; assert torch.cuda.is_available() and torch.cuda.is_bf16_supported(including_emulation=False)"
    if ($LASTEXITCODE) { throw 'Use a BF16-compatible GPU with a CUDA 13 driver.' }
    $dir = Join-Path $root 'stem-fission-small'
    New-Item -ItemType Directory -Path $dir | Out-Null
    $revision = '42d524af9997186360cc6a5dcc227c6100ac178a'
    foreach ($part in 'encoder-da2aaa09','separator-967e9642') {
        $name = "stem-fission-v1-Small-$part.pt"
        $url = "https://huggingface.co/facebook/stem-fission/resolve/$revision/$name"
        & curl.exe -fsSL --proto '=https' --max-time 1200 --output "$dir\$name" $url
        if ($LASTEXITCODE) { throw "Download failed for $name" }
    }
    & $exe -I -B "$root\separate.py" --verify-fission
    if ($LASTEXITCODE) { throw 'Stem Fission verification failed.' }
    Write-Output "Verified optional Stem Fission v1-Small package in $root"
}
