/* Test of src/png.c on real, truncated and malformed files: make test */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <zlib.h>
#include "forest.h"

#define TMP "build/test_png.png"

static uint8_t buf[1 << 16];
static size_t blen;

static void be32put(uint32_t v) {
    buf[blen++] = v >> 24; buf[blen++] = v >> 16; buf[blen++] = v >> 8; buf[blen++] = v;
}
static void chunk(const char *type, const uint8_t *data, uint32_t len) {
    be32put(len);
    memcpy(buf + blen, type, 4); blen += 4;
    if (len) memcpy(buf + blen, data, len);    /* data is NULL for empty chunks */
    blen += len;
    be32put(0);                                   /* CRC: the reader does not check it */
}
static void start(void) {
    static const uint8_t sig[8] = {137, 'P', 'N', 'G', 13, 10, 26, 10};
    blen = 0;
    memcpy(buf, sig, 8); blen = 8;
}
static void ihdr(uint32_t w, uint32_t h, uint32_t len) {
    uint8_t d[13] = {w >> 24, w >> 16, w >> 8, w, h >> 24, h >> 16, h >> 8, h, 8, 2, 0, 0, 0};   /* 8-bit RGB */
    chunk("IHDR", d, len);
}
static void idat(const uint8_t *raw, size_t n) {
    uLongf zl = compressBound(n);
    uint8_t z[4096];
    assert(zl <= sizeof(z) && compress(z, &zl, raw, n) == Z_OK);
    chunk("IDAT", z, (uint32_t)zl);
}
static uint8_t *load(int *w, int *h) {
    chunk("IEND", 0, 0);
    FILE *f = fopen(TMP, "wb");
    assert(f && fwrite(buf, 1, blen, f) == blen);
    fclose(f);
    return pngLoad(TMP, w, h);
}

int main(void) {
    int w, h;

    /* a real game texture */
    uint8_t *img = pngLoad("assets/textures/ground.png", &w, &h);
    assert(img && w > 0 && h > 0);
    free(img);

    /* a 2x2 image built here: correct pixels, alpha 255 */
    uint8_t raw[2 * (1 + 2 * 3)] = {0, 10, 20, 30, 40, 50, 60,  0, 70, 80, 90, 100, 110, 120};
    start(); ihdr(2, 2, 13); idat(raw, sizeof(raw));
    img = load(&w, &h);
    assert(img && w == 2 && h == 2);
    assert(img[0] == 10 && img[1] == 20 && img[2] == 30 && img[3] == 255 && img[12] == 100);
    free(img);

    /* incomplete compressed data: it used to return an image with never-written bytes */
    start(); ihdr(2, 2, 13); idat(raw, sizeof(raw) - 4);
    assert(!load(&w, &h));

    /* file truncated halfway */
    FILE *f = fopen("assets/textures/ground.png", "rb");
    assert(f);
    blen = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    f = fopen(TMP, "wb");
    fwrite(buf, 1, blen / 2, f);
    fclose(f);
    assert(!pngLoad(TMP, &w, &h));

    /* IHDR too short: it used to read past the end of the chunk */
    start(); ihdr(2, 2, 5); idat(raw, sizeof(raw));
    assert(!load(&w, &h));

    /* huge declared image */
    start(); ihdr(100000, 2, 13); idat(raw, sizeof(raw));
    assert(!load(&w, &h));

    /* chunk declaring 4 GB: rejected without allocating them */
    start(); ihdr(2, 2, 13);
    be32put(0xFFFFFFF0u); memcpy(buf + blen, "IDAT", 4); blen += 4;
    assert(!load(&w, &h));

    /* not a PNG */
    start(); buf[1] = 'X';
    assert(!load(&w, &h));

    remove(TMP);
    puts("png: ok");
    return 0;
}
