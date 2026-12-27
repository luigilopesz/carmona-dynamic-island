# The bench's one command, through build_bench.cmd (see bench.cpp). It takes the bench's lock, builds the driver and the
# measured island from a source folder, and only when the PC has been left alone for 10 minutes and nothing is in full
# screen it closes the owner's island, measures, and starts it again, also when the bench fails or is stopped.
param(
    [ValidatePattern('^[\w.+-]+$')][string]$Name = 'current',   # the variant's name in build\numbers.csv
    [string]$Source,       # a folder with build.cmd, src and assets; none: the one this file is in
    [string]$Exe,          # measure this bench_island.exe as it is; island.exe beside it gives the size
    [string]$Commit,       # what stands in the table for it; none: asked of git
    [int]$Runs = 5,
    [int]$Seconds = 60,    # of each state; less only to try the bench itself
    [string]$Driver = 'bench.cpp',   # dwm.cpp: what dwm.exe holds, step by step, instead of the four states
    [switch]$Account       # build the island with account.cpp in it: every state also leaves an account; nothing in numbers.csv
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$work = "$root\build\bench\$Name"
$mine = 'C:\projects\carmona-dynamic-island\build\island.exe'   # the owner's: the only one this may close
if ($Exe) { $Exe = (Resolve-Path $Exe).Path }
$Source = if ($Source) { (Resolve-Path $Source).Path } else { $root }

Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Pc {
  [StructLayout(LayoutKind.Sequential)] public struct Last { public uint size; public uint time; }
  [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref Last l);
  [DllImport("kernel32.dll")] public static extern uint GetTickCount();
  [DllImport("shell32.dll")] public static extern int SHQueryUserNotificationState(out int s);
  [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);
  public static uint Idle() { var l = new Last(); l.size = 8; GetLastInputInfo(ref l); return unchecked(GetTickCount() - l.time) / 1000; }
  public static int State() { int s; SHQueryUserNotificationState(out s); return s; }
}
'@
function Assert-Alone {
    $idle = [Pc]::Idle(); $state = [Pc]::State()
    if ($idle -lt 600 -or ($state -ne 5 -and $state -ne 6)) {
        "not now: the PC was last used $idle s ago (600 are needed), notification state $state (5 = nothing in full screen)"
        exit 2
    }
}

# build.cmd itself builds a copy of the source folder. With -Measured the copy's main is bench.cpp, and five literals
# are changed, so that the island follows the made-up player and reaches nothing of the owner's or outside this PC.
function Build-Copy([string]$to, [switch]$Measured) {
    if (Test-Path $to) { Remove-Item -Recurse -Force $to }
    New-Item -ItemType Directory -Force $to | Out-Null
    Copy-Item "$Source\build.cmd" $to
    Copy-Item -Recurse "$Source\src", "$Source\assets" $to
    if ($Measured) {
        Copy-Item "$PSScriptRoot\bench.cpp" "$to\src\bench.cpp"
        $main = "#define BENCH_ISLAND`r`n#include `"bench.cpp`"`r`n"
        if ($Account) {
            Copy-Item "$PSScriptRoot\account.cpp" "$to\src\account.cpp"
            $main = "#define BENCH_ACCOUNT`r`n$main#include `"account.cpp`"`r`n"
            $script = [IO.File]::ReadAllText("$to\build.cmd")
            [IO.File]::WriteAllText("$to\build.cmd", $script.Replace('/link ', '/link /MAP /OPT:REF /OPT:ICF '))
        }
        [IO.File]::WriteAllText("$to\src\main.cpp", $main)
        $swaps = @(
            @('L"Spotify.exe"', 'L"BenchPl.exe"'),                                   # App makes all its parts only for this player
            @('L"https://lrclib.net"', 'L"http://127.0.0.1:48917"'),                 # no request leaves the PC
            @('L"5319275A.WhatsAppDesktop"', 'L"0000000A.NoSuchProgram00"'),         # no message of the owner's is counted
            @('make_unique<Shots>(news)', 'make_unique<Shots>(news, folder / L"shots")', 'shots.h'),   # not the owner's screenshots
            @('L"WhatsApp.Root.exe"', 'L"NoSuchProgram00.exe"', 'calls.h'))     # no call of the owner's is seen or touched
        foreach ($swap in $swaps) {
            $found = 0
            foreach ($file in Get-ChildItem "$to\src" -File) {
                $text = [IO.File]::ReadAllText($file.FullName)
                if ($text.Contains($swap[0])) { [IO.File]::WriteAllText($file.FullName, $text.Replace($swap[0], $swap[1])); $found++ }
            }
            # a source from before the screenshots or the calls, which the third names, has nothing to swap for them
            if (-not $found -and (-not $swap[2] -or (Test-Path "$to\src\$($swap[2])"))) {
                throw "bench.ps1: $($swap[0]) is nowhere in $Source\src: the swap must be brought up to date"
            }
        }
    }
    $log = & "$to\build.cmd"
    if ($LASTEXITCODE) { $log | Out-Host; throw "the build in $to failed" }
    "$to\build\island.exe"
}

