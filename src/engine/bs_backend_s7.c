#include "bs_engine_internal.h"
#include "s7.h"

#ifdef BS_HAVE_EMBEDDED_SHIM
#include "s7_guile_shim_embed.h"
#endif

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    L_NEW_GAME = 0,
    L_BUTTON_PRESSED = 1,
    L_BUTTON_RELEASED = 2,
    L_BUTTON_CLICKED = 3,
    L_BUTTON_DOUBLE_CLICKED = 4,
    L_GAME_OVER = 5,
    L_WINNING_GAME = 6,
    L_HINT = 7,
    L_GET_OPTIONS = 8,
    L_APPLY_OPTIONS = 9,
    L_TIMEOUT = 10,
    L_DROPPABLE = 11,
    L_DEALABLE = 12,
    N_LAMBDAS = 13,
    LAST_MANDATORY_LAMBDA = L_TIMEOUT
};

static const char *const k_lambda_names[N_LAMBDAS] = {
    "new-game",
    "button-pressed",
    "button-released",
    "button-clicked",
    "button-double-clicked",
    "game-over",
    "winning-game",
    "hint",
    "get-options",
    "apply-options",
    "timeout",
    "droppable",
    "dealable"
};

#define MAX_LOAD_BUFFERS 16

typedef enum {
    S7_OP_NONE = 0,
    S7_OP_LOAD_GAME,
    S7_OP_CALL_PROC,
    S7_OP_CALL_NAME,
    S7_OP_CLEAR_FUTURE,
    S7_OP_CHANGE_OPTIONS
} bs_s7_op_t;

typedef struct {
    bs_s7_op_t op;
    s7_pointer proc;
    const char *name;
    s7_pointer args;
    const char *game_path;
    uint32_t opt_mask;
    uint32_t opt_value;
    uint32_t opt_new_value;
    bs_status_t opt_status;
    s7_pointer result;
} bs_s7_pending_t;

typedef struct {
    bs_engine_t *engine;
    s7_scheme *sc;

    s7_pointer ctx_sym;
    s7_int ctx_sym_loc;

    s7_pointer game_env;
    s7_int game_env_loc;
    bool has_game_env;

    s7_pointer lambdas[N_LAMBDAS];
    s7_int lambda_locs[N_LAMBDAS];
    bool lambda_rooted[N_LAMBDAS];

    s7_pointer delayed_thunk;
    s7_int delayed_loc;
    bool delayed_rooted;

    s7_pointer err_handler;
    s7_int err_handler_loc;
    s7_pointer body_thunk;
    s7_int body_thunk_loc;

    bool caught_error;
    bs_s7_pending_t pending;

    char *load_bufs[MAX_LOAD_BUFFERS];
    size_t load_buf_count;
} bs_s7_ctx_t;

static bs_s7_ctx_t *get_ctx(s7_scheme *sc) {
    s7_pointer sym = s7_symbol_table_find_name(sc, "*bs-s7-ctx*");
    if (!sym || sym == s7_undefined(sc)) {
        return NULL;
    }
    s7_pointer ptr = s7_let_ref(sc, s7_rootlet(sc), sym);
    if (!s7_is_c_pointer(ptr)) {
        return NULL;
    }
    return (bs_s7_ctx_t *)s7_c_pointer(ptr);
}

static void free_load_bufs(bs_s7_ctx_t *ctx) {
    for (size_t i = 0; i < ctx->load_buf_count; ++i) {
        free(ctx->load_bufs[i]);
        ctx->load_bufs[i] = NULL;
    }
    ctx->load_buf_count = 0;
}

static void track_load_buf(bs_s7_ctx_t *ctx, char *buf) {
    if (!buf) {
        return;
    }
    if (ctx->load_buf_count < MAX_LOAD_BUFFERS) {
        ctx->load_bufs[ctx->load_buf_count++] = buf;
    } else {
        free(buf);
    }
}

static void unroot_lambda(bs_s7_ctx_t *ctx, int idx) {
    if (ctx->lambda_rooted[idx]) {
        s7_gc_unprotect_at(ctx->sc, ctx->lambda_locs[idx]);
        ctx->lambdas[idx] = s7_undefined(ctx->sc);
        ctx->lambda_locs[idx] = -1;
        ctx->lambda_rooted[idx] = false;
    }
}

static void set_lambda_rooted(bs_s7_ctx_t *ctx, int idx, s7_pointer proc) {
    unroot_lambda(ctx, idx);
    ctx->lambdas[idx] = proc;
    if (proc && proc != s7_undefined(ctx->sc)) {
        ctx->lambda_locs[idx] = s7_gc_protect(ctx->sc, proc);
        ctx->lambda_rooted[idx] = true;
    }
}

static void unroot_all_lambdas(bs_s7_ctx_t *ctx) {
    for (int i = 0; i < N_LAMBDAS; ++i) {
        unroot_lambda(ctx, i);
    }
}

static void s7_cancel_delayed_call(bs_engine_t *engine) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    if (ctx && ctx->delayed_rooted) {
        s7_gc_unprotect_at(ctx->sc, ctx->delayed_loc);
        ctx->delayed_thunk = s7_undefined(ctx->sc);
        ctx->delayed_loc = -1;
        ctx->delayed_rooted = false;
    }
    engine->has_delayed_call = false;
}

/* --- Square-bracket normalization for Guile-syntax scripts (e.g. wall.scm) --- */

static char *bs_scm_normalize_brackets(const char *src, size_t len) {
    char *out = (char *)malloc(len + 1);
    if (!out) {
        return NULL;
    }
    memcpy(out, src, len);
    out[len] = '\0';

    size_t i = 0;
    int block_comment_depth = 0;
    bool in_line_comment = false;
    bool in_string = false;

    while (i < len) {
        char c = out[i];
        if (in_line_comment) {
            if (c == '\n' || c == '\r') {
                in_line_comment = false;
            }
            i++;
        } else if (block_comment_depth > 0) {
            if (c == '#' && i + 1 < len && out[i + 1] == '|') {
                block_comment_depth++;
                i += 2;
            } else if (c == '|' && i + 1 < len && out[i + 1] == '#') {
                block_comment_depth--;
                i += 2;
            } else {
                i++;
            }
        } else if (in_string) {
            if (c == '\\' && i + 1 < len) {
                i += 2;
            } else if (c == '"') {
                in_string = false;
                i++;
            } else {
                i++;
            }
        } else {
            if (c == ';') {
                in_line_comment = true;
                i++;
            } else if (c == '"') {
                in_string = true;
                i++;
            } else if (c == '#' && i + 1 < len && out[i + 1] == '|') {
                block_comment_depth = 1;
                i += 2;
            } else if (c == '#' && i + 2 < len && out[i + 1] == '\\') {
                i += 3;
                while (i < len && isalpha((unsigned char)out[i])) {
                    i++;
                }
            } else if (c == '[') {
                out[i] = '(';
                i++;
            } else if (c == ']') {
                out[i] = ')';
                i++;
            } else {
                i++;
            }
        }
    }
    return out;
}

