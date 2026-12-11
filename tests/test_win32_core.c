#include "bs_controller_core.h"
#include "bs_catalog.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef UPSTREAM_GAMES_DIR
#define UPSTREAM_GAMES_DIR "upstream/aisleriot/games"
#endif

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

typedef struct {
    double now;
} fake_clock_t;

static double fake_clock_cb(void *ctx) {
    return ((const fake_clock_t *)ctx)->now;
}

static bs_rect_t slot_center_rect(const bs_layout_slot_t *ls) {
    if (ls->visible_count > 0) {
        return ls->cards[ls->visible_count - 1u].rect;
    }
    return ls->slot_rect;
}

static void click_point(bs_ctrl_t *ctrl, double x, double y, int click_count) {
    bs_ctrl_on_mouse_down(ctrl, x, y, click_count);
    bs_ctrl_on_mouse_up(ctrl, x, y);
}

static void drag_points(bs_ctrl_t *ctrl, double x1, double y1, double x2, double y2) {
    bs_ctrl_on_mouse_down(ctrl, x1, y1, 1);
    bs_ctrl_on_mouse_move(ctrl, (x1 + x2) * 0.5, (y1 + y2) * 0.5);
    bs_ctrl_on_mouse_move(ctrl, x2, y2);
    bs_ctrl_on_mouse_up(ctrl, x2, y2);
}

static bool navigate_to_slot(bs_ctrl_t *ctrl, int target_slot_id) {
    if (!bs_ctrl_has_focus(ctrl)) {
        bs_ctrl_on_key(ctrl, BS_KEY_RIGHT, 0);
    }
    for (int step = 0; step < 36; ++step) {
        if (bs_ctrl_has_focus(ctrl) && bs_ctrl_focused_slot_id(ctrl) == target_slot_id) {
            return true;
        }
        const bs_board_layout_t *lay = bs_ctrl_layout(ctrl);
        const bs_layout_slot_t *cur = bs_layout_find_slot_by_id(lay, bs_ctrl_focused_slot_id(ctrl));
        const bs_layout_slot_t *dst = bs_layout_find_slot_by_id(lay, target_slot_id);
        if (!cur || !dst || !dst->visible) {
            return false;
        }
        double cx = cur->slot_rect.x + cur->slot_rect.w * 0.5;
        double cy = cur->slot_rect.y + cur->slot_rect.h * 0.5;
        double tx = dst->slot_rect.x + dst->slot_rect.w * 0.5;
        double ty = dst->slot_rect.y + dst->slot_rect.h * 0.5;
        if (fabs(ty - cy) > lay->card_h * 0.5) {
            bs_ctrl_on_key(ctrl, (ty < cy) ? BS_KEY_UP : BS_KEY_DOWN, 0);
        } else if (fabs(tx - cx) > 1.0) {
            bs_ctrl_on_key(ctrl, (tx < cx) ? BS_KEY_LEFT : BS_KEY_RIGHT, 0);
        } else {
            break;
        }
    }
    return bs_ctrl_has_focus(ctrl) && bs_ctrl_focused_slot_id(ctrl) == target_slot_id;
}

