#include "bs_controller_core.h"
#include "bs_catalog.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BS_MAX_RECENTS 12u
#define BS_DEFAULT_CARD_ASPECT (240.0 / 336.0)

typedef struct {
    const char *id;
    const char *display_name;
} bs_deck_info_t;

static const bs_deck_info_t k_decks[] = {
    {"anglo_poker", "Anglo Poker"},
    {"simplistic", "Simplistic"},
    {"tango_nuevo", "Tango Nuevo"},
    {"minimum", "Minimum"},
    {"minimum_dark", "Minimum Dark"},
    {"neoclassical", "Neoclassical"},
    {"neoclassical_4_color", "Neoclassical (4-Color)"},
};

#define BS_DECK_COUNT (sizeof(k_decks) / sizeof(k_decks[0]))

struct bs_ctrl {
    bs_engine_t *engine;
    bs_board_layout_t layout;

    double view_w;
    double view_h;
    double card_aspect;

    char game_id[64];
    char last_game_id[64];
    uint64_t current_seed;
    uint64_t deal_gen;
    uint64_t scored_deal_id;
    uint64_t seed_prng;

    char active_deck[64];
    bs_felt_theme_t felt_theme;

    char *transient_hint;
    char *status_text;

    /* Autoplay timer discipline */
    uint64_t next_timer_id;
    uint64_t active_timer_id;

    /* Mouse gesture state machine */
    bs_gesture_state_t gesture_state;
    double press_x;
    double press_y;
    double current_x;
    double current_y;
    int pressed_slot_id;
    int pressed_card_index;
    bs_card_t pressed_card_value;
    bool drag_valid;
    bs_card_t *drag_cards;
    size_t drag_count;
    size_t drag_cap;
    double drag_anchor_dx;
    double drag_anchor_dy;
    double drag_step_x;
    double drag_step_y;
    int highlighted_drop_slot_id;
    bool consume_next_mouseup;

    bool has_last_click_identity;
    int last_click_slot_id;
    int last_click_card_index;
    bs_card_t last_click_card_value;
    uint64_t single_click_dispatch_count;
    uint64_t double_click_dispatch_count;

    /* Keyboard focus & pickup */
    bool focus_visible;
    int focused_slot_id;
    int focused_card_index;
    bool has_keyboard_pickup;
    int pickup_slot_id;
    int pickup_card_index;
    size_t pickup_drag_count;
    bs_card_t pickup_card_value;

    /* Clock & deal stats lifecycle */
    bs_clock_fn clock_fn;
    void *clock_ctx;
    bool deal_started;
    bool deal_won;
    bool streak_broken_for_deal;
    bool is_new_best_time_for_deal;
    int64_t frozen_elapsed_seconds;
    bool has_active_clock_anchor;
    double deal_start_clock;

    /* Persistent user preferences & stats */
    bs_game_stats_t *stats;
    size_t stats_count;
    size_t stats_cap;

    char (*favorites)[64];
    size_t favorite_count;
    size_t favorite_cap;

    char recents[BS_MAX_RECENTS][64];
    size_t recent_count;
};

/* --- Small helpers --- */

static char *ctrl_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s);
    char *out = (char *)malloc(len + 1u);
    if (!out) return NULL;
    memcpy(out, s, len + 1u);
    return out;
}

static void ctrl_copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, cap, "%s", src);
}

static double ctrl_now(const bs_ctrl_t *ctrl) {
    if (ctrl && ctrl->clock_fn) {
        return ctrl->clock_fn(ctrl->clock_ctx);
    }
    return (double)time(NULL);
}

static uint64_t ctrl_next_seed(bs_ctrl_t *ctrl) {
    uint64_t x = ctrl->seed_prng;
    if (x == 0) {
        x = 0x9E3779B97F4A7C15ULL;
    }
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    ctrl->seed_prng = x;
    uint64_t s = x * 0x2545F4914F6CDD1DULL;
    return s == 0 ? 1ULL : s;
}