$lock = New-Object Threading.Mutex($false, 'Local\CarmonaIslandBenchLock')
try { if (-not $lock.WaitOne(0)) { 'another bench is running: waiting for it'; [void]$lock.WaitOne() } }
catch [Threading.AbandonedMutexException] { }   # its holder died: the lock is ours
$code = 1
try {
    Assert-Alone   # before the long build as well as after it
    New-Item -ItemType Directory -Force $work | Out-Null
    & "$PSScriptRoot\build_bench.cmd" --driver $work $Driver
    if ($LASTEXITCODE) { throw 'the driver did not build' }
    if ($Exe) {
        $measured = $Exe
        $shipped = Join-Path (Split-Path $Exe) 'island.exe'
        if (-not (Test-Path $shipped)) { $shipped = $Exe }
        if (-not $Commit) { $Commit = 'exe' }
    } else {
        Copy-Item (Build-Copy "$work\shipped") "$work\island.exe" -Force            # as it ships: its size
        Copy-Item (Build-Copy "$work\stage" -Measured) "$work\bench_island.exe" -Force
        $measured = "$work\bench_island.exe"
        $shipped = "$work\island.exe"
        if (-not $Commit) {
            $Commit = 'unknown'
            if (Test-Path "$Source\.git") {
                $Commit = git -C $Source rev-parse --short HEAD
                if (git -C $Source status --porcelain -- build.cmd src assets) { $Commit += '+changes' }
            }
        }
    }
    # the driver runs from the exe's folder, so that its player and scratch homes are there
    if ((Split-Path $measured) -ne $work) { Copy-Item "$work\bench.exe" (Split-Path $measured) -Force }
    $csv = "$root\build\numbers.csv"
    if ($Account) { $csv = "$work\numbers.csv"; Remove-Item "$work\account-*.txt" -ErrorAction SilentlyContinue }
    Assert-Alone
    $owner = @(Get-Process island -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $mine })
    try {
        if ($owner) {
            $owner | Stop-Process -Confirm:$false
            $owner | Wait-Process -Timeout 5
            "the owner's island is closed"
        }
        [void][Pc]::SetThreadExecutionState([uint32]2147483651)   # the display stays on until the end
        & (Join-Path (Split-Path $measured) 'bench.exe') $measured $shipped $Name $Commit $csv $Runs $Seconds
        $code = $LASTEXITCODE
        if ($Account) { node "$PSScriptRoot\account.js" $work "$work\stage\build\island.map" }
    } finally {
        [void][Pc]::SetThreadExecutionState([uint32]2147483648)
        if ($owner -and -not (Get-Process island -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $mine })) {
            Start-Process explorer.exe -ArgumentList "`"$mine`""
            Start-Sleep -Seconds 3
            if (Get-Process island -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $mine }) { "the owner's island is running again" }
            else { "WARNING: the owner's island did not start again: $mine" }
        }
    }
} finally {
    $lock.ReleaseMutex()
}
exit $code