static int test_klondike_and_capture(bs_ctrl_t *ctrl) {
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", 1ULL));
    bs_ctrl_set_view_size(ctrl, 1120.0, 668.0, 240.0 / 336.0);

    /* Ensure draw-1 first */
    bs_option_t *opts = NULL;
    size_t opt_count = 0;
    ASSERT_TRUE(bs_engine_get_options(bs_ctrl_engine_mut(ctrl), &opts, &opt_count) == BS_OK);
    for (size_t i = 0; i < opt_count; ++i) {
        if (opts[i].display_name && strstr(opts[i].display_name, "Three") && opts[i].set) {
            ASSERT_TRUE(bs_ctrl_toggle_option_bit(ctrl, opts[i].bit, 1ULL));
            break;
        }
    }
    bs_options_free(opts, opt_count);

    /* Find seed with exposed Ace and separate legal move */
    uint64_t klondike_seed = 0;
    int ace_slot_id = -1;
    int legal_src = -1, legal_dst = -1;
    for (uint64_t s = 1; s <= 100 && klondike_seed == 0; ++s) {
        ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", s));
        bs_engine_t *eng = bs_ctrl_engine_mut(ctrl);
        size_t sc = bs_engine_get_slot_count(eng);
        int found_ace = -1;
        for (size_t i = 0; i < sc; ++i) {
            const bs_slot_t *sl = bs_engine_get_slot(eng, i);
            if (sl && sl->type == BS_SLOT_TABLEAU && sl->card_count > 0) {
                bs_card_t top = sl->cards[sl->card_count - 1u];
                if (bs_card_face_up(top) && bs_card_rank(top) == 1) {
                    found_ace = sl->id;
                    break;
                }
            }
        }
        if (found_ace < 0) continue;
        int cand_src = -1, cand_dst = -1;
        for (size_t i = 2; i < sc && cand_src < 0; ++i) {
            const bs_slot_t *src = bs_engine_get_slot(eng, i);
            if (!src || src->card_count == 0 || src->id == found_ace) continue;
            bool dok = false;
            bs_engine_drag_valid(eng, src->id, 1, &dok);
            if (!dok) continue;
            for (size_t j = 2; j < sc; ++j) {
                if (i == j) continue;
                const bs_slot_t *dst = bs_engine_get_slot(eng, j);
                if (dst->id == found_ace) continue;
                bool drop_ok = false;
                bs_engine_drop_valid(eng, src->id, dst->id, 1, &drop_ok);
                if (drop_ok) {
                    cand_src = src->id;
                    cand_dst = dst->id;
                    break;
                }
            }
        }
        if (cand_src >= 0) {
            klondike_seed = s;
            ace_slot_id = found_ace;
            legal_src = cand_src;
            legal_dst = cand_dst;
        }
    }
    ASSERT_TRUE(klondike_seed != 0 && ace_slot_id >= 0 && legal_src >= 0);
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", klondike_seed));

    const bs_engine_t *eng = bs_ctrl_engine(ctrl);
    const bs_layout_slot_t *k_stock = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), 0);
    ASSERT_TRUE(k_stock != NULL);
    double sx = k_stock->slot_rect.x + k_stock->slot_rect.w * 0.5;
    double sy = k_stock->slot_rect.y + k_stock->slot_rect.h * 0.5;
    size_t stock_start = bs_engine_get_slot(eng, 0)->card_count;
    uint64_t sc_before = bs_ctrl_single_click_count(ctrl);
    uint64_t dc_before = bs_ctrl_double_click_count(ctrl);

    click_point(ctrl, sx, sy, 1);
    ASSERT_TRUE(bs_engine_get_slot(eng, 1)->card_count == 1u);
    ASSERT_TRUE(bs_engine_get_slot(eng, 0)->card_count == stock_start - 1u);

    /* Non-qualifying click_count=2 on stock must fall through to single-press */
    click_point(ctrl, sx, sy, 2);
    ASSERT_TRUE(bs_engine_get_slot(eng, 1)->card_count == 2u);
    ASSERT_TRUE(bs_engine_get_slot(eng, 0)->card_count == stock_start - 2u);
    ASSERT_TRUE(bs_ctrl_single_click_count(ctrl) == sc_before + 2u);
    ASSERT_TRUE(bs_ctrl_double_click_count(ctrl) == dc_before);

    /* Same-slot click release requirement: press on stock, release off-board -> no deal */
    size_t waste_pre = bs_engine_get_slot(eng, 1)->card_count;
    bs_ctrl_on_mouse_down(ctrl, sx, sy, 1);
    bs_ctrl_on_mouse_up(ctrl, 2.0, 2.0);
    ASSERT_TRUE(bs_engine_get_slot(eng, 1)->card_count == waste_pre);

    /* Capture loss clears first-click identity; normal on_mouse_up preserves it */
    const bs_layout_slot_t *ace_l = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), ace_slot_id);
    ASSERT_TRUE(ace_l != NULL && ace_l->visible_count > 0);
    size_t ace_slot_idx = ace_l->slot_index;
    bs_rect_t ace_r = slot_center_rect(ace_l);
    double ax = ace_r.x + ace_r.w * 0.5;
    double ay = ace_r.y + ace_r.h * 0.5;
    size_t ace_before = bs_engine_get_slot(eng, ace_slot_idx)->card_count;
    uint64_t sc_dbl = bs_ctrl_single_click_count(ctrl);
    uint64_t dc_dbl = bs_ctrl_double_click_count(ctrl);
    bs_ctrl_on_mouse_down(ctrl, ax, ay, 1);
    bs_ctrl_on_capture_lost(ctrl);
    click_point(ctrl, ax, ay, 2);
    ASSERT_TRUE(bs_ctrl_double_click_count(ctrl) == dc_dbl);
    ASSERT_TRUE(bs_ctrl_single_click_count(ctrl) == sc_dbl + 1u);
    ASSERT_TRUE(bs_engine_get_slot(eng, ace_slot_idx)->card_count == ace_before);

    /* Qualified double-click on exposed Ace (normal on_mouse_up preserves first-click identity) */
    bs_ctrl_on_capture_lost(ctrl);
    click_point(ctrl, ax, ay, 1);
    click_point(ctrl, ax, ay, 2);
    ASSERT_TRUE(bs_engine_get_slot(eng, ace_slot_idx)->card_count == ace_before - 1u);
    ASSERT_TRUE(bs_ctrl_double_click_count(ctrl) == dc_dbl + 1u);
    ASSERT_TRUE(bs_ctrl_single_click_count(ctrl) == sc_dbl + 2u);

    /* Test on_capture_lost() mid-drag cancels cleanly without mutating board */
    const bs_layout_slot_t *src_l = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), legal_src);
    const bs_layout_slot_t *dst_l = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), legal_dst);
    ASSERT_TRUE(src_l != NULL && dst_l != NULL && src_l->visible_count > 0);
    bs_rect_t src_r = slot_center_rect(src_l);
    bs_rect_t dst_r = slot_center_rect(dst_l);
    double x1 = src_r.x + src_r.w * 0.5, y1 = src_r.y + src_r.h * 0.5;
    double x2 = dst_r.x + dst_r.w * 0.5, y2 = dst_r.y + dst_r.h * 0.5;
    size_t src_idx_pre = src_l->slot_index;
    size_t dst_idx_pre = dst_l->slot_index;
    size_t src_vis_pre = src_l->visible_count;
    size_t src_count_pre = bs_engine_get_slot(eng, src_idx_pre)->card_count;
    size_t dst_count_pre = bs_engine_get_slot(eng, dst_idx_pre)->card_count;

    bs_ctrl_on_mouse_down(ctrl, x1, y1, 1);
    bs_ctrl_on_mouse_move(ctrl, x1 + 12.0, y1 + 12.0);
    ASSERT_TRUE(bs_ctrl_is_dragging(ctrl));
    ASSERT_TRUE(bs_ctrl_layout(ctrl)->hidden_slot_id == legal_src);
    ASSERT_TRUE(bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), legal_src)->visible_count == src_vis_pre - 1u);
    bs_ctrl_on_capture_lost(ctrl);
    ASSERT_TRUE(!bs_ctrl_is_dragging(ctrl));
    ASSERT_TRUE(bs_ctrl_gesture_state(ctrl) == BS_GESTURE_IDLE);
    ASSERT_TRUE(bs_ctrl_layout(ctrl)->hidden_slot_id == -1);
    ASSERT_TRUE(bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), legal_src)->visible_count == src_vis_pre);
    ASSERT_TRUE(bs_engine_get_slot(eng, src_idx_pre)->card_count == src_count_pre);
    ASSERT_TRUE(bs_engine_get_slot(eng, dst_idx_pre)->card_count == dst_count_pre);
    bs_ctrl_on_mouse_up(ctrl, x2, y2);
    ASSERT_TRUE(bs_engine_get_slot(eng, dst_idx_pre)->card_count == dst_count_pre);

    /* Real drag-drop move */
    drag_points(ctrl, x1, y1, x2, y2);
    ASSERT_TRUE(bs_engine_get_slot(eng, dst_l->slot_index)->card_count == dst_count_pre + 1u);

    /* Hint + Rejected move */
    ASSERT_TRUE(bs_ctrl_hint(ctrl));
    ASSERT_TRUE(strncmp(bs_ctrl_status_text(ctrl), "Hint: ", 6) == 0);
    ASSERT_TRUE(strstr(bs_ctrl_status_text(ctrl), "No hint available") == NULL);
    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, 0, 1, 1) == BS_REJECTED);
    ASSERT_TRUE(strncmp(bs_ctrl_status_text(ctrl), "Hint: ", 6) != 0);

    /* Undo + Redo */
    ASSERT_TRUE(bs_ctrl_undo(ctrl) == BS_OK);
    ASSERT_TRUE(bs_engine_get_slot(eng, dst_l->slot_index)->card_count == dst_count_pre);
    ASSERT_TRUE(bs_ctrl_redo(ctrl) == BS_OK);
    ASSERT_TRUE(bs_engine_get_slot(eng, dst_l->slot_index)->card_count == dst_count_pre + 1u);

    /* Draw-3 option redeal */
    uint64_t gen_before = bs_ctrl_deal_gen(ctrl);
    ASSERT_TRUE(bs_ctrl_toggle_option_matching(ctrl, "Three", 1ULL));
    ASSERT_TRUE(bs_ctrl_deal_gen(ctrl) != gen_before);
    const bs_layout_slot_t *k_stock3 = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), 0);
    click_point(ctrl, k_stock3->slot_rect.x + k_stock3->slot_rect.w * 0.5,
                k_stock3->slot_rect.y + k_stock3->slot_rect.h * 0.5, 1);
    click_point(ctrl, k_stock3->slot_rect.x + k_stock3->slot_rect.w * 0.5,
                k_stock3->slot_rect.y + k_stock3->slot_rect.h * 0.5, 1);
    const bs_layout_slot_t *k_waste3 = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), 1);
    ASSERT_TRUE(k_waste3 && k_waste3->total_cards == 6u && k_waste3->visible_count == 3u);

    /* Switch back from Draw-3 to Draw-1 and verify load_game resets to Single */
    ASSERT_TRUE(bs_ctrl_toggle_option_matching(ctrl, "Single", klondike_seed));
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", klondike_seed));
    ASSERT_TRUE(!bs_ctrl_toggle_option_matching(ctrl, "Single", klondike_seed));
    /* Verify draw-1 option state explicitly */
    opts = NULL; opt_count = 0;
    ASSERT_TRUE(bs_engine_get_options(bs_ctrl_engine_mut(ctrl), &opts, &opt_count) == BS_OK);
    bool single_is_set = false;
    bool three_is_set = false;
    for (size_t i = 0; i < opt_count; ++i) {
        if (opts[i].display_name && strstr(opts[i].display_name, "Three") && opts[i].set) {
            three_is_set = true;
            ASSERT_TRUE(bs_ctrl_toggle_option_bit(ctrl, opts[i].bit, klondike_seed));
        }
        if (opts[i].display_name && strstr(opts[i].display_name, "Single") && opts[i].set) {
            single_is_set = true;
        }
    }
    bs_options_free(opts, opt_count);
    ASSERT_TRUE(single_is_set && !three_is_set);
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", klondike_seed));

    /* Keyboard Klondike (Return click, Space pickup/drop + resize preserve, Shift+Return Ace, Escape) */
    size_t kb_stock_start = bs_engine_get_slot(eng, 0)->card_count;
    ASSERT_TRUE(navigate_to_slot(ctrl, 0));
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_RETURN, 0));
    ASSERT_TRUE(bs_engine_get_slot(eng, 0)->card_count == kb_stock_start - 1u);
    ASSERT_TRUE(bs_engine_get_slot(eng, 1)->card_count == 1u);

    ASSERT_TRUE(navigate_to_slot(ctrl, legal_src));
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_SPACE, 0));
    ASSERT_TRUE(bs_ctrl_has_pickup(ctrl) && bs_ctrl_pickup_slot_id(ctrl) == legal_src);
    bs_ctrl_set_view_size(ctrl, 960.0, 600.0, 240.0 / 336.0);
    bs_ctrl_set_view_size(ctrl, 1120.0, 668.0, 240.0 / 336.0);
    ASSERT_TRUE(bs_ctrl_has_focus(ctrl) && bs_ctrl_focused_slot_id(ctrl) == legal_src);
    ASSERT_TRUE(bs_ctrl_has_pickup(ctrl) && bs_ctrl_pickup_slot_id(ctrl) == legal_src);
    ASSERT_TRUE(navigate_to_slot(ctrl, legal_dst));
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_SPACE, 0));
    ASSERT_TRUE(!bs_ctrl_has_pickup(ctrl));

    size_t found_before = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        if (s->type == BS_SLOT_FOUNDATION) found_before += s->card_count;
    }
    ASSERT_TRUE(navigate_to_slot(ctrl, ace_slot_id));
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_RETURN, BS_MOD_SHIFT));
    size_t found_after = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        if (s->type == BS_SLOT_FOUNDATION) found_after += s->card_count;
    }
    ASSERT_TRUE(found_after == found_before + 1u);
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_ESCAPE, 0));
    ASSERT_TRUE(!bs_ctrl_has_focus(ctrl) && !bs_ctrl_has_pickup(ctrl));

    printf("PASS: Klondike gestures, capture loss, draw-3, keyboard\n");
    return 0;
}

