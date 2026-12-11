#include "bs_png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

typedef struct {
    uint8_t *buf;
    size_t len;
    size_t cap;
} byte_vec_t;

static void bv_push(byte_vec_t *v, uint8_t b) {
    if (v->len == v->cap) {
        size_t nc = v->cap ? v->cap * 2u : 256u;
        uint8_t *nb = (uint8_t *)realloc(v->buf, nc);
        if (!nb) abort();
        v->buf = nb;
        v->cap = nc;
    }
    v->buf[v->len++] = b;
}

static void bv_append(byte_vec_t *v, const void *data, size_t n) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < n; ++i) bv_push(v, p[i]);
}

static void bv_be32(byte_vec_t *v, uint32_t x) {
    bv_push(v, (uint8_t)((x >> 24) & 0xFFu));
    bv_push(v, (uint8_t)((x >> 16) & 0xFFu));
    bv_push(v, (uint8_t)((x >> 8) & 0xFFu));
    bv_push(v, (uint8_t)(x & 0xFFu));
}

static void bv_le16(byte_vec_t *v, uint16_t x) {
    bv_push(v, (uint8_t)(x & 0xFFu));
    bv_push(v, (uint8_t)((x >> 8) & 0xFFu));
}

static void png_append_chunk(byte_vec_t *v, const char type[4], const uint8_t *payload, uint32_t len) {
    bv_be32(v, len);
    size_t crc_start = v->len;
    bv_append(v, type, 4u);
    if (len > 0u && payload) bv_append(v, payload, len);
    uint32_t crc = bs_png_crc32(v->buf + crc_start, 4u + (size_t)len);
    bv_be32(v, crc);
}

