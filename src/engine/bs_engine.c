#include "bs_engine_internal.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wchar.h>
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *bs_strdup(const char *s) {
    if (!s) {
        return NULL;
    }
    size_t len = strlen(s);
    char *out = (char *)malloc(len + 1);
    if (!out) {
        return NULL;
    }
    memcpy(out, s, len + 1);
    return out;
}

void bs_engine_set_error(bs_engine_t *engine, const char *fmt, ...) {
    if (!engine || !fmt) {
        return;
    }
    va_list ap;
    va_list ap_copy;
    va_start(ap, fmt);
    va_copy(ap_copy, ap);
    int needed = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (needed < 0) {
        va_end(ap_copy);
        return;
    }
    char *buf = (char *)malloc((size_t)needed + 1);
    if (!buf) {
        va_end(ap_copy);
        return;
    }
    vsnprintf(buf, (size_t)needed + 1, fmt, ap_copy);
    va_end(ap_copy);
    free(engine->last_error);
    engine->last_error = buf;
}

bool bs_is_valid_utf8(const char *s) {
    if (!s) {
        return false;
    }
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned char c = *p;
        if (c < 0x80u) {
            p += 1;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (c < 0xC2u || (p[1] & 0xC0u) != 0x80u) {
                return false;
            }
            p += 2;
        } else if ((c & 0xF0u) == 0xE0u) {
            if ((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u) {
                return false;
            }
            if (c == 0xE0u && p[1] < 0xA0u) {
                return false;
            }
            if (c == 0xEDu && p[1] >= 0xA0u) {
                return false;
            }
            p += 3;
        } else if ((c & 0xF8u) == 0xF0u) {
            if ((p[1] & 0xC0u) != 0x80u || (p[2] & 0xC0u) != 0x80u || (p[3] & 0xC0u) != 0x80u) {
                return false;
            }
            if (c == 0xF0u && p[1] < 0x90u) {
                return false;
            }
            if (c == 0xF4u && p[1] > 0x8Fu) {
                return false;
            }
            if (c > 0xF4u) {
                return false;
            }
            p += 4;
        } else {
            return false;
        }
    }
    return true;
}

FILE *bs_fopen_utf8(const char *utf8_path, const char *mode) {
    if (!utf8_path || !mode) {
        return NULL;
    }
#ifdef _WIN32
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path, -1, NULL, 0);
    if (wlen <= 0) {
        return NULL;
    }
    wchar_t *wpath = (wchar_t *)malloc((size_t)wlen * sizeof(wchar_t));
    if (!wpath) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8_path, -1, wpath, wlen) <= 0) {
        free(wpath);
        return NULL;
    }
    wchar_t wmode[16];
    size_t mi = 0;
    while (mode[mi] != '\0' && mi + 1u < sizeof(wmode) / sizeof(wmode[0])) {
        wmode[mi] = (wchar_t)(unsigned char)mode[mi];
        mi++;
    }
    if (mode[mi] != '\0') {
        free(wpath);
        return NULL;
    }
    wmode[mi] = L'\0';
    FILE *f = _wfopen(wpath, wmode);
    free(wpath);
    return f;
#else
    return fopen(utf8_path, mode);
#endif
}