/* --- Card & deck conversion (C bottom-to-top <-> Scheme top-to-bottom) --- */

static s7_pointer c2scm_card(s7_scheme *sc, bs_card_t c) {
    return s7_list(sc, 3,
                   s7_make_integer(sc, (s7_int)bs_card_rank(c)),
                   s7_make_integer(sc, (s7_int)bs_card_suit(c)),
                   s7_make_boolean(sc, bs_card_face_up(c)));
}

static bs_card_t scm2c_card(s7_scheme *sc, s7_pointer card_data) {
    if (!s7_is_pair(card_data) || !s7_is_pair(s7_cdr(card_data)) || !s7_is_pair(s7_cddr(card_data))) {
        s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-card"),
                 s7_list(sc, 1, s7_make_string(sc, "Invalid card representation")));
    }
    s7_pointer r_obj = s7_car(card_data);
    s7_pointer s_obj = s7_cadr(card_data);
    s7_pointer f_obj = s7_caddr(card_data);
    if (!s7_is_integer(r_obj) || !s7_is_integer(s_obj)) {
        s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-card"),
                 s7_list(sc, 1, s7_make_string(sc, "Card rank/suit must be integers")));
    }
    uint8_t rank = (uint8_t)s7_integer(r_obj);
    uint8_t suit = (uint8_t)s7_integer(s_obj);
    bool face_up = s7_boolean(sc, f_obj);
    return bs_card_make(rank, suit, face_up);
}

static s7_pointer c2scm_deck(s7_scheme *sc, const bs_card_t *cards, size_t n_cards) {
    s7_pointer list = s7_nil(sc);
    s7_int loc = s7_gc_protect(sc, list);
    for (size_t i = 0; i < n_cards; ++i) {
        s7_pointer card = c2scm_card(sc, cards[i]);
        list = s7_cons(sc, card, list);
        s7_gc_protect_via_location(sc, list, loc);
    }
    s7_gc_unprotect_at(sc, loc);
    return list;
}

static bs_card_t *scm2c_deck(s7_scheme *sc, s7_pointer cards_list, size_t *out_n) {
    *out_n = 0;
    if (s7_is_null(sc, cards_list)) {
        return NULL;
    }
    if (!s7_is_proper_list(sc, cards_list)) {
        s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-cards"),
                 s7_list(sc, 1, s7_make_string(sc, "Expected proper list of cards")));
    }
    s7_int len = s7_list_length(sc, cards_list);
    if (len <= 0) {
        return NULL;
    }
    size_t n = (size_t)len;
    bs_card_t *buf = (bs_card_t *)malloc(n * sizeof(bs_card_t));
    if (!buf) {
        s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                 s7_list(sc, 1, s7_make_string(sc, "Out of memory converting deck")));
    }
    size_t idx = n;
    for (s7_pointer p = cards_list; !s7_is_null(sc, p); p = s7_cdr(p)) {
        buf[--idx] = scm2c_card(sc, s7_car(p));
    }
    *out_n = n;
    return buf;
}

/* --- 20 (aisleriot interface) primitives + environment helpers --- */

static s7_pointer prim_s7_current_module(s7_scheme *sc, s7_pointer args) {
    (void)args;
    bs_s7_ctx_t *ctx = get_ctx(sc);
    return (ctx && ctx->has_game_env) ? ctx->game_env : s7_rootlet(sc);
}

static s7_pointer prim_s7_primitive_load_path(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer name_obj = s7_car(args);
    if (!s7_is_string(name_obj)) {
        return s7_wrong_type_arg_error(sc, "primitive-load-path", 1, name_obj, "a string");
    }
    const char *name = s7_string(name_obj);
    char *path = bs_path_join_scm(ctx->engine->games_dir, name);
    if (!path) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                        s7_list(sc, 1, s7_make_string(sc, "OOM in primitive-load-path")));
    }
    size_t len = 0;
    char *raw = bs_read_text_file(path, &len);
    free(path);
    if (!raw) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-io"),
                        s7_list(sc, 2, s7_make_string(sc, "Cannot read game script"), name_obj));
    }
    char *norm = bs_scm_normalize_brackets(raw, len);
    free(raw);
    if (!norm) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                        s7_list(sc, 1, s7_make_string(sc, "OOM normalizing script")));
    }
    track_load_buf(ctx, norm);
    return s7_load_c_string_with_environment(sc, norm, (s7_int)len, ctx->game_env);
}

static s7_pointer prim_s7_set_feature_word(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer mask_obj = s7_car(args);
    if (!s7_is_integer(mask_obj)) {
        return s7_wrong_type_arg_error(sc, "set-feature-word!", 1, mask_obj, "an integer");
    }
    bs_prim_set_feature_word(ctx->engine, (uint32_t)s7_integer(mask_obj));
    return s7_nil(sc);
}

static s7_pointer prim_s7_get_feature_word(s7_scheme *sc, s7_pointer args) {
    (void)args;
    bs_s7_ctx_t *ctx = get_ctx(sc);
    return s7_make_integer(sc, (s7_int)bs_prim_get_feature_word(ctx->engine));
}

static s7_pointer prim_s7_set_statusbar_message(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer msg = s7_car(args);
    if (s7_is_string(msg)) {
        bs_prim_set_statusbar(ctx->engine, s7_string(msg));
    }
    return s7_nil(sc);
}

static s7_pointer prim_s7_reset_surface(s7_scheme *sc, s7_pointer args) {
    (void)args;
    bs_s7_ctx_t *ctx = get_ctx(sc);
    bs_prim_reset_surface(ctx->engine);
    return s7_nil(sc);
}

static bool s7_eq_sym(s7_scheme *sc, s7_pointer obj, const char *name) {
    return s7_is_symbol(obj) && s7_is_eq(obj, s7_make_symbol(sc, name));
}

