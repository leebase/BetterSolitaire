#include "bs_layout.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define BS_DEFAULT_CARD_STEP 0.22
#define BS_CARD_SLOT_RATIO 0.85

static bool rect_contains(bs_rect_t r, double px, double py) {
    return px >= r.x && px <= (r.x + r.w) && py >= r.y && py <= (r.y + r.h);
}

static double rect_intersection_area(bs_rect_t a, bs_rect_t b) {
    double left = a.x > b.x ? a.x : b.x;
    double top = a.y > b.y ? a.y : b.y;
    double right = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    double bottom = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    if (right <= left || bottom <= top) {
        return 0.0;
    }
    return (right - left) * (bottom - top);
}

static bool ensure_capacities(bs_board_layout_t *layout, size_t slot_count, size_t total_visible_cards) {
    if (slot_count > layout->slot_capacity) {
        size_t new_cap = layout->slot_capacity ? layout->slot_capacity : 32u;
        while (new_cap < slot_count) {
            new_cap *= 2u;
        }
        bs_layout_slot_t *new_slots = (bs_layout_slot_t *)realloc(
            layout->slots, new_cap * sizeof(bs_layout_slot_t));
        if (!new_slots) {
            return false;
        }
        layout->slots = new_slots;
        layout->slot_capacity = new_cap;
    }
    if (total_visible_cards > layout->card_capacity) {
        size_t new_cap = layout->card_capacity ? layout->card_capacity : 128u;
        while (new_cap < total_visible_cards) {
            new_cap *= 2u;
        }
        bs_layout_card_t *new_cards = (bs_layout_card_t *)realloc(
            layout->cards, new_cap * sizeof(bs_layout_card_t));
        if (!new_cards) {
            return false;
        }
        layout->cards = new_cards;
        layout->card_capacity = new_cap;
    }
    return true;
}

static bool is_slot_offboard(const bs_slot_t *slot, double board_w, double board_h) {
    if (!slot || !isfinite(slot->x) || !isfinite(slot->y)) {
        return true;
    }
    return slot->x >= board_w + 1.0 || slot->x < -1.0 ||
           slot->y >= board_h + 1.0 || slot->y < -1.0;
}

static size_t compute_effective_cards(const bs_slot_t *slot, int hidden_slot_id, size_t hidden_suffix_count) {
    if (!slot) {
        return 0;
    }
    if (slot->id == hidden_slot_id && hidden_suffix_count > 0) {
        if (hidden_suffix_count >= slot->card_count) {
            return 0;
        }
        return slot->card_count - hidden_suffix_count;
    }
    return slot->card_count;
}

static void compute_visible_range(bs_expansion_mode_t mode,
                                  int expansion_depth,
                                  size_t effective_cards,
                                  size_t *out_first_visible,
                                  size_t *out_visible_count) {
    if (effective_cards == 0) {
        *out_first_visible = 0;
        *out_visible_count = 0;
        return;
    }
    switch (mode) {
        case BS_EXPAND_NONE:
            *out_first_visible = effective_cards - 1u;
            *out_visible_count = 1u;
            break;
        case BS_EXPAND_PARTIAL_DOWN:
        case BS_EXPAND_PARTIAL_RIGHT: {
            size_t vis = effective_cards;
            if (expansion_depth > 0 && (size_t)expansion_depth < vis) {
                vis = (size_t)expansion_depth;
            }
            *out_visible_count = vis;
            *out_first_visible = effective_cards - vis;
            break;
        }
        case BS_EXPAND_DOWN:
        case BS_EXPAND_RIGHT:
        default:
            *out_first_visible = 0;
            *out_visible_count = effective_cards;
            break;
    }
}

void bs_layout_init(bs_board_layout_t *layout) {
    if (!layout) {
        return;
    }
    memset(layout, 0, sizeof(*layout));
    layout->hidden_slot_id = -1;
}

void bs_layout_free(bs_board_layout_t *layout) {
    if (!layout) {
        return;
    }
    free(layout->slots);
    free(layout->cards);
    memset(layout, 0, sizeof(*layout));
    layout->hidden_slot_id = -1;
}

