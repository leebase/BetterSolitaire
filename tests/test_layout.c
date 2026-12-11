#include "bs_catalog.h"
#include "bs_engine.h"
#include "bs_layout.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef UPSTREAM_GAMES_DIR
#define UPSTREAM_GAMES_DIR "upstream/aisleriot/games"
#endif

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            fprintf(stderr, "CHECK FAILED (%s:%d): %s\n", __FILE__, __LINE__, #expr); \
            abort();                                                                \
        }                                                                           \
    } while (0)

static void check_rect_in_bounds(bs_rect_t r, double vw, double vh, const char *ctx) {
    if (!isfinite(r.x) || !isfinite(r.y) || !isfinite(r.w) || !isfinite(r.h) ||
        r.w <= 0.0 || r.h <= 0.0 ||
        r.x < -1e-6 || r.y < -1e-6 ||
        (r.x + r.w) > (vw + 1e-6) || (r.y + r.h) > (vh + 1e-6)) {
        fprintf(stderr, "FAIL [%s]: rect=(%.3f, %.3f, %.3f, %.3f) outside (%.1f, %.1f)\n",
                ctx, r.x, r.y, r.w, r.h, vw, vh);
        abort();
    }
}

static void check_layout_invariants(const bs_board_layout_t *layout, const char *ctx) {
    CHECK(isfinite(layout->card_w) && layout->card_w > 0.0);
    CHECK(isfinite(layout->card_h) && layout->card_h > 0.0);
    for (size_t i = 0; i < layout->slot_count; ++i) {
        const bs_layout_slot_t *ls = &layout->slots[i];
        CHECK(ls->slot_index == i);
        if (!ls->visible) {
            CHECK(ls->visible_count == 0);
            continue;
        }
        check_rect_in_bounds(ls->slot_rect, layout->view_w, layout->view_h, ctx);
        check_rect_in_bounds(ls->bounds_rect, layout->view_w, layout->view_h, ctx);
        for (size_t k = 0; k < ls->visible_count; ++k) {
            check_rect_in_bounds(ls->cards[k].rect, layout->view_w, layout->view_h, ctx);
        }
    }
}

static void test_catalog(void) {
    CHECK(bs_catalog_count() == 91u);
    CHECK(bs_catalog_contains("klondike"));
    CHECK(bs_catalog_contains("freecell"));
    CHECK(bs_catalog_contains("spider"));
    CHECK(!bs_catalog_contains("nonexistent-game"));

    char buf[128];
    bs_catalog_format_display_name("freecell", buf, sizeof(buf));
    CHECK(strcmp(buf, "FreeCell") == 0);
    bs_catalog_format_display_name("auld-lang-syne", buf, sizeof(buf));
    CHECK(strcmp(buf, "Auld Lang Syne") == 0);
    bs_catalog_format_display_name("ten-across", buf, sizeof(buf));
    CHECK(strcmp(buf, "Ten Across") == 0);
    printf("PASS: catalog (91 games + display names)\n");
}

