#include "bs_catalog.h"
#include "bs_games_catalog.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *game_id;
    const char *display_name;
} bs_display_override_t;

static const bs_display_override_t k_display_overrides[] = {
    {"auld-lang-syne", "Auld Lang Syne"},
    {"bakers-dozen", "Baker's Dozen"},
    {"bakers-game", "Baker's Game"},
    {"freecell", "FreeCell"},
    {"kings-audience", "King's Audience"},
    {"napoleons-tomb", "Napoleon's Tomb"},
    {"thumb-and-pouch", "Thumb and Pouch"},
    {"will-o-the-wisp", "Will o' the Wisp"},
};

size_t bs_catalog_count(void) {
    return (size_t)BS_CANONICAL_GAME_COUNT;
}

const char *bs_catalog_game_id(size_t index) {
    if (index >= (size_t)BS_CANONICAL_GAME_COUNT) {
        return NULL;
    }
    return BS_CANONICAL_GAMES[index];
}

bool bs_catalog_contains(const char *game_id) {
    if (!game_id || game_id[0] == '\0') {
        return false;
    }
    for (size_t i = 0; i < (size_t)BS_CANONICAL_GAME_COUNT; ++i) {
        if (strcmp(BS_CANONICAL_GAMES[i], game_id) == 0) {
            return true;
        }
    }
    return false;
}

void bs_catalog_format_display_name(const char *game_id, char *out_buf, size_t cap) {
    if (!out_buf || cap == 0) {
        return;
    }
    out_buf[0] = '\0';
    if (!game_id || game_id[0] == '\0') {
        return;
    }

    for (size_t i = 0; i < sizeof(k_display_overrides) / sizeof(k_display_overrides[0]); ++i) {
        if (strcmp(game_id, k_display_overrides[i].game_id) == 0) {
            snprintf(out_buf, cap, "%s", k_display_overrides[i].display_name);
            return;
        }
    }

    size_t out_i = 0;
    bool word_start = true;
    for (const char *p = game_id; *p != '\0' && out_i + 1 < cap; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '-' || c == '_') {
            out_buf[out_i++] = ' ';
            word_start = true;
        } else if (word_start) {
            out_buf[out_i++] = (char)toupper(c);
            word_start = false;
        } else {
            out_buf[out_i++] = (char)c;
        }
    }
    out_buf[out_i] = '\0';
}