static s7_pointer prim_s7_add_slot(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    if (ctx->engine->state > BS_STATE_BEGIN) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-call"),
                        s7_list(sc, 1, s7_make_string(sc, "Cannot add a new slot after the game has started.")));
    }
    s7_pointer slot_data = s7_car(args);
    if (!s7_is_pair(slot_data) || !s7_is_pair(s7_cdr(slot_data)) || !s7_is_pair(s7_cddr(slot_data))) {
        return s7_wrong_type_arg_error(sc, "add-slot", 1, slot_data, "slot descriptor list");
    }

    int id = (int)s7_integer(s7_car(slot_data));
    s7_pointer cards_scm = s7_cadr(slot_data);
    s7_pointer placement = s7_caddr(slot_data);
    s7_pointer mode_sym = s7_car(placement);
    s7_pointer coords = s7_cadr(placement);

    bs_expansion_mode_t exp_mode = BS_EXPAND_NONE;
    int exp_depth = 0;
    if (s7_eq_sym(sc, mode_sym, "expanded")) {
        exp_mode = BS_EXPAND_DOWN;
    } else if (s7_eq_sym(sc, mode_sym, "expanded-right")) {
        exp_mode = BS_EXPAND_RIGHT;
    } else if (s7_eq_sym(sc, mode_sym, "partially-expanded")) {
        exp_mode = BS_EXPAND_PARTIAL_DOWN;
        exp_depth = (int)s7_integer(s7_caddr(placement));
    } else if (s7_eq_sym(sc, mode_sym, "partially-expanded-right")) {
        exp_mode = BS_EXPAND_PARTIAL_RIGHT;
        exp_depth = (int)s7_integer(s7_caddr(placement));
    }

    double x = s7_number_to_real(sc, s7_car(coords));
    double y = s7_number_to_real(sc, s7_cadr(coords));

    bs_slot_type_t slot_type = BS_SLOT_UNKNOWN;
    s7_pointer tail = s7_cdddr(slot_data);
    if (s7_is_pair(tail)) {
        s7_pointer ts = s7_car(tail);
        if (s7_eq_sym(sc, ts, "chooser")) slot_type = BS_SLOT_CHOOSER;
        else if (s7_eq_sym(sc, ts, "foundation")) slot_type = BS_SLOT_FOUNDATION;
        else if (s7_eq_sym(sc, ts, "reserve")) slot_type = BS_SLOT_RESERVE;
        else if (s7_eq_sym(sc, ts, "stock")) slot_type = BS_SLOT_STOCK;
        else if (s7_eq_sym(sc, ts, "tableau")) slot_type = BS_SLOT_TABLEAU;
        else if (s7_eq_sym(sc, ts, "waste")) slot_type = BS_SLOT_WASTE;
    }

    size_t n_cards = 0;
    bs_card_t *cards = scm2c_deck(sc, cards_scm, &n_cards);
    bool ok = bs_prim_add_slot(ctx->engine, id, slot_type, exp_mode, exp_depth, x, y, cards, n_cards);
    free(cards);
    if (!ok) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-call"),
                        s7_list(sc, 1, s7_make_string(sc, "Failed to add slot")));
    }
    return s7_nil(sc);
}

static s7_pointer prim_s7_get_slot(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer id_obj = s7_car(args);
    int id = (int)s7_integer(id_obj);
    bs_slot_internal_t *slot = bs_prim_find_slot(ctx->engine, id);
    if (!slot) {
        return s7_nil(sc);
    }
    s7_pointer deck = c2scm_deck(sc, slot->cards_buf, slot->pub.card_count);
    return s7_list(sc, 2, id_obj, deck);
}

static s7_pointer prim_s7_set_cards(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    int id = (int)s7_integer(s7_car(args));
    s7_pointer new_cards = s7_cadr(args);
    bs_slot_internal_t *slot = bs_prim_find_slot(ctx->engine, id);
    if (!slot) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-slot"),
                        s7_list(sc, 1, s7_make_string(sc, "Unknown slot id in set-cards-c!")));
    }
    size_t n_cards = 0;
    bs_card_t *cards = scm2c_deck(sc, new_cards, &n_cards);
    bool ok = bs_prim_set_cards(slot, cards, n_cards);
    free(cards);
    if (!ok) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                        s7_list(sc, 1, s7_make_string(sc, "Out of memory in set-cards-c!")));
    }
    return s7_t(sc);
}

static s7_pointer prim_s7_set_slot_x_expansion(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    int id = (int)s7_integer(s7_car(args));
    double dx = s7_number_to_real(sc, s7_cadr(args));
    if (!bs_prim_set_x_expansion(ctx->engine, id, dx)) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-call"),
                        s7_list(sc, 1, s7_make_string(sc, "Invalid slot x-expansion")));
    }
    return s7_nil(sc);
}

static s7_pointer prim_s7_set_slot_y_expansion(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    int id = (int)s7_integer(s7_car(args));
    double dy = s7_number_to_real(sc, s7_cadr(args));
    if (!bs_prim_set_y_expansion(ctx->engine, id, dy)) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-call"),
                        s7_list(sc, 1, s7_make_string(sc, "Invalid slot y-expansion")));
    }
    return s7_nil(sc);
}

static s7_pointer pop_arg(s7_scheme *sc, s7_pointer *cur, const char *name) {
    if (!s7_is_pair(*cur)) {
        s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-lambda"),
                 s7_list(sc, 2, s7_make_string(sc, "Missing lambda argument in set-lambda"),
                         s7_make_string(sc, name)));
    }
    s7_pointer val = s7_car(*cur);
    *cur = s7_cdr(*cur);
    return val;
}

static s7_pointer prim_s7_set_lambda(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer cur = args;
    for (int i = 0; i <= LAST_MANDATORY_LAMBDA; ++i) {
        set_lambda_rooted(ctx, i, pop_arg(sc, &cur, k_lambda_names[i]));
    }
    if (ctx->engine->features & BS_FEATURE_DROPPABLE) {
        set_lambda_rooted(ctx, L_DROPPABLE, pop_arg(sc, &cur, "droppable"));
    } else {
        unroot_lambda(ctx, L_DROPPABLE);
    }
    if (ctx->engine->features & BS_FEATURE_DEALABLE) {
        set_lambda_rooted(ctx, L_DEALABLE, pop_arg(sc, &cur, "dealable"));
    } else {
        unroot_lambda(ctx, L_DEALABLE);
    }
    return s7_nil(sc);
}

static s7_pointer prim_s7_set_lambda_x(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer sym = s7_car(args);
    s7_pointer proc = s7_cadr(args);
    for (int i = 0; i < N_LAMBDAS; ++i) {
        if (s7_eq_sym(sc, sym, k_lambda_names[i])) {
            set_lambda_rooted(ctx, i, proc);
            return s7_nil(sc);
        }
    }
    return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-call"),
                    s7_list(sc, 1, s7_make_string(sc, "Unknown lambda name in set-lambda!")));
}

static s7_pointer prim_s7_aisleriot_random(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer range = s7_car(args);
    if (!s7_is_integer(range)) {
        return s7_wrong_type_arg_error(sc, "aisleriot-random", 1, range, "an exact integer");
    }
    s7_int val = s7_integer(range);
    if (val < 1 || val > (s7_int)UINT32_MAX) {
        return s7_out_of_range_error(sc, "aisleriot-random", 1, range, "bound must be in [1, UINT32_MAX]");
    }
    return s7_make_integer(sc, (s7_int)bs_prim_aisleriot_random(ctx->engine, (uint32_t)val));
}

