#include "bs_png.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BS_PNG_MAX_DIM 4096u
#define BS_PNG_MAX_INPUT_BYTES (64u * 1024u * 1024u)
#define BS_PNG_MAX_IDAT_BYTES (64u * 1024u * 1024u)
#define BS_HUFF_MAX_BITS 15
#define BS_HUFF_MAX_SYMS 288

static void set_err(char *err_buf, size_t err_cap, const char *msg) {
    if (err_buf && err_cap > 0u) {
        snprintf(err_buf, err_cap, "%s", msg ? msg : "PNG error");
    }
}

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) |
           ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) |
           (uint32_t)p[3];
}

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static void write_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

uint32_t bs_png_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

uint32_t bs_png_adler32(const uint8_t *data, size_t len) {
    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    for (size_t i = 0; i < len; ++i) {
        s1 += (uint32_t)data[i];
        if (s1 >= 65521u) s1 -= 65521u;
        s2 += s1;
        if (s2 >= 65521u) s2 -= 65521u;
    }
    return (s2 << 16) | s1;
}

/* --- Bitstream & Canonical Huffman --- */

typedef struct {
    const uint8_t *data;
    size_t len;
    size_t byte_pos;
    uint32_t bit_buf;
    int bit_cnt;
} bs_bit_reader_t;

static void br_init(bs_bit_reader_t *br, const uint8_t *data, size_t len) {
    br->data = data;
    br->len = len;
    br->byte_pos = 0u;
    br->bit_buf = 0u;
    br->bit_cnt = 0;
}

static bool br_ensure(bs_bit_reader_t *br, int nbits) {
    while (br->bit_cnt < nbits) {
        if (br->byte_pos >= br->len) {
            return false;
        }
        br->bit_buf |= ((uint32_t)br->data[br->byte_pos++]) << br->bit_cnt;
        br->bit_cnt += 8;
    }
    return true;
}

static int br_read_bits(bs_bit_reader_t *br, int nbits) {
    if (nbits == 0) return 0;
    if (nbits < 0 || nbits > 16) return -1;
    if (!br_ensure(br, nbits)) return -1;
    uint32_t val = br->bit_buf & ((1u << nbits) - 1u);
    br->bit_buf >>= nbits;
    br->bit_cnt -= nbits;
    return (int)val;
}

static void br_align_byte(bs_bit_reader_t *br) {
    int drop = br->bit_cnt & 7;
    br->bit_buf >>= drop;
    br->bit_cnt -= drop;
    while (br->bit_cnt >= 8) {
        /* Return unread whole bytes back to byte_pos */
        br->bit_cnt -= 8;
        br->byte_pos--;
    }
    br->bit_buf = 0u;
    br->bit_cnt = 0;
}

typedef struct {
    uint16_t count[BS_HUFF_MAX_BITS + 1];
    uint16_t symbol[BS_HUFF_MAX_SYMS];
} bs_huff_t;

static bool huff_build(bs_huff_t *h, const uint8_t *lengths, int num_syms, bool allow_empty) {
    if (num_syms <= 0 || num_syms > BS_HUFF_MAX_SYMS) return false;
    memset(h, 0, sizeof(*h));

    int total = 0;
    for (int i = 0; i < num_syms; ++i) {
        if (lengths[i] > BS_HUFF_MAX_BITS) return false;
        if (lengths[i] > 0) {
            h->count[lengths[i]]++;
            total++;
        }
    }

    if (total == 0) {
        return allow_empty;
    }

    int left = 1;
    for (int len = 1; len <= BS_HUFF_MAX_BITS; ++len) {
        left <<= 1;
        left -= (int)h->count[len];
        if (left < 0) {
            return false; /* Over-subscribed Huffman tree */
        }
    }
    /* RFC 1951 permits an incomplete tree only for a single symbol of length 1. */
    if (left > 0 && !(total == 1 && h->count[1] == 1u)) {
        return false;
    }

    uint16_t offs[BS_HUFF_MAX_BITS + 1];
    offs[1] = 0u;
    for (int len = 1; len < BS_HUFF_MAX_BITS; ++len) {
        offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
    }

    for (int sym = 0; sym < num_syms; ++sym) {
        uint8_t l = lengths[sym];
        if (l != 0u) {
            h->symbol[offs[l]++] = (uint16_t)sym;
        }
    }
    return true;
}

