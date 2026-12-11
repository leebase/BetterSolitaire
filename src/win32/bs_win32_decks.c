#include "bs_win32_decks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const wchar_t *const k_suits_w[4] = {
    L"club", L"diamond", L"heart", L"spade"
};

static const wchar_t *const k_ranks_w[13] = {
    L"1", L"2", L"3", L"4", L"5", L"6", L"7",
    L"8", L"9", L"10", L"jack", L"queen", L"king"
};

enum {
    IDX_JOKER_BLACK = 52,
    IDX_JOKER_RED = 53,
    IDX_BACK = 54
};

void bs_win32_deck_init(bs_win32_deck_t *deck) {
    if (!deck) return;
    memset(deck, 0, sizeof(*deck));
    deck->card_aspect = 240.0 / 336.0;
    deck->card_px_w = 240u;
    deck->card_px_h = 336u;
}

void bs_win32_deck_free(bs_win32_deck_t *deck) {
    if (!deck) return;
    for (size_t i = 0; i < BS_WIN32_DECK_CARD_COUNT; ++i) {
        if (deck->images[i]) {
            GdipDisposeImage(deck->images[i]);
            deck->images[i] = NULL;
        }
    }
    deck->active_deck[0] = L'\0';
}

static bool utf8_to_wide_buf(const char *src, wchar_t *dst, int dst_chars) {
    if (!src || !dst || dst_chars <= 0) return false;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, dst, dst_chars);
    return n > 0;
}

static void key_for_index(size_t idx, wchar_t *out_w, size_t cap) {
    if (idx < 52u) {
        size_t suit = idx / 13u;
        size_t rank = idx % 13u;
        _snwprintf(out_w, cap, L"%s_%s", k_suits_w[suit], k_ranks_w[rank]);
    } else if (idx == IDX_JOKER_BLACK) {
        _snwprintf(out_w, cap, L"joker_black");
    } else if (idx == IDX_JOKER_RED) {
        _snwprintf(out_w, cap, L"joker_red");
    } else {
        _snwprintf(out_w, cap, L"back");
    }
    out_w[cap - 1u] = L'\0';
}

bool bs_win32_deck_load(bs_win32_deck_t *deck, const wchar_t *decks_root_w, const char *deck_id) {
    if (!deck || !decks_root_w || !deck_id || deck_id[0] == '\0') {
        return false;
    }

    wchar_t deck_w[64];
    if (!utf8_to_wide_buf(deck_id, deck_w, (int)(sizeof(deck_w) / sizeof(deck_w[0])))) {
        return false;
    }

    size_t root_len = wcslen(decks_root_w);
    size_t path_cap = root_len + 128u;
    wchar_t *path_buf = (wchar_t *)malloc(path_cap * sizeof(wchar_t));
    if (!path_buf) return false;

    GpImage *loaded[BS_WIN32_DECK_CARD_COUNT];
    memset(loaded, 0, sizeof(loaded));

    bool all_ok = true;
    for (size_t i = 0; i < BS_WIN32_DECK_CARD_COUNT; ++i) {
        wchar_t key[32];
        key_for_index(i, key, sizeof(key) / sizeof(key[0]));
        _snwprintf(path_buf, path_cap, L"%s\\%s\\%s.png", decks_root_w, deck_w, key);
        path_buf[path_cap - 1u] = L'\0';

        GpBitmap *bmp = NULL;
        if (GdipCreateBitmapFromFile(path_buf, &bmp) != Ok || !bmp) {
            all_ok = false;
            break;
        }
        loaded[i] = (GpImage *)bmp;
    }
    free(path_buf);

    if (!all_ok) {
        for (size_t i = 0; i < BS_WIN32_DECK_CARD_COUNT; ++i) {
            if (loaded[i]) {
                GdipDisposeImage(loaded[i]);
            }
        }
        return false;
    }

    UINT w = 240u, h = 336u;
    if (loaded[IDX_BACK]) {
        (void)GdipGetImageWidth(loaded[IDX_BACK], &w);
        (void)GdipGetImageHeight(loaded[IDX_BACK], &h);
    }
    if (w == 0u || h == 0u) {
        w = 240u;
        h = 336u;
    }

    bs_win32_deck_free(deck);
    memcpy(deck->images, loaded, sizeof(loaded));
    wcsncpy(deck->active_deck, deck_w, (sizeof(deck->active_deck) / sizeof(deck->active_deck[0])) - 1u);
    deck->active_deck[(sizeof(deck->active_deck) / sizeof(deck->active_deck[0])) - 1u] = L'\0';
    deck->card_px_w = w;
    deck->card_px_h = h;
    deck->card_aspect = (double)w / (double)h;
    return true;
}

GpImage *bs_win32_deck_image_for_card(const bs_win32_deck_t *deck, bs_card_t card) {
    if (!deck) return NULL;
    if (!bs_card_face_up(card)) {
        return deck->images[IDX_BACK];
    }
    uint8_t rank = bs_card_rank(card);
    uint8_t suit = bs_card_suit(card);
    if (rank == 0u) {
        bool black = (suit == 0u || suit == 3u);
        return deck->images[black ? IDX_JOKER_BLACK : IDX_JOKER_RED];
    }
    size_t r_idx = 0u;
    if (rank == 1u || rank == 14u) {
        r_idx = 0u; /* Rank 14 maps to Ace art */
    } else if (rank >= 2u && rank <= 13u) {
        r_idx = (size_t)(rank - 1u);
    } else {
        return deck->images[IDX_BACK];
    }
    size_t idx = (size_t)(suit & 0x03u) * 13u + r_idx;
    return (idx < 52u) ? deck->images[idx] : deck->images[IDX_BACK];
}

