#include "bs_engine_internal.h"
#include <stdio.h>

#ifndef BS_ENABLE_GUILE
#define BS_ENABLE_GUILE 1
#endif

#if !BS_ENABLE_GUILE

bool bs_backend_guile_init(bs_engine_t *engine, char *err_buf, size_t err_cap) {
    (void)engine;
    if (err_buf && err_cap > 0) {
        snprintf(err_buf, err_cap, "Guile backend is disabled in this build");
    }
    return false;
}

#else

#include <libguile.h>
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

typedef struct {
    bs_engine_t *engine;
    SCM game_mod;
    bool has_game_mod;
    SCM lambdas[N_LAMBDAS];
    bool lambda_rooted[N_LAMBDAS];
    SCM delayed_thunk;
    bool delayed_rooted;
} bs_guile_ctx_t;

static bs_engine_t *g_active_engine = NULL;
static bool g_guile_global_inited = false;

static bs_guile_ctx_t *active_ctx(void) {
    return g_active_engine ? (bs_guile_ctx_t *)g_active_engine->backend_ctx : NULL;
}

static void unroot_lambda(bs_guile_ctx_t *ctx, int idx) {
    if (ctx->lambda_rooted[idx]) {
        scm_gc_unprotect_object(ctx->lambdas[idx]);
        ctx->lambdas[idx] = SCM_UNDEFINED;
        ctx->lambda_rooted[idx] = false;
    }
}

static void set_lambda_rooted(bs_guile_ctx_t *ctx, int idx, SCM proc) {
    unroot_lambda(ctx, idx);
    ctx->lambdas[idx] = proc;
    if (!SCM_UNBNDP(proc)) {
        scm_gc_protect_object(proc);
        ctx->lambda_rooted[idx] = true;
    }
}

static void unroot_all_lambdas(bs_guile_ctx_t *ctx) {
    for (int i = 0; i < N_LAMBDAS; ++i) {
        unroot_lambda(ctx, i);
    }
}

static void guile_cancel_delayed_call(bs_engine_t *engine) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    if (ctx && ctx->delayed_rooted) {
        scm_gc_unprotect_object(ctx->delayed_thunk);
        ctx->delayed_thunk = SCM_UNDEFINED;
        ctx->delayed_rooted = false;
    }
    engine->has_delayed_call = false;
}

/* --- Card & deck conversion (C bottom-to-top <-> Scheme top-to-bottom) --- */

static SCM c2scm_card(bs_card_t c) {
    return scm_list_3(scm_from_uint(bs_card_rank(c)),
                      scm_from_uint(bs_card_suit(c)),
                      SCM_BOOL(bs_card_face_up(c)));
}

static bs_card_t scm2c_card(SCM card_data) {
    if (!scm_is_pair(card_data) || !scm_is_pair(SCM_CDR(card_data)) || !scm_is_pair(SCM_CDDR(card_data))) {
        scm_throw(scm_from_utf8_symbol("aisleriot-invalid-card"),
                  scm_list_1(scm_from_utf8_string("Invalid card representation")));
    }
    uint8_t rank = (uint8_t)scm_to_uint8(SCM_CAR(card_data));
    uint8_t suit = (uint8_t)scm_to_uint8(SCM_CADR(card_data));
    bool face_up = scm_is_true(SCM_CADDR(card_data));
    return bs_card_make(rank, suit, face_up);
}

static SCM c2scm_deck(const bs_card_t *cards, size_t n_cards) {
    SCM list = SCM_EOL;
    for (size_t i = 0; i < n_cards; ++i) {
        list = scm_cons(c2scm_card(cards[i]), list);
    }
    return list;
}

static bs_card_t *scm2c_deck(SCM cards_list, size_t *out_n) {
    *out_n = 0;
    if (SCM_NULLP(cards_list)) {
        return NULL;
    }
    if (scm_is_false(scm_list_p(cards_list))) {
        scm_throw(scm_from_utf8_symbol("aisleriot-invalid-cards"),
                  scm_list_1(scm_from_utf8_string("Expected proper list of cards")));
    }
    size_t n = (size_t)scm_to_size_t(scm_length(cards_list));
    if (n == 0) {
        return NULL;
    }
    bs_card_t *buf = (bs_card_t *)malloc(n * sizeof(bs_card_t));
    if (!buf) {
        scm_throw(scm_from_utf8_symbol("aisleriot-oom"),
                  scm_list_1(scm_from_utf8_string("Out of memory converting deck")));
    }
    size_t idx = n;
    for (SCM p = cards_list; !SCM_NULLP(p); p = SCM_CDR(p)) {
        buf[--idx] = scm2c_card(SCM_CAR(p));
    }
    *out_n = n;
    return buf;
}

/* --- 20 (aisleriot interface) primitives --- */

static SCM prim_set_feature_word(SCM features) {
    bs_prim_set_feature_word(g_active_engine, scm_to_uint32(features));
    return SCM_EOL;
}

static SCM prim_get_feature_word(void) {
    return scm_from_uint32(bs_prim_get_feature_word(g_active_engine));
}

static SCM prim_set_statusbar_message(SCM message) {
    if (!scm_is_string(message)) {
        return SCM_EOL;
    }
    char *str = scm_to_utf8_string(message);
    if (str) {
        bs_prim_set_statusbar(g_active_engine, str);
        free(str);
    }
    return SCM_EOL;
}

