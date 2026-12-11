#ifndef BS_CATALOG_H
#define BS_CATALOG_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

size_t bs_catalog_count(void);
const char *bs_catalog_game_id(size_t index);
bool bs_catalog_contains(const char *game_id);
void bs_catalog_format_display_name(const char *game_id, char *out_buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* BS_CATALOG_H */