static void png_begin(byte_vec_t *v, uint32_t w, uint32_t h, uint8_t interlace) {
    static const uint8_t sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    bv_append(v, sig, 8u);
    uint8_t ihdr[13] = {
        (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
        (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h,
        8u, 6u, 0u, 0u, interlace
    };
    png_append_chunk(v, "IHDR", ihdr, 13u);
}

typedef struct {
    byte_vec_t bv;
    uint32_t cur_byte;
    int bit_pos;
} bit_writer_t;

static void bw_init(bit_writer_t *bw) {
    memset(bw, 0, sizeof(*bw));
}

static void bw_write_bits(bit_writer_t *bw, uint32_t val, int nbits) {
    for (int i = 0; i < nbits; ++i) {
        if ((val >> i) & 1u) {
            bw->cur_byte |= (1u << bw->bit_pos);
        }
        bw->bit_pos++;
        if (bw->bit_pos == 8) {
            bv_push(&bw->bv, (uint8_t)bw->cur_byte);
            bw->cur_byte = 0u;
            bw->bit_pos = 0;
        }
    }
}

static void bw_write_huff_code(bit_writer_t *bw, uint32_t code_msb_first, int nbits) {
    /* Huffman codes are written MSB-first in DEFLATE */
    for (int i = nbits - 1; i >= 0; --i) {
        bw_write_bits(bw, (code_msb_first >> i) & 1u, 1);
    }
}

static void bw_flush_byte(bit_writer_t *bw) {
    if (bw->bit_pos > 0) {
        bv_push(&bw->bv, (uint8_t)bw->cur_byte);
        bw->cur_byte = 0u;
        bw->bit_pos = 0;
    }
}

static void make_fixed_huff_lit(bit_writer_t *bw, int sym) {
    if (sym <= 143) {
        bw_write_huff_code(bw, (uint32_t)(0x30 + sym), 8);
    } else if (sym <= 255) {
        bw_write_huff_code(bw, (uint32_t)(0x190 + (sym - 144)), 9);
    } else if (sym <= 279) {
        bw_write_huff_code(bw, (uint32_t)(sym - 256), 7);
    } else {
        bw_write_huff_code(bw, (uint32_t)(0xC0 + (sym - 280)), 8);
    }
}

static uint8_t paeth_ref(uint8_t a, uint8_t b, uint8_t c) {
    int p = (int)a + (int)b - (int)c;
    int pa = p >= a ? p - a : a - p;
    int pb = p >= b ? p - b : b - p;
    int pc = p >= c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

static int test_all_filters_and_stored_multi_idat(void) {
    const uint32_t w = 4u, h = 5u;
    uint8_t expected[4u * 5u * 4u];
    for (size_t i = 0; i < sizeof(expected); ++i) {
        expected[i] = (uint8_t)((i * 37u + 13u) & 0xFFu);
    }

    size_t row_bytes = w * 4u;
    size_t stride = row_bytes + 1u;
    uint8_t raw[5u * 17u];
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t ftype = (uint8_t)(y % 5u); /* Exercises filter 0, 1, 2, 3, 4 */
        raw[y * stride] = ftype;
        const uint8_t *cur = expected + y * row_bytes;
        const uint8_t *prev = (y > 0u) ? (expected + (y - 1u) * row_bytes) : NULL;
        for (size_t i = 0; i < row_bytes; ++i) {
            uint8_t a = (i >= 4u) ? cur[i - 4u] : 0u;
            uint8_t b = prev ? prev[i] : 0u;
            uint8_t c = (prev && i >= 4u) ? prev[i - 4u] : 0u;
            uint8_t val = cur[i];
            if (ftype == 1u) val = (uint8_t)(val - a);
            else if (ftype == 2u) val = (uint8_t)(val - b);
            else if (ftype == 3u) val = (uint8_t)(val - (((unsigned)a + (unsigned)b) >> 1));
            else if (ftype == 4u) val = (uint8_t)(val - paeth_ref(a, b, c));
            raw[y * stride + 1u + i] = val;
        }
    }

    /* Zlib stored stream split into 2 stored blocks and 3 IDAT chunks + ancillary bKGD */
    byte_vec_t z = {0};
    bv_push(&z, 0x78u);
    bv_push(&z, 0x01u);
    bv_push(&z, 0x00u); /* BFINAL=0, BTYPE=0 */
    bv_le16(&z, 34u);
    bv_le16(&z, (uint16_t)(34u ^ 0xFFFFu));
    bv_append(&z, raw, 34u);
    bv_push(&z, 0x01u); /* BFINAL=1, BTYPE=0 */
    bv_le16(&z, (uint16_t)(sizeof(raw) - 34u));
    bv_le16(&z, (uint16_t)((sizeof(raw) - 34u) ^ 0xFFFFu));
    bv_append(&z, raw + 34u, sizeof(raw) - 34u);
    bv_be32(&z, bs_png_adler32(raw, sizeof(raw)));

    byte_vec_t png = {0};
    png_begin(&png, w, h, 0u);
    uint8_t bkgd[6] = {0, 255, 0, 255, 0, 255};
    png_append_chunk(&png, "bKGD", bkgd, sizeof(bkgd));
    size_t s1 = z.len / 3u;
    size_t s2 = (z.len * 2u) / 3u;
    png_append_chunk(&png, "IDAT", z.buf, (uint32_t)s1);
    png_append_chunk(&png, "IDAT", z.buf + s1, (uint32_t)(s2 - s1));
    png_append_chunk(&png, "IDAT", z.buf + s2, (uint32_t)(z.len - s2));
    png_append_chunk(&png, "IEND", NULL, 0u);

    bs_png_image_t img = {0};
    char err[256] = {0};
    ASSERT_TRUE(bs_png_decode_rgba(png.buf, png.len, &img, err, sizeof(err)));
    ASSERT_TRUE(img.width == w && img.height == h);
    ASSERT_TRUE(memcmp(img.rgba, expected, sizeof(expected)) == 0);
    bs_png_free(&img);
    free(z.buf);
    free(png.buf);
    printf("PASS: PNG filters 0..4 + stored DEFLATE + bKGD + multi-IDAT\n");
    return 0;
}

static int test_fixed_huffman_overlapping_backref(void) {
    /* 4x2 RGBA, filter 0. Row 0: [0, 11 22 33 FF, 11 22 33 FF x3], Row 1: copy Row 0 */
    const uint32_t w = 4u, h = 2u;
    uint8_t expected_raw[34];
    for (uint32_t y = 0; y < h; ++y) {
        expected_raw[y * 17u] = 0u;
        for (uint32_t x = 0; x < w; ++x) {
            expected_raw[y * 17u + 1u + x * 4u + 0u] = 0x11u;
            expected_raw[y * 17u + 1u + x * 4u + 1u] = 0x22u;
            expected_raw[y * 17u + 1u + x * 4u + 2u] = 0x33u;
            expected_raw[y * 17u + 1u + x * 4u + 3u] = 0xFFu;
        }
    }

    bit_writer_t bw;
    bw_init(&bw);
    bw_write_bits(&bw, 0x78u, 8);
    bw_write_bits(&bw, 0x01u, 8);
    bw_write_bits(&bw, 1u, 1); /* BFINAL=1 */
    bw_write_bits(&bw, 1u, 2); /* BTYPE=1 (fixed Huffman) */

    make_fixed_huff_lit(&bw, 0x00);
    make_fixed_huff_lit(&bw, 0x11);
    make_fixed_huff_lit(&bw, 0x22);
    make_fixed_huff_lit(&bw, 0x33);
    make_fixed_huff_lit(&bw, 0xFF);
    /* Overlapping LZ77 back-reference: length=12 (sym 265 + 1 extra bit 1 -> 11 + 1 = 12), dist=4 (code 3) */
    make_fixed_huff_lit(&bw, 265);
    bw_write_bits(&bw, 1u, 1);
    bw_write_huff_code(&bw, 3u, 5);
    /* Row 1: copy all 17 bytes from distance=17 (sym 268 + extra 0 -> 17+0=17; dist code 8 + extra 0b000 = 17) */
    make_fixed_huff_lit(&bw, 268);
    bw_write_bits(&bw, 0u, 1);
    bw_write_huff_code(&bw, 8u, 5);
    bw_write_bits(&bw, 0u, 3);
    make_fixed_huff_lit(&bw, 256); /* EOB */
    bw_flush_byte(&bw);
    bv_be32(&bw.bv, bs_png_adler32(expected_raw, sizeof(expected_raw)));

    byte_vec_t png = {0};
    png_begin(&png, w, h, 0u);
    png_append_chunk(&png, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
    png_append_chunk(&png, "IEND", NULL, 0u);

    bs_png_image_t img = {0};
    char err[256] = {0};
    ASSERT_TRUE(bs_png_decode_rgba(png.buf, png.len, &img, err, sizeof(err)));
    ASSERT_TRUE(img.width == w && img.height == h);
    ASSERT_TRUE(memcmp(img.rgba, expected_raw + 1u, 16u) == 0);
    ASSERT_TRUE(memcmp(img.rgba + 16u, expected_raw + 18u, 16u) == 0);

    bs_png_free(&img);
    free(bw.bv.buf);
    free(png.buf);
    printf("PASS: Fixed Huffman + overlapping LZ77 back-reference (distance < length)\n");
    return 0;
}

static int test_dynamic_huffman_degenerate_tree(void) {
    /*
     * 1x1 RGBA (5 raw bytes: filter=0, R=0xAA, G=0xAA, B=0xAA, A=0xAA).
     * Dynamic Huffman block with:
     *   - LitLen tree (258 syms -> HLIT=1): sym 0 (len 2, code 00), sym 0xAA (len 2, code 01),
     *     sym 256 EOB (len 2, code 10), sym 257 len=3 (len 2, code 11).
     *   - Distance tree (1 sym -> HDIST=0 -> ndist=1): sym 0 (dist=1) with length 1 (DEGENERATE single-symbol tree!).
     *   - Code-length tree (k_cl_order first 4: 16, 17, 18, 0 -> we only need sym 0, 2, 18!
     *     Let's include k_cl_order up to index 8 (sym 7) or index 4 (16,17,18,0,8):
     *     Even simpler: put cl_lens for syms {0, 1, 2, 18}: HCLEN=19 (15+4).
     *     cl_lens[0]=2 (code 00), cl_lens[1]=2 (code 01), cl_lens[2]=2 (code 10), cl_lens[18]=2 (code 11).
     */
    const uint8_t expected_raw[5] = {0u, 0xAAu, 0xAAu, 0xAAu, 0xAAu};
    static const uint8_t k_cl_order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint8_t cl_lens[19] = {0};
    cl_lens[0] = 2u;  /* code 00 */
    cl_lens[1] = 2u;  /* code 01 */
    cl_lens[2] = 2u;  /* code 10 */
    cl_lens[18] = 2u; /* code 11 */

    bit_writer_t bw;
    bw_init(&bw);
    bw_write_bits(&bw, 0x78u, 8);
    bw_write_bits(&bw, 0x01u, 8);
    bw_write_bits(&bw, 1u, 1); /* BFINAL=1 */
    bw_write_bits(&bw, 2u, 2); /* BTYPE=2 (dynamic Huffman) */
    bw_write_bits(&bw, 1u, 5); /* HLIT = 1 -> 258 */
    bw_write_bits(&bw, 0u, 5); /* HDIST = 0 -> 1 */
    bw_write_bits(&bw, 15u, 4); /* HCLEN = 15 -> 19 */

    for (int i = 0; i < 19; ++i) {
        bw_write_bits(&bw, cl_lens[k_cl_order[i]], 3);
    }

    /* Encode 258 litlen lengths + 1 dist length = 259 lengths:
     * idx 0: len 2 (cl sym 2 -> code 10)
     * idx 1..138 (138 zeros): cl sym 18 (code 11) + 7 bits (138-11=127)
     * idx 139..169 (31 zeros): cl sym 18 (code 11) + 7 bits (31-11=20)
     * idx 170 (0xAA): len 2 (cl sym 2 -> code 10)
     * idx 171..255 (85 zeros): cl sym 18 (code 11) + 7 bits (85-11=74)
     * idx 256 (EOB): len 2 (cl sym 2 -> code 10)
     * idx 257 (len=3): len 2 (cl sym 2 -> code 10)
     * dist 0 (dist=1): len 1 (cl sym 1 -> code 01)
     */
    bw_write_huff_code(&bw, 2u, 2);
    bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 127u, 7);
    bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 20u, 7);
    bw_write_huff_code(&bw, 2u, 2);
    bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 74u, 7);
    bw_write_huff_code(&bw, 2u, 2);
    bw_write_huff_code(&bw, 2u, 2);
    bw_write_huff_code(&bw, 1u, 2);

    /* Data: lit 0 (00), lit 0xAA (01), sym 257 len=3 (11), dist 0 (bit 0!), lit 256 EOB (10) */
    bw_write_huff_code(&bw, 0u, 2);
    bw_write_huff_code(&bw, 1u, 2);
    bw_write_huff_code(&bw, 3u, 2);
    bw_write_huff_code(&bw, 0u, 1); /* single-symbol degenerate distance code 0 */
    bw_write_huff_code(&bw, 2u, 2);
    bw_flush_byte(&bw);
    bv_be32(&bw.bv, bs_png_adler32(expected_raw, sizeof(expected_raw)));

    byte_vec_t png = {0};
    png_begin(&png, 1u, 1u, 0u);
    png_append_chunk(&png, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
    png_append_chunk(&png, "IEND", NULL, 0u);

    bs_png_image_t img = {0};
    char err[256] = {0};
    ASSERT_TRUE(bs_png_decode_rgba(png.buf, png.len, &img, err, sizeof(err)));
    ASSERT_TRUE(img.width == 1u && img.height == 1u);
    ASSERT_TRUE(memcmp(img.rgba, expected_raw + 1u, 4u) == 0);
    bs_png_free(&img);

    /* Also verify bad distance (unassigned bit 1 in degenerate 1-symbol tree) fails cleanly! */
    /* Replace the single bit '0' for dist 0 with '1' by flipping the 8th bit of payload */
    /* Easier: rebuild invalid distance bitstream with dist code 0 using bit 1 */
    bit_writer_t bw_bad;
    bw_init(&bw_bad);
    bw_write_bits(&bw_bad, 0x78u, 8);
    bw_write_bits(&bw_bad, 0x01u, 8);
    bw_write_bits(&bw_bad, 1u, 1);
    bw_write_bits(&bw_bad, 2u, 2);
    bw_write_bits(&bw_bad, 1u, 5);
    bw_write_bits(&bw_bad, 0u, 5);
    bw_write_bits(&bw_bad, 15u, 4);
    for (int i = 0; i < 19; ++i) bw_write_bits(&bw_bad, cl_lens[k_cl_order[i]], 3);
    bw_write_huff_code(&bw_bad, 2u, 2);
    bw_write_huff_code(&bw_bad, 3u, 2); bw_write_bits(&bw_bad, 127u, 7);
    bw_write_huff_code(&bw_bad, 3u, 2); bw_write_bits(&bw_bad, 20u, 7);
    bw_write_huff_code(&bw_bad, 2u, 2);
    bw_write_huff_code(&bw_bad, 3u, 2); bw_write_bits(&bw_bad, 74u, 7);
    bw_write_huff_code(&bw_bad, 2u, 2);
    bw_write_huff_code(&bw_bad, 2u, 2);
    bw_write_huff_code(&bw_bad, 1u, 2);
    bw_write_huff_code(&bw_bad, 0u, 2);
    bw_write_huff_code(&bw_bad, 1u, 2);
    bw_write_huff_code(&bw_bad, 3u, 2);
    bw_write_huff_code(&bw_bad, 1u, 1); /* UNASSIGNED code 1 in 1-symbol tree! */
    bw_write_huff_code(&bw_bad, 2u, 2);
    bw_flush_byte(&bw_bad);
    bv_be32(&bw_bad.bv, bs_png_adler32(expected_raw, sizeof(expected_raw)));

    byte_vec_t png_bad = {0};
    png_begin(&png_bad, 1u, 1u, 0u);
    png_append_chunk(&png_bad, "IDAT", bw_bad.bv.buf, (uint32_t)bw_bad.bv.len);
    png_append_chunk(&png_bad, "IEND", NULL, 0u);
    ASSERT_TRUE(!bs_png_decode_rgba(png_bad.buf, png_bad.len, &img, err, sizeof(err)));

    free(bw.bv.buf);
    free(png.buf);
    free(bw_bad.bv.buf);
    free(png_bad.buf);
    printf("PASS: Dynamic Huffman + degenerate single-symbol tree + invalid unassigned bit rejection\n");
    return 0;
}

static int test_malformed_and_security_rejections(void) {
    bs_png_image_t img = {0};
    char err[256] = {0};

    /* 1. Encode a valid 1x1 baseline PNG to mutate */
    const uint8_t px[4] = {10, 20, 30, 40};
    uint8_t *valid = NULL;
    size_t valid_len = 0u;
    ASSERT_TRUE(bs_png_encode_rgba(1u, 1u, px, &valid, &valid_len, err, sizeof(err)));
    ASSERT_TRUE(bs_png_decode_rgba(valid, valid_len, &img, err, sizeof(err)));
    ASSERT_TRUE(memcmp(img.rgba, px, 4u) == 0);
    bs_png_free(&img);

    /* 2. Truncated inputs at every prefix */
    for (size_t cut = 0u; cut < valid_len; ++cut) {
        ASSERT_TRUE(!bs_png_decode_rgba(valid, cut, &img, err, sizeof(err)));
    }

    /* 3. Bad PNG chunk CRC (mutate last byte of IHDR CRC at offset 8+4+4+13+3 = 32) */
    uint8_t *mut = (uint8_t *)malloc(valid_len);
    ASSERT_TRUE(mut != NULL);
    memcpy(mut, valid, valid_len);
    mut[32] ^= 0x01u;
    ASSERT_TRUE(!bs_png_decode_rgba(mut, valid_len, &img, err, sizeof(err)));

    /* 4. Bad Adler-32 (mutate last byte of zlib stream inside IDAT, and fix IDAT chunk CRC!) */
    memcpy(mut, valid, valid_len);
    size_t idat_off = 8u + (12u + 13u);
    uint32_t idat_len = ((uint32_t)mut[idat_off] << 24) | ((uint32_t)mut[idat_off + 1u] << 16) |
                        ((uint32_t)mut[idat_off + 2u] << 8) | (uint32_t)mut[idat_off + 3u];
    mut[idat_off + 8u + idat_len - 1u] ^= 0x01u;
    uint32_t new_crc = bs_png_crc32(mut + idat_off + 4u, 4u + idat_len);
    mut[idat_off + 8u + idat_len + 0u] = (uint8_t)(new_crc >> 24);
    mut[idat_off + 8u + idat_len + 1u] = (uint8_t)(new_crc >> 16);
    mut[idat_off + 8u + idat_len + 2u] = (uint8_t)(new_crc >> 8);
    mut[idat_off + 8u + idat_len + 3u] = (uint8_t)new_crc;
    ASSERT_TRUE(!bs_png_decode_rgba(mut, valid_len, &img, err, sizeof(err)));
    free(mut);
    free(valid);

    /* 5. Invalid distance (distance > out_pos, and distance code 30) */
    for (int mode = 0; mode < 2; ++mode) {
        bit_writer_t bw;
        bw_init(&bw);
        bw_write_bits(&bw, 0x78u, 8);
        bw_write_bits(&bw, 0x01u, 8);
        bw_write_bits(&bw, 1u, 1);
        bw_write_bits(&bw, 1u, 2); /* Fixed */
        make_fixed_huff_lit(&bw, 0x00);
        make_fixed_huff_lit(&bw, 257); /* length=3 */
        bw_write_huff_code(&bw, mode == 0 ? 5u : 30u, 5); /* mode 0: dist>out_pos; mode 1: invalid code 30 */
        if (mode == 0) bw_write_bits(&bw, 0u, 1);
        make_fixed_huff_lit(&bw, 256);
        bw_flush_byte(&bw);
        bv_be32(&bw.bv, 1u);

        byte_vec_t p = {0};
        png_begin(&p, 1u, 1u, 0u);
        png_append_chunk(&p, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
        png_append_chunk(&p, "IEND", NULL, 0u);
        ASSERT_TRUE(!bs_png_decode_rgba(p.buf, p.len, &img, err, sizeof(err)));
        free(bw.bv.buf);
        free(p.buf);
    }

    /* 6. Invalid code-length repeats: (a) sym 16 at idx 0, (b) sym 18 overflowing HLIT+HDIST */
    static const uint8_t k_cl_order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    for (int mode = 0; mode < 2; ++mode) {
        uint8_t cl_lens[19] = {0};
        cl_lens[16] = 2u;
        cl_lens[18] = 2u;
        cl_lens[0] = 2u;
        cl_lens[1] = 2u;
        bit_writer_t bw;
        bw_init(&bw);
        bw_write_bits(&bw, 0x78u, 8);
        bw_write_bits(&bw, 0x01u, 8);
        bw_write_bits(&bw, 1u, 1);
        bw_write_bits(&bw, 2u, 2);
        bw_write_bits(&bw, 0u, 5); /* HLIT=257 */
        bw_write_bits(&bw, 0u, 5); /* HDIST=1 -> total=258 */
        bw_write_bits(&bw, 15u, 4);
        for (int i = 0; i < 19; ++i) bw_write_bits(&bw, cl_lens[k_cl_order[i]], 3);
        if (mode == 0) {
            /* Code 16 at index 0! (code 01 in {0,1,16,18} -> sorted: 0->00, 1->01, 16->10, 18->11) */
            bw_write_huff_code(&bw, 2u, 2);
            bw_write_bits(&bw, 0u, 2);
        } else {
            /* Code 18 (138 zeros) twice = 276 > 258! */
            bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 127u, 7);
            bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 127u, 7);
        }
        bw_flush_byte(&bw);
        bv_be32(&bw.bv, 1u);

        byte_vec_t p = {0};
        png_begin(&p, 1u, 1u, 0u);
        png_append_chunk(&p, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
        png_append_chunk(&p, "IEND", NULL, 0u);
        ASSERT_TRUE(!bs_png_decode_rgba(p.buf, p.len, &img, err, sizeof(err)));
        free(bw.bv.buf);
        free(p.buf);
    }

    /* 7. Oversized dimensions (> 4096) & interlaced rejected */
    for (int mode = 0; mode < 2; ++mode) {
        byte_vec_t p = {0};
        png_begin(&p, mode == 0 ? 4097u : 1u, 1u, mode == 1 ? 1u : 0u);
        uint8_t dummy_z[12] = {0x78, 0x01, 0x01, 0x05, 0x00, 0xFA, 0xFF, 0, 0, 0, 0, 0};
        png_append_chunk(&p, "IDAT", dummy_z, sizeof(dummy_z));
        png_append_chunk(&p, "IEND", NULL, 0u);
        ASSERT_TRUE(!bs_png_decode_rgba(p.buf, p.len, &img, err, sizeof(err)));
        free(p.buf);
    }

    /* 8. Oversubscribed Huffman tree: (a) code-length tree, (b) litlen tree */
    {
        uint8_t cl_over[19] = {0};
        cl_over[0] = 1u;
        cl_over[1] = 1u;
        cl_over[2] = 1u; /* 3 symbols of length 1 -> left = 2 - 3 = -1 */
        bit_writer_t bw;
        bw_init(&bw);
        bw_write_bits(&bw, 0x78u, 8);
        bw_write_bits(&bw, 0x01u, 8);
        bw_write_bits(&bw, 1u, 1);
        bw_write_bits(&bw, 2u, 2);
        bw_write_bits(&bw, 0u, 5);
        bw_write_bits(&bw, 0u, 5);
        bw_write_bits(&bw, 15u, 4);
        for (int i = 0; i < 19; ++i) bw_write_bits(&bw, cl_over[k_cl_order[i]], 3);
        bw_flush_byte(&bw);
        bv_be32(&bw.bv, 1u);

        byte_vec_t p = {0};
        png_begin(&p, 1u, 1u, 0u);
        png_append_chunk(&p, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
        png_append_chunk(&p, "IEND", NULL, 0u);
        memset(err, 0, sizeof(err));
        ASSERT_TRUE(!bs_png_decode_rgba(p.buf, p.len, &img, err, sizeof(err)));
        ASSERT_TRUE(strstr(err, "code-length Huffman tree") != NULL);
        free(bw.bv.buf);
        free(p.buf);
    }
    {
        uint8_t cl_lens[19] = {0};
        cl_lens[0] = 2u;  /* code 00 */
        cl_lens[1] = 2u;  /* code 01 */
        cl_lens[2] = 2u;  /* code 10 */
        cl_lens[18] = 2u; /* code 11 */
        bit_writer_t bw;
        bw_init(&bw);
        bw_write_bits(&bw, 0x78u, 8);
        bw_write_bits(&bw, 0x01u, 8);
        bw_write_bits(&bw, 1u, 1);
        bw_write_bits(&bw, 2u, 2);
        bw_write_bits(&bw, 0u, 5); /* HLIT=257 */
        bw_write_bits(&bw, 0u, 5); /* HDIST=1 */
        bw_write_bits(&bw, 15u, 4);
        for (int i = 0; i < 19; ++i) bw_write_bits(&bw, cl_lens[k_cl_order[i]], 3);
        /* LitLen: sym 0 len=1, sym 1 len=1, 254 zeros (138 + 116), sym 256 len=1 -> 3 syms of len 1 */
        bw_write_huff_code(&bw, 1u, 2);
        bw_write_huff_code(&bw, 1u, 2);
        bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 127u, 7); /* 138 zeros */
        bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 105u, 7); /* 116 zeros */
        bw_write_huff_code(&bw, 1u, 2);
        bw_write_huff_code(&bw, 1u, 2); /* dist 0 len=1 */
        bw_flush_byte(&bw);
        bv_be32(&bw.bv, 1u);

        byte_vec_t p = {0};
        png_begin(&p, 1u, 1u, 0u);
        png_append_chunk(&p, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
        png_append_chunk(&p, "IEND", NULL, 0u);
        memset(err, 0, sizeof(err));
        ASSERT_TRUE(!bs_png_decode_rgba(p.buf, p.len, &img, err, sizeof(err)));
        ASSERT_TRUE(strstr(err, "literal/length Huffman tree") != NULL);
        free(bw.bv.buf);
        free(p.buf);
    }

    /* 9. Incomplete Huffman tree (2 symbols of length 2 -> left = 4 - 2 = 2 > 0) */
    {
        uint8_t cl_lens[19] = {0};
        cl_lens[0] = 2u;  /* code 00 */
        cl_lens[1] = 2u;  /* code 01 */
        cl_lens[2] = 2u;  /* code 10 */
        cl_lens[18] = 2u; /* code 11 */
        bit_writer_t bw;
        bw_init(&bw);
        bw_write_bits(&bw, 0x78u, 8);
        bw_write_bits(&bw, 0x01u, 8);
        bw_write_bits(&bw, 1u, 1);
        bw_write_bits(&bw, 2u, 2);
        bw_write_bits(&bw, 0u, 5); /* HLIT=257 */
        bw_write_bits(&bw, 0u, 5); /* HDIST=1 */
        bw_write_bits(&bw, 15u, 4);
        for (int i = 0; i < 19; ++i) bw_write_bits(&bw, cl_lens[k_cl_order[i]], 3);
        /* LitLen: sym 0 len=2, 255 zeros (138 + 117), sym 256 len=2 -> incomplete tree */
        bw_write_huff_code(&bw, 2u, 2);
        bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 127u, 7); /* 138 zeros */
        bw_write_huff_code(&bw, 3u, 2); bw_write_bits(&bw, 106u, 7); /* 117 zeros */
        bw_write_huff_code(&bw, 2u, 2);
        bw_write_huff_code(&bw, 1u, 2); /* dist 0 len=1 */
        bw_flush_byte(&bw);
        bv_be32(&bw.bv, 1u);

        byte_vec_t p = {0};
        png_begin(&p, 1u, 1u, 0u);
        png_append_chunk(&p, "IDAT", bw.bv.buf, (uint32_t)bw.bv.len);
        png_append_chunk(&p, "IEND", NULL, 0u);
        memset(err, 0, sizeof(err));
        ASSERT_TRUE(!bs_png_decode_rgba(p.buf, p.len, &img, err, sizeof(err)));
        ASSERT_TRUE(strstr(err, "literal/length Huffman tree") != NULL);
        free(bw.bv.buf);
        free(p.buf);
    }

    /* 10. Non-consecutive IDAT chunks (intervening ancillary tEXt chunk) & unknown critical chunk */
    {
        const uint8_t raw5[5] = {0u, 10u, 20u, 30u, 40u};
        byte_vec_t z = {0};
        bv_push(&z, 0x78u);
        bv_push(&z, 0x01u);
        bv_push(&z, 0x01u);
        bv_le16(&z, 5u);
        bv_le16(&z, (uint16_t)(5u ^ 0xFFFFu));
        bv_append(&z, raw5, 5u);
        bv_be32(&z, bs_png_adler32(raw5, 5u));

        size_t half = z.len / 2u;
        byte_vec_t p_nonconsec = {0};
        png_begin(&p_nonconsec, 1u, 1u, 0u);
        png_append_chunk(&p_nonconsec, "IDAT", z.buf, (uint32_t)half);
        const uint8_t txt[8] = {'K', 'e', 'y', '\0', 'V', 'a', 'l', '1'};
        png_append_chunk(&p_nonconsec, "tEXt", txt, sizeof(txt));
        png_append_chunk(&p_nonconsec, "IDAT", z.buf + half, (uint32_t)(z.len - half));
        png_append_chunk(&p_nonconsec, "IEND", NULL, 0u);
        memset(err, 0, sizeof(err));
        ASSERT_TRUE(!bs_png_decode_rgba(p_nonconsec.buf, p_nonconsec.len, &img, err, sizeof(err)));
        ASSERT_TRUE(strstr(err, "Non-consecutive IDAT") != NULL);
        free(p_nonconsec.buf);

        byte_vec_t p_crit = {0};
        png_begin(&p_crit, 1u, 1u, 0u);
        const uint8_t crit_payload[1] = {0x42u};
        png_append_chunk(&p_crit, "CRIT", crit_payload, 1u);
        png_append_chunk(&p_crit, "IDAT", z.buf, (uint32_t)z.len);
        png_append_chunk(&p_crit, "IEND", NULL, 0u);
        memset(err, 0, sizeof(err));
        ASSERT_TRUE(!bs_png_decode_rgba(p_crit.buf, p_crit.len, &img, err, sizeof(err)));
        ASSERT_TRUE(strstr(err, "Unsupported critical PNG chunk") != NULL);
        free(p_crit.buf);
        free(z.buf);
    }

    printf("PASS: Malformed / truncated / bad CRC / bad Adler-32 / Huffman / non-consec IDAT / critical chunk rejections\n");
    return 0;
}