char *bs_read_text_file(const char *path, size_t *out_len) {
    if (!path) {
        return NULL;
    }
    FILE *f = bs_fopen_utf8(path, "rb");
    if (!f) {
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t n = 0;
    if (sz > 0) {
        n = fread(buf, 1, (size_t)sz, f);
        if (n != (size_t)sz) {
            free(buf);
            fclose(f);
            return NULL;
        }
    }
    buf[n] = '\0';
    fclose(f);
    if (out_len) {
        *out_len = n;
    }
    return buf;
}

char *bs_path_join_scm(const char *dir, const char *name_or_file) {
    if (!dir || !name_or_file) {
        return NULL;
    }
    size_t dlen = strlen(dir);
    size_t nlen = strlen(name_or_file);
    bool need_slash = (dlen > 0 && dir[dlen - 1] != '/' && dir[dlen - 1] != '\\');
    bool has_scm = (nlen >= 4 && strcmp(name_or_file + nlen - 4, ".scm") == 0);
    size_t total = dlen + (need_slash ? 1u : 0u) + nlen + (has_scm ? 0u : 4u) + 1u;
    char *out = (char *)malloc(total);
    if (!out) {
        return NULL;
    }
    snprintf(out, total, "%s%s%s%s",
             dir,
             need_slash ? "/" : "",
             name_or_file,
             has_scm ? "" : ".scm");
    return out;
}

static bool is_valid_game_id(const char *game_id) {
    if (!game_id || game_id[0] == '\0' || !bs_is_valid_utf8(game_id)) {
        return false;
    }
    if (strstr(game_id, "..") != NULL) {
        return false;
    }
    for (const char *p = game_id; *p; ++p) {
        if (*p == '/' || *p == '\\') {
            return false;
        }
    }
    return true;
}

/* --- Shared primitive handlers --- */

void bs_prim_set_feature_word(bs_engine_t *engine, uint32_t mask) {
    engine->features = mask;
}

uint32_t bs_prim_get_feature_word(const bs_engine_t *engine) {
    return engine->features;
}

void bs_prim_set_statusbar(bs_engine_t *engine, const char *msg) {
    if (!msg) {
        return;
    }
    char *copy = bs_strdup(msg);
    if (!copy) {
        return;
    }
    free(engine->statusbar);
    engine->statusbar = copy;
}

void bs_prim_reset_surface(bs_engine_t *engine) {
    for (size_t i = 0; i < engine->slot_count; ++i) {
        free(engine->slots[i].cards_buf);
    }
    free(engine->slots);
    engine->slots = NULL;
    engine->slot_count = 0;
    engine->slot_cap = 0;
}

bool bs_prim_set_cards(bs_slot_internal_t *slot, const bs_card_t *cards, size_t n_cards) {
    if (!slot) {
        return false;
    }
    if (n_cards == slot->pub.card_count &&
        (n_cards == 0 || memcmp(slot->cards_buf, cards, n_cards * sizeof(bs_card_t)) == 0)) {
        return true;
    }
    if (n_cards > slot->cards_cap) {
        size_t new_cap = slot->cards_cap ? slot->cards_cap : 32u;
        while (new_cap < n_cards) {
            new_cap *= 2u;
        }
        bs_card_t *new_buf = (bs_card_t *)realloc(slot->cards_buf, new_cap * sizeof(bs_card_t));
        if (!new_buf) {
            return false;
        }
        slot->cards_buf = new_buf;
        slot->cards_cap = new_cap;
    }
    if (n_cards > 0 && cards) {
        memcpy(slot->cards_buf, cards, n_cards * sizeof(bs_card_t));
    }
    slot->pub.cards = slot->cards_buf;
    slot->pub.card_count = n_cards;
    return true;
}

static bool slot_append_cards(bs_slot_internal_t *slot, const bs_card_t *cards, size_t n_cards) {
    if (!slot || (n_cards > 0 && !cards)) {
        return false;
    }
    if (n_cards == 0) {
        return true;
    }
    size_t needed = slot->pub.card_count + n_cards;
    if (needed > slot->cards_cap) {
        size_t new_cap = slot->cards_cap ? slot->cards_cap : 32u;
        while (new_cap < needed) {
            new_cap *= 2u;
        }
        bs_card_t *new_buf = (bs_card_t *)realloc(slot->cards_buf, new_cap * sizeof(bs_card_t));
        if (!new_buf) {
            return false;
        }
        slot->cards_buf = new_buf;
        slot->cards_cap = new_cap;
    }
    memcpy(slot->cards_buf + slot->pub.card_count, cards, n_cards * sizeof(bs_card_t));
    slot->pub.cards = slot->cards_buf;
    slot->pub.card_count = needed;
    return true;
}

bool bs_prim_add_slot(bs_engine_t *engine, int id, bs_slot_type_t type,
                      bs_expansion_mode_t exp_mode, int exp_depth,
                      double x, double y,
                      const bs_card_t *cards, size_t n_cards) {
    if (!engine || engine->state > BS_STATE_BEGIN) {
        return false;
    }
    if (engine->slot_count == engine->slot_cap) {
        size_t new_cap = engine->slot_cap ? engine->slot_cap * 2u : 16u;
        bs_slot_internal_t *new_slots = (bs_slot_internal_t *)realloc(
            engine->slots, new_cap * sizeof(bs_slot_internal_t));
        if (!new_slots) {
            return false;
        }
        engine->slots = new_slots;
        engine->slot_cap = new_cap;
    }
    bs_slot_internal_t *slot = &engine->slots[engine->slot_count];
    memset(slot, 0, sizeof(*slot));
    slot->pub.id = id;
    slot->pub.type = type;
    slot->pub.expansion_mode = exp_mode;
    slot->pub.expansion_depth = exp_depth;
    slot->pub.x = x;
    slot->pub.y = y;
    slot->cards_cap = n_cards > 32u ? n_cards : 32u;
    slot->cards_buf = (bs_card_t *)malloc(slot->cards_cap * sizeof(bs_card_t));
    if (!slot->cards_buf) {
        return false;
    }
    slot->pub.cards = slot->cards_buf;
    slot->pub.card_count = 0;
    if (!bs_prim_set_cards(slot, cards, n_cards)) {
        free(slot->cards_buf);
        slot->cards_buf = NULL;
        return false;
    }
    engine->slot_count++;
    return true;
}

bs_slot_internal_t *bs_prim_find_slot(bs_engine_t *engine, int slot_id) {
    if (!engine) {
        return NULL;
    }
    for (size_t i = 0; i < engine->slot_count; ++i) {
        if (engine->slots[i].pub.id == slot_id) {
            return &engine->slots[i];
        }
    }
    return NULL;
}

bool bs_prim_set_x_expansion(bs_engine_t *engine, int slot_id, double dx) {
    bs_slot_internal_t *slot = bs_prim_find_slot(engine, slot_id);
    if (!slot) {
        return false;
    }
    bool is_right = (slot->pub.expansion_mode == BS_EXPAND_RIGHT ||
                     slot->pub.expansion_mode == BS_EXPAND_PARTIAL_RIGHT);
    if (!is_right || slot->pub.dy_set) {
        return false;
    }
    slot->pub.dx = dx;
    slot->pub.dx_set = true;
    return true;
}

bool bs_prim_set_y_expansion(bs_engine_t *engine, int slot_id, double dy) {
    bs_slot_internal_t *slot = bs_prim_find_slot(engine, slot_id);
    if (!slot) {
        return false;
    }
    bool is_down = (slot->pub.expansion_mode == BS_EXPAND_DOWN ||
                    slot->pub.expansion_mode == BS_EXPAND_PARTIAL_DOWN);
    if (!is_down || slot->pub.dx_set) {
        return false;
    }
    slot->pub.dy = dy;
    slot->pub.dy_set = true;
    return true;
}

uint32_t bs_prim_aisleriot_random(bs_engine_t *engine, uint32_t bound) {
    return bs_rng_int_range(&engine->rng, bound);
}

void bs_prim_update_score(bs_engine_t *engine, const char *score) {
    if (!score) {
        return;
    }
    if (engine->score && strcmp(engine->score, score) == 0) {
        return;
    }
    char *copy = bs_strdup(score);
    if (!copy) {
        return;
    }
    free(engine->score);
    engine->score = copy;
}

bool bs_prim_format_hint(int kind, const char *str1, const char *str2, char **out_hint) {
    if (!out_hint) {
        return false;
    }
    *out_hint = NULL;
    if (kind == 0) {
        if (!str1) {
            return false;
        }
        *out_hint = bs_strdup(str1);
        return *out_hint != NULL;
    }
    if (kind == 1 || kind == 2) {
        if (!str1 || !str2) {
            return false;
        }
        int needed = snprintf(NULL, 0, "Move %s onto %s.", str1, str2);
        if (needed < 0) {
            return false;
        }
        char *buf = (char *)malloc((size_t)needed + 1);
        if (!buf) {
            return false;
        }
        snprintf(buf, (size_t)needed + 1, "Move %s onto %s.", str1, str2);
        *out_hint = buf;
        return true;
    }
    *out_hint = bs_strdup("This game is unable to provide a hint.");
    return *out_hint != NULL;
}

bool bs_options_compute_change(const bs_option_t *opts, size_t count,
                               uint32_t mask, uint32_t value,
                               bool *out_new_states, uint32_t *out_new_value) {
    if (!out_new_value) {
        return false;
    }
    *out_new_value = 0;

    uint32_t selected_mv = mask & value;

    /* Validate that at most one bit per radio group is set in (mask & value) */
    for (size_t i = 0; i < count; ++i) {
        if (opts[i].type == BS_OPTION_RADIO && opts[i].group_id > 0) {
            uint32_t g = opts[i].group_id;
            int hits = 0;
            for (size_t j = 0; j < count; ++j) {
                if (opts[j].type == BS_OPTION_RADIO && opts[j].group_id == g) {
                    if (selected_mv & opts[j].bit) {
                        hits++;
                    }
                }
            }
            if (hits > 1) {
                return false;
            }
        }
    }

    uint32_t result = 0;
    for (size_t i = 0; i < count; ++i) {
        bool new_set = opts[i].set;
        if (opts[i].type == BS_OPTION_RADIO && opts[i].group_id > 0) {
            uint32_t g = opts[i].group_id;
            bool group_has_selected = false;
            for (size_t j = 0; j < count; ++j) {
                if (opts[j].type == BS_OPTION_RADIO && opts[j].group_id == g &&
                    (selected_mv & opts[j].bit) != 0) {
                    group_has_selected = true;
                    break;
                }
            }
            if (group_has_selected) {
                new_set = (selected_mv & opts[i].bit) != 0;
            } else if (mask & opts[i].bit) {
                new_set = (value & opts[i].bit) != 0;
            }
        } else {
            if (mask & opts[i].bit) {
                new_set = (value & opts[i].bit) != 0;
            }
        }
        if (out_new_states) {
            out_new_states[i] = new_set;
        }
        if (new_set) {
            result |= opts[i].bit;
        }
    }
    *out_new_value = result;
    return true;
}

/* --- Internal lifecycle helpers --- */

static bs_status_t handle_scheme_exception(bs_engine_t *engine) {
    engine->had_exception = true;
    if (engine->vtable && engine->vtable->cancel_delayed_call) {
        engine->vtable->cancel_delayed_call(engine);
    }
    engine->has_delayed_call = false;
    engine->state = BS_STATE_LOADED;
    return BS_ERR_SCHEME;
}

static bs_status_t run_deal_loop(bs_engine_t *engine) {
    bool over = false;
    for (int attempt = 0; attempt < BS_MAX_REDEALS; ++attempt) {
        bs_rng_t candidate_saved_rng = engine->rng;
        double w = 0.0, h = 0.0;
        bs_status_t st = engine->vtable->call_new_game(engine, &w, &h);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            engine->state = BS_STATE_LOADED;
            return st;
        }
        engine->width = w;
        engine->height = h;

        st = engine->vtable->call_start_game(engine);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            engine->state = BS_STATE_LOADED;
            return st;
        }

        over = false;
        st = engine->vtable->call_game_over(engine, &over);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            engine->state = BS_STATE_LOADED;
            return st;
        }
        if (over) {
            engine->saved_rng = candidate_saved_rng;
            engine->has_saved_rng = true;
            break;
        }
    }

    if (!over) {
        engine->state = BS_STATE_LOADED;
        bs_engine_set_error(engine, "Exceeded BS_MAX_REDEALS (%d) without a continuable deal", BS_MAX_REDEALS);
        return BS_ERR_REDEAL_LIMIT;
    }

    if ((engine->features & BS_FEATURE_DEALABLE) != 0) {
        bool dealable = false;
        bs_status_t st = engine->vtable->call_dealable(engine, &dealable);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            engine->state = BS_STATE_LOADED;
            return st;
        }
        engine->can_deal = dealable;
    }

    return BS_OK;
}

