#ifndef BS_ENGINE_INTERNAL_H
#define BS_ENGINE_INTERNAL_H

#include "bs_engine.h"

#include <stdarg.h>
#include <stdio.h>

typedef uint32_t (*bs_rng_test_hook_fn)(void *ctx, uint32_t bound);

typedef struct {
    uint64_t state;
    bs_rng_test_hook_fn test_hook;
    void *test_hook_ctx;
} bs_rng_t;

void bs_rng_seed(bs_rng_t *rng, uint64_t seed);
uint32_t bs_rng_int_range(bs_rng_t *rng, uint32_t bound);

typedef struct {
    bs_slot_t pub;
    bs_card_t *cards_buf;
    size_t cards_cap;
} bs_slot_internal_t;

typedef struct bs_backend_vtable {
    void (*destroy)(void *backend_ctx);
    bs_status_t (*load_game)(bs_engine_t *engine, const char *game_path, const char *game_id);
    bs_status_t (*clear_future)(bs_engine_t *engine);
    bs_status_t (*call_new_game)(bs_engine_t *engine, double *out_w, double *out_h);
    bs_status_t (*call_start_game)(bs_engine_t *engine);
    bs_status_t (*call_game_over)(bs_engine_t *engine, bool *out_bool);
    bs_status_t (*call_winning_game)(bs_engine_t *engine, bool *out_bool);
    bs_status_t (*call_dealable)(bs_engine_t *engine, bool *out_bool);
    bs_status_t (*call_button_pressed)(bs_engine_t *engine, int slot_id, const bs_card_t *cards, size_t n_cards, bool *out_bool);
    bs_status_t (*call_droppable)(bs_engine_t *engine, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool);
    bs_status_t (*call_button_released)(bs_engine_t *engine, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool);
    bs_status_t (*call_button_clicked)(bs_engine_t *engine, int slot_id, bool *out_bool);
    bs_status_t (*call_button_double_clicked)(bs_engine_t *engine, int slot_id, bool *out_bool);
    bs_status_t (*call_do_deal_next_cards)(bs_engine_t *engine);
    bs_status_t (*call_record_move)(bs_engine_t *engine, int slot_id, const bs_card_t *cards, size_t n_cards);
    bs_status_t (*call_end_move)(bs_engine_t *engine);
    bs_status_t (*call_discard_move)(bs_engine_t *engine);
    bs_status_t (*call_undo)(bs_engine_t *engine);
    bs_status_t (*call_redo)(bs_engine_t *engine);
    bs_status_t (*call_run_delayed_call)(bs_engine_t *engine);
    void (*cancel_delayed_call)(bs_engine_t *engine);
    bs_status_t (*call_get_hint)(bs_engine_t *engine, char **out_hint);
    bs_status_t (*call_get_options)(bs_engine_t *engine, bs_option_t **out_opts, size_t *out_count);
    bs_status_t (*call_change_options)(bs_engine_t *engine, uint32_t mask, uint32_t value, uint32_t *out_new_value);
} bs_backend_vtable_t;

struct bs_engine {
    bs_backend_t backend_type;
    const bs_backend_vtable_t *vtable;
    void *backend_ctx;

    char *games_dir;
    char *game_id;

    bs_rng_t rng;
    bs_rng_t saved_rng;
    bool has_saved_rng;

    bs_game_state_t state;
    uint32_t features;
    double width;
    double height;
    int timeout;

    char *score;
    char *statusbar;
    char *last_error;

    bool can_undo;
    bool can_redo;
    bool can_deal;
    bool has_delayed_call;
    bool had_exception;

    bs_slot_internal_t *slots;
    size_t slot_count;
    size_t slot_cap;

    /* Test instrumentation counter incremented on every Scheme entry */
    uint64_t scheme_entry_count;
};

/* Backend constructors */
bool bs_backend_s7_init(bs_engine_t *engine, char *err_buf, size_t err_cap);
bool bs_backend_guile_init(bs_engine_t *engine, char *err_buf, size_t err_cap);

/* Shared helpers for backends and engine */
char *bs_strdup(const char *s);
void bs_engine_set_error(bs_engine_t *engine, const char *fmt, ...);
bool bs_is_valid_utf8(const char *s);
FILE *bs_fopen_utf8(const char *utf8_path, const char *mode);
char *bs_read_text_file(const char *path, size_t *out_len);
char *bs_path_join_scm(const char *dir, const char *name_or_file);

/* Shared primitive handlers invoked by Scheme bindings */
void bs_prim_set_feature_word(bs_engine_t *engine, uint32_t mask);
uint32_t bs_prim_get_feature_word(const bs_engine_t *engine);
void bs_prim_set_statusbar(bs_engine_t *engine, const char *msg);
void bs_prim_reset_surface(bs_engine_t *engine);
bool bs_prim_add_slot(bs_engine_t *engine, int id, bs_slot_type_t type,
                      bs_expansion_mode_t exp_mode, int exp_depth,
                      double x, double y,
                      const bs_card_t *cards, size_t n_cards);
bs_slot_internal_t *bs_prim_find_slot(bs_engine_t *engine, int slot_id);
bool bs_prim_set_cards(bs_slot_internal_t *slot, const bs_card_t *cards, size_t n_cards);
bool bs_prim_set_x_expansion(bs_engine_t *engine, int slot_id, double dx);
bool bs_prim_set_y_expansion(bs_engine_t *engine, int slot_id, double dy);
uint32_t bs_prim_aisleriot_random(bs_engine_t *engine, uint32_t bound);
void bs_prim_update_score(bs_engine_t *engine, const char *score);
bool bs_prim_format_hint(int kind, const char *str1, const char *str2, char **out_hint);

/* Option validation helper shared between backends */
bool bs_options_compute_change(const bs_option_t *opts, size_t count,
                               uint32_t mask, uint32_t value,
                               bool *out_new_states, uint32_t *out_new_value);

/* Test-only hooks for independent host-invariant tests */
void bs_engine_set_test_rng_hook(bs_engine_t *engine, bs_rng_test_hook_fn fn, void *ctx);
uint64_t bs_engine_get_scheme_entry_count(const bs_engine_t *engine);

#endif /* BS_ENGINE_INTERNAL_H */