static int ci_strcmp(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool parse_int64_strict(const char *s, int64_t *out) {
    if (!s || *s == '\0') return false;
    errno = 0;
    char *end = NULL;
    long long v = strtoll(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') {
        return false;
    }
    *out = (int64_t)v;
    return true;
}

static bool parse_score_int(const char *s, int64_t *out) {
    if (!s) return false;
    while (*s && isspace((unsigned char)*s)) s++;
    if (*s == '\0') return false;
    errno = 0;
    char *end = NULL;
    long long v = strtoll(s, &end, 10);
    if (errno != 0 || end == s) return false;
    while (*end && isspace((unsigned char)*end)) end++;
    if (*end != '\0') return false;
    if (out) *out = (int64_t)v;
    return true;
}

static bool is_valid_utf8_len(const char *s, size_t len) {
    if (!s && len > 0) return false;
    const unsigned char *p = (const unsigned char *)s;
    size_t i = 0;
    while (i < len) {
        unsigned char c = p[i];
        if (c == 0x00u) {
            return false;
        }
        if (c < 0x80u) {
            i += 1u;
        } else if ((c & 0xE0u) == 0xC0u) {
            if (i + 1u >= len || c < 0xC2u || (p[i + 1u] & 0xC0u) != 0x80u) return false;
            i += 2u;
        } else if ((c & 0xF0u) == 0xE0u) {
            if (i + 2u >= len || (p[i + 1u] & 0xC0u) != 0x80u || (p[i + 2u] & 0xC0u) != 0x80u) return false;
            if (c == 0xE0u && p[i + 1u] < 0xA0u) return false;
            if (c == 0xEDu && p[i + 1u] >= 0xA0u) return false;
            i += 3u;
        } else if ((c & 0xF8u) == 0xF0u) {
            if (i + 3u >= len || (p[i + 1u] & 0xC0u) != 0x80u ||
                (p[i + 2u] & 0xC0u) != 0x80u || (p[i + 3u] & 0xC0u) != 0x80u) return false;
            if (c == 0xF0u && p[i + 1u] < 0x90u) return false;
            if (c == 0xF4u && p[i + 1u] > 0x8Fu) return false;
            if (c > 0xF4u) return false;
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

static bs_game_stats_t *find_stats_entry(bs_ctrl_t *ctrl, const char *game_id) {
    if (!ctrl || !game_id || game_id[0] == '\0') return NULL;
    for (size_t i = 0; i < ctrl->stats_count; ++i) {
        if (strcmp(ctrl->stats[i].game_id, game_id) == 0) {
            return &ctrl->stats[i];
        }
    }
    return NULL;
}

static const bs_game_stats_t *find_stats_entry_const(const bs_ctrl_t *ctrl, const char *game_id) {
    if (!ctrl || !game_id || game_id[0] == '\0') return NULL;
    for (size_t i = 0; i < ctrl->stats_count; ++i) {
        if (strcmp(ctrl->stats[i].game_id, game_id) == 0) {
            return &ctrl->stats[i];
        }
    }
    return NULL;
}

static bs_game_stats_t *ensure_stats_entry(bs_ctrl_t *ctrl, const char *game_id) {
    bs_game_stats_t *existing = find_stats_entry(ctrl, game_id);
    if (existing) return existing;
    if (ctrl->stats_count == ctrl->stats_cap) {
        size_t new_cap = ctrl->stats_cap ? ctrl->stats_cap * 2u : 16u;
        bs_game_stats_t *nb = (bs_game_stats_t *)realloc(ctrl->stats, new_cap * sizeof(bs_game_stats_t));
        if (!nb) return NULL;
        ctrl->stats = nb;
        ctrl->stats_cap = new_cap;
    }
    bs_game_stats_t *entry = &ctrl->stats[ctrl->stats_count++];
    memset(entry, 0, sizeof(*entry));
    ctrl_copy_str(entry->game_id, sizeof(entry->game_id), game_id);
    entry->best_time_s = -1;
    return entry;
}

/* --- Stats Deal-Boundary Lifecycle --- */

static void break_streak_if_abandoning_unwon_deal(bs_ctrl_t *ctrl) {
    if (!ctrl || ctrl->game_id[0] == '\0') return;
    if (ctrl->deal_started && !ctrl->deal_won && !ctrl->streak_broken_for_deal) {
        bs_game_stats_t *entry = find_stats_entry(ctrl, ctrl->game_id);
        if (entry) {
            entry->current_streak = 0;
        }
        ctrl->streak_broken_for_deal = true;
    }
}

static void begin_deal_for_game(bs_ctrl_t *ctrl, const char *game_id) {
    break_streak_if_abandoning_unwon_deal(ctrl);
    ctrl->scored_deal_id += 1u;
    ctrl_copy_str(ctrl->game_id, sizeof(ctrl->game_id), game_id);
    ctrl->deal_started = false;
    ctrl->deal_won = false;
    ctrl->streak_broken_for_deal = false;
    ctrl->is_new_best_time_for_deal = false;
    ctrl->frozen_elapsed_seconds = 0;
    ctrl->has_active_clock_anchor = false;
    ctrl->deal_start_clock = ctrl_now(ctrl);
}

static void record_accepted_move(bs_ctrl_t *ctrl) {
    if (!ctrl || ctrl->game_id[0] == '\0' || ctrl->deal_started) {
        return;
    }
    ctrl->deal_started = true;
    if (!ctrl->has_active_clock_anchor) {
        ctrl->deal_start_clock = ctrl_now(ctrl);
        ctrl->has_active_clock_anchor = true;
    }
    bs_game_stats_t *entry = ensure_stats_entry(ctrl, ctrl->game_id);
    if (entry) {
        entry->played += 1;
    }
}

static void record_win(bs_ctrl_t *ctrl, const char *score_text, bool score_hidden) {
    if (!ctrl || ctrl->game_id[0] == '\0' || ctrl->deal_won) {
        return;
    }
    if (!ctrl->deal_started) {
        record_accepted_move(ctrl);
    }

    int64_t elapsed = bs_ctrl_elapsed_seconds(ctrl);
    ctrl->frozen_elapsed_seconds = elapsed;
    ctrl->deal_won = true;

    bs_game_stats_t *entry = ensure_stats_entry(ctrl, ctrl->game_id);
    if (!entry) return;

    entry->won += 1;
    if (entry->played < entry->won) {
        entry->played = entry->won;
    }
    entry->current_streak += 1;
    if (entry->current_streak > entry->best_streak) {
        entry->best_streak = entry->current_streak;
    }
    bool is_new_best = (entry->best_time_s < 0 || elapsed < entry->best_time_s);
    if (is_new_best) {
        entry->best_time_s = elapsed;
    }
    ctrl->is_new_best_time_for_deal = is_new_best;

    int64_t parsed_score = 0;
    if (!score_hidden && parse_score_int(score_text, &parsed_score)) {
        if (!entry->has_best_score || parsed_score > entry->best_score) {
            entry->has_best_score = true;
            entry->best_score = parsed_score;
        }
    }
}

static void record_recent_game(bs_ctrl_t *ctrl, const char *game_id) {
    if (!ctrl || !game_id || game_id[0] == '\0') return;
    size_t found = ctrl->recent_count;
    for (size_t i = 0; i < ctrl->recent_count; ++i) {
        if (strcmp(ctrl->recents[i], game_id) == 0) {
            found = i;
            break;
        }
    }
    if (found < ctrl->recent_count) {
        for (size_t i = found; i > 0; --i) {
            ctrl_copy_str(ctrl->recents[i], sizeof(ctrl->recents[i]), ctrl->recents[i - 1u]);
        }
    } else {
        size_t shift_end = ctrl->recent_count < BS_MAX_RECENTS ? ctrl->recent_count : (BS_MAX_RECENTS - 1u);
        for (size_t i = shift_end; i > 0; --i) {
            ctrl_copy_str(ctrl->recents[i], sizeof(ctrl->recents[i]), ctrl->recents[i - 1u]);
        }
        if (ctrl->recent_count < BS_MAX_RECENTS) {
            ctrl->recent_count++;
        }
    }
    ctrl_copy_str(ctrl->recents[0], sizeof(ctrl->recents[0]), game_id);
}

/* --- Focus, Pickup, Gesture & Refresh --- */

static void clear_keyboard_pickup(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->has_keyboard_pickup) return;
    ctrl->has_keyboard_pickup = false;
    ctrl->pickup_slot_id = -1;
    ctrl->pickup_card_index = -1;
    ctrl->pickup_drag_count = 0;
    ctrl->pickup_card_value = 0;
}

static void clear_keyboard_focus(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    ctrl->focus_visible = false;
    ctrl->focused_slot_id = -1;
    ctrl->focused_card_index = -1;
}

static void cancel_active_gesture(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    ctrl->gesture_state = BS_GESTURE_IDLE;
    ctrl->pressed_slot_id = -1;
    ctrl->pressed_card_index = -1;
    ctrl->pressed_card_value = 0;
    ctrl->drag_valid = false;
    ctrl->drag_count = 0;
    ctrl->highlighted_drop_slot_id = -1;
    ctrl->consume_next_mouseup = false;
    clear_keyboard_pickup(ctrl);
}

static void revalidate_keyboard_focus_and_pickup(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    if (ctrl->focus_visible) {
        int nsid = -1, ncidx = -1;
        if (bs_layout_revalidate_focus(&ctrl->layout, ctrl->focused_slot_id, ctrl->focused_card_index, &nsid, &ncidx)) {
            ctrl->focused_slot_id = nsid;
            ctrl->focused_card_index = ncidx;
        } else {
            clear_keyboard_focus(ctrl);
        }
    }
    if (ctrl->has_keyboard_pickup) {
        bool valid = false;
        const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&ctrl->layout, ctrl->pickup_slot_id);
        if (ls && ls->visible && ctrl->pickup_card_index >= 0 && ctrl->engine) {
            const bs_slot_t *es = bs_engine_get_slot(ctrl->engine, ls->slot_index);
            if (es && (size_t)ctrl->pickup_card_index < es->card_count) {
                size_t rem = es->card_count - (size_t)ctrl->pickup_card_index;
                if (rem == ctrl->pickup_drag_count && es->cards[ctrl->pickup_card_index] == ctrl->pickup_card_value) {
                    valid = true;
                }
            }
        }
        if (!valid) {
            clear_keyboard_pickup(ctrl);
        }
    }
}

static void update_status_text_cache(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    free(ctrl->status_text);
    ctrl->status_text = NULL;
    if (ctrl->transient_hint && ctrl->transient_hint[0] != '\0') {
        size_t len = 6u + strlen(ctrl->transient_hint) + 1u;
        char *buf = (char *)malloc(len);
        if (buf) {
            snprintf(buf, len, "Hint: %s", ctrl->transient_hint);
            ctrl->status_text = buf;
            return;
        }
    }
    const char *sb = ctrl->engine ? bs_engine_get_statusbar(ctrl->engine) : "";
    ctrl->status_text = ctrl_strdup(sb ? sb : "");
}

static void refresh_after_engine_action(bs_ctrl_t *ctrl, bool preserve_transient_hint) {
    if (!ctrl || !ctrl->engine) return;
    if (!preserve_transient_hint) {
        free(ctrl->transient_hint);
        ctrl->transient_hint = NULL;
    }

    bs_ctrl_recompute_layout(ctrl);
    update_status_text_cache(ctrl);

    bs_game_state_t state = bs_engine_get_state(ctrl->engine);
    if (state == BS_STATE_WON) {
        uint32_t feats = bs_engine_get_features(ctrl->engine);
        bool score_hidden = (feats & BS_FEATURE_SCORE_HIDDEN) != 0u;
        const char *sc = bs_engine_get_score(ctrl->engine);
        record_win(ctrl, sc, score_hidden);
    }

    if (bs_engine_has_delayed_call(ctrl->engine)) {
        if (ctrl->active_timer_id == 0u) {
            ctrl->active_timer_id = ++ctrl->next_timer_id;
        }
    } else {
        ctrl->active_timer_id = 0u;
    }
}

/* --- Public Lifecycle & Layout --- */

bs_ctrl_t *bs_ctrl_create(const char *games_dir, char *err_buf, size_t err_cap) {
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_S7, games_dir, err_buf, err_cap);
    if (!eng) {
        return NULL;
    }
    bs_ctrl_t *ctrl = (bs_ctrl_t *)calloc(1, sizeof(bs_ctrl_t));
    if (!ctrl) {
        bs_engine_destroy(eng);
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Out of memory allocating bs_ctrl_t");
        }
        return NULL;
    }
    ctrl->engine = eng;
    bs_layout_init(&ctrl->layout);
    ctrl->view_w = 1120.0;
    ctrl->view_h = 668.0;
    ctrl->card_aspect = BS_DEFAULT_CARD_ASPECT;
    ctrl->seed_prng = ((uint64_t)(uintptr_t)ctrl) ^ ((uint64_t)time(NULL) << 16) ^ 0x9E3779B97F4A7C15ULL;
    ctrl_copy_str(ctrl->active_deck, sizeof(ctrl->active_deck), "anglo_poker");
    ctrl->felt_theme = BS_FELT_EMERALD;
    ctrl->pressed_slot_id = -1;
    ctrl->pressed_card_index = -1;
    ctrl->highlighted_drop_slot_id = -1;
    ctrl->last_click_slot_id = -1;
    ctrl->last_click_card_index = -1;
    ctrl->focused_slot_id = -1;
    ctrl->focused_card_index = -1;
    ctrl->pickup_slot_id = -1;
    ctrl->pickup_card_index = -1;
    ctrl->status_text = ctrl_strdup("");
    return ctrl;
}

void bs_ctrl_destroy(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    break_streak_if_abandoning_unwon_deal(ctrl);
    bs_layout_free(&ctrl->layout);
    if (ctrl->engine) {
        bs_engine_destroy(ctrl->engine);
    }
    free(ctrl->transient_hint);
    free(ctrl->status_text);
    free(ctrl->drag_cards);
    free(ctrl->stats);
    free(ctrl->favorites);
    free(ctrl);
}

void bs_ctrl_set_clock_fn(bs_ctrl_t *ctrl, bs_clock_fn fn, void *ctx) {
    if (!ctrl) return;
    ctrl->clock_fn = fn;
    ctrl->clock_ctx = ctx;
}

void bs_ctrl_set_view_size(bs_ctrl_t *ctrl, double view_w, double view_h, double card_aspect) {
    if (!ctrl) return;
    if (isfinite(view_w) && view_w > 0.0) ctrl->view_w = view_w;
    if (isfinite(view_h) && view_h > 0.0) ctrl->view_h = view_h;
    if (isfinite(card_aspect) && card_aspect > 0.0) ctrl->card_aspect = card_aspect;
    bs_ctrl_recompute_layout(ctrl);
}