static bs_status_t test_end_of_game(bs_engine_t *engine) {
    bs_status_t st = engine->vtable->call_end_move(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    if ((engine->features & BS_FEATURE_DEALABLE) != 0) {
        bool dealable = false;
        st = engine->vtable->call_dealable(engine, &dealable);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            return st;
        }
        engine->can_deal = dealable;
    }

    if (engine->state < BS_STATE_OVER) {
        bool over = true;
        st = engine->vtable->call_game_over(engine, &over);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            return st;
        }
        if (!over) {
            bool won = false;
            st = engine->vtable->call_winning_game(engine, &won);
            if (st == BS_ERR_SCHEME) {
                return handle_scheme_exception(engine);
            }
            if (st != BS_OK) {
                return st;
            }
            engine->state = won ? BS_STATE_WON : BS_STATE_OVER;
        }
    }

    return BS_OK;
}

/* --- Public API --- */

bs_engine_t *bs_engine_create(bs_backend_t backend, const char *games_dir, char *err_buf, size_t err_cap) {
    if (err_buf && err_cap > 0) {
        err_buf[0] = '\0';
    }
    if (!games_dir || games_dir[0] == '\0') {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "games_dir must be a non-empty path");
        }
        return NULL;
    }

    bs_engine_t *engine = (bs_engine_t *)calloc(1, sizeof(bs_engine_t));
    if (!engine) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Out of memory allocating bs_engine_t");
        }
        return NULL;
    }

    engine->backend_type = backend;
    engine->games_dir = bs_strdup(games_dir);
    engine->score = bs_strdup("");
    engine->statusbar = bs_strdup("");
    engine->last_error = bs_strdup("");
    engine->timeout = 3600;
    engine->state = BS_STATE_UNINITIALISED;

    if (!engine->games_dir || !engine->score || !engine->statusbar || !engine->last_error) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Out of memory initializing engine strings");
        }
        bs_engine_destroy(engine);
        return NULL;
    }

    bool ok = false;
    if (backend == BS_BACKEND_S7) {
        ok = bs_backend_s7_init(engine, err_buf, err_cap);
    } else if (backend == BS_BACKEND_GUILE) {
        ok = bs_backend_guile_init(engine, err_buf, err_cap);
    } else {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Unknown backend type %d", (int)backend);
        }
        ok = false;
    }

    if (!ok) {
        bs_engine_destroy(engine);
        return NULL;
    }

    return engine;
}

