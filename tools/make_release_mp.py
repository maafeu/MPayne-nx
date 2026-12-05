#!/usr/bin/env python3
"""Write the web installer's release/manifest.json for MPayne-nx (an original Xbox port; the template's make_release.py is
for Xbox 360 XEX ports and does not apply).

usage: make_release_mp.py VERSION XBE TOML OUT_DIR [--nro NRO]

Copies the settings file (and the NRO when given: private releases only, it holds the game's recompiled code) into
OUT_DIR and writes OUT_DIR/manifest.json with their SHA-256 and the disc's default.xbe hash, which the page checks.
Without --nro the manifest has no nro_sha256 and the page asks the player for their own build.
"""
import hashlib
import json
import os
import shutil
import sys


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def main():
    a = sys.argv[1:]
    nro = None
    if '--nro' in a:
        i = a.index('--nro')
        nro = a[i + 1]
        del a[i:i + 2]
    version, xbe, toml, out = a
    os.makedirs(out, exist_ok=True)
    shutil.copyfile(toml, os.path.join(out, 'MPayne-nx.toml'))
    build = {
        'edition': 'Xbox disc (NTSC-U, TT-003)',
        'exe_sha256': sha(xbe),
        'nro': 'MPayne-nx.nro',
        'files': [{'path': 'MPayne-nx.toml', 'source': 'MPayne-nx.toml', 'sha256': sha(os.path.join(out, 'MPayne-nx.toml'))}],
    }
    if nro:
        shutil.copyfile(nro, os.path.join(out, 'MPayne-nx.nro'))
        build['nro_sha256'] = sha(os.path.join(out, 'MPayne-nx.nro'))
    manifest = {'version': version, 'builds': [build]}
    if not nro:
        manifest['note'] = ("No NRO in this release: the page takes the player's own build of MPayne-nx.nro "
                            "(it holds the game's recompiled code).")
    with open(os.path.join(out, 'manifest.json'), 'w', newline='\n') as f:
        json.dump(manifest, f, indent=2)
        f.write('\n')
    print(json.dumps(manifest, indent=2))


if __name__ == '__main__':
    main()
