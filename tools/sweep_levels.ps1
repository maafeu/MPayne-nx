# MPayne-nx: every level of the game on the PC test build, one after another, through the game's developer menu
# (Preview Levels). For each part and level index: a script from tools/scripts/make_dev_level.py, one run of
# tools/run_pc.ps1, then a summary row (the level the game loaded, errors, the game's own time a frame in play, the
# longest frame after the load) and the run's last shot. A part ends at the first index that loads no level (the cursor
# reached Back). The developer file is put in the PC's save folder for the sweep and renamed .off after.
#   powershell -ExecutionPolicy Bypass -File tools\sweep_levels.ps1 [-Parts 0,1,2,3,4,5] [-MaxLevels 16]
param(
    [string]$Parts = '0,1,2,3,4,5',
    [int]$MaxLevels = 16,
    [string]$Out = "$PSScriptRoot\..\build\sweep"
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
New-Item -ItemType Directory -Force $Out, "$Out\scripts", "$Out\shots" | Out-Null
$out = (Resolve-Path $Out).Path
$exeDir = Join-Path $root 'build\mp-pc'
$save = Join-Path $exeDir 'hdd\E\TDATA\54540003'
$dev = Join-Path $save 'EnableDeveloperMode.txt'
if (Test-Path "$dev.off") { Rename-Item "$dev.off" 'EnableDeveloperMode.txt' }
elseif (-not (Test-Path $dev)) { New-Item -ItemType File $dev | Out-Null }
$names = @('Intro', 'Ia', 'Ib', 'II', 'IIIa', 'IIIb')
$csv = Join-Path $out 'sweep.csv'
if (-not (Test-Path $csv)) { 'part,index,level,alive,errors,warnings,play_windows,game_avg_max,game_longest,frame_longest,fps_min,shot,log' | Set-Content $csv -Encoding ascii }
$swap = [regex]'\[\s*([0-9.]+)\].*Swap \d+: ([0-9.]+) fps, longest (\d+) ms.*longest game (\d+)\); game ([0-9.]+) '
try {
    foreach ($part in ($Parts -split ',' | ForEach-Object { [int]$_ })) {
        for ($lv = 0; $lv -lt $MaxLevels; $lv++) {
            $scr = Join-Path $out "scripts\p$part`_l$lv.txt"
            $endLine = python "$root\tools\scripts\make_dev_level.py" $part $lv $scr
            $end = [double](($endLine -split ' ')[-1])
            $runStart = Get-Date
            $r = powershell -ExecutionPolicy Bypass -File "$root\tools\run_pc.ps1" -Seconds ([int]$end + 8) -Script $scr -Tail 0 2>&1 | Out-String
            $logName = if ($r -match 'log = (mp_\d+\.log)') { $Matches[1] } else { '' }
            $alive = $r -match 'alive at the end = True'
            $lines = if ($logName) { Get-Content (Join-Path $exeDir "logs\$logName") } else { @() }
            $level = ''; $t0 = -1
            foreach ($l in $lines) {
                if ($l -match '\[\s*([0-9.]+)\].*file-access replay of ([\w\-]+)\.max not started' -and $Matches[2] -ne 'sharedDB') {
                    $level = $Matches[2]; $t0 = [double]$Matches[1]
                }
            }
            $err = @($lines | Where-Object { $_ -match '\[error\]' }).Count
            $warn = @($lines | Where-Object { $_ -match '\[warn' }).Count
            $win = 0; $gmax = 0.0; $glong = 0; $flong = 0; $fmin = 999.0
            if ($t0 -ge 0) {
                foreach ($l in $lines) {
                    $m = $swap.Match($l)
                    if (-not $m.Success) { continue }
                    $t = [double]$m.Groups[1].Value
                    if ($t -lt $t0 + 8) { continue }  # the load and its first frames
                    $win++
                    $fps = [double]$m.Groups[2].Value; $fl = [int]$m.Groups[3].Value
                    $gl = [int]$m.Groups[4].Value; $g = [double]$m.Groups[5].Value
                    if ($g -gt $gmax) { $gmax = $g }; if ($gl -gt $glong) { $glong = $gl }
                    if ($fl -gt $flong) { $flong = $fl }; if ($fps -lt $fmin) { $fmin = $fps }
                }
            }
            $shot = ''
            $new = @(Get-ChildItem (Join-Path $exeDir 'shots\*.bmp') -ErrorAction SilentlyContinue | Sort-Object LastWriteTime |
                     Where-Object { $_.LastWriteTime -gt $runStart })
            if ($new.Count) {
                $shot = "p$part`_l$lv.bmp"
                Copy-Item $new[-1].FullName (Join-Path $out "shots\$shot") -Force
            }
            if ($fmin -eq 999.0) { $fmin = 0 }
            "$($names[$part]),$lv,$level,$alive,$err,$warn,$win,$gmax,$glong,$flong,$fmin,$shot,$logName" | Add-Content $csv -Encoding ascii
            "part $($names[$part]) index $lv -> '$level' alive=$alive errors=$err play windows=$win game max $gmax ms, longest game $glong ms, fps min $fmin"
            if (-not $level) { break }  # past the part's last level: Back
        }
    }
} finally {
    if (Test-Path $dev) { Rename-Item $dev 'EnableDeveloperMode.txt.off' }
}