static SCM prim_reset_surface(void) {
    bs_prim_reset_surface(g_active_engine);
    return SCM_EOL;
}

static bool scm_eq_sym(SCM obj, const char *name) {
    return scm_is_symbol(obj) && scm_is_eq(obj, scm_from_utf8_symbol(name));
}

static SCM prim_add_slot(SCM slot_data) {
    if (g_active_engine->state > BS_STATE_BEGIN) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-call"),
                         scm_list_1(scm_from_utf8_string("Cannot add a new slot after the game has started.")));
    }
    int id = scm_to_int(SCM_CAR(slot_data));
    SCM cards_scm = SCM_CADR(slot_data);
    SCM placement = SCM_CADDR(slot_data);
    SCM mode_sym = SCM_CAR(placement);
    SCM coords = SCM_CADR(placement);

    bs_expansion_mode_t exp_mode = BS_EXPAND_NONE;
    int exp_depth = 0;
    if (scm_eq_sym(mode_sym, "expanded")) {
        exp_mode = BS_EXPAND_DOWN;
    } else if (scm_eq_sym(mode_sym, "expanded-right")) {
        exp_mode = BS_EXPAND_RIGHT;
    } else if (scm_eq_sym(mode_sym, "partially-expanded")) {
        exp_mode = BS_EXPAND_PARTIAL_DOWN;
        exp_depth = scm_to_int(SCM_CADDR(placement));
    } else if (scm_eq_sym(mode_sym, "partially-expanded-right")) {
        exp_mode = BS_EXPAND_PARTIAL_RIGHT;
        exp_depth = scm_to_int(SCM_CADDR(placement));
    }

    double x = scm_to_double(SCM_CAR(coords));
    double y = scm_to_double(SCM_CADR(coords));

    bs_slot_type_t slot_type = BS_SLOT_UNKNOWN;
    SCM tail = SCM_CDDDR(slot_data);
    if (!SCM_NULLP(tail)) {
        SCM ts = SCM_CAR(tail);
        if (scm_eq_sym(ts, "chooser")) slot_type = BS_SLOT_CHOOSER;
        else if (scm_eq_sym(ts, "foundation")) slot_type = BS_SLOT_FOUNDATION;
        else if (scm_eq_sym(ts, "reserve")) slot_type = BS_SLOT_RESERVE;
        else if (scm_eq_sym(ts, "stock")) slot_type = BS_SLOT_STOCK;
        else if (scm_eq_sym(ts, "tableau")) slot_type = BS_SLOT_TABLEAU;
        else if (scm_eq_sym(ts, "waste")) slot_type = BS_SLOT_WASTE;
    }

    size_t n_cards = 0;
    bs_card_t *cards = scm2c_deck(cards_scm, &n_cards);
    bool ok = bs_prim_add_slot(g_active_engine, id, slot_type, exp_mode, exp_depth, x, y, cards, n_cards);
    free(cards);
    if (!ok) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-call"),
                         scm_list_1(scm_from_utf8_string("Failed to add slot")));
    }
    return SCM_EOL;
}

static SCM prim_get_slot(SCM scm_slot_id) {
    int id = scm_to_int(scm_slot_id);
    bs_slot_internal_t *slot = bs_prim_find_slot(g_active_engine, id);
    if (!slot) {
        return SCM_EOL;
    }
    return scm_list_2(scm_slot_id, c2scm_deck(slot->cards_buf, slot->pub.card_count));
}

static SCM prim_set_cards(SCM scm_slot_id, SCM new_cards) {
    int id = scm_to_int(scm_slot_id);
    bs_slot_internal_t *slot = bs_prim_find_slot(g_active_engine, id);
    if (!slot) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-slot"),
                         scm_list_1(scm_from_utf8_string("Unknown slot id in set-cards-c!")));
    }
    size_t n_cards = 0;
    bs_card_t *cards = scm2c_deck(new_cards, &n_cards);
    bool ok = bs_prim_set_cards(slot, cards, n_cards);
    free(cards);
    if (!ok) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-oom"),
                         scm_list_1(scm_from_utf8_string("Out of memory in set-cards-c!")));
    }
    return SCM_BOOL_T;
}

static SCM prim_set_slot_x_expansion(SCM scm_slot_id, SCM val) {
    if (!bs_prim_set_x_expansion(g_active_engine, scm_to_int(scm_slot_id), scm_to_double(val))) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-call"),
                         scm_list_1(scm_from_utf8_string("Invalid slot x-expansion")));
    }
    return SCM_EOL;
}

static SCM prim_set_slot_y_expansion(SCM scm_slot_id, SCM val) {
    if (!bs_prim_set_y_expansion(g_active_engine, scm_to_int(scm_slot_id), scm_to_double(val))) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-call"),
                         scm_list_1(scm_from_utf8_string("Invalid slot y-expansion")));
    }
    return SCM_EOL;
}

static SCM pop_rest_arg(SCM *rest, const char *name) {
    if (!scm_is_pair(*rest)) {
        scm_throw(scm_from_utf8_symbol("aisleriot-invalid-lambda"),
                  scm_list_2(scm_from_utf8_string("Missing lambda argument in set-lambda"),
                             scm_from_utf8_string(name)));
    }
    SCM val = SCM_CAR(*rest);
    *rest = SCM_CDR(*rest);
    return val;
}