void bs_engine_destroy(bs_engine_t *engine) {
    if (!engine) {
        return;
    }
    if (engine->vtable) {
        if (engine->vtable->cancel_delayed_call) {
            engine->vtable->cancel_delayed_call(engine);
        }
        if (engine->vtable->destroy) {
            engine->vtable->destroy(engine->backend_ctx);
        }
    }
    bs_prim_reset_surface(engine);
    free(engine->games_dir);
    free(engine->game_id);
    free(engine->score);
    free(engine->statusbar);
    free(engine->last_error);
    free(engine);
}

bs_status_t bs_engine_load_game(bs_engine_t *engine, const char *game_id) {
    if (!engine || !is_valid_game_id(game_id)) {
        if (engine) {
            bs_engine_set_error(engine, "Invalid game_id");
        }
        return BS_ERR_INVALID_ARG;
    }

    if (engine->vtable->cancel_delayed_call) {
        engine->vtable->cancel_delayed_call(engine);
    }
    engine->has_delayed_call = false;
    bs_prim_reset_surface(engine);
    engine->state = BS_STATE_UNINITIALISED;
    engine->features = 0;
    engine->width = 0.0;
    engine->height = 0.0;
    engine->timeout = 3600;
    engine->can_undo = false;
    engine->can_redo = false;
    engine->can_deal = false;
    engine->had_exception = false;
    engine->has_saved_rng = false;

    free(engine->game_id);
    engine->game_id = NULL;
    bs_prim_update_score(engine, "");
    bs_prim_set_statusbar(engine, "");
    bs_engine_set_error(engine, "");

    char *path = bs_path_join_scm(engine->games_dir, game_id);
    if (!path) {
        bs_engine_set_error(engine, "Out of memory building game path");
        return BS_ERR_IO;
    }

    FILE *probe = bs_fopen_utf8(path, "rb");
    if (!probe) {
        bs_engine_set_error(engine, "Cannot open game script: %s", path);
        free(path);
        return BS_ERR_IO;
    }
    fclose(probe);

    bs_status_t st = engine->vtable->load_game(engine, path, game_id);
    free(path);

    if (st != BS_OK) {
        if (engine->vtable->cancel_delayed_call) {
            engine->vtable->cancel_delayed_call(engine);
        }
        engine->has_delayed_call = false;
        bs_prim_reset_surface(engine);
        engine->state = BS_STATE_UNINITIALISED;
        engine->features = 0;
        engine->can_undo = false;
        engine->can_redo = false;
        engine->can_deal = false;
        if (st == BS_ERR_SCHEME) {
            engine->had_exception = true;
        }
        return st;
    }

    engine->game_id = bs_strdup(game_id);
    if (!engine->game_id) {
        bs_engine_set_error(engine, "Out of memory duplicating game_id");
        engine->state = BS_STATE_UNINITIALISED;
        return BS_ERR_IO;
    }
    engine->state = BS_STATE_LOADED;
    return BS_OK;
}

bs_status_t bs_engine_new_game(bs_engine_t *engine, uint64_t seed) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_LOADED) {
        bs_engine_set_error(engine, "Cannot start new game before loading a game");
        return BS_ERR_STATE;
    }

    engine->has_saved_rng = false;
    if (engine->vtable->cancel_delayed_call) {
        engine->vtable->cancel_delayed_call(engine);
    }
    engine->has_delayed_call = false;
    engine->had_exception = false;
    engine->can_undo = false;
    engine->can_redo = false;
    engine->can_deal = false;

    bs_status_t st = engine->vtable->clear_future(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    engine->state = BS_STATE_BEGIN;
    bs_rng_seed(&engine->rng, seed);
    return run_deal_loop(engine);
}