static int huff_decode(bs_bit_reader_t *br, const bs_huff_t *h) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= BS_HUFF_MAX_BITS; ++len) {
        int bit = br_read_bits(br, 1);
        if (bit < 0) return -1;
        code |= bit;
        int count = (int)h->count[len];
        if (code - count < first) {
            return (int)h->symbol[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static void build_fixed_trees(bs_huff_t *litlen, bs_huff_t *dist) {
    uint8_t ll_lens[288];
    for (int i = 0; i <= 143; ++i) ll_lens[i] = 8u;
    for (int i = 144; i <= 255; ++i) ll_lens[i] = 9u;
    for (int i = 256; i <= 279; ++i) ll_lens[i] = 7u;
    for (int i = 280; i <= 287; ++i) ll_lens[i] = 8u;
    (void)huff_build(litlen, ll_lens, 288, false);

    uint8_t d_lens[32];
    for (int i = 0; i < 32; ++i) d_lens[i] = 5u;
    (void)huff_build(dist, d_lens, 32, false);
}

static bool inflate_zlib_exact(const uint8_t *src,
                               size_t src_len,
                               uint8_t *dst,
                               size_t expected_dst_len,
                               char *err_buf,
                               size_t err_cap) {
    if (src_len < 6u) {
        set_err(err_buf, err_cap, "Truncated zlib stream");
        return false;
    }

    uint8_t cmf = src[0];
    uint8_t flg = src[1];
    if ((cmf & 0x0Fu) != 8u || (cmf >> 4) > 7u) {
        set_err(err_buf, err_cap, "Unsupported zlib compression method or window");
        return false;
    }
    if (((((uint16_t)cmf << 8) | (uint16_t)flg) % 31u) != 0u) {
        set_err(err_buf, err_cap, "Invalid zlib header checksum");
        return false;
    }
    if ((flg & 0x20u) != 0u) {
        set_err(err_buf, err_cap, "Unsupported zlib preset dictionary");
        return false;
    }

    static const uint16_t k_len_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const uint8_t k_len_extra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const uint16_t k_dist_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static const uint8_t k_dist_extra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };
    static const uint8_t k_cl_order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };

    bs_bit_reader_t br;
    br_init(&br, src + 2u, src_len - 2u);

    size_t out_pos = 0u;
    int bfinal = 0;

    do {
        bfinal = br_read_bits(&br, 1);
        int btype = br_read_bits(&br, 2);
        if (bfinal < 0 || btype < 0) {
            set_err(err_buf, err_cap, "Truncated DEFLATE block header");
            return false;
        }

        if (btype == 0) {
            br_align_byte(&br);
            if (br.byte_pos + 4u > br.len) {
                set_err(err_buf, err_cap, "Truncated stored DEFLATE block");
                return false;
            }
            uint16_t len = read_le16(br.data + br.byte_pos);
            uint16_t nlen = read_le16(br.data + br.byte_pos + 2u);
            br.byte_pos += 4u;
            if ((uint16_t)(len ^ 0xFFFFu) != nlen) {
                set_err(err_buf, err_cap, "Invalid stored DEFLATE block length complement");
                return false;
            }
            if (br.byte_pos + (size_t)len > br.len) {
                set_err(err_buf, err_cap, "Truncated stored DEFLATE block payload");
                return false;
            }
            if (out_pos + (size_t)len > expected_dst_len) {
                set_err(err_buf, err_cap, "Inflated PNG data exceeds expected scanline size");
                return false;
            }
            if (len > 0u) {
                memcpy(dst + out_pos, br.data + br.byte_pos, (size_t)len);
                br.byte_pos += (size_t)len;
                out_pos += (size_t)len;
            }
        } else if (btype == 1 || btype == 2) {
            bs_huff_t litlen_tree;
            bs_huff_t dist_tree;

            if (btype == 1) {
                build_fixed_trees(&litlen_tree, &dist_tree);
            } else {
                int hlit_r = br_read_bits(&br, 5);
                int hdist_r = br_read_bits(&br, 5);
                int hclen_r = br_read_bits(&br, 4);
                if (hlit_r < 0 || hdist_r < 0 || hclen_r < 0) {
                    set_err(err_buf, err_cap, "Truncated dynamic Huffman header");
                    return false;
                }
                int nlit = hlit_r + 257;
                int ndist = hdist_r + 1;
                int nclen = hclen_r + 4;
                if (nlit > 286 || ndist > 32) {
                    set_err(err_buf, err_cap, "Invalid HLIT/HDIST count");
                    return false;
                }

                uint8_t cl_lens[19];
                memset(cl_lens, 0, sizeof(cl_lens));
                for (int i = 0; i < nclen; ++i) {
                    int v = br_read_bits(&br, 3);
                    if (v < 0) {
                        set_err(err_buf, err_cap, "Truncated code-length table");
                        return false;
                    }
                    cl_lens[k_cl_order[i]] = (uint8_t)v;
                }

                bs_huff_t cl_tree;
                if (!huff_build(&cl_tree, cl_lens, 19, false)) {
                    set_err(err_buf, err_cap, "Invalid code-length Huffman tree");
                    return false;
                }

                uint8_t lengths[286 + 32];
                memset(lengths, 0, sizeof(lengths));
                int total_lens = nlit + ndist;
                int idx = 0;
                while (idx < total_lens) {
                    int sym = huff_decode(&br, &cl_tree);
                    if (sym < 0) {
                        set_err(err_buf, err_cap, "Invalid code-length Huffman symbol");
                        return false;
                    }
                    if (sym < 16) {
                        lengths[idx++] = (uint8_t)sym;
                    } else {
                        int rep = 0;
                        uint8_t fill = 0u;
                        if (sym == 16) {
                            if (idx == 0) {
                                set_err(err_buf, err_cap, "Invalid code-length repeat at index 0");
                                return false;
                            }
                            int ex = br_read_bits(&br, 2);
                            if (ex < 0) {
                                set_err(err_buf, err_cap, "Truncated code-length repeat");
                                return false;
                            }
                            fill = lengths[idx - 1];
                            rep = 3 + ex;
                        } else if (sym == 17) {
                            int ex = br_read_bits(&br, 3);
                            if (ex < 0) {
                                set_err(err_buf, err_cap, "Truncated zero repeat");
                                return false;
                            }
                            rep = 3 + ex;
                        } else {
                            int ex = br_read_bits(&br, 7);
                            if (ex < 0) {
                                set_err(err_buf, err_cap, "Truncated long zero repeat");
                                return false;
                            }
                            rep = 11 + ex;
                        }
                        if (idx + rep > total_lens) {
                            set_err(err_buf, err_cap, "Code-length repeat overflows HLIT+HDIST");
                            return false;
                        }
                        for (int r = 0; r < rep; ++r) {
                            lengths[idx++] = fill;
                        }
                    }
                }

                if (lengths[256] == 0u) {
                    set_err(err_buf, err_cap, "Missing end-of-block symbol in literal/length tree");
                    return false;
                }
                if (!huff_build(&litlen_tree, lengths, nlit, false)) {
                    set_err(err_buf, err_cap, "Invalid literal/length Huffman tree");
                    return false;
                }
                if (!huff_build(&dist_tree, lengths + nlit, ndist, true)) {
                    set_err(err_buf, err_cap, "Invalid distance Huffman tree");
                    return false;
                }
            }

            for (;;) {
                int sym = huff_decode(&br, &litlen_tree);
                if (sym < 0) {
                    set_err(err_buf, err_cap, "Invalid literal/length Huffman code");
                    return false;
                }
                if (sym < 256) {
                    if (out_pos >= expected_dst_len) {
                        set_err(err_buf, err_cap, "Inflated PNG data exceeds expected scanline size");
                        return false;
                    }
                    dst[out_pos++] = (uint8_t)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    if (sym > 285) {
                        set_err(err_buf, err_cap, "Invalid DEFLATE length symbol");
                        return false;
                    }
                    int lidx = sym - 257;
                    int lex = br_read_bits(&br, (int)k_len_extra[lidx]);
                    if (lex < 0) {
                        set_err(err_buf, err_cap, "Truncated DEFLATE length extra bits");
                        return false;
                    }
                    size_t length = (size_t)k_len_base[lidx] + (size_t)lex;

                    int dsym = huff_decode(&br, &dist_tree);
                    if (dsym < 0 || dsym >= 30) {
                        set_err(err_buf, err_cap, "Invalid DEFLATE distance code");
                        return false;
                    }
                    int dex = br_read_bits(&br, (int)k_dist_extra[dsym]);
                    if (dex < 0) {
                        set_err(err_buf, err_cap, "Truncated DEFLATE distance extra bits");
                        return false;
                    }
                    size_t distance = (size_t)k_dist_base[dsym] + (size_t)dex;

                    if (distance == 0u || distance > out_pos) {
                        set_err(err_buf, err_cap, "DEFLATE back-reference before start of output");
                        return false;
                    }
                    if (length > expected_dst_len - out_pos) {
                        set_err(err_buf, err_cap, "Inflated PNG data exceeds expected scanline size");
                        return false;
                    }
                    /* Byte-by-byte copy handles overlapping back-references (distance < length) */
                    for (size_t k = 0; k < length; ++k) {
                        dst[out_pos + k] = dst[out_pos + k - distance];
                    }
                    out_pos += length;
                }
            }
        } else {
            set_err(err_buf, err_cap, "Invalid DEFLATE block type 3");
            return false;
        }
    } while (!bfinal);

    if (out_pos != expected_dst_len) {
        set_err(err_buf, err_cap, "Inflated PNG size mismatch");
        return false;
    }

    br_align_byte(&br);
    if (br.byte_pos + 4u > br.len) {
        set_err(err_buf, err_cap, "Truncated zlib Adler-32 trailer");
        return false;
    }
    uint32_t expected_adler = read_be32(br.data + br.byte_pos);
    uint32_t actual_adler = bs_png_adler32(dst, out_pos);
    if (expected_adler != actual_adler) {
        set_err(err_buf, err_cap, "Zlib Adler-32 checksum mismatch");
        return false;
    }
    if (br.byte_pos + 4u != br.len) {
        set_err(err_buf, err_cap, "Unexpected trailing bytes after zlib stream");
        return false;
    }
    return true;
}

static uint8_t paeth_predictor(uint8_t a_in, uint8_t b_in, uint8_t c_in) {
    int a = (int)a_in;
    int b = (int)b_in;
    int c = (int)c_in;
    int p = a + b - c;
    int pa = p >= a ? (p - a) : (a - p);
    int pb = p >= b ? (p - b) : (b - p);
    int pc = p >= c ? (p - c) : (c - p);
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    if (pb <= pc) return (uint8_t)b;
    return (uint8_t)c;
}

static bool unfilter_rgba8(uint32_t w,
                           uint32_t h,
                           const uint8_t *raw,
                           uint8_t *out_rgba,
                           char *err_buf,
                           size_t err_cap) {
    size_t row_bytes = (size_t)w * 4u;
    size_t stride = row_bytes + 1u;

    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t *src = raw + (size_t)y * stride;
        uint8_t ftype = src[0];
        const uint8_t *in = src + 1u;
        uint8_t *dst = out_rgba + (size_t)y * row_bytes;
        const uint8_t *prev = (y > 0u) ? (out_rgba + (size_t)(y - 1u) * row_bytes) : NULL;

        switch (ftype) {
            case 0u: /* None */
                memcpy(dst, in, row_bytes);
                break;
            case 1u: /* Sub */
                for (size_t i = 0; i < row_bytes; ++i) {
                    uint8_t a = (i >= 4u) ? dst[i - 4u] : 0u;
                    dst[i] = (uint8_t)((in[i] + a) & 0xFFu);
                }
                break;
            case 2u: /* Up */
                for (size_t i = 0; i < row_bytes; ++i) {
                    uint8_t b = prev ? prev[i] : 0u;
                    dst[i] = (uint8_t)((in[i] + b) & 0xFFu);
                }
                break;
            case 3u: /* Average */
                for (size_t i = 0; i < row_bytes; ++i) {
                    uint8_t a = (i >= 4u) ? dst[i - 4u] : 0u;
                    uint8_t b = prev ? prev[i] : 0u;
                    dst[i] = (uint8_t)((in[i] + (((unsigned)a + (unsigned)b) >> 1)) & 0xFFu);
                }
                break;
            case 4u: /* Paeth */
                for (size_t i = 0; i < row_bytes; ++i) {
                    uint8_t a = (i >= 4u) ? dst[i - 4u] : 0u;
                    uint8_t b = prev ? prev[i] : 0u;
                    uint8_t c = (prev && i >= 4u) ? prev[i - 4u] : 0u;
                    dst[i] = (uint8_t)((in[i] + paeth_predictor(a, b, c)) & 0xFFu);
                }
                break;
            default:
                set_err(err_buf, err_cap, "Unsupported PNG scanline filter type");
                return false;
        }
    }
    return true;
}

