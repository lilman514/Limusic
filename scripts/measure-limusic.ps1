# Sample only the local desktop player. No track names or account data are read.
[CmdletBinding()]
param([ValidateRange(1,3600)][int]$Seconds = 20)

$ErrorActionPreference = 'Stop'
$path = Join-Path (Split-Path $PSScriptRoot) 'build\Limusic\Limusic.exe'
$players = @(Get-Process -Name Limusic -ErrorAction SilentlyContinue | Where-Object Path -eq $path)
if ($players.Count -ne 1) { throw "Expected one running copy of $path" }
$player = $players[0]
$cpu = $player.TotalProcessorTime.TotalMilliseconds
$clock = [Diagnostics.Stopwatch]::StartNew()
$samples = for ($i = 0; $i -lt $Seconds; $i++) {
    Start-Sleep -Seconds 1
    $player.Refresh()
    if ($player.HasExited) { throw 'Limusic closed during sampling.' }
    [pscustomobject]@{
        WorkingSet = $player.WorkingSet64 / 1MB
        Private = $player.PrivateMemorySize64 / 1MB
    }
}
$cpuRate = ($player.TotalProcessorTime.TotalMilliseconds - $cpu) / $clock.Elapsed.TotalSeconds
$resident = $samples | Measure-Object -Property WorkingSet -Average -Maximum
$privateBytes = $samples | Measure-Object -Property Private -Average -Maximum
[pscustomobject]@{
    Seconds = [math]::Round($clock.Elapsed.TotalSeconds, 1)
    CpuMsPerSecond = [math]::Round($cpuRate, 1)
    AverageWorkingSetMiB = [math]::Round($resident.Average, 1)
    PeakSampledWorkingSetMiB = [math]::Round($resident.Maximum, 1)
    AveragePrivateMiB = [math]::Round($privateBytes.Average, 1)
    PeakSampledPrivateMiB = [math]::Round($privateBytes.Maximum, 1)
}