static SCM prim_set_lambda(SCM start_game_lambda, SCM pressed_lambda, SCM released_lambda,
                           SCM clicked_lambda, SCM dbl_clicked_lambda, SCM game_over_lambda,
                           SCM winning_game_lambda, SCM hint_lambda, SCM rest) {
    bs_guile_ctx_t *ctx = active_ctx();
    set_lambda_rooted(ctx, L_NEW_GAME, start_game_lambda);
    set_lambda_rooted(ctx, L_BUTTON_PRESSED, pressed_lambda);
    set_lambda_rooted(ctx, L_BUTTON_RELEASED, released_lambda);
    set_lambda_rooted(ctx, L_BUTTON_CLICKED, clicked_lambda);
    set_lambda_rooted(ctx, L_BUTTON_DOUBLE_CLICKED, dbl_clicked_lambda);
    set_lambda_rooted(ctx, L_GAME_OVER, game_over_lambda);
    set_lambda_rooted(ctx, L_WINNING_GAME, winning_game_lambda);
    set_lambda_rooted(ctx, L_HINT, hint_lambda);

    set_lambda_rooted(ctx, L_GET_OPTIONS, pop_rest_arg(&rest, "get-options"));
    set_lambda_rooted(ctx, L_APPLY_OPTIONS, pop_rest_arg(&rest, "apply-options"));
    set_lambda_rooted(ctx, L_TIMEOUT, pop_rest_arg(&rest, "timeout"));

    if (g_active_engine->features & BS_FEATURE_DROPPABLE) {
        set_lambda_rooted(ctx, L_DROPPABLE, pop_rest_arg(&rest, "droppable"));
    } else {
        unroot_lambda(ctx, L_DROPPABLE);
    }

    if (g_active_engine->features & BS_FEATURE_DEALABLE) {
        set_lambda_rooted(ctx, L_DEALABLE, pop_rest_arg(&rest, "dealable"));
    } else {
        unroot_lambda(ctx, L_DEALABLE);
    }

    return SCM_EOL;
}

static SCM prim_set_lambda_x(SCM symbol, SCM lambda) {
    bs_guile_ctx_t *ctx = active_ctx();
    for (int i = 0; i < N_LAMBDAS; ++i) {
        if (scm_eq_sym(symbol, k_lambda_names[i])) {
            set_lambda_rooted(ctx, i, lambda);
            return SCM_EOL;
        }
    }
    return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-call"),
                     scm_list_1(scm_from_utf8_string("Unknown lambda name in set-lambda!")));
}

static SCM prim_aisleriot_random(SCM range) {
    if (!scm_is_integer(range) || scm_is_false(scm_exact_p(range))) {
        return scm_throw(scm_from_utf8_symbol("wrong-type-arg"),
                         scm_list_1(scm_from_utf8_string("aisleriot-random expects exact integer")));
    }
    if (scm_is_true(scm_less_p(range, scm_from_int(1))) ||
        scm_is_true(scm_gr_p(range, scm_from_uint32(UINT32_MAX)))) {
        return scm_throw(scm_from_utf8_symbol("out-of-range"),
                         scm_list_1(scm_from_utf8_string("aisleriot-random bound out of [1, UINT32_MAX]")));
    }
    uint32_t bound = scm_to_uint32(range);
    return scm_from_uint32(bs_prim_aisleriot_random(g_active_engine, bound));
}

static SCM prim_click_to_move_p(void) {
    return SCM_BOOL_F;
}

static SCM prim_update_score(SCM new_score) {
    char *s = scm_to_utf8_string(new_score);
    if (s) {
        bs_prim_update_score(g_active_engine, s);
        free(s);
    }
    return new_score;
}

static SCM prim_get_timeout(void) {
    return scm_from_int(g_active_engine->timeout);
}

static SCM prim_set_timeout(SCM val) {
    g_active_engine->timeout = scm_to_int(val);
    return val;
}

static SCM prim_delayed_call(SCM callback) {
    bs_guile_ctx_t *ctx = active_ctx();
    if (g_active_engine->has_delayed_call) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-invalid-call"),
                         scm_list_1(scm_from_utf8_string("Already have a delayed callback pending.")));
    }
    if (scm_is_false(scm_procedure_p(callback))) {
        return scm_throw(scm_from_utf8_symbol("wrong-type-arg"),
                         scm_list_1(scm_from_utf8_string("delayed-call requires a procedure")));
    }
    ctx->delayed_thunk = callback;
    scm_gc_protect_object(callback);
    ctx->delayed_rooted = true;
    g_active_engine->has_delayed_call = true;
    return SCM_BOOL_T;
}

static SCM prim_undo_set_sensitive(SCM flag) {
    g_active_engine->can_undo = scm_is_true(flag);
    return SCM_EOL;
}

static SCM prim_redo_set_sensitive(SCM flag) {
    g_active_engine->can_redo = scm_is_true(flag);
    return SCM_EOL;
}

static SCM prim_dealable_set_sensitive(SCM flag) {
    g_active_engine->can_deal = scm_is_true(flag);
    return SCM_EOL;
}