bool bs_png_decode_rgba(const uint8_t *png_bytes,
                        size_t png_len,
                        bs_png_image_t *out_image,
                        char *err_buf,
                        size_t err_cap) {
    if (out_image) {
        out_image->width = 0u;
        out_image->height = 0u;
        out_image->rgba = NULL;
    }
    if (!png_bytes || !out_image || png_len < 8u || png_len > BS_PNG_MAX_INPUT_BYTES) {
        set_err(err_buf, err_cap, "Invalid or oversized PNG input");
        return false;
    }

    static const uint8_t k_sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    if (memcmp(png_bytes, k_sig, 8u) != 0) {
        set_err(err_buf, err_cap, "Invalid PNG signature");
        return false;
    }

    size_t pos = 8u;
    bool saw_ihdr = false;
    bool saw_iend = false;
    bool in_idat = false;
    bool idat_finished = false;
    uint32_t w = 0u;
    uint32_t h = 0u;

    uint8_t *idat_buf = NULL;
    size_t idat_len = 0u;
    size_t idat_cap = 0u;

    while (pos < png_len) {
        if (png_len - pos < 12u) {
            set_err(err_buf, err_cap, "Truncated PNG chunk header");
            free(idat_buf);
            return false;
        }
        uint32_t chunk_len = read_be32(png_bytes + pos);
        const uint8_t *ctype = png_bytes + pos + 4u;
        if ((size_t)chunk_len > png_len - (pos + 12u)) {
            set_err(err_buf, err_cap, "Truncated PNG chunk payload");
            free(idat_buf);
            return false;
        }
        const uint8_t *payload = png_bytes + pos + 8u;
        uint32_t expected_crc = read_be32(png_bytes + pos + 8u + (size_t)chunk_len);
        uint32_t actual_crc = bs_png_crc32(ctype, 4u + (size_t)chunk_len);
        if (expected_crc != actual_crc) {
            set_err(err_buf, err_cap, "PNG chunk CRC mismatch");
            free(idat_buf);
            return false;
        }
        pos += 12u + (size_t)chunk_len;

        if (!saw_ihdr) {
            if (memcmp(ctype, "IHDR", 4u) != 0 || chunk_len != 13u) {
                set_err(err_buf, err_cap, "First PNG chunk must be valid 13-byte IHDR");
                free(idat_buf);
                return false;
            }
            w = read_be32(payload + 0u);
            h = read_be32(payload + 4u);
            uint8_t bd = payload[8];
            uint8_t ct = payload[9];
            uint8_t comp = payload[10];
            uint8_t flt = payload[11];
            uint8_t inter = payload[12];
            if (w == 0u || h == 0u || w > BS_PNG_MAX_DIM || h > BS_PNG_MAX_DIM) {
                set_err(err_buf, err_cap, "PNG dimensions out of supported range (1..4096)");
                free(idat_buf);
                return false;
            }
            if (bd != 8u || ct != 6u || comp != 0u || flt != 0u || inter != 0u) {
                set_err(err_buf, err_cap, "Unsupported PNG format (requires non-interlaced 8-bit RGBA)");
                free(idat_buf);
                return false;
            }
            saw_ihdr = true;
            continue;
        }

        if (memcmp(ctype, "IHDR", 4u) == 0) {
            set_err(err_buf, err_cap, "Duplicate IHDR chunk");
            free(idat_buf);
            return false;
        }

        if (memcmp(ctype, "IDAT", 4u) == 0) {
            if (idat_finished) {
                set_err(err_buf, err_cap, "Non-consecutive IDAT chunks");
                free(idat_buf);
                return false;
            }
            in_idat = true;
            if ((size_t)chunk_len > BS_PNG_MAX_IDAT_BYTES - idat_len) {
                set_err(err_buf, err_cap, "PNG IDAT stream exceeds maximum cap");
                free(idat_buf);
                return false;
            }
            if (idat_len + (size_t)chunk_len > idat_cap) {
                size_t new_cap = idat_cap ? idat_cap : 4096u;
                while (new_cap < idat_len + (size_t)chunk_len) {
                    if (new_cap > BS_PNG_MAX_IDAT_BYTES / 2u) {
                        new_cap = BS_PNG_MAX_IDAT_BYTES;
                        break;
                    }
                    new_cap *= 2u;
                }
                uint8_t *nb = (uint8_t *)realloc(idat_buf, new_cap);
                if (!nb) {
                    set_err(err_buf, err_cap, "Out of memory buffering PNG IDAT");
                    free(idat_buf);
                    return false;
                }
                idat_buf = nb;
                idat_cap = new_cap;
            }
            if (chunk_len > 0u) {
                memcpy(idat_buf + idat_len, payload, (size_t)chunk_len);
                idat_len += (size_t)chunk_len;
            }
        } else if (memcmp(ctype, "IEND", 4u) == 0) {
            if (chunk_len != 0u) {
                set_err(err_buf, err_cap, "Invalid non-empty IEND chunk");
                free(idat_buf);
                return false;
            }
            saw_iend = true;
            break;
        } else {
            if (in_idat) {
                idat_finished = true;
            }
            /* Ancillary bit is bit 5 of byte 0 (0x20). Reject unknown critical chunks. */
            if ((ctype[0] & 0x20u) == 0u) {
                set_err(err_buf, err_cap, "Unsupported critical PNG chunk");
                free(idat_buf);
                return false;
            }
        }
    }

    if (!saw_ihdr || !saw_iend || idat_len == 0u) {
        set_err(err_buf, err_cap, "Missing IHDR, IDAT, or IEND chunk");
        free(idat_buf);
        return false;
    }

    /* Overflow-checked expected buffer sizes: stride = w*4 + 1, raw = stride * h, rgba = w*4 * h */
    if ((size_t)w > (SIZE_MAX - 1u) / 4u) {
        set_err(err_buf, err_cap, "PNG row byte overflow");
        free(idat_buf);
        return false;
    }
    size_t row_bytes = (size_t)w * 4u;
    size_t stride = row_bytes + 1u;
    if ((size_t)h > SIZE_MAX / stride) {
        set_err(err_buf, err_cap, "PNG buffer size overflow");
        free(idat_buf);
        return false;
    }
    size_t raw_len = stride * (size_t)h;
    size_t rgba_len = row_bytes * (size_t)h;

    uint8_t *raw = (uint8_t *)malloc(raw_len);
    uint8_t *rgba = (uint8_t *)malloc(rgba_len);
    if (!raw || !rgba) {
        set_err(err_buf, err_cap, "Out of memory decoding PNG");
        free(raw);
        free(rgba);
        free(idat_buf);
        return false;
    }

    bool ok = inflate_zlib_exact(idat_buf, idat_len, raw, raw_len, err_buf, err_cap);
    free(idat_buf);
    if (ok) {
        ok = unfilter_rgba8(w, h, raw, rgba, err_buf, err_cap);
    }
    free(raw);

    if (!ok) {
        free(rgba);
        return false;
    }

    out_image->width = w;
    out_image->height = h;
    out_image->rgba = rgba;
    return true;
}