void bs_ctrl_recompute_layout(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return;
    if (ctrl->view_w <= 0.0 || ctrl->view_h <= 0.0) return;
    int hidden_slot = -1;
    size_t hidden_count = 0;
    if (ctrl->gesture_state == BS_GESTURE_DRAGGING && ctrl->drag_count > 0) {
        hidden_slot = ctrl->pressed_slot_id;
        hidden_count = ctrl->drag_count;
    }
    double aspect = ctrl->card_aspect > 0.0 ? ctrl->card_aspect : BS_DEFAULT_CARD_ASPECT;
    bs_layout_compute(&ctrl->layout, ctrl->engine, ctrl->view_w, ctrl->view_h, aspect, hidden_slot, hidden_count);
    revalidate_keyboard_focus_and_pickup(ctrl);
}

const bs_engine_t *bs_ctrl_engine(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->engine : NULL;
}

bs_engine_t *bs_ctrl_engine_mut(bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->engine : NULL;
}

const bs_board_layout_t *bs_ctrl_layout(const bs_ctrl_t *ctrl) {
    return ctrl ? &ctrl->layout : NULL;
}

/* --- Game Lifecycle & Engine Actions --- */

bool bs_ctrl_load_game(bs_ctrl_t *ctrl, const char *game_id, uint64_t seed) {
    if (!ctrl || !ctrl->engine || !game_id || game_id[0] == '\0') {
        return false;
    }
    cancel_active_gesture(ctrl);
    clear_keyboard_focus(ctrl);
    ctrl->has_last_click_identity = false;
    ctrl->active_timer_id = 0u;
    ctrl->deal_gen += 1u;

    if (bs_engine_load_game(ctrl->engine, game_id) != BS_OK) {
        return false;
    }
    uint64_t use_seed = (seed != 0u) ? seed : ctrl_next_seed(ctrl);
    if (bs_engine_new_game(ctrl->engine, use_seed) != BS_OK) {
        return false;
    }

    ctrl->current_seed = use_seed;
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;

    begin_deal_for_game(ctrl, game_id);
    record_recent_game(ctrl, game_id);
    ctrl_copy_str(ctrl->last_game_id, sizeof(ctrl->last_game_id), game_id);

    refresh_after_engine_action(ctrl, false);
    return true;
}

bool bs_ctrl_new_deal(bs_ctrl_t *ctrl, uint64_t seed) {
    if (!ctrl || !ctrl->engine || ctrl->game_id[0] == '\0') {
        return false;
    }
    cancel_active_gesture(ctrl);
    ctrl->has_last_click_identity = false;
    ctrl->active_timer_id = 0u;
    ctrl->deal_gen += 1u;

    uint64_t use_seed = (seed != 0u) ? seed : ctrl_next_seed(ctrl);
    if (bs_engine_new_game(ctrl->engine, use_seed) != BS_OK) {
        return false;
    }

    ctrl->current_seed = use_seed;
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;

    begin_deal_for_game(ctrl, ctrl->game_id);
    refresh_after_engine_action(ctrl, false);
    return true;
}

bool bs_ctrl_restart_deal(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) {
        return false;
    }
    cancel_active_gesture(ctrl);
    ctrl->has_last_click_identity = false;
    ctrl->active_timer_id = 0u;
    ctrl->deal_gen += 1u;

    if (bs_engine_restart_game(ctrl->engine) != BS_OK) {
        return false;
    }

    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    /* Intentionally preserve scored_deal_id and monotonic clock anchor across Restart. */
    refresh_after_engine_action(ctrl, false);
    return true;
}

bs_status_t bs_ctrl_deal(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return BS_ERR_INVALID_ARG;
    if (bs_ctrl_is_board_blocked(ctrl)) return BS_ERR_STATE;
    cancel_active_gesture(ctrl);
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    bs_status_t st = bs_engine_deal(ctrl->engine);
    if (st == BS_OK) {
        record_accepted_move(ctrl);
    }
    refresh_after_engine_action(ctrl, false);
    return st;
}

bs_status_t bs_ctrl_undo(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return BS_ERR_INVALID_ARG;
    cancel_active_gesture(ctrl);
    ctrl->has_last_click_identity = false;
    ctrl->active_timer_id = 0u;
    ctrl->deal_gen += 1u;
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    bs_status_t st = bs_engine_undo(ctrl->engine);
    refresh_after_engine_action(ctrl, false);
    return st;
}

bs_status_t bs_ctrl_redo(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return BS_ERR_INVALID_ARG;
    if (bs_ctrl_is_board_blocked(ctrl)) return BS_ERR_STATE;
    cancel_active_gesture(ctrl);
    ctrl->has_last_click_identity = false;
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    bs_status_t st = bs_engine_redo(ctrl->engine);
    refresh_after_engine_action(ctrl, false);
    return st;
}

bool bs_ctrl_hint(bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine || bs_ctrl_is_board_blocked(ctrl)) return false;
    char *hint_str = NULL;
    bs_status_t st = bs_engine_get_hint(ctrl->engine, &hint_str);
    free(ctrl->transient_hint);
    if (st == BS_OK && hint_str != NULL) {
        ctrl->transient_hint = ctrl_strdup(hint_str);
        bs_free(hint_str);
    } else {
        ctrl->transient_hint = ctrl_strdup("No hint available.");
    }
    refresh_after_engine_action(ctrl, true);
    return st == BS_OK;
}

bs_status_t bs_ctrl_move_cards(bs_ctrl_t *ctrl, int src_slot_id, int dst_slot_id, size_t card_count) {
    if (!ctrl || !ctrl->engine) return BS_ERR_INVALID_ARG;
    if (bs_ctrl_is_board_blocked(ctrl)) return BS_ERR_STATE;
    clear_keyboard_pickup(ctrl);
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    bs_status_t st = bs_engine_move_cards(ctrl->engine, src_slot_id, dst_slot_id, card_count);
    if (st == BS_OK) {
        record_accepted_move(ctrl);
    }
    refresh_after_engine_action(ctrl, false);
    return st;
}

bs_status_t bs_ctrl_click_slot(bs_ctrl_t *ctrl, int slot_id) {
    if (!ctrl || !ctrl->engine) return BS_ERR_INVALID_ARG;
    if (bs_ctrl_is_board_blocked(ctrl)) return BS_ERR_STATE;
    clear_keyboard_pickup(ctrl);
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    bs_status_t st = bs_engine_click(ctrl->engine, slot_id);
    if (st == BS_OK) {
        record_accepted_move(ctrl);
    }
    refresh_after_engine_action(ctrl, false);
    return st;
}

bs_status_t bs_ctrl_double_click_slot(bs_ctrl_t *ctrl, int slot_id) {
    if (!ctrl || !ctrl->engine) return BS_ERR_INVALID_ARG;
    if (bs_ctrl_is_board_blocked(ctrl)) return BS_ERR_STATE;
    clear_keyboard_pickup(ctrl);
    free(ctrl->transient_hint);
    ctrl->transient_hint = NULL;
    bs_status_t st = bs_engine_double_click(ctrl->engine, slot_id);
    if (st == BS_OK) {
        record_accepted_move(ctrl);
    }
    refresh_after_engine_action(ctrl, false);
    return st;
}

/* --- Options --- */

bool bs_ctrl_option_is_noop_radio(const bs_ctrl_t *ctrl, uint32_t bit) {
    if (!ctrl || !ctrl->engine || bit == 0u) return false;
    bs_option_t *opts = NULL;
    size_t count = 0;
    if (bs_engine_get_options(ctrl->engine, &opts, &count) != BS_OK) {
        return false;
    }
    bool noop = false;
    for (size_t i = 0; i < count; ++i) {
        if (opts[i].bit == bit) {
            if (opts[i].type == BS_OPTION_RADIO && opts[i].set) {
                noop = true;
            }
            break;
        }
    }
    bs_options_free(opts, count);
    return noop;
}

bool bs_ctrl_option_needs_confirm(const bs_ctrl_t *ctrl, uint32_t bit) {
    if (!ctrl || !ctrl->engine || bit == 0u) return false;
    if (bs_ctrl_option_is_noop_radio(ctrl, bit)) return false;
    return bs_engine_get_state(ctrl->engine) == BS_STATE_RUNNING;
}

bool bs_ctrl_toggle_option_bit(bs_ctrl_t *ctrl, uint32_t bit, uint64_t new_deal_seed) {
    if (!ctrl || !ctrl->engine || bit == 0u) return false;

    bs_option_t *opts = NULL;
    size_t count = 0;
    if (bs_engine_get_options(ctrl->engine, &opts, &count) != BS_OK) {
        return false;
    }

    uint32_t mask = 0;
    uint32_t value = 0;
    bool found = false;
    bool already_set_radio = false;
    for (size_t i = 0; i < count; ++i) {
        if (opts[i].bit == bit) {
            found = true;
            if (opts[i].type == BS_OPTION_RADIO && opts[i].set) {
                already_set_radio = true;
                break;
            }
            mask = bit;
            value = (opts[i].type == BS_OPTION_RADIO) ? bit : (opts[i].set ? 0u : bit);
            break;
        }
    }
    bs_options_free(opts, count);

    if (!found || already_set_radio) {
        return false;
    }

    uint32_t new_val = 0;
    if (bs_engine_change_options(ctrl->engine, mask, value, &new_val) != BS_OK) {
        return false;
    }

    return bs_ctrl_new_deal(ctrl, new_deal_seed);
}

static bool str_contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || needle[0] == '\0') return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p != '\0'; ++p) {
        size_t k = 0;
        while (k < nlen && p[k] != '\0' && tolower((unsigned char)p[k]) == tolower((unsigned char)needle[k])) {
            k++;
        }
        if (k == nlen) return true;
    }
    return false;
}