static SCM prim_bs_load_path(SCM name_scm) {
    char *name = scm_to_utf8_string(name_scm);
    if (!name) {
        return scm_throw(scm_from_utf8_symbol("wrong-type-arg"),
                         scm_list_1(scm_from_utf8_string("primitive-load-path expects string")));
    }
    char *path = bs_path_join_scm(g_active_engine->games_dir, name);
    free(name);
    if (!path) {
        return scm_throw(scm_from_utf8_symbol("aisleriot-oom"),
                         scm_list_1(scm_from_utf8_string("OOM in primitive-load-path")));
    }
    SCM path_scm = scm_from_utf8_string(path);
    free(path);
    return scm_primitive_load(path_scm);
}

static void register_aisleriot_interface(void *unused) {
    (void)unused;
    scm_c_define_gsubr("set-feature-word!", 1, 0, 0, prim_set_feature_word);
    scm_c_define_gsubr("get-feature-word", 0, 0, 0, prim_get_feature_word);
    scm_c_define_gsubr("set-statusbar-message-c", 1, 0, 0, prim_set_statusbar_message);
    scm_c_define_gsubr("reset-surface", 0, 0, 0, prim_reset_surface);
    scm_c_define_gsubr("add-slot", 1, 0, 0, prim_add_slot);
    scm_c_define_gsubr("get-slot", 1, 0, 0, prim_get_slot);
    scm_c_define_gsubr("set-cards-c!", 2, 0, 0, prim_set_cards);
    scm_c_define_gsubr("set-slot-x-expansion!", 2, 0, 0, prim_set_slot_x_expansion);
    scm_c_define_gsubr("set-slot-y-expansion!", 2, 0, 0, prim_set_slot_y_expansion);
    scm_c_define_gsubr("set-lambda", 8, 0, 1, prim_set_lambda);
    scm_c_define_gsubr("set-lambda!", 2, 0, 0, prim_set_lambda_x);
    scm_c_define_gsubr("aisleriot-random", 1, 0, 0, prim_aisleriot_random);
    scm_c_define_gsubr("click-to-move?", 0, 0, 0, prim_click_to_move_p);
    scm_c_define_gsubr("update-score", 1, 0, 0, prim_update_score);
    scm_c_define_gsubr("get-timeout", 0, 0, 0, prim_get_timeout);
    scm_c_define_gsubr("set-timeout!", 1, 0, 0, prim_set_timeout);
    scm_c_define_gsubr("delayed-call", 1, 0, 0, prim_delayed_call);
    scm_c_define_gsubr("undo-set-sensitive", 1, 0, 0, prim_undo_set_sensitive);
    scm_c_define_gsubr("redo-set-sensitive", 1, 0, 0, prim_redo_set_sensitive);
    scm_c_define_gsubr("dealable-set-sensitive", 1, 0, 0, prim_dealable_set_sensitive);

    scm_c_export("set-feature-word!",
                 "get-feature-word",
                 "set-statusbar-message-c",
                 "reset-surface",
                 "add-slot",
                 "get-slot",
                 "set-cards-c!",
                 "set-slot-x-expansion!",
                 "set-slot-y-expansion!",
                 "set-lambda",
                 "set-lambda!",
                 "aisleriot-random",
                 "click-to-move?",
                 "update-score",
                 "get-timeout",
                 "set-timeout!",
                 "delayed-call",
                 "undo-set-sensitive",
                 "redo-set-sensitive",
                 "dealable-set-sensitive",
                 NULL);
}

static void register_bs_helpers(void *unused) {
    (void)unused;
    scm_c_define_gsubr("bs-guile-load-path", 1, 0, 0, prim_bs_load_path);
    scm_c_export("bs-guile-load-path", NULL);
}

/* --- Exception capture & safe call wrappers --- */

typedef struct {
    char *msg;
} guile_err_state_t;

static SCM pre_unwind_handler(void *user_data, SCM tag, SCM throw_args) {
    guile_err_state_t *es = (guile_err_state_t *)user_data;
    if (es->msg) {
        return SCM_UNDEFINED;
    }
    SCM port = scm_open_output_string();
    scm_display(tag, port);
    scm_display(scm_from_utf8_string(": "), port);
    scm_display(throw_args, port);
    SCM str_scm = scm_get_output_string(port);
    scm_close_output_port(port);
    es->msg = scm_to_utf8_string(str_scm);
    return SCM_UNDEFINED;
}

static SCM catch_handler(void *user_data, SCM tag, SCM throw_args) {
    (void)user_data;
    (void)tag;
    (void)throw_args;
    return SCM_UNDEFINED;
}

typedef struct {
    SCM proc;
    SCM *args;
    size_t n_args;
} call_n_data_t;

static SCM call_n_body(void *data) {
    call_n_data_t *cd = (call_n_data_t *)data;
    return scm_call_n(cd->proc, cd->args, cd->n_args);
}

static bs_status_t guile_call_proc(bs_engine_t *engine, SCM proc, SCM *args, size_t n_args, SCM *out_rv) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    engine->scheme_entry_count++;

    bs_engine_t *prev_engine = g_active_engine;
    g_active_engine = engine;
    SCM prev_mod = scm_set_current_module(ctx->game_mod);

    call_n_data_t cd = {proc, args, n_args};
    guile_err_state_t es = {NULL};
    SCM rv = scm_c_catch(SCM_BOOL_T,
                         call_n_body, &cd,
                         catch_handler, NULL,
                         pre_unwind_handler, &es);

    scm_set_current_module(prev_mod);
    g_active_engine = prev_engine;

    if (es.msg) {
        bs_engine_set_error(engine, "%s", es.msg);
        free(es.msg);
        return BS_ERR_SCHEME;
    }
    if (out_rv) {
        *out_rv = rv;
    }
    return BS_OK;
}