bool bs_layout_compute(bs_board_layout_t *layout,
                       const bs_engine_t *engine,
                       double view_w,
                       double view_h,
                       double card_aspect,
                       int hidden_slot_id,
                       size_t hidden_suffix_count) {
    if (!layout || !engine || !isfinite(view_w) || !isfinite(view_h) || !isfinite(card_aspect) ||
        view_w <= 0.0 || view_h <= 0.0 || card_aspect <= 0.0) {
        return false;
    }

    double board_w = 0.0;
    double board_h = 0.0;
    bs_engine_get_geometry(engine, &board_w, &board_h);
    if (!isfinite(board_w) || !isfinite(board_h) || board_w <= 0.0 || board_h <= 0.0) {
        board_w = 1.0;
        board_h = 1.0;
    }

    size_t slot_count = bs_engine_get_slot_count(engine);
    size_t total_visible = 0;
    for (size_t i = 0; i < slot_count; ++i) {
        const bs_slot_t *slot = bs_engine_get_slot(engine, i);
        if (is_slot_offboard(slot, board_w, board_h)) {
            continue;
        }
        size_t eff = compute_effective_cards(slot, hidden_slot_id, hidden_suffix_count);
        size_t first_vis = 0;
        size_t vis = 0;
        compute_visible_range(slot->expansion_mode, slot->expansion_depth, eff, &first_vis, &vis);
        total_visible += vis;
    }

    if (!ensure_capacities(layout, slot_count, total_visible)) {
        return false;
    }

    double pad = fmin(14.0, 0.02 * fmin(view_w, view_h));
    if (view_w - 2.0 * pad <= 4.0 || view_h - 2.0 * pad <= 4.0) {
        pad = 0.0;
    }
    double usable_w = view_w - 2.0 * pad;
    double usable_h = view_h - 2.0 * pad;

    /* Size the board from logical board_w x board_h, ignoring off-board slots (e.g. fourteen x=3006). */
    double min_sx = 0.0;
    double min_sy = 0.0;
    double max_sx_end = board_w;
    double max_sy_end = board_h;
    for (size_t i = 0; i < slot_count; ++i) {
        const bs_slot_t *slot = bs_engine_get_slot(engine, i);
        if (is_slot_offboard(slot, board_w, board_h)) {
            continue;
        }
        if (slot->x < min_sx) min_sx = slot->x;
        if (slot->y < min_sy) min_sy = slot->y;
        if (slot->x + 1.0 > max_sx_end) max_sx_end = slot->x + 1.0;
        if (slot->y + 1.0 > max_sy_end) max_sy_end = slot->y + 1.0;
    }
    double span_w = max_sx_end - min_sx;
    double span_h = max_sy_end - min_sy;
    if (span_w <= 0.0) span_w = 1.0;
    if (span_h <= 0.0) span_h = 1.0;

    double x_slot_step = usable_w / span_w;
    double y_slot_step = usable_h / span_h;

    double max_card_w = x_slot_step * BS_CARD_SLOT_RATIO;
    double max_card_h = y_slot_step * BS_CARD_SLOT_RATIO;
    double card_w = 0.0;
    double card_h = 0.0;
    if (max_card_w / max_card_h > card_aspect) {
        card_h = max_card_h;
        card_w = card_h * card_aspect;
    } else {
        card_w = max_card_w;
        card_h = card_w / card_aspect;
    }

    double x_base_offset = pad;
    double y_base_offset = pad;
    if (x_slot_step > card_w * 1.5) {
        x_slot_step = card_w * 1.5;
        x_base_offset = pad + (usable_w - x_slot_step * span_w) * 0.5;
    }
    if (y_slot_step > card_h * 1.5) {
        y_slot_step = card_h * 1.5;
    }

    double x_offset = (x_slot_step - card_w) * 0.5;
    double y_offset = (y_slot_step - card_h) * 0.5;

    layout->view_w = view_w;
    layout->view_h = view_h;
    layout->board_w = board_w;
    layout->board_h = board_h;
    layout->card_w = card_w;
    layout->card_h = card_h;
    layout->card_aspect = card_aspect;
    layout->x_slot_step = x_slot_step;
    layout->y_slot_step = y_slot_step;
    layout->x_offset = x_offset;
    layout->y_offset = y_offset;
    layout->hidden_slot_id = hidden_slot_id;
    layout->hidden_suffix_count = hidden_suffix_count;
    layout->slot_count = slot_count;

    size_t card_cursor = 0;
    for (size_t i = 0; i < slot_count; ++i) {
        const bs_slot_t *slot = bs_engine_get_slot(engine, i);
        bs_layout_slot_t *ls = &layout->slots[i];
        memset(ls, 0, sizeof(*ls));
        if (!slot) {
            continue;
        }
        if (is_slot_offboard(slot, board_w, board_h)) {
            ls->slot_index = i;
            ls->slot_id = slot->id;
            ls->type = slot->type;
            ls->expansion_mode = slot->expansion_mode;
            ls->expansion_depth = slot->expansion_depth;
            ls->visible = false;
            ls->total_cards = slot->card_count;
            continue;
        }

        double raw_x = isfinite(slot->x) ? (slot->x - min_sx) : 0.0;
        double raw_y = isfinite(slot->y) ? (slot->y - min_sy) : 0.0;
        double sx = x_base_offset + x_slot_step * raw_x + x_offset;
        double sy = y_base_offset + y_slot_step * raw_y + y_offset;

        /* Guarantee slot base rect stays strictly inside [0, view_w] x [0, view_h]. */
        if (sx < 0.0) sx = 0.0;
        if (sy < 0.0) sy = 0.0;
        if (sx + card_w > view_w) sx = view_w - card_w;
        if (sy + card_h > view_h) sy = view_h - card_h;

        size_t eff = compute_effective_cards(slot, hidden_slot_id, hidden_suffix_count);
        size_t first_vis = 0;
        size_t vis = 0;
        compute_visible_range(slot->expansion_mode, slot->expansion_depth, eff, &first_vis, &vis);

        double step_x = 0.0;
        double step_y = 0.0;
        if (vis > 1u) {
            if (slot->expansion_mode == BS_EXPAND_DOWN ||
                slot->expansion_mode == BS_EXPAND_PARTIAL_DOWN) {
                double max_dy = slot->dy_set ? slot->dy : BS_DEFAULT_CARD_STEP;
                if (!isfinite(max_dy) || max_dy < 0.0) {
                    max_dy = 0.0;
                }
                double desired = max_dy * card_h;
                double avail_h = (view_h - pad) - (sy + card_h);
                if (avail_h < 0.0) {
                    avail_h = (view_h) - (sy + card_h);
                }
                if (avail_h < 0.0) {
                    avail_h = 0.0;
                }
                double max_fit = avail_h / (double)(vis - 1u);
                step_y = desired <= max_fit ? desired : max_fit;
            } else if (slot->expansion_mode == BS_EXPAND_RIGHT ||
                       slot->expansion_mode == BS_EXPAND_PARTIAL_RIGHT) {
                double max_dx = slot->dx_set ? slot->dx : BS_DEFAULT_CARD_STEP;
                if (!isfinite(max_dx) || max_dx < 0.0) {
                    max_dx = 0.0;
                }
                double desired = max_dx * card_w;
                double avail_w = (view_w - pad) - (sx + card_w);
                if (avail_w < 0.0) {
                    avail_w = view_w - (sx + card_w);
                }
                if (avail_w < 0.0) {
                    avail_w = 0.0;
                }
                double max_fit = avail_w / (double)(vis - 1u);
                step_x = desired <= max_fit ? desired : max_fit;
            }
        }

        ls->slot_index = i;
        ls->slot_id = slot->id;
        ls->type = slot->type;
        ls->expansion_mode = slot->expansion_mode;
        ls->expansion_depth = slot->expansion_depth;
        ls->visible = true;
        ls->slot_rect = (bs_rect_t){sx, sy, card_w, card_h};
        ls->total_cards = slot->card_count;
        ls->effective_cards = eff;
        ls->first_visible = first_vis;
        ls->visible_count = vis;
        ls->step_x = step_x;
        ls->step_y = step_y;
        ls->cards = vis > 0 ? &layout->cards[card_cursor] : NULL;

        for (size_t k = 0; k < vis; ++k) {
            size_t cidx = first_vis + k;
            bs_layout_card_t *lc = &layout->cards[card_cursor++];
            lc->card_index = cidx;
            lc->card = slot->cards[cidx];
            lc->rect = (bs_rect_t){
                sx + (double)k * step_x,
                sy + (double)k * step_y,
                card_w,
                card_h
            };
        }

        if (vis > 0) {
            double total_w = card_w + (double)(vis - 1u) * step_x;
            double total_h = card_h + (double)(vis - 1u) * step_y;
            ls->bounds_rect = (bs_rect_t){sx, sy, total_w, total_h};
        } else {
            ls->bounds_rect = ls->slot_rect;
        }
    }

    return true;
}