bool bs_png_load_rgba_file(const char *path,
                           bs_png_image_t *out_image,
                           char *err_buf,
                           size_t err_cap) {
    if (out_image) {
        out_image->width = 0u;
        out_image->height = 0u;
        out_image->rgba = NULL;
    }
    if (!path || path[0] == '\0') {
        set_err(err_buf, err_cap, "Empty PNG file path");
        return false;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        set_err(err_buf, err_cap, "Failed to open PNG file");
        return false;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        set_err(err_buf, err_cap, "Failed to seek PNG file");
        return false;
    }
    long fsz = ftell(f);
    if (fsz <= 0 || (size_t)fsz > BS_PNG_MAX_INPUT_BYTES || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        set_err(err_buf, err_cap, "Invalid or oversized PNG file");
        return false;
    }
    size_t len = (size_t)fsz;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf) {
        fclose(f);
        set_err(err_buf, err_cap, "Out of memory reading PNG file");
        return false;
    }
    size_t got = fread(buf, 1u, len, f);
    fclose(f);
    if (got != len) {
        free(buf);
        set_err(err_buf, err_cap, "Short read on PNG file");
        return false;
    }
    bool ok = bs_png_decode_rgba(buf, len, out_image, err_buf, err_cap);
    free(buf);
    return ok;
}

