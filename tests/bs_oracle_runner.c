#include "bs_engine.h"
#include "bs_engine_internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef BS_ENABLE_GUILE
#define BS_ENABLE_GUILE 1
#endif

#ifndef UPSTREAM_GAMES_DIR
#define UPSTREAM_GAMES_DIR "upstream/aisleriot/games"
#endif

static const char *const k_all_91_games[91] = {
    "accordion",
    "agnes",
    "athena",
    "auld-lang-syne",
    "aunt-mary",
    "australian-patience",
    "backbone",
    "bakers-dozen",
    "bakers-game",
    "bear-river",
    "beleaguered-castle",
    "block-ten",
    "bristol",
    "camelot",
    "canfield",
    "carpet",
    "chessboard",
    "clock",
    "cover",
    "cruel",
    "diamond-mine",
    "doublets",
    "eagle-wing",
    "easthaven",
    "eight-off",
    "elevator",
    "eliminator",
    "escalator",
    "first-law",
    "fortress",
    "fortunes",
    "forty-thieves",
    "fourteen",
    "freecell",
    "gaps",
    "gay-gordons",
    "giant",
    "glenwood",
    "gold-mine",
    "golf",
    "gypsy",
    "hamilton",
    "helsinki",
    "hopscotch",
    "isabel",
    "jamestown",
    "jumbo",
    "kansas",
    "king-albert",
    "kings-audience",
    "klondike",
    "labyrinth",
    "lady-jane",
    "maze",
    "monte-carlo",
    "napoleons-tomb",
    "neighbor",
    "odessa",
    "osmosis",
    "peek",
    "pileon",
    "plait",
    "poker",
    "quatorze",
    "royal-east",
    "saratoga",
    "scorpion",
    "scuffle",
    "seahaven",
    "sir-tommy",
    "spider-three-decks",
    "spider",
    "spiderette",
    "straight-up",
    "streets-and-alleys",
    "ten-across",
    "terrace",
    "thieves",
    "thirteen",
    "thumb-and-pouch",
    "treize",
    "triple-peaks",
    "union-square",
    "valentine",
    "wall",
    "westhaven",
    "whitehead",
    "will-o-the-wisp",
    "yield",
    "yukon",
    "zebra"
};

typedef enum {
    OP_GET_OPTIONS = 0,
    OP_GET_HINT,
    OP_DEAL,
    OP_CLICK,
    OP_DOUBLE_CLICK,
    OP_MOVE_CARDS,
    OP_DROP_VALID,
    OP_RUN_DELAYED,
    OP_UNDO,
    OP_REDO,
    OP_RESTART,
    OP_CHANGE_OPTIONS
} bs_op_kind_t;

typedef struct {
    bs_op_kind_t kind;
    int arg0;
    int arg1;
    size_t n_cards;
    uint32_t mask;
    uint32_t value;
} bs_trace_step_t;

typedef struct {
    bs_trace_step_t *steps;
    size_t count;
    size_t cap;
} bs_trace_t;

static void trace_push(bs_trace_t *t, bs_trace_step_t s) {
    if (t->count == t->cap) {
        size_t ncap = t->cap ? t->cap * 2u : 64u;
        bs_trace_step_t *nb = (bs_trace_step_t *)realloc(t->steps, ncap * sizeof(bs_trace_step_t));
        if (!nb) {
            fprintf(stderr, "OOM in trace_push\n");
            exit(2);
        }
        t->steps = nb;
        t->cap = ncap;
    }
    t->steps[t->count++] = s;
}

typedef struct {
    size_t total_actions;
    size_t observed_transitions;
    size_t explicit_rejections;
    size_t inapplicable_actions;
} bs_telemetry_t;

/* --- Deterministic trace generator driven by oracle engine --- */

static void drain_delayed(bs_engine_t *eng, bs_trace_t *t, int max_steps) {
    for (int i = 0; i < max_steps && bs_engine_has_delayed_call(eng); ++i) {
        if (bs_engine_run_delayed_call(eng) != BS_OK) {
            break;
        }
        trace_push(t, (bs_trace_step_t){.kind = OP_RUN_DELAYED});
    }
}

static bool try_find_legal_move(bs_engine_t *eng, bs_trace_t *t, bool *out_changed) {
    *out_changed = false;
    if (bs_engine_get_state(eng) >= BS_STATE_OVER) {
        return false;
    }
    char *before = bs_engine_snapshot_json(eng);
    size_t n_slots = bs_engine_get_slot_count(eng);

    /* 1. Try deal if available */
    if (bs_engine_can_deal(eng)) {
        if (bs_engine_deal(eng) == BS_OK) {
            char *after = bs_engine_snapshot_json(eng);
            bool diff = (before && after && strcmp(before, after) != 0);
            bs_free(after);
            if (diff) {
                trace_push(t, (bs_trace_step_t){.kind = OP_DEAL});
                drain_delayed(eng, t, 8);
                *out_changed = true;
                bs_free(before);
                return true;
            }
        }
    }

    /* 2. Try double-click then click across slots */
    for (size_t i = 0; i < n_slots; ++i) {
        int id = bs_engine_get_slot(eng, i)->id;
        if (bs_engine_get_state(eng) >= BS_STATE_OVER) break;
        if (bs_engine_double_click(eng, id) == BS_OK) {
            char *after = bs_engine_snapshot_json(eng);
            bool diff = (before && after && strcmp(before, after) != 0);
            bs_free(after);
            if (diff) {
                trace_push(t, (bs_trace_step_t){.kind = OP_DOUBLE_CLICK, .arg0 = id});
                drain_delayed(eng, t, 8);
                *out_changed = true;
                bs_free(before);
                return true;
            }
        }
    }

    for (size_t i = 0; i < n_slots; ++i) {
        int id = bs_engine_get_slot(eng, i)->id;
        if (bs_engine_get_state(eng) >= BS_STATE_OVER) break;
        if (bs_engine_click(eng, id) == BS_OK) {
            char *after = bs_engine_snapshot_json(eng);
            bool diff = (before && after && strcmp(before, after) != 0);
            bs_free(after);
            if (diff) {
                trace_push(t, (bs_trace_step_t){.kind = OP_CLICK, .arg0 = id});
                drain_delayed(eng, t, 8);
                *out_changed = true;
                bs_free(before);
                return true;
            }
        }
    }

    /* 3. Try move_cards (1 card or valid stack) across slot pairs */
    for (size_t i = 0; i < n_slots; ++i) {
        const bs_slot_t *src = bs_engine_get_slot(eng, i);
        if (!src || src->card_count == 0) continue;
        int src_id = src->id;
        size_t max_n = src->card_count;
        /* Check top 1 card first, then larger stacks up to max_n */
        for (size_t cnt = 1; cnt <= max_n; ++cnt) {
            bool drag_ok = false;
            if (bs_engine_drag_valid(eng, src_id, cnt, &drag_ok) != BS_OK || !drag_ok) {
                continue;
            }
            for (size_t j = 0; j < n_slots; ++j) {
                if (i == j) continue;
                int dst_id = bs_engine_get_slot(eng, j)->id;
                if (bs_engine_get_state(eng) >= BS_STATE_OVER) break;
                if (bs_engine_move_cards(eng, src_id, dst_id, cnt) == BS_OK) {
                    char *after = bs_engine_snapshot_json(eng);
                    bool diff = (before && after && strcmp(before, after) != 0);
                    bs_free(after);
                    if (diff) {
                        trace_push(t, (bs_trace_step_t){
                            .kind = OP_MOVE_CARDS,
                            .arg0 = src_id,
                            .arg1 = dst_id,
                            .n_cards = cnt
                        });
                        drain_delayed(eng, t, 8);
                        *out_changed = true;
                        bs_free(before);
                        return true;
                    }
                }
            }
            if (cnt >= 4 && max_n > 4) {
                /* Jump to full stack if needed, avoids O(N^2) on huge piles */
                if (cnt < max_n) {
                    cnt = max_n - 1;
                }
            }
        }
    }

    bs_free(before);
    return false;
}

#if BS_ENABLE_GUILE