bs_hit_result_t bs_layout_hit_test(const bs_board_layout_t *layout, double px, double py) {
    bs_hit_result_t res = {false, 0, -1, -1};
    if (!layout || layout->slot_count == 0 || !isfinite(px) || !isfinite(py)) {
        return res;
    }

    /* 1. Cards take priority over empty slot placeholders (reverse draw order). */
    for (size_t i = layout->slot_count; i > 0; --i) {
        const bs_layout_slot_t *ls = &layout->slots[i - 1u];
        if (!ls->visible) {
            continue;
        }
        for (size_t k = ls->visible_count; k > 0; --k) {
            const bs_layout_card_t *lc = &ls->cards[k - 1u];
            if (rect_contains(lc->rect, px, py)) {
                res.hit = true;
                res.slot_index = ls->slot_index;
                res.slot_id = ls->slot_id;
                res.card_index = (int)lc->card_index;
                return res;
            }
        }
    }

    /* 2. Empty slot placeholders (or slots whose cards were hidden). */
    for (size_t i = layout->slot_count; i > 0; --i) {
        const bs_layout_slot_t *ls = &layout->slots[i - 1u];
        if (!ls->visible) {
            continue;
        }
        if (rect_contains(ls->slot_rect, px, py)) {
            res.hit = true;
            res.slot_index = ls->slot_index;
            res.slot_id = ls->slot_id;
            res.card_index = -1;
            return res;
        }
    }

    return res;
}