static bs_status_t guile_call_by_name(bs_engine_t *engine, const char *name, SCM *args, size_t n_args, SCM *out_rv) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    engine->scheme_entry_count++;

    bs_engine_t *prev_engine = g_active_engine;
    g_active_engine = engine;
    SCM prev_mod = scm_set_current_module(ctx->game_mod);

    SCM sym = scm_from_utf8_symbol(name);
    SCM var = scm_module_variable(ctx->game_mod, sym);
    if (scm_is_false(var) || !scm_is_true(scm_variable_bound_p(var))) {
        scm_set_current_module(prev_mod);
        g_active_engine = prev_engine;
        bs_engine_set_error(engine, "Unbound Scheme procedure: %s", name);
        return BS_ERR_SCHEME;
    }
    SCM proc = scm_variable_ref(var);

    call_n_data_t cd = {proc, args, n_args};
    guile_err_state_t es = {NULL};
    SCM rv = scm_c_catch(SCM_BOOL_T,
                         call_n_body, &cd,
                         catch_handler, NULL,
                         pre_unwind_handler, &es);

    scm_set_current_module(prev_mod);
    g_active_engine = prev_engine;

    if (es.msg) {
        bs_engine_set_error(engine, "%s", es.msg);
        free(es.msg);
        return BS_ERR_SCHEME;
    }
    if (out_rv) {
        *out_rv = rv;
    }
    return BS_OK;
}

/* --- Module creation & loading --- */

typedef struct {
    bs_engine_t *engine;
    const char *game_path;
} load_body_data_t;

static SCM guile_load_body(void *user_data) {
    load_body_data_t *ld = (load_body_data_t *)user_data;
    bs_engine_t *engine = ld->engine;
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;

    char *api_path = bs_path_join_scm(engine->games_dir, "api");
    if (!api_path) {
        scm_throw(scm_from_utf8_symbol("aisleriot-oom"),
                  scm_list_1(scm_from_utf8_string("Out of memory locating api.scm")));
    }
    SCM api_path_scm = scm_from_utf8_string(api_path);
    free(api_path);

    scm_primitive_load(api_path_scm);
    scm_primitive_load(scm_from_utf8_string(ld->game_path));

    for (int i = 0; i <= LAST_MANDATORY_LAMBDA; ++i) {
        if (SCM_UNBNDP(ctx->lambdas[i]) || scm_is_false(scm_procedure_p(ctx->lambdas[i]))) {
            scm_throw(scm_from_utf8_symbol("aisleriot-invalid-lambda"),
                      scm_list_2(scm_from_utf8_string("Missing or non-procedure mandatory callback"),
                                 scm_from_utf8_string(k_lambda_names[i])));
        }
    }
    if ((engine->features & BS_FEATURE_DROPPABLE) != 0) {
        if (SCM_UNBNDP(ctx->lambdas[L_DROPPABLE]) || scm_is_false(scm_procedure_p(ctx->lambdas[L_DROPPABLE]))) {
            scm_throw(scm_from_utf8_symbol("aisleriot-invalid-lambda"),
                      scm_list_2(scm_from_utf8_string("Missing or non-procedure droppable callback"),
                                 scm_from_utf8_string("droppable")));
        }
    }
    if ((engine->features & BS_FEATURE_DEALABLE) != 0) {
        if (SCM_UNBNDP(ctx->lambdas[L_DEALABLE]) || scm_is_false(scm_procedure_p(ctx->lambdas[L_DEALABLE]))) {
            scm_throw(scm_from_utf8_symbol("aisleriot-invalid-lambda"),
                      scm_list_2(scm_from_utf8_string("Missing or non-procedure dealable callback"),
                                 scm_from_utf8_string("dealable")));
        }
    }

    return SCM_BOOL_T;
}