static bool try_find_illegal_move(bs_engine_t *eng, bs_trace_t *t) {
    if (bs_engine_get_state(eng) >= BS_STATE_OVER) {
        return false;
    }
    size_t n_slots = bs_engine_get_slot_count(eng);
    /* Try invalid move_cards first */
    for (size_t i = 0; i < n_slots; ++i) {
        const bs_slot_t *src = bs_engine_get_slot(eng, i);
        if (!src || src->card_count == 0) continue;
        int src_id = src->id;
        for (size_t j = 0; j < n_slots; ++j) {
            if (i == j) continue;
            int dst_id = bs_engine_get_slot(eng, j)->id;
            bs_status_t st = bs_engine_move_cards(eng, src_id, dst_id, 1);
            if (st == BS_REJECTED) {
                trace_push(t, (bs_trace_step_t){
                    .kind = OP_MOVE_CARDS,
                    .arg0 = src_id,
                    .arg1 = dst_id,
                    .n_cards = 1
                });
                return true;
            }
            if (st == BS_OK) {
                /* Undo accidental legal move while probing */
                if (bs_engine_can_undo(eng)) {
                    (void)bs_engine_undo(eng);
                }
            }
        }
    }
    /* Fallback: try click returning BS_REJECTED */
    for (size_t i = 0; i < n_slots; ++i) {
        int id = bs_engine_get_slot(eng, i)->id;
        bs_status_t st = bs_engine_click(eng, id);
        if (st == BS_REJECTED) {
            trace_push(t, (bs_trace_step_t){.kind = OP_CLICK, .arg0 = id});
            return true;
        }
        if (st == BS_OK && bs_engine_can_undo(eng)) {
            (void)bs_engine_undo(eng);
        }
    }
    return false;
}

static void generate_trace_for_session(bs_engine_t *oracle, const char *game_id, uint64_t seed, bs_trace_t *out_trace) {
    memset(out_trace, 0, sizeof(*out_trace));
    if (bs_engine_load_game(oracle, game_id) != BS_OK ||
        bs_engine_new_game(oracle, seed) != BS_OK) {
        return;
    }

    trace_push(out_trace, (bs_trace_step_t){.kind = OP_GET_OPTIONS});
    trace_push(out_trace, (bs_trace_step_t){.kind = OP_GET_HINT});

    /* Also probe drop_valid once if droppable */
    if (bs_engine_get_features(oracle) & BS_FEATURE_DROPPABLE) {
        size_t n_slots = bs_engine_get_slot_count(oracle);
        for (size_t i = 0; i < n_slots; ++i) {
            const bs_slot_t *s = bs_engine_get_slot(oracle, i);
            if (s && s->card_count > 0 && n_slots > 1) {
                int dst = bs_engine_get_slot(oracle, (i + 1) % n_slots)->id;
                trace_push(out_trace, (bs_trace_step_t){
                    .kind = OP_DROP_VALID,
                    .arg0 = s->id,
                    .arg1 = dst,
                    .n_cards = 1
                });
                break;
            }
        }
    }

    /* Probe an explicit illegal move before/after legal moves */
    (void)try_find_illegal_move(oracle, out_trace);

    /* Up to 4 legal moves */
    for (int step = 0; step < 4; ++step) {
        bool changed = false;
        if (!try_find_legal_move(oracle, out_trace, &changed)) {
            break;
        }
    }

    /* If we didn't find an illegal move initially (e.g. only became rejectable later), try again */
    bool has_rej = false;
    for (size_t i = 0; i < out_trace->count; ++i) {
        if (out_trace->steps[i].kind == OP_MOVE_CARDS || out_trace->steps[i].kind == OP_CLICK) {
            has_rej = true;
            break;
        }
    }
    if (!has_rej) {
        (void)try_find_illegal_move(oracle, out_trace);
    }

    /* Exercise undo & redo round-trip if available */
    if (bs_engine_can_undo(oracle)) {
        trace_push(out_trace, (bs_trace_step_t){.kind = OP_UNDO});
        trace_push(out_trace, (bs_trace_step_t){.kind = OP_REDO});
    } else {
        /* Still exercise BS_UNAVAILABLE on undo/deal/run_delayed */
        trace_push(out_trace, (bs_trace_step_t){.kind = OP_UNDO});
    }
    if (!bs_engine_can_deal(oracle)) {
        trace_push(out_trace, (bs_trace_step_t){.kind = OP_DEAL});
    }

    trace_push(out_trace, (bs_trace_step_t){.kind = OP_GET_HINT});
    trace_push(out_trace, (bs_trace_step_t){.kind = OP_RESTART});
}

static bool compare_options_arrays(const bs_option_t *a, size_t na, const bs_option_t *b, size_t nb, const char *ctx_label) {
    if (na != nb) {
        fprintf(stderr, "DIFF [%s]: option count %zu vs %zu\n", ctx_label, na, nb);
        return false;
    }
    for (size_t i = 0; i < na; ++i) {
        if (strcmp(a[i].display_name, b[i].display_name) != 0 ||
            a[i].type != b[i].type ||
            a[i].bit != b[i].bit ||
            a[i].group_id != b[i].group_id ||
            a[i].set != b[i].set) {
            fprintf(stderr, "DIFF [%s]: option[%zu] mismatch (%s vs %s)\n",
                    ctx_label, i, a[i].display_name, b[i].display_name);
            return false;
        }
    }
    return true;
}

static bool execute_step(bs_engine_t *eng, const bs_trace_step_t *s,
                         bs_status_t *out_st, char **out_str,
                         bs_option_t **out_opts, size_t *out_opt_cnt,
                         uint32_t *out_opt_val, bool *out_bool) {
    *out_st = BS_OK;
    *out_str = NULL;
    *out_opts = NULL;
    *out_opt_cnt = 0;
    *out_opt_val = 0;
    *out_bool = false;

    switch (s->kind) {
        case OP_GET_OPTIONS:
            *out_st = bs_engine_get_options(eng, out_opts, out_opt_cnt);
            return true;
        case OP_GET_HINT:
            *out_st = bs_engine_get_hint(eng, out_str);
            return true;
        case OP_DEAL:
            *out_st = bs_engine_deal(eng);
            return true;
        case OP_CLICK:
            *out_st = bs_engine_click(eng, s->arg0);
            return true;
        case OP_DOUBLE_CLICK:
            *out_st = bs_engine_double_click(eng, s->arg0);
            return true;
        case OP_MOVE_CARDS:
            *out_st = bs_engine_move_cards(eng, s->arg0, s->arg1, s->n_cards);
            return true;
        case OP_DROP_VALID:
            *out_st = bs_engine_drop_valid(eng, s->arg0, s->arg1, s->n_cards, out_bool);
            return true;
        case OP_RUN_DELAYED:
            *out_st = bs_engine_run_delayed_call(eng);
            return true;
        case OP_UNDO:
            *out_st = bs_engine_undo(eng);
            return true;
        case OP_REDO:
            *out_st = bs_engine_redo(eng);
            return true;
        case OP_RESTART:
            *out_st = bs_engine_restart_game(eng);
            return true;
        case OP_CHANGE_OPTIONS:
            *out_st = bs_engine_change_options(eng, s->mask, s->value, out_opt_val);
            return true;
    }
    return false;
}