bs_status_t bs_engine_restart_game(bs_engine_t *engine) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_LOADED || !engine->has_saved_rng) {
        bs_engine_set_error(engine, "Cannot restart without an accepted saved RNG checkpoint");
        return BS_ERR_STATE;
    }

    if (engine->vtable->cancel_delayed_call) {
        engine->vtable->cancel_delayed_call(engine);
    }
    engine->has_delayed_call = false;
    engine->had_exception = false;
    engine->can_undo = false;
    engine->can_redo = false;
    engine->can_deal = false;

    bs_status_t st = engine->vtable->clear_future(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    engine->state = BS_STATE_BEGIN;
    engine->rng = engine->saved_rng;
    return run_deal_loop(engine);
}

bs_game_state_t bs_engine_get_state(const bs_engine_t *engine) {
    return engine ? engine->state : BS_STATE_UNINITIALISED;
}

uint32_t bs_engine_get_features(const bs_engine_t *engine) {
    return engine ? engine->features : 0u;
}

void bs_engine_get_geometry(const bs_engine_t *engine, double *out_w, double *out_h) {
    if (out_w) {
        *out_w = engine ? engine->width : 0.0;
    }
    if (out_h) {
        *out_h = engine ? engine->height : 0.0;
    }
}

size_t bs_engine_get_slot_count(const bs_engine_t *engine) {
    return engine ? engine->slot_count : 0u;
}

const bs_slot_t *bs_engine_get_slot(const bs_engine_t *engine, size_t index) {
    if (!engine || index >= engine->slot_count) {
        return NULL;
    }
    return &engine->slots[index].pub;
}

const char *bs_engine_get_game_id(const bs_engine_t *engine) {
    return (engine && engine->game_id) ? engine->game_id : "";
}

const char *bs_engine_get_score(const bs_engine_t *engine) {
    return (engine && engine->score) ? engine->score : "";
}

const char *bs_engine_get_statusbar(const bs_engine_t *engine) {
    return (engine && engine->statusbar) ? engine->statusbar : "";
}

const char *bs_engine_get_last_error(const bs_engine_t *engine) {
    return (engine && engine->last_error) ? engine->last_error : "";
}

bool bs_engine_can_undo(const bs_engine_t *engine) {
    return engine ? engine->can_undo : false;
}

bool bs_engine_can_redo(const bs_engine_t *engine) {
    return engine ? engine->can_redo : false;
}

bool bs_engine_can_deal(const bs_engine_t *engine) {
    return engine ? engine->can_deal : false;
}

bool bs_engine_has_delayed_call(const bs_engine_t *engine) {
    return engine ? engine->has_delayed_call : false;
}

bool bs_engine_had_exception(const bs_engine_t *engine) {
    return engine ? engine->had_exception : false;
}

bs_status_t bs_engine_drag_valid(bs_engine_t *engine, int slot_id, size_t card_count, bool *out_valid) {
    if (out_valid) {
        *out_valid = false;
    }
    if (!engine || !out_valid) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state != BS_STATE_BEGIN && engine->state != BS_STATE_RUNNING) {
        return BS_ERR_STATE;
    }
    bs_slot_internal_t *slot = bs_prim_find_slot(engine, slot_id);
    if (!slot || card_count == 0 || card_count > slot->pub.card_count) {
        return BS_ERR_INVALID_ARG;
    }

    const bs_card_t *top_n = slot->cards_buf + (slot->pub.card_count - card_count);
    bool valid = false;
    bs_status_t st = engine->vtable->call_button_pressed(engine, slot_id, top_n, card_count, &valid);
    if (st == BS_ERR_SCHEME) {
        *out_valid = false;
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        *out_valid = false;
        return st;
    }
    *out_valid = valid;
    return BS_OK;
}

bs_status_t bs_engine_drop_valid(bs_engine_t *engine, int src_slot, int dst_slot, size_t card_count, bool *out_valid) {
    if (out_valid) {
        *out_valid = false;
    }
    if (!engine || !out_valid) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state != BS_STATE_BEGIN && engine->state != BS_STATE_RUNNING) {
        return BS_ERR_STATE;
    }
    bs_slot_internal_t *src = bs_prim_find_slot(engine, src_slot);
    bs_slot_internal_t *dst = bs_prim_find_slot(engine, dst_slot);
    if (!src || !dst || card_count == 0 || card_count > src->pub.card_count) {
        return BS_ERR_INVALID_ARG;
    }
    if ((engine->features & BS_FEATURE_DROPPABLE) == 0) {
        *out_valid = false;
        return BS_UNAVAILABLE;
    }

    bs_card_t *dragged = (bs_card_t *)malloc(card_count * sizeof(bs_card_t));
    if (!dragged) {
        return BS_ERR_IO;
    }
    memcpy(dragged, src->cards_buf + (src->pub.card_count - card_count), card_count * sizeof(bs_card_t));
    src->pub.card_count -= card_count;

    bool valid = false;
    bs_status_t st = engine->vtable->call_droppable(engine, src_slot, dragged, card_count, dst_slot, &valid);

    bs_slot_internal_t *src_after = bs_prim_find_slot(engine, src_slot);
    if (src_after) {
        slot_append_cards(src_after, dragged, card_count);
    }
    free(dragged);

    if (st == BS_ERR_SCHEME) {
        *out_valid = false;
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        *out_valid = false;
        return st;
    }
    *out_valid = valid;
    return BS_OK;
}

