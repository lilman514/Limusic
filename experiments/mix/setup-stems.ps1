# SPDX-License-Identifier: AGPL-3.0-or-later
# Use an empty package directory next to a staged player, or a dedicated external directory.
param(
    [Parameter(Mandatory=$true)][string]$Destination,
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
& $exe -m pip --disable-pip-version-check install --no-cache-dir --only-binary=:all: `
    --index-url https://pypi.org/simple --extra-index-url https://download.pytorch.org/whl/cpu `
    torch==2.8.0+cpu torchaudio==2.8.0+cpu numpy==2.2.6 openunmix==1.3.0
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