size_t bs_layout_find_drop_candidates(const bs_board_layout_t *layout,
                                      bs_rect_t lead_rect,
                                      bs_drop_candidate_t *out_candidates,
                                      size_t max_candidates) {
    if (!layout || !out_candidates || max_candidates == 0 || layout->slot_count == 0) {
        return 0;
    }

    double lead_cx = lead_rect.x + lead_rect.w * 0.5;
    double lead_cy = lead_rect.y + lead_rect.h * 0.5;

    size_t count = 0;
    for (size_t i = 0; i < layout->slot_count; ++i) {
        const bs_layout_slot_t *ls = &layout->slots[i];
        if (!ls->visible) {
            continue;
        }
        double area = rect_intersection_area(lead_rect, ls->bounds_rect);
        if (area <= 0.0) {
            continue;
        }
        bs_rect_t target_top = (ls->visible_count > 0)
            ? ls->cards[ls->visible_count - 1u].rect
            : ls->slot_rect;
        double dst_cx = target_top.x + target_top.w * 0.5;
        double dst_cy = target_top.y + target_top.h * 0.5;
        double dx = lead_cx - dst_cx;
        double dy = lead_cy - dst_cy;
        bs_drop_candidate_t cand = {
            .slot_index = ls->slot_index,
            .slot_id = ls->slot_id,
            .overlap_area = area,
            .center_dist_sq = dx * dx + dy * dy
        };

        /* Insertion sort descending by overlap_area, then ascending by center_dist_sq. */
        size_t pos = count < max_candidates ? count : max_candidates;
        while (pos > 0) {
            const bs_drop_candidate_t *prev = &out_candidates[pos - 1u];
            bool better = (cand.overlap_area > prev->overlap_area + 1e-6) ||
                          (fabs(cand.overlap_area - prev->overlap_area) <= 1e-6 &&
                           cand.center_dist_sq < prev->center_dist_sq);
            if (!better) {
                break;
            }
            if (pos < max_candidates) {
                out_candidates[pos] = out_candidates[pos - 1u];
            }
            pos--;
        }
        if (pos < max_candidates) {
            out_candidates[pos] = cand;
            if (count < max_candidates) {
                count++;
            }
        }
    }
    return count;
}

