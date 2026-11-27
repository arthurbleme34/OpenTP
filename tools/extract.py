#!/usr/bin/env python3
"""Theme Park (DOS) asset extractor - formats TAB/DAT sprites, palettes, raw 320x200 screens."""
import struct, sys, os
from PIL import Image

def load_pal(path):
    d = open(path,'rb').read()[:768]
    return [min(255, b*255//63) for b in d]

def load_tab(path):
    d = open(path,'rb').read()
    return [struct.unpack_from('<IBB', d, i) for i in range(0, len(d)-5, 6)]

def decode_sprite(dat, off, w, h):
    """RLE: 0 = fin de ligne ; n<0 (signé) = sauter -n pixels transparents ; n>0 = n pixels littéraux."""
    px = bytearray(w*h); mask = bytearray(w*h)
    x = y = 0; p = off
    while y < h and p < len(dat):
        b = dat[p]; p += 1
        if b == 0:
            x = 0; y += 1
        elif b >= 128:
            x += 256 - b
        else:
            for _ in range(b):
                if x < w and y < h:
                    px[y*w+x] = dat[p]; mask[y*w+x] = 255
                x += 1; p += 1
    return px, mask

def sprite_sheet(tab, dat, pal, out, cols=24, scale=2):
    entries = load_tab(tab); d = open(dat,'rb').read()
    sprites = [decode_sprite(d, o, w, h) + (w, h) for o, w, h in entries if w and h]
    cw = max(s[2] for s in sprites) + 2; ch = max(s[3] for s in sprites) + 2
    cw = min(cw, 140); ch = min(ch, 140)
    rows = (len(sprites)+cols-1)//cols
    sheet = Image.new('RGB', (cols*cw, rows*ch), (255, 0, 255))
    for i, (px, mask, w, h) in enumerate(sprites):
        im = Image.frombytes('P', (w, h), bytes(px)); im.putpalette(pal)
        sheet.paste(im.convert('RGB'), ((i%cols)*cw, (i//cols)*ch), Image.frombytes('L', (w, h), bytes(mask)))
    sheet = sheet.resize((sheet.width*scale, sheet.height*scale), Image.NEAREST)
    sheet.save(out); return len(sprites)

def raw_screen(dat, pal, out):
    im = Image.frombytes('P', (320, 200), open(dat,'rb').read()[:64000]); im.putpalette(pal)
    im.convert('RGB').resize((640, 400), Image.NEAREST).save(out)

if __name__ == '__main__':
    D, O = sys.argv[1], sys.argv[2]
    pal = load_pal(f'{D}/MPALETTE.DAT')
    for n in ['MSPR', 'MBLK', 'MPANEL', 'HPANEL', 'MFONT', 'MHAND', 'MCUP', 'MREQ', 'MPLAY', 'MAUSPR', 'MRSSPR', 'MSTSPR']:
        try: print(n, sprite_sheet(f'{D}/{n}-0.TAB', f'{D}/{n}-0.DAT', pal, f'{O}/{n}.png'))
        except Exception as e: print(n, 'ERR', e)
    print('MPOINTER', sprite_sheet(f'{D}/MPOINTER.TAB', f'{D}/MPOINTER.DAT', pal, f'{O}/MPOINTER.png'))
    for scr, p in [('MMENU-0','MPALETTE'),('MMENU-1','MPALETTE'),('MGLOBE-0','MGLPAL-0'),('MAWAR0-0','MAWPAL-0'),
                   ('MNEG-0','MNGPAL-0'),('MRES-0','MRSPAL-0'),('MSTATE-0','MSTPAL-0'),('MSTOCK-0','MSTPAL-0'),
                   ('MSHARE-0','MSTPAL-0'),('MAUCT-0','MPALETTE'),('MMAP-0','MPALETTE'),('MIDLAND','MPALETTE')]:
        raw_screen(f'{D}/{scr}.DAT', load_pal(f'{D}/{p}.DAT'), f'{O}/{scr}.png')