static bs_status_t guile_load_game(bs_engine_t *engine, const char *game_path, const char *game_id) {
    (void)game_id;
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    engine->scheme_entry_count++;

    unroot_all_lambdas(ctx);
    guile_cancel_delayed_call(engine);
    if (ctx->has_game_mod) {
        scm_gc_unprotect_object(ctx->game_mod);
        ctx->game_mod = SCM_UNDEFINED;
        ctx->has_game_mod = false;
    }

    /* Enforce zero compiled cache lookup on every load */
    scm_c_eval_string("(set! %load-compiled-path '())");
    scm_c_eval_string("(set! %compile-fallback-path #f)");

    SCM mod = scm_c_eval_string(
        "(let ((m (make-fresh-user-module)))"
        "  (module-use! m (resolve-interface '(aisleriot interface)))"
        "  (module-use! m (resolve-interface '(bs internal)))"
        "  (module-use! m (resolve-interface '(ice-9 format)))"
        "  (module-use! m (resolve-interface '(ice-9 i18n)))"
        "  (module-use! m (resolve-interface '(ice-9 copy-tree)))"
        "  (eval '(begin"
        "           (define-macro (define-module . _) #f)"
        "           (define-macro (letrec bindings . body)"
        "             `(letrec* ,bindings ,@body))"
        "           (define-macro (define-public target . rest)"
        "             `(define ,target ,@rest))"
        "           (define-macro (defmacro-public name args . body)"
        "             `(define-macro ,(cons name args) ,@body))"
        "           (define-macro (use-modules . mods)"
        "             (let ((filtered (let loop ((xs mods) (acc '()))"
        "                               (if (null? xs)"
        "                                   (reverse acc)"
        "                                   (let ((m (car xs)))"
        "                                     (if (and (pair? m) (eq? (car m) 'aisleriot))"
        "                                         (loop (cdr xs) acc)"
        "                                         (loop (cdr xs) (cons m acc))))))))"
        "               `(for-each (lambda (iface)"
        "                            (module-use! (current-module) (resolve-interface iface)))"
        "                          ',filtered)))"
        "           (define (primitive-load-path name) (bs-guile-load-path name)))"
        "        m)"
        "  m)");

    ctx->game_mod = mod;
    scm_gc_protect_object(mod);
    ctx->has_game_mod = true;

    bs_engine_t *prev_engine = g_active_engine;
    g_active_engine = engine;
    SCM prev_mod = scm_set_current_module(mod);

    load_body_data_t ld = {engine, game_path};
    guile_err_state_t es = {NULL};
    scm_c_catch(SCM_BOOL_T,
                guile_load_body, &ld,
                catch_handler, NULL,
                pre_unwind_handler, &es);

    scm_set_current_module(prev_mod);
    g_active_engine = prev_engine;

    if (es.msg) {
        bs_engine_set_error(engine, "%s", es.msg);
        free(es.msg);
        unroot_all_lambdas(ctx);
        return BS_ERR_SCHEME;
    }

    return BS_OK;
}

static bs_status_t guile_clear_future(bs_engine_t *engine) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    engine->scheme_entry_count++;

    bs_engine_t *prev_engine = g_active_engine;
    g_active_engine = engine;
    SCM prev_mod = scm_set_current_module(ctx->game_mod);

    SCM sym = scm_from_utf8_symbol("FUTURE");
    SCM var = scm_module_variable(ctx->game_mod, sym);
    if (scm_is_true(var) && scm_is_true(scm_variable_bound_p(var))) {
        scm_variable_set_x(var, SCM_EOL);
    }

    scm_set_current_module(prev_mod);
    g_active_engine = prev_engine;
    return BS_OK;
}

static bs_status_t guile_call_new_game(bs_engine_t *engine, double *out_w, double *out_h) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM rv = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_NEW_GAME], NULL, 0, &rv);
    if (st != BS_OK) {
        return st;
    }
    if (!scm_is_pair(rv) || !scm_is_pair(SCM_CDR(rv))) {
        bs_engine_set_error(engine, "new-game did not return (width height)");
        return BS_ERR_SCHEME;
    }
    *out_w = scm_to_double(SCM_CAR(rv));
    *out_h = scm_to_double(SCM_CADR(rv));
    return BS_OK;
}

static bs_status_t guile_call_start_game(bs_engine_t *engine) {
    return guile_call_by_name(engine, "start-game", NULL, 0, NULL);
}

static bs_status_t guile_call_bool0(bs_engine_t *engine, int lambda_idx, bool *out_bool) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM rv = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[lambda_idx], NULL, 0, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = scm_is_true(rv);
    return BS_OK;
}

static bs_status_t guile_call_game_over(bs_engine_t *engine, bool *out_bool) {
    return guile_call_bool0(engine, L_GAME_OVER, out_bool);
}

static bs_status_t guile_call_winning_game(bs_engine_t *engine, bool *out_bool) {
    return guile_call_bool0(engine, L_WINNING_GAME, out_bool);
}

static bs_status_t guile_call_dealable(bs_engine_t *engine, bool *out_bool) {
    return guile_call_bool0(engine, L_DEALABLE, out_bool);
}

static bs_status_t guile_call_button_pressed(bs_engine_t *engine, int slot_id, const bs_card_t *cards, size_t n_cards, bool *out_bool) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM args[2] = {scm_from_int(slot_id), c2scm_deck(cards, n_cards)};
    SCM rv = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_BUTTON_PRESSED], args, 2, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = scm_is_true(rv);
    return BS_OK;
}

static bs_status_t guile_call_3_cards(bs_engine_t *engine, int lambda_idx, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM args[3] = {scm_from_int(src_id), c2scm_deck(cards, n_cards), scm_from_int(dst_id)};
    SCM rv = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[lambda_idx], args, 3, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = scm_is_true(rv);
    return BS_OK;
}

static bs_status_t guile_call_droppable(bs_engine_t *engine, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool) {
    return guile_call_3_cards(engine, L_DROPPABLE, src_id, cards, n_cards, dst_id, out_bool);
}

static bs_status_t guile_call_button_released(bs_engine_t *engine, int src_id, const bs_card_t *cards, size_t n_cards, int dst_id, bool *out_bool) {
    return guile_call_3_cards(engine, L_BUTTON_RELEASED, src_id, cards, n_cards, dst_id, out_bool);
}

static bs_status_t guile_call_button_clicked(bs_engine_t *engine, int slot_id, bool *out_bool) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM args[1] = {scm_from_int(slot_id)};
    SCM rv = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_BUTTON_CLICKED], args, 1, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = scm_is_true(rv);
    return BS_OK;
}