static void test_all_91_games(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;
    const double sizes[3][3] = {
        {1280.0, 800.0, 24.0},
        {800.0, 560.0, 18.0},
        {800.0, 460.0, 18.0}
    };

    size_t non_identity_ids = 0;
    size_t fractional_slots = 0;

    for (size_t gi = 0; gi < bs_catalog_count(); ++gi) {
        const char *gid = bs_catalog_game_id(gi);
        CHECK(bs_engine_load_game(eng, gid) == BS_OK);
        CHECK(bs_engine_new_game(eng, 1000u + (uint64_t)gi) == BS_OK);

        for (size_t si = 0; si < 3; ++si) {
            double vw = sizes[si][0];
            double vh = sizes[si][1];
            double min_cw = sizes[si][2];
            CHECK(bs_layout_compute(&layout, eng, vw, vh, aspect, -1, 0));

            char ctx[128];
            snprintf(ctx, sizeof(ctx), "%s@%.0fx%.0f", gid, vw, vh);
            check_layout_invariants(&layout, ctx);
            if (layout.card_w < min_cw) {
                fprintf(stderr, "FAIL [%s]: card_w=%.2f < minimum %.2f\n", ctx, layout.card_w, min_cw);
                abort();
            }

            if (si == 0) {
                size_t visible_slots = 0;
                for (size_t s = 0; s < layout.slot_count; ++s) {
                    const bs_slot_t *es = bs_engine_get_slot(eng, s);
                    CHECK(layout.slots[s].slot_id == es->id);
                    if (layout.slots[s].visible) {
                        visible_slots++;
                    }
                    if ((size_t)es->id != s) {
                        non_identity_ids++;
                    }
                    if (fabs(es->x - round(es->x)) > 1e-6 || fabs(es->y - round(es->y)) > 1e-6) {
                        fractional_slots++;
                    }
                }
                CHECK(visible_slots > 0);
            }
        }
    }

    CHECK(fractional_slots > 0);
    printf("PASS: all 91 games at 1280x800, 800x560, and 800x460 (fractional_slots=%zu, non_identity_ids=%zu)\n",
           fractional_slots, non_identity_ids);
    bs_layout_free(&layout);
}

static void test_fourteen_offboard_slot_layout(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    CHECK(bs_engine_load_game(eng, "fourteen") == BS_OK);
    CHECK(bs_engine_new_game(eng, 42u) == BS_OK);
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    check_layout_invariants(&layout, "fourteen@1280x800");

    CHECK(layout.card_w > 80.0);
    CHECK(layout.card_h > 110.0);

    size_t visible_count = 0;
    for (size_t i = 0; i < layout.slot_count; ++i) {
        if (layout.slots[i].visible) {
            visible_count++;
        }
    }
    CHECK(visible_count == 12u);

    const bs_layout_slot_t *deck = bs_layout_find_slot_by_id(&layout, 12);
    CHECK(deck != NULL);
    CHECK(!deck->visible);
    CHECK(deck->visible_count == 0);

    /* Ensure hit-test at (0, 0) cannot return off-board slot 12. */
    bs_hit_result_t hit = bs_layout_hit_test(&layout, 0.0, 0.0);
    CHECK(!hit.hit || hit.slot_id != 12);

    double card_w = layout.card_w;
    bs_layout_free(&layout);
    printf("PASS: fourteen off-board deck ignored (card_w=%.2f > 80.0)\n", card_w);
}

static void test_klondike_draw3_and_hits(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    CHECK(bs_engine_load_game(eng, "klondike") == BS_OK);
    /* Ensure draw-3 mode (Three card deals is option bit 0 -> check options). */
    bs_option_t *opts = NULL;
    size_t opt_count = 0;
    CHECK(bs_engine_get_options(eng, &opts, &opt_count) == BS_OK);
    uint32_t draw3_bit = 0;
    for (size_t i = 0; i < opt_count; ++i) {
        if (strstr(opts[i].display_name, "Three") != NULL) {
            draw3_bit = opts[i].bit;
            break;
        }
    }
    bs_options_free(opts, opt_count);
    CHECK(draw3_bit != 0);
    uint32_t new_val = 0;
    CHECK(bs_engine_change_options(eng, draw3_bit, draw3_bit, &new_val) == BS_OK);
    CHECK(bs_engine_new_game(eng, 42u) == BS_OK);

    /* Deal from stock twice -> waste should have 6 cards, visible_count == 3. */
    CHECK(bs_engine_click(eng, 0) == BS_OK);
    CHECK(bs_engine_click(eng, 0) == BS_OK);

    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    check_layout_invariants(&layout, "klondike-draw3");

    const bs_layout_slot_t *waste = bs_layout_find_slot_by_id(&layout, 1);
    CHECK(waste != NULL);
    CHECK(waste->total_cards == 6u);
    CHECK(waste->visible_count == 3u);
    CHECK(waste->first_visible == 3u);
    CHECK(waste->step_x > 1.0);
    CHECK(waste->cards[2].card_index == 5u);

    /* Hit test top card of waste. */
    bs_rect_t top_r = waste->cards[2].rect;
    bs_hit_result_t hit = bs_layout_hit_test(&layout, top_r.x + top_r.w * 0.5, top_r.y + top_r.h * 0.5);
    CHECK(hit.hit && hit.slot_id == 1 && hit.card_index == 5);

    bs_layout_free(&layout);
    printf("PASS: klondike draw-3 waste fan & hit-test\n");
}