static s7_pointer prim_s7_click_to_move_p(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return s7_f(sc);
}

static s7_pointer prim_s7_update_score(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer s_obj = s7_car(args);
    if (s7_is_string(s_obj)) {
        bs_prim_update_score(ctx->engine, s7_string(s_obj));
    }
    return s_obj;
}

static s7_pointer prim_s7_get_timeout(s7_scheme *sc, s7_pointer args) {
    (void)args;
    bs_s7_ctx_t *ctx = get_ctx(sc);
    return s7_make_integer(sc, (s7_int)ctx->engine->timeout);
}

static s7_pointer prim_s7_set_timeout(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer val = s7_car(args);
    ctx->engine->timeout = (int)s7_integer(val);
    return val;
}

static s7_pointer prim_s7_delayed_call(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    s7_pointer thunk = s7_car(args);
    if (ctx->engine->has_delayed_call) {
        return s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-call"),
                        s7_list(sc, 1, s7_make_string(sc, "Already have a delayed callback pending.")));
    }
    if (!s7_is_procedure(thunk)) {
        return s7_wrong_type_arg_error(sc, "delayed-call", 1, thunk, "a procedure");
    }
    ctx->delayed_thunk = thunk;
    ctx->delayed_loc = s7_gc_protect(sc, thunk);
    ctx->delayed_rooted = true;
    ctx->engine->has_delayed_call = true;
    return s7_t(sc);
}

static s7_pointer prim_s7_undo_set_sensitive(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    ctx->engine->can_undo = s7_boolean(sc, s7_car(args));
    return s7_nil(sc);
}

static s7_pointer prim_s7_redo_set_sensitive(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    ctx->engine->can_redo = s7_boolean(sc, s7_car(args));
    return s7_nil(sc);
}

static s7_pointer prim_s7_dealable_set_sensitive(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    ctx->engine->can_deal = s7_boolean(sc, s7_car(args));
    return s7_nil(sc);
}

/* --- Protected execution & exception handling --- */

static s7_pointer s7_err_handler_fn(s7_scheme *sc, s7_pointer args) {
    bs_s7_ctx_t *ctx = get_ctx(sc);
    ctx->caught_error = true;

    s7_pointer tag = s7_is_pair(args) ? s7_car(args) : s7_nil(sc);
    s7_pointer info = s7_is_pair(args) ? s7_cdr(args) : s7_nil(sc);
    char *tag_s = s7_object_to_c_string(sc, tag);
    char *info_s = s7_object_to_c_string(sc, info);
    bs_engine_set_error(ctx->engine, "%s: %s",
                        tag_s ? tag_s : "error",
                        info_s ? info_s : "");
    free(tag_s);
    free(info_s);
    return s7_f(sc);
}

static void validate_loaded_lambdas(bs_s7_ctx_t *ctx) {
    s7_scheme *sc = ctx->sc;
    for (int i = 0; i <= LAST_MANDATORY_LAMBDA; ++i) {
        if (!ctx->lambda_rooted[i] || !s7_is_procedure(ctx->lambdas[i])) {
            s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-lambda"),
                     s7_list(sc, 2,
                             s7_make_string(sc, "Missing or non-procedure mandatory callback"),
                             s7_make_string(sc, k_lambda_names[i])));
        }
    }
    if (ctx->engine->features & BS_FEATURE_DROPPABLE) {
        if (!ctx->lambda_rooted[L_DROPPABLE] || !s7_is_procedure(ctx->lambdas[L_DROPPABLE])) {
            s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-lambda"),
                     s7_list(sc, 2,
                             s7_make_string(sc, "Missing or non-procedure droppable callback"),
                             s7_make_string(sc, "droppable")));
        }
    }
    if (ctx->engine->features & BS_FEATURE_DEALABLE) {
        if (!ctx->lambda_rooted[L_DEALABLE] || !s7_is_procedure(ctx->lambdas[L_DEALABLE])) {
            s7_error(sc, s7_make_symbol(sc, "aisleriot-invalid-lambda"),
                     s7_list(sc, 2,
                             s7_make_string(sc, "Missing or non-procedure dealable callback"),
                             s7_make_string(sc, "dealable")));
        }
    }
}

typedef struct {
    bs_option_t *opts;
    size_t count;
    size_t *entry_indices;
} s7_parsed_opts_t;

static bs_status_t parse_s7_options_list(s7_scheme *sc, s7_pointer options_list, s7_parsed_opts_t *out) {
    out->opts = NULL;
    out->count = 0;
    out->entry_indices = NULL;

    if (options_list == s7_f(sc) || s7_is_null(sc, options_list) || !s7_is_proper_list(sc, options_list)) {
        return BS_OK;
    }

    size_t len = (size_t)s7_list_length(sc, options_list);
    if (len == 0) {
        return BS_OK;
    }

    bs_option_t *opts = (bs_option_t *)calloc(len, sizeof(bs_option_t));
    size_t *indices = (size_t *)calloc(len, sizeof(size_t));
    if (!opts || !indices) {
        free(opts);
        free(indices);
        return BS_ERR_IO;
    }

    bs_option_type_t cur_type = BS_OPTION_CHECK;
    uint32_t cur_group = 0;
    uint32_t next_radio_group = 1;
    size_t count = 0;

    for (size_t i = 0; i < len; ++i) {
        s7_pointer entry = s7_list_ref(sc, options_list, (s7_int)i);
        if (s7_is_proper_list(sc, entry)) {
            if (count >= 31) {
                break;
            }
            s7_pointer entry_name = s7_list_ref(sc, entry, 0);
            if (!s7_is_string(entry_name)) {
                continue;
            }
            char *name_str = bs_strdup(s7_string(entry_name));
            if (!name_str) {
                bs_options_free(opts, count);
                free(indices);
                return BS_ERR_IO;
            }
            bool entry_set = s7_boolean(sc, s7_list_ref(sc, entry, 1));
            opts[count].display_name = name_str;
            opts[count].type = cur_type;
            opts[count].bit = 1u << (uint32_t)count;
            opts[count].group_id = (cur_type == BS_OPTION_RADIO) ? cur_group : 0u;
            opts[count].set = entry_set;
            indices[count] = i;
            count++;
        } else {
            if (cur_type == BS_OPTION_CHECK) {
                cur_type = BS_OPTION_RADIO;
                cur_group = next_radio_group++;
            } else {
                cur_type = BS_OPTION_CHECK;
                cur_group = 0;
            }
        }
    }

    if (count == 0) {
        free(opts);
        free(indices);
        return BS_OK;
    }

    out->opts = opts;
    out->count = count;
    out->entry_indices = indices;
    return BS_OK;
}