static int test_freecell_timers_and_block(bs_ctrl_t *ctrl) {
    uint64_t fc_seed = 0;
    int fc_src = -1, fc_dst = -1;
    bool found_chained = false;
    for (uint64_t s = 1; s <= 500 && !found_chained; ++s) {
        ASSERT_TRUE(bs_ctrl_load_game(ctrl, "freecell", s));
        bs_engine_t *eng = bs_ctrl_engine_mut(ctrl);
        size_t sc = bs_engine_get_slot_count(eng);
        for (size_t i = 0; i < sc && !found_chained; ++i) {
            const bs_slot_t *src = bs_engine_get_slot(eng, i);
            if (!src || src->card_count == 0) continue;
            bool dok = false;
            bs_engine_drag_valid(eng, src->id, 1, &dok);
            if (!dok) continue;
            for (size_t j = 0; j < sc; ++j) {
                if (i == j) continue;
                const bs_slot_t *dst = bs_engine_get_slot(eng, j);
                bool drop_ok = false;
                bs_engine_drop_valid(eng, src->id, dst->id, 1, &drop_ok);
                if (!drop_ok) continue;
                bs_engine_move_cards(eng, src->id, dst->id, 1);
                if (bs_engine_has_delayed_call(eng)) {
                    /* Prefer a seed + move that chains >= 2 delayed-call callbacks! */
                    if (bs_engine_run_delayed_call(eng) == BS_OK && bs_engine_has_delayed_call(eng)) {
                        fc_seed = s;
                        fc_src = src->id;
                        fc_dst = dst->id;
                        found_chained = true;
                        break;
                    }
                    bs_ctrl_load_game(ctrl, "freecell", s);
                    eng = bs_ctrl_engine_mut(ctrl);
                    break;
                }
                bs_engine_undo(eng);
            }
        }
    }
    ASSERT_TRUE(found_chained && fc_src >= 0);

    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "freecell", fc_seed));
    const bs_engine_t *eng = bs_ctrl_engine(ctrl);
    size_t found_before = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        if (s->type == BS_SLOT_FOUNDATION) found_before += s->card_count;
    }

    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, fc_src, fc_dst, 1) == BS_OK);
    uint64_t tid1 = bs_ctrl_active_timer_id(ctrl);
    ASSERT_TRUE(tid1 > 0u);
    ASSERT_TRUE(bs_ctrl_is_board_blocked(ctrl));
    ASSERT_TRUE(bs_ctrl_can_undo(ctrl));

    /* Blocked mouse & keyboard actions during autoplay */
    uint64_t sc_blk = bs_ctrl_single_click_count(ctrl);
    ASSERT_TRUE(!bs_ctrl_on_key(ctrl, BS_KEY_RETURN, 0));
    ASSERT_TRUE(!bs_ctrl_on_key(ctrl, BS_KEY_SPACE, 0));
    click_point(ctrl, 100.0, 100.0, 1);
    ASSERT_TRUE(bs_ctrl_single_click_count(ctrl) == sc_blk);

    /* Undo cancels timer, re-arm gets strictly greater tid2, stale tid1 ignored! */
    ASSERT_TRUE(bs_ctrl_undo(ctrl) == BS_OK);
    ASSERT_TRUE(bs_ctrl_active_timer_id(ctrl) == 0u);
    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, fc_src, fc_dst, 1) == BS_OK);
    uint64_t tid2 = bs_ctrl_active_timer_id(ctrl);
    ASSERT_TRUE(tid2 > tid1);
    ASSERT_TRUE(!bs_ctrl_on_timer(ctrl, tid1)); /* Stale timer ID ignored */
    ASSERT_TRUE(bs_ctrl_active_timer_id(ctrl) == tid2);

    /* Drive real chained delayed-call loop asserting strictly increasing timer_ids */
    uint64_t prev_tid = tid2;
    uint64_t cur_tid = tid2;
    int ticks = 0;
    while (cur_tid != 0u && ticks < 40) {
        ASSERT_TRUE(bs_ctrl_on_timer(ctrl, cur_tid));
        cur_tid = bs_ctrl_active_timer_id(ctrl);
        if (cur_tid != 0u) {
            ASSERT_TRUE(cur_tid > prev_tid);
            prev_tid = cur_tid;
        }
        ticks++;
    }
    ASSERT_TRUE(cur_tid == 0u && !bs_ctrl_is_board_blocked(ctrl) && ticks >= 2);
    size_t found_after = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        if (s->type == BS_SLOT_FOUNDATION) found_after += s->card_count;
    }
    ASSERT_TRUE(found_after > found_before);
    printf("PASS: FreeCell chained timer IDs, stale timer guard, autoplay block (foundations %zu->%zu)\n",
           found_before, found_after);
    return 0;
}