static void test_ten_across_dy_and_fractional(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    CHECK(bs_engine_load_game(eng, "ten-across") == BS_OK);
    CHECK(bs_engine_new_game(eng, 7u) == BS_OK);
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    check_layout_invariants(&layout, "ten-across");

    const bs_layout_slot_t *tab = bs_layout_find_slot_by_id(&layout, 2);
    CHECK(tab != NULL && tab->visible_count > 1);
    /* Ten Across explicitly sets dy = 0.25 */
    CHECK(fabs(tab->step_y - 0.25 * layout.card_h) < 1e-6);

    /* Fractional coordinates check on bakers-dozen or clock or royal-east */
    CHECK(bs_engine_load_game(eng, "clock") == BS_OK);
    CHECK(bs_engine_new_game(eng, 7u) == BS_OK);
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    check_layout_invariants(&layout, "clock");

    /* Verify two slots with different fractional x/y yield distinct pixel positions. */
    const bs_slot_t *s0 = bs_engine_get_slot(eng, 0);
    const bs_slot_t *s1 = bs_engine_get_slot(eng, 1);
    CHECK(s0 && s1);
    if (fabs(s0->x - s1->x) > 1e-4) {
        CHECK(fabs(layout.slots[0].slot_rect.x - layout.slots[1].slot_rect.x) > 1.0);
    }

    bs_layout_free(&layout);
    printf("PASS: ten-across dy=0.25 & fractional coordinates\n");
}

static void test_golf_horizontal_fan(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    CHECK(bs_engine_load_game(eng, "golf") == BS_OK);
    CHECK(bs_engine_new_game(eng, 99u) == BS_OK);

    /* Click stock repeatedly to push many cards onto waste (partially-expanded right 26). */
    for (int i = 0; i < 16; ++i) {
        bs_status_t st = bs_engine_click(eng, 0);
        if (st != BS_OK && st != BS_REJECTED) {
            break;
        }
    }

    CHECK(bs_layout_compute(&layout, eng, 800.0, 460.0, aspect, -1, 0));
    check_layout_invariants(&layout, "golf-800x460");
    const bs_layout_slot_t *waste = bs_layout_find_slot_by_id(&layout, 1);
    CHECK(waste != NULL && waste->visible_count >= 16);
    CHECK(waste->bounds_rect.x + waste->bounds_rect.w <= 800.0 + 1e-6);

    bs_layout_free(&layout);
    printf("PASS: golf horizontal fan clamped at 800x460\n");
}