bool bs_ctrl_toggle_option_matching(bs_ctrl_t *ctrl, const char *substr, uint64_t new_deal_seed) {
    if (!ctrl || !ctrl->engine || !substr || substr[0] == '\0') return false;
    bs_option_t *opts = NULL;
    size_t count = 0;
    if (bs_engine_get_options(ctrl->engine, &opts, &count) != BS_OK) {
        return false;
    }
    uint32_t bit = 0;
    for (size_t i = 0; i < count; ++i) {
        if (opts[i].display_name && str_contains_ci(opts[i].display_name, substr)) {
            bit = opts[i].bit;
            break;
        }
    }
    bs_options_free(opts, count);
    if (bit == 0u) return false;
    return bs_ctrl_toggle_option_bit(ctrl, bit, new_deal_seed);
}

/* --- Autoplay Timer Discipline --- */

uint64_t bs_ctrl_active_timer_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->active_timer_id : 0u;
}

bool bs_ctrl_on_timer(bs_ctrl_t *ctrl, uint64_t timer_id) {
    if (!ctrl || !ctrl->engine || timer_id == 0u) {
        return false;
    }
    if (timer_id != ctrl->active_timer_id) {
        /* Strictly ignore stale timer callbacks! */
        return false;
    }
    /* Disarm before dispatch so chained delayed-calls allocate a fresh strictly increasing timer_id. */
    ctrl->active_timer_id = 0u;
    if (!bs_engine_has_delayed_call(ctrl->engine)) {
        return false;
    }
    clear_keyboard_pickup(ctrl);
    (void)bs_engine_run_delayed_call(ctrl->engine);
    refresh_after_engine_action(ctrl, false);
    return true;
}

/* --- Mouse & Keyboard Gestures --- */

static int best_drop_slot_for_lead_rect(bs_ctrl_t *ctrl, bs_rect_t lead_rect, size_t drag_count) {
    if (!ctrl || !ctrl->engine) return -1;
    bs_drop_candidate_t cands[32];
    size_t nc = bs_layout_find_drop_candidates(&ctrl->layout, lead_rect, cands, 32u);
    if (nc == 0u) return -1;

    uint32_t features = bs_engine_get_features(ctrl->engine);
    if ((features & BS_FEATURE_DROPPABLE) != 0u) {
        for (size_t i = 0; i < nc; ++i) {
            bool valid = false;
            if (bs_engine_drop_valid(ctrl->engine, ctrl->pressed_slot_id, cands[i].slot_id, drag_count, &valid) == BS_OK &&
                valid) {
                return cands[i].slot_id;
            }
        }
        return -1;
    }
    return cands[0].slot_id;
}

static bool ensure_drag_buf(bs_ctrl_t *ctrl, size_t count) {
    if (count <= ctrl->drag_cap) return true;
    size_t new_cap = ctrl->drag_cap ? ctrl->drag_cap : 32u;
    while (new_cap < count) new_cap *= 2u;
    bs_card_t *nb = (bs_card_t *)realloc(ctrl->drag_cards, new_cap * sizeof(bs_card_t));
    if (!nb) return false;
    ctrl->drag_cards = nb;
    ctrl->drag_cap = new_cap;
    return true;
}

void bs_ctrl_on_mouse_down(bs_ctrl_t *ctrl, double x, double y, int click_count) {
    if (!ctrl || !ctrl->engine) return;

    if (ctrl->has_keyboard_pickup || ctrl->focus_visible) {
        clear_keyboard_pickup(ctrl);
        clear_keyboard_focus(ctrl);
    }

    if (bs_ctrl_is_board_blocked(ctrl)) {
        ctrl->gesture_state = BS_GESTURE_IDLE;
        ctrl->consume_next_mouseup = false;
        return;
    }

    bs_ctrl_recompute_layout(ctrl);
    bs_hit_result_t hit = bs_layout_hit_test(&ctrl->layout, x, y);

    if (click_count == 2) {
        bool qualified = false;
        if (hit.hit && ctrl->has_last_click_identity && hit.slot_id == ctrl->last_click_slot_id) {
            if (hit.card_index >= 0) {
                const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&ctrl->layout, hit.slot_id);
                bs_card_t hit_val = 0;
                if (ls) {
                    for (size_t k = 0; k < ls->visible_count; ++k) {
                        if ((int)ls->cards[k].card_index == hit.card_index) {
                            hit_val = ls->cards[k].card;
                            break;
                        }
                    }
                }
                if (hit.card_index == ctrl->last_click_card_index && hit_val == ctrl->last_click_card_value) {
                    qualified = true;
                }
            } else if (ctrl->last_click_card_index == -1) {
                qualified = true;
            }
        }
        if (qualified) {
            ctrl->consume_next_mouseup = true;
            ctrl->gesture_state = BS_GESTURE_IDLE;
            ctrl->drag_count = 0;
            ctrl->highlighted_drop_slot_id = -1;
            ctrl->has_last_click_identity = false;
            ctrl->double_click_dispatch_count += 1u;
            (void)bs_ctrl_double_click_slot(ctrl, hit.slot_id);
            return;
        }
    }

    ctrl->consume_next_mouseup = false;
    ctrl->has_last_click_identity = false;
    ctrl->drag_count = 0;
    ctrl->highlighted_drop_slot_id = -1;
    ctrl->drag_valid = false;

    if (!hit.hit) {
        ctrl->gesture_state = BS_GESTURE_IDLE;
        return;
    }

    ctrl->gesture_state = BS_GESTURE_PRESSED;
    ctrl->press_x = x;
    ctrl->press_y = y;
    ctrl->current_x = x;
    ctrl->current_y = y;
    ctrl->pressed_slot_id = hit.slot_id;
    ctrl->pressed_card_index = hit.card_index;
    ctrl->pressed_card_value = 0;

    const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&ctrl->layout, hit.slot_id);
    if (hit.card_index >= 0 && ls != NULL) {
        const bs_slot_t *es = bs_engine_get_slot(ctrl->engine, ls->slot_index);
        if (es && (size_t)hit.card_index < es->card_count) {
            size_t count = es->card_count - (size_t)hit.card_index;
            if (!ensure_drag_buf(ctrl, count)) {
                ctrl->gesture_state = BS_GESTURE_IDLE;
                return;
            }
            ctrl->pressed_card_value = es->cards[hit.card_index];
            memcpy(ctrl->drag_cards, es->cards + hit.card_index, count * sizeof(bs_card_t));
            ctrl->drag_count = count;

            bs_rect_t hit_rect = ls->slot_rect;
            for (size_t k = 0; k < ls->visible_count; ++k) {
                if ((int)ls->cards[k].card_index == hit.card_index) {
                    hit_rect = ls->cards[k].rect;
                    break;
                }
            }
            ctrl->drag_anchor_dx = x - hit_rect.x;
            ctrl->drag_anchor_dy = y - hit_rect.y;
            ctrl->drag_step_x = ls->step_x;
            ctrl->drag_step_y = ls->step_y;
            if (count > 1u && fabs(ctrl->drag_step_x) < 0.01 && fabs(ctrl->drag_step_y) < 0.01) {
                ctrl->drag_step_y = 0.22 * ctrl->layout.card_h;
            }

            ctrl->last_click_slot_id = hit.slot_id;
            ctrl->last_click_card_index = hit.card_index;
            ctrl->last_click_card_value = ctrl->pressed_card_value;
            ctrl->has_last_click_identity = true;

            bool valid = false;
            (void)bs_engine_drag_valid(ctrl->engine, hit.slot_id, count, &valid);
            refresh_after_engine_action(ctrl, false);
            ctrl->drag_valid = valid;
            return;
        }
    }

    ctrl->last_click_slot_id = hit.slot_id;
    ctrl->last_click_card_index = -1;
    ctrl->last_click_card_value = 0;
    ctrl->has_last_click_identity = true;
}

void bs_ctrl_on_mouse_move(bs_ctrl_t *ctrl, double x, double y) {
    if (!ctrl || ctrl->gesture_state == BS_GESTURE_IDLE || bs_ctrl_is_board_blocked(ctrl)) {
        return;
    }

    ctrl->current_x = x;
    ctrl->current_y = y;

    if (ctrl->gesture_state == BS_GESTURE_PRESSED) {
        double dist = hypot(x - ctrl->press_x, y - ctrl->press_y);
        if (dist < 4.0 || !ctrl->drag_valid || ctrl->drag_count == 0u) {
            return;
        }
        ctrl->gesture_state = BS_GESTURE_DRAGGING;
        bs_ctrl_recompute_layout(ctrl);
    }

    bs_rect_t lead_rect = {
        x - ctrl->drag_anchor_dx,
        y - ctrl->drag_anchor_dy,
        ctrl->layout.card_w,
        ctrl->layout.card_h
    };
    ctrl->highlighted_drop_slot_id = best_drop_slot_for_lead_rect(ctrl, lead_rect, ctrl->drag_count);
}

