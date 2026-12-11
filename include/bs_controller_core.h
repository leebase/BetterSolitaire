#ifndef BS_CONTROLLER_CORE_H
#define BS_CONTROLLER_CORE_H

#include "bs_engine.h"
#include "bs_layout.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BS_FELT_EMERALD = 0,
    BS_FELT_DEEP_NAVY = 1,
    BS_FELT_WARM_SLATE = 2,
    BS_THEME_TEAL_95 = 3
} bs_felt_theme_t;

typedef enum {
    BS_GESTURE_IDLE = 0,
    BS_GESTURE_PRESSED = 1,
    BS_GESTURE_DRAGGING = 2
} bs_gesture_state_t;

typedef enum {
    BS_KEY_LEFT = 0,
    BS_KEY_RIGHT = 1,
    BS_KEY_UP = 2,
    BS_KEY_DOWN = 3,
    BS_KEY_RETURN = 4,
    BS_KEY_SPACE = 5,
    BS_KEY_ESCAPE = 6
} bs_key_t;

enum {
    BS_MOD_SHIFT = 1u << 0
};

typedef struct {
    char game_id[64];
    int64_t played;
    int64_t won;
    int64_t current_streak;
    int64_t best_streak;
    int64_t best_time_s; /* -1 when unset */
    bool has_best_score;
    int64_t best_score;
} bs_game_stats_t;

typedef double (*bs_clock_fn)(void *ctx);

typedef struct bs_ctrl bs_ctrl_t;

bs_ctrl_t *bs_ctrl_create(const char *games_dir, char *err_buf, size_t err_cap);
void bs_ctrl_destroy(bs_ctrl_t *ctrl);

void bs_ctrl_set_clock_fn(bs_ctrl_t *ctrl, bs_clock_fn fn, void *ctx);

/* View & Layout */
void bs_ctrl_set_view_size(bs_ctrl_t *ctrl, double view_w, double view_h, double card_aspect);
void bs_ctrl_recompute_layout(bs_ctrl_t *ctrl);
const bs_engine_t *bs_ctrl_engine(const bs_ctrl_t *ctrl);
bs_engine_t *bs_ctrl_engine_mut(bs_ctrl_t *ctrl);
const bs_board_layout_t *bs_ctrl_layout(const bs_ctrl_t *ctrl);

/* Game lifecycle & actions */
bool bs_ctrl_load_game(bs_ctrl_t *ctrl, const char *game_id, uint64_t seed);
bool bs_ctrl_new_deal(bs_ctrl_t *ctrl, uint64_t seed);
bool bs_ctrl_restart_deal(bs_ctrl_t *ctrl);
bs_status_t bs_ctrl_deal(bs_ctrl_t *ctrl);
bs_status_t bs_ctrl_undo(bs_ctrl_t *ctrl);
bs_status_t bs_ctrl_redo(bs_ctrl_t *ctrl);
bool bs_ctrl_hint(bs_ctrl_t *ctrl);
bs_status_t bs_ctrl_move_cards(bs_ctrl_t *ctrl, int src_slot_id, int dst_slot_id, size_t card_count);
bs_status_t bs_ctrl_click_slot(bs_ctrl_t *ctrl, int slot_id);
bs_status_t bs_ctrl_double_click_slot(bs_ctrl_t *ctrl, int slot_id);

/* Options */
bool bs_ctrl_option_is_noop_radio(const bs_ctrl_t *ctrl, uint32_t bit);
bool bs_ctrl_option_needs_confirm(const bs_ctrl_t *ctrl, uint32_t bit);
bool bs_ctrl_toggle_option_bit(bs_ctrl_t *ctrl, uint32_t bit, uint64_t new_deal_seed);
bool bs_ctrl_toggle_option_matching(bs_ctrl_t *ctrl, const char *substr, uint64_t new_deal_seed);

/* Autoplay timer discipline */
uint64_t bs_ctrl_active_timer_id(const bs_ctrl_t *ctrl);
bool bs_ctrl_on_timer(bs_ctrl_t *ctrl, uint64_t timer_id);

/* Mouse & Keyboard gestures */
void bs_ctrl_on_mouse_down(bs_ctrl_t *ctrl, double x, double y, int click_count);
void bs_ctrl_on_mouse_move(bs_ctrl_t *ctrl, double x, double y);
void bs_ctrl_on_mouse_up(bs_ctrl_t *ctrl, double x, double y);
void bs_ctrl_on_capture_lost(bs_ctrl_t *ctrl);
bool bs_ctrl_wants_capture(const bs_ctrl_t *ctrl);
bool bs_ctrl_on_key(bs_ctrl_t *ctrl, bs_key_t key, uint32_t modifiers);