static int test_encoder_multiblock_roundtrip(void) {
    const uint32_t w = 200u, h = 200u; /* raw_len = (200*4+1)*200 = 160200 > 65535 -> 3 stored blocks */
    size_t rgba_len = (size_t)w * (size_t)h * 4u;
    uint8_t *rgba = (uint8_t *)malloc(rgba_len);
    ASSERT_TRUE(rgba != NULL);
    for (size_t i = 0; i < rgba_len; ++i) {
        rgba[i] = (uint8_t)((i * 29u + (i >> 8)) & 0xFFu);
    }
    char err[256] = {0};
    const char *tmp_path = "build/test_png_roundtrip.png";
    ASSERT_TRUE(bs_png_write_rgba(tmp_path, w, h, rgba, err, sizeof(err)));

    bs_png_image_t dec = {0};
    ASSERT_TRUE(bs_png_load_rgba_file(tmp_path, &dec, err, sizeof(err)));
    ASSERT_TRUE(dec.width == w && dec.height == h);
    ASSERT_TRUE(memcmp(dec.rgba, rgba, rgba_len) == 0);
    bs_png_free(&dec);
    free(rgba);
    remove(tmp_path);
    printf("PASS: Pure-C PNG encoder multi-block round-trip (200x200)\n");
    return 0;
}

