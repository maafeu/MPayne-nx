#!/usr/bin/env bash
# MPayne-nx: the Switch NRO with the deko3d renderer, through the kit's ferramentas/build_switch.sh in devkitPro's msys2
# (make; no ninja there). Run from PowerShell with tools/build_switch.ps1, which starts this in devkitPro's login shell.
#   BUILD_NAME (mp-dk), RENDERER (dk), JOBS (8), TARGET, EXTRA (more cmake options) may be set by the caller.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export DEVKITPRO=/opt/devkitpro
export BUILD_DIR="$ROOT/build/${BUILD_NAME:-mp-dk}"
PY=/c/Users/$USERNAME/AppData/Local/Python/pythoncore-3.15-64/python.exe
[ -x "$PY" ] || PY="$(ls /c/Users/*/AppData/Local/Python/pythoncore-*/python.exe 2>/dev/null | head -1)"
export CMAKE_EXTRA="-DPORT_RENDERER=${RENDERER:-dk} -DPYTHON_EXECUTABLE=$PY ${EXTRA:-}"
export JOBS="${JOBS:-8}"
cd "$ROOT"
./ferramentas/build_switch.sh exemplos/mp