static int test_spider(bs_ctrl_t *ctrl) {
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "spider", 7ULL));
    const bs_engine_t *eng = bs_ctrl_engine(ctrl);
    ASSERT_TRUE(!bs_ctrl_can_deal(ctrl));

    /* Already-selected Four Suits radio option must be a no-op */
    uint64_t gen0 = bs_ctrl_deal_gen(ctrl);
    uint64_t sdid0 = bs_ctrl_scored_deal_id(ctrl);
    ASSERT_TRUE(!bs_ctrl_toggle_option_matching(ctrl, "Four", 7ULL));
    ASSERT_TRUE(bs_ctrl_deal_gen(ctrl) == gen0);
    ASSERT_TRUE(bs_ctrl_scored_deal_id(ctrl) == sdid0);

    const bs_layout_slot_t *sp_stock = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), 0);
    ASSERT_TRUE(sp_stock != NULL);
    double sx = sp_stock->slot_rect.x + sp_stock->slot_rect.w * 0.5;
    double sy = sp_stock->slot_rect.y + sp_stock->slot_rect.h * 0.5;
    size_t stock_before = bs_engine_get_slot(eng, sp_stock->slot_index)->card_count;

    /* Stock click independent of can_deal, plus rapid click_count=2 fallthrough */
    click_point(ctrl, sx, sy, 1);
    ASSERT_TRUE(bs_engine_get_slot(eng, sp_stock->slot_index)->card_count == stock_before - 10u);
    click_point(ctrl, sx, sy, 2);
    ASSERT_TRUE(bs_engine_get_slot(eng, sp_stock->slot_index)->card_count == stock_before - 20u);

    /* Occupied tableau -> foundation rejection */
    int occ_tab = -1;
    size_t occ_idx = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        if (s->type == BS_SLOT_TABLEAU && s->card_count > 0) {
            occ_tab = s->id;
            occ_idx = i;
            break;
        }
    }
    ASSERT_TRUE(occ_tab >= 0);
    size_t tab_pre = bs_engine_get_slot(eng, occ_idx)->card_count;
    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, occ_tab, 1, 1) == BS_REJECTED);
    ASSERT_TRUE(bs_engine_get_slot(eng, occ_idx)->card_count == tab_pre);

    /* 2-suit redeal verifies strictly 2 suits across 104 cards */
    ASSERT_TRUE(bs_ctrl_toggle_option_matching(ctrl, "Two", 7ULL));
    uint32_t suit_mask = 0;
    size_t total_cards = 0;
    for (size_t i = 0; i < bs_engine_get_slot_count(eng); ++i) {
        const bs_slot_t *s = bs_engine_get_slot(eng, i);
        for (size_t k = 0; k < s->card_count; ++k) {
            suit_mask |= (1u << bs_card_suit(s->cards[k]));
            total_cards++;
        }
    }
    int distinct = 0;
    for (int b = 0; b < 4; ++b) {
        if (suit_mask & (1u << b)) distinct++;
    }
    ASSERT_TRUE(total_cards == 104u && distinct == 2);
    printf("PASS: Spider (stock click, radio no-op, rejection, 2-suit redeal)\n");
    return 0;
}

