/* minimal PNG LOADER: 8-bit RGB/RGBA, non-interlaced (zlib).
 * Used by tex.c to load textures from file. */
#include "forest.h"
#include <zlib.h>

#define PNG_MAXCHUNK (64u << 20)   /* 64 MiB: the game's textures are under 1 MiB */
#define PNG_MAXSIDE 8192

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static int paeth(int a, int b, int c) {
    int pp = a + b - c;
    int pa = abs(pp - a), pb = abs(pp - b), pc = abs(pp - c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

/* Returns 8-bit RGBA (malloc) or 0 if the file cannot be read. */
uint8_t *pngLoad(const char *path, int *ow, int *oh) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t sig[8];
    if (fread(sig, 1, 8, f) != 8 ||
        sig[0] != 137 || sig[1] != 'P' || sig[2] != 'N' || sig[3] != 'G') {
        fclose(f); return 0;
    }
    int w = 0, h = 0, depth = 0, ctype = 0, inter = 0;
    uint8_t *idat = 0; size_t idatLen = 0, idatCap = 0;
    for (;;) {
        uint8_t hdr[8];
        if (fread(hdr, 1, 8, f) != 8) break;
        uint32_t len = be32(hdr);
        if (len > PNG_MAXCHUNK) break;                   /* corrupt file */
        char type[5];
        memcpy(type, hdr + 4, 4); type[4] = 0;
        uint8_t *data = malloc(len ? len : 1);
        if (!data) break;
        if (len && fread(data, 1, len, f) != len) { free(data); break; }
        fseek(f, 4, SEEK_CUR); /* skip the chunk's trailing CRC */
        if (!strcmp(type, "IHDR") && len >= 13) {
            w = (int)be32(data); h = (int)be32(data + 4);
            depth = data[8]; ctype = data[9]; inter = data[12];
        } else if (!strcmp(type, "IDAT")) {
            if (idatLen + len > idatCap) {
                if (idatLen + len > PNG_MAXCHUNK) { free(data); break; }
                idatCap = (idatLen + len) * 2;
                uint8_t *grown = realloc(idat, idatCap);
                if (!grown) { free(data); break; }
                idat = grown;
            }
            memcpy(idat + idatLen, data, len);
            idatLen += len;
        } else if (!strcmp(type, "IEND")) {
            free(data); break;
        }
        free(data);
        if (!w) continue;
    }
    fclose(f);
    if (w <= 0 || h <= 0 || w > PNG_MAXSIDE || h > PNG_MAXSIDE || depth != 8 || inter != 0 ||
        (ctype != 2 && ctype != 6) || !idat) { free(idat); return 0; }

    int bpp = (ctype == 6) ? 4 : 3;
    size_t rawLen = ((size_t)w * bpp + 1) * h;
    uint8_t *raw = malloc(rawLen);
    if (!raw) { free(idat); return 0; }
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit(&zs) != Z_OK) { free(raw); free(idat); return 0; }
    zs.next_in = idat; zs.avail_in = (uInt)idatLen;
    zs.next_out = raw; zs.avail_out = (uInt)rawLen;
    int rz = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    free(idat);
    if (rz != Z_STREAM_END || zs.total_out != rawLen) { free(raw); return 0; }

    /* unfilter of the scanlines: each channel (R,G,B,A) is filtered
     * independently and must be rebuilt using the already rebuilt
     * neighbors of the SAME channel (left/up/up-left). */
    size_t stride = (size_t)w * bpp;
    uint8_t *rec = malloc(stride * h);
    if (!rec) { free(raw); return 0; }
    for (int y = 0; y < h; y++) {
        uint8_t *line = raw + (size_t)y * (stride + 1);
        uint8_t filter = line[0];
        uint8_t *cur = rec + (size_t)y * stride;
        uint8_t *prev = y ? cur - stride : 0;
        for (int x = 0; x < w; x++) {
            for (int ch = 0; ch < bpp; ch++) {
                int rawv = line[1 + x * bpp + ch];
                int a = (x >= 1) ? cur[x * bpp + ch - bpp] : 0;   /* left */
                int b = prev ? prev[x * bpp + ch] : 0;            /* up */
                int c = (prev && x >= 1) ? prev[x * bpp + ch - bpp] : 0;
                int v;
                switch (filter) {
                case 0: v = rawv; break;
                case 1: v = rawv + a; break;
                case 2: v = rawv + b; break;
                case 3: v = rawv + (a + b) / 2; break;
                default: v = rawv + paeth(a, b, c); break;
                }
                cur[x * bpp + ch] = (uint8_t)v;
            }
        }
    }
    free(raw);
    /* final conversion to 8-bit RGBA */
    uint8_t *out = malloc((size_t)w * h * 4);
    if (!out) { free(rec); return 0; }
    for (int i = 0; i < w * h; i++) {
        out[i * 4]     = rec[i * bpp];
        out[i * 4 + 1] = rec[i * bpp + 1];
        out[i * 4 + 2] = rec[i * bpp + 2];
        out[i * 4 + 3] = (bpp == 4) ? rec[i * bpp + 3] : 255;
    }
    free(rec);
    *ow = w; *oh = h;
    return out;
}