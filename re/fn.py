#!/usr/bin/env python3
"""Outil d'analyse : python3 fn.py NOM [lignes]  -> version compacte d'une fonction décompilée."""
import re, sys
src = open(__file__.rsplit('/', 1)[0] + '/out/decompiled.c').read()
def fn(name):
    i = src.find('// ===== ' + name + ' @'); j = src.find('\n// ===== ', i + 1); return src[i:j]
if __name__ == '__main__':
    L = fn(sys.argv[1]).split('\n'); n = int(sys.argv[2]) if len(sys.argv) > 2 else 400
    out = [l.rstrip() for l in L if l.strip() and not re.match(r'\s*(undefined\d?|u?int|u?short|byte|char|bool|longlong|ulonglong)\s+\**\w+(\s*\[\w+\])?;', l)]
    print('\n'.join(x[:150] for x in out[:n]))