static int test_treize_and_fourteen(bs_ctrl_t *ctrl) {
    /* Treize drag + keyboard sel_card_index - 1 + wrong-card refusal */
    uint64_t tr_seed = 0;
    int tr_clicks = 0;
    for (uint64_t s = 1; s <= 300 && tr_seed == 0; ++s) {
        ASSERT_TRUE(bs_ctrl_load_game(ctrl, "treize", s));
        bs_engine_t *te = bs_ctrl_engine_mut(ctrl);
        for (int c = 1; c <= 14; ++c) {
            if (bs_engine_click(te, 0) != BS_OK) break;
            const bs_slot_t *s2 = bs_engine_get_slot(te, 2);
            if (s2 && s2->card_count >= 3) {
                bool ok_drop = false;
                bs_engine_drop_valid(te, 2, 2, 1, &ok_drop);
                if (ok_drop) {
                    tr_seed = s;
                    tr_clicks = c;
                    break;
                }
            }
        }
    }
    ASSERT_TRUE(tr_seed != 0);

    /* Drag test */
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "treize", tr_seed));
    const bs_engine_t *eng = bs_ctrl_engine(ctrl);
    for (int c = 0; c < tr_clicks; ++c) {
        const bs_layout_slot_t *st = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), 0);
        click_point(ctrl, st->slot_rect.x + st->slot_rect.w * 0.5,
                    st->slot_rect.y + st->slot_rect.h * 0.5, 1);
    }
    const bs_layout_slot_t *s2l = bs_layout_find_slot_by_id(bs_ctrl_layout(ctrl), 2);
    ASSERT_TRUE(s2l != NULL && s2l->visible_count >= 3u);
    size_t tr_pre = bs_engine_get_slot(eng, s2l->slot_index)->card_count;
    bs_rect_t top_r = s2l->cards[s2l->visible_count - 1u].rect;
    bs_rect_t under_r = s2l->cards[s2l->visible_count - 2u].rect;
    drag_points(ctrl, top_r.x + top_r.w * 0.5, top_r.y + top_r.h * 0.5,
                under_r.x + under_r.w * 0.5, under_r.y + under_r.h * 0.5);
    ASSERT_TRUE(bs_engine_get_slot(eng, s2l->slot_index)->card_count == tr_pre - 2u);

    /* Keyboard Treize test */
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "treize", tr_seed));
    for (int c = 0; c < tr_clicks; ++c) {
        ASSERT_TRUE(navigate_to_slot(ctrl, 0));
        ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_RETURN, 0));
    }
    size_t trk_pre = bs_engine_get_slot(eng, 2)->card_count;
    ASSERT_TRUE(trk_pre >= 3u && navigate_to_slot(ctrl, 2));
    int top_cidx = (int)(trk_pre - 1u);
    ASSERT_TRUE(bs_ctrl_focused_card_index(ctrl) == top_cidx);
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_SPACE, 0));
    ASSERT_TRUE(bs_ctrl_has_pickup(ctrl) && bs_ctrl_pickup_card_index(ctrl) == top_cidx);
    /* Move Left x2 -> sel_card_index - 2 -> Space must refuse */
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_LEFT, 0));
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_LEFT, 0));
    ASSERT_TRUE(bs_ctrl_focused_card_index(ctrl) == top_cidx - 2);
    ASSERT_TRUE(!bs_ctrl_on_key(ctrl, BS_KEY_SPACE, 0));
    ASSERT_TRUE(bs_engine_get_slot(eng, 2)->card_count == trk_pre && bs_ctrl_has_pickup(ctrl));
    /* Move Right -> sel_card_index - 1 -> Space must pair */
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_RIGHT, 0));
    ASSERT_TRUE(bs_ctrl_focused_card_index(ctrl) == top_cidx - 1);
    ASSERT_TRUE(bs_ctrl_on_key(ctrl, BS_KEY_SPACE, 0));
    ASSERT_TRUE(bs_engine_get_slot(eng, 2)->card_count == trk_pre - 2u && !bs_ctrl_has_pickup(ctrl));

    /* Fourteen off-board slot exclusion */
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "fourteen", 1ULL));
    const bs_board_layout_t *flay = bs_ctrl_layout(ctrl);
    const bs_layout_slot_t *off_slot = bs_layout_find_slot_by_id(flay, 12);
    ASSERT_TRUE(off_slot != NULL && !off_slot->visible);
    for (int dir = 0; dir < 4; ++dir) {
        for (int step = 0; step < 20; ++step) {
            ASSERT_TRUE(bs_ctrl_on_key(ctrl, (bs_key_t)dir, 0));
            ASSERT_TRUE(bs_ctrl_focused_slot_id(ctrl) != 12);
        }
    }

    printf("PASS: Treize (drag + keyboard sel_card_index-1) and Fourteen (off-board skip)\n");
    return 0;
}

