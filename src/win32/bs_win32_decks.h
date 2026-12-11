#ifndef BS_WIN32_DECKS_H
#define BS_WIN32_DECKS_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "bs_engine.h"

#include <windows.h>
#include <gdiplus.h>
#include <stdbool.h>

#define BS_WIN32_DECK_CARD_COUNT 55u

typedef struct {
    wchar_t active_deck[64];
    double card_aspect;
    UINT card_px_w;
    UINT card_px_h;
    GpImage *images[BS_WIN32_DECK_CARD_COUNT];
} bs_win32_deck_t;

void bs_win32_deck_init(bs_win32_deck_t *deck);
void bs_win32_deck_free(bs_win32_deck_t *deck);

bool bs_win32_deck_load(bs_win32_deck_t *deck, const wchar_t *decks_root_w, const char *deck_id);
GpImage *bs_win32_deck_image_for_card(const bs_win32_deck_t *deck, bs_card_t card);

void bs_win32_draw_card(GpGraphics *g,
                        HDC hdc,
                        const bs_win32_deck_t *deck,
                        bs_card_t card,
                        int x,
                        int y,
                        int w,
                        int h,
                        bool lifted);

#endif /* BS_WIN32_DECKS_H */