bs_status_t bs_engine_move_cards(bs_engine_t *engine, int src_slot, int dst_slot, size_t card_count) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state != BS_STATE_BEGIN && engine->state != BS_STATE_RUNNING) {
        return BS_ERR_STATE;
    }
    bs_slot_internal_t *src = bs_prim_find_slot(engine, src_slot);
    bs_slot_internal_t *dst = bs_prim_find_slot(engine, dst_slot);
    if (!src || !dst || card_count == 0 || card_count > src->pub.card_count) {
        return BS_ERR_INVALID_ARG;
    }

    if (engine->state == BS_STATE_BEGIN) {
        engine->state = BS_STATE_RUNNING;
    }

    const bs_card_t *top_n = src->cards_buf + (src->pub.card_count - card_count);
    bool press_ok = false;
    bs_status_t st = engine->vtable->call_button_pressed(engine, src_slot, top_n, card_count, &press_ok);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }
    if (!press_ok) {
        return BS_REJECTED;
    }

    /* Re-fetch src in case button-pressed altered slots buffer capacity (should not, but safe) */
    src = bs_prim_find_slot(engine, src_slot);
    if (!src || card_count > src->pub.card_count) {
        return BS_ERR_STATE;
    }

    st = engine->vtable->call_record_move(engine, src_slot, src->cards_buf, src->pub.card_count);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    bs_card_t *dragged = (bs_card_t *)malloc(card_count * sizeof(bs_card_t));
    if (!dragged) {
        return BS_ERR_IO;
    }
    memcpy(dragged, src->cards_buf + (src->pub.card_count - card_count), card_count * sizeof(bs_card_t));
    src->pub.card_count -= card_count;

    bool released = false;
    st = engine->vtable->call_button_released(engine, src_slot, dragged, card_count, dst_slot, &released);
    if (st == BS_ERR_SCHEME) {
        bs_slot_internal_t *src_after = bs_prim_find_slot(engine, src_slot);
        if (src_after) {
            slot_append_cards(src_after, dragged, card_count);
        }
        free(dragged);
        /* Clear MOVE without overwriting the original exception message */
        char *saved_err = bs_strdup(engine->last_error ? engine->last_error : "");
        (void)engine->vtable->call_discard_move(engine);
        if (saved_err) {
            free(engine->last_error);
            engine->last_error = saved_err;
        }
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        bs_slot_internal_t *src_after = bs_prim_find_slot(engine, src_slot);
        if (src_after) {
            slot_append_cards(src_after, dragged, card_count);
        }
        free(dragged);
        return st;
    }

    if (released) {
        free(dragged);
        return test_end_of_game(engine);
    }

    bs_slot_internal_t *src_after = bs_prim_find_slot(engine, src_slot);
    if (src_after) {
        slot_append_cards(src_after, dragged, card_count);
    }
    free(dragged);
    st = engine->vtable->call_discard_move(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    return BS_REJECTED;
}

static bs_status_t click_common(bs_engine_t *engine, int slot_id, bool is_double) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state != BS_STATE_BEGIN && engine->state != BS_STATE_RUNNING) {
        return BS_ERR_STATE;
    }
    if (!bs_prim_find_slot(engine, slot_id)) {
        return BS_ERR_INVALID_ARG;
    }

    if (engine->state == BS_STATE_BEGIN) {
        engine->state = BS_STATE_RUNNING;
    }

    bs_status_t st = engine->vtable->call_record_move(engine, -1, NULL, 0);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    bool accepted = false;
    st = is_double
        ? engine->vtable->call_button_double_clicked(engine, slot_id, &accepted)
        : engine->vtable->call_button_clicked(engine, slot_id, &accepted);
    if (st == BS_ERR_SCHEME) {
        char *saved_err = bs_strdup(engine->last_error ? engine->last_error : "");
        (void)engine->vtable->call_discard_move(engine);
        if (saved_err) {
            free(engine->last_error);
            engine->last_error = saved_err;
        }
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    if (accepted) {
        return test_end_of_game(engine);
    }

    st = engine->vtable->call_discard_move(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    st = test_end_of_game(engine);
    if (st != BS_OK) {
        return st;
    }
    return BS_REJECTED;
}

bs_status_t bs_engine_click(bs_engine_t *engine, int slot_id) {
    return click_common(engine, slot_id, false);
}

bs_status_t bs_engine_double_click(bs_engine_t *engine, int slot_id) {
    return click_common(engine, slot_id, true);
}

bs_status_t bs_engine_deal(bs_engine_t *engine) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state != BS_STATE_BEGIN && engine->state != BS_STATE_RUNNING) {
        return BS_ERR_STATE;
    }
    if ((engine->features & BS_FEATURE_DEALABLE) == 0 || !engine->can_deal) {
        return BS_UNAVAILABLE;
    }

    if (engine->state == BS_STATE_BEGIN) {
        engine->state = BS_STATE_RUNNING;
    }

    bs_status_t st = engine->vtable->call_record_move(engine, -1, NULL, 0);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    st = engine->vtable->call_do_deal_next_cards(engine);
    if (st == BS_ERR_SCHEME) {
        char *saved_err = bs_strdup(engine->last_error ? engine->last_error : "");
        (void)engine->vtable->call_discard_move(engine);
        if (saved_err) {
            free(engine->last_error);
            engine->last_error = saved_err;
        }
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    return test_end_of_game(engine);
}

bs_status_t bs_engine_undo(bs_engine_t *engine) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_BEGIN) {
        return BS_ERR_STATE;
    }
    if (!engine->can_undo) {
        return BS_UNAVAILABLE;
    }

    if (engine->vtable->cancel_delayed_call) {
        engine->vtable->cancel_delayed_call(engine);
    }
    engine->has_delayed_call = false;

    if (engine->state >= BS_STATE_OVER) {
        engine->state = BS_STATE_RUNNING;
    }

    bs_status_t st = engine->vtable->call_undo(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    if ((engine->features & BS_FEATURE_DEALABLE) != 0) {
        bool dealable = false;
        st = engine->vtable->call_dealable(engine, &dealable);
        if (st == BS_ERR_SCHEME) {
            return handle_scheme_exception(engine);
        }
        if (st != BS_OK) {
            return st;
        }
        engine->can_deal = dealable;
    }

    return BS_OK;
}