static bs_status_t guile_call_button_double_clicked(bs_engine_t *engine, int slot_id, bool *out_bool) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM args[1] = {scm_from_int(slot_id)};
    SCM rv = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_BUTTON_DOUBLE_CLICKED], args, 1, &rv);
    if (st != BS_OK) {
        return st;
    }
    *out_bool = scm_is_true(rv);
    return BS_OK;
}

static bs_status_t guile_call_do_deal_next_cards(bs_engine_t *engine) {
    return guile_call_by_name(engine, "do-deal-next-cards", NULL, 0, NULL);
}

static bs_status_t guile_call_record_move(bs_engine_t *engine, int slot_id, const bs_card_t *cards, size_t n_cards) {
    SCM args[2] = {scm_from_int(slot_id), c2scm_deck(cards, n_cards)};
    return guile_call_by_name(engine, "record-move", args, 2, NULL);
}

static bs_status_t guile_call_end_move(bs_engine_t *engine) {
    return guile_call_by_name(engine, "end-move", NULL, 0, NULL);
}

static bs_status_t guile_call_discard_move(bs_engine_t *engine) {
    return guile_call_by_name(engine, "discard-move", NULL, 0, NULL);
}

static bs_status_t guile_call_undo(bs_engine_t *engine) {
    return guile_call_by_name(engine, "undo", NULL, 0, NULL);
}

static bs_status_t guile_call_redo(bs_engine_t *engine) {
    return guile_call_by_name(engine, "redo", NULL, 0, NULL);
}

static bs_status_t guile_call_run_delayed_call(bs_engine_t *engine) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    if (!ctx->delayed_rooted || !engine->has_delayed_call) {
        return BS_UNAVAILABLE;
    }
    SCM thunk = ctx->delayed_thunk;
    ctx->delayed_thunk = SCM_UNDEFINED;
    ctx->delayed_rooted = false;
    engine->has_delayed_call = false;

    bs_status_t st = guile_call_proc(engine, thunk, NULL, 0, NULL);
    scm_gc_unprotect_object(thunk);
    if (st != BS_OK) {
        guile_cancel_delayed_call(engine);
    }
    return st;
}

static bs_status_t guile_call_get_hint(bs_engine_t *engine, char **out_hint) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM hint = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_HINT], NULL, 0, &hint);
    if (st != BS_OK) {
        return st;
    }
    if (scm_is_false(hint)) {
        *out_hint = NULL;
        return BS_UNAVAILABLE;
    }
    if (!scm_is_pair(hint)) {
        bs_engine_set_error(engine, "Invalid hint return value");
        return BS_ERR_SCHEME;
    }
    int kind = scm_to_int(SCM_CAR(hint));
    if (kind == 0 && scm_is_pair(SCM_CDR(hint)) && scm_is_string(SCM_CADR(hint))) {
        char *s1 = scm_to_utf8_string(SCM_CADR(hint));
        bool ok = bs_prim_format_hint(0, s1, NULL, out_hint);
        free(s1);
        return ok ? BS_OK : BS_ERR_IO;
    }
    if ((kind == 1 || kind == 2) &&
        scm_is_pair(SCM_CDR(hint)) && scm_is_pair(SCM_CDDR(hint)) &&
        scm_is_string(SCM_CADR(hint)) && scm_is_string(SCM_CADDR(hint))) {
        char *s1 = scm_to_utf8_string(SCM_CADR(hint));
        char *s2 = scm_to_utf8_string(SCM_CADDR(hint));
        bool ok = bs_prim_format_hint(kind, s1, s2, out_hint);
        free(s1);
        free(s2);
        return ok ? BS_OK : BS_ERR_IO;
    }
    bs_prim_format_hint(kind, NULL, NULL, out_hint);
    return (*out_hint) ? BS_OK : BS_ERR_IO;
}

typedef struct {
    bs_option_t *opts;
    size_t count;
    size_t *entry_indices; /* index into options_list for each parsed option */
} guile_parsed_opts_t;

static bs_status_t parse_options_list(SCM options_list, guile_parsed_opts_t *out) {
    out->opts = NULL;
    out->count = 0;
    out->entry_indices = NULL;

    if (scm_is_false(options_list) || SCM_NULLP(options_list) || scm_is_false(scm_list_p(options_list))) {
        return BS_OK;
    }

    size_t len = (size_t)scm_to_size_t(scm_length(options_list));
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
        SCM entry = scm_list_ref(options_list, scm_from_size_t(i));
        if (scm_is_true(scm_list_p(entry))) {
            if (count >= 31) {
                break;
            }
            SCM entry_name = scm_list_ref(entry, scm_from_uint(0));
            if (!scm_is_string(entry_name)) {
                continue;
            }
            char *name_str = scm_to_utf8_string(entry_name);
            if (!name_str) {
                bs_options_free(opts, count);
                free(indices);
                return BS_ERR_IO;
            }
            bool entry_set = scm_is_true(scm_list_ref(entry, scm_from_uint(1)));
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

static bs_status_t guile_call_get_options(bs_engine_t *engine, bs_option_t **out_opts, size_t *out_count) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM options_list = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_GET_OPTIONS], NULL, 0, &options_list);
    if (st != BS_OK) {
        return st;
    }
    guile_parsed_opts_t parsed = {0};
    st = parse_options_list(options_list, &parsed);
    free(parsed.entry_indices);
    if (st != BS_OK) {
        return st;
    }
    *out_opts = parsed.opts;
    *out_count = parsed.count;
    return BS_OK;
}