static void test_treize_same_pile_and_hidden_suffix(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    CHECK(bs_engine_load_game(eng, "treize") == BS_OK);
    CHECK(bs_engine_new_game(eng, 123u) == BS_OK);

    /* Deal from stock twice so slot 1 has 1 card and slot 2 has >= 2 cards (or click 3 times). */
    for (int i = 0; i < 4; ++i) {
        (void)bs_engine_click(eng, 0);
    }

    const bs_slot_t *es2 = NULL;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        if (s && s->id == 2) {
            es2 = s;
            break;
        }
    }
    CHECK(es2 != NULL && es2->card_count >= 2);

    /* Layout with top card of slot 2 hidden (simulating dragging top card of slot 2). */
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, 2, 1));
    check_layout_invariants(&layout, "treize-hidden");

    const bs_layout_slot_t *ls2 = bs_layout_find_slot_by_id(&layout, 2);
    CHECK(ls2 != NULL);
    CHECK(ls2->effective_cards == es2->card_count - 1u);
    CHECK(ls2->visible_count == ls2->effective_cards);
    const bs_layout_card_t *top_under = &ls2->cards[ls2->visible_count - 1u];
    CHECK(top_under->card_index == es2->card_count - 2u);

    /* Hit test at center of top exposed card on slot 2 should return the underlying card, NOT -1. */
    bs_rect_t under_r = top_under->rect;
    bs_hit_result_t hit = bs_layout_hit_test(&layout, under_r.x + under_r.w * 0.5, under_r.y + under_r.h * 0.5);
    CHECK(hit.hit && hit.slot_id == 2 && hit.card_index == (int)(es2->card_count - 2u));

    /* Find drop candidates using lead rect over slot 2: slot 2 MUST remain eligible! */
    bs_drop_candidate_t cands[8];
    size_t nc = bs_layout_find_drop_candidates(&layout, under_r, cands, 8);
    CHECK(nc >= 1 && cands[0].slot_id == 2);

    bs_layout_free(&layout);
    printf("PASS: treize same-pile drop eligibility & hidden suffix\n");
}

static void test_card_over_empty_slot_priority_and_non_identity_id(void) {
    /* Verify synthetic layout invariants directly on a crafted bs_board_layout_t:
       slot_index 0 has slot_id 10 (expanded down, card 0 overlaps slot_index 1's empty placeholder at slot_id 20). */
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    layout.view_w = 800.0;
    layout.view_h = 560.0;
    layout.card_w = 80.0;
    layout.card_h = 112.0;
    layout.slot_count = 2;
    layout.slot_capacity = 2;
    layout.slots = (bs_layout_slot_t *)calloc(2, sizeof(bs_layout_slot_t));
    layout.card_capacity = 2;
    layout.cards = (bs_layout_card_t *)calloc(2, sizeof(bs_layout_card_t));
    CHECK(layout.slots != NULL && layout.cards != NULL);

    /* Slot index 0 -> slot_id 10 (2 visible cards stepping down into y=100..250). */
    layout.slots[0].slot_index = 0;
    layout.slots[0].slot_id = 10;
    layout.slots[0].visible = true;
    layout.slots[0].slot_rect = (bs_rect_t){100, 50, 80, 112};
    layout.slots[0].bounds_rect = (bs_rect_t){100, 50, 80, 162};
    layout.slots[0].visible_count = 2;
    layout.slots[0].cards = &layout.cards[0];
    layout.cards[0] = (bs_layout_card_t){0, bs_card_make(5, 0, true), {100, 50, 80, 112}};
    layout.cards[1] = (bs_layout_card_t){1, bs_card_make(4, 1, true), {100, 100, 80, 112}};

    /* Slot index 1 -> slot_id 20 (empty placeholder at {100, 150, 80, 112}, overlapping cards[1]). */
    layout.slots[1].slot_index = 1;
    layout.slots[1].slot_id = 20;
    layout.slots[1].visible = true;
    layout.slots[1].slot_rect = (bs_rect_t){100, 150, 80, 112};
    layout.slots[1].bounds_rect = (bs_rect_t){100, 150, 80, 112};
    layout.slots[1].visible_count = 0;
    layout.slots[1].cards = NULL;

    /* Click in overlap region (140, 180): inside BOTH card 1 of slot 10 AND empty slot 20.
       Must hit card 1 of slot_id 10 (slot_index 0), NOT empty slot 20! */
    bs_hit_result_t hit = bs_layout_hit_test(&layout, 140.0, 180.0);
    CHECK(hit.hit);
    CHECK(hit.slot_index == 0);
    CHECK(hit.slot_id == 10);
    CHECK(hit.card_index == 1);

    /* Click below card 1 in empty slot 20's bottom region (140, 240): must hit empty slot 20. */
    hit = bs_layout_hit_test(&layout, 140.0, 240.0);
    CHECK(hit.hit);
    CHECK(hit.slot_index == 1);
    CHECK(hit.slot_id == 20);
    CHECK(hit.card_index == -1);

    bs_layout_free(&layout);
    printf("PASS: card-over-empty-slot priority & slot_index != slot_id\n");
}