static s7_pointer s7_body_thunk_fn(s7_scheme *sc, s7_pointer unused) {
    (void)unused;
    bs_s7_ctx_t *ctx = get_ctx(sc);
    bs_s7_pending_t *p = &ctx->pending;

    switch (p->op) {
        case S7_OP_LOAD_GAME: {
            char *api_path = bs_path_join_scm(ctx->engine->games_dir, "api");
            if (!api_path) {
                s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                         s7_list(sc, 1, s7_make_string(sc, "Out of memory locating api.scm")));
            }
            size_t api_len = 0;
            char *api_raw = bs_read_text_file(api_path, &api_len);
            free(api_path);
            if (!api_raw) {
                s7_error(sc, s7_make_symbol(sc, "aisleriot-io"),
                         s7_list(sc, 1, s7_make_string(sc, "Cannot read api.scm")));
            }
            char *api_norm = bs_scm_normalize_brackets(api_raw, api_len);
            free(api_raw);
            if (!api_norm) {
                s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                         s7_list(sc, 1, s7_make_string(sc, "Out of memory normalizing api.scm")));
            }
            track_load_buf(ctx, api_norm);
            s7_load_c_string_with_environment(sc, api_norm, (s7_int)api_len, ctx->game_env);

            size_t game_len = 0;
            char *game_raw = bs_read_text_file(p->game_path, &game_len);
            if (!game_raw) {
                s7_error(sc, s7_make_symbol(sc, "aisleriot-io"),
                         s7_list(sc, 1, s7_make_string(sc, "Cannot read game script")));
            }
            char *game_norm = bs_scm_normalize_brackets(game_raw, game_len);
            free(game_raw);
            if (!game_norm) {
                s7_error(sc, s7_make_symbol(sc, "aisleriot-oom"),
                         s7_list(sc, 1, s7_make_string(sc, "Out of memory normalizing game script")));
            }
            track_load_buf(ctx, game_norm);
            s7_load_c_string_with_environment(sc, game_norm, (s7_int)game_len, ctx->game_env);

            validate_loaded_lambdas(ctx);
            p->result = s7_t(sc);
            return p->result;
        }
        case S7_OP_CALL_PROC: {
            p->result = s7_call(sc, p->proc, p->args);
            return p->result;
        }
        case S7_OP_CALL_NAME: {
            s7_pointer sym = s7_make_symbol(sc, p->name);
            s7_pointer proc = s7_let_ref(sc, ctx->game_env, sym);
            if (!proc || proc == s7_undefined(sc) || !s7_is_procedure(proc)) {
                s7_error(sc, s7_make_symbol(sc, "unbound-variable"),
                         s7_list(sc, 2, s7_make_string(sc, "Unbound Scheme procedure"),
                                 s7_make_string(sc, p->name)));
            }
            p->result = s7_call(sc, proc, p->args);
            return p->result;
        }
        case S7_OP_CLEAR_FUTURE: {
            s7_pointer sym = s7_make_symbol(sc, "FUTURE");
            s7_let_set(sc, ctx->game_env, sym, s7_nil(sc));
            p->result = s7_nil(sc);
            return p->result;
        }
        case S7_OP_CHANGE_OPTIONS: {
            s7_pointer options_list = s7_call(sc, ctx->lambdas[L_GET_OPTIONS], s7_nil(sc));
            if (options_list == s7_f(sc) || s7_is_null(sc, options_list) || !s7_is_proper_list(sc, options_list)) {
                p->opt_new_value = 0;
                p->opt_status = BS_OK;
                return s7_t(sc);
            }
            s7_int ol_loc = s7_gc_protect(sc, options_list);

            s7_parsed_opts_t parsed = {0};
            bs_status_t st = parse_s7_options_list(sc, options_list, &parsed);
            if (st != BS_OK) {
                s7_gc_unprotect_at(sc, ol_loc);
                p->opt_status = st;
                return s7_f(sc);
            }
            if (parsed.count == 0) {
                s7_gc_unprotect_at(sc, ol_loc);
                p->opt_new_value = 0;
                p->opt_status = BS_OK;
                return s7_t(sc);
            }

            bool *new_states = (bool *)calloc(parsed.count, sizeof(bool));
            if (!new_states) {
                bs_options_free(parsed.opts, parsed.count);
                free(parsed.entry_indices);
                s7_gc_unprotect_at(sc, ol_loc);
                p->opt_status = BS_ERR_IO;
                return s7_f(sc);
            }

            uint32_t new_val = 0;
            bool valid = bs_options_compute_change(parsed.opts, parsed.count,
                                                   p->opt_mask, p->opt_value,
                                                   new_states, &new_val);
            if (!valid) {
                free(new_states);
                bs_options_free(parsed.opts, parsed.count);
                free(parsed.entry_indices);
                s7_gc_unprotect_at(sc, ol_loc);
                bs_engine_set_error(ctx->engine, "Multiple bits set in the same radio option group");
                p->opt_status = BS_ERR_INVALID_ARG;
                return s7_f(sc);
            }

            for (size_t i = 0; i < parsed.count; ++i) {
                s7_pointer entry = s7_list_ref(sc, options_list, (s7_int)parsed.entry_indices[i]);
                s7_list_set(sc, entry, 1, s7_make_boolean(sc, new_states[i]));
            }

            free(new_states);
            bs_options_free(parsed.opts, parsed.count);
            free(parsed.entry_indices);

            s7_pointer apply_args = s7_list(sc, 1, options_list);
            s7_gc_unprotect_at(sc, ol_loc);

            s7_call(sc, ctx->lambdas[L_APPLY_OPTIONS], apply_args);
            p->opt_new_value = new_val;
            p->opt_status = BS_OK;
            return s7_t(sc);
        }
        default:
            return s7_nil(sc);
    }
}

static bs_status_t s7_run_protected(bs_engine_t *engine, bs_s7_pending_t *req, s7_pointer *out_rv) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    engine->scheme_entry_count++;

    bs_s7_pending_t saved_pending = ctx->pending;
    bool saved_caught = ctx->caught_error;

    ctx->pending = *req;
    ctx->caught_error = false;

    s7_pointer args_guard = req->args;
    s7_int args_loc = -1;
    if (args_guard && !s7_is_null(ctx->sc, args_guard)) {
        args_loc = s7_gc_protect(ctx->sc, args_guard);
    }

    s7_pointer prev_curlet = s7_curlet(ctx->sc);
    if (ctx->has_game_env) {
        s7_set_curlet(ctx->sc, ctx->game_env);
    }

    s7_pointer rv = s7_call_with_catch(ctx->sc, s7_t(ctx->sc), ctx->body_thunk, ctx->err_handler);

    s7_set_curlet(ctx->sc, prev_curlet);
    if (args_loc >= 0) {
        s7_gc_unprotect_at(ctx->sc, args_loc);
    }
    free_load_bufs(ctx);

    bool err = ctx->caught_error;
    *req = ctx->pending;
    ctx->pending = saved_pending;
    ctx->caught_error = saved_caught;

    if (err) {
        return BS_ERR_SCHEME;
    }
    if (out_rv) {
        *out_rv = rv;
    }
    return BS_OK;
}

