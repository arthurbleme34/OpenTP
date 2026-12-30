#!/usr/bin/env python3
"""Prépare les sources de DOSBox 0.74-3 pour la télécommande (pilot.cpp) : prepare.py <dossier dosbox-0.74-3>
Ensuite : ./configure --disable-opengl puis make. Le programme lit ses ordres dans $PILOT_IN et répond dans $PILOT_OUT."""
import shutil, sys, os
D = sys.argv[1]; R = lambda p: open(os.path.join(D, p), encoding='latin1').read()
def W(p, t): open(os.path.join(D, p), 'w', encoding='latin1').write(t)
def sub(p, a, b):
    t = R(p); assert a in t, (p, a); W(p, t.replace(a, b, 1))
shutil.copy(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pilot.cpp'), os.path.join(D, 'src', 'pilot.cpp'))
t = R('src/dosbox.cpp'); a = t.index('\t\t\tif (ticksRemain>0) {'); b = t.index('} else {increaseticks();return 0;}', a) + len('} else {increaseticks();return 0;}')
t = t[:a] + '\t\t\tPILOT_Tick();   /* temps virtuel : 1 ms emulee par tour, jamais d\'attente */\n\t\t\tTIMER_AddTick();' + t[b:]
t = t.replace('static Bitu Normal_Loop(void) {', 'void PILOT_Tick(void);\nstatic Bitu Normal_Loop(void) {', 1) + '\n#include "pilot.cpp"\n'
W('src/dosbox.cpp', t)
sub('src/cpu/core_normal.cpp', 'Bits CPU_Core_Normal_Run(void) {', 'extern bool PILOT_on; void PILOT_Bp(Bit32u);\nBits CPU_Core_Normal_Run(void) {')
sub('src/cpu/core_normal.cpp', '\t\tLOADIP;\n\t\tcore.opcode_index', '\t\tLOADIP;\n\t\tif (GCC_UNLIKELY(PILOT_on)) PILOT_Bp((Bit32u)core.cseip);\n\t\tcore.opcode_index')
W('src/gui/sdlmain.cpp', R('src/gui/sdlmain.cpp') + '\nSDL_Surface *PILOT_Surface(void) { return sdl.surface; }\n')
for f in ('src/ints/bios.cpp', 'src/dos/dos.cpp', 'src/hardware/cmos.cpp'):   # date fixe : parties reproductibles
    W(f, R(f).replace('curtime = time (NULL)', 'curtime = 800000000').replace('curtime = time(NULL)', 'curtime = 800000000'))
