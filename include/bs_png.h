#ifndef BS_PNG_H
#define BS_PNG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t width;
    uint32_t height;
    uint8_t *rgba; /* width * height * 4 bytes, freed via bs_png_free */
} bs_png_image_t;

bool bs_png_decode_rgba(const uint8_t *png_bytes,
                        size_t png_len,
                        bs_png_image_t *out_image,
                        char *err_buf,
                        size_t err_cap);

bool bs_png_load_rgba_file(const char *path,
                           bs_png_image_t *out_image,
                           char *err_buf,
                           size_t err_cap);

void bs_png_free(bs_png_image_t *image);

bool bs_png_encode_rgba(uint32_t width,
                        uint32_t height,
                        const uint8_t *rgba,
                        uint8_t **out_png,
                        size_t *out_len,
                        char *err_buf,
                        size_t err_cap);

bool bs_png_write_rgba(const char *path,
                       uint32_t width,
                       uint32_t height,
                       const uint8_t *rgba,
                       char *err_buf,
                       size_t err_cap);

uint32_t bs_png_crc32(const uint8_t *data, size_t len);
uint32_t bs_png_adler32(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BS_PNG_H */