static int test_clock_and_eliminator_stats(bs_ctrl_t *ctrl, fake_clock_t *clk) {
    /* Clock anchoring strictly on first accepted move */
    bs_ctrl_reset_all_stats(ctrl);
    clk->now = 100.0;
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", 1ULL));
    clk->now = 145.0;
    ASSERT_TRUE(bs_ctrl_elapsed_seconds(ctrl) == 0);
    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, 0, 1, 1) == BS_REJECTED);
    clk->now = 150.0;
    ASSERT_TRUE(bs_ctrl_elapsed_seconds(ctrl) == 0);
    bs_game_stats_t st = {0};
    ASSERT_TRUE(!bs_ctrl_stats_for_game(ctrl, "klondike", &st));

    clk->now = 200.0;
    ASSERT_TRUE(bs_ctrl_click_slot(ctrl, 0) == BS_OK);
    ASSERT_TRUE(bs_ctrl_elapsed_seconds(ctrl) == 0);
    clk->now = 212.0;
    ASSERT_TRUE(bs_ctrl_elapsed_seconds(ctrl) == 12);
    ASSERT_TRUE(bs_ctrl_stats_for_game(ctrl, "klondike", &st) && st.played == 1);

    /* Find deterministic eliminator win seed */
    uint64_t elim_seed = 0;
    for (uint64_t s = 1; s <= 150 && elim_seed == 0; ++s) {
        ASSERT_TRUE(bs_ctrl_load_game(ctrl, "eliminator", s));
        bs_engine_t *ee = bs_ctrl_engine_mut(ctrl);
        for (int iter = 0; iter < 64 && bs_engine_get_state(ee) != BS_STATE_WON; ++iter) {
            bool moved = false;
            for (int pass = 0; pass < 2 && !moved; ++pass) {
                for (int tab = 6; tab <= 9 && !moved; ++tab) {
                    if (bs_engine_get_slot(ee, (size_t)tab)->card_count == 0) continue;
                    for (int f = 0; f <= 5 && !moved; ++f) {
                        bool is_empty = (bs_engine_get_slot(ee, (size_t)f)->card_count == 0);
                        if ((pass == 0 && is_empty) || (pass == 1 && !is_empty)) continue;
                        bool ok_drop = false;
                        bs_engine_drop_valid(ee, tab, f, 1, &ok_drop);
                        if (ok_drop && bs_engine_move_cards(ee, tab, f, 1) == BS_OK) {
                            moved = true;
                        }
                    }
                }
            }
            if (!moved) break;
        }
        if (bs_engine_get_state(ee) == BS_STATE_WON) {
            elim_seed = s;
        }
    }
    ASSERT_TRUE(elim_seed != 0);

    bs_ctrl_reset_all_stats(ctrl);
    clk->now = 1000.0;
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "eliminator", elim_seed));
    uint64_t sdid1 = bs_ctrl_scored_deal_id(ctrl);
    const bs_engine_t *ee = bs_ctrl_engine(ctrl);

    /* Rejected move does not increment played */
    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, 6, 7, 1) == BS_REJECTED);
    ASSERT_TRUE(!bs_ctrl_stats_for_game(ctrl, "eliminator", &st));

    /* First accepted move */
    bool first_moved = false;
    for (int tab = 6; tab <= 9 && !first_moved; ++tab) {
        bool ok_drop = false;
        bs_engine_drop_valid(bs_ctrl_engine_mut(ctrl), tab, 0, 1, &ok_drop);
        if (ok_drop && bs_ctrl_move_cards(ctrl, tab, 0, 1) == BS_OK) {
            first_moved = true;
        }
    }
    ASSERT_TRUE(first_moved);
    ASSERT_TRUE(bs_ctrl_stats_for_game(ctrl, "eliminator", &st) && st.played == 1 && st.won == 0);

    /* Advance clock & Restart -> scored_deal_id preserved, monotonic elapsed=12 */
    clk->now = 1012.0;
    ASSERT_TRUE(bs_ctrl_restart_deal(ctrl));
    ASSERT_TRUE(bs_ctrl_scored_deal_id(ctrl) == sdid1);
    ASSERT_TRUE(bs_ctrl_elapsed_seconds(ctrl) == 12);
    ASSERT_TRUE(bs_ctrl_stats_for_game(ctrl, "eliminator", &st) && st.played == 1);

    /* Advance clock to 1025.0 and play to BS_STATE_WON */
    clk->now = 1025.0;
    for (int iter = 0; iter < 64 && bs_engine_get_state(ee) != BS_STATE_WON; ++iter) {
        bool moved = false;
        for (int pass = 0; pass < 2 && !moved; ++pass) {
            for (int tab = 6; tab <= 9 && !moved; ++tab) {
                if (bs_engine_get_slot(ee, (size_t)tab)->card_count == 0) continue;
                for (int f = 0; f <= 5 && !moved; ++f) {
                    bool is_empty = (bs_engine_get_slot(ee, (size_t)f)->card_count == 0);
                    if ((pass == 0 && is_empty) || (pass == 1 && !is_empty)) continue;
                    bool ok_drop = false;
                    bs_engine_drop_valid(bs_ctrl_engine_mut(ctrl), tab, f, 1, &ok_drop);
                    if (ok_drop && bs_ctrl_move_cards(ctrl, tab, f, 1) == BS_OK) {
                        moved = true;
                    }
                }
            }
        }
        if (!moved) break;
    }
    ASSERT_TRUE(bs_engine_get_state(ee) == BS_STATE_WON);
    ASSERT_TRUE(bs_ctrl_stats_for_game(ctrl, "eliminator", &st));
    ASSERT_TRUE(st.played == 1 && st.won == 1 && st.current_streak == 1 && st.best_streak == 1);
    ASSERT_TRUE(st.best_time_s == 25 && bs_ctrl_is_new_best_time(ctrl));
    ASSERT_TRUE(st.has_best_score && st.best_score > 0);

    /* Undo + Redo at t=1099.0 freezes stats */
    clk->now = 1099.0;
    ASSERT_TRUE(bs_ctrl_undo(ctrl) == BS_OK);
    ASSERT_TRUE(bs_ctrl_redo(ctrl) == BS_OK);
    ASSERT_TRUE(bs_ctrl_stats_for_game(ctrl, "eliminator", &st));
    ASSERT_TRUE(st.played == 1 && st.won == 1 && st.best_time_s == 25);

    /* Start new deal, make 1 move, switch game -> breaks outgoing streak */
    ASSERT_TRUE(bs_ctrl_new_deal(ctrl, elim_seed));
    ASSERT_TRUE(bs_ctrl_move_cards(ctrl, 6, 0, 1) == BS_OK);
    ASSERT_TRUE(bs_ctrl_load_game(ctrl, "klondike", 1ULL));
    ASSERT_TRUE(bs_ctrl_stats_for_game(ctrl, "eliminator", &st));
    ASSERT_TRUE(st.played == 2 && st.won == 1 && st.current_streak == 0 && st.best_streak == 1);

    printf("PASS: Clock anchoring & deterministic eliminator stats lifecycle\n");
    return 0;
}