void bs_ctrl_on_mouse_up(bs_ctrl_t *ctrl, double x, double y) {
    if (!ctrl) return;
    if (ctrl->consume_next_mouseup) {
        ctrl->consume_next_mouseup = false;
        ctrl->gesture_state = BS_GESTURE_IDLE;
        ctrl->drag_count = 0;
        ctrl->highlighted_drop_slot_id = -1;
        return;
    }

    if (ctrl->gesture_state == BS_GESTURE_IDLE) {
        return;
    }

    if (ctrl->gesture_state == BS_GESTURE_DRAGGING) {
        int src_slot_id = ctrl->pressed_slot_id;
        size_t drag_count = ctrl->drag_count;
        bs_rect_t lead_rect = {
            x - ctrl->drag_anchor_dx,
            y - ctrl->drag_anchor_dy,
            ctrl->layout.card_w,
            ctrl->layout.card_h
        };
        int dst_slot_id = best_drop_slot_for_lead_rect(ctrl, lead_rect, drag_count);

        ctrl->gesture_state = BS_GESTURE_IDLE;
        ctrl->pressed_slot_id = -1;
        ctrl->pressed_card_index = -1;
        ctrl->drag_valid = false;
        ctrl->drag_count = 0;
        ctrl->highlighted_drop_slot_id = -1;

        if (dst_slot_id >= 0) {
            (void)bs_ctrl_move_cards(ctrl, src_slot_id, dst_slot_id, drag_count);
        } else {
            bs_ctrl_recompute_layout(ctrl);
        }
        return;
    }

    int pressed_slot = ctrl->pressed_slot_id;
    ctrl->gesture_state = BS_GESTURE_IDLE;
    ctrl->pressed_slot_id = -1;
    ctrl->pressed_card_index = -1;
    ctrl->drag_valid = false;
    ctrl->drag_count = 0;
    ctrl->highlighted_drop_slot_id = -1;

    bs_ctrl_recompute_layout(ctrl);
    bs_hit_result_t up_hit = bs_layout_hit_test(&ctrl->layout, x, y);
    if (up_hit.hit && up_hit.slot_id == pressed_slot) {
        ctrl->single_click_dispatch_count += 1u;
        (void)bs_ctrl_click_slot(ctrl, pressed_slot);
    }
}

void bs_ctrl_on_capture_lost(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    ctrl->gesture_state = BS_GESTURE_IDLE;
    ctrl->pressed_slot_id = -1;
    ctrl->pressed_card_index = -1;
    ctrl->pressed_card_value = 0;
    ctrl->drag_valid = false;
    ctrl->drag_count = 0;
    ctrl->highlighted_drop_slot_id = -1;
    ctrl->consume_next_mouseup = false;
    ctrl->has_last_click_identity = false;
    bs_ctrl_recompute_layout(ctrl);
}

bool bs_ctrl_wants_capture(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->gesture_state != BS_GESTURE_IDLE;
}

static bool ensure_initial_keyboard_focus(bs_ctrl_t *ctrl) {
    if (ctrl->focus_visible && ctrl->focused_slot_id >= 0) {
        return true;
    }
    bs_ctrl_recompute_layout(ctrl);
    int sid = -1, cidx = -1;
    if (bs_layout_revalidate_focus(&ctrl->layout, -1, -1, &sid, &cidx)) {
        ctrl->focus_visible = true;
        ctrl->focused_slot_id = sid;
        ctrl->focused_card_index = cidx;
        return true;
    }
    return false;
}

static bool move_keyboard_focus(bs_ctrl_t *ctrl, bs_nav_dir_t dir) {
    bs_ctrl_recompute_layout(ctrl);
    int nsid = -1, ncidx = -1;
    int cur_slot = ctrl->focus_visible ? ctrl->focused_slot_id : -1;
    int cur_card = ctrl->focus_visible ? ctrl->focused_card_index : -1;
    if (bs_layout_nav_move(&ctrl->layout, cur_slot, cur_card, dir, &nsid, &ncidx)) {
        ctrl->focus_visible = true;
        ctrl->focused_slot_id = nsid;
        ctrl->focused_card_index = ncidx;
        return true;
    }
    return false;
}

static bool perform_keyboard_space(bs_ctrl_t *ctrl) {
    if (!ensure_initial_keyboard_focus(ctrl)) {
        return false;
    }
    bs_ctrl_recompute_layout(ctrl);

    if (!ctrl->has_keyboard_pickup) {
        if (ctrl->focused_card_index < 0) return false;
        const bs_layout_slot_t *ls = bs_layout_find_slot_by_id(&ctrl->layout, ctrl->focused_slot_id);
        if (!ls || !ls->visible || !ctrl->engine) return false;
        const bs_slot_t *es = bs_engine_get_slot(ctrl->engine, ls->slot_index);
        if (!es || (size_t)ctrl->focused_card_index >= es->card_count) return false;

        size_t drag_count = es->card_count - (size_t)ctrl->focused_card_index;
        bool valid = false;
        (void)bs_engine_drag_valid(ctrl->engine, ctrl->focused_slot_id, drag_count, &valid);
        refresh_after_engine_action(ctrl, false);
        if (valid) {
            ctrl->has_keyboard_pickup = true;
            ctrl->pickup_slot_id = ctrl->focused_slot_id;
            ctrl->pickup_card_index = ctrl->focused_card_index;
            ctrl->pickup_drag_count = drag_count;
            ctrl->pickup_card_value = es->cards[ctrl->focused_card_index];
            return true;
        }
        return false;
    }

    int src_slot = ctrl->pickup_slot_id;
    int src_card_idx = ctrl->pickup_card_index;
    size_t drag_count = ctrl->pickup_drag_count;

    if (ctrl->focused_slot_id == src_slot) {
        if (ctrl->focused_card_index == src_card_idx) {
            clear_keyboard_pickup(ctrl);
            return true;
        }
        if (ctrl->focused_card_index == src_card_idx - 1 && src_card_idx > 0) {
            clear_keyboard_pickup(ctrl);
            (void)bs_ctrl_move_cards(ctrl, src_slot, src_slot, drag_count);
            return true;
        }
        /* Same-slot drop on any card other than sel_card_index - 1 is refused. */
        return false;
    }

    int dst_slot = ctrl->focused_slot_id;
    clear_keyboard_pickup(ctrl);
    (void)bs_ctrl_move_cards(ctrl, src_slot, dst_slot, drag_count);
    return true;
}

bool bs_ctrl_on_key(bs_ctrl_t *ctrl, bs_key_t key, uint32_t modifiers) {
    if (!ctrl || !ctrl->engine) return false;

    if (key == BS_KEY_ESCAPE) {
        cancel_active_gesture(ctrl);
        clear_keyboard_focus(ctrl);
        bs_ctrl_recompute_layout(ctrl);
        return true;
    }

    if (bs_ctrl_is_board_blocked(ctrl)) {
        return false;
    }

    switch (key) {
        case BS_KEY_LEFT:  return move_keyboard_focus(ctrl, BS_NAV_LEFT);
        case BS_KEY_RIGHT: return move_keyboard_focus(ctrl, BS_NAV_RIGHT);
        case BS_KEY_UP:    return move_keyboard_focus(ctrl, BS_NAV_UP);
        case BS_KEY_DOWN:  return move_keyboard_focus(ctrl, BS_NAV_DOWN);
        case BS_KEY_RETURN: {
            if (!ensure_initial_keyboard_focus(ctrl)) return false;
            int target_slot = ctrl->focused_slot_id;
            clear_keyboard_pickup(ctrl);
            if ((modifiers & BS_MOD_SHIFT) != 0u) {
                ctrl->double_click_dispatch_count += 1u;
                (void)bs_ctrl_double_click_slot(ctrl, target_slot);
            } else {
                ctrl->single_click_dispatch_count += 1u;
                (void)bs_ctrl_click_slot(ctrl, target_slot);
            }
            return true;
        }
        case BS_KEY_SPACE:
            return perform_keyboard_space(ctrl);
        default:
            return false;
    }
}

/* --- Observable State Accessors --- */

const char *bs_ctrl_game_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->game_id : "";
}

const char *bs_ctrl_last_game_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->last_game_id : "";
}

uint64_t bs_ctrl_seed(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->current_seed : 0u;
}

uint64_t bs_ctrl_deal_gen(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->deal_gen : 0u;
}

uint64_t bs_ctrl_scored_deal_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->scored_deal_id : 0u;
}

const char *bs_ctrl_transient_hint(const bs_ctrl_t *ctrl) {
    return (ctrl && ctrl->transient_hint) ? ctrl->transient_hint : "";
}

const char *bs_ctrl_status_text(const bs_ctrl_t *ctrl) {
    return (ctrl && ctrl->status_text) ? ctrl->status_text : "";
}

bool bs_ctrl_is_board_blocked(const bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return true;
    if (bs_engine_has_delayed_call(ctrl->engine)) return true;
    bs_game_state_t st = bs_engine_get_state(ctrl->engine);
    return st != BS_STATE_BEGIN && st != BS_STATE_RUNNING;
}

bool bs_ctrl_can_deal(const bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return false;
    if (bs_engine_has_delayed_call(ctrl->engine)) return false;
    return (bs_engine_get_features(ctrl->engine) & BS_FEATURE_DEALABLE) != 0u &&
           bs_engine_can_deal(ctrl->engine);
}

bool bs_ctrl_can_undo(const bs_ctrl_t *ctrl) {
    return (ctrl && ctrl->engine) ? bs_engine_can_undo(ctrl->engine) : false;
}

bool bs_ctrl_can_redo(const bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return false;
    return !bs_engine_has_delayed_call(ctrl->engine) && bs_engine_can_redo(ctrl->engine);
}

bool bs_ctrl_can_hint(const bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return false;
    if (bs_engine_has_delayed_call(ctrl->engine)) return false;
    bs_game_state_t st = bs_engine_get_state(ctrl->engine);
    return st == BS_STATE_BEGIN || st == BS_STATE_RUNNING;
}

bool bs_ctrl_can_restart(const bs_ctrl_t *ctrl) {
    if (!ctrl || !ctrl->engine) return false;
    return bs_engine_get_state(ctrl->engine) >= BS_STATE_BEGIN;
}

/* --- Drag & Focus State --- */

