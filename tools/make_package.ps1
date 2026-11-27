# MPayne-nx: the console package in ..\out\package (outside the repo: it holds the recompiled game, never published).
#   powershell -ExecutionPolicy Bypass -File tools\make_package.ps1 [-Version 0.1.0] [-Out ..\out\package] [-Build mp-dk-lto]
# sd\switch\MPayne-nx\   the NRO and the shipped settings, for the card
# configs\           MPayne-nx_play.toml (diagnostics off), MPayne-nx_ab.toml (in-run A/B, 30 s halves, the control target),
#                    MPayne-nx_stock.toml (the system's clocks in both modes, 60 with the adaptive cap)
# analysis\          the ELF of this NRO (for console profiles and crash addresses), a source snapshot (git archive of
#                    HEAD, no game files), README.md with the hashes and the commit
# installer\         the web installer page with release\manifest.json (the NRO only in a private release: -WithNro)
# TESTING.md         what to test and how to turn on a console profile
param(
    [string]$Version = '0.1.0',
    [string]$Out = "$PSScriptRoot\..\..\out\package",
    [switch]$WithNro,
    # the commit the NRO in build\mp-dk was built from, when HEAD moved on since (later commits only outside the
    # Switch build: the README says so, with the files they touched)
    [string]$NroCommit = '',
    # MPayne-nx (2026-11-25): the build folder under build\ the NRO and ELF come from (mp-dk-lto: the LTO build)
    [string]$Build = 'mp-dk'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..").Path
New-Item -ItemType Directory -Force $Out | Out-Null
$out = (Resolve-Path $Out).Path
$nro = Join-Path $root "build\$Build\MPayne-nx.nro"
$elf = Join-Path $root "build\$Build\MPayne-nx.elf"
$xbe = Join-Path $root 'exemplos\mp\assets\default.xbe'
foreach ($f in $nro, $elf, $xbe) { if (-not (Test-Path $f)) { throw "missing $f" } }
$dirty = git -C $root status --porcelain
if ($dirty) { Write-Warning "the tree has uncommitted changes: the snapshot is HEAD, the NRO may not be" }
$commit = (git -C $root rev-parse --short HEAD).Trim()
foreach ($d in 'sd\switch\MPayne-nx', 'configs', 'analysis', 'installer') { New-Item -ItemType Directory -Force (Join-Path $out $d) | Out-Null }
Copy-Item $nro (Join-Path $out 'sd\switch\MPayne-nx\MPayne-nx.nro') -Force
Copy-Item (Join-Path $root 'package\MPayne-nx.toml') (Join-Path $out 'sd\switch\MPayne-nx\MPayne-nx.toml') -Force
Copy-Item (Join-Path $root 'package\MPayne-nx_play.toml'), (Join-Path $root 'package\MPayne-nx_ab.toml'),
          (Join-Path $root 'package\MPayne-nx_stock.toml') (Join-Path $out 'configs') -Force
Copy-Item (Join-Path $root 'docs\TESTING.md') $out -Force
Copy-Item $elf (Join-Path $out 'analysis\MPayne-nx.elf') -Force
$snap = Join-Path $out "analysis\MPayne-nx-src-$commit.zip"
git -C $root archive --format=zip -o $snap HEAD
$nroLine = ''
if ($NroCommit) {
    $touched = @(git -C $root diff --name-only "$NroCommit..HEAD")
    $dirs = ($touched | ForEach-Object { ($_ -split '/')[0] } | Sort-Object -Unique) -join ', '
    $nroLine = "- the NRO and the ELF were built from commit $NroCommit; the snapshot's later commits touch only: $dirs`n"
}
$h = @{}
foreach ($f in @('sd\switch\MPayne-nx\MPayne-nx.nro', 'sd\switch\MPayne-nx\MPayne-nx.toml', 'analysis\MPayne-nx.elf')) {
    $h[$f] = (Get-FileHash (Join-Path $out $f) -Algorithm SHA256).Hash.ToLower()
}
@"
# analysis

- NRO ``sd/switch/MPayne-nx/MPayne-nx.nro``: SHA-256 $($h['sd\switch\MPayne-nx\MPayne-nx.nro'])
- ELF ``analysis/MPayne-nx.elf`` (the same build: for ``tools/prof_report.py`` and ``ferramentas/endereco_crash.sh``): SHA-256 $($h['analysis\MPayne-nx.elf'])
  (its debug information keeps the build machine's source paths: for your own analysis, not for publishing; the NRO
  has none)
- settings ``MPayne-nx.toml``: SHA-256 $($h['sd\switch\MPayne-nx\MPayne-nx.toml'])
- source: MPayne-nx commit $commit, ``MPayne-nx-src-$commit.zip`` (``git archive`` of HEAD; no game files, no generated code:
  recompile from your own ``default.xbe`` with ``ferramentas\recompilar.ps1 exemplos\mp``)
$nroLine- package version $Version, made $(Get-Date -Format 'yyyy-MM-dd HH:mm')
"@ | Set-Content (Join-Path $out 'analysis\README.md') -Encoding utf8
# the installer page: the repo's copy, its release manifest (and the NRO only for a private release)
$inst = Join-Path $out 'installer'
robocopy (Join-Path $root 'installer') $inst /E /NFL /NDL /NJH /NJS /NP /XD release | Out-Null
$rel = Join-Path $inst 'release'
$args2 = @("$root\tools\make_release_mp.py", $Version, $xbe, (Join-Path $root 'package\MPayne-nx.toml'), $rel)
if ($WithNro) { $args2 += @('--nro', $nro) }
python @args2 | Out-Null
Get-ChildItem $out -Recurse -File | Select-Object @{n = 'file'; e = { $_.FullName.Substring($out.Length + 1) } }, Length