static size_t perform_accepted_actions(bs_engine_t *eng, size_t max_actions) {
    size_t accepted = 0;
    for (size_t step = 0; step < max_actions * 4u && accepted < max_actions; ++step) {
        bool did_step = false;
        size_t sc = bs_engine_get_slot_count(eng);

        /* 1. Try legal card moves first so tableau/foundation piles mutate richly. */
        for (size_t i = 0; i < sc && !did_step; ++i) {
            const bs_slot_t *src = bs_engine_get_slot(eng, i);
            if (!src || src->card_count == 0) continue;
            bool drag_ok = false;
            if (bs_engine_drag_valid(eng, src->id, 1, &drag_ok) != BS_OK || !drag_ok) continue;
            for (size_t j = 0; j < sc && !did_step; ++j) {
                if (i == j) continue;
                const bs_slot_t *dst = bs_engine_get_slot(eng, j);
                if (!dst) continue;
                bool drop_ok = false;
                if (bs_engine_drop_valid(eng, src->id, dst->id, 1, &drop_ok) == BS_OK && drop_ok) {
                    if (bs_engine_move_cards(eng, src->id, dst->id, 1) == BS_OK) {
                        accepted++;
                        did_step = true;
                    }
                }
            }
        }

        /* 2. Try clicking stock/slots. */
        for (size_t i = 0; i < sc && !did_step; ++i) {
            const bs_slot_t *s = bs_engine_get_slot(eng, i);
            if (!s) continue;
            if (bs_engine_click(eng, s->id) == BS_OK) {
                accepted++;
                did_step = true;
            }
        }

        /* 3. Try deal if dealable. */
        if (!did_step && (bs_engine_get_features(eng) & BS_FEATURE_DEALABLE) != 0 && bs_engine_can_deal(eng)) {
            if (bs_engine_deal(eng) == BS_OK) {
                accepted++;
                did_step = true;
            }
        }

        /* 4. Try double-click as fallback. */
        for (size_t i = 0; i < sc && !did_step; ++i) {
            const bs_slot_t *s = bs_engine_get_slot(eng, i);
            if (!s) continue;
            if (bs_engine_double_click(eng, s->id) == BS_OK) {
                accepted++;
                did_step = true;
            }
        }

        while (bs_engine_has_delayed_call(eng)) {
            if (bs_engine_run_delayed_call(eng) != BS_OK) break;
        }
        if (!did_step) {
            break;
        }
    }
    return accepted;
}