bs_gesture_state_t bs_ctrl_gesture_state(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->gesture_state : BS_GESTURE_IDLE;
}

bool bs_ctrl_is_dragging(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->gesture_state == BS_GESTURE_DRAGGING;
}

const bs_card_t *bs_ctrl_drag_cards(const bs_ctrl_t *ctrl, size_t *out_count) {
    if (out_count) *out_count = 0;
    if (!ctrl || ctrl->gesture_state != BS_GESTURE_DRAGGING || ctrl->drag_count == 0u) {
        return NULL;
    }
    if (out_count) *out_count = ctrl->drag_count;
    return ctrl->drag_cards;
}

bs_rect_t bs_ctrl_drag_lead_rect(const bs_ctrl_t *ctrl) {
    if (!ctrl || ctrl->gesture_state != BS_GESTURE_DRAGGING) {
        return (bs_rect_t){0.0, 0.0, 0.0, 0.0};
    }
    return (bs_rect_t){
        ctrl->current_x - ctrl->drag_anchor_dx,
        ctrl->current_y - ctrl->drag_anchor_dy,
        ctrl->layout.card_w,
        ctrl->layout.card_h
    };
}

double bs_ctrl_drag_step_x(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->drag_step_x : 0.0;
}

double bs_ctrl_drag_step_y(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->drag_step_y : 0.0;
}

int bs_ctrl_highlighted_drop_slot_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->highlighted_drop_slot_id : -1;
}

uint64_t bs_ctrl_single_click_count(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->single_click_dispatch_count : 0u;
}

uint64_t bs_ctrl_double_click_count(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->double_click_dispatch_count : 0u;
}

bool bs_ctrl_has_focus(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->focus_visible;
}

int bs_ctrl_focused_slot_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->focused_slot_id : -1;
}

int bs_ctrl_focused_card_index(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->focused_card_index : -1;
}

bool bs_ctrl_has_pickup(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->has_keyboard_pickup;
}

int bs_ctrl_pickup_slot_id(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->pickup_slot_id : -1;
}

int bs_ctrl_pickup_card_index(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->pickup_card_index : -1;
}

size_t bs_ctrl_pickup_drag_count(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->pickup_drag_count : 0u;
}

/* --- Decks & Felt Themes --- */

size_t bs_ctrl_deck_count(void) {
    return BS_DECK_COUNT;
}

const char *bs_ctrl_deck_id(size_t index) {
    if (index >= BS_DECK_COUNT) return NULL;
    return k_decks[index].id;
}

const char *bs_ctrl_deck_display_name(const char *deck_id) {
    if (!deck_id) return "";
    for (size_t i = 0; i < BS_DECK_COUNT; ++i) {
        if (strcmp(k_decks[i].id, deck_id) == 0) {
            return k_decks[i].display_name;
        }
    }
    return deck_id;
}

bool bs_ctrl_is_valid_deck(const char *deck_id) {
    if (!deck_id || deck_id[0] == '\0') return false;
    for (size_t i = 0; i < BS_DECK_COUNT; ++i) {
        if (strcmp(k_decks[i].id, deck_id) == 0) {
            return true;
        }
    }
    return false;
}

const char *bs_ctrl_active_deck(const bs_ctrl_t *ctrl) {
    return (ctrl && ctrl->active_deck[0] != '\0') ? ctrl->active_deck : "anglo_poker";
}

bool bs_ctrl_set_active_deck(bs_ctrl_t *ctrl, const char *deck_id) {
    if (!ctrl || !bs_ctrl_is_valid_deck(deck_id)) return false;
    ctrl_copy_str(ctrl->active_deck, sizeof(ctrl->active_deck), deck_id);
    return true;
}

bs_felt_theme_t bs_ctrl_felt_theme(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->felt_theme : BS_FELT_EMERALD;
}

void bs_ctrl_set_felt_theme(bs_ctrl_t *ctrl, bs_felt_theme_t theme) {
    if (!ctrl) return;
    if (theme < BS_FELT_EMERALD || theme > BS_FELT_WARM_SLATE) {
        theme = BS_FELT_EMERALD;
    }
    ctrl->felt_theme = theme;
}

/* --- Favorites, Recents & Statistics --- */

bool bs_ctrl_is_favorite(const bs_ctrl_t *ctrl, const char *game_id) {
    if (!ctrl || !game_id || game_id[0] == '\0') return false;
    for (size_t i = 0; i < ctrl->favorite_count; ++i) {
        if (strcmp(ctrl->favorites[i], game_id) == 0) {
            return true;
        }
    }
    return false;
}

static int cmp_fav_str(const void *a, const void *b) {
    const char *sa = (const char *)a;
    const char *sb = (const char *)b;
    return strcmp(sa, sb);
}

void bs_ctrl_set_favorite(bs_ctrl_t *ctrl, const char *game_id, bool favorite) {
    if (!ctrl || !game_id || game_id[0] == '\0') return;
    if (favorite) {
        if (bs_ctrl_is_favorite(ctrl, game_id)) return;
        if (ctrl->favorite_count == ctrl->favorite_cap) {
            size_t new_cap = ctrl->favorite_cap ? ctrl->favorite_cap * 2u : 16u;
            char (*nb)[64] = (char (*)[64])realloc(ctrl->favorites, new_cap * sizeof(*nb));
            if (!nb) return;
            ctrl->favorites = nb;
            ctrl->favorite_cap = new_cap;
        }
        ctrl_copy_str(ctrl->favorites[ctrl->favorite_count++], 64u, game_id);
        qsort(ctrl->favorites, ctrl->favorite_count, sizeof(ctrl->favorites[0]), cmp_fav_str);
    } else {
        for (size_t i = 0; i < ctrl->favorite_count; ++i) {
            if (strcmp(ctrl->favorites[i], game_id) == 0) {
                if (i + 1u < ctrl->favorite_count) {
                    memmove(&ctrl->favorites[i],
                            &ctrl->favorites[i + 1u],
                            (ctrl->favorite_count - i - 1u) * sizeof(ctrl->favorites[0]));
                }
                ctrl->favorite_count--;
                break;
            }
        }
    }
}

bool bs_ctrl_toggle_favorite(bs_ctrl_t *ctrl, const char *game_id) {
    bool next = !bs_ctrl_is_favorite(ctrl, game_id);
    bs_ctrl_set_favorite(ctrl, game_id, next);
    return next;
}

size_t bs_ctrl_favorite_count(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->favorite_count : 0u;
}

const char *bs_ctrl_favorite_at(const bs_ctrl_t *ctrl, size_t index) {
    if (!ctrl || index >= ctrl->favorite_count) return NULL;
    return ctrl->favorites[index];
}

size_t bs_ctrl_recent_count(const bs_ctrl_t *ctrl) {
    return ctrl ? ctrl->recent_count : 0u;
}

const char *bs_ctrl_recent_at(const bs_ctrl_t *ctrl, size_t index) {
    if (!ctrl || index >= ctrl->recent_count) return NULL;
    return ctrl->recents[index];
}

int64_t bs_ctrl_elapsed_seconds(const bs_ctrl_t *ctrl) {
    if (!ctrl) return 0;
    if (ctrl->deal_won) {
        return ctrl->frozen_elapsed_seconds;
    }
    if (!ctrl->deal_started || !ctrl->has_active_clock_anchor) {
        return 0;
    }
    double dt = ctrl_now(ctrl) - ctrl->deal_start_clock;
    if (!isfinite(dt) || dt <= 0.0) {
        return 0;
    }
    return (int64_t)floor(dt + 1e-9);
}

void bs_ctrl_format_seconds(int64_t seconds, char *out_buf, size_t cap) {
    if (!out_buf || cap == 0u) return;
    if (seconds < 0) {
        snprintf(out_buf, cap, "--:--");
        return;
    }
    int64_t hrs = seconds / 3600;
    int64_t mins = (seconds % 3600) / 60;
    int64_t secs = seconds % 60;
    if (hrs > 0) {
        snprintf(out_buf, cap, "%lld:%02lld:%02lld",
                 (long long)hrs, (long long)mins, (long long)secs);
    } else {
        snprintf(out_buf, cap, "%02lld:%02lld",
                 (long long)mins, (long long)secs);
    }
}

bool bs_ctrl_deal_started(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->deal_started;
}

bool bs_ctrl_deal_won(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->deal_won;
}

bool bs_ctrl_is_new_best_time(const bs_ctrl_t *ctrl) {
    return ctrl && ctrl->is_new_best_time_for_deal;
}

void bs_ctrl_abandon_active_deal(bs_ctrl_t *ctrl) {
    break_streak_if_abandoning_unwon_deal(ctrl);
}

bool bs_ctrl_stats_for_game(const bs_ctrl_t *ctrl, const char *game_id, bs_game_stats_t *out_stats) {
    if (!out_stats) return false;
    memset(out_stats, 0, sizeof(*out_stats));
    out_stats->best_time_s = -1;
    if (game_id) {
        ctrl_copy_str(out_stats->game_id, sizeof(out_stats->game_id), game_id);
    }
    const bs_game_stats_t *e = find_stats_entry_const(ctrl, game_id);
    if (!e) return false;
    *out_stats = *e;
    return true;
}

size_t bs_ctrl_played_stats_count(const bs_ctrl_t *ctrl) {
    if (!ctrl) return 0u;
    size_t count = 0u;
    for (size_t i = 0; i < ctrl->stats_count; ++i) {
        if (ctrl->stats[i].played > 0 || ctrl->stats[i].won > 0) {
            count++;
        }
    }
    return count;
}