/* --- Backend vtable methods --- */

static bs_status_t s7_load_game(bs_engine_t *engine, const char *game_path, const char *game_id) {
    (void)game_id;
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;

    unroot_all_lambdas(ctx);
    s7_cancel_delayed_call(engine);
    if (ctx->has_game_env) {
        s7_gc_unprotect_at(sc, ctx->game_env_loc);
        ctx->game_env = s7_undefined(sc);
        ctx->game_env_loc = -1;
        ctx->has_game_env = false;
    }

    ctx->game_env = s7_sublet(sc, s7_rootlet(sc), s7_nil(sc));
    ctx->game_env_loc = s7_gc_protect(sc, ctx->game_env);
    ctx->has_game_env = true;

    /* Match Guile/R5RS: (set! var val) returns #<unspecified> (truthy in Scheme), not val;
       match compiled Guile: letrec evaluates bindings sequentially (letrec*).
       Defined in game_env sublet so s7 GC marks them safely across collections. */
    s7_eval_c_string_with_environment(
        sc,
        "(begin "
        "  (define-macro (set! var val) `(begin (#_set! ,var ,val) (if #f #f)))"
        "  (define-macro (letrec bindings . body) `(letrec* ,bindings ,@body)))",
        ctx->game_env);

    bs_s7_pending_t req = {0};
    req.op = S7_OP_LOAD_GAME;
    req.game_path = game_path;
    req.args = s7_nil(sc);

    bs_status_t st = s7_run_protected(engine, &req, NULL);
    if (st != BS_OK) {
        unroot_all_lambdas(ctx);
        return st;
    }
    return BS_OK;
}

static bs_status_t s7_clear_future(bs_engine_t *engine) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    bs_s7_pending_t req = {0};
    req.op = S7_OP_CLEAR_FUTURE;
    req.args = s7_nil(ctx->sc);
    return s7_run_protected(engine, &req, NULL);
}

static bs_status_t s7_call_proc(bs_engine_t *engine, s7_pointer proc, s7_pointer args, s7_pointer *out_rv) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    bs_s7_pending_t req = {0};
    req.op = S7_OP_CALL_PROC;
    req.proc = proc;
    req.args = args ? args : s7_nil(ctx->sc);
    return s7_run_protected(engine, &req, out_rv);
}

static bs_status_t s7_call_by_name(bs_engine_t *engine, const char *name, s7_pointer args, s7_pointer *out_rv) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    bs_s7_pending_t req = {0};
    req.op = S7_OP_CALL_NAME;
    req.name = name;
    req.args = args ? args : s7_nil(ctx->sc);
    return s7_run_protected(engine, &req, out_rv);
}

static bs_status_t s7_call_new_game(bs_engine_t *engine, double *out_w, double *out_h) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer rv = s7_nil(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[L_NEW_GAME], s7_nil(sc), &rv);
    if (st != BS_OK) {
        return st;
    }
    if (!s7_is_pair(rv) || !s7_is_pair(s7_cdr(rv)) ||
        !s7_is_real(s7_car(rv)) || !s7_is_real(s7_cadr(rv))) {
        bs_engine_set_error(engine, "new-game did not return (width height)");
        return BS_ERR_SCHEME;
    }
    *out_w = s7_number_to_real(sc, s7_car(rv));
    *out_h = s7_number_to_real(sc, s7_cadr(rv));
    return BS_OK;
}

static bs_status_t s7_call_start_game(bs_engine_t *engine) {
    return s7_call_by_name(engine, "start-game", NULL, NULL);
}

static bs_status_t s7_call_bool0(bs_engine_t *engine, int lambda_idx, bool *out_bool) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer rv = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[lambda_idx], s7_nil(sc), &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = s7_boolean(sc, rv);
    return BS_OK;
}

static bs_status_t s7_call_game_over(bs_engine_t *engine, bool *out_bool) {
    return s7_call_bool0(engine, L_GAME_OVER, out_bool);
}

static bs_status_t s7_call_winning_game(bs_engine_t *engine, bool *out_bool) {
    return s7_call_bool0(engine, L_WINNING_GAME, out_bool);
}

static bs_status_t s7_call_dealable(bs_engine_t *engine, bool *out_bool) {
    return s7_call_bool0(engine, L_DEALABLE, out_bool);
}

static bs_status_t s7_call_button_pressed(bs_engine_t *engine, int slot_id, const bs_card_t *cards, size_t n_cards, bool *out_bool) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer deck = c2scm_deck(sc, cards, n_cards);
    s7_int deck_loc = s7_gc_protect(sc, deck);
    s7_pointer args = s7_list(sc, 2, s7_make_integer(sc, slot_id), deck);
    s7_gc_unprotect_at(sc, deck_loc);

    s7_pointer rv = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[L_BUTTON_PRESSED], args, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = s7_boolean(sc, rv);
    return BS_OK;
}

static bs_status_t s7_call_3_cards(bs_engine_t *engine, int lambda_idx, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer deck = c2scm_deck(sc, cards, n_cards);
    s7_int deck_loc = s7_gc_protect(sc, deck);
    s7_pointer args = s7_list(sc, 3,
                              s7_make_integer(sc, src_id),
                              deck,
                              s7_make_integer(sc, dst_id));
    s7_gc_unprotect_at(sc, deck_loc);

    s7_pointer rv = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[lambda_idx], args, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = s7_boolean(sc, rv);
    return BS_OK;
}

static bs_status_t s7_call_droppable(bs_engine_t *engine, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool) {
    return s7_call_3_cards(engine, L_DROPPABLE, src_id, cards, n_cards, dst_id, out_bool);
}

static bs_status_t s7_call_button_released(bs_engine_t *engine, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool) {
    return s7_call_3_cards(engine, L_BUTTON_RELEASED, src_id, cards, n_cards, dst_id, out_bool);
}

static bs_status_t s7_call_button_clicked(bs_engine_t *engine, int slot_id, bool *out_bool) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer args = s7_list(sc, 1, s7_make_integer(sc, slot_id));
    s7_pointer rv = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[L_BUTTON_CLICKED], args, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = s7_boolean(sc, rv);
    return BS_OK;
}

