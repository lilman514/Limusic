[CmdletBinding()]
param([Parameter(Mandatory)][string]$Player)

$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $Player -PathType Leaf)) {
    throw 'The player executable is missing. Check Windows Security > Protection history before rebuilding.'
}

if (!(Get-Command Get-MpComputerStatus -ErrorAction SilentlyContinue) -or
    !(Get-MpComputerStatus).AntivirusEnabled) {
    Write-Warning 'Microsoft Defender Antivirus is unavailable. Verify the Windows build with the active security provider.'
    return
}

$scanner = Join-Path $env:ProgramData 'Microsoft\Windows Defender\Platform\CurrentVersion\MpCmdRun.exe'
if (!(Test-Path -LiteralPath $scanner -PathType Leaf)) {
    $scanner = Join-Path $env:ProgramFiles 'Windows Defender\MpCmdRun.exe'
}
$path = (Resolve-Path -LiteralPath $Player).Path
Write-Host 'Checking the Windows player with Microsoft Defender...'
& $scanner -Scan -ScanType 3 -File $path

# A successful remediation can return zero even when the file was quarantined.
if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $path -PathType Leaf)) {
    throw 'Player verification failed. Check Windows Security > Protection history. Packaging stopped.'
}