/* Observable state */
const char *bs_ctrl_game_id(const bs_ctrl_t *ctrl);
const char *bs_ctrl_last_game_id(const bs_ctrl_t *ctrl);
uint64_t bs_ctrl_seed(const bs_ctrl_t *ctrl);
uint64_t bs_ctrl_deal_gen(const bs_ctrl_t *ctrl);
uint64_t bs_ctrl_scored_deal_id(const bs_ctrl_t *ctrl);
const char *bs_ctrl_transient_hint(const bs_ctrl_t *ctrl);
const char *bs_ctrl_status_text(const bs_ctrl_t *ctrl);
bool bs_ctrl_is_board_blocked(const bs_ctrl_t *ctrl);
bool bs_ctrl_can_deal(const bs_ctrl_t *ctrl);
bool bs_ctrl_can_undo(const bs_ctrl_t *ctrl);
bool bs_ctrl_can_redo(const bs_ctrl_t *ctrl);
bool bs_ctrl_can_hint(const bs_ctrl_t *ctrl);
bool bs_ctrl_can_restart(const bs_ctrl_t *ctrl);

/* Drag & Focus state for rendering & tests */
bs_gesture_state_t bs_ctrl_gesture_state(const bs_ctrl_t *ctrl);
bool bs_ctrl_is_dragging(const bs_ctrl_t *ctrl);
const bs_card_t *bs_ctrl_drag_cards(const bs_ctrl_t *ctrl, size_t *out_count);
bs_rect_t bs_ctrl_drag_lead_rect(const bs_ctrl_t *ctrl);
double bs_ctrl_drag_step_x(const bs_ctrl_t *ctrl);
double bs_ctrl_drag_step_y(const bs_ctrl_t *ctrl);
int bs_ctrl_highlighted_drop_slot_id(const bs_ctrl_t *ctrl);
uint64_t bs_ctrl_single_click_count(const bs_ctrl_t *ctrl);
uint64_t bs_ctrl_double_click_count(const bs_ctrl_t *ctrl);

bool bs_ctrl_has_focus(const bs_ctrl_t *ctrl);
int bs_ctrl_focused_slot_id(const bs_ctrl_t *ctrl);
int bs_ctrl_focused_card_index(const bs_ctrl_t *ctrl);
bool bs_ctrl_has_pickup(const bs_ctrl_t *ctrl);
int bs_ctrl_pickup_slot_id(const bs_ctrl_t *ctrl);
int bs_ctrl_pickup_card_index(const bs_ctrl_t *ctrl);
size_t bs_ctrl_pickup_drag_count(const bs_ctrl_t *ctrl);

/* Decks & Felt Themes */
size_t bs_ctrl_deck_count(void);
const char *bs_ctrl_deck_id(size_t index);
const char *bs_ctrl_deck_display_name(const char *deck_id);
bool bs_ctrl_is_valid_deck(const char *deck_id);
const char *bs_ctrl_active_deck(const bs_ctrl_t *ctrl);
bool bs_ctrl_set_active_deck(bs_ctrl_t *ctrl, const char *deck_id);
bs_felt_theme_t bs_ctrl_felt_theme(const bs_ctrl_t *ctrl);
void bs_ctrl_set_felt_theme(bs_ctrl_t *ctrl, bs_felt_theme_t theme);

/* Favorites, Recents & Statistics */
bool bs_ctrl_is_favorite(const bs_ctrl_t *ctrl, const char *game_id);
bool bs_ctrl_toggle_favorite(bs_ctrl_t *ctrl, const char *game_id);
void bs_ctrl_set_favorite(bs_ctrl_t *ctrl, const char *game_id, bool favorite);
size_t bs_ctrl_favorite_count(const bs_ctrl_t *ctrl);
const char *bs_ctrl_favorite_at(const bs_ctrl_t *ctrl, size_t index);

size_t bs_ctrl_recent_count(const bs_ctrl_t *ctrl);
const char *bs_ctrl_recent_at(const bs_ctrl_t *ctrl, size_t index);

int64_t bs_ctrl_elapsed_seconds(const bs_ctrl_t *ctrl);
void bs_ctrl_format_seconds(int64_t seconds, char *out_buf, size_t cap);
bool bs_ctrl_deal_started(const bs_ctrl_t *ctrl);
bool bs_ctrl_deal_won(const bs_ctrl_t *ctrl);
bool bs_ctrl_is_new_best_time(const bs_ctrl_t *ctrl);
void bs_ctrl_abandon_active_deal(bs_ctrl_t *ctrl);

bool bs_ctrl_stats_for_game(const bs_ctrl_t *ctrl, const char *game_id, bs_game_stats_t *out_stats);
size_t bs_ctrl_played_stats_count(const bs_ctrl_t *ctrl);
size_t bs_ctrl_all_played_stats_sorted(const bs_ctrl_t *ctrl, bs_game_stats_t *out_arr, size_t max_count);
void bs_ctrl_reset_stats_for_game(bs_ctrl_t *ctrl, const char *game_id);
void bs_ctrl_reset_all_stats(bs_ctrl_t *ctrl);

/* Pure-C UTF-8 INI Serialization & Parsing (zero filesystem I/O) */
char *bs_ctrl_serialize_ini(const bs_ctrl_t *ctrl, size_t *out_len);
bool bs_ctrl_parse_ini(bs_ctrl_t *ctrl, const char *utf8_text, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BS_CONTROLLER_CORE_H */