static bs_status_t guile_call_change_options(bs_engine_t *engine, uint32_t mask, uint32_t value, uint32_t *out_new_value) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)engine->backend_ctx;
    SCM options_list = SCM_UNDEFINED;
    bs_status_t st = guile_call_proc(engine, ctx->lambdas[L_GET_OPTIONS], NULL, 0, &options_list);
    if (st != BS_OK) {
        return st;
    }
    if (scm_is_false(options_list) || SCM_NULLP(options_list) || scm_is_false(scm_list_p(options_list))) {
        *out_new_value = 0;
        return BS_OK;
    }

    guile_parsed_opts_t parsed = {0};
    st = parse_options_list(options_list, &parsed);
    if (st != BS_OK) {
        return st;
    }
    if (parsed.count == 0) {
        *out_new_value = 0;
        return BS_OK;
    }

    bool *new_states = (bool *)calloc(parsed.count, sizeof(bool));
    if (!new_states) {
        bs_options_free(parsed.opts, parsed.count);
        free(parsed.entry_indices);
        return BS_ERR_IO;
    }

    uint32_t new_val = 0;
    bool valid = bs_options_compute_change(parsed.opts, parsed.count, mask, value, new_states, &new_val);
    if (!valid) {
        free(new_states);
        bs_options_free(parsed.opts, parsed.count);
        free(parsed.entry_indices);
        bs_engine_set_error(engine, "Multiple bits set in the same radio option group");
        return BS_ERR_INVALID_ARG;
    }

    for (size_t i = 0; i < parsed.count; ++i) {
        SCM entry = scm_list_ref(options_list, scm_from_size_t(parsed.entry_indices[i]));
        scm_list_set_x(entry, scm_from_uint(1), SCM_BOOL(new_states[i]));
    }

    free(new_states);
    bs_options_free(parsed.opts, parsed.count);
    free(parsed.entry_indices);

    SCM args[1] = {options_list};
    st = guile_call_proc(engine, ctx->lambdas[L_APPLY_OPTIONS], args, 1, NULL);
    if (st != BS_OK) {
        return st;
    }
    *out_new_value = new_val;
    return BS_OK;
}

static void guile_destroy(void *backend_ctx) {
    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)backend_ctx;
    if (!ctx) {
        return;
    }
    unroot_all_lambdas(ctx);
    if (ctx->delayed_rooted) {
        scm_gc_unprotect_object(ctx->delayed_thunk);
        ctx->delayed_rooted = false;
    }
    if (ctx->has_game_mod) {
        scm_gc_unprotect_object(ctx->game_mod);
        ctx->has_game_mod = false;
    }
    free(ctx);
}

static const bs_backend_vtable_t k_guile_vtable = {
    .destroy = guile_destroy,
    .load_game = guile_load_game,
    .clear_future = guile_clear_future,
    .call_new_game = guile_call_new_game,
    .call_start_game = guile_call_start_game,
    .call_game_over = guile_call_game_over,
    .call_winning_game = guile_call_winning_game,
    .call_dealable = guile_call_dealable,
    .call_button_pressed = guile_call_button_pressed,
    .call_droppable = guile_call_droppable,
    .call_button_released = guile_call_button_released,
    .call_button_clicked = guile_call_button_clicked,
    .call_button_double_clicked = guile_call_button_double_clicked,
    .call_do_deal_next_cards = guile_call_do_deal_next_cards,
    .call_record_move = guile_call_record_move,
    .call_end_move = guile_call_end_move,
    .call_discard_move = guile_call_discard_move,
    .call_undo = guile_call_undo,
    .call_redo = guile_call_redo,
    .call_run_delayed_call = guile_call_run_delayed_call,
    .cancel_delayed_call = guile_cancel_delayed_call,
    .call_get_hint = guile_call_get_hint,
    .call_get_options = guile_call_get_options,
    .call_change_options = guile_call_change_options
};

bool bs_backend_guile_init(bs_engine_t *engine, char *err_buf, size_t err_cap) {
    if (!g_guile_global_inited) {
        setenv("GUILE_AUTO_COMPILE", "0", 1);
        scm_init_guile();
        scm_c_define_module("aisleriot interface", register_aisleriot_interface, NULL);
        scm_c_define_module("bs internal", register_bs_helpers, NULL);
        /* Preload Guile's standard modules before clearing %load-compiled-path */
        scm_c_eval_string("(use-modules (ice-9 format) (ice-9 i18n) (ice-9 copy-tree) (srfi srfi-1))");
        scm_c_eval_string("(set! %load-compiled-path '())");
        scm_c_eval_string("(set! %compile-fallback-path #f)");
        g_guile_global_inited = true;
    }

    bs_guile_ctx_t *ctx = (bs_guile_ctx_t *)calloc(1, sizeof(bs_guile_ctx_t));
    if (!ctx) {
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "Out of memory allocating Guile backend context");
        }
        return false;
    }
    ctx->engine = engine;
    ctx->game_mod = SCM_UNDEFINED;
    ctx->delayed_thunk = SCM_UNDEFINED;
    for (int i = 0; i < N_LAMBDAS; ++i) {
        ctx->lambdas[i] = SCM_UNDEFINED;
    }

    engine->vtable = &k_guile_vtable;
    engine->backend_ctx = ctx;
    return true;
}

#endif /* BS_ENABLE_GUILE */