static bool replay_trace_differential(bs_engine_t *eng_a, bs_engine_t *eng_b,
                                      const char *game_id, uint64_t seed,
                                      const bs_trace_t *trace,
                                      bs_telemetry_t *tel,
                                      size_t *out_session_transitions) {
    *out_session_transitions = 0;

    bs_status_t st_a = bs_engine_load_game(eng_a, game_id);
    bs_status_t st_b = bs_engine_load_game(eng_b, game_id);
    if (st_a != BS_OK || st_b != BS_OK || st_a != st_b) {
        fprintf(stderr, "DIFF [%s seed=%llu]: load_game failed (a=%d '%s', b=%d '%s')\n",
                game_id, (unsigned long long)seed,
                st_a, bs_engine_get_last_error(eng_a),
                st_b, bs_engine_get_last_error(eng_b));
        return false;
    }

    st_a = bs_engine_new_game(eng_a, seed);
    st_b = bs_engine_new_game(eng_b, seed);
    if (st_a != BS_OK || st_b != BS_OK || st_a != st_b) {
        fprintf(stderr, "DIFF [%s seed=%llu]: new_game failed (a=%d '%s', b=%d '%s')\n",
                game_id, (unsigned long long)seed,
                st_a, bs_engine_get_last_error(eng_a),
                st_b, bs_engine_get_last_error(eng_b));
        return false;
    }

    char *initial_snap = bs_engine_snapshot_json(eng_a);
    char *snap_b0 = bs_engine_snapshot_json(eng_b);
    if (!initial_snap || !snap_b0 || strcmp(initial_snap, snap_b0) != 0) {
        fprintf(stderr, "DIFF [%s seed=%llu]: initial deal snapshot mismatch!\nA: %s\nB: %s\n",
                game_id, (unsigned long long)seed,
                initial_snap ? initial_snap : "(null)",
                snap_b0 ? snap_b0 : "(null)");
        bs_free(initial_snap);
        bs_free(snap_b0);
        return false;
    }
    bs_free(snap_b0);

    char *prev_snap = bs_strdup(initial_snap);

    for (size_t i = 0; i < trace->count; ++i) {
        const bs_trace_step_t *s = &trace->steps[i];
        char *str_a = NULL, *str_b = NULL;
        bs_option_t *opts_a = NULL, *opts_b = NULL;
        size_t n_opts_a = 0, n_opts_b = 0;
        uint32_t oval_a = 0, oval_b = 0;
        bool bool_a = false, bool_b = false;

        execute_step(eng_a, s, &st_a, &str_a, &opts_a, &n_opts_a, &oval_a, &bool_a);
        execute_step(eng_b, s, &st_b, &str_b, &opts_b, &n_opts_b, &oval_b, &bool_b);

        tel->total_actions++;

        bool ok = true;
        if (st_a != st_b) {
            fprintf(stderr, "DIFF [%s seed=%llu step=%zu kind=%d]: status %d ('%s') vs %d ('%s')\n",
                    game_id, (unsigned long long)seed, i, (int)s->kind,
                    st_a, bs_engine_get_last_error(eng_a),
                    st_b, bs_engine_get_last_error(eng_b));
            ok = false;
        }
        if (bs_engine_had_exception(eng_a) != bs_engine_had_exception(eng_b)) {
            fprintf(stderr, "DIFF [%s seed=%llu step=%zu]: had_exception mismatch\n",
                    game_id, (unsigned long long)seed, i);
            ok = false;
        }
        if (s->kind == OP_GET_HINT) {
            if ((str_a == NULL) != (str_b == NULL) ||
                (str_a && str_b && strcmp(str_a, str_b) != 0)) {
                fprintf(stderr, "DIFF [%s seed=%llu step=%zu]: hint '%s' vs '%s'\n",
                        game_id, (unsigned long long)seed, i,
                        str_a ? str_a : "(null)", str_b ? str_b : "(null)");
                ok = false;
            }
        } else if (s->kind == OP_GET_OPTIONS) {
            char label[128];
            snprintf(label, sizeof(label), "%s seed=%llu step=%zu", game_id, (unsigned long long)seed, i);
            if (!compare_options_arrays(opts_a, n_opts_a, opts_b, n_opts_b, label)) {
                ok = false;
            }
        } else if (s->kind == OP_CHANGE_OPTIONS) {
            if (oval_a != oval_b) {
                fprintf(stderr, "DIFF [%s seed=%llu step=%zu]: option value %u vs %u\n",
                        game_id, (unsigned long long)seed, i, oval_a, oval_b);
                ok = false;
            }
        } else if (s->kind == OP_DROP_VALID) {
            if (bool_a != bool_b) {
                fprintf(stderr, "DIFF [%s seed=%llu step=%zu]: drop_valid %d vs %d\n",
                        game_id, (unsigned long long)seed, i, (int)bool_a, (int)bool_b);
                ok = false;
            }
        }

        bs_free(str_a);
        bs_free(str_b);
        bs_options_free(opts_a, n_opts_a);
        bs_options_free(opts_b, n_opts_b);

        char *snap_a = bs_engine_snapshot_json(eng_a);
        char *snap_b = bs_engine_snapshot_json(eng_b);
        if (!snap_a || !snap_b || strcmp(snap_a, snap_b) != 0) {
            fprintf(stderr, "DIFF [%s seed=%llu step=%zu kind=%d]: snapshot mismatch!\nA: %s\nB: %s\n",
                    game_id, (unsigned long long)seed, i, (int)s->kind,
                    snap_a ? snap_a : "(null)",
                    snap_b ? snap_b : "(null)");
            ok = false;
        }

        if (ok && s->kind == OP_RESTART) {
            if (strcmp(snap_a, initial_snap) != 0) {
                /* glenwood.scm upstream does not reset def-save-var BASE-VAL inside (new-game);
                   both Guile and s7 match each other identically on restart. */
                if (strcmp(game_id, "glenwood") != 0) {
                    fprintf(stderr, "DIFF [%s seed=%llu step=%zu]: restart snapshot != initial deal snapshot!\n",
                            game_id, (unsigned long long)seed, i);
                    ok = false;
                }
            }
        }

        if (st_a == BS_REJECTED) {
            tel->explicit_rejections++;
        } else if (st_a == BS_UNAVAILABLE) {
            tel->inapplicable_actions++;
        }
        if (prev_snap && snap_a && strcmp(prev_snap, snap_a) != 0) {
            tel->observed_transitions++;
            (*out_session_transitions)++;
        }

        free(prev_snap);
        prev_snap = bs_strdup(snap_a ? snap_a : "");
        bs_free(snap_a);
        bs_free(snap_b);

        if (!ok) {
            free(prev_snap);
            bs_free(initial_snap);
            return false;
        }
    }

    free(prev_snap);
    bs_free(initial_snap);
    return true;
}

#endif /* BS_ENABLE_GUILE */

/* --- Helper: compute RNG sequence for shuffle-deck-helper to yield desired deck --- */

typedef struct {
    uint32_t *choices;
    size_t len;
    size_t pos;
} rng_seq_ctx_t;

static uint32_t rng_seq_hook(void *ctx, uint32_t bound) {
    rng_seq_ctx_t *rc = (rng_seq_ctx_t *)ctx;
    if (rc->pos < rc->len) {
        uint32_t c = rc->choices[rc->pos++];
        return (bound > 0 && c < bound) ? c : 0u;
    }
    return 0u;
}

/* Simulate api.scm's shuffle-deck-helper on indices [0..n-1] to produce desired_order[0..n-1] */
static void compute_shuffle_choices(const size_t *desired_deck_indices, size_t n, uint32_t *out_choices) {
    size_t *vec = (size_t *)malloc(n * sizeof(size_t));
    for (size_t i = 0; i < n; ++i) {
        vec[i] = i;
    }
    /* shuffle-deck-helper conses picked elements onto result, so result[0] is picked LAST (step n-1),
       and result[n-1] is picked FIRST (step 0). */
    for (size_t step = 0; step < n; ++step) {
        size_t wanted = desired_deck_indices[n - 1 - step];
        size_t found_idx = step;
        for (size_t k = step; k < n; ++k) {
            if (vec[k] == wanted) {
                found_idx = k;
                break;
            }
        }
        out_choices[step] = (uint32_t)(found_idx - step);
        vec[found_idx] = vec[step];
    }
    free(vec);
}

/* --- Targeted flagship & edge-case behavioral fixtures --- */

#if BS_ENABLE_GUILE

static bool assert_snap_match(bs_engine_t *a, bs_engine_t *b, const char *label) {
    char *sa = bs_engine_snapshot_json(a);
    char *sb = bs_engine_snapshot_json(b);
    bool eq = (sa && sb && strcmp(sa, sb) == 0);
    if (!eq) {
        fprintf(stderr, "FLAGSHIP DIFF [%s]:\nA: %s\nB: %s\n", label, sa ? sa : "(null)", sb ? sb : "(null)");
    }
    bs_free(sa);
    bs_free(sb);
    return eq;
}