static bs_status_t s7_call_button_double_clicked(bs_engine_t *engine, int slot_id, bool *out_bool) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer args = s7_list(sc, 1, s7_make_integer(sc, slot_id));
    s7_pointer rv = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[L_BUTTON_DOUBLE_CLICKED], args, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = s7_boolean(sc, rv);
    return BS_OK;
}

static bs_status_t s7_call_do_deal_next_cards(bs_engine_t *engine) {
    return s7_call_by_name(engine, "do-deal-next-cards", NULL, NULL);
}

static bs_status_t s7_call_record_move(bs_engine_t *engine, int slot_id, const bs_card_t *cards, size_t n_cards) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer deck = c2scm_deck(sc, cards, n_cards);
    s7_int deck_loc = s7_gc_protect(sc, deck);
    s7_pointer args = s7_list(sc, 2, s7_make_integer(sc, slot_id), deck);
    s7_gc_unprotect_at(sc, deck_loc);
    return s7_call_by_name(engine, "record-move", args, NULL);
}

static bs_status_t s7_call_end_move(bs_engine_t *engine) {
    return s7_call_by_name(engine, "end-move", NULL, NULL);
}

static bs_status_t s7_call_discard_move(bs_engine_t *engine) {
    return s7_call_by_name(engine, "discard-move", NULL, NULL);
}

static bs_status_t s7_call_undo(bs_engine_t *engine) {
    return s7_call_by_name(engine, "undo", NULL, NULL);
}

static bs_status_t s7_call_redo(bs_engine_t *engine) {
    return s7_call_by_name(engine, "redo", NULL, NULL);
}

static bs_status_t s7_call_run_delayed_call(bs_engine_t *engine) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    if (!ctx->delayed_rooted || !engine->has_delayed_call) {
        return BS_UNAVAILABLE;
    }
    s7_pointer thunk = ctx->delayed_thunk;
    s7_int loc = ctx->delayed_loc;
    ctx->delayed_thunk = s7_undefined(sc);
    ctx->delayed_loc = -1;
    ctx->delayed_rooted = false;
    engine->has_delayed_call = false;

    /* Keep thunk protected during call, unprotect immediately after */
    s7_int exec_loc = s7_gc_protect(sc, thunk);
    s7_gc_unprotect_at(sc, loc);

    bs_status_t st = s7_call_proc(engine, thunk, s7_nil(sc), NULL);
    s7_gc_unprotect_at(sc, exec_loc);

    if (st != BS_OK) {
        s7_cancel_delayed_call(engine);
    }
    return st;
}

static bs_status_t s7_call_get_hint(bs_engine_t *engine, char **out_hint) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer hint = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[L_HINT], s7_nil(sc), &hint);
    if (st != BS_OK) {
        return st;
    }
    if (hint == s7_f(sc)) {
        *out_hint = NULL;
        return BS_UNAVAILABLE;
    }
    if (!s7_is_pair(hint) || !s7_is_integer(s7_car(hint))) {
        bs_engine_set_error(engine, "Invalid hint return value");
        return BS_ERR_SCHEME;
    }
    int kind = (int)s7_integer(s7_car(hint));
    if (kind == 0 && s7_is_pair(s7_cdr(hint)) && s7_is_string(s7_cadr(hint))) {
        return bs_prim_format_hint(0, s7_string(s7_cadr(hint)), NULL, out_hint) ? BS_OK : BS_ERR_IO;
    }
    if ((kind == 1 || kind == 2) &&
        s7_is_pair(s7_cdr(hint)) && s7_is_pair(s7_cddr(hint)) &&
        s7_is_string(s7_cadr(hint)) && s7_is_string(s7_caddr(hint))) {
        return bs_prim_format_hint(kind, s7_string(s7_cadr(hint)), s7_string(s7_caddr(hint)), out_hint) ? BS_OK : BS_ERR_IO;
    }
    return bs_prim_format_hint(kind, NULL, NULL, out_hint) ? BS_OK : BS_ERR_IO;
}

static bs_status_t s7_call_get_options(bs_engine_t *engine, bs_option_t **out_opts, size_t *out_count) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    s7_scheme *sc = ctx->sc;
    s7_pointer options_list = s7_f(sc);
    bs_status_t st = s7_call_proc(engine, ctx->lambdas[L_GET_OPTIONS], s7_nil(sc), &options_list);
    if (st != BS_OK) {
        return st;
    }
    s7_int ol_loc = s7_gc_protect(sc, options_list);
    s7_parsed_opts_t parsed = {0};
    st = parse_s7_options_list(sc, options_list, &parsed);
    s7_gc_unprotect_at(sc, ol_loc);
    free(parsed.entry_indices);
    if (st != BS_OK) {
        return st;
    }
    *out_opts = parsed.opts;
    *out_count = parsed.count;
    return BS_OK;
}

static bs_status_t s7_call_change_options(bs_engine_t *engine, uint32_t mask, uint32_t value, uint32_t *out_new_value) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)engine->backend_ctx;
    bs_s7_pending_t req = {0};
    req.op = S7_OP_CHANGE_OPTIONS;
    req.opt_mask = mask;
    req.opt_value = value;
    req.args = s7_nil(ctx->sc);
    bs_status_t st = s7_run_protected(engine, &req, NULL);
    if (st != BS_OK) {
        return st;
    }
    if (req.opt_status != BS_OK) {
        return req.opt_status;
    }
    *out_new_value = req.opt_new_value;
    return BS_OK;
}

static void s7_backend_destroy(void *backend_ctx) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)backend_ctx;
    if (!ctx) {
        return;
    }
    free_load_bufs(ctx);
    if (ctx->sc) {
        s7_free(ctx->sc);
    }
    free(ctx);
}

static const bs_backend_vtable_t k_s7_vtable = {
    .destroy = s7_backend_destroy,
    .load_game = s7_load_game,
    .clear_future = s7_clear_future,
    .call_new_game = s7_call_new_game,
    .call_start_game = s7_call_start_game,
    .call_game_over = s7_call_game_over,
    .call_winning_game = s7_call_winning_game,
    .call_dealable = s7_call_dealable,
    .call_button_pressed = s7_call_button_pressed,
    .call_droppable = s7_call_droppable,
    .call_button_released = s7_call_button_released,
    .call_button_clicked = s7_call_button_clicked,
    .call_button_double_clicked = s7_call_button_double_clicked,
    .call_do_deal_next_cards = s7_call_do_deal_next_cards,
    .call_record_move = s7_call_record_move,
    .call_end_move = s7_call_end_move,
    .call_discard_move = s7_call_discard_move,
    .call_undo = s7_call_undo,
    .call_redo = s7_call_redo,
    .call_run_delayed_call = s7_call_run_delayed_call,
    .cancel_delayed_call = s7_cancel_delayed_call,
    .call_get_hint = s7_call_get_hint,
    .call_get_options = s7_call_get_options,
    .call_change_options = s7_call_change_options
};