bs_status_t bs_engine_redo(bs_engine_t *engine) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_BEGIN) {
        return BS_ERR_STATE;
    }
    if (!engine->can_redo) {
        return BS_UNAVAILABLE;
    }

    if (engine->vtable->cancel_delayed_call) {
        engine->vtable->cancel_delayed_call(engine);
    }
    engine->has_delayed_call = false;

    bs_status_t st = engine->vtable->call_redo(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    return test_end_of_game(engine);
}

bs_status_t bs_engine_run_delayed_call(bs_engine_t *engine) {
    if (!engine) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_BEGIN) {
        return BS_ERR_STATE;
    }
    if (!engine->has_delayed_call) {
        return BS_UNAVAILABLE;
    }

    bs_status_t st = engine->vtable->call_run_delayed_call(engine);
    if (st == BS_ERR_SCHEME) {
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        return st;
    }

    return test_end_of_game(engine);
}

bs_status_t bs_engine_get_hint(bs_engine_t *engine, char **out_hint) {
    if (out_hint) {
        *out_hint = NULL;
    }
    if (!engine || !out_hint) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_BEGIN) {
        return BS_ERR_STATE;
    }

    bs_status_t st = engine->vtable->call_get_hint(engine, out_hint);
    if (st == BS_ERR_SCHEME) {
        *out_hint = NULL;
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        *out_hint = NULL;
        return st;
    }
    return BS_OK;
}

bs_status_t bs_engine_get_options(bs_engine_t *engine, bs_option_t **out_opts, size_t *out_count) {
    if (out_opts) {
        *out_opts = NULL;
    }
    if (out_count) {
        *out_count = 0;
    }
    if (!engine || !out_opts || !out_count) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_LOADED) {
        return BS_ERR_STATE;
    }

    bs_status_t st = engine->vtable->call_get_options(engine, out_opts, out_count);
    if (st == BS_ERR_SCHEME) {
        *out_opts = NULL;
        *out_count = 0;
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        *out_opts = NULL;
        *out_count = 0;
        return st;
    }
    return BS_OK;
}

bs_status_t bs_engine_change_options(bs_engine_t *engine, uint32_t mask, uint32_t value, uint32_t *out_new_value) {
    if (out_new_value) {
        *out_new_value = 0;
    }
    if (!engine || !out_new_value) {
        return BS_ERR_INVALID_ARG;
    }
    if (engine->state < BS_STATE_LOADED) {
        return BS_ERR_STATE;
    }

    bs_status_t st = engine->vtable->call_change_options(engine, mask, value, out_new_value);
    if (st == BS_ERR_SCHEME) {
        *out_new_value = 0;
        return handle_scheme_exception(engine);
    }
    if (st != BS_OK) {
        *out_new_value = 0;
        return st;
    }
    return BS_OK;
}

/* --- Strictly passive canonical JSON snapshot --- */

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    bool oom;
} bs_strbuf_t;

static void sb_append_n(bs_strbuf_t *sb, const char *s, size_t n) {
    if (sb->oom || n == 0) {
        return;
    }
    if (sb->len + n + 1 > sb->cap) {
        size_t new_cap = sb->cap ? sb->cap * 2u : 1024u;
        while (new_cap < sb->len + n + 1) {
            new_cap *= 2u;
        }
        char *nb = (char *)realloc(sb->buf, new_cap);
        if (!nb) {
            sb->oom = true;
            return;
        }
        sb->buf = nb;
        sb->cap = new_cap;
    }
    memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
}

static void sb_append(bs_strbuf_t *sb, const char *s) {
    sb_append_n(sb, s, strlen(s));
}

static void sb_appendf(bs_strbuf_t *sb, const char *fmt, ...) {
    if (sb->oom) {
        return;
    }
    char tmp[128];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) {
        sb->oom = true;
        return;
    }
    if ((size_t)n < sizeof(tmp)) {
        sb_append_n(sb, tmp, (size_t)n);
    } else {
        char *dyn = (char *)malloc((size_t)n + 1);
        if (!dyn) {
            sb->oom = true;
            return;
        }
        va_start(ap, fmt);
        vsnprintf(dyn, (size_t)n + 1, fmt, ap);
        va_end(ap);
        sb_append_n(sb, dyn, (size_t)n);
        free(dyn);
    }
}

static void sb_append_json_str(bs_strbuf_t *sb, const char *s) {
    sb_append(sb, "\"");
    if (s) {
        const unsigned char *p = (const unsigned char *)s;
        while (*p) {
            unsigned char c = *p++;
            switch (c) {
                case '"':  sb_append(sb, "\\\""); break;
                case '\\': sb_append(sb, "\\\\"); break;
                case '\b': sb_append(sb, "\\b"); break;
                case '\f': sb_append(sb, "\\f"); break;
                case '\n': sb_append(sb, "\\n"); break;
                case '\r': sb_append(sb, "\\r"); break;
                case '\t': sb_append(sb, "\\t"); break;
                default:
                    if (c < 0x20u) {
                        sb_appendf(sb, "\\u%04x", (unsigned int)c);
                    } else {
                        sb_append_n(sb, (const char *)&c, 1);
                    }
                    break;
            }
        }
    }
    sb_append(sb, "\"");
}