static void test_complex_post_move_fixtures(bs_engine_t *eng) {
    static const char *const kFixtures[] = {
        "spider-three-decks",
        "gay-gordons",
        "ten-across",
        "golf",
        "fourteen",
        "wall",
        "plait",
        "camelot",
        "klondike"
    };
    const double sizes[3][3] = {
        {1280.0, 800.0, 24.0},
        {1024.0, 700.0, 20.0},
        {800.0, 460.0, 18.0}
    };

    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    for (size_t fi = 0; fi < sizeof(kFixtures) / sizeof(kFixtures[0]); ++fi) {
        const char *gid = kFixtures[fi];
        size_t total_accepted = 0;

        for (uint64_t seed = 1; seed <= 30; ++seed) {
            CHECK(bs_engine_load_game(eng, gid) == BS_OK);
            if (strcmp(gid, "klondike") == 0) {
                bs_option_t *opts = NULL;
                size_t opt_count = 0;
                CHECK(bs_engine_get_options(eng, &opts, &opt_count) == BS_OK);
                uint32_t draw3_bit = 0;
                for (size_t i = 0; i < opt_count; ++i) {
                    if (opts[i].display_name && strstr(opts[i].display_name, "Three") != NULL) {
                        draw3_bit = opts[i].bit;
                        break;
                    }
                }
                bs_options_free(opts, opt_count);
                CHECK(draw3_bit != 0);
                uint32_t new_val = 0;
                CHECK(bs_engine_change_options(eng, draw3_bit, draw3_bit, &new_val) == BS_OK);
            }
            CHECK(bs_engine_new_game(eng, seed) == BS_OK);
            total_accepted = perform_accepted_actions(eng, 6);
            if (total_accepted >= 1u) {
                break;
            }
        }
        CHECK(total_accepted >= 1u);

        for (size_t si = 0; si < 3; ++si) {
            double vw = sizes[si][0];
            double vh = sizes[si][1];
            double min_cw = sizes[si][2];
            CHECK(bs_layout_compute(&layout, eng, vw, vh, aspect, -1, 0));

            char ctx[128];
            snprintf(ctx, sizeof(ctx), "post-move:%s@%.0fx%.0f", gid, vw, vh);
            check_layout_invariants(&layout, ctx);
            if (layout.card_w < min_cw) {
                fprintf(stderr, "FAIL [%s]: card_w=%.2f < min %.2f\n", ctx, layout.card_w, min_cw);
                abort();
            }
        }
        printf("PASS: post-move complex fixture %-19s (accepted_actions=%zu, 1280x800/1024x700/800x460, card_w@800=%.2f)\n",
               gid, total_accepted, layout.card_w);
    }

    bs_layout_free(&layout);
}