static int cmp_played_stats_desc(const void *pa, const void *pb) {
    const bs_game_stats_t *a = (const bs_game_stats_t *)pa;
    const bs_game_stats_t *b = (const bs_game_stats_t *)pb;
    if (a->played != b->played) {
        return (a->played > b->played) ? -1 : 1;
    }
    char disp_a[128] = {0}, disp_b[128] = {0};
    bs_catalog_format_display_name(a->game_id, disp_a, sizeof(disp_a));
    bs_catalog_format_display_name(b->game_id, disp_b, sizeof(disp_b));
    int c = ci_strcmp(disp_a, disp_b);
    if (c != 0) return c;
    return strcmp(a->game_id, b->game_id);
}

size_t bs_ctrl_all_played_stats_sorted(const bs_ctrl_t *ctrl, bs_game_stats_t *out_arr, size_t max_count) {
    if (!ctrl || !out_arr || max_count == 0u) return 0u;
    size_t total = bs_ctrl_played_stats_count(ctrl);
    if (total == 0u) return 0u;

    bs_game_stats_t *tmp = (bs_game_stats_t *)malloc(total * sizeof(bs_game_stats_t));
    if (!tmp) return 0u;

    size_t n = 0u;
    for (size_t i = 0; i < ctrl->stats_count; ++i) {
        if (ctrl->stats[i].played > 0 || ctrl->stats[i].won > 0) {
            tmp[n++] = ctrl->stats[i];
        }
    }
    qsort(tmp, n, sizeof(tmp[0]), cmp_played_stats_desc);
    size_t copy_n = n < max_count ? n : max_count;
    memcpy(out_arr, tmp, copy_n * sizeof(bs_game_stats_t));
    free(tmp);
    return copy_n;
}

void bs_ctrl_reset_stats_for_game(bs_ctrl_t *ctrl, const char *game_id) {
    if (!ctrl || !game_id || game_id[0] == '\0') return;
    for (size_t i = 0; i < ctrl->stats_count; ++i) {
        if (strcmp(ctrl->stats[i].game_id, game_id) == 0) {
            if (i + 1u < ctrl->stats_count) {
                memmove(&ctrl->stats[i], &ctrl->stats[i + 1u],
                        (ctrl->stats_count - i - 1u) * sizeof(ctrl->stats[0]));
            }
            ctrl->stats_count--;
            break;
        }
    }
    if (strcmp(ctrl->game_id, game_id) == 0) {
        bool won = (ctrl->engine && bs_engine_get_state(ctrl->engine) == BS_STATE_WON);
        ctrl->scored_deal_id += 1u;
        ctrl->deal_started = false;
        ctrl->deal_won = won;
        ctrl->streak_broken_for_deal = false;
        ctrl->is_new_best_time_for_deal = false;
        ctrl->frozen_elapsed_seconds = 0;
        ctrl->has_active_clock_anchor = false;
    }
}

void bs_ctrl_reset_all_stats(bs_ctrl_t *ctrl) {
    if (!ctrl) return;
    ctrl->stats_count = 0u;
    bool won = (ctrl->engine && bs_engine_get_state(ctrl->engine) == BS_STATE_WON);
    ctrl->scored_deal_id += 1u;
    ctrl->deal_started = false;
    ctrl->deal_won = won;
    ctrl->streak_broken_for_deal = false;
    ctrl->is_new_best_time_for_deal = false;
    ctrl->frozen_elapsed_seconds = 0;
    ctrl->has_active_clock_anchor = false;
}

/* --- Pure-C UTF-8 INI Serialization & Resilient Parser --- */

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    bool oom;
} bs_ini_sb_t;

static void ini_sb_append_n(bs_ini_sb_t *sb, const char *s, size_t n) {
    if (sb->oom || n == 0u) return;
    if (sb->len + n + 1u > sb->cap) {
        size_t new_cap = sb->cap ? sb->cap * 2u : 1024u;
        while (new_cap < sb->len + n + 1u) new_cap *= 2u;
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

static void ini_sb_appendf(bs_ini_sb_t *sb, const char *fmt, ...) {
    if (sb->oom) return;
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0) {
        sb->oom = true;
        return;
    }
    if ((size_t)n < sizeof(tmp)) {
        ini_sb_append_n(sb, tmp, (size_t)n);
    } else {
        char *dyn = (char *)malloc((size_t)n + 1u);
        if (!dyn) {
            sb->oom = true;
            return;
        }
        va_start(ap, fmt);
        vsnprintf(dyn, (size_t)n + 1u, fmt, ap);
        va_end(ap);
        ini_sb_append_n(sb, dyn, (size_t)n);
        free(dyn);
    }
}

static int cmp_stats_by_id(const void *pa, const void *pb) {
    const bs_game_stats_t *a = (const bs_game_stats_t *)pa;
    const bs_game_stats_t *b = (const bs_game_stats_t *)pb;
    return strcmp(a->game_id, b->game_id);
}

char *bs_ctrl_serialize_ini(const bs_ctrl_t *ctrl, size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!ctrl) return NULL;

    bs_ini_sb_t sb = {0};
    ini_sb_appendf(&sb, "[General]\n");
    ini_sb_appendf(&sb, "version=1\n");
    const char *lg = ctrl->last_game_id[0] ? ctrl->last_game_id : ctrl->game_id;
    if (lg && lg[0] != '\0') {
        ini_sb_appendf(&sb, "last_game=%s\n", lg);
    }
    ini_sb_appendf(&sb, "active_deck=%s\n", bs_ctrl_active_deck(ctrl));
    ini_sb_appendf(&sb, "felt_theme=%d\n", (int)ctrl->felt_theme);

    ini_sb_appendf(&sb, "\n[Favorites]\n");
    ini_sb_appendf(&sb, "count=%zu\n", ctrl->favorite_count);
    for (size_t i = 0; i < ctrl->favorite_count; ++i) {
        ini_sb_appendf(&sb, "%zu=%s\n", i, ctrl->favorites[i]);
    }

    ini_sb_appendf(&sb, "\n[Recent]\n");
    ini_sb_appendf(&sb, "count=%zu\n", ctrl->recent_count);
    for (size_t i = 0; i < ctrl->recent_count; ++i) {
        ini_sb_appendf(&sb, "%zu=%s\n", i, ctrl->recents[i]);
    }

    if (ctrl->stats_count > 0u) {
        bs_game_stats_t *sorted = (bs_game_stats_t *)malloc(ctrl->stats_count * sizeof(bs_game_stats_t));
        if (!sorted) {
            free(sb.buf);
            return NULL;
        }
        memcpy(sorted, ctrl->stats, ctrl->stats_count * sizeof(bs_game_stats_t));
        qsort(sorted, ctrl->stats_count, sizeof(sorted[0]), cmp_stats_by_id);

        for (size_t i = 0; i < ctrl->stats_count; ++i) {
            const bs_game_stats_t *e = &sorted[i];
            if (e->played <= 0 && e->won <= 0) continue;
            ini_sb_appendf(&sb, "\n[Stats.%s]\n", e->game_id);
            ini_sb_appendf(&sb, "played=%lld\n", (long long)e->played);
            ini_sb_appendf(&sb, "won=%lld\n", (long long)e->won);
            ini_sb_appendf(&sb, "current_streak=%lld\n", (long long)e->current_streak);
            ini_sb_appendf(&sb, "best_streak=%lld\n", (long long)e->best_streak);
            if (e->best_time_s >= 0) {
                ini_sb_appendf(&sb, "best_time_s=%lld\n", (long long)e->best_time_s);
            }
            if (e->has_best_score) {
                ini_sb_appendf(&sb, "best_score=%lld\n", (long long)e->best_score);
            }
        }
        free(sorted);
    }

    if (sb.oom) {
        free(sb.buf);
        return NULL;
    }
    if (!sb.buf) {
        sb.buf = ctrl_strdup("");
        sb.len = 0;
    }
    if (out_len) *out_len = sb.len;
    return sb.buf;
}

typedef enum {
    INI_SEC_NONE = 0,
    INI_SEC_GENERAL = 1,
    INI_SEC_FAVORITES = 2,
    INI_SEC_RECENT = 3,
    INI_SEC_STATS = 4,
    INI_SEC_UNKNOWN = 5
} bs_ini_sec_t;

typedef struct {
    char last_game_id[64];
    char active_deck[64];
    bs_felt_theme_t felt_theme;

    char (*favorites)[64];
    size_t favorite_count;
    size_t favorite_cap;

    char recents[BS_MAX_RECENTS][64];
    size_t recent_count;

    bs_game_stats_t *stats;
    size_t stats_count;
    size_t stats_cap;
} bs_ini_staging_t;

static void staging_free(bs_ini_staging_t *st) {
    free(st->favorites);
    free(st->stats);
    memset(st, 0, sizeof(*st));
}

static bool staging_add_favorite(bs_ini_staging_t *st, const char *gid) {
    if (!bs_catalog_contains(gid)) return true;
    for (size_t i = 0; i < st->favorite_count; ++i) {
        if (strcmp(st->favorites[i], gid) == 0) return true;
    }
    if (st->favorite_count == st->favorite_cap) {
        size_t new_cap = st->favorite_cap ? st->favorite_cap * 2u : 16u;
        char (*nb)[64] = (char (*)[64])realloc(st->favorites, new_cap * sizeof(*nb));
        if (!nb) return false;
        st->favorites = nb;
        st->favorite_cap = new_cap;
    }
    ctrl_copy_str(st->favorites[st->favorite_count++], 64u, gid);
    return true;
}

