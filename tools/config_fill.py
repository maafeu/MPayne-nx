#!/usr/bin/env python3
"""Add every [symbols] and [data] name of a signature file that a config lacks, as 0 (absent in this image).

The recompiler writes SYM_/HAS_ macros only for the names a config lists, and the runtime refers to all of the
signature set's names; a config written by hand (MPayne-nx's XDK 3911 one) needs the rest listed as 0.

usage: config_fill.py CONFIG.toml SIGNATURES.toml [...]
"""
import re
import sys
import tomllib


def main():
    cfg_path, sig_paths = sys.argv[1], sys.argv[2:]
    text = open(cfg_path, encoding='utf-8').read()
    cfg = tomllib.loads(text)
    have = {'symbols': set(cfg.get('symbols', {})), 'data': set(cfg.get('data', {}))}
    want = {'symbols': set(), 'data': set()}
    for p in sig_paths:
        t = tomllib.loads(open(p, encoding='utf-8').read())
        for k in want:
            want[k] |= set(t.get(k, {}))
    for section in ('symbols', 'data'):
        missing = sorted(want[section] - have[section])
        if not missing:
            continue
        block = '# absent in this image (listed so the runtime\'s SYM_/HAS_ macros exist)\n'
        block += ''.join('%-43s = 0\n' % n for n in missing)
        # insert before the next section header after [section]
        m = re.search(r'^\[%s\]\s*$' % section, text, re.M)
        nxt = re.search(r'^\[(?!%s\])' % section, text[m.end():], re.M)
        at = m.end() + nxt.start() if nxt else len(text)
        text = text[:at].rstrip('\n') + '\n' + block + '\n' + text[at:]
        print('%s: %d added' % (section, len(missing)))
    open(cfg_path, 'w', encoding='utf-8', newline='\n').write(text)


if __name__ == '__main__':
    main()
