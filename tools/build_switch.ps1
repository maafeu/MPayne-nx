# MPayne-nx: builds the Switch NRO in devkitPro's msys2 login shell with a small, known environment (tools/build_switch_dk.sh
# -> ferramentas/build_switch.sh). The Windows PATH is left out so no Windows ninja or cmake is picked up.
#   powershell -ExecutionPolicy Bypass -File tools\build_switch.ps1 [-Name mp-dk] [-Renderer dk] [-Jobs 8] [-Target t]
#                                                                    [-Extra "-DX=Y"] [-Log build\switch.log]
param(
    [string]$Name = 'mp-dk',
    [string]$Renderer = 'dk',
    [int]$Jobs = 8,
    [string]$Target = '',
    [string]$Extra = '',
    [string]$Log = ''
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
if (-not $Log) { $Log = Join-Path $root "build\$Name.log" }
$rootPosix = '/' + $root.Substring(0, 1).ToLower() + $root.Substring(2).Replace('\', '/')
$envs = @{
    SYSTEMROOT = $env:SYSTEMROOT; WINDIR = $env:WINDIR; TMP = $env:TMP; TEMP = $env:TEMP; USERPROFILE = $env:USERPROFILE
    USERNAME = $env:USERNAME; HOME = $env:USERPROFILE; PATH = "$env:SYSTEMROOT\system32;$env:SYSTEMROOT"
    MSYSTEM = 'MSYS'; CHERE_INVOKING = '1'; BUILD_NAME = $Name; RENDERER = $Renderer; JOBS = "$Jobs"
    TARGET = $Target; EXTRA = $Extra
}
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = 'C:\devkitPro\msys2\usr\bin\bash.exe'
$psi.Arguments = "-l -c `"'$rootPosix/tools/build_switch_dk.sh' > '$($Log.Replace('\','/'))' 2>&1`""
$psi.UseShellExecute = $false
$psi.EnvironmentVariables.Clear()
foreach ($k in $envs.Keys) { if ($envs[$k] -ne $null) { $psi.EnvironmentVariables[$k] = $envs[$k] } }
$p = [System.Diagnostics.Process]::Start($psi)
$p.WaitForExit()
"build exit $($p.ExitCode), log $Log"
Get-Content $Log -Tail 6