static int test_all_385_deck_pngs(const char *decks_dir, const char *ref_bin_path) {
    static const char *const k_decks[7] = {
        "anglo_poker", "simplistic", "tango_nuevo", "minimum",
        "minimum_dark", "neoclassical", "neoclassical_4_color"
    };
    static const char *const k_suits[4] = {"club", "diamond", "heart", "spade"};
    static const char *const k_ranks[13] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "jack", "queen", "king"
    };
    static const char *const k_specials[3] = {"joker_black", "joker_red", "back"};

    FILE *rf = NULL;
    if (ref_bin_path && ref_bin_path[0] != '\0') {
        rf = fopen(ref_bin_path, "rb");
        ASSERT_TRUE(rf != NULL);
    }

    size_t decoded_count = 0u;
    for (size_t d = 0; d < 7u; ++d) {
        for (size_t i = 0; i < 55u; ++i) {
            char key[32];
            if (i < 52u) {
                snprintf(key, sizeof(key), "%s_%s", k_suits[i / 13u], k_ranks[i % 13u]);
            } else {
                snprintf(key, sizeof(key), "%s", k_specials[i - 52u]);
            }
            char path[512];
            snprintf(path, sizeof(path), "%s/%s/%s.png", decks_dir, k_decks[d], key);

            bs_png_image_t img = {0};
            char err[256] = {0};
            if (!bs_png_load_rgba_file(path, &img, err, sizeof(err))) {
                fprintf(stderr, "FAIL decoding %s: %s\n", path, err);
                if (rf) fclose(rf);
                return 1;
            }
            ASSERT_TRUE(img.width == 240u && img.height >= 300u && img.height <= 400u);

            if (rf) {
                uint32_t hdr[2] = {0, 0};
                ASSERT_TRUE(fread(hdr, sizeof(uint32_t), 2u, rf) == 2u);
                ASSERT_TRUE(hdr[0] == img.width && hdr[1] == img.height);
                size_t npx = (size_t)img.width * (size_t)img.height * 4u;
                uint8_t *ref_px = (uint8_t *)malloc(npx);
                ASSERT_TRUE(ref_px != NULL);
                ASSERT_TRUE(fread(ref_px, 1u, npx, rf) == npx);
                if (memcmp(img.rgba, ref_px, npx) != 0) {
                    fprintf(stderr, "FAIL bit-exact pixel mismatch vs Python/zlib reference on %s\n", path);
                    free(ref_px);
                    bs_png_free(&img);
                    fclose(rf);
                    return 1;
                }
                free(ref_px);
            }
            bs_png_free(&img);
            decoded_count++;
        }
    }
    if (rf) {
        int extra = fgetc(rf);
        ASSERT_TRUE(extra == EOF);
        fclose(rf);
        printf("PASS: Decoded all %zu/385 deck PNGs with 100%% bit-exact Python/zlib RGBA parity\n", decoded_count);
    } else {
        printf("PASS: Decoded all %zu/385 deck PNGs cleanly\n", decoded_count);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (test_all_filters_and_stored_multi_idat() != 0) return 1;
    if (test_fixed_huffman_overlapping_backref() != 0) return 1;
    if (test_dynamic_huffman_degenerate_tree() != 0) return 1;
    if (test_malformed_and_security_rejections() != 0) return 1;
    if (test_encoder_multiblock_roundtrip() != 0) return 1;

    const char *decks_dir = (argc >= 2) ? argv[1] : "build/decks";
    const char *ref_bin = (argc >= 3) ? argv[2] : NULL;
    if (test_all_385_deck_pngs(decks_dir, ref_bin) != 0) return 1;

    printf("ALL PURE-C PNG TESTS PASSED\n");
    return 0;
}