static int test_ini_round_trips(const char *games_dir) {
    char err[256] = {0};
    bs_ctrl_t *a = bs_ctrl_create(games_dir, err, sizeof(err));
    bs_ctrl_t *b = bs_ctrl_create(games_dir, err, sizeof(err));
    ASSERT_TRUE(a && b);

    fake_clock_t clk = {500.0};
    bs_ctrl_set_clock_fn(a, fake_clock_cb, &clk);
    ASSERT_TRUE(bs_ctrl_load_game(a, "klondike", 1ULL));
    ASSERT_TRUE(bs_ctrl_click_slot(a, 0) == BS_OK);
    ASSERT_TRUE(bs_ctrl_load_game(a, "athena", 2ULL));
    bs_ctrl_set_favorite(a, "klondike", true);
    bs_ctrl_set_favorite(a, "athena", true);
    ASSERT_TRUE(bs_ctrl_set_active_deck(a, "neoclassical_4_color"));
    bs_ctrl_set_felt_theme(a, BS_FELT_DEEP_NAVY);

    size_t ini_len = 0;
    char *ini = bs_ctrl_serialize_ini(a, &ini_len);
    ASSERT_TRUE(ini != NULL && ini_len > 0);
    ASSERT_TRUE(bs_ctrl_parse_ini(b, ini, ini_len));

    ASSERT_TRUE(strcmp(bs_ctrl_last_game_id(b), "athena") == 0);
    ASSERT_TRUE(strcmp(bs_ctrl_active_deck(b), "neoclassical_4_color") == 0);
    ASSERT_TRUE(bs_ctrl_felt_theme(b) == BS_FELT_DEEP_NAVY);
    ASSERT_TRUE(bs_ctrl_favorite_count(b) == 2u);
    ASSERT_TRUE(bs_ctrl_is_favorite(b, "athena") && bs_ctrl_is_favorite(b, "klondike"));
    ASSERT_TRUE(bs_ctrl_recent_count(b) == 2u);
    ASSERT_TRUE(strcmp(bs_ctrl_recent_at(b, 0), "athena") == 0);
    ASSERT_TRUE(strcmp(bs_ctrl_recent_at(b, 1), "klondike") == 0);

    bs_game_stats_t st = {0};
    ASSERT_TRUE(bs_ctrl_stats_for_game(b, "klondike", &st) && st.played == 1);

    /* Malformed INI inputs must return false AND leave b's state untouched! */
    const char *bad_unclosed = "[General]\nlast_game=klondike\n[Broken\n";
    ASSERT_TRUE(!bs_ctrl_parse_ini(b, bad_unclosed, strlen(bad_unclosed)));
    const char *bad_no_eq = "[General]\nthis_line_has_no_equals\n";
    ASSERT_TRUE(!bs_ctrl_parse_ini(b, bad_no_eq, strlen(bad_no_eq)));
    const char *bad_int = "[General]\nactive_deck=minimum\n[Stats.klondike]\nplayed=not_an_int\n";
    ASSERT_TRUE(!bs_ctrl_parse_ini(b, bad_int, strlen(bad_int)));
    const char bad_utf8[] = {'[', 'G', 'e', 'n', 'e', 'r', 'a', 'l', ']', '\n', (char)0xFF, '\n'};
    ASSERT_TRUE(!bs_ctrl_parse_ini(b, bad_utf8, sizeof(bad_utf8)));
    const char bad_nul[] = "[General]\nversion=1\0extra";
    ASSERT_TRUE(!bs_ctrl_parse_ini(b, bad_nul, sizeof(bad_nul) - 1u));

    /* Verify b was NOT mutated by any failed parse! */
    ASSERT_TRUE(strcmp(bs_ctrl_active_deck(b), "neoclassical_4_color") == 0);
    ASSERT_TRUE(bs_ctrl_felt_theme(b) == BS_FELT_DEEP_NAVY);
    ASSERT_TRUE(bs_ctrl_favorite_count(b) == 2u);

    /* Valid-syntax anomalous INI with BOM, CRLF, comments, out-of-range values -> clamps cleanly */
    const char *clamp_ini =
        "\xEF\xBB\xBF"
        "; comment line\r\n"
        "[General]\r\n"
        "version=1\r\n"
        "last_game=../evil\r\n"
        "active_deck=unknown_deck\r\n"
        "felt_theme=99\r\n"
        "[Favorites]\r\n"
        "0=freecell\r\n"
        "1=not_a_game\r\n"
        "[Stats.freecell]\r\n"
        "played=2\r\n"
        "won=5\r\n"
        "current_streak=4\r\n"
        "best_streak=1\r\n"
        "best_time_s=-10\r\n"
        "[Stats.fake_game]\r\n"
        "played=10\r\n";
    ASSERT_TRUE(bs_ctrl_parse_ini(b, clamp_ini, strlen(clamp_ini)));
    ASSERT_TRUE(strcmp(bs_ctrl_last_game_id(b), "") == 0);
    ASSERT_TRUE(strcmp(bs_ctrl_active_deck(b), "anglo_poker") == 0);
    ASSERT_TRUE(bs_ctrl_felt_theme(b) == BS_FELT_EMERALD);
    ASSERT_TRUE(bs_ctrl_favorite_count(b) == 1u && bs_ctrl_is_favorite(b, "freecell"));
    ASSERT_TRUE(bs_ctrl_stats_for_game(b, "freecell", &st));
    ASSERT_TRUE(st.played == 5 && st.won == 5);
    ASSERT_TRUE(st.current_streak == 4 && st.best_streak == 4);
    ASSERT_TRUE(st.best_time_s == -1);
    ASSERT_TRUE(!bs_ctrl_stats_for_game(b, "fake_game", &st));

    /* BS_THEME_TEAL_95 (3) round-trip */
    bs_ctrl_set_felt_theme(a, BS_THEME_TEAL_95);
    ASSERT_TRUE(bs_ctrl_felt_theme(a) == BS_THEME_TEAL_95);
    size_t teal_len = 0;
    char *teal_ini = bs_ctrl_serialize_ini(a, &teal_len);
    ASSERT_TRUE(teal_ini != NULL && teal_len > 0);
    ASSERT_TRUE(strstr(teal_ini, "felt_theme=3\n") != NULL);
    ASSERT_TRUE(bs_ctrl_parse_ini(b, teal_ini, teal_len));
    ASSERT_TRUE(bs_ctrl_felt_theme(b) == BS_THEME_TEAL_95);
    bs_free(teal_ini);

    bs_free(ini);
    bs_ctrl_destroy(a);
    bs_ctrl_destroy(b);
    printf("PASS: Valid + malformed + clamped INI round-trips\n");
    return 0;
}

int main(void) {
    char err[256] = {0};
    bs_ctrl_t *ctrl = bs_ctrl_create(UPSTREAM_GAMES_DIR, err, sizeof(err));
    if (!ctrl) {
        fprintf(stderr, "FAIL: bs_ctrl_create failed: %s\n", err);
        return 1;
    }
    fake_clock_t clk = {100.0};
    bs_ctrl_set_clock_fn(ctrl, fake_clock_cb, &clk);

    if (test_klondike_and_capture(ctrl) != 0) return 1;
    if (test_freecell_timers_and_block(ctrl) != 0) return 1;
    if (test_spider(ctrl) != 0) return 1;
    if (test_treize_and_fourteen(ctrl) != 0) return 1;
    if (test_clock_and_eliminator_stats(ctrl, &clk) != 0) return 1;

    bs_ctrl_destroy(ctrl);

    if (test_ini_round_trips(UPSTREAM_GAMES_DIR) != 0) return 1;

    printf("ALL WIN32 CORE TESTS PASSED\n");
    return 0;
}
