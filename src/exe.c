#include "exe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

int exe_load_object(ExeObject *o, const char *path, uint32_t addr)
{
    memset(o, 0, sizeof *o);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *d = malloc((size_t)n);
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(d); return -1; }
    fclose(f);
    int ret = -1;
    if (n < 0x40) goto done;
    uint32_t le = rd32(d + 0x3c);
    if (le + 0x88 > (uint32_t)n || d[le] != 'L' || d[le+1] != 'E') goto done;
    uint32_t npages = rd32(d+le+0x14), pagesz = rd32(d+le+0x28), lastpg = rd32(d+le+0x2c);
    uint32_t objtab = le + rd32(d+le+0x40), nobj = rd32(d+le+0x44), pagemap = le + rd32(d+le+0x48);
    uint32_t datapg = rd32(d+le+0x80);
    for (uint32_t i = 0; i < nobj; i++) {
        const uint8_t *ob = d + objtab + i*24;
        uint32_t vsize = rd32(ob), base = rd32(ob+4), pti = rd32(ob+12), npe = rd32(ob+16);
        if (addr < base || addr >= base + vsize) continue;
        o->base = base; o->size = vsize;
        o->data = calloc(1, vsize + pagesz);
        for (uint32_t k = 0; k < npe; k++) {
            uint32_t lp = pti + k;
            const uint8_t *pm = d + pagemap + (lp-1)*4;
            uint32_t num = (uint32_t)pm[0] << 16 | (uint32_t)pm[1] << 8 | pm[2];
            uint32_t sz = lp == npages ? lastpg : pagesz;
            uint32_t src = datapg + (num-1)*pagesz;
            if (num && src + sz <= (uint32_t)n && k*pagesz + sz <= vsize + pagesz)
                memcpy(o->data + k*pagesz, d + src, sz);
        }
        ret = 0;
        break;
    }
done:
    free(d);
    return ret;
}

void exe_free(ExeObject *o) { free(o->data); memset(o, 0, sizeof *o); }

uint8_t exe_u8(const ExeObject *o, uint32_t a)
{
    return (o->data && a >= o->base && a < o->base + o->size) ? o->data[a - o->base] : 0;
}
uint16_t exe_u16(const ExeObject *o, uint32_t a) { return (uint16_t)(exe_u8(o, a) | exe_u8(o, a+1) << 8); }
uint32_t exe_u32(const ExeObject *o, uint32_t a) { return (uint32_t)exe_u16(o, a) | (uint32_t)exe_u16(o, a+2) << 16; }
