<#
Moves one folder under D:\Programming to the same path on another drive and leaves a junction behind, so every
path that names D: keeps working (task 221).

    powershell -ExecutionPolicy Bypass -File move-to-drive.ps1 -Name UnrealEngineSource -Copy
    powershell -ExecutionPolicy Bypass -File move-to-drive.ps1 -Name UnrealEngineSource -Swap

-Copy copies everything, and can run for hours while work goes on; run it again and it only copies what changed.
-Swap makes a last pass with /MIR, so the copy matches exactly, then renames the original to <Name>.on-D-old and
puts a junction in its place. Nothing may be running from the folder, or have its working directory in it: a Claude
session started in the project counts, so the project's swap is run with every session closed, from outside it.

Nothing is deleted from D:. The .on-D-old folder is removed by hand, after a week of normal use.
#>
param(
    [Parameter(Mandatory = $true)][string]$Name,
    [string]$From = 'D:\Programming',
    [string]$To = 'H:\Programming',
    [switch]$Copy,
    [switch]$Swap
)

$ErrorActionPreference = 'Stop'
$source = Join-Path $From $Name
$target = Join-Path $To $Name
$old = "$source.on-D-old"
$logs = Join-Path $To '_move-logs'
New-Item -ItemType Directory -Force $logs | Out-Null

function Invoke-Copy([string]$mode, [string]$log) {
    # /XJ: never follow a junction, so a moved folder's own junction cannot loop. /SL: copy symbolic links as links.
    # Exit codes under 8 mean it copied; 8 and up mean some files failed.
    & robocopy $source $target $mode /COPY:DAT /DCOPY:DAT /SL /XJ /R:2 /W:2 /MT:16 /NP /NFL /NDL "/LOG:$log"
    $code = $LASTEXITCODE
    Get-Content $log -Tail 14
    if ($code -ge 8) { throw "robocopy failed with exit code $code; see $log" }
    "robocopy exit code $code (under 8 is success)"
}

if ((Get-Item $source -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw "$source is already a junction; it has been moved."
}

if ($Copy) {
    New-Item -ItemType Directory -Force $target | Out-Null
    Invoke-Copy '/E' (Join-Path $logs "$Name-copy-$(Get-Date -Format yyyyMMdd-HHmmss).log")
}

if ($Swap) {
    if (-not (Test-Path $target)) { throw "$target does not exist; run -Copy first." }
    if (Test-Path $old) { throw "$old already exists; look at it before going on." }
    $running = Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($source + '\', 'OrdinalIgnoreCase') }
    if ($running) {
        $running | ForEach-Object { "running from it: $($_.ProcessId) $($_.ExecutablePath)" }
        throw "Close these first."
    }
    Invoke-Copy '/MIR' (Join-Path $logs "$Name-final-$(Get-Date -Format yyyyMMdd-HHmmss).log")
    # Fails, and changes nothing, if any process has a file open in it or its working directory there.
    Rename-Item $source $old
    New-Item -ItemType Junction -Path $source -Target $target | Out-Null
    $link = Get-Item $source -Force
    "junction: $source -> $($link.Target)"
    $sample = Get-ChildItem $source -Force | Select-Object -First 3 | ForEach-Object { $_.Name }
    "reads through it: $($sample -join ', ')"
    "original kept at $old"
}