const bs_layout_slot_t *bs_layout_find_slot_by_id(const bs_board_layout_t *layout, int slot_id) {
    if (!layout) {
        return NULL;
    }
    for (size_t i = 0; i < layout->slot_count; ++i) {
        if (layout->slots[i].slot_id == slot_id) {
            return &layout->slots[i];
        }
    }
    return NULL;
}

static int layout_slot_top_card_index(const bs_layout_slot_t *ls) {
    if (!ls || !ls->visible || ls->visible_count == 0 || !ls->cards) {
        return -1;
    }
    return (int)ls->cards[ls->visible_count - 1u].card_index;
}

static bool layout_slot_find_visible_pos(const bs_layout_slot_t *ls, int card_index, size_t *out_pos) {
    if (!ls || !ls->visible || card_index < 0 || !ls->cards) {
        return false;
    }
    for (size_t k = 0; k < ls->visible_count; ++k) {
        if ((int)ls->cards[k].card_index == card_index) {
            if (out_pos) {
                *out_pos = k;
            }
            return true;
        }
    }
    return false;
}

static const bs_layout_slot_t *layout_first_visible_slot(const bs_board_layout_t *layout) {
    if (!layout || !layout->slots) {
        return NULL;
    }
    for (size_t i = 0; i < layout->slot_count; ++i) {
        if (layout->slots[i].visible) {
            return &layout->slots[i];
        }
    }
    return NULL;
}

bool bs_layout_revalidate_focus(const bs_board_layout_t *layout,
                                int cur_slot_id,
                                int cur_card_index,
                                int *out_slot_id,
                                int *out_card_index) {
    if (out_slot_id) *out_slot_id = -1;
    if (out_card_index) *out_card_index = -1;
    if (!layout || layout->slot_count == 0) {
        return false;
    }

    const bs_layout_slot_t *ls = (cur_slot_id >= 0) ? bs_layout_find_slot_by_id(layout, cur_slot_id) : NULL;
    if (!ls || !ls->visible) {
        ls = layout_first_visible_slot(layout);
        if (!ls) {
            return false;
        }
        if (out_slot_id) *out_slot_id = ls->slot_id;
        if (out_card_index) *out_card_index = layout_slot_top_card_index(ls);
        return true;
    }

    if (out_slot_id) *out_slot_id = ls->slot_id;
    if (ls->visible_count == 0) {
        if (out_card_index) *out_card_index = -1;
        return true;
    }

    if (layout_slot_find_visible_pos(ls, cur_card_index, NULL)) {
        if (out_card_index) *out_card_index = cur_card_index;
    } else {
        if (out_card_index) *out_card_index = layout_slot_top_card_index(ls);
    }
    return true;
}