static void add_round_rect_path(GpPath *path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    GdipAddPathArc(path, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(path, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(path);
}

static void draw_card_gdi_fallback(HDC hdc, bs_card_t card, int x, int y, int w, int h) {
    int r = (w / 14 > 4) ? (w / 14) : 4;
    if (r > 10) r = 10;

    if (!bs_card_face_up(card)) {
        HBRUSH br = CreateSolidBrush(RGB(27, 94, 58));
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(230, 224, 200));
        HGDIOBJ old_br = SelectObject(hdc, br);
        HGDIOBJ old_pen = SelectObject(hdc, pen);
        RoundRect(hdc, x, y, x + w, y + h, r * 2, r * 2);
        SelectObject(hdc, old_br);
        SelectObject(hdc, old_pen);
        DeleteObject(br);
        DeleteObject(pen);
        return;
    }

    HBRUSH br = CreateSolidBrush(RGB(248, 247, 243));
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(40, 40, 40));
    HGDIOBJ old_br = SelectObject(hdc, br);
    HGDIOBJ old_pen = SelectObject(hdc, pen);
    RoundRect(hdc, x, y, x + w, y + h, r * 2, r * 2);
    SelectObject(hdc, old_br);
    SelectObject(hdc, old_pen);
    DeleteObject(br);
    DeleteObject(pen);

    uint8_t rank = bs_card_rank(card);
    uint8_t suit = bs_card_suit(card);
    bool red = (suit == 1u || suit == 2u);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, red ? RGB(196, 30, 38) : RGB(24, 24, 28));

    static const wchar_t *const k_rnames[15] = {
        L"JK", L"A", L"2", L"3", L"4", L"5", L"6", L"7",
        L"8", L"9", L"10", L"J", L"Q", L"K", L"A"
    };
    static const wchar_t *const k_snames[4] = {
        L"\x2663", L"\x2666", L"\x2665", L"\x2660"
    };
    const wchar_t *rtxt = (rank <= 14u) ? k_rnames[rank] : L"?";
    const wchar_t *stxt = (rank == 0u) ? L"\x2605" : k_snames[suit & 0x03u];
    wchar_t label[16];
    _snwprintf(label, 16, L"%s%s", rtxt, stxt);
    label[15] = L'\0';
    RECT tr = {x + 5, y + 4, x + w - 4, y + h - 4};
    DrawTextW(hdc, label, -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE);
}

void bs_win32_draw_card(GpGraphics *g,
                        HDC hdc,
                        const bs_win32_deck_t *deck,
                        bs_card_t card,
                        int x,
                        int y,
                        int w,
                        int h,
                        bool lifted) {
    if (w <= 0 || h <= 0) return;

    GpImage *img = bs_win32_deck_image_for_card(deck, card);
    if (!g || !img) {
        if (hdc) {
            draw_card_gdi_fallback(hdc, card, x, y, w, h);
        }
        return;
    }

    REAL rad = (REAL)w * 0.055f;
    if (rad < 3.0f) rad = 3.0f;
    if (rad > 9.0f) rad = 9.0f;

    /* Crisp drop shadow */
    GpPath *shadow_path = NULL;
    if (GdipCreatePath(FillModeAlternate, &shadow_path) == Ok && shadow_path) {
        REAL sx = (REAL)x + (lifted ? 2.0f : 1.0f);
        REAL sy = (REAL)y + (lifted ? 7.0f : 2.5f);
        add_round_rect_path(shadow_path, sx, sy, (REAL)w, (REAL)h, rad);
        GpSolidFill *sbrush = NULL;
        ARGB scol = lifted ? 0x7A000000u : 0x4D000000u;
        if (GdipCreateSolidFill(scol, &sbrush) == Ok && sbrush) {
            GdipFillPath(g, (GpBrush *)sbrush, shadow_path);
            GdipDeleteBrush((GpBrush *)sbrush);
        }
        GdipDeletePath(shadow_path);
    }

    /* Clipped high-quality PNG draw */
    GpPath *clip_path = NULL;
    if (GdipCreatePath(FillModeAlternate, &clip_path) == Ok && clip_path) {
        add_round_rect_path(clip_path, (REAL)x, (REAL)y, (REAL)w, (REAL)h, rad);
        GraphicsState state = 0;
        GdipSaveGraphics(g, &state);
        GdipSetClipPath(g, clip_path, CombineModeReplace);
        GdipDrawImageRectI(g, img, x, y, w, h);
        GdipRestoreGraphics(g, state);

        GpPen *edge_pen = NULL;
        if (GdipCreatePen1(0x30000000u, 1.0f, UnitPixel, &edge_pen) == Ok && edge_pen) {
            GdipDrawPath(g, edge_pen, clip_path);
            GdipDeletePen(edge_pen);
        }
        GdipDeletePath(clip_path);
    } else {
        GdipDrawImageRectI(g, img, x, y, w, h);
    }
}
