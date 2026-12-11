#ifndef BS_LAYOUT_H
#define BS_LAYOUT_H

#include "bs_engine.h"

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double x;
    double y;
    double w;
    double h;
} bs_rect_t;

typedef struct {
    size_t card_index; /* true index in slot->cards (0..card_count-1) */
    bs_card_t card;
    bs_rect_t rect;
} bs_layout_card_t;

typedef struct {
    size_t slot_index; /* index in bs_engine_get_slot(engine, slot_index) */
    int slot_id;       /* slot->id from engine */
    bs_slot_type_t type;
    bs_expansion_mode_t expansion_mode;
    int expansion_depth;
    bool visible;
    bs_rect_t slot_rect;
    bs_rect_t bounds_rect;
    size_t total_cards;
    size_t effective_cards;
    size_t first_visible;
    size_t visible_count;
    double step_x;
    double step_y;
    bs_layout_card_t *cards;
} bs_layout_slot_t;

typedef struct {
    double view_w;
    double view_h;
    double board_w;
    double board_h;
    double card_w;
    double card_h;
    double card_aspect;
    double x_slot_step;
    double y_slot_step;
    double x_offset;
    double y_offset;
    int hidden_slot_id;
    size_t hidden_suffix_count;
    bs_layout_slot_t *slots;
    size_t slot_count;
    bs_layout_card_t *cards;
    size_t card_capacity;
    size_t slot_capacity;
} bs_board_layout_t;

typedef struct {
    bool hit;
    size_t slot_index;
    int slot_id;
    int card_index; /* 0..card_count-1 if card hit, -1 if empty slot hit */
} bs_hit_result_t;

typedef struct {
    size_t slot_index;
    int slot_id;
    double overlap_area;
    double center_dist_sq;
} bs_drop_candidate_t;

typedef enum {
    BS_NAV_LEFT = 0,
    BS_NAV_RIGHT = 1,
    BS_NAV_UP = 2,
    BS_NAV_DOWN = 3
} bs_nav_dir_t;

void bs_layout_init(bs_board_layout_t *layout);
void bs_layout_free(bs_board_layout_t *layout);

bool bs_layout_compute(bs_board_layout_t *layout,
                       const bs_engine_t *engine,
                       double view_w,
                       double view_h,
                       double card_aspect,
                       int hidden_slot_id,
                       size_t hidden_suffix_count);

bs_hit_result_t bs_layout_hit_test(const bs_board_layout_t *layout, double px, double py);

size_t bs_layout_find_drop_candidates(const bs_board_layout_t *layout,
                                      bs_rect_t lead_rect,
                                      bs_drop_candidate_t *out_candidates,
                                      size_t max_candidates);

const bs_layout_slot_t *bs_layout_find_slot_by_id(const bs_board_layout_t *layout, int slot_id);

bool bs_layout_revalidate_focus(const bs_board_layout_t *layout,
                                int cur_slot_id,
                                int cur_card_index,
                                int *out_slot_id,
                                int *out_card_index);

bool bs_layout_nav_move(const bs_board_layout_t *layout,
                        int cur_slot_id,
                        int cur_card_index,
                        bs_nav_dir_t dir,
                        int *out_slot_id,
                        int *out_card_index);

#ifdef __cplusplus
}
#endif

#endif /* BS_LAYOUT_H */