static void test_keyboard_focus_navigation(bs_engine_t *eng) {
    bs_board_layout_t layout;
    bs_layout_init(&layout);
    const double aspect = 240.0 / 336.0;

    /* 1. Klondike: intra-slot vertical fan, same-row preference across gap, empty slot, edge clamping, revalidation. */
    CHECK(bs_engine_load_game(eng, "klondike") == BS_OK);
    CHECK(bs_engine_new_game(eng, 42u) == BS_OK);
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));

    int sid = -1, cidx = -1;
    CHECK(bs_layout_nav_move(&layout, -1, -1, BS_NAV_RIGHT, &sid, &cidx));
    CHECK(sid == 0 && cidx >= 0);

    /* Clamping at left edge of Stock (slot 0). */
    int nsid = -1, ncidx = -1;
    CHECK(bs_layout_nav_move(&layout, sid, cidx, BS_NAV_LEFT, &nsid, &ncidx));
    CHECK(nsid == 0 && ncidx == cidx);

    /* Right from Stock (x=0,y=0) -> Waste (x=1,y=0, currently empty -> card_index=-1). */
    CHECK(bs_layout_nav_move(&layout, 0, cidx, BS_NAV_RIGHT, &nsid, &ncidx));
    CHECK(nsid == 1 && ncidx == -1);

    /* Right from Waste (x=1,y=0) jumps gap (x=2,y=0) to Foundation 0 (x=3,y=0), NOT diagonal Tableau 2 (x=2,y=1)! */
    CHECK(bs_layout_nav_move(&layout, 1, -1, BS_NAV_RIGHT, &nsid, &ncidx));
    CHECK(nsid == 2 && ncidx == -1);

    /* Down from Stock (slot 0) -> Tableau 0 (slot 6) top card. */
    CHECK(bs_layout_nav_move(&layout, 0, cidx, BS_NAV_DOWN, &nsid, &ncidx));
    CHECK(nsid == 6 && ncidx == 0);

    /* Deal cards to Waste and move card to make a multi-card visible tableau or test Golf horizontal fan. */
    CHECK(bs_engine_click(eng, 0) == BS_OK);
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    /* Revalidate focus on Waste when Waste transitioned from empty (-1) to 1 card (0). */
    CHECK(bs_layout_revalidate_focus(&layout, 1, -1, &nsid, &ncidx));
    CHECK(nsid == 1 && ncidx == 0);

    /* 2. Golf: horizontal fan intra-slot LEFT/RIGHT on waste + vertical down-expanded tableau. */
    CHECK(bs_engine_load_game(eng, "golf") == BS_OK);
    CHECK(bs_engine_new_game(eng, 99u) == BS_OK);
    for (int i = 0; i < 4; ++i) {
        CHECK(bs_engine_click(eng, 0) == BS_OK);
    }
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    const bs_layout_slot_t *gw = bs_layout_find_slot_by_id(&layout, 1);
    CHECK(gw != NULL && gw->visible_count >= 4);
    int top_w = (int)gw->cards[gw->visible_count - 1u].card_index;
    CHECK(bs_layout_nav_move(&layout, 1, top_w, BS_NAV_LEFT, &nsid, &ncidx));
    CHECK(nsid == 1 && ncidx == top_w - 1);
    CHECK(bs_layout_nav_move(&layout, 1, ncidx, BS_NAV_RIGHT, &nsid, &ncidx));
    CHECK(nsid == 1 && ncidx == top_w);

    /* Down into Golf tableau column 0 (slot 2) has 5 visible cards (0..4): UP steps card-by-card 4 -> 3 -> 2 -> 1 -> 0 -> jumps up! */
    const bs_layout_slot_t *gt = bs_layout_find_slot_by_id(&layout, 2);
    CHECK(gt != NULL && gt->visible_count == 5u);
    CHECK(bs_layout_nav_move(&layout, 2, 4, BS_NAV_UP, &nsid, &ncidx));
    CHECK(nsid == 2 && ncidx == 3);
    CHECK(bs_layout_nav_move(&layout, 2, 3, BS_NAV_UP, &nsid, &ncidx));
    CHECK(nsid == 2 && ncidx == 2);
    CHECK(bs_layout_nav_move(&layout, 2, 2, BS_NAV_DOWN, &nsid, &ncidx));
    CHECK(nsid == 2 && ncidx == 3);
    /* From top-most visible card (0), UP exits slot 2 to top row (Stock 0). */
    CHECK(bs_layout_nav_move(&layout, 2, 0, BS_NAV_UP, &nsid, &ncidx));
    CHECK(nsid == 0);

    /* 3. Fourteen: off-board slot 12 is ignored on revalidate and nav_move. */
    CHECK(bs_engine_load_game(eng, "fourteen") == BS_OK);
    CHECK(bs_engine_new_game(eng, 42u) == BS_OK);
    CHECK(bs_layout_compute(&layout, eng, 1280.0, 800.0, aspect, -1, 0));
    CHECK(bs_layout_revalidate_focus(&layout, 12, 0, &nsid, &ncidx));
    CHECK(nsid >= 0 && nsid != 12);
    CHECK(bs_layout_nav_move(&layout, 12, 0, BS_NAV_RIGHT, &nsid, &ncidx));
    CHECK(nsid >= 0 && nsid != 12);
    /* Traverse all directions across fourteen slots; slot 12 must never be visited. */
    for (int s = 0; s < 12; ++s) {
        for (int d = 0; d < 4; ++d) {
            CHECK(bs_layout_nav_move(&layout, s, 0, (bs_nav_dir_t)d, &nsid, &ncidx));
            CHECK(nsid >= 0 && nsid != 12);
        }
    }

    bs_layout_free(&layout);

    /* 4. Synthetic non-identity slot_id != slot_index + equidistant slot_id tie-breaking + hidden/partial card revalidation. */
    bs_board_layout_t synth;
    bs_layout_init(&synth);
    synth.view_w = 800.0;
    synth.view_h = 600.0;
    synth.card_w = 80.0;
    synth.card_h = 112.0;
    synth.slot_count = 3;
    synth.slot_capacity = 3;
    synth.slots = (bs_layout_slot_t *)calloc(3, sizeof(bs_layout_slot_t));
    synth.card_capacity = 4;
    synth.cards = (bs_layout_card_t *)calloc(4, sizeof(bs_layout_card_t));
    CHECK(synth.slots && synth.cards);

    /* slot_index 0 -> slot_id 50 at x=100, y=100 (partial_down showing card_index 2..3) */
    synth.slots[0].slot_index = 0;
    synth.slots[0].slot_id = 50;
    synth.slots[0].expansion_mode = BS_EXPAND_PARTIAL_DOWN;
    synth.slots[0].visible = true;
    synth.slots[0].slot_rect = (bs_rect_t){100, 100, 80, 112};
    synth.slots[0].bounds_rect = (bs_rect_t){100, 100, 80, 132};
    synth.slots[0].total_cards = 4;
    synth.slots[0].effective_cards = 4;
    synth.slots[0].first_visible = 2;
    synth.slots[0].visible_count = 2;
    synth.slots[0].cards = &synth.cards[0];
    synth.cards[0] = (bs_layout_card_t){2, bs_card_make(5, 0, true), {100, 100, 80, 112}};
    synth.cards[1] = (bs_layout_card_t){3, bs_card_make(4, 1, true), {100, 120, 80, 112}};

    /* Equidistant targets to the right of slot 50: slot_id 40 at (300, 20) and slot_id 15 at (300, 180) */
    synth.slots[1].slot_index = 1;
    synth.slots[1].slot_id = 40;
    synth.slots[1].visible = true;
    synth.slots[1].slot_rect = (bs_rect_t){300, 20, 80, 112};
    synth.slots[1].bounds_rect = synth.slots[1].slot_rect;
    synth.slots[1].visible_count = 1;
    synth.slots[1].cards = &synth.cards[2];
    synth.cards[2] = (bs_layout_card_t){0, bs_card_make(9, 2, true), {300, 20, 80, 112}};

    synth.slots[2].slot_index = 2;
    synth.slots[2].slot_id = 15;
    synth.slots[2].visible = true;
    synth.slots[2].slot_rect = (bs_rect_t){300, 180, 80, 112};
    synth.slots[2].bounds_rect = synth.slots[2].slot_rect;
    synth.slots[2].visible_count = 0;
    synth.slots[2].cards = NULL;

    /* Tie-break between equidistant (300,20) [id=40] and (300,180) [id=15] must pick id=15 (empty -> cidx=-1). */
    CHECK(bs_layout_nav_move(&synth, 50, 3, BS_NAV_RIGHT, &nsid, &ncidx));
    CHECK(nsid == 15 && ncidx == -1);

    /* Revalidating stale card_index 1 (non-visible in partial_down 2..3) clamps to top card 3. */
    CHECK(bs_layout_revalidate_focus(&synth, 50, 1, &nsid, &ncidx));
    CHECK(nsid == 50 && ncidx == 3);
    /* Revalidating valid card_index 2 preserves card_index 2. */
    CHECK(bs_layout_revalidate_focus(&synth, 50, 2, &nsid, &ncidx));
    CHECK(nsid == 50 && ncidx == 2);

    bs_layout_free(&synth);
    printf("PASS: keyboard focus navigation & revalidation (normal + synthetic non-identity IDs)\n");
}

int main(void) {
    test_catalog();
    test_card_over_empty_slot_priority_and_non_identity_id();

    char err[256] = {0};
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_S7, UPSTREAM_GAMES_DIR, err, sizeof(err));
    if (!eng) {
        fprintf(stderr, "Failed to create engine: %s\n", err);
        return 1;
    }

    test_all_91_games(eng);
    test_fourteen_offboard_slot_layout(eng);
    test_klondike_draw3_and_hits(eng);
    test_ten_across_dy_and_fractional(eng);
    test_golf_horizontal_fan(eng);
    test_treize_same_pile_and_hidden_suffix(eng);
    test_complex_post_move_fixtures(eng);
    test_keyboard_focus_navigation(eng);

    bs_engine_destroy(eng);
    printf("ALL LAYOUT TESTS PASSED\n");
    return 0;
}