static void staging_add_recent(bs_ini_staging_t *st, const char *gid) {
    if (!bs_catalog_contains(gid) || st->recent_count >= BS_MAX_RECENTS) return;
    for (size_t i = 0; i < st->recent_count; ++i) {
        if (strcmp(st->recents[i], gid) == 0) return;
    }
    ctrl_copy_str(st->recents[st->recent_count++], 64u, gid);
}

static bs_game_stats_t *staging_ensure_stats(bs_ini_staging_t *st, const char *gid) {
    if (!bs_catalog_contains(gid)) return NULL;
    for (size_t i = 0; i < st->stats_count; ++i) {
        if (strcmp(st->stats[i].game_id, gid) == 0) return &st->stats[i];
    }
    if (st->stats_count == st->stats_cap) {
        size_t new_cap = st->stats_cap ? st->stats_cap * 2u : 16u;
        bs_game_stats_t *nb = (bs_game_stats_t *)realloc(st->stats, new_cap * sizeof(bs_game_stats_t));
        if (!nb) return NULL;
        st->stats = nb;
        st->stats_cap = new_cap;
    }
    bs_game_stats_t *e = &st->stats[st->stats_count++];
    memset(e, 0, sizeof(*e));
    ctrl_copy_str(e->game_id, sizeof(e->game_id), gid);
    e->best_time_s = -1;
    return e;
}

static void trim_span(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1u] == ' ' || s[len - 1u] == '\t' || s[len - 1u] == '\r')) {
        s[--len] = '\0';
    }
    size_t start = 0;
    while (s[start] == ' ' || s[start] == '\t') {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1u);
    }
}

bool bs_ctrl_parse_ini(bs_ctrl_t *ctrl, const char *utf8_text, size_t len) {
    if (!ctrl || (!utf8_text && len > 0u)) {
        return false;
    }
    if (len == 0u) {
        return true;
    }
    if (!is_valid_utf8_len(utf8_text, len)) {
        return false;
    }

    size_t pos = 0u;
    if (len >= 3u &&
        (unsigned char)utf8_text[0] == 0xEFu &&
        (unsigned char)utf8_text[1] == 0xBBu &&
        (unsigned char)utf8_text[2] == 0xBFu) {
        pos = 3u;
    }

    bs_ini_staging_t st;
    memset(&st, 0, sizeof(st));
    ctrl_copy_str(st.active_deck, sizeof(st.active_deck), "anglo_poker");
    st.felt_theme = BS_FELT_EMERALD;

    bs_ini_sec_t cur_sec = INI_SEC_NONE;
    char cur_stats_gid[64] = {0};

    while (pos < len) {
        const char *nl = (const char *)memchr(utf8_text + pos, '\n', len - pos);
        size_t line_len = nl ? (size_t)(nl - (utf8_text + pos)) : (len - pos);
        char *line = (char *)malloc(line_len + 1u);
        if (!line) {
            staging_free(&st);
            return false;
        }
        memcpy(line, utf8_text + pos, line_len);
        line[line_len] = '\0';
        pos = nl ? (size_t)(nl - utf8_text) + 1u : len;

        trim_span(line);
        if (line[0] == '\0' || line[0] == ';' || line[0] == '#') {
            free(line);
            continue;
        }

        if (line[0] == '[') {
            size_t llen = strlen(line);
            if (llen < 3u || line[llen - 1u] != ']') {
                free(line);
                staging_free(&st);
                return false;
            }
            line[llen - 1u] = '\0';
            char *sec_name = line + 1;
            trim_span(sec_name);
            if (sec_name[0] == '\0' || strchr(sec_name, '[') != NULL || strchr(sec_name, ']') != NULL) {
                free(line);
                staging_free(&st);
                return false;
            }
            cur_stats_gid[0] = '\0';
            if (strcmp(sec_name, "General") == 0) {
                cur_sec = INI_SEC_GENERAL;
            } else if (strcmp(sec_name, "Favorites") == 0) {
                cur_sec = INI_SEC_FAVORITES;
            } else if (strcmp(sec_name, "Recent") == 0) {
                cur_sec = INI_SEC_RECENT;
            } else if (strncmp(sec_name, "Stats.", 6) == 0) {
                const char *gid = sec_name + 6;
                if (gid[0] == '\0' || strlen(gid) >= sizeof(cur_stats_gid)) {
                    cur_sec = INI_SEC_UNKNOWN;
                } else {
                    cur_sec = INI_SEC_STATS;
                    ctrl_copy_str(cur_stats_gid, sizeof(cur_stats_gid), gid);
                }
            } else {
                cur_sec = INI_SEC_UNKNOWN;
            }
            free(line);
            continue;
        }

        if (cur_sec == INI_SEC_NONE) {
            free(line);
            staging_free(&st);
            return false;
        }

        char *eq = strchr(line, '=');
        if (!eq) {
            free(line);
            staging_free(&st);
            return false;
        }
        *eq = '\0';
        char *key = line;
        char *val = eq + 1;
        trim_span(key);
        trim_span(val);
        if (key[0] == '\0') {
            free(line);
            staging_free(&st);
            return false;
        }

        bool ok = true;
        if (cur_sec == INI_SEC_GENERAL) {
            if (strcmp(key, "version") == 0) {
                int64_t v = 0;
                ok = parse_int64_strict(val, &v);
            } else if (strcmp(key, "last_game") == 0) {
                if (bs_catalog_contains(val)) {
                    ctrl_copy_str(st.last_game_id, sizeof(st.last_game_id), val);
                }
            } else if (strcmp(key, "active_deck") == 0) {
                if (bs_ctrl_is_valid_deck(val)) {
                    ctrl_copy_str(st.active_deck, sizeof(st.active_deck), val);
                } else {
                    ctrl_copy_str(st.active_deck, sizeof(st.active_deck), "anglo_poker");
                }
            } else if (strcmp(key, "felt_theme") == 0) {
                int64_t t = 0;
                if (!parse_int64_strict(val, &t)) {
                    ok = false;
                } else if (t >= BS_FELT_EMERALD && t <= BS_FELT_WARM_SLATE) {
                    st.felt_theme = (bs_felt_theme_t)t;
                } else {
                    st.felt_theme = BS_FELT_EMERALD;
                }
            }
        } else if (cur_sec == INI_SEC_FAVORITES) {
            if (strcmp(key, "count") == 0) {
                int64_t c = 0;
                ok = parse_int64_strict(val, &c);
            } else {
                ok = staging_add_favorite(&st, val);
            }
        } else if (cur_sec == INI_SEC_RECENT) {
            if (strcmp(key, "count") == 0) {
                int64_t c = 0;
                ok = parse_int64_strict(val, &c);
            } else {
                staging_add_recent(&st, val);
            }
        } else if (cur_sec == INI_SEC_STATS) {
            bs_game_stats_t *e = staging_ensure_stats(&st, cur_stats_gid);
            if (e) {
                int64_t iv = 0;
                if (strcmp(key, "played") == 0) {
                    ok = parse_int64_strict(val, &iv);
                    if (ok) e->played = iv;
                } else if (strcmp(key, "won") == 0) {
                    ok = parse_int64_strict(val, &iv);
                    if (ok) e->won = iv;
                } else if (strcmp(key, "current_streak") == 0) {
                    ok = parse_int64_strict(val, &iv);
                    if (ok) e->current_streak = iv;
                } else if (strcmp(key, "best_streak") == 0) {
                    ok = parse_int64_strict(val, &iv);
                    if (ok) e->best_streak = iv;
                } else if (strcmp(key, "best_time_s") == 0) {
                    ok = parse_int64_strict(val, &iv);
                    if (ok) e->best_time_s = iv;
                } else if (strcmp(key, "best_score") == 0) {
                    ok = parse_int64_strict(val, &iv);
                    if (ok) {
                        e->has_best_score = true;
                        e->best_score = iv;
                    }
                }
            }
        }

        free(line);
        if (!ok) {
            staging_free(&st);
            return false;
        }
    }

    /* Sanitize & clamp stats entries */
    size_t write_idx = 0u;
    for (size_t i = 0; i < st.stats_count; ++i) {
        bs_game_stats_t *e = &st.stats[i];
        if (e->played < 0) e->played = 0;
        if (e->won < 0) e->won = 0;
        if (e->played < e->won) e->played = e->won;
        if (e->current_streak < 0) e->current_streak = 0;
        if (e->best_streak < e->current_streak) e->best_streak = e->current_streak;
        if (e->best_time_s < 0) e->best_time_s = -1;
        if (e->played > 0 || e->won > 0) {
            st.stats[write_idx++] = *e;
        }
    }
    st.stats_count = write_idx;

    if (st.favorite_count > 1u) {
        qsort(st.favorites, st.favorite_count, sizeof(st.favorites[0]), cmp_fav_str);
    }

    /* Commit atomically into ctrl */
    ctrl_copy_str(ctrl->last_game_id, sizeof(ctrl->last_game_id), st.last_game_id);
    ctrl_copy_str(ctrl->active_deck, sizeof(ctrl->active_deck), st.active_deck);
    ctrl->felt_theme = st.felt_theme;

    free(ctrl->favorites);
    ctrl->favorites = st.favorites;
    ctrl->favorite_count = st.favorite_count;
    ctrl->favorite_cap = st.favorite_cap;

    ctrl->recent_count = st.recent_count;
    memcpy(ctrl->recents, st.recents, sizeof(ctrl->recents));

    free(ctrl->stats);
    ctrl->stats = st.stats;
    ctrl->stats_count = st.stats_count;
    ctrl->stats_cap = st.stats_cap;

    return true;
}