static void sb_append_double(bs_strbuf_t *sb, double v) {
    if (!isfinite(v)) {
        sb_append(sb, "0");
        return;
    }
    if (v == 0.0) {
        v = 0.0; /* normalize -0.0 */
    }
    sb_appendf(sb, "%.17g", v);
}

static const char *state_name(bs_game_state_t st) {
    switch (st) {
        case BS_STATE_UNINITIALISED: return "UNINITIALISED";
        case BS_STATE_LOADED:        return "LOADED";
        case BS_STATE_BEGIN:         return "BEGIN";
        case BS_STATE_RUNNING:       return "RUNNING";
        case BS_STATE_OVER:          return "OVER";
        case BS_STATE_WON:           return "WON";
        default:                     return "UNKNOWN";
    }
}

static const char *slot_type_name(bs_slot_type_t t) {
    switch (t) {
        case BS_SLOT_UNKNOWN:    return "unknown";
        case BS_SLOT_CHOOSER:    return "chooser";
        case BS_SLOT_FOUNDATION: return "foundation";
        case BS_SLOT_RESERVE:    return "reserve";
        case BS_SLOT_STOCK:      return "stock";
        case BS_SLOT_TABLEAU:    return "tableau";
        case BS_SLOT_WASTE:      return "waste";
        default:                 return "unknown";
    }
}

static const char *expansion_mode_name(bs_expansion_mode_t m) {
    switch (m) {
        case BS_EXPAND_NONE:          return "none";
        case BS_EXPAND_DOWN:          return "down";
        case BS_EXPAND_RIGHT:         return "right";
        case BS_EXPAND_PARTIAL_DOWN:  return "partial_down";
        case BS_EXPAND_PARTIAL_RIGHT: return "partial_right";
        default:                      return "none";
    }
}

char *bs_engine_snapshot_json(const bs_engine_t *engine) {
    if (!engine) {
        return NULL;
    }

    bs_strbuf_t sb = {0};
    sb_append(&sb, "{\"game_id\":");
    sb_append_json_str(&sb, engine->game_id ? engine->game_id : "");
    sb_append(&sb, ",\"state\":");
    sb_append_json_str(&sb, state_name(engine->state));
    sb_appendf(&sb, ",\"features\":%u", engine->features);
    sb_append(&sb, ",\"width\":");
    sb_append_double(&sb, engine->width);
    sb_append(&sb, ",\"height\":");
    sb_append_double(&sb, engine->height);
    sb_append(&sb, ",\"score\":");
    sb_append_json_str(&sb, engine->score ? engine->score : "");
    sb_append(&sb, ",\"statusbar\":");
    sb_append_json_str(&sb, engine->statusbar ? engine->statusbar : "");
    sb_appendf(&sb, ",\"can_undo\":%s", engine->can_undo ? "true" : "false");
    sb_appendf(&sb, ",\"can_redo\":%s", engine->can_redo ? "true" : "false");
    sb_appendf(&sb, ",\"can_deal\":%s", engine->can_deal ? "true" : "false");
    sb_appendf(&sb, ",\"has_delayed_call\":%s", engine->has_delayed_call ? "true" : "false");
    sb_appendf(&sb, ",\"had_exception\":%s", engine->had_exception ? "true" : "false");
    sb_append(&sb, ",\"slots\":[");

    for (size_t i = 0; i < engine->slot_count; ++i) {
        const bs_slot_t *slot = &engine->slots[i].pub;
        if (i > 0) {
            sb_append(&sb, ",");
        }
        sb_appendf(&sb, "{\"id\":%d,\"type\":", slot->id);
        sb_append_json_str(&sb, slot_type_name(slot->type));
        sb_append(&sb, ",\"x\":");
        sb_append_double(&sb, slot->x);
        sb_append(&sb, ",\"y\":");
        sb_append_double(&sb, slot->y);
        sb_append(&sb, ",\"expansion_mode\":");
        sb_append_json_str(&sb, expansion_mode_name(slot->expansion_mode));
        sb_appendf(&sb, ",\"expansion_depth\":%d", slot->expansion_depth);
        sb_appendf(&sb, ",\"dx_set\":%s,\"dy_set\":%s,\"dx\":",
                   slot->dx_set ? "true" : "false",
                   slot->dy_set ? "true" : "false");
        sb_append_double(&sb, slot->dx);
        sb_append(&sb, ",\"dy\":");
        sb_append_double(&sb, slot->dy);
        sb_append(&sb, ",\"cards\":[");

        for (size_t j = 0; j < slot->card_count; ++j) {
            bs_card_t c = slot->cards[j];
            if (j > 0) {
                sb_append(&sb, ",");
            }
            sb_appendf(&sb, "[%u,%u,%s]",
                       (unsigned int)bs_card_rank(c),
                       (unsigned int)bs_card_suit(c),
                       bs_card_face_up(c) ? "true" : "false");
        }
        sb_append(&sb, "]}");
    }

    sb_append(&sb, "]}");
    if (sb.oom) {
        free(sb.buf);
        return NULL;
    }
    return sb.buf;
}

void bs_free(void *ptr) {
    free(ptr);
}

void bs_options_free(bs_option_t *opts, size_t count) {
    if (!opts) {
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        free(opts[i].display_name);
    }
    free(opts);
}

void bs_engine_set_test_rng_hook(bs_engine_t *engine, bs_rng_test_hook_fn fn, void *ctx) {
    if (!engine) {
        return;
    }
    engine->rng.test_hook = fn;
    engine->rng.test_hook_ctx = ctx;
}

uint64_t bs_engine_get_scheme_entry_count(const bs_engine_t *engine) {
    return engine ? engine->scheme_entry_count : 0u;
}