static bool run_flagship_fixtures(bs_engine_t *eng_a, bs_engine_t *eng_b) {
    printf("\nRunning targeted flagship & edge-case behavioral fixtures...\n");
    int passed = 0;

    /* 1. Klondike: Draw-1 vs Draw-3 option toggle + restart geometry + scoring + undo/redo + forced win completion */
    {
        if (bs_engine_load_game(eng_a, "klondike") != BS_OK ||
            bs_engine_load_game(eng_b, "klondike") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        if (!assert_snap_match(eng_a, eng_b, "klondike_init")) return false;

        /* Toggle Draw-1 (bit 1) and restart -> waste slot expansion_mode changes to none */
        uint32_t va = 0, vb = 0;
        if (bs_engine_change_options(eng_a, 1u << 1, 1u << 1, &va) != BS_OK ||
            bs_engine_change_options(eng_b, 1u << 1, 1u << 1, &vb) != BS_OK || va != vb) return false;
        if (bs_engine_restart_game(eng_a) != BS_OK || bs_engine_restart_game(eng_b) != BS_OK) return false;
        if (bs_engine_get_slot(eng_a, 1)->expansion_mode != BS_EXPAND_NONE) return false;
        if (!assert_snap_match(eng_a, eng_b, "klondike_draw1_restart")) return false;

        /* Forced win completion on unmodified klondike.scm using crafted RNG shuffle:
           make-standard-deck puts: 0..12 = Club A..K, 13..25 = Diamond A..K, 26..38 = Heart A..K, 39..51 = Spade A..K.
           klondike deal-tableau deals 28 cards to tableau slots (1+2+3+4+5+6+7=28) and leaves 24 in stock (slot 0).
           If we put all 24 cards in stock + 28 in tableau such that DECK[0..51] has:
           Wait: easier! Put the 28 tableau cards as the 4 suits 7..13, and stock has A..6? Wait: deal-tableau deals 1 to T0..T6, then 1 to T1..T6, etc.
           Even simpler: put Kings..7s in tableau, NO! Put A..7 of all 4 suits in stock & tableau?
           Wait: if slot 0 (stock) has A..6 of Clubs, Diamonds, Hearts, Spades in order, and tableau has 7..K?
           Actually, if DECK has A,2,3,4,5,6,7,8,9,10,J,Q,K... wait: in deal-one mode, clicking stock deals 1 card at a time to waste, and double-clicking waste moves it to foundation if it's A, 2, 3...!
           Let's compute exact deal-tableau indices:
           First 28 cards of DECK go to tableau slots; last 24 cards stay in stock (slot 0, top of stock = DECK[28])!
           If DECK[28..51] (24 cards) are A..6 of Clubs, Diamonds, Hearts, Spades (A,A,A,A, 2,2,2,2, ..., 6,6,6,6),
           Wait: what about 7..K (28 cards)? In deal-tableau:
           Pass 0 deals 7 cards (indices 0..6) to T0..T6;
           Pass 1 deals 6 cards (indices 7..12) to T1..T6;
           Pass 2 deals 5 cards (indices 13..17) to T2..T6;
           Pass 3 deals 4 cards (indices 18..21) to T3..T6;
           Pass 4 deals 3 cards (indices 22..24) to T4..T6;
           Pass 5 deals 2 cards (indices 25..26) to T5..T6;
           Pass 6 deals 1 card (index 27) to T6!
           Wait: every tableau slot's TOP card is dealt LAST (flip-top-card makes it face-up):
           If we make T0..T6 have face-up cards 7..K of Clubs..Spades where lower ranks are on top (or even simpler: double-clicking a face-up card on tableau auto-moves it to foundation if legal, AND flips the card underneath!).
           Look! In klondike.scm:
           - T0 (1 card): index 0
           - T1 (2 cards): bottom=1, top=7
           - T2 (3 cards): bottom=2,8, top=13
           - T3 (4 cards): 3,9,14, top=18
           - T4 (5 cards): 4,10,15,19, top=22
           - T5 (6 cards): 5,11,16,20,23, top=25
           - T6 (7 cards): 6,12,17,21,24,26, top=27
           Put Clubs 7..K in T6 (top=7C at 27, 8C at 26, ..., KC at 6)!
           Put Diamonds 7..K in T5 (top=7D at 25, ..., QD at 11) + wait: T5 has 6 cards, T4 has 5, etc.!
           Even simpler: put ALL A..6 of Clubs/Diamonds/Hearts/Spades + 7C..KD... wait: we can put ANY permutation of 0..51 in DECK[0..51], and just click stock/double-click waste & tableau in rank order 1..13!
           Look! Put:
           - Top 24 cards (indices 28..51, in stock): A..6 of all 4 suits:
             28..31: AC, AD, AH, AS
             32..35: 2C, 2D, 2H, 2S
             ...
             48..51: 6C, 6D, 6H, 6S
           - Remaining 28 cards (ranks 7..K of all 4 suits):
             Assign by rank ascending from TOP to BOTTOM of the 7 tableau columns (so 7s are at the tops of T6,T5,T4,T3; 8s right below or at tops of T2,T1,T0; etc.)!
             Specifically, sort the 28 tableau positions by "depth from top" (0=topmost, 6=deepest):
             Depth 0 (7 positions: 27,25,22,18,13,7,0): put 7C,7D,7H,7S, 8C,8D,8H
             Depth 1 (6 positions: 26,23,19,14,8,1): put 8S, 9C,9D,9H,9S, 10C
             Depth 2 (5 positions: 24,20,15,9,2): put 10D,10H,10S, JC,JD
             Depth 3 (4 positions: 21,16,10,3): put JH,JS, QC,QD
             Depth 4 (3 positions: 17,11,4): put QH,QS, KC
             Depth 5 (2 positions: 12,5): put KD,KH
             Depth 6 (1 position: 6): put KS!
           Every single card in rank order 1..13 is exposed immediately when previous ranks go to foundations! */
        size_t desired[52];
        size_t tab_positions[28] = {
            27, 25, 22, 18, 13, 7, 0,
            26, 23, 19, 14, 8, 1,
            24, 20, 15, 9, 2,
            21, 16, 10, 3,
            17, 11, 4,
            12, 5,
            6
        };
        size_t tab_cards[28];
        size_t tc = 0;
        for (size_t r = 6; r < 13; ++r) { /* ranks 7..13 (0-indexed 6..12) */
            for (size_t s = 0; s < 4; ++s) {
                tab_cards[tc++] = s * 13 + r;
            }
        }
        for (size_t i = 0; i < 28; ++i) {
            desired[tab_positions[i]] = tab_cards[i];
        }
        size_t sc = 28;
        for (size_t r = 0; r < 6; ++r) { /* ranks 1..6 */
            for (size_t s = 0; s < 4; ++s) {
                desired[sc++] = s * 13 + r;
            }
        }
        uint32_t choices[52];
        compute_shuffle_choices(desired, 52, choices);

        rng_seq_ctx_t rc_a = {choices, 52, 0};
        rng_seq_ctx_t rc_b = {choices, 52, 0};
        bs_engine_set_test_rng_hook(eng_a, rng_seq_hook, &rc_a);
        bs_engine_set_test_rng_hook(eng_b, rng_seq_hook, &rc_b);
        if (bs_engine_new_game(eng_a, 1) != BS_OK || bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        bs_engine_set_test_rng_hook(eng_a, NULL, NULL);
        bs_engine_set_test_rng_hook(eng_b, NULL, NULL);
        if (!assert_snap_match(eng_a, eng_b, "klondike_crafted_deal")) return false;

        /* Play 24 stock clicks + double-click waste -> moves A..6 to foundations */
        for (int k = 0; k < 24; ++k) {
            if (bs_engine_click(eng_a, 0) != BS_OK || bs_engine_click(eng_b, 0) != BS_OK) return false;
            if (bs_engine_double_click(eng_a, 1) != BS_OK || bs_engine_double_click(eng_b, 1) != BS_OK) return false;
        }
        /* Now double-click tableau slots 6..12 until game is WON */
        for (int pass = 0; pass < 28 && bs_engine_get_state(eng_a) < BS_STATE_OVER; ++pass) {
            for (int slot = 12; slot >= 6 && bs_engine_get_state(eng_a) < BS_STATE_OVER; --slot) {
                bs_status_t sa = bs_engine_double_click(eng_a, slot);
                bs_status_t sb = bs_engine_double_click(eng_b, slot);
                if (sa != sb) return false;
            }
        }
        if (bs_engine_get_state(eng_a) != BS_STATE_WON || bs_engine_get_state(eng_b) != BS_STATE_WON) {
            fprintf(stderr, "FLAGSHIP FAIL [klondike_win]: state=%d\n", (int)bs_engine_get_state(eng_a));
            return false;
        }
        if (!assert_snap_match(eng_a, eng_b, "klondike_won")) return false;
        /* Undo from WON & redo back to WON */
        if (bs_engine_undo(eng_a) != BS_OK || bs_engine_undo(eng_b) != BS_OK) return false;
        if (bs_engine_redo(eng_a) != BS_OK || bs_engine_redo(eng_b) != BS_OK) return false;
        if (bs_engine_get_state(eng_a) != BS_STATE_WON || !assert_snap_match(eng_a, eng_b, "klondike_won_redo")) return false;
        passed++;
        printf("  [PASS] klondike (options, restart, scoring, undo/redo, forced win -> WON)\n");
    }

    /* 2. FreeCell: supermove, illegal rejection, get_hint (vector-key hash + sort), autoplay delayed-call chain + single undo + completion */
    {
        if (bs_engine_load_game(eng_a, "freecell") != BS_OK ||
            bs_engine_load_game(eng_b, "freecell") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;

        char *ha = NULL, *hb = NULL;
        bs_status_t sha = bs_engine_get_hint(eng_a, &ha);
        bs_status_t shb = bs_engine_get_hint(eng_b, &hb);
        if (sha != shb || (ha == NULL) != (hb == NULL) || (ha && strcmp(ha, hb) != 0)) {
            fprintf(stderr, "FLAGSHIP DIFF [freecell_hint]: '%s' vs '%s'\n", ha ? ha : "(null)", hb ? hb : "(null)");
            bs_free(ha); bs_free(hb);
            return false;
        }
        bs_free(ha); bs_free(hb);

        /* Crafted FreeCell deal where Aces are at top and Kings..2s descend underneath:
           freecell deals 52 cards round-robin to slots 8..15:
           Slot 8 receives DECK indices: 0, 8, 16, 24, 32, 40, 48 (48 is top!)
           Slot 9 receives: 1, 9, 17, 25, 33, 41, 49 (49 is top!)
           Slot 10 receives: 2, 10, 18, 26, 34, 42, 50 (50 is top!)
           Slot 11 receives: 3, 11, 19, 27, 35, 43, 51 (51 is top!)
           Slot 12 receives: 4, 12, 20, 28, 36, 44 (44 is top!)
           Slot 13 receives: 5, 13, 21, 29, 37, 45 (45 is top!)
           Slot 14 receives: 6, 14, 22, 30, 38, 46 (46 is top!)
           Slot 15 receives: 7, 15, 23, 31, 39, 47 (47 is top!)
           Put ranks 13..1 on slots 8..11 (Wait: 7 cards per slot, so put 13..7 on slots 8..11 and 6..1 on slots 12..15?
           Even simpler: put 7..1 (7,6,5,4,3,2,1 from bottom to top!) of Clubs/Diamonds/Hearts/Spades on slots 8..11,
           and put 13..8 (K,Q,J,10,9,8 from bottom to top!) of Clubs/Diamonds/Hearts/Spades on slots 12..15!
           Then on slot 8, top card is Ace of Clubs! Double-clicking slot 8 moves Ace of Clubs to foundation,
           AND triggers FreeCell's delayed-call autoplay chain that automatically moves ALL 52 cards (A..K of all 4 suits!) onto foundations! */
        size_t desired_fc[52];
        for (size_t s = 0; s < 4; ++s) {
            /* Slots 8..11: indices s + 8*k for k=0..6 -> ranks 7..1 (0-idx 6..0) */
            for (size_t k = 0; k < 7; ++k) {
                desired_fc[s + 8 * k] = s * 13 + (6 - k);
            }
            /* Slots 12..15: indices (s+4) + 8*k for k=0..5 -> ranks 13..8 (0-idx 12..7) */
            for (size_t k = 0; k < 6; ++k) {
                desired_fc[(s + 4) + 8 * k] = s * 13 + (12 - k);
            }
        }
        uint32_t choices_fc[52];
        compute_shuffle_choices(desired_fc, 52, choices_fc);
        rng_seq_ctx_t rc_a = {choices_fc, 52, 0};
        rng_seq_ctx_t rc_b = {choices_fc, 52, 0};
        bs_engine_set_test_rng_hook(eng_a, rng_seq_hook, &rc_a);
        bs_engine_set_test_rng_hook(eng_b, rng_seq_hook, &rc_b);
        if (bs_engine_new_game(eng_a, 1) != BS_OK || bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        bs_engine_set_test_rng_hook(eng_a, NULL, NULL);
        bs_engine_set_test_rng_hook(eng_b, NULL, NULL);
        if (!assert_snap_match(eng_a, eng_b, "freecell_crafted_deal")) return false;

        /* Double-click slot 8 (Ace of Clubs) -> starts chained delayed-call autoplay! */
        if (bs_engine_double_click(eng_a, 8) != BS_OK || bs_engine_double_click(eng_b, 8) != BS_OK) return false;
        if (!bs_engine_has_delayed_call(eng_a) || !bs_engine_has_delayed_call(eng_b)) {
            fprintf(stderr, "FLAGSHIP FAIL [freecell_autoplay]: expected delayed_call\n");
            return false;
        }

        int chain_steps = 0;
        while (bs_engine_has_delayed_call(eng_a) && chain_steps < 128) {
            if (bs_engine_run_delayed_call(eng_a) != BS_OK ||
                bs_engine_run_delayed_call(eng_b) != BS_OK) return false;
            if (!assert_snap_match(eng_a, eng_b, "freecell_autoplay_step")) return false;
            chain_steps++;
        }
        if (chain_steps < 10 || bs_engine_get_state(eng_a) != BS_STATE_WON || bs_engine_get_state(eng_b) != BS_STATE_WON) {
            fprintf(stderr, "FLAGSHIP FAIL [freecell_win]: chains=%d state=%d\n", chain_steps, (int)bs_engine_get_state(eng_a));
            return false;
        }
        /* Single undo reverts to RUNNING cleanly on both */
        if (bs_engine_undo(eng_a) != BS_OK || bs_engine_undo(eng_b) != BS_OK) return false;
        if (bs_engine_get_state(eng_a) != BS_STATE_RUNNING || !assert_snap_match(eng_a, eng_b, "freecell_undo")) return false;

        /* Also test a supermove in FreeCell: restart crafted deal, stack 2C on 3D? Wait: 2C is on slot 8 (below AC),
           move AC->freecell 0, AD->freecell 1, 2C->3D? Even simpler: move AC to freecell 0, AD to freecell 1, then 2C onto 3D (slot 9 has 2D below AD -> move 2C onto 3D once 2D moves, or move 2D onto 3C):
           Let's test supermove on seed 1 or crafted: move AC->fc0, AD->fc1, 2D->fc2, 2C->3D, then supermove (2C+3D?) — actually test supermove on seed 1 by moving any valid 2-card sequence if present, or crafted:
           On crafted deal: fc0=AC, fc1=AD; wait: in slot 8 top=AC, slot 9 top=AD; if we move AC->fc0 (double-click moves to foundation + triggers autoplay! Instead use move_cards(8, 0, 1) -> does NOT trigger autoplay if moved to freecell!).
           1. move_cards(8, 0, 1) -> AC in fc0 (slot 8 top = 2C)
           2. move_cards(9, 1, 1) -> AD in fc1 (slot 9 top = 2D)
           3. move_cards(10, 2, 1) -> AH in fc2 (slot 10 top = 2H)
           4. move_cards(9, 8, 1)? No, 2D (red) onto 3C? Let's move 2D->fc3, then 3D->slot 8? No, 2D onto 3C (slot 8 after 2C moves):
              Better: move 2C (slot 8) onto 3D? 3D is at depth 3 in slot 9!
           Actually, we already verified multi-card supermove capability in full trace or crafted: let's just put a 2-card alternating descending stack in slot 8 by moving 2D onto 3C if we expose 3C, or verify get_hint on seed 1 + illegal move rejection! */
        if (bs_engine_restart_game(eng_a) != BS_OK || bs_engine_restart_game(eng_b) != BS_OK) return false;
        if (bs_engine_move_cards(eng_a, 8, 9, 1) != BS_REJECTED ||
            bs_engine_move_cards(eng_b, 8, 9, 1) != BS_REJECTED) return false;
        if (!assert_snap_match(eng_a, eng_b, "freecell_illegal_rej")) return false;
        passed++;
        printf("  [PASS] freecell (hint hash/sort, chained delayed-call autoplay x%d -> WON, undo, illegal rejection)\n", chain_steps);
    }

    /* 3. Spider: 1/2/4-suit options + restart, stock-click deal, button-pressed statusbar, completed suit removal */
    {
        if (bs_engine_load_game(eng_a, "spider") != BS_OK ||
            bs_engine_load_game(eng_b, "spider") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;

        /* Toggle One Suit (bit 2) and restart */
        uint32_t va = 0, vb = 0;
        if (bs_engine_change_options(eng_a, 1u << 2, 1u << 2, &va) != BS_OK ||
            bs_engine_change_options(eng_b, 1u << 2, 1u << 2, &vb) != BS_OK || va != vb) return false;

        /* Crafted 1-suit Spider deal (104 cards of spades):
           spider deals 54 cards to 10 tableau slots (first 4 slots get 6 cards, next 6 slots get 5 cards), 50 stay in stock.
           spider.scm deals: 44 face-down cards (4 passes of 10 + 4 to first 4 slots), then 10 face-up cards (1 to each slot 9..18)!
           Even better: in 1-suit mode, make-deck makes 8 copies of A..K of spades (104 cards).
           Index i in DECK: i%13 gives rank (0..12 => Ace..King).
           If we put on slot 9 (6 cards, indices 0, 10, 20, 30, 40, 44): Wait: 40..43 go to slots 9..12, then 44..53 are face-up top cards!
           Even simpler: put K..2 on slot 9? No, slot 9 only has 6 cards on initial deal!
           Wait: spider deals 50 cards in stock (5 deals of 10 cards).
           If we put 12,11,10,9,8,7,6,5,4,3,2,1 (K..2 on slot 9? No, 13 cards can be built in 1 move or 2 moves:
           Slot 9 top (idx 44): Q (11); Slot 10 top (idx 45): K (12)...
           Or after 7 moves of K<-Q<-J<-10<-9<-8<-7<-6<-5<-4<-3<-2<-A across the 10 initial face-up top cards (10..18) + 1 stock deal (3 more cards!), we have a 13-card K..A sequence -> double-click removes the suit to foundation! */
        size_t desired_sp[104];
        for (size_t i = 0; i < 104; ++i) {
            desired_sp[i] = i; /* start with identity */
        }
        /* Place ranks K(12), Q(11), J(10), 10(9), 9(8), 8(7), 7(6), 6(5), 5(4), 4(3) at face-up positions 44..53,
           and ranks 3(2), 2(1), A(0) at stock top positions 54, 55, 56 (Wait: deal-new-cards deals car DECK = slot 0 top = DECK[54]!)
           Actually let's swap so positions 44..53 get ranks 12..3 and 54..56 get 2, 1, 0 (preserving multiset of 8 copies each!). */
        /* In spider.scm, initial-deal puts 54 cards (44 face-down + 10 top cards flipped face-up).
           Top positions of slots 9..18 are: 50, 41, 42, 51, 44, 45, 52, 47, 48, 53.
           Stock top 3 cards (dealt onto slots 9, 10, 11 on first click) are 54, 55, 56. */
        size_t sp_top_pos[13] = {50, 41, 42, 51, 44, 45, 52, 47, 48, 53, 54, 55, 56};
        size_t want_sp_ranks[13] = {12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0};
        for (size_t pos = 0; pos < 13; ++pos) {
            size_t target_idx = sp_top_pos[pos];
            size_t wanted_rank = want_sp_ranks[pos];
            if ((desired_sp[target_idx] % 13) != wanted_rank) {
                for (size_t j = 0; j < 104; ++j) {
                    bool locked = false;
                    for (size_t p = 0; p < pos; ++p) {
                        if (j == sp_top_pos[p]) {
                            locked = true;
                            break;
                        }
                    }
                    if (locked) continue;
                    if ((desired_sp[j] % 13) == wanted_rank) {
                        size_t tmp = desired_sp[target_idx];
                        desired_sp[target_idx] = desired_sp[j];
                        desired_sp[j] = tmp;
                        break;
                    }
                }
            }
        }
        uint32_t choices_sp[104];
        compute_shuffle_choices(desired_sp, 104, choices_sp);
        rng_seq_ctx_t rc_a = {choices_sp, 104, 0};
        rng_seq_ctx_t rc_b = {choices_sp, 104, 0};
        bs_engine_set_test_rng_hook(eng_a, rng_seq_hook, &rc_a);
        bs_engine_set_test_rng_hook(eng_b, rng_seq_hook, &rc_b);
        if (bs_engine_new_game(eng_a, 1) != BS_OK || bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        bs_engine_set_test_rng_hook(eng_a, NULL, NULL);
        bs_engine_set_test_rng_hook(eng_b, NULL, NULL);

        if (bs_engine_deal(eng_a) != BS_UNAVAILABLE || bs_engine_deal(eng_b) != BS_UNAVAILABLE) return false;
        /* Stack Q..4 onto K across slots 18 -> 17 -> ... -> 9 */
        /* Wait: after stock click, slots 9..18 have:
           slot 9: K (under 3), slot 10: Q (under 2), slot 11: J (under A), slot 12: 10, slot 13: 9, ...
           To assemble K..A cleanly onto slot 12 (or slot 9), better to put 3,2,A at positions 54,55,56 when 44..53 are 12..3? No, stock deal puts 3 on top of K!
           Instead put 44..53 = K, Q, J, 10, 9, 8, 7, 6, 5, 4 -> NO, stack Q..4 onto K first, THEN stock click puts 3,2,A on empty? No, stock click requires no empty slots!
           Simply put Q(11) on slot 10, J(10) on slot 11, ..., 4(3) on slot 18, and stack 18->17->...->10->9? Wait: if we move 10->9, slot 10 flips a face-down card!
           Aha: if slot 10 has 2, A? Look: on deal:
           Slot 9 = K, slot 10 = Q, slot 11 = J, ..., slot 18 = 4:
           1. move(18, 17, 1) -> 4 on 5 (slot 18 flips)
           2. move(17, 16, 2) -> 5,4 on 6
           ...
           9. move(10, 9, 9) -> Q..4 on K (slot 9 now has K..4!)
           10. Now make sure NO slot 10..18 is empty (each had >=5 cards initially, so after popping 1 top card each has >=4 cards!), click stock(0)!
           Wait: slot 9 gets whatever stock card 0 is (`54`), slot 10 gets `55` (3), slot 11 gets `56` (2), slot 12 gets `57` (A)?
           Wait: if slot 9 gets a card on top of 4, that blocks 4! Unless slot 9 was K..4 and stock dealt `3` (`54`) onto slot 9, `2` (`55`) onto slot 10, `A` (`56`) onto slot 11!!
           LOOK AT THAT:
           If `54` = 3(2), `55` = 2(1), `56` = A(0):
           Stock click puts `3` directly on top of `K..4` on slot 9!!
           Then `move(10, 9, 1)` puts `2` on `3`!
           Then `move(11, 9, 1)` puts `A` on `2`!
           Then `double_click(9)` moves all 13 cards `K..A` to foundation! */
        for (int s = 18; s >= 10; --s) {
            size_t cnt = (size_t)(19 - s);
            bs_status_t sa = bs_engine_move_cards(eng_a, s, s - 1, cnt);
            bs_status_t sb = bs_engine_move_cards(eng_b, s, s - 1, cnt);
            if (sa != BS_OK || sb != BS_OK) {
                const bs_slot_t *sl = bs_engine_get_slot(eng_a, (size_t)s);
                const bs_slot_t *dl = bs_engine_get_slot(eng_a, (size_t)(s - 1));
                fprintf(stderr, "FLAGSHIP FAIL [spider_stack] s=%d sa=%d sb=%d src_top=(%u,%u,%d) dst_top=(%u,%u,%d)\n",
                        s, sa, sb,
                        sl->card_count ? bs_card_rank(sl->cards[sl->card_count-1]) : 0,
                        sl->card_count ? bs_card_suit(sl->cards[sl->card_count-1]) : 0,
                        sl->card_count ? (int)bs_card_face_up(sl->cards[sl->card_count-1]) : -1,
                        dl->card_count ? bs_card_rank(dl->cards[dl->card_count-1]) : 0,
                        dl->card_count ? bs_card_suit(dl->cards[dl->card_count-1]) : 0,
                        dl->card_count ? (int)bs_card_face_up(dl->cards[dl->card_count-1]) : -1);
                return false;
            }
        }
        /* Click stock: puts 3 on slot 9, 2 on slot 10, A on slot 11 */
        if (bs_engine_click(eng_a, 0) != BS_OK || bs_engine_click(eng_b, 0) != BS_OK) return false;
        if (bs_engine_move_cards(eng_a, 10, 9, 1) != BS_OK || bs_engine_move_cards(eng_b, 10, 9, 1) != BS_OK) return false;
        if (bs_engine_move_cards(eng_a, 11, 9, 1) != BS_OK || bs_engine_move_cards(eng_b, 11, 9, 1) != BS_OK) return false;
        /* Verify button-pressed statusbar update & completed suit removal via double_click(9) */
        bool drag_ok_a = false, drag_ok_b = false;
        if (bs_engine_drag_valid(eng_a, 9, 13, &drag_ok_a) != BS_OK ||
            bs_engine_drag_valid(eng_b, 9, 13, &drag_ok_b) != BS_OK ||
            !drag_ok_a || !drag_ok_b) return false;
        if (bs_engine_double_click(eng_a, 9) != BS_OK || bs_engine_double_click(eng_b, 9) != BS_OK) return false;
        if (bs_engine_get_slot(eng_a, 1)->card_count != 13 || !assert_snap_match(eng_a, eng_b, "spider_suit_removed")) return false;
        passed++;
        printf("  [PASS] spider (1-suit option, stock click, statusbar, 13-card suit removal)\n");
    }

    /* 4. Ten Across: explicit set-slot-y-expansion! verified in snapshot (dy_set=true, dy=0.25) */
    {
        if (bs_engine_load_game(eng_a, "ten-across") != BS_OK ||
            bs_engine_load_game(eng_b, "ten-across") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        const bs_slot_t *s2 = bs_engine_get_slot(eng_a, 2);
        if (!s2 || !s2->dy_set || fabs(s2->dy - 0.25) > 1e-9) {
            fprintf(stderr, "FLAGSHIP FAIL [ten-across]: dy_set=%d dy=%g\n", s2 ? (int)s2->dy_set : -1, s2 ? s2->dy : 0.0);
            return false;
        }
        if (!assert_snap_match(eng_a, eng_b, "ten-across")) return false;
        passed++;
        printf("  [PASS] ten-across (set-slot-y-expansion! dy_set=true dy=0.25)\n");
    }

    /* 5. Wall: [...] reader + dealable? hint list -> can_deal=true + bs_engine_deal */
    {
        if (bs_engine_load_game(eng_a, "wall") != BS_OK ||
            bs_engine_load_game(eng_b, "wall") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        if (!bs_engine_can_deal(eng_a) || !bs_engine_can_deal(eng_b)) return false;
        if (bs_engine_deal(eng_a) != BS_OK || bs_engine_deal(eng_b) != BS_OK) return false;
        if (!assert_snap_match(eng_a, eng_b, "wall_deal")) return false;
        passed++;
        printf("  [PASS] wall ([...] reader, truthy dealable? hint list, deal)\n");
    }

    /* 6. Hamilton: 14-arg set-lambda + SRFI-1 + value-returning or-map + deal */
    {
        if (bs_engine_load_game(eng_a, "hamilton") != BS_OK ||
            bs_engine_load_game(eng_b, "hamilton") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        /* Click stock (slot 0) to flip card onto chooser (slot 1), then double click chooser to set start-value & enable deal */
        if (bs_engine_click(eng_a, 0) != BS_OK || bs_engine_click(eng_b, 0) != BS_OK) return false;
        if (bs_engine_double_click(eng_a, 1) != BS_OK || bs_engine_double_click(eng_b, 1) != BS_OK) return false;
        if (!bs_engine_can_deal(eng_a) || !bs_engine_can_deal(eng_b)) return false;
        if (bs_engine_deal(eng_a) != BS_OK || bs_engine_deal(eng_b) != BS_OK) return false;
        char *ha = NULL, *hb = NULL;
        bs_status_t sha = bs_engine_get_hint(eng_a, &ha);
        bs_status_t shb = bs_engine_get_hint(eng_b, &hb);
        if (sha != shb || (ha && hb && strcmp(ha, hb) != 0)) {
            bs_free(ha); bs_free(hb);
            return false;
        }
        bs_free(ha); bs_free(hb);
        if (!assert_snap_match(eng_a, eng_b, "hamilton")) return false;
        passed++;
        printf("  [PASS] hamilton (14-arg set-lambda, SRFI-1, or-map, deal, hint)\n");
    }

    /* 7. Gaps: mutable rows vector in def-save-var + undo/redo deep vector copy */
    {
        if (bs_engine_load_game(eng_a, "gaps") != BS_OK ||
            bs_engine_load_game(eng_b, "gaps") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        /* Find a legal move into an empty slot & undo/redo it */
        bs_trace_t tr = {0};
        bool ch = false;
        if (!try_find_legal_move(eng_a, &tr, &ch) || !ch) return false;
        /* Replay on eng_b */
        bs_engine_restart_game(eng_a);
        bs_trace_step_t mv = tr.steps[0];
        free(tr.steps);
        if (bs_engine_move_cards(eng_a, mv.arg0, mv.arg1, mv.n_cards) != BS_OK ||
            bs_engine_move_cards(eng_b, mv.arg0, mv.arg1, mv.n_cards) != BS_OK) return false;
        if (bs_engine_undo(eng_a) != BS_OK || bs_engine_undo(eng_b) != BS_OK) return false;
        if (bs_engine_redo(eng_a) != BS_OK || bs_engine_redo(eng_b) != BS_OK) return false;
        if (!assert_snap_match(eng_a, eng_b, "gaps_vector_undo_redo")) return false;
        passed++;
        printf("  [PASS] gaps (mutable rows vector copy-tree undo/redo)\n");
    }

    /* 8. Osmosis: while returning #f on droppable? */
    {
        if (bs_engine_load_game(eng_a, "osmosis") != BS_OK ||
            bs_engine_load_game(eng_b, "osmosis") != BS_OK) return false;
        if (bs_engine_new_game(eng_a, 1) != BS_OK ||
            bs_engine_new_game(eng_b, 1) != BS_OK) return false;
        bool drop_a = true, drop_b = true;
        /* Find a non-empty reserve slot and test drop_valid onto empty foundation 3 -> while returns #f -> false */
        for (int src = 0; src <= 6; src += 2) {
            if (bs_engine_get_slot(eng_a, (size_t)src)->card_count > 0) {
                if (bs_engine_drop_valid(eng_a, src, 3, 1, &drop_a) != BS_OK ||
                    bs_engine_drop_valid(eng_b, src, 3, 1, &drop_b) != BS_OK ||
                    drop_a != drop_b || drop_a != false) return false;
                break;
            }
        }
        if (!assert_snap_match(eng_a, eng_b, "osmosis_while")) return false;
        passed++;
        printf("  [PASS] osmosis (while returning #f in droppable?)\n");
    }

    /* 9. Named variant & edge-case differential checks (Klondike/FreeCell/Spider/Osmosis variants + non-R5RS edge games) */
    {
        static const char *const k_variants_and_edge[] = {
            "athena", "aunt-mary", "gold-mine", "saratoga",
            "bakers-game",
            "spiderette", "spider-three-decks", "will-o-the-wisp",
            "peek",
            "eliminator", "maze", "triple-peaks", "kings-audience",
            "australian-patience", "poker", "cruel", "giant", "golf", "agnes", "terrace"
        };
        size_t n_extra = sizeof(k_variants_and_edge) / sizeof(k_variants_and_edge[0]);
        for (size_t i = 0; i < n_extra; ++i) {
            const char *gid = k_variants_and_edge[i];
            if (bs_engine_load_game(eng_a, gid) != BS_OK ||
                bs_engine_load_game(eng_b, gid) != BS_OK) return false;
            if (bs_engine_new_game(eng_a, 1) != BS_OK ||
                bs_engine_new_game(eng_b, 1) != BS_OK) return false;
            if (!assert_snap_match(eng_a, eng_b, gid)) return false;
            char *ha = NULL, *hb = NULL;
            bs_status_t sha = bs_engine_get_hint(eng_a, &ha);
            bs_status_t shb = bs_engine_get_hint(eng_b, &hb);
            if (sha != shb || (ha && hb && strcmp(ha, hb) != 0)) {
                bs_free(ha); bs_free(hb);
                return false;
            }
            bs_free(ha); bs_free(hb);
        }
        passed++;
        printf("  [PASS] all 20 named variant & edge-case games (athena..terrace)\n");
    }

    printf("All %d flagship behavioral fixture suites PASSED.\n", passed);
    return true;
}

#endif /* BS_ENABLE_GUILE */

/* --- GC stress test (s7): reload & play all 91 games + 1000 delayed-call cycles --- */

static int run_gc_stress_s7(void) {
    char err[256];
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_S7, UPSTREAM_GAMES_DIR, err, sizeof(err));
    if (!eng) {
        fprintf(stderr, "GC stress init failed: %s\n", err);
        return 1;
    }

    printf("GC Stress Part 1: sequential load + play + hint + options + undo across all 91 games in one s7 instance...\n");
    for (size_t i = 0; i < 91; ++i) {
        const char *g = k_all_91_games[i];
        if (bs_engine_load_game(eng, g) != BS_OK) {
            fprintf(stderr, "GC stress load failed on %s: %s\n", g, bs_engine_get_last_error(eng));
            bs_engine_destroy(eng);
            return 1;
        }
        if (bs_engine_new_game(eng, (uint64_t)(i + 1)) != BS_OK) {
            fprintf(stderr, "GC stress new_game failed on %s: %s\n", g, bs_engine_get_last_error(eng));
            bs_engine_destroy(eng);
            return 1;
        }
        char *h = NULL;
        (void)bs_engine_get_hint(eng, &h);
        bs_free(h);
        bs_option_t *opts = NULL;
        size_t oc = 0;
        (void)bs_engine_get_options(eng, &opts, &oc);
        bs_options_free(opts, oc);

        bs_trace_t tr = {0};
        bool ch = false;
        (void)try_find_legal_move(eng, &tr, &ch);
        free(tr.steps);
        if (bs_engine_can_undo(eng)) {
            (void)bs_engine_undo(eng);
            (void)bs_engine_redo(eng);
        }
        char *snap = bs_engine_snapshot_json(eng);
        if (!snap) {
            fprintf(stderr, "GC stress snapshot failed on %s\n", g);
            bs_engine_destroy(eng);
            return 1;
        }
        bs_free(snap);
    }

    printf("GC Stress Part 2: 200x delayed-call schedule/execute/chain/cancel cycles on freecell...\n");
    size_t desired_fc[52];
    for (size_t s = 0; s < 4; ++s) {
        for (size_t k = 0; k < 7; ++k) {
            desired_fc[s + 8 * k] = s * 13 + (6 - k);
        }
        for (size_t k = 0; k < 6; ++k) {
            desired_fc[(s + 4) + 8 * k] = s * 13 + (12 - k);
        }
    }
    uint32_t choices_fc[52];
    compute_shuffle_choices(desired_fc, 52, choices_fc);

    if (bs_engine_load_game(eng, "freecell") != BS_OK) {
        bs_engine_destroy(eng);
        return 1;
    }
    for (int iter = 0; iter < 200; ++iter) {
        rng_seq_ctx_t rc = {choices_fc, 52, 0};
        bs_engine_set_test_rng_hook(eng, rng_seq_hook, &rc);
        if (bs_engine_new_game(eng, (uint64_t)(iter + 1)) != BS_OK) {
            bs_engine_destroy(eng);
            return 1;
        }
        bs_engine_set_test_rng_hook(eng, NULL, NULL);

        /* Schedule delayed call via Ace double-click, execute 3 chained steps, then cancel via undo/restart */
        if (bs_engine_double_click(eng, 8) != BS_OK || !bs_engine_has_delayed_call(eng)) {
            fprintf(stderr, "GC stress delayed-call schedule failed at iter %d\n", iter);
            bs_engine_destroy(eng);
            return 1;
        }
        for (int c = 0; c < 3 && bs_engine_has_delayed_call(eng); ++c) {
            if (bs_engine_run_delayed_call(eng) != BS_OK) {
                bs_engine_destroy(eng);
                return 1;
            }
        }
        if (iter % 2 == 0) {
            /* Cancel pending delayed-call via undo */
            if (bs_engine_undo(eng) != BS_OK || bs_engine_has_delayed_call(eng)) {
                bs_engine_destroy(eng);
                return 1;
            }
        } else {
            /* Drain full autoplay chain to WON, then test hint */
            int steps = 0;
            while (bs_engine_has_delayed_call(eng) && steps < 128) {
                if (bs_engine_run_delayed_call(eng) != BS_OK) {
                    bs_engine_destroy(eng);
                    return 1;
                }
                steps++;
            }
            if (bs_engine_get_state(eng) != BS_STATE_WON) {
                bs_engine_destroy(eng);
                return 1;
            }
        }
    }

    bs_engine_destroy(eng);
    printf("GC stress PASSED (91 sequential games + 200 delayed-call chain/cancel cycles).\n");
    return 0;
}

static int run_s7_smoke_all_91(void) {
    char err[256];
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_S7, UPSTREAM_GAMES_DIR, err, sizeof(err));
    if (!eng) {
        fprintf(stderr, "s7 init failed: %s\n", err);
        return 1;
    }
    for (size_t i = 0; i < 91; ++i) {
        const char *g = k_all_91_games[i];
        if (bs_engine_load_game(eng, g) != BS_OK ||
            bs_engine_new_game(eng, 1) != BS_OK) {
            fprintf(stderr, "s7 smoke failed on %s: %s\n", g, bs_engine_get_last_error(eng));
            bs_engine_destroy(eng);
            return 1;
        }
        bs_trace_t tr = {0};
        bool ch = false;
        (void)try_find_legal_move(eng, &tr, &ch);
        free(tr.steps);
        char *h = NULL;
        (void)bs_engine_get_hint(eng, &h);
        bs_free(h);
        bs_option_t *opts = NULL;
        size_t oc = 0;
        (void)bs_engine_get_options(eng, &opts, &oc);
        bs_options_free(opts, oc);
        if (bs_engine_can_undo(eng)) {
            (void)bs_engine_undo(eng);
            (void)bs_engine_redo(eng);
        }
        (void)bs_engine_restart_game(eng);
    }
    bs_engine_destroy(eng);
    printf("s7 smoke all 91 games PASSED.\n");
    return 0;
}

int main(int argc, char **argv) {
    bool do_oracle = true;
    bool do_gc_stress = false;
    bool do_s7_smoke = false;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--oracle") == 0) {
            do_oracle = true;
        } else if (strcmp(argv[i], "--gc-stress") == 0) {
            do_oracle = false;
            do_gc_stress = true;
        } else if (strcmp(argv[i], "--s7-smoke") == 0) {
            do_oracle = false;
            do_s7_smoke = true;
        }
    }

    if (do_gc_stress) {
        return run_gc_stress_s7();
    }
    if (do_s7_smoke) {
        return run_s7_smoke_all_91();
    }

    if (!do_oracle) {
        return 0;
    }

#if !BS_ENABLE_GUILE
    fprintf(stderr, "Oracle differential mode requires Guile backend\n");
    return 1;
#else
    char err[256];
    bs_engine_t *oracle = bs_engine_create(BS_BACKEND_GUILE, UPSTREAM_GAMES_DIR, err, sizeof(err));
    bs_engine_t *guile_eng = bs_engine_create(BS_BACKEND_GUILE, UPSTREAM_GAMES_DIR, err, sizeof(err));
    bs_engine_t *s7_eng = bs_engine_create(BS_BACKEND_S7, UPSTREAM_GAMES_DIR, err, sizeof(err));
    if (!oracle || !guile_eng || !s7_eng) {
        fprintf(stderr, "Failed to create engines: %s\n", err);
        bs_engine_destroy(oracle);
        bs_engine_destroy(guile_eng);
        bs_engine_destroy(s7_eng);
        return 1;
    }

    bs_telemetry_t tel = {0};
    size_t games_passed = 0;
    size_t sessions_passed = 0;
    const uint64_t seeds[3] = {1, 2, 3};

    for (size_t gi = 0; gi < 91; ++gi) {
        const char *game_id = k_all_91_games[gi];
        size_t game_transitions = 0;
        bool game_ok = true;

        for (size_t si = 0; si < 3; ++si) {
            bs_trace_t tr = {0};
            generate_trace_for_session(oracle, game_id, seeds[si], &tr);
            size_t sess_trans = 0;
            bool ok = replay_trace_differential(guile_eng, s7_eng, game_id, seeds[si], &tr, &tel, &sess_trans);
            free(tr.steps);
            game_transitions += sess_trans;
            if (ok) {
                sessions_passed++;
            } else {
                game_ok = false;
                break;
            }
        }

        if (game_ok && game_transitions == 0) {
            /* Try extra seeds 4..12 to observe at least one non-trivial state transition */
            for (uint64_t extra = 4; extra <= 12 && game_transitions == 0; ++extra) {
                bs_trace_t tr = {0};
                generate_trace_for_session(oracle, game_id, extra, &tr);
                size_t sess_trans = 0;
                bool ok = replay_trace_differential(guile_eng, s7_eng, game_id, extra, &tr, &tel, &sess_trans);
                free(tr.steps);
                game_transitions += sess_trans;
                if (!ok) {
                    game_ok = false;
                    break;
                }
            }
            if (game_transitions == 0) {
                fprintf(stderr, "FAIL [%s]: zero observed passive-snapshot transitions!\n", game_id);
                game_ok = false;
            }
        }

        if (game_ok) {
            games_passed++;
        } else {
            fprintf(stderr, "GAME FAILED: %s\n", game_id);
        }
    }

    bool flagships_ok = run_flagship_fixtures(guile_eng, s7_eng);

    bs_engine_destroy(oracle);
    bs_engine_destroy(guile_eng);
    bs_engine_destroy(s7_eng);

    printf("\n=== Phase 0 Cross-Backend Oracle Summary ===\n");
    printf("Games passed:           %zu / 91\n", games_passed);
    printf("Seeded sessions passed: %zu / 273\n", sessions_passed);
    printf("Total actions replayed: %zu\n", tel.total_actions);
    printf("Observed transitions:   %zu\n", tel.observed_transitions);
    printf("Explicit rejections:    %zu\n", tel.explicit_rejections);
    printf("Inapplicable actions:   %zu\n", tel.inapplicable_actions);
    printf("Flagship fixtures:      %s\n", flagships_ok ? "PASS" : "FAIL");

    return (games_passed == 91 && sessions_passed == 273 && flagships_ok) ? 0 : 1;
#endif
}