static char *load_shim_source(const char *games_dir, size_t *out_len) {
#if defined(BS_FORCE_EMBEDDED_SHIM) && BS_FORCE_EMBEDDED_SHIM
    (void)games_dir;
#if defined(BS_HAVE_EMBEDDED_SHIM) && BS_HAVE_EMBEDDED_SHIM
    *out_len = strlen(BS_EMBEDDED_SHIM_SRC);
    return bs_strdup(BS_EMBEDDED_SHIM_SRC);
#else
#error "BS_FORCE_EMBEDDED_SHIM requires BS_HAVE_EMBEDDED_SHIM"
#endif
#else
    const char *candidates[4] = {
#ifdef BS_SHIM_PATH
        BS_SHIM_PATH,
#else
        "src/scheme/s7_guile_shim.scm",
#endif
        "src/scheme/s7_guile_shim.scm",
        "../src/scheme/s7_guile_shim.scm",
        NULL
    };
    for (int i = 0; candidates[i] != NULL; ++i) {
        char *txt = bs_read_text_file(candidates[i], out_len);
        if (txt) {
            return txt;
        }
    }
    if (games_dir) {
        size_t glen = strlen(games_dir);
        const char *rel = "/../../src/scheme/s7_guile_shim.scm";
        char *p = (char *)malloc(glen + strlen(rel) + 1);
        if (p) {
            snprintf(p, glen + strlen(rel) + 1, "%s%s", games_dir, rel);
            char *txt = bs_read_text_file(p, out_len);
            free(p);
            if (txt) {
                return txt;
            }
        }
    }
#ifdef BS_HAVE_EMBEDDED_SHIM
    *out_len = strlen(BS_EMBEDDED_SHIM_SRC);
    return bs_strdup(BS_EMBEDDED_SHIM_SRC);
#else
    return NULL;
#endif
#endif
}

bool bs_backend_s7_init(bs_engine_t *engine, char *err_buf, size_t err_cap) {
    bs_s7_ctx_t *ctx = (bs_s7_ctx_t *)calloc(1, sizeof(bs_s7_ctx_t));
    if (!ctx) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Out of memory allocating s7 backend context");
        }
        return false;
    }

    s7_scheme *sc = s7_init();
    if (!sc) {
        free(ctx);
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "s7_init() failed");
        }
        return false;
    }

    ctx->engine = engine;
    ctx->sc = sc;
    ctx->game_env = s7_undefined(sc);
    ctx->game_env_loc = -1;
    ctx->delayed_thunk = s7_undefined(sc);
    ctx->delayed_loc = -1;
    for (int i = 0; i < N_LAMBDAS; ++i) {
        ctx->lambdas[i] = s7_undefined(sc);
        ctx->lambda_locs[i] = -1;
    }

    ctx->ctx_sym = s7_define_constant_with_environment(
        sc, s7_rootlet(sc), "*bs-s7-ctx*", s7_make_c_pointer(sc, ctx));
    ctx->ctx_sym_loc = s7_gc_protect(sc, ctx->ctx_sym);

    ctx->err_handler = s7_make_function(sc, "bs-err-handler", s7_err_handler_fn, 0, 0, true, NULL);
    ctx->err_handler_loc = s7_gc_protect(sc, ctx->err_handler);

    ctx->body_thunk = s7_make_function(sc, "bs-body-thunk", s7_body_thunk_fn, 0, 0, false, NULL);
    ctx->body_thunk_loc = s7_gc_protect(sc, ctx->body_thunk);

    /* Register environment helpers + 20 (aisleriot interface) primitives */
    s7_define_function(sc, "current-module", prim_s7_current_module, 0, 0, false, NULL);
    s7_define_function(sc, "primitive-load-path", prim_s7_primitive_load_path, 1, 0, false, NULL);

    s7_define_function(sc, "set-feature-word!", prim_s7_set_feature_word, 1, 0, false, NULL);
    s7_define_function(sc, "get-feature-word", prim_s7_get_feature_word, 0, 0, false, NULL);
    s7_define_function(sc, "set-statusbar-message-c", prim_s7_set_statusbar_message, 1, 0, false, NULL);
    s7_define_function(sc, "reset-surface", prim_s7_reset_surface, 0, 0, false, NULL);
    s7_define_function(sc, "add-slot", prim_s7_add_slot, 1, 0, false, NULL);
    s7_define_function(sc, "get-slot", prim_s7_get_slot, 1, 0, false, NULL);
    s7_define_function(sc, "set-cards-c!", prim_s7_set_cards, 2, 0, false, NULL);
    s7_define_function(sc, "set-slot-x-expansion!", prim_s7_set_slot_x_expansion, 2, 0, false, NULL);
    s7_define_function(sc, "set-slot-y-expansion!", prim_s7_set_slot_y_expansion, 2, 0, false, NULL);
    s7_define_function(sc, "set-lambda", prim_s7_set_lambda, 8, 0, true, NULL);
    s7_define_function(sc, "set-lambda!", prim_s7_set_lambda_x, 2, 0, false, NULL);
    s7_define_function(sc, "aisleriot-random", prim_s7_aisleriot_random, 1, 0, false, NULL);
    s7_define_function(sc, "click-to-move?", prim_s7_click_to_move_p, 0, 0, false, NULL);
    s7_define_function(sc, "update-score", prim_s7_update_score, 1, 0, false, NULL);
    s7_define_function(sc, "get-timeout", prim_s7_get_timeout, 0, 0, false, NULL);
    s7_define_function(sc, "set-timeout!", prim_s7_set_timeout, 1, 0, false, NULL);
    s7_define_function(sc, "delayed-call", prim_s7_delayed_call, 1, 0, false, NULL);
    s7_define_function(sc, "undo-set-sensitive", prim_s7_undo_set_sensitive, 1, 0, false, NULL);
    s7_define_function(sc, "redo-set-sensitive", prim_s7_redo_set_sensitive, 1, 0, false, NULL);
    s7_define_function(sc, "dealable-set-sensitive", prim_s7_dealable_set_sensitive, 1, 0, false, NULL);

    /* Load Guile compatibility shim into rootlet */
    size_t shim_len = 0;
    char *shim_src = load_shim_source(engine->games_dir, &shim_len);
    if (!shim_src) {
        s7_free(sc);
        free(ctx);
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Cannot locate src/scheme/s7_guile_shim.scm");
        }
        return false;
    }

    engine->backend_ctx = ctx;
    engine->vtable = &k_s7_vtable;

    s7_load_c_string_with_environment(sc, shim_src, (s7_int)shim_len, s7_rootlet(sc));
    free(shim_src);

    return true;
}
