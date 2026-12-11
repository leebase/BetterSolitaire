#ifndef BS_RETRO_UI_H
#define BS_RETRO_UI_H

#include "bs_controller_core.h"
#include "bs_sdl2_loader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BS_SOUND_MOVE = 0,
    BS_SOUND_DEAL = 1,
    BS_SOUND_REJECTED = 2,
    BS_SOUND_WIN = 3
} bs_sound_cue_t;

typedef enum {
    BS_MODAL_NONE = 0,
    BS_MODAL_SELECT_GAME = 1,
    BS_MODAL_SEEDED_DEAL = 2,
    BS_MODAL_STATISTICS = 3,
    BS_MODAL_OUTCOME = 4,
    BS_MODAL_CONFIRM = 5,
    BS_MODAL_ABOUT = 6,
    BS_MODAL_NOTICE = 7
} bs_retro_modal_t;

typedef struct {
    void *ctx;
    void (*save_ini)(void *ctx);
    void (*play_cue)(void *ctx, bs_sound_cue_t cue);
    bool (*get_sound_enabled)(void *ctx);
    void (*set_sound_enabled)(void *ctx, bool enabled);
    void (*request_quit)(void *ctx);
    void (*update_title)(void *ctx, const char *title);
} bs_retro_host_cbs_t;

typedef struct bs_retro_ui bs_retro_ui_t;

bs_retro_ui_t *bs_retro_ui_create(bs_sdl2_api_t *api,
                                  bs_sdl_renderer_t *renderer,
                                  bs_ctrl_t *ctrl,
                                  const char *decks_dir,
                                  const bs_retro_host_cbs_t *cbs,
                                  int win_w,
                                  int win_h);
void bs_retro_ui_destroy(bs_retro_ui_t *ui);

void bs_retro_ui_set_renderer(bs_retro_ui_t *ui, bs_sdl_renderer_t *renderer);
void bs_retro_ui_resize(bs_retro_ui_t *ui, int win_w, int win_h);
bool bs_retro_ui_load_deck(bs_retro_ui_t *ui, const char *deck_id);

/* Event routing: returns true if UI state changed or needs redraw. */
bool bs_retro_ui_handle_event(bs_retro_ui_t *ui, const bs_sdl_event_t *ev);

/* Autoplay & prompt helpers (strictly main-thread) */
void bs_retro_ui_maybe_prompt_outcome(bs_retro_ui_t *ui);
void bs_retro_ui_show_notice(bs_retro_ui_t *ui, const char *title, const char *message);
void bs_retro_ui_open_select_game(bs_retro_ui_t *ui);
void bs_retro_ui_open_seeded_deal(bs_retro_ui_t *ui);
void bs_retro_ui_open_statistics(bs_retro_ui_t *ui);
void bs_retro_ui_open_about(bs_retro_ui_t *ui);

/* Rendering */
void bs_retro_ui_render(bs_retro_ui_t *ui);

/* Inspection & smoke-test helpers */
bs_sdl_rect_t bs_retro_ui_board_rect(const bs_retro_ui_t *ui);
bool bs_retro_ui_is_menu_open(const bs_retro_ui_t *ui);
bs_retro_modal_t bs_retro_ui_modal_kind(const bs_retro_ui_t *ui);
bool bs_retro_ui_menu_header_rect(const bs_retro_ui_t *ui, int menu_idx, bs_sdl_rect_t *out_rect);
bool bs_retro_ui_toolbar_button_rect(const bs_retro_ui_t *ui, int btn_idx, bs_sdl_rect_t *out_rect);
size_t bs_retro_ui_select_game_row_count(const bs_retro_ui_t *ui);
const char *bs_retro_ui_select_game_selected_id(const bs_retro_ui_t *ui);
int bs_retro_ui_modal_focus_index(const bs_retro_ui_t *ui);
const char *bs_retro_ui_select_game_search(const bs_retro_ui_t *ui);
double bs_retro_ui_card_aspect(const bs_retro_ui_t *ui);

#ifdef __cplusplus
}
#endif

#endif /* BS_RETRO_UI_H */
