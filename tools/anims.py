#!/usr/bin/env python3
"""Planche des animations : MSTA (u16 1re frame) -> MFRA (8 o.) -> MELE (10 o.) -> sprite MSPR."""
import struct, sys
from PIL import Image, ImageDraw
D, O = sys.argv[1], sys.argv[2]
pal = [min(255, b*255//63) for b in open(f'{D}/MPALETTE.DAT','rb').read()]
tab = open(f'{D}/MSPR-0.TAB','rb').read(); dat = open(f'{D}/MSPR-0.DAT','rb').read()
sta = struct.unpack(f'<{len(open(f"{D}/MSTA-0.ANI","rb").read())//2}H', open(f'{D}/MSTA-0.ANI','rb').read())
fra_b = open(f'{D}/MFRA-0.ANI','rb').read(); ele_b = open(f'{D}/MELE-0.ANI','rb').read()
FRA = [struct.unpack_from('<HBBHH', fra_b, i) for i in range(0, len(fra_b), 8)]
ELE = [struct.unpack_from('<HhhHH', ele_b, i) for i in range(0, len(ele_b), 10)]

def sprite(idx, flip=False):
    o, w, h = struct.unpack_from('<IBB', tab, idx*6)
    im = Image.new('RGBA', (max(w,1), max(h,1)), (0,0,0,0))
    if not w or not h: return im
    px = im.load(); x = y = 0; p = o
    while y < h and p < len(dat):
        b = dat[p]; p += 1
        if b == 0: x = 0; y += 1
        elif b >= 128: x += 256-b
        else:
            for _ in range(b):
                if x < w: c = dat[p]; px[x, y] = (pal[c*3], pal[c*3+1], pal[c*3+2], 255)
                x += 1; p += 1
    return im.transpose(Image.FLIP_LEFT_RIGHT) if flip else im

def frame_img(f, size=64):
    canvas = Image.new('RGBA', (size, size), (60,60,80,255))
    e = FRA[f][0]; n = 0
    while e and n < 64:
        to, x, y, fl, nxt = ELE[e]
        s = sprite(to//6, bool(fl & 1))
        canvas.alpha_composite(s, (size//2 + x, size - 8 + y)) if 0 <= size//2+x < size and 0 <= size-8+y < size else None
        e = nxt; n += 1
    return canvas

def chain(start):
    out = [start]; f = FRA[start][4]
    while f != start and f and len(out) < 64: out.append(f); f = FRA[f][4]
    return out

if __name__ == '__main__':
    print('anims', len(sta), 'frames', len(FRA), 'elements', len(ELE))
    cols, S = 24, 64
    rows = (len(sta)+cols-1)//cols
    sheet = Image.new('RGBA', (cols*S, rows*(S+8)), (30,30,30,255)); dr = ImageDraw.Draw(sheet)
    for a, f in enumerate(sta):
        x, y = (a%cols)*S, (a//cols)*(S+8)
        if f < len(FRA): sheet.alpha_composite(frame_img(f, S), (x, y+8))
        dr.text((x+1, y-1), f'{a}:{len(chain(f)) if f < len(FRA) else 0}', fill=(255,255,255,255))
    sheet.save(f'{O}/anims.png')
