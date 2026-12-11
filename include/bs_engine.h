#ifndef BS_ENGINE_H
#define BS_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BS_MAX_REDEALS 64

typedef uint8_t bs_card_t;

static inline bs_card_t bs_card_make(uint8_t rank, uint8_t suit, bool face_up) {
    return (bs_card_t)((((uint8_t)rank & 0x0Fu) << 3) |
                       (((uint8_t)suit & 0x03u) << 1) |
                       (face_up ? 0x01u : 0x00u));
}

static inline uint8_t bs_card_rank(bs_card_t card) {
    return (uint8_t)((card >> 3) & 0x0Fu);
}

static inline uint8_t bs_card_suit(bs_card_t card) {
    return (uint8_t)((card >> 1) & 0x03u);
}

static inline bool bs_card_face_up(bs_card_t card) {
    return (card & 0x01u) != 0u;
}

typedef enum {
    BS_BACKEND_S7 = 0,
    BS_BACKEND_GUILE = 1
} bs_backend_t;

typedef enum {
    BS_OPTION_CHECK = 0,
    BS_OPTION_RADIO = 1
} bs_option_type_t;

typedef enum {
    BS_SLOT_UNKNOWN = 0,
    BS_SLOT_CHOOSER = 1,
    BS_SLOT_FOUNDATION = 2,
    BS_SLOT_RESERVE = 3,
    BS_SLOT_STOCK = 4,
    BS_SLOT_TABLEAU = 5,
    BS_SLOT_WASTE = 6
} bs_slot_type_t;

typedef enum {
    BS_EXPAND_NONE = 0,
    BS_EXPAND_DOWN = 1,
    BS_EXPAND_RIGHT = 2,
    BS_EXPAND_PARTIAL_DOWN = 3,
    BS_EXPAND_PARTIAL_RIGHT = 4
} bs_expansion_mode_t;

enum {
    BS_FEATURE_DROPPABLE = 1u << 0,
    BS_FEATURE_SCORE_HIDDEN = 1u << 1,
    BS_FEATURE_DEALABLE = 1u << 2
};

typedef enum {
    BS_STATE_UNINITIALISED = 0,
    BS_STATE_LOADED = 1,
    BS_STATE_BEGIN = 2,
    BS_STATE_RUNNING = 3,
    BS_STATE_OVER = 4,
    BS_STATE_WON = 5
} bs_game_state_t;

typedef enum {
    BS_OK = 0,
    BS_REJECTED = 1,
    BS_UNAVAILABLE = 2,
    BS_ERR_INVALID_ARG = 3,
    BS_ERR_STATE = 4,
    BS_ERR_SCHEME = 5,
    BS_ERR_REDEAL_LIMIT = 6,
    BS_ERR_IO = 7
} bs_status_t;

typedef struct {
    int id;
    bs_slot_type_t type;
    bs_expansion_mode_t expansion_mode;
    int expansion_depth;
    double x;
    double y;
    double dx;
    double dy;
    bool dx_set;
    bool dy_set;
    const bs_card_t *cards;
    size_t card_count;
} bs_slot_t;

typedef struct {
    char *display_name; /* heap-allocated UTF-8, freed by bs_options_free */
    bs_option_type_t type;
    uint32_t bit;       /* 1u << idx (idx < 31) */
    uint32_t group_id;  /* 0 for CHECK; >= 1 for contiguous RADIO group */
    bool set;
} bs_option_t;

typedef struct bs_engine bs_engine_t;

/* games_dir is a UTF-8 directory path containing AisleRiot .scm scripts. */
bs_engine_t *bs_engine_create(bs_backend_t backend, const char *games_dir, char *err_buf, size_t err_cap);
void bs_engine_destroy(bs_engine_t *engine);

bs_status_t bs_engine_load_game(bs_engine_t *engine, const char *game_id);
bs_status_t bs_engine_new_game(bs_engine_t *engine, uint64_t seed);
bs_status_t bs_engine_restart_game(bs_engine_t *engine);

bs_game_state_t bs_engine_get_state(const bs_engine_t *engine);
uint32_t bs_engine_get_features(const bs_engine_t *engine);
void bs_engine_get_geometry(const bs_engine_t *engine, double *out_w, double *out_h);
size_t bs_engine_get_slot_count(const bs_engine_t *engine);
const bs_slot_t *bs_engine_get_slot(const bs_engine_t *engine, size_t index);
const char *bs_engine_get_game_id(const bs_engine_t *engine);
const char *bs_engine_get_score(const bs_engine_t *engine);
const char *bs_engine_get_statusbar(const bs_engine_t *engine);
const char *bs_engine_get_last_error(const bs_engine_t *engine);
bool bs_engine_can_undo(const bs_engine_t *engine);
bool bs_engine_can_redo(const bs_engine_t *engine);
bool bs_engine_can_deal(const bs_engine_t *engine);
bool bs_engine_has_delayed_call(const bs_engine_t *engine);
bool bs_engine_had_exception(const bs_engine_t *engine);

bs_status_t bs_engine_drag_valid(bs_engine_t *engine, int slot_id, size_t card_count, bool *out_valid);
bs_status_t bs_engine_drop_valid(bs_engine_t *engine, int src_slot, int dst_slot, size_t card_count, bool *out_valid);
bs_status_t bs_engine_move_cards(bs_engine_t *engine, int src_slot, int dst_slot, size_t card_count);
bs_status_t bs_engine_click(bs_engine_t *engine, int slot_id);
bs_status_t bs_engine_double_click(bs_engine_t *engine, int slot_id);
bs_status_t bs_engine_deal(bs_engine_t *engine);
bs_status_t bs_engine_undo(bs_engine_t *engine);
bs_status_t bs_engine_redo(bs_engine_t *engine);
bs_status_t bs_engine_run_delayed_call(bs_engine_t *engine);

bs_status_t bs_engine_get_hint(bs_engine_t *engine, char **out_hint);
bs_status_t bs_engine_get_options(bs_engine_t *engine, bs_option_t **out_opts, size_t *out_count);
bs_status_t bs_engine_change_options(bs_engine_t *engine, uint32_t mask, uint32_t value, uint32_t *out_new_value);

char *bs_engine_snapshot_json(const bs_engine_t *engine); /* strictly passive, zero Scheme calls */
void bs_free(void *ptr);
void bs_options_free(bs_option_t *opts, size_t count);

#ifdef __cplusplus
}
#endif

#endif /* BS_ENGINE_H */
