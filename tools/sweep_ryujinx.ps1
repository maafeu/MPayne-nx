# MPayne-nx: chosen levels on the Switch build in Ryujinx, one emulator run each (tools/run_ryujinx.ps1, which refuses to
# start while any Ryujinx runs or memory is short, stops only its own process and puts the SD's toml back), through
# the game's developer menu with tools/scripts/make_dev_level.py's Ryujinx timing. For each: the level the game loaded,
# errors and warnings, how many frame lines followed the load (the game kept running; their rates are emulator times
# and never compared), and the run's last capture. tools/emu_draws.py reads the renderer's load from the same runs. The emulator SD's developer file is renamed .txt for the sweep and back to .off after.
#   powershell -ExecutionPolicy Bypass -File tools\sweep_ryujinx.ps1 -Levels "2:4,4:8" [-Out build\sweep_emu]
param(
    [string]$Levels = '2:4',
    [string]$Out = "$PSScriptRoot\..\build\sweep_emu",
    [string]$Ryujinx = "$PSScriptRoot\..\..\..\Ryujinx"
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
New-Item -ItemType Directory -Force $Out, "$Out\scripts", "$Out\shots" | Out-Null
$out = (Resolve-Path $Out).Path
$save = Join-Path (Resolve-Path $Ryujinx).Path 'MP\sdcard\switch\MPayne-nx\hdd\E\TDATA\54540003'
$dev = Join-Path $save 'EnableDeveloperMode.txt'
if (Test-Path "$dev.off") { Rename-Item "$dev.off" 'EnableDeveloperMode.txt' }
elseif (-not (Test-Path $dev)) { New-Item -ItemType File $dev | Out-Null }
$csv = Join-Path $out 'sweep_emu.csv'
if (-not (Test-Path $csv)) { 'part,index,level,errors,warnings,frame_lines_after_load,shot,run' | Set-Content $csv -Encoding ascii }
$swap = [regex]'\[\s*([0-9.]+)\].*Swap \d+: ([0-9.]+) fps'
try {
    foreach ($pl in ($Levels -split ',')) {
        $part, $lv = $pl -split ':' | ForEach-Object { [int]$_ }
        $name = "emu_p$part`_l$lv"
        $scr = Join-Path $out "scripts\$name.txt"
        $endLine = python "$root\tools\scripts\make_dev_level.py" $part $lv $scr --switch
        $end = [double](($endLine -split ' ')[-1])
        $r = powershell -ExecutionPolicy Bypass -File "$root\tools\run_ryujinx.ps1" -Seconds ([int]$end + 15) -Name $name -Script $scr 2>&1 | Out-String
        if ($r -match 'not starting') { "stopped: $($r.Trim())"; break }
        $runDir = Join-Path $root "build\emu_runs\$name"
        $log = Get-ChildItem (Join-Path $runDir 'logs') -Filter 'mp_*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
        $lines = if ($log) { Get-Content $log.FullName } else { @() }
        $level = ''; $t0 = -1
        foreach ($l in $lines) {
            if ($l -match '\[\s*([0-9.]+)\].*file-access replay of ([\w\-]+)\.max not started' -and $Matches[2] -ne 'sharedDB') {
                $level = $Matches[2]; $t0 = [double]$Matches[1]
            }
        }
        $err = @($lines | Where-Object { $_ -match '\[error\]' }).Count
        $warn = @($lines | Where-Object { $_ -match '\[warn' }).Count
        # frame lines after the level's load: the game ran there (their rates are emulator times, never compared)
        $win = @($lines | Where-Object { $m = $swap.Match($_); $m.Success -and [double]$m.Groups[1].Value -gt $t0 -and $t0 -ge 0 }).Count
        $shot = ''
        # the renderer's captures: NNNN.bmp the frame (as the PC's shots), NNNN_screen.bmp the screen it was shown on
        $last = Get-ChildItem $runDir -Filter '*.bmp' -Recurse -ErrorAction SilentlyContinue | Where-Object { $_.Name -notmatch '_screen' } |
                Sort-Object Name | Select-Object -Last 1
        if (-not $last) { $last = Get-ChildItem $runDir -Filter 'shot*.png' -Recurse -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1 }
        if ($last) { $shot = "$name$($last.Extension)"; Copy-Item $last.FullName (Join-Path $out "shots\$shot") -Force }
        "$part,$lv,$level,$err,$warn,$win,$shot,$name" | Add-Content $csv -Encoding ascii
        "part $part level $lv -> '$level' errors=$err warnings=$warn frame lines after the load=$win shot $shot"
    }
} finally {
    if (Test-Path $dev) { Rename-Item $dev 'EnableDeveloperMode.txt.off' }
}