bool bs_layout_nav_move(const bs_board_layout_t *layout,
                        int cur_slot_id,
                        int cur_card_index,
                        bs_nav_dir_t dir,
                        int *out_slot_id,
                        int *out_card_index) {
    if (out_slot_id) *out_slot_id = -1;
    if (out_card_index) *out_card_index = -1;
    if (!layout || layout->slot_count == 0) {
        return false;
    }

    const bs_layout_slot_t *ls = (cur_slot_id >= 0) ? bs_layout_find_slot_by_id(layout, cur_slot_id) : NULL;
    if (!ls || !ls->visible) {
        return bs_layout_revalidate_focus(layout, -1, -1, out_slot_id, out_card_index);
    }

    size_t cur_pos = 0;
    int valid_card_idx = -1;
    if (ls->visible_count > 0 && ls->cards) {
        if (layout_slot_find_visible_pos(ls, cur_card_index, &cur_pos)) {
            valid_card_idx = cur_card_index;
        } else {
            cur_pos = ls->visible_count - 1u;
            valid_card_idx = (int)ls->cards[cur_pos].card_index;
        }
    }

    if (ls->visible_count > 1u && ls->cards) {
        bool is_down_exp = (ls->expansion_mode == BS_EXPAND_DOWN ||
                            ls->expansion_mode == BS_EXPAND_PARTIAL_DOWN);
        bool is_right_exp = (ls->expansion_mode == BS_EXPAND_RIGHT ||
                             ls->expansion_mode == BS_EXPAND_PARTIAL_RIGHT);
        if (is_down_exp) {
            if (dir == BS_NAV_UP && cur_pos > 0u) {
                if (out_slot_id) *out_slot_id = ls->slot_id;
                if (out_card_index) *out_card_index = (int)ls->cards[cur_pos - 1u].card_index;
                return true;
            }
            if (dir == BS_NAV_DOWN && (cur_pos + 1u) < ls->visible_count) {
                if (out_slot_id) *out_slot_id = ls->slot_id;
                if (out_card_index) *out_card_index = (int)ls->cards[cur_pos + 1u].card_index;
                return true;
            }
        } else if (is_right_exp) {
            if (dir == BS_NAV_LEFT && cur_pos > 0u) {
                if (out_slot_id) *out_slot_id = ls->slot_id;
                if (out_card_index) *out_card_index = (int)ls->cards[cur_pos - 1u].card_index;
                return true;
            }
            if (dir == BS_NAV_RIGHT && (cur_pos + 1u) < ls->visible_count) {
                if (out_slot_id) *out_slot_id = ls->slot_id;
                if (out_card_index) *out_card_index = (int)ls->cards[cur_pos + 1u].card_index;
                return true;
            }
        }
    }

    double cur_cx = ls->slot_rect.x + ls->slot_rect.w * 0.5;
    double cur_cy = ls->slot_rect.y + ls->slot_rect.h * 0.5;
    double tier_thresh = (dir == BS_NAV_LEFT || dir == BS_NAV_RIGHT)
        ? (layout->card_h * 0.5)
        : (layout->card_w * 0.5);
    const double eps = 1.0;

    const bs_layout_slot_t *best = NULL;
    int best_tier = 2;
    double best_score = 0.0;

    for (size_t i = 0; i < layout->slot_count; ++i) {
        const bs_layout_slot_t *cand = &layout->slots[i];
        if (!cand->visible || cand->slot_id == ls->slot_id) {
            continue;
        }
        double cand_cx = cand->slot_rect.x + cand->slot_rect.w * 0.5;
        double cand_cy = cand->slot_rect.y + cand->slot_rect.h * 0.5;
        double dx = cand_cx - cur_cx;
        double dy = cand_cy - cur_cy;
        double primary = 0.0;
        double cross = 0.0;

        switch (dir) {
            case BS_NAV_LEFT:
                if (dx >= -eps) continue;
                primary = -dx;
                cross = fabs(dy);
                break;
            case BS_NAV_RIGHT:
                if (dx <= eps) continue;
                primary = dx;
                cross = fabs(dy);
                break;
            case BS_NAV_UP:
                if (dy >= -eps) continue;
                primary = -dy;
                cross = fabs(dx);
                break;
            case BS_NAV_DOWN:
                if (dy <= eps) continue;
                primary = dy;
                cross = fabs(dx);
                break;
            default:
                continue;
        }

        int tier = (cross <= tier_thresh) ? 0 : 1;
        double score = primary * primary + 2.0 * cross * cross;
        bool take = false;
        if (!best) {
            take = true;
        } else if (tier < best_tier) {
            take = true;
        } else if (tier == best_tier) {
            if (score < best_score - 1e-6) {
                take = true;
            } else if (fabs(score - best_score) <= 1e-6 && cand->slot_id < best->slot_id) {
                take = true;
            }
        }
        if (take) {
            best = cand;
            best_tier = tier;
            best_score = score;
        }
    }

    if (best) {
        if (out_slot_id) *out_slot_id = best->slot_id;
        if (out_card_index) *out_card_index = layout_slot_top_card_index(best);
        return true;
    }

    if (out_slot_id) *out_slot_id = ls->slot_id;
    if (out_card_index) *out_card_index = valid_card_idx;
    return true;
}
