#ifndef BS_WIN32_DIALOGS_H
#define BS_WIN32_DIALOGS_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "bs_controller_core.h"

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BS_OUTCOME_NONE = 0,
    BS_OUTCOME_NEW_DEAL = 1,
    BS_OUTCOME_RESTART = 2,
    BS_OUTCOME_UNDO = 3
} bs_win32_outcome_action_t;

typedef void (*bs_win32_save_cb)(void *ctx);

bool bs_win32_dialog_select_game(HWND owner,
                                 HINSTANCE hinst,
                                 bs_ctrl_t *ctrl,
                                 bs_win32_save_cb save_cb,
                                 void *save_ctx,
                                 char *out_game_id,
                                 size_t out_cap);

bool bs_win32_dialog_seeded_deal(HWND owner,
                                 HINSTANCE hinst,
                                 uint64_t current_seed,
                                 uint64_t *out_seed);

void bs_win32_dialog_statistics(HWND owner,
                                HINSTANCE hinst,
                                bs_ctrl_t *ctrl,
                                bs_win32_save_cb save_cb,
                                void *save_ctx);

bs_win32_outcome_action_t bs_win32_dialog_outcome(HWND owner,
                                                  HINSTANCE hinst,
                                                  const bs_ctrl_t *ctrl,
                                                  bool won);

void bs_win32_dialog_about(HWND owner);

#endif /* BS_WIN32_DIALOGS_H */