void bs_png_free(bs_png_image_t *image) {
    if (!image) return;
    free(image->rgba);
    image->rgba = NULL;
    image->width = 0u;
    image->height = 0u;
}

static void write_chunk(uint8_t *dst, const char type[4], const uint8_t *payload, uint32_t payload_len) {
    write_be32(dst, payload_len);
    memcpy(dst + 4u, type, 4u);
    if (payload_len > 0u && payload) {
        memcpy(dst + 8u, payload, payload_len);
    }
    uint32_t crc = bs_png_crc32(dst + 4u, 4u + (size_t)payload_len);
    write_be32(dst + 8u + (size_t)payload_len, crc);
}

bool bs_png_encode_rgba(uint32_t width,
                        uint32_t height,
                        const uint8_t *rgba,
                        uint8_t **out_png,
                        size_t *out_len,
                        char *err_buf,
                        size_t err_cap) {
    if (out_png) *out_png = NULL;
    if (out_len) *out_len = 0u;
    if (!rgba || !out_png || !out_len || width == 0u || height == 0u ||
        width > BS_PNG_MAX_DIM || height > BS_PNG_MAX_DIM) {
        set_err(err_buf, err_cap, "Invalid PNG encode arguments");
        return false;
    }

    size_t row_bytes = (size_t)width * 4u;
    size_t stride = row_bytes + 1u;
    if ((size_t)height > SIZE_MAX / stride) {
        set_err(err_buf, err_cap, "PNG encode size overflow");
        return false;
    }
    size_t raw_len = stride * (size_t)height;
    uint8_t *raw = (uint8_t *)malloc(raw_len);
    if (!raw) {
        set_err(err_buf, err_cap, "Out of memory encoding PNG");
        return false;
    }
    for (uint32_t y = 0; y < height; ++y) {
        uint8_t *dst = raw + (size_t)y * stride;
        dst[0] = 0u; /* Filter None */
        memcpy(dst + 1u, rgba + (size_t)y * row_bytes, row_bytes);
    }

    /* Stored DEFLATE blocks (max 65535 bytes per block) inside zlib stream */
    size_t num_blocks = (raw_len + 65534u) / 65535u;
    if (num_blocks == 0u) num_blocks = 1u;
    size_t zlib_len = 2u + raw_len + num_blocks * 5u + 4u;
    if (zlib_len > UINT32_MAX - 64u) {
        free(raw);
        set_err(err_buf, err_cap, "Encoded PNG too large");
        return false;
    }

    size_t total_len = 8u + (12u + 13u) + (12u + zlib_len) + 12u;
    uint8_t *out = (uint8_t *)malloc(total_len);
    if (!out) {
        free(raw);
        set_err(err_buf, err_cap, "Out of memory allocating encoded PNG");
        return false;
    }

    static const uint8_t k_sig[8] = {0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n'};
    memcpy(out, k_sig, 8u);
    size_t pos = 8u;

    uint8_t ihdr[13];
    write_be32(ihdr + 0u, width);
    write_be32(ihdr + 4u, height);
    ihdr[8] = 8u;
    ihdr[9] = 6u;
    ihdr[10] = 0u;
    ihdr[11] = 0u;
    ihdr[12] = 0u;
    write_chunk(out + pos, "IHDR", ihdr, 13u);
    pos += 12u + 13u;

    /* Build IDAT chunk payload directly in place */
    uint8_t *idat_hdr = out + pos;
    write_be32(idat_hdr, (uint32_t)zlib_len);
    memcpy(idat_hdr + 4u, "IDAT", 4u);
    uint8_t *zp = idat_hdr + 8u;
    zp[0] = 0x78u;
    zp[1] = 0x01u;
    size_t zpos = 2u;

    size_t rem = raw_len;
    size_t rpos = 0u;
    while (rem > 0u || rpos == 0u) {
        uint16_t blen = (rem > 65535u) ? 65535u : (uint16_t)rem;
        bool last = (rem - (size_t)blen) == 0u;
        zp[zpos++] = last ? 0x01u : 0x00u;
        write_le16(zp + zpos, blen);
        zpos += 2u;
        write_le16(zp + zpos, (uint16_t)(blen ^ 0xFFFFu));
        zpos += 2u;
        if (blen > 0u) {
            memcpy(zp + zpos, raw + rpos, blen);
            zpos += (size_t)blen;
            rpos += (size_t)blen;
            rem -= (size_t)blen;
        } else {
            break;
        }
    }
    uint32_t adler = bs_png_adler32(raw, raw_len);
    write_be32(zp + zpos, adler);
    zpos += 4u;
    free(raw);

    uint32_t idat_crc = bs_png_crc32(idat_hdr + 4u, 4u + zpos);
    write_be32(idat_hdr + 8u + zpos, idat_crc);
    pos += 12u + zpos;

    write_chunk(out + pos, "IEND", NULL, 0u);
    pos += 12u;

    *out_png = out;
    *out_len = pos;
    return true;
}

bool bs_png_write_rgba(const char *path,
                       uint32_t width,
                       uint32_t height,
                       const uint8_t *rgba,
                       char *err_buf,
                       size_t err_cap) {
    if (!path || path[0] == '\0') {
        set_err(err_buf, err_cap, "Empty output PNG path");
        return false;
    }
    uint8_t *png = NULL;
    size_t png_len = 0u;
    if (!bs_png_encode_rgba(width, height, rgba, &png, &png_len, err_buf, err_cap)) {
        return false;
    }
    FILE *f = fopen(path, "wb");
    if (!f) {
        free(png);
        set_err(err_buf, err_cap, "Failed to open PNG output file");
        return false;
    }
    size_t wrote = fwrite(png, 1u, png_len, f);
    int rc = fclose(f);
    free(png);
    if (wrote != png_len || rc != 0) {
        set_err(err_buf, err_cap, "Failed writing PNG output file");
        return false;
    }
    return true;
}
