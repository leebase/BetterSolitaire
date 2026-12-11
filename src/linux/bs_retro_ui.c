#include "bs_retro_ui.h"
#include "bs_catalog.h"
#include "bs_font8x16.h"
#include "bs_png.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BS_MENUBAR_H 24
#define BS_TOOLBAR_H 34
#define BS_STATUSBAR_H 24
#define BS_CHROME_TOP_H (BS_MENUBAR_H + BS_TOOLBAR_H)

#define BS_FONT_W 8
#define BS_FONT_H 16

typedef struct {
    uint8_t r, g, b, a;
} bs_color_t;

static const bs_color_t k_col_face      = {192, 192, 192, 255}; /* #C0C0C0 */
static const bs_color_t k_col_hi_outer  = {255, 255, 255, 255}; /* #FFFFFF */
static const bs_color_t k_col_hi_inner  = {223, 223, 223, 255}; /* #DFDFDF */
static const bs_color_t k_col_sh_inner  = {128, 128, 128, 255}; /* #808080 */
static const bs_color_t k_col_sh_outer  = {64, 64, 64, 255};    /* #404040 */
static const bs_color_t k_col_navy      = {0, 0, 128, 255};     /* #000080 */
static const bs_color_t k_col_navy_hi   = {16, 132, 208, 255};  /* #1084D0 */
static const bs_color_t k_col_black     = {0, 0, 0, 255};
static const bs_color_t k_col_white     = {255, 255, 255, 255};
static const bs_color_t k_col_red       = {168, 0, 0, 255};
static const bs_color_t k_col_gold      = {255, 217, 51, 255};
static const bs_color_t k_col_cyan      = {76, 235, 255, 255};

enum {
    CMD_NONE = 0,
    CMD_NEW_DEAL,
    CMD_RESTART_DEAL,
    CMD_SEEDED_DEAL,
    CMD_SELECT_GAME,
    CMD_TOGGLE_FAVORITE,
    CMD_STATISTICS,
    CMD_QUICK_KLONDIKE,
    CMD_QUICK_FREECELL,
    CMD_QUICK_SPIDER,
    CMD_DEAL,
    CMD_UNDO,
    CMD_REDO,
    CMD_HINT,
    CMD_EXIT,
    CMD_SOUND_TOGGLE,
    CMD_ABOUT,
    CMD_RECENT_BASE = 100,
    CMD_OPTION_BASE = 200,
    CMD_DECK_BASE   = 300,
    CMD_THEME_BASE  = 400
};

enum {
    SUBMENU_NONE = 0,
    SUBMENU_QUICK_SWITCH = 1,
    SUBMENU_RECENTS = 2,
    SUBMENU_DECKS = 3,
    SUBMENU_THEMES = 4
};

enum {
    TB_NEW = 0,
    TB_RESTART,
    TB_DEAL,
    TB_UNDO,
    TB_REDO,
    TB_HINT,
    TB_GAMES,
    TB_STATS,
    TB_FAV,
    TB_COUNT
};

typedef struct {
    char label[64];
    char shortcut[20];
    int cmd_id;
    int submenu_id;
    bool enabled;
    bool separator;
    bool is_check;
    bool is_radio;
    bool checked;
} bs_menu_item_t;

typedef struct {
    int id;
    const char *label;
    bs_sdl_rect_t rect;
    bool enabled;
    bool separator_before;
} bs_tb_btn_t;

typedef enum {
    CONFIRM_NONE = 0,
    CONFIRM_OPTION_CHANGE = 1,
    CONFIRM_RESET_CURRENT = 2,
    CONFIRM_RESET_ALL = 3
} bs_confirm_kind_t;

struct bs_retro_ui {
    bs_sdl2_api_t *api;
    bs_sdl_renderer_t *renderer;
    bs_ctrl_t *ctrl;
    bs_retro_host_cbs_t cbs;
    char decks_dir[4096];

    int win_w;
    int win_h;

    /* Font atlas */
    bs_sdl_texture_t *font_tex;

    /* Card textures */
    bs_sdl_texture_t *card_tex[55];
    bool deck_loaded;
    char loaded_deck[64];
    uint32_t card_px_w;
    uint32_t card_px_h;
    double card_aspect;

    /* Menu bar & dropdown state */
    int open_menu; /* -1 or 0..3 */
    bs_menu_item_t menu_items[40];
    int menu_item_count;
    int hover_menu_item;
    int open_submenu; /* SUBMENU_* */
    bs_menu_item_t sub_items[20];
    int sub_item_count;
    int hover_sub_item;
    uint32_t option_bits[32];
    char recent_ids[12][64];

    /* Toolbar state */
    int pressed_tb_btn; /* -1 or TB_* */
    int hover_tb_btn;

    /* Modal state */
    bs_retro_modal_t modal;
    int modal_focus;
    bool text_input_active;

    /* Select Game modal state */
    int sg_tab; /* 0=All, 1=Flagships, 2=Favorites, 3=Recent */
    char sg_search[96];
    char sg_rows[128][64];
    size_t sg_row_count;
    int sg_sel;
    int sg_scroll;
    uint64_t sg_last_click_ms;
    int sg_last_click_row;

    /* Seeded Deal modal state */
    char seed_text[32];
    char seed_err[96];

    /* Statistics modal state */
    bs_game_stats_t st_rows[128];
    size_t st_row_count;
    int st_scroll;

    /* Outcome modal state */
    bool outcome_won;
    uint64_t last_prompted_deal_gen;
    bs_game_state_t last_prompted_state;

    /* Confirm modal state */
    bs_confirm_kind_t confirm_kind;
    bs_retro_modal_t confirm_return_modal;
    uint32_t confirm_option_bit;
    char confirm_title[64];
    char confirm_msg[256];

    /* Notice modal state */
    char notice_title[64];
    char notice_msg[256];

    /* Capture / title cache */
    bool mouse_captured;
    char last_title[160];
};

/* --- Small String & Time Helpers --- */

static void copy_str(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    snprintf(dst, cap, "%s", src);
}

static bool ci_contains(const char *hay, const char *needle) {
    if (!needle || needle[0] == '\0') return true;
    if (!hay) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; ++p) {
        size_t k = 0u;
        while (k < nlen && p[k] != '\0' && tolower((unsigned char)p[k]) == tolower((unsigned char)needle[k])) {
            k++;
        }
        if (k == nlen) return true;
    }
    return false;
}

static uint64_t now_ms(const bs_retro_ui_t *ui) {
    if (!ui || !ui->api || !ui->api->GetPerformanceCounter || !ui->api->GetPerformanceFrequency) return 0u;
    uint64_t freq = ui->api->GetPerformanceFrequency();
    if (freq == 0u) return 0u;
    uint64_t ticks = ui->api->GetPerformanceCounter();
    return (ticks / freq) * 1000u + ((ticks % freq) * 1000u) / freq;
}

static bool pt_in_rect(int x, int y, bs_sdl_rect_t r) {
    return x >= r.x && y >= r.y && x < (r.x + r.w) && y < (r.y + r.h);
}

static void sync_board_view_size(bs_retro_ui_t *ui) {
    if (!ui || !ui->ctrl) return;
    bs_sdl_rect_t br = bs_retro_ui_board_rect(ui);
    if (br.w > 1 && br.h > 1) {
        bs_ctrl_set_view_size(ui->ctrl, (double)br.w, (double)br.h, ui->card_aspect);
    }
}

static void sync_title(bs_retro_ui_t *ui) {
    if (!ui || !ui->ctrl || !ui->cbs.update_title) return;
    char disp[128] = {0};
    bs_catalog_format_display_name(bs_ctrl_game_id(ui->ctrl), disp, sizeof(disp));
    char title[160];
    if (disp[0] != '\0') {
        snprintf(title, sizeof(title), "BetterSolitaire - %s", disp);
    } else {
        snprintf(title, sizeof(title), "BetterSolitaire");
    }
    if (strcmp(title, ui->last_title) != 0) {
        copy_str(ui->last_title, sizeof(ui->last_title), title);
        ui->cbs.update_title(ui->cbs.ctx, title);
    }
}

static void play_cue(bs_retro_ui_t *ui, bs_sound_cue_t cue) {
    if (ui && ui->cbs.play_cue) {
        ui->cbs.play_cue(ui->cbs.ctx, cue);
    }
}

static void save_ini(bs_retro_ui_t *ui) {
    if (ui && ui->cbs.save_ini) {
        ui->cbs.save_ini(ui->cbs.ctx);
    }
}

static void release_board_capture(bs_retro_ui_t *ui) {
    if (!ui) return;
    if (ui->mouse_captured) {
        ui->api->CaptureMouse(0);
        ui->mouse_captured = false;
    }
    if (ui->ctrl) {
        bs_ctrl_on_capture_lost(ui->ctrl);
    }
}

static void set_text_input(bs_retro_ui_t *ui, bool enable) {
    if (!ui || !ui->api) return;
    if (enable && !ui->text_input_active) {
        ui->api->StartTextInput();
        ui->text_input_active = true;
    } else if (!enable && ui->text_input_active) {
        ui->api->StopTextInput();
        ui->text_input_active = false;
    }
}

/* --- Drawing Primitives (Authentic 90's 3D Chrome) --- */

static void set_col(bs_retro_ui_t *ui, bs_color_t c) {
    ui->api->SetRenderDrawColor(ui->renderer, c.r, c.g, c.b, c.a);
}

static void fill_rect(bs_retro_ui_t *ui, int x, int y, int w, int h, bs_color_t c) {
    if (w <= 0 || h <= 0) return;
    bs_sdl_rect_t r = {x, y, w, h};
    set_col(ui, c);
    ui->api->RenderFillRect(ui->renderer, &r);
}

static void draw_rect(bs_retro_ui_t *ui, int x, int y, int w, int h, bs_color_t c) {
    if (w <= 0 || h <= 0) return;
    bs_sdl_rect_t r = {x, y, w, h};
    set_col(ui, c);
    ui->api->RenderDrawRect(ui->renderer, &r);
}

static void draw_line(bs_retro_ui_t *ui, int x1, int y1, int x2, int y2, bs_color_t c) {
    set_col(ui, c);
    ui->api->RenderDrawLine(ui->renderer, x1, y1, x2, y2);
}

static void draw_bevel_panel(bs_retro_ui_t *ui, int x, int y, int w, int h, bool sunken, bool double_border, bs_color_t fill) {
    if (w < 2 || h < 2) return;
    fill_rect(ui, x, y, w, h, fill);

    bs_color_t tl1 = sunken ? k_col_sh_inner : k_col_hi_outer;
    bs_color_t br1 = sunken ? k_col_hi_outer : k_col_sh_outer;
    bs_color_t tl2 = sunken ? k_col_sh_outer : k_col_hi_inner;
    bs_color_t br2 = sunken ? k_col_hi_inner : k_col_sh_inner;

    draw_line(ui, x, y, x + w - 2, y, tl1);
    draw_line(ui, x, y, x, y + h - 2, tl1);
    draw_line(ui, x, y + h - 1, x + w - 1, y + h - 1, br1);
    draw_line(ui, x + w - 1, y, x + w - 1, y + h - 1, br1);

    if (double_border && w >= 4 && h >= 4) {
        draw_line(ui, x + 1, y + 1, x + w - 3, y + 1, tl2);
        draw_line(ui, x + 1, y + 1, x + 1, y + h - 3, tl2);
        draw_line(ui, x + 1, y + h - 2, x + w - 2, y + h - 2, br2);
        draw_line(ui, x + w - 2, y + 1, x + w - 2, y + h - 2, br2);
    }
}

static void draw_focus_dots(bs_retro_ui_t *ui, int x, int y, int w, int h, bs_color_t c) {
    if (w < 4 || h < 4) return;
    set_col(ui, c);
    for (int px = x; px < x + w; px += 2) {
        ui->api->RenderDrawLine(ui->renderer, px, y, px, y);
        ui->api->RenderDrawLine(ui->renderer, px, y + h - 1, px, y + h - 1);
    }
    for (int py = y; py < y + h; py += 2) {
        ui->api->RenderDrawLine(ui->renderer, x, py, x, py);
        ui->api->RenderDrawLine(ui->renderer, x + w - 1, py, x + w - 1, py);
    }
}

static void ensure_font_texture(bs_retro_ui_t *ui) {
    if (!ui || !ui->renderer || ui->font_tex) return;
    int num_glyphs = BS_GLYPH_COUNT - 0x20;
    int tex_w = num_glyphs * BS_FONT_W;
    int tex_h = BS_FONT_H;
    uint8_t *px = (uint8_t *)calloc((size_t)tex_w * (size_t)tex_h * 4u, 1u);
    if (!px) return;

    for (int g = 0; g < num_glyphs; ++g) {
        for (int row = 0; row < BS_FONT_H; ++row) {
            uint8_t bits = BS_FONT8X16_GLYPHS[g][row];
            for (int col = 0; col < BS_FONT_W; ++col) {
                if ((bits & (0x80u >> col)) != 0u) {
                    size_t off = ((size_t)row * (size_t)tex_w + (size_t)(g * BS_FONT_W + col)) * 4u;
                    px[off + 0u] = 255u;
                    px[off + 1u] = 255u;
                    px[off + 2u] = 255u;
                    px[off + 3u] = 255u;
                }
            }
        }
    }

    bs_sdl_texture_t *tex = ui->api->CreateTexture(ui->renderer, BS_SDL_PIXELFORMAT_RGBA32,
                                                   BS_SDL_TEXTUREACCESS_STATIC, tex_w, tex_h);
    if (tex) {
        ui->api->UpdateTexture(tex, NULL, px, tex_w * 4);
        ui->api->SetTextureBlendMode(tex, BS_SDL_BLENDMODE_BLEND);
        ui->font_tex = tex;
    }
    free(px);
}

static int measure_text_px(const char *utf8) {
    if (!utf8) return 0;
    int count = 0;
    const char *p = utf8;
    while (*p != '\0') {
        (void)bs_font_next_glyph(&p);
        count++;
    }
    return count * BS_FONT_W;
}

static void draw_text_raw(bs_retro_ui_t *ui, int x, int y, int max_w, const char *utf8, bs_color_t col) {
    if (!ui || !ui->renderer || !utf8 || utf8[0] == '\0') return;
    ensure_font_texture(ui);
    if (!ui->font_tex) return;

    ui->api->SetTextureColorMod(ui->font_tex, col.r, col.g, col.b);
    const char *p = utf8;
    int cx = x;
    while (*p != '\0') {
        if (max_w > 0 && cx + BS_FONT_W > x + max_w) break;
        uint8_t g = bs_font_next_glyph(&p);
        if (g < 0x20u || g >= BS_GLYPH_COUNT) g = (uint8_t)'?';
        int idx = (int)(g - 0x20u);
        bs_sdl_rect_t src = {idx * BS_FONT_W, 0, BS_FONT_W, BS_FONT_H};
        bs_sdl_rect_t dst = {cx, y, BS_FONT_W, BS_FONT_H};
        ui->api->RenderCopy(ui->renderer, ui->font_tex, &src, &dst);
        cx += BS_FONT_W;
    }
}

static void draw_text_disabled(bs_retro_ui_t *ui, int x, int y, int max_w, const char *utf8) {
    draw_text_raw(ui, x + 1, y + 1, max_w, utf8, k_col_hi_outer);
    draw_text_raw(ui, x, y, max_w, utf8, k_col_sh_inner);
}

static void draw_text_clipped(bs_retro_ui_t *ui, int x, int y, int max_w, const char *utf8, bs_color_t col) {
    if (!utf8 || max_w <= 0) return;
    int full_w = measure_text_px(utf8);
    if (full_w <= max_w) {
        draw_text_raw(ui, x, y, max_w, utf8, col);
        return;
    }
    int max_chars = max_w / BS_FONT_W;
    if (max_chars <= 3) {
        draw_text_raw(ui, x, y, max_w, utf8, col);
        return;
    }
    char tmp[256];
    int keep = max_chars - 2;
    const char *p = utf8;
    const char *prev = utf8;
    int n = 0;
    while (*p != '\0' && n < keep) {
        prev = p;
        (void)bs_font_next_glyph(&p);
        (void)prev;
        n++;
    }
    size_t byte_len = (size_t)(p - utf8);
    if (byte_len > sizeof(tmp) - 4u) byte_len = sizeof(tmp) - 4u;
    memcpy(tmp, utf8, byte_len);
    tmp[byte_len] = '.';
    tmp[byte_len + 1u] = '.';
    tmp[byte_len + 2u] = '\0';
    draw_text_raw(ui, x, y, max_w, tmp, col);
}

static void draw_button_90s(bs_retro_ui_t *ui,
                            bs_sdl_rect_t r,
                            const char *label,
                            bool enabled,
                            bool pressed,
                            bool is_default,
                            bool focused) {
    int bx = r.x;
    int by = r.y;
    int bw = r.w;
    int bh = r.h;
    if (is_default && enabled) {
        draw_rect(ui, bx, by, bw, bh, k_col_black);
        bx += 1; by += 1; bw -= 2; bh -= 2;
    }
    draw_bevel_panel(ui, bx, by, bw, bh, pressed, true, k_col_face);
    if (focused && enabled) {
        draw_focus_dots(ui, bx + 4, by + 4, bw - 8, bh - 8, k_col_black);
    }
    int tw = measure_text_px(label);
    int tx = r.x + (r.w - tw) / 2 + (pressed ? 1 : 0);
    int ty = r.y + (r.h - BS_FONT_H) / 2 + (pressed ? 1 : 0);
    if (enabled) {
        draw_text_raw(ui, tx, ty, r.w - 8, label, k_col_black);
    } else {
        draw_text_disabled(ui, tx, ty, r.w - 8, label);
    }
}

/* --- Deck Texture Cache (Pure-C PNG Decoder -> SDL2 RGBA32 Textures) --- */

static void free_deck_textures(bs_retro_ui_t *ui) {
    if (!ui) return;
    for (size_t i = 0; i < 55u; ++i) {
        if (ui->card_tex[i]) {
            if (ui->api && ui->api->DestroyTexture) {
                ui->api->DestroyTexture(ui->card_tex[i]);
            }
            ui->card_tex[i] = NULL;
        }
    }
    ui->deck_loaded = false;
    ui->loaded_deck[0] = '\0';
}

static void card_filename_for_index(size_t idx, char *out, size_t cap) {
    static const char *const k_suits[4] = {"club", "diamond", "heart", "spade"};
    static const char *const k_ranks[13] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "jack", "queen", "king"
    };
    if (idx < 52u) {
        snprintf(out, cap, "%s_%s", k_suits[idx / 13u], k_ranks[idx % 13u]);
    } else if (idx == 52u) {
        snprintf(out, cap, "joker_black");
    } else if (idx == 53u) {
        snprintf(out, cap, "joker_red");
    } else {
        snprintf(out, cap, "back");
    }
}

bool bs_retro_ui_load_deck(bs_retro_ui_t *ui, const char *deck_id) {
    if (!ui || !ui->renderer || !deck_id || deck_id[0] == '\0' || ui->decks_dir[0] == '\0') {
        return false;
    }

    bs_sdl_texture_t *loaded[55];
    memset(loaded, 0, sizeof(loaded));
    uint32_t px_w = 240u;
    uint32_t px_h = 336u;

    for (size_t i = 0; i < 55u; ++i) {
        char key[32];
        card_filename_for_index(i, key, sizeof(key));
        char path[4352];
        snprintf(path, sizeof(path), "%s/%s/%s.png", ui->decks_dir, deck_id, key);

        bs_png_image_t img = {0};
        char err[128] = {0};
        if (!bs_png_load_rgba_file(path, &img, err, sizeof(err))) {
            for (size_t j = 0; j < i; ++j) {
                if (loaded[j]) ui->api->DestroyTexture(loaded[j]);
            }
            return false;
        }
        bs_sdl_texture_t *tex = ui->api->CreateTexture(ui->renderer, BS_SDL_PIXELFORMAT_RGBA32,
                                                       BS_SDL_TEXTUREACCESS_STATIC,
                                                       (int)img.width, (int)img.height);
        if (!tex) {
            bs_png_free(&img);
            for (size_t j = 0; j < i; ++j) {
                if (loaded[j]) ui->api->DestroyTexture(loaded[j]);
            }
            return false;
        }
        ui->api->UpdateTexture(tex, NULL, img.rgba, (int)(img.width * 4u));
        ui->api->SetTextureBlendMode(tex, BS_SDL_BLENDMODE_BLEND);
        if (i == 54u) {
            px_w = img.width;
            px_h = img.height;
        }
        bs_png_free(&img);
        loaded[i] = tex;
    }

    free_deck_textures(ui);
    memcpy(ui->card_tex, loaded, sizeof(loaded));
    ui->deck_loaded = true;
    copy_str(ui->loaded_deck, sizeof(ui->loaded_deck), deck_id);
    ui->card_px_w = px_w ? px_w : 240u;
    ui->card_px_h = px_h ? px_h : 336u;
    ui->card_aspect = (double)ui->card_px_w / (double)ui->card_px_h;
    sync_board_view_size(ui);
    return true;
}

static bs_sdl_texture_t *card_texture_for(const bs_retro_ui_t *ui, bs_card_t card) {
    if (!ui || !ui->deck_loaded) return NULL;
    if (!bs_card_face_up(card)) return ui->card_tex[54];
    uint8_t rank = bs_card_rank(card);
    uint8_t suit = bs_card_suit(card);
    if (rank == 0u) {
        return ui->card_tex[(suit == 0u || suit == 3u) ? 52u : 53u];
    }
    size_t r_idx = 0u;
    if (rank == 1u || rank == 14u) {
        r_idx = 0u;
    } else if (rank >= 2u && rank <= 13u) {
        r_idx = (size_t)(rank - 1u);
    } else {
        return ui->card_tex[54];
    }
    size_t idx = (size_t)(suit & 0x03u) * 13u + r_idx;
    return (idx < 52u) ? ui->card_tex[idx] : ui->card_tex[54];
}

/* --- Authoritative Layout Rectangles --- */

bs_sdl_rect_t bs_retro_ui_board_rect(const bs_retro_ui_t *ui) {
    if (!ui) return (bs_sdl_rect_t){0, 0, 1, 1};
    int bh = ui->win_h - BS_CHROME_TOP_H - BS_STATUSBAR_H;
    if (bh < 1) bh = 1;
    int bw = ui->win_w > 1 ? ui->win_w : 1;
    return (bs_sdl_rect_t){0, BS_CHROME_TOP_H, bw, bh};
}

bool bs_retro_ui_menu_header_rect(const bs_retro_ui_t *ui, int menu_idx, bs_sdl_rect_t *out_rect) {
    if (!ui || menu_idx < 0 || menu_idx >= 4) return false;
    static const char *const k_names[4] = {"Game", "Options", "View", "Help"};
    int x = 4;
    for (int i = 0; i < 4; ++i) {
        int w = measure_text_px(k_names[i]) + 16;
        if (i == menu_idx) {
            if (out_rect) *out_rect = (bs_sdl_rect_t){x, 2, w, BS_MENUBAR_H - 4};
            return true;
        }
        x += w + 2;
    }
    return false;
}

static void build_toolbar_buttons(const bs_retro_ui_t *ui, bs_tb_btn_t out_btns[TB_COUNT]) {
    const bs_ctrl_t *ctrl = ui ? ui->ctrl : NULL;
    static const char *const k_labels[TB_COUNT] = {
        "New", "Restart", "Deal", "Undo", "Redo", "Hint", "Games...", "Stats", "Fav"
    };
    static const bool k_sep[TB_COUNT] = {
        false, false, false, true, false, false, true, false, false
    };
    int x = 6;
    int y = BS_MENUBAR_H + 4;
    int h = BS_TOOLBAR_H - 8;
    for (int i = 0; i < TB_COUNT; ++i) {
        if (k_sep[i]) x += 8;
        int w = measure_text_px(k_labels[i]) + 16;
        if (i == TB_FAV) {
            w = measure_text_px("★ Fav") + 14;
            int rx = ui->win_w - w - 6;
            if (rx > x + 6) x = rx;
        }
        out_btns[i].id = i;
        out_btns[i].label = k_labels[i];
        out_btns[i].rect = (bs_sdl_rect_t){x, y, w, h};
        out_btns[i].separator_before = k_sep[i];
        bool en = true;
        if (ctrl) {
            if (i == TB_RESTART) en = bs_ctrl_can_restart(ctrl);
            else if (i == TB_DEAL) en = bs_ctrl_can_deal(ctrl);
            else if (i == TB_UNDO) en = bs_ctrl_can_undo(ctrl);
            else if (i == TB_REDO) en = bs_ctrl_can_redo(ctrl);
            else if (i == TB_HINT) en = bs_ctrl_can_hint(ctrl);
        }
        out_btns[i].enabled = en;
        x += w + 4;
    }
}

bool bs_retro_ui_toolbar_button_rect(const bs_retro_ui_t *ui, int btn_idx, bs_sdl_rect_t *out_rect) {
    if (!ui || btn_idx < 0 || btn_idx >= TB_COUNT) return false;
    bs_tb_btn_t btns[TB_COUNT];
    build_toolbar_buttons(ui, btns);
    if (out_rect) *out_rect = btns[btn_idx].rect;
    return true;
}

/* --- Dynamic Menu Construction --- */

static void add_menu_item(bs_menu_item_t *arr, int *cnt, int max_cnt,
                          const char *label, const char *shortcut,
                          int cmd_id, int submenu_id, bool enabled,
                          bool is_check, bool is_radio, bool checked) {
    if (*cnt >= max_cnt) return;
    bs_menu_item_t *it = &arr[(*cnt)++];
    memset(it, 0, sizeof(*it));
    copy_str(it->label, sizeof(it->label), label);
    copy_str(it->shortcut, sizeof(it->shortcut), shortcut);
    it->cmd_id = cmd_id;
    it->submenu_id = submenu_id;
    it->enabled = enabled;
    it->is_check = is_check;
    it->is_radio = is_radio;
    it->checked = checked;
}

static void add_menu_sep(bs_menu_item_t *arr, int *cnt, int max_cnt) {
    if (*cnt >= max_cnt) return;
    bs_menu_item_t *it = &arr[(*cnt)++];
    memset(it, 0, sizeof(*it));
    it->separator = true;
}

static void populate_submenu(bs_retro_ui_t *ui, int submenu_id) {
    ui->sub_item_count = 0;
    ui->hover_sub_item = -1;
    ui->open_submenu = submenu_id;
    if (!ui->ctrl || submenu_id == SUBMENU_NONE) return;

    if (submenu_id == SUBMENU_QUICK_SWITCH) {
        const char *cur = bs_ctrl_game_id(ui->ctrl);
        add_menu_item(ui->sub_items, &ui->sub_item_count, 20, "Klondike", "", CMD_QUICK_KLONDIKE, 0, true, false, true, strcmp(cur, "klondike") == 0);
        add_menu_item(ui->sub_items, &ui->sub_item_count, 20, "FreeCell", "", CMD_QUICK_FREECELL, 0, true, false, true, strcmp(cur, "freecell") == 0);
        add_menu_item(ui->sub_items, &ui->sub_item_count, 20, "Spider", "", CMD_QUICK_SPIDER, 0, true, false, true, strcmp(cur, "spider") == 0);
    } else if (submenu_id == SUBMENU_RECENTS) {
        size_t rc = bs_ctrl_recent_count(ui->ctrl);
        if (rc == 0u) {
            add_menu_item(ui->sub_items, &ui->sub_item_count, 20, "(No Recent Games)", "", CMD_NONE, 0, false, false, false, false);
        } else {
            size_t lim = rc < 8u ? rc : 8u;
            for (size_t i = 0; i < lim; ++i) {
                const char *gid = bs_ctrl_recent_at(ui->ctrl, i);
                copy_str(ui->recent_ids[i], sizeof(ui->recent_ids[i]), gid ? gid : "");
                char disp[64] = {0};
                bs_catalog_format_display_name(ui->recent_ids[i], disp, sizeof(disp));
                bool active = strcmp(ui->recent_ids[i], bs_ctrl_game_id(ui->ctrl)) == 0;
                add_menu_item(ui->sub_items, &ui->sub_item_count, 20, disp, "", CMD_RECENT_BASE + (int)i, 0, true, false, true, active);
            }
        }
    } else if (submenu_id == SUBMENU_DECKS) {
        const char *active = bs_ctrl_active_deck(ui->ctrl);
        size_t dc = bs_ctrl_deck_count();
        for (size_t i = 0; i < dc && i < 16u; ++i) {
            const char *did = bs_ctrl_deck_id(i);
            const char *dname = bs_ctrl_deck_display_name(did);
            add_menu_item(ui->sub_items, &ui->sub_item_count, 20, dname, "", CMD_DECK_BASE + (int)i, 0, true, false, true, did && strcmp(did, active) == 0);
        }
    } else if (submenu_id == SUBMENU_THEMES) {
        static const char *const k_themes[4] = {
            "Classic Baize Green",
            "Deep Navy",
            "Warm Slate",
            "95 Desktop Teal"
        };
        bs_felt_theme_t cur = bs_ctrl_felt_theme(ui->ctrl);
        for (int i = 0; i < 4; ++i) {
            add_menu_item(ui->sub_items, &ui->sub_item_count, 20, k_themes[i], "", CMD_THEME_BASE + i, 0, true, false, true, (int)cur == i);
        }
    }
}

static void open_top_menu(bs_retro_ui_t *ui, int menu_idx) {
    release_board_capture(ui);
    ui->open_menu = menu_idx;
    ui->menu_item_count = 0;
    ui->hover_menu_item = -1;
    ui->open_submenu = SUBMENU_NONE;
    ui->sub_item_count = 0;
    ui->hover_sub_item = -1;
    if (menu_idx < 0 || menu_idx >= 4 || !ui->ctrl) return;

    if (menu_idx == 0) { /* Game */
        bool fav = bs_ctrl_is_favorite(ui->ctrl, bs_ctrl_game_id(ui->ctrl));
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "New Deal", "Ctrl+N", CMD_NEW_DEAL, 0, true, false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Restart Deal", "Ctrl+R", CMD_RESTART_DEAL, 0, bs_ctrl_can_restart(ui->ctrl), false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "New Seeded Deal...", "Ctrl+Shift+N", CMD_SEEDED_DEAL, 0, true, false, false, false);
        add_menu_sep(ui->menu_items, &ui->menu_item_count, 40);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Select Game...", "Ctrl+G", CMD_SELECT_GAME, 0, true, false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, fav ? "Remove from Favorites" : "Add to Favorites", "Ctrl+Shift+F", CMD_TOGGLE_FAVORITE, 0, true, true, false, fav);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Statistics...", "Ctrl+I", CMD_STATISTICS, 0, true, false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Quick Switch", ">", CMD_NONE, SUBMENU_QUICK_SWITCH, true, false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Recent Games", ">", CMD_NONE, SUBMENU_RECENTS, true, false, false, false);
        add_menu_sep(ui->menu_items, &ui->menu_item_count, 40);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Deal", "Ctrl+D", CMD_DEAL, 0, bs_ctrl_can_deal(ui->ctrl), false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Undo", "Ctrl+Z", CMD_UNDO, 0, bs_ctrl_can_undo(ui->ctrl), false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Redo", "Ctrl+Y", CMD_REDO, 0, bs_ctrl_can_redo(ui->ctrl), false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Hint", "Ctrl+H", CMD_HINT, 0, bs_ctrl_can_hint(ui->ctrl), false, false, false);
        add_menu_sep(ui->menu_items, &ui->menu_item_count, 40);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Exit", "Ctrl+Q", CMD_EXIT, 0, true, false, false, false);
    } else if (menu_idx == 1) { /* Options */
        bs_option_t *opts = NULL;
        size_t count = 0u;
        bs_engine_t *eng = bs_ctrl_engine_mut(ui->ctrl);
        if (eng && bs_engine_get_options(eng, &opts, &count) == BS_OK && count > 0u) {
            uint32_t prev_group = opts[0].group_id;
            bs_option_type_t prev_type = opts[0].type;
            size_t opt_idx = 0u;
            for (size_t i = 0; i < count && opt_idx < 32u; ++i) {
                if (i > 0u && (opts[i].type != prev_type || opts[i].group_id != prev_group)) {
                    add_menu_sep(ui->menu_items, &ui->menu_item_count, 40);
                }
                ui->option_bits[opt_idx] = opts[i].bit;
                add_menu_item(ui->menu_items, &ui->menu_item_count, 40,
                              opts[i].display_name ? opts[i].display_name : "Option", "",
                              CMD_OPTION_BASE + (int)opt_idx, 0, true,
                              opts[i].type == BS_OPTION_CHECK,
                              opts[i].type == BS_OPTION_RADIO,
                              opts[i].set);
                opt_idx++;
                prev_group = opts[i].group_id;
                prev_type = opts[i].type;
            }
            bs_options_free(opts, count);
        } else {
            if (opts) bs_options_free(opts, count);
            add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "(No Options for This Game)", "", CMD_NONE, 0, false, false, false, false);
        }
    } else if (menu_idx == 2) { /* View */
        bool snd = ui->cbs.get_sound_enabled ? ui->cbs.get_sound_enabled(ui->cbs.ctx) : false;
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Card Deck", ">", CMD_NONE, SUBMENU_DECKS, true, false, false, false);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Table Felt", ">", CMD_NONE, SUBMENU_THEMES, true, false, false, false);
        add_menu_sep(ui->menu_items, &ui->menu_item_count, 40);
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "Sound Effects", "", CMD_SOUND_TOGGLE, 0, true, true, false, snd);
    } else if (menu_idx == 3) { /* Help */
        add_menu_item(ui->menu_items, &ui->menu_item_count, 40, "About BetterSolitaire...", "", CMD_ABOUT, 0, true, false, false, false);
    }
}

static void close_menus(bs_retro_ui_t *ui) {
    ui->open_menu = -1;
    ui->menu_item_count = 0;
    ui->hover_menu_item = -1;
    ui->open_submenu = SUBMENU_NONE;
    ui->sub_item_count = 0;
    ui->hover_sub_item = -1;
}

static int menu_item_height(const bs_menu_item_t *it) {
    return it->separator ? 8 : 22;
}

static bs_sdl_rect_t calc_menu_popup_rect(const bs_retro_ui_t *ui,
                                          int anchor_x,
                                          int anchor_y,
                                          const bs_menu_item_t *items,
                                          int count) {
    int max_w = 150;
    int total_h = 6;
    for (int i = 0; i < count; ++i) {
        total_h += menu_item_height(&items[i]);
        if (!items[i].separator) {
            int lw = measure_text_px(items[i].label);
            int sw = items[i].shortcut[0] ? (measure_text_px(items[i].shortcut) + 18) : 0;
            int row_w = 32 + lw + sw + 16;
            if (row_w > max_w) max_w = row_w;
        }
    }
    int x = anchor_x;
    int y = anchor_y;
    if (x + max_w > ui->win_w - 4) x = ui->win_w - max_w - 4;
    if (x < 2) x = 2;
    if (y + total_h > ui->win_h - 4) y = ui->win_h - total_h - 4;
    if (y < 2) y = 2;
    return (bs_sdl_rect_t){x, y, max_w, total_h};
}

static void get_open_menu_rects(const bs_retro_ui_t *ui, bs_sdl_rect_t *out_main, bs_sdl_rect_t *out_sub) {
    *out_main = (bs_sdl_rect_t){0, 0, 0, 0};
    *out_sub = (bs_sdl_rect_t){0, 0, 0, 0};
    if (ui->open_menu < 0 || ui->menu_item_count <= 0) return;

    bs_sdl_rect_t hdr = {0, 0, 0, 0};
    (void)bs_retro_ui_menu_header_rect(ui, ui->open_menu, &hdr);
    *out_main = calc_menu_popup_rect(ui, hdr.x, BS_MENUBAR_H, ui->menu_items, ui->menu_item_count);

    if (ui->open_submenu != SUBMENU_NONE && ui->sub_item_count > 0) {
        int sub_y = out_main->y + 3;
        for (int i = 0; i < ui->menu_item_count; ++i) {
            if (ui->menu_items[i].submenu_id == ui->open_submenu) break;
            sub_y += menu_item_height(&ui->menu_items[i]);
        }
        int sub_x = out_main->x + out_main->w - 2;
        *out_sub = calc_menu_popup_rect(ui, sub_x, sub_y, ui->sub_items, ui->sub_item_count);
    }
}

/* --- Modal Helpers --- */

static bs_sdl_rect_t calc_modal_rect(const bs_retro_ui_t *ui, int want_w, int want_h) {
    int max_w = ui->win_w - 24;
    int max_h = ui->win_h - 24;
    int w = want_w < max_w ? want_w : max_w;
    int h = want_h < max_h ? want_h : max_h;
    if (w < 260) w = 260;
    if (h < 130) h = 130;
    return (bs_sdl_rect_t){(ui->win_w - w) / 2, (ui->win_h - h) / 2, w, h};
}

static void sg_rebuild_list(bs_retro_ui_t *ui, const char *preserve_gid) {
    if (!ui || !ui->ctrl) return;
    ui->sg_row_count = 0u;

    static const char *const k_flagships[3] = {"klondike", "freecell", "spider"};
    size_t cat_n = bs_catalog_count();

    if (ui->sg_tab == 1) {
        for (size_t i = 0; i < 3u; ++i) {
            char disp[128] = {0};
            bs_catalog_format_display_name(k_flagships[i], disp, sizeof(disp));
            if (ui->sg_search[0] == '\0' || ci_contains(disp, ui->sg_search) || ci_contains(k_flagships[i], ui->sg_search)) {
                copy_str(ui->sg_rows[ui->sg_row_count++], 64u, k_flagships[i]);
            }
        }
    } else if (ui->sg_tab == 2) {
        for (size_t i = 0; i < cat_n && ui->sg_row_count < 128u; ++i) {
            const char *gid = bs_catalog_game_id(i);
            if (!gid || !bs_ctrl_is_favorite(ui->ctrl, gid)) continue;
            char disp[128] = {0};
            bs_catalog_format_display_name(gid, disp, sizeof(disp));
            if (ui->sg_search[0] == '\0' || ci_contains(disp, ui->sg_search) || ci_contains(gid, ui->sg_search)) {
                copy_str(ui->sg_rows[ui->sg_row_count++], 64u, gid);
            }
        }
    } else if (ui->sg_tab == 3) {
        size_t rn = bs_ctrl_recent_count(ui->ctrl);
        for (size_t i = 0; i < rn && ui->sg_row_count < 128u; ++i) {
            const char *gid = bs_ctrl_recent_at(ui->ctrl, i);
            if (!gid || !bs_catalog_contains(gid)) continue;
            char disp[128] = {0};
            bs_catalog_format_display_name(gid, disp, sizeof(disp));
            if (ui->sg_search[0] == '\0' || ci_contains(disp, ui->sg_search) || ci_contains(gid, ui->sg_search)) {
                copy_str(ui->sg_rows[ui->sg_row_count++], 64u, gid);
            }
        }
    } else {
        for (size_t i = 0; i < cat_n && ui->sg_row_count < 128u; ++i) {
            const char *gid = bs_catalog_game_id(i);
            if (!gid) continue;
            char disp[128] = {0};
            bs_catalog_format_display_name(gid, disp, sizeof(disp));
            if (ui->sg_search[0] == '\0' || ci_contains(disp, ui->sg_search) || ci_contains(gid, ui->sg_search)) {
                copy_str(ui->sg_rows[ui->sg_row_count++], 64u, gid);
            }
        }
    }

    const char *want = (preserve_gid && preserve_gid[0]) ? preserve_gid : bs_ctrl_game_id(ui->ctrl);
    int found = -1;
    for (size_t i = 0; i < ui->sg_row_count; ++i) {
        if (strcmp(ui->sg_rows[i], want) == 0) {
            found = (int)i;
            break;
        }
    }
    if (found < 0 && ui->sg_row_count > 0u) found = 0;
    ui->sg_sel = found;
    ui->sg_scroll = 0;
    if (ui->sg_sel >= 12) {
        ui->sg_scroll = ui->sg_sel - 6;
    }
}

static void st_rebuild_list(bs_retro_ui_t *ui) {
    if (!ui || !ui->ctrl) return;
    ui->st_row_count = bs_ctrl_all_played_stats_sorted(ui->ctrl, ui->st_rows, 128u);
    ui->st_scroll = 0;
}

static void close_modal(bs_retro_ui_t *ui) {
    ui->modal = BS_MODAL_NONE;
    ui->modal_focus = 0;
    ui->confirm_kind = CONFIRM_NONE;
    ui->confirm_return_modal = BS_MODAL_NONE;
    set_text_input(ui, false);
    bs_retro_ui_maybe_prompt_outcome(ui);
}

void bs_retro_ui_show_notice(bs_retro_ui_t *ui, const char *title, const char *message) {
    if (!ui) return;
    close_menus(ui);
    release_board_capture(ui);
    set_text_input(ui, false);
    copy_str(ui->notice_title, sizeof(ui->notice_title), title ? title : "Notice");
    copy_str(ui->notice_msg, sizeof(ui->notice_msg), message ? message : "");
    ui->modal = BS_MODAL_NOTICE;
    ui->modal_focus = 0;
}

void bs_retro_ui_open_select_game(bs_retro_ui_t *ui) {
    if (!ui) return;
    close_menus(ui);
    release_board_capture(ui);
    ui->modal = BS_MODAL_SELECT_GAME;
    ui->sg_tab = 0;
    ui->sg_search[0] = '\0';
    ui->sg_last_click_ms = 0u;
    ui->sg_last_click_row = -1;
    sg_rebuild_list(ui, NULL);
    ui->modal_focus = 4; /* Search box */
    set_text_input(ui, true);
}

void bs_retro_ui_open_seeded_deal(bs_retro_ui_t *ui) {
    if (!ui || !ui->ctrl) return;
    close_menus(ui);
    release_board_capture(ui);
    ui->modal = BS_MODAL_SEEDED_DEAL;
    uint64_t s = bs_ctrl_seed(ui->ctrl);
    snprintf(ui->seed_text, sizeof(ui->seed_text), "%llu", (unsigned long long)(s ? s : 1ULL));
    ui->seed_err[0] = '\0';
    ui->modal_focus = 0;
    set_text_input(ui, true);
}

void bs_retro_ui_open_statistics(bs_retro_ui_t *ui) {
    if (!ui) return;
    close_menus(ui);
    release_board_capture(ui);
    set_text_input(ui, false);
    st_rebuild_list(ui);
    ui->modal = BS_MODAL_STATISTICS;
    ui->modal_focus = 2; /* Close */
}

void bs_retro_ui_open_about(bs_retro_ui_t *ui) {
    if (!ui) return;
    close_menus(ui);
    release_board_capture(ui);
    set_text_input(ui, false);
    ui->modal = BS_MODAL_ABOUT;
    ui->modal_focus = 0;
}

static void open_confirm_modal(bs_retro_ui_t *ui,
                               bs_confirm_kind_t kind,
                               bs_retro_modal_t return_modal,
                               uint32_t opt_bit,
                               const char *title,
                               const char *msg) {
    close_menus(ui);
    release_board_capture(ui);
    set_text_input(ui, false);
    ui->confirm_kind = kind;
    ui->confirm_return_modal = return_modal;
    ui->confirm_option_bit = opt_bit;
    copy_str(ui->confirm_title, sizeof(ui->confirm_title), title);
    copy_str(ui->confirm_msg, sizeof(ui->confirm_msg), msg);
    ui->modal = BS_MODAL_CONFIRM;
    ui->modal_focus = 0; /* Yes */
}

/* --- Command Execution --- */

static void switch_to_game(bs_retro_ui_t *ui, const char *game_id, uint64_t seed) {
    if (!ui || !ui->ctrl || !game_id || game_id[0] == '\0') return;
    if (bs_ctrl_load_game(ui->ctrl, game_id, seed)) {
        ui->last_prompted_deal_gen = 0u;
        ui->last_prompted_state = BS_STATE_BEGIN;
        sync_board_view_size(ui);
        sync_title(ui);
        save_ini(ui);
        play_cue(ui, BS_SOUND_DEAL);
        bs_retro_ui_maybe_prompt_outcome(ui);
    } else {
        const bs_engine_t *eng = bs_ctrl_engine(ui->ctrl);
        const char *err = eng ? bs_engine_get_last_error(eng) : NULL;
        char msg[256];
        snprintf(msg, sizeof(msg), "Failed to load \"%s\". %s", game_id, (err && err[0]) ? err : "Verify games directory.");
        bs_retro_ui_show_notice(ui, "Load Game Error", msg);
    }
}

static void execute_command(bs_retro_ui_t *ui, int cmd_id) {
    if (!ui || !ui->ctrl || cmd_id == CMD_NONE) return;

    if (cmd_id == CMD_NEW_DEAL) {
        if (bs_ctrl_new_deal(ui->ctrl, 0u)) {
            sync_board_view_size(ui);
            save_ini(ui);
            play_cue(ui, BS_SOUND_DEAL);
            bs_retro_ui_maybe_prompt_outcome(ui);
        }
        return;
    }
    if (cmd_id == CMD_RESTART_DEAL) {
        if (bs_ctrl_restart_deal(ui->ctrl)) {
            sync_board_view_size(ui);
            play_cue(ui, BS_SOUND_DEAL);
            bs_retro_ui_maybe_prompt_outcome(ui);
        }
        return;
    }
    if (cmd_id == CMD_SEEDED_DEAL) { bs_retro_ui_open_seeded_deal(ui); return; }
    if (cmd_id == CMD_SELECT_GAME) { bs_retro_ui_open_select_game(ui); return; }
    if (cmd_id == CMD_TOGGLE_FAVORITE) {
        bs_ctrl_toggle_favorite(ui->ctrl, bs_ctrl_game_id(ui->ctrl));
        save_ini(ui);
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
    if (cmd_id == CMD_STATISTICS) { bs_retro_ui_open_statistics(ui); return; }
    if (cmd_id == CMD_QUICK_KLONDIKE) { switch_to_game(ui, "klondike", 0u); return; }
    if (cmd_id == CMD_QUICK_FREECELL) { switch_to_game(ui, "freecell", 0u); return; }
    if (cmd_id == CMD_QUICK_SPIDER)   { switch_to_game(ui, "spider", 0u); return; }

    if (cmd_id == CMD_DEAL) {
        bs_status_t st = bs_ctrl_deal(ui->ctrl);
        play_cue(ui, (st == BS_OK) ? BS_SOUND_DEAL : BS_SOUND_REJECTED);
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
    if (cmd_id == CMD_UNDO) {
        bs_status_t st = bs_ctrl_undo(ui->ctrl);
        play_cue(ui, (st == BS_OK) ? BS_SOUND_MOVE : BS_SOUND_REJECTED);
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
    if (cmd_id == CMD_REDO) {
        bs_status_t st = bs_ctrl_redo(ui->ctrl);
        play_cue(ui, (st == BS_OK) ? BS_SOUND_MOVE : BS_SOUND_REJECTED);
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
    if (cmd_id == CMD_HINT) {
        (void)bs_ctrl_hint(ui->ctrl);
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
    if (cmd_id == CMD_EXIT) {
        if (ui->cbs.request_quit) ui->cbs.request_quit(ui->cbs.ctx);
        return;
    }
    if (cmd_id == CMD_SOUND_TOGGLE) {
        if (ui->cbs.get_sound_enabled && ui->cbs.set_sound_enabled) {
            bool cur = ui->cbs.get_sound_enabled(ui->cbs.ctx);
            ui->cbs.set_sound_enabled(ui->cbs.ctx, !cur);
        }
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
    if (cmd_id == CMD_ABOUT) {
        bs_retro_ui_open_about(ui);
        return;
    }

    if (cmd_id >= CMD_RECENT_BASE && cmd_id < CMD_RECENT_BASE + 12) {
        int idx = cmd_id - CMD_RECENT_BASE;
        if (ui->recent_ids[idx][0] != '\0') {
            switch_to_game(ui, ui->recent_ids[idx], 0u);
        }
        return;
    }

    if (cmd_id >= CMD_OPTION_BASE && cmd_id < CMD_OPTION_BASE + 32) {
        int idx = cmd_id - CMD_OPTION_BASE;
        uint32_t bit = ui->option_bits[idx];
        if (bs_ctrl_option_is_noop_radio(ui->ctrl, bit)) {
            bs_retro_ui_maybe_prompt_outcome(ui);
            return;
        }
        if (bs_ctrl_option_needs_confirm(ui->ctrl, bit)) {
            open_confirm_modal(ui, CONFIRM_OPTION_CHANGE, BS_MODAL_NONE, bit,
                               "Change Game Option",
                               "Changing game options starts a new deal. Continue?");
            return;
        }
        if (bs_ctrl_toggle_option_bit(ui->ctrl, bit, 0u)) {
            sync_board_view_size(ui);
            save_ini(ui);
            play_cue(ui, BS_SOUND_DEAL);
        }
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }

    if (cmd_id >= CMD_DECK_BASE && cmd_id < CMD_DECK_BASE + 16) {
        size_t idx = (size_t)(cmd_id - CMD_DECK_BASE);
        const char *did = bs_ctrl_deck_id(idx);
        if (did && bs_retro_ui_load_deck(ui, did)) {
            bs_ctrl_set_active_deck(ui->ctrl, did);
            save_ini(ui);
        }
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }

    if (cmd_id >= CMD_THEME_BASE && cmd_id < CMD_THEME_BASE + 4) {
        bs_felt_theme_t th = (bs_felt_theme_t)(cmd_id - CMD_THEME_BASE);
        bs_ctrl_set_felt_theme(ui->ctrl, th);
        save_ini(ui);
        bs_retro_ui_maybe_prompt_outcome(ui);
        return;
    }
}

/* --- Autoplay & Outcome Prompt Deferral --- */

void bs_retro_ui_maybe_prompt_outcome(bs_retro_ui_t *ui) {
    if (!ui || !ui->ctrl) return;
    const bs_engine_t *eng = bs_ctrl_engine(ui->ctrl);
    bs_game_state_t st = eng ? bs_engine_get_state(eng) : BS_STATE_UNINITIALISED;
    uint64_t gen = bs_ctrl_deal_gen(ui->ctrl);

    if (st == BS_STATE_WON || st == BS_STATE_OVER) {
        /* Defer outcome prompt if any modal or dropdown menu is open! */
        if (ui->modal != BS_MODAL_NONE || ui->open_menu >= 0) {
            return;
        }
        if (ui->last_prompted_deal_gen != gen || ui->last_prompted_state != st) {
            ui->last_prompted_deal_gen = gen;
            ui->last_prompted_state = st;
            if (st == BS_STATE_WON) {
                save_ini(ui);
                play_cue(ui, BS_SOUND_WIN);
            }
            release_board_capture(ui);
            set_text_input(ui, false);
            ui->outcome_won = (st == BS_STATE_WON);
            ui->modal = BS_MODAL_OUTCOME;
            ui->modal_focus = 0;
        }
    } else {
        ui->last_prompted_state = st;
    }
}

/* --- Modal Input Handling --- */

static bool parse_strict_seed_u64(const char *s, uint64_t *out) {
    if (!s || s[0] == '\0' || !out) return false;
    uint64_t v = 0u;
    for (size_t i = 0; s[i] != '\0'; ++i) {
        char ch = s[i];
        if (ch < '0' || ch > '9') return false;
        uint64_t d = (uint64_t)(ch - '0');
        if (v > (UINT64_MAX - d) / 10u) return false;
        v = v * 10u + d;
    }
    if (v == 0u) return false;
    *out = v;
    return true;
}

static void sg_ensure_visible(bs_retro_ui_t *ui, int vis_rows) {
    if (ui->sg_sel < 0 || vis_rows <= 0) return;
    if (ui->sg_sel < ui->sg_scroll) ui->sg_scroll = ui->sg_sel;
    if (ui->sg_sel >= ui->sg_scroll + vis_rows) ui->sg_scroll = ui->sg_sel - vis_rows + 1;
    if (ui->sg_scroll < 0) ui->sg_scroll = 0;
}

static void handle_confirm_action(bs_retro_ui_t *ui, bool yes) {
    bs_confirm_kind_t kind = ui->confirm_kind;
    bs_retro_modal_t ret = ui->confirm_return_modal;
    uint32_t bit = ui->confirm_option_bit;

    ui->confirm_kind = CONFIRM_NONE;
    ui->confirm_return_modal = BS_MODAL_NONE;
    ui->modal = BS_MODAL_NONE;

    if (yes) {
        if (kind == CONFIRM_OPTION_CHANGE) {
            if (bs_ctrl_toggle_option_bit(ui->ctrl, bit, 0u)) {
                sync_board_view_size(ui);
                save_ini(ui);
                play_cue(ui, BS_SOUND_DEAL);
            }
        } else if (kind == CONFIRM_RESET_CURRENT) {
            bs_ctrl_reset_stats_for_game(ui->ctrl, bs_ctrl_game_id(ui->ctrl));
            save_ini(ui);
        } else if (kind == CONFIRM_RESET_ALL) {
            bs_ctrl_reset_all_stats(ui->ctrl);
            save_ini(ui);
        }
    }

    if (ret == BS_MODAL_STATISTICS) {
        st_rebuild_list(ui);
        ui->modal = BS_MODAL_STATISTICS;
        ui->modal_focus = 2;
    } else {
        bs_retro_ui_maybe_prompt_outcome(ui);
    }
}

static void handle_modal_event(bs_retro_ui_t *ui, const bs_sdl_event_t *ev) {
    if (ev->type == BS_SDL_TEXTINPUT) {
        if (ui->modal == BS_MODAL_SELECT_GAME) {
            size_t cur_len = strlen(ui->sg_search);
            for (const char *p = ev->text.text; *p != '\0'; ++p) {
                unsigned char c = (unsigned char)*p;
                if (c >= 0x20u && c <= 0x7Eu && cur_len + 1u < sizeof(ui->sg_search)) {
                    ui->sg_search[cur_len++] = (char)c;
                    ui->sg_search[cur_len] = '\0';
                }
            }
            sg_rebuild_list(ui, NULL);
        } else if (ui->modal == BS_MODAL_SEEDED_DEAL && ui->modal_focus == 0) {
            size_t cur_len = strlen(ui->seed_text);
            for (const char *p = ev->text.text; *p != '\0'; ++p) {
                if (*p >= '0' && *p <= '9' && cur_len + 1u < sizeof(ui->seed_text)) {
                    ui->seed_text[cur_len++] = *p;
                    ui->seed_text[cur_len] = '\0';
                }
            }
            ui->seed_err[0] = '\0';
        }
        return;
    }

    if (ev->type == BS_SDL_KEYDOWN) {
        int32_t sym = ev->key.keysym.sym;
        uint16_t mod = ev->key.keysym.mod;
        bool shift = (mod & BS_KMOD_SHIFT) != 0u;

        if (sym == BS_SDLK_ESCAPE) {
            if (ui->modal == BS_MODAL_CONFIRM) {
                handle_confirm_action(ui, false);
            } else {
                close_modal(ui);
            }
            return;
        }

        if (ui->modal == BS_MODAL_SELECT_GAME) {
            /* Focus indices: 0..3=Tabs, 4=Search, 5=List, 6=FavBtn, 7=PlayBtn, 8=CancelBtn */
            if (sym == BS_SDLK_TAB) {
                ui->modal_focus = (ui->modal_focus + (shift ? 8 : 1)) % 9;
                set_text_input(ui, ui->modal_focus == 4);
                return;
            }
            if (sym == BS_SDLK_BACKSPACE && ui->modal_focus == 4) {
                size_t l = strlen(ui->sg_search);
                if (l > 0u) {
                    ui->sg_search[l - 1u] = '\0';
                    sg_rebuild_list(ui, NULL);
                }
                return;
            }
            if (sym == BS_SDLK_DELETE && ui->modal_focus == 4) {
                ui->sg_search[0] = '\0';
                sg_rebuild_list(ui, NULL);
                return;
            }
            if (sym == BS_SDLK_UP || sym == BS_SDLK_DOWN ||
                sym == BS_SDLK_PAGEUP || sym == BS_SDLK_PAGEDOWN ||
                sym == BS_SDLK_HOME || sym == BS_SDLK_END) {
                if (ui->sg_row_count > 0u) {
                    int max_i = (int)ui->sg_row_count - 1;
                    if (ui->sg_sel < 0) ui->sg_sel = 0;
                    if (sym == BS_SDLK_UP && ui->sg_sel > 0) ui->sg_sel--;
                    else if (sym == BS_SDLK_DOWN && ui->sg_sel < max_i) ui->sg_sel++;
                    else if (sym == BS_SDLK_PAGEUP) ui->sg_sel = (ui->sg_sel > 10) ? (ui->sg_sel - 10) : 0;
                    else if (sym == BS_SDLK_PAGEDOWN) ui->sg_sel = (ui->sg_sel + 10 < max_i) ? (ui->sg_sel + 10) : max_i;
                    else if (sym == BS_SDLK_HOME) ui->sg_sel = 0;
                    else if (sym == BS_SDLK_END) ui->sg_sel = max_i;
                    sg_ensure_visible(ui, 13);
                }
                return;
            }
            if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER ||
                (sym == BS_SDLK_SPACE && ui->modal_focus != 4)) {
                if (ui->modal_focus >= 0 && ui->modal_focus <= 3) {
                    ui->sg_tab = ui->modal_focus;
                    sg_rebuild_list(ui, NULL);
                } else if (ui->modal_focus == 6) {
                    if (ui->sg_sel >= 0 && (size_t)ui->sg_sel < ui->sg_row_count) {
                        char gid[64];
                        copy_str(gid, sizeof(gid), ui->sg_rows[ui->sg_sel]);
                        bs_ctrl_toggle_favorite(ui->ctrl, gid);
                        save_ini(ui);
                        sg_rebuild_list(ui, gid);
                    }
                } else if (ui->modal_focus == 8) {
                    close_modal(ui);
                } else if (ui->sg_sel >= 0 && (size_t)ui->sg_sel < ui->sg_row_count) {
                    char gid[64];
                    copy_str(gid, sizeof(gid), ui->sg_rows[ui->sg_sel]);
                    close_modal(ui);
                    switch_to_game(ui, gid, 0u);
                }
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_SEEDED_DEAL) {
            /* Focus: 0=Input, 1=Deal, 2=Cancel */
            if (sym == BS_SDLK_TAB) {
                ui->modal_focus = (ui->modal_focus + (shift ? 2 : 1)) % 3;
                set_text_input(ui, ui->modal_focus == 0);
                return;
            }
            if (sym == BS_SDLK_BACKSPACE && ui->modal_focus == 0) {
                size_t l = strlen(ui->seed_text);
                if (l > 0u) ui->seed_text[l - 1u] = '\0';
                ui->seed_err[0] = '\0';
                return;
            }
            if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER) {
                if (ui->modal_focus == 2) {
                    close_modal(ui);
                    return;
                }
                uint64_t v = 0u;
                if (!parse_strict_seed_u64(ui->seed_text, &v)) {
                    copy_str(ui->seed_err, sizeof(ui->seed_err), "Enter integer 1..18446744073709551615.");
                    ui->modal_focus = 0;
                    set_text_input(ui, true);
                    return;
                }
                close_modal(ui);
                if (bs_ctrl_new_deal(ui->ctrl, v)) {
                    sync_board_view_size(ui);
                    save_ini(ui);
                    play_cue(ui, BS_SOUND_DEAL);
                    bs_retro_ui_maybe_prompt_outcome(ui);
                }
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_STATISTICS) {
            /* Focus: 0=ResetCur, 1=ResetAll, 2=Close */
            if (sym == BS_SDLK_TAB) {
                ui->modal_focus = (ui->modal_focus + (shift ? 2 : 1)) % 3;
                return;
            }
            if (sym == BS_SDLK_UP && ui->st_scroll > 0) { ui->st_scroll--; return; }
            if (sym == BS_SDLK_DOWN && ui->st_scroll + 12 < (int)ui->st_row_count) { ui->st_scroll++; return; }
            if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER || sym == BS_SDLK_SPACE) {
                if (ui->modal_focus == 0) {
                    bs_game_stats_t cur = {0};
                    if (bs_ctrl_stats_for_game(ui->ctrl, bs_ctrl_game_id(ui->ctrl), &cur) && cur.played > 0) {
                        open_confirm_modal(ui, CONFIRM_RESET_CURRENT, BS_MODAL_STATISTICS, 0u,
                                           "Reset Game Statistics",
                                           "Reset statistics for the current game?");
                    }
                } else if (ui->modal_focus == 1) {
                    if (ui->st_row_count > 0u) {
                        open_confirm_modal(ui, CONFIRM_RESET_ALL, BS_MODAL_STATISTICS, 0u,
                                           "Reset All Statistics",
                                           "Reset statistics across all 91 games? This cannot be undone.");
                    }
                } else {
                    close_modal(ui);
                }
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_OUTCOME) {
            /* Focus: 0=NewDeal, 1=Restart, 2=Undo, 3=Close */
            if (sym == BS_SDLK_TAB) {
                ui->modal_focus = (ui->modal_focus + (shift ? 3 : 1)) % 4;
                if (ui->modal_focus == 2 && !bs_ctrl_can_undo(ui->ctrl)) {
                    ui->modal_focus = (ui->modal_focus + (shift ? 3 : 1)) % 4;
                }
                return;
            }
            if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER || sym == BS_SDLK_SPACE) {
                int act = ui->modal_focus;
                close_modal(ui);
                if (act == 0) execute_command(ui, CMD_NEW_DEAL);
                else if (act == 1) execute_command(ui, CMD_RESTART_DEAL);
                else if (act == 2 && bs_ctrl_can_undo(ui->ctrl)) execute_command(ui, CMD_UNDO);
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_CONFIRM) {
            if (sym == BS_SDLK_TAB || sym == BS_SDLK_LEFT || sym == BS_SDLK_RIGHT) {
                ui->modal_focus = 1 - ui->modal_focus;
                return;
            }
            if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER || sym == BS_SDLK_SPACE) {
                handle_confirm_action(ui, ui->modal_focus == 0);
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_ABOUT || ui->modal == BS_MODAL_NOTICE) {
            if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER || sym == BS_SDLK_SPACE) {
                close_modal(ui);
            }
            return;
        }
        return;
    }

    if (ev->type == BS_SDL_MOUSEWHEEL) {
        if (ui->modal == BS_MODAL_SELECT_GAME && ui->sg_row_count > 13u) {
            int dy = ev->wheel.y;
            if (ev->wheel.direction == BS_SDL_MOUSEWHEEL_FLIPPED) dy = -dy;
            ui->sg_scroll -= dy * 2;
            int max_scroll = (int)ui->sg_row_count - 13;
            if (ui->sg_scroll < 0) ui->sg_scroll = 0;
            if (ui->sg_scroll > max_scroll) ui->sg_scroll = max_scroll;
        } else if (ui->modal == BS_MODAL_STATISTICS && ui->st_row_count > 12u) {
            int dy = ev->wheel.y;
            if (ev->wheel.direction == BS_SDL_MOUSEWHEEL_FLIPPED) dy = -dy;
            ui->st_scroll -= dy * 2;
            int max_scroll = (int)ui->st_row_count - 12;
            if (ui->st_scroll < 0) ui->st_scroll = 0;
            if (ui->st_scroll > max_scroll) ui->st_scroll = max_scroll;
        }
        return;
    }

    if (ev->type == BS_SDL_MOUSEBUTTONDOWN && ev->button.button == BS_SDL_BUTTON_LEFT) {
        int mx = ev->button.x;
        int my = ev->button.y;

        if (ui->modal == BS_MODAL_SELECT_GAME) {
            bs_sdl_rect_t mr = calc_modal_rect(ui, 680, 490);
            bs_sdl_rect_t close_r = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
            if (pt_in_rect(mx, my, close_r)) { close_modal(ui); return; }

            for (int t = 0; t < 4; ++t) {
                bs_sdl_rect_t tr = {mr.x + 12 + t * 116, mr.y + 32, 110, 24};
                if (pt_in_rect(mx, my, tr)) {
                    ui->sg_tab = t;
                    ui->modal_focus = t;
                    set_text_input(ui, false);
                    sg_rebuild_list(ui, NULL);
                    return;
                }
            }

            bs_sdl_rect_t sr = {mr.x + 76, mr.y + 64, mr.w - 88, 22};
            if (pt_in_rect(mx, my, sr)) {
                ui->modal_focus = 4;
                set_text_input(ui, true);
                return;
            }

            int list_x = mr.x + 12;
            int list_y = mr.y + 94;
            int list_w = mr.w - 24;
            int list_h = mr.h - 144;
            bs_sdl_rect_t lr = {list_x, list_y + 22, list_w - 18, list_h - 22};
            if (pt_in_rect(mx, my, lr)) {
                ui->modal_focus = 5;
                set_text_input(ui, false);
                int row_h = 20;
                int vis_rows = (list_h - 24) / row_h;
                int row_in_view = (my - (list_y + 22)) / row_h;
                int row = ui->sg_scroll + row_in_view;
                if (row >= 0 && (size_t)row < ui->sg_row_count && row_in_view < vis_rows) {
                    if (mx < list_x + 30) {
                        char gid[64];
                        copy_str(gid, sizeof(gid), ui->sg_rows[row]);
                        bs_ctrl_toggle_favorite(ui->ctrl, gid);
                        save_ini(ui);
                        sg_rebuild_list(ui, gid);
                        return;
                    }
                    uint64_t tnow = now_ms(ui);
                    bool dbl = (ev->button.clicks >= 2) ||
                               (row == ui->sg_last_click_row && tnow > ui->sg_last_click_ms && (tnow - ui->sg_last_click_ms) <= 450u);
                    ui->sg_sel = row;
                    ui->sg_last_click_row = row;
                    ui->sg_last_click_ms = tnow;
                    if (dbl) {
                        char gid[64];
                        copy_str(gid, sizeof(gid), ui->sg_rows[row]);
                        close_modal(ui);
                        switch_to_game(ui, gid, 0u);
                    }
                }
                return;
            }

            /* Scrollbar up/down buttons */
            int sb_x = list_x + list_w - 18;
            bs_sdl_rect_t up_r = {sb_x, list_y + 22, 16, 18};
            bs_sdl_rect_t dn_r = {sb_x, list_y + list_h - 20, 16, 18};
            int vis_rows = (list_h - 24) / 20;
            if (pt_in_rect(mx, my, up_r) && ui->sg_scroll > 0) { ui->sg_scroll--; return; }
            if (pt_in_rect(mx, my, dn_r) && ui->sg_scroll + vis_rows < (int)ui->sg_row_count) { ui->sg_scroll++; return; }

            bs_sdl_rect_t fav_r = {mr.x + 12, mr.y + mr.h - 38, 152, 26};
            bs_sdl_rect_t play_r = {mr.x + mr.w - 208, mr.y + mr.h - 38, 96, 26};
            bs_sdl_rect_t cancel_r = {mr.x + mr.w - 104, mr.y + mr.h - 38, 92, 26};
            if (pt_in_rect(mx, my, fav_r)) {
                if (ui->sg_sel >= 0 && (size_t)ui->sg_sel < ui->sg_row_count) {
                    char gid[64];
                    copy_str(gid, sizeof(gid), ui->sg_rows[ui->sg_sel]);
                    bs_ctrl_toggle_favorite(ui->ctrl, gid);
                    save_ini(ui);
                    sg_rebuild_list(ui, gid);
                }
                return;
            }
            if (pt_in_rect(mx, my, play_r)) {
                if (ui->sg_sel >= 0 && (size_t)ui->sg_sel < ui->sg_row_count) {
                    char gid[64];
                    copy_str(gid, sizeof(gid), ui->sg_rows[ui->sg_sel]);
                    close_modal(ui);
                    switch_to_game(ui, gid, 0u);
                }
                return;
            }
            if (pt_in_rect(mx, my, cancel_r)) { close_modal(ui); return; }
            return;
        }

        if (ui->modal == BS_MODAL_SEEDED_DEAL) {
            bs_sdl_rect_t mr = calc_modal_rect(ui, 380, 156);
            bs_sdl_rect_t close_r = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
            bs_sdl_rect_t edit_r = {mr.x + 14, mr.y + 56, mr.w - 28, 24};
            bs_sdl_rect_t deal_r = {mr.x + mr.w - 196, mr.y + mr.h - 38, 86, 26};
            bs_sdl_rect_t cancel_r = {mr.x + mr.w - 100, mr.y + mr.h - 38, 86, 26};
            if (pt_in_rect(mx, my, close_r) || pt_in_rect(mx, my, cancel_r)) { close_modal(ui); return; }
            if (pt_in_rect(mx, my, edit_r)) { ui->modal_focus = 0; set_text_input(ui, true); return; }
            if (pt_in_rect(mx, my, deal_r)) {
                uint64_t v = 0u;
                if (!parse_strict_seed_u64(ui->seed_text, &v)) {
                    copy_str(ui->seed_err, sizeof(ui->seed_err), "Enter integer 1..18446744073709551615.");
                    ui->modal_focus = 0;
                    set_text_input(ui, true);
                    return;
                }
                close_modal(ui);
                if (bs_ctrl_new_deal(ui->ctrl, v)) {
                    sync_board_view_size(ui);
                    save_ini(ui);
                    play_cue(ui, BS_SOUND_DEAL);
                    bs_retro_ui_maybe_prompt_outcome(ui);
                }
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_STATISTICS) {
            bs_sdl_rect_t mr = calc_modal_rect(ui, 640, 450);
            bs_sdl_rect_t close_x = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
            bs_sdl_rect_t rc_r = {mr.x + 12, mr.y + mr.h - 38, 148, 26};
            bs_sdl_rect_t ra_r = {mr.x + 168, mr.y + mr.h - 38, 108, 26};
            bs_sdl_rect_t cl_r = {mr.x + mr.w - 102, mr.y + mr.h - 38, 90, 26};
            if (pt_in_rect(mx, my, close_x) || pt_in_rect(mx, my, cl_r)) { close_modal(ui); return; }
            if (pt_in_rect(mx, my, rc_r)) {
                bs_game_stats_t cur = {0};
                if (bs_ctrl_stats_for_game(ui->ctrl, bs_ctrl_game_id(ui->ctrl), &cur) && cur.played > 0) {
                    open_confirm_modal(ui, CONFIRM_RESET_CURRENT, BS_MODAL_STATISTICS, 0u,
                                       "Reset Game Statistics",
                                       "Reset statistics for the current game?");
                }
                return;
            }
            if (pt_in_rect(mx, my, ra_r)) {
                if (ui->st_row_count > 0u) {
                    open_confirm_modal(ui, CONFIRM_RESET_ALL, BS_MODAL_STATISTICS, 0u,
                                       "Reset All Statistics",
                                       "Reset statistics across all 91 games? This cannot be undone.");
                }
                return;
            }
            return;
        }

        if (ui->modal == BS_MODAL_OUTCOME) {
            bs_sdl_rect_t mr = calc_modal_rect(ui, 430, 165);
            bs_sdl_rect_t close_x = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
            bs_sdl_rect_t new_r = {mr.x + 14, mr.y + mr.h - 38, 94, 26};
            bs_sdl_rect_t rst_r = {mr.x + 116, mr.y + mr.h - 38, 90, 26};
            bs_sdl_rect_t undo_r = {mr.x + 214, mr.y + mr.h - 38, 90, 26};
            bs_sdl_rect_t cl_r = {mr.x + mr.w - 100, mr.y + mr.h - 38, 86, 26};
            if (pt_in_rect(mx, my, close_x) || pt_in_rect(mx, my, cl_r)) { close_modal(ui); return; }
            if (pt_in_rect(mx, my, new_r)) { close_modal(ui); execute_command(ui, CMD_NEW_DEAL); return; }
            if (pt_in_rect(mx, my, rst_r)) { close_modal(ui); execute_command(ui, CMD_RESTART_DEAL); return; }
            if (pt_in_rect(mx, my, undo_r) && bs_ctrl_can_undo(ui->ctrl)) { close_modal(ui); execute_command(ui, CMD_UNDO); return; }
            return;
        }

        if (ui->modal == BS_MODAL_CONFIRM) {
            bs_sdl_rect_t mr = calc_modal_rect(ui, 420, 145);
            bs_sdl_rect_t close_x = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
            bs_sdl_rect_t yes_r = {mr.x + mr.w - 196, mr.y + mr.h - 38, 86, 26};
            bs_sdl_rect_t no_r = {mr.x + mr.w - 100, mr.y + mr.h - 38, 86, 26};
            if (pt_in_rect(mx, my, close_x) || pt_in_rect(mx, my, no_r)) { handle_confirm_action(ui, false); return; }
            if (pt_in_rect(mx, my, yes_r)) { handle_confirm_action(ui, true); return; }
            return;
        }

        if (ui->modal == BS_MODAL_ABOUT || ui->modal == BS_MODAL_NOTICE) {
            int want_h = (ui->modal == BS_MODAL_ABOUT) ? 215 : 145;
            int want_w = (ui->modal == BS_MODAL_ABOUT) ? 490 : 430;
            bs_sdl_rect_t mr = calc_modal_rect(ui, want_w, want_h);
            bs_sdl_rect_t close_x = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
            bs_sdl_rect_t ok_r = {mr.x + mr.w - 102, mr.y + mr.h - 38, 88, 26};
            if (pt_in_rect(mx, my, close_x) || pt_in_rect(mx, my, ok_r)) { close_modal(ui); return; }
            return;
        }
    }
}

/* --- Main Event Routing (Strict Overlay Input Ownership) --- */

static int hit_test_menu_row(bs_sdl_rect_t popup_r, const bs_menu_item_t *items, int count, int mx, int my) {
    if (!pt_in_rect(mx, my, popup_r)) return -1;
    int y = popup_r.y + 3;
    for (int i = 0; i < count; ++i) {
        int h = menu_item_height(&items[i]);
        if (my >= y && my < y + h) {
            return items[i].separator ? -1 : i;
        }
        y += h;
    }
    return -1;
}

bool bs_retro_ui_handle_event(bs_retro_ui_t *ui, const bs_sdl_event_t *ev) {
    if (!ui || !ev || !ui->ctrl) return false;

    if (ev->type == BS_SDL_WINDOWEVENT) {
        if (ev->window.event == BS_SDL_WINDOWEVENT_SIZE_CHANGED) {
            bs_retro_ui_resize(ui, ev->window.data1, ev->window.data2);
            return true;
        }
        if (ev->window.event == BS_SDL_WINDOWEVENT_FOCUS_LOST) {
            release_board_capture(ui);
            close_menus(ui);
            ui->pressed_tb_btn = -1;
            bs_retro_ui_maybe_prompt_outcome(ui);
            return true;
        }
        if (ev->window.event == BS_SDL_WINDOWEVENT_EXPOSED) {
            return true;
        }
        return false;
    }

    /* 1. Topmost overlay: Modal dialog owns ALL keyboard, text, wheel, and mouse input */
    if (ui->modal != BS_MODAL_NONE) {
        handle_modal_event(ui, ev);
        return true;
    }

    /* 2. Second overlay: Open dropdown menu owns keyboard and mouse clicks (never leaks to board!) */
    if (ui->open_menu >= 0) {
        if (ev->type == BS_SDL_KEYDOWN) {
            if (ev->key.keysym.sym == BS_SDLK_ESCAPE) {
                close_menus(ui);
                bs_retro_ui_maybe_prompt_outcome(ui);
            } else if (ev->key.keysym.sym == BS_SDLK_LEFT) {
                open_top_menu(ui, (ui->open_menu + 3) % 4);
            } else if (ev->key.keysym.sym == BS_SDLK_RIGHT) {
                open_top_menu(ui, (ui->open_menu + 1) % 4);
            }
            return true; /* Consumed by open dropdown */
        }
        if (ev->type == BS_SDL_MOUSEMOTION) {
            int mx = ev->motion.x, my = ev->motion.y;
            if (my >= 0 && my < BS_MENUBAR_H) {
                for (int m = 0; m < 4; ++m) {
                    bs_sdl_rect_t hr = {0, 0, 0, 0};
                    if (bs_retro_ui_menu_header_rect(ui, m, &hr) && pt_in_rect(mx, my, hr)) {
                        if (m != ui->open_menu) open_top_menu(ui, m);
                        return true;
                    }
                }
            }
            bs_sdl_rect_t main_r, sub_r;
            get_open_menu_rects(ui, &main_r, &sub_r);
            int sub_hit = (ui->open_submenu != SUBMENU_NONE)
                              ? hit_test_menu_row(sub_r, ui->sub_items, ui->sub_item_count, mx, my)
                              : -1;
            if (sub_hit >= 0) {
                ui->hover_sub_item = sub_hit;
                return true;
            }
            int main_hit = hit_test_menu_row(main_r, ui->menu_items, ui->menu_item_count, mx, my);
            ui->hover_menu_item = main_hit;
            ui->hover_sub_item = -1;
            if (main_hit >= 0 && ui->menu_items[main_hit].submenu_id != SUBMENU_NONE) {
                if (ui->open_submenu != ui->menu_items[main_hit].submenu_id) {
                    populate_submenu(ui, ui->menu_items[main_hit].submenu_id);
                }
            } else if (main_hit >= 0) {
                ui->open_submenu = SUBMENU_NONE;
                ui->sub_item_count = 0;
            }
            return true;
        }
        if (ev->type == BS_SDL_MOUSEBUTTONDOWN && ev->button.button == BS_SDL_BUTTON_LEFT) {
            int mx = ev->button.x, my = ev->button.y;
            if (my >= 0 && my < BS_MENUBAR_H) {
                for (int m = 0; m < 4; ++m) {
                    bs_sdl_rect_t hr = {0, 0, 0, 0};
                    if (bs_retro_ui_menu_header_rect(ui, m, &hr) && pt_in_rect(mx, my, hr)) {
                        if (m == ui->open_menu) {
                            close_menus(ui);
                            bs_retro_ui_maybe_prompt_outcome(ui);
                        } else {
                            open_top_menu(ui, m);
                        }
                        return true;
                    }
                }
            }
            bs_sdl_rect_t main_r, sub_r;
            get_open_menu_rects(ui, &main_r, &sub_r);
            if (ui->open_submenu != SUBMENU_NONE && pt_in_rect(mx, my, sub_r)) {
                int sh = hit_test_menu_row(sub_r, ui->sub_items, ui->sub_item_count, mx, my);
                if (sh >= 0 && ui->sub_items[sh].enabled && ui->sub_items[sh].cmd_id != CMD_NONE) {
                    int cmd = ui->sub_items[sh].cmd_id;
                    close_menus(ui);
                    execute_command(ui, cmd);
                    bs_retro_ui_maybe_prompt_outcome(ui);
                }
                return true;
            }
            if (pt_in_rect(mx, my, main_r)) {
                int mh = hit_test_menu_row(main_r, ui->menu_items, ui->menu_item_count, mx, my);
                if (mh >= 0 && ui->menu_items[mh].enabled) {
                    if (ui->menu_items[mh].submenu_id != SUBMENU_NONE) {
                        populate_submenu(ui, ui->menu_items[mh].submenu_id);
                    } else if (ui->menu_items[mh].cmd_id != CMD_NONE) {
                        int cmd = ui->menu_items[mh].cmd_id;
                        close_menus(ui);
                        execute_command(ui, cmd);
                        bs_retro_ui_maybe_prompt_outcome(ui);
                    }
                }
                return true;
            }
            /* Click outside menu closes dropdown AND consumes the click (zero leak to board!) */
            close_menus(ui);
            bs_retro_ui_maybe_prompt_outcome(ui);
            return true;
        }
        if (ev->type == BS_SDL_MOUSEBUTTONUP) {
            return true; /* Consumed */
        }
    }

    /* 3. Global shortcuts when no overlay is active */
    if (ev->type == BS_SDL_KEYDOWN) {
        int32_t sym = ev->key.keysym.sym;
        uint16_t mod = ev->key.keysym.mod;
        bool ctrl_held = (mod & (BS_KMOD_CTRL | BS_KMOD_GUI)) != 0u;
        bool shift = (mod & BS_KMOD_SHIFT) != 0u;

        if (ctrl_held) {
            if (sym == 'n' || sym == 'N') { execute_command(ui, shift ? CMD_SEEDED_DEAL : CMD_NEW_DEAL); return true; }
            if (sym == 'r' || sym == 'R') { execute_command(ui, CMD_RESTART_DEAL); return true; }
            if (sym == 'g' || sym == 'G') { execute_command(ui, CMD_SELECT_GAME); return true; }
            if ((sym == 'f' || sym == 'F') && shift) { execute_command(ui, CMD_TOGGLE_FAVORITE); return true; }
            if (sym == 'i' || sym == 'I') { execute_command(ui, CMD_STATISTICS); return true; }
            if (sym == 'd' || sym == 'D') { execute_command(ui, CMD_DEAL); return true; }
            if (sym == 'z' || sym == 'Z') { execute_command(ui, shift ? CMD_REDO : CMD_UNDO); return true; }
            if (sym == 'y' || sym == 'Y') { execute_command(ui, CMD_REDO); return true; }
            if (sym == 'h' || sym == 'H') { execute_command(ui, CMD_HINT); return true; }
            if (sym == 'q' || sym == 'Q') { execute_command(ui, CMD_EXIT); return true; }
        }

        uint32_t bmods = shift ? BS_MOD_SHIFT : 0u;
        bool handled = false;
        if (sym == BS_SDLK_LEFT) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_LEFT, bmods);
        else if (sym == BS_SDLK_RIGHT) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_RIGHT, bmods);
        else if (sym == BS_SDLK_UP) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_UP, bmods);
        else if (sym == BS_SDLK_DOWN) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_DOWN, bmods);
        else if (sym == BS_SDLK_RETURN || sym == BS_SDLK_KP_ENTER) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_RETURN, bmods);
        else if (sym == BS_SDLK_SPACE) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_SPACE, bmods);
        else if (sym == BS_SDLK_ESCAPE) handled = bs_ctrl_on_key(ui->ctrl, BS_KEY_ESCAPE, bmods);
        if (handled) {
            bs_retro_ui_maybe_prompt_outcome(ui);
            return true;
        }
        return false;
    }

    /* 4. Mouse routing: captured board drag vs chrome vs board press */
    if (ev->type == BS_SDL_MOUSEMOTION) {
        int mx = ev->motion.x, my = ev->motion.y;
        if (bs_ctrl_wants_capture(ui->ctrl)) {
            bs_sdl_rect_t br = bs_retro_ui_board_rect(ui);
            /* Translate window coords to board-local even outside board bounds! */
            bs_ctrl_on_mouse_move(ui->ctrl, (double)(mx - br.x), (double)(my - br.y));
            return true;
        }
        bs_tb_btn_t btns[TB_COUNT];
        build_toolbar_buttons(ui, btns);
        int new_hover = -1;
        for (int i = 0; i < TB_COUNT; ++i) {
            if (pt_in_rect(mx, my, btns[i].rect)) {
                new_hover = i;
                break;
            }
        }
        if (new_hover != ui->hover_tb_btn) {
            ui->hover_tb_btn = new_hover;
            return true;
        }
        return false;
    }

    if (ev->type == BS_SDL_MOUSEBUTTONDOWN && ev->button.button == BS_SDL_BUTTON_LEFT) {
        int mx = ev->button.x, my = ev->button.y;

        /* Menu bar hit? */
        if (my >= 0 && my < BS_MENUBAR_H) {
            for (int m = 0; m < 4; ++m) {
                bs_sdl_rect_t hr = {0, 0, 0, 0};
                if (bs_retro_ui_menu_header_rect(ui, m, &hr) && pt_in_rect(mx, my, hr)) {
                    open_top_menu(ui, m);
                    return true;
                }
            }
            return false;
        }

        /* Toolbar hit? */
        if (my >= BS_MENUBAR_H && my < BS_CHROME_TOP_H) {
            bs_tb_btn_t btns[TB_COUNT];
            build_toolbar_buttons(ui, btns);
            for (int i = 0; i < TB_COUNT; ++i) {
                if (btns[i].enabled && pt_in_rect(mx, my, btns[i].rect)) {
                    ui->pressed_tb_btn = i;
                    return true;
                }
            }
            return false;
        }

        /* Board area hit */
        bs_sdl_rect_t br = bs_retro_ui_board_rect(ui);
        if (pt_in_rect(mx, my, br)) {
            uint64_t prev_gen = bs_ctrl_deal_gen(ui->ctrl);
            (void)prev_gen;
            int clicks = (ev->button.clicks >= 2) ? 2 : 1;
            bs_ctrl_on_mouse_down(ui->ctrl, (double)(mx - br.x), (double)(my - br.y), clicks);
            if (bs_ctrl_wants_capture(ui->ctrl)) {
                ui->api->CaptureMouse(1);
                ui->mouse_captured = true;
            }
            bs_retro_ui_maybe_prompt_outcome(ui);
            return true;
        }
        return false;
    }

    if (ev->type == BS_SDL_MOUSEBUTTONUP && ev->button.button == BS_SDL_BUTTON_LEFT) {
        int mx = ev->button.x, my = ev->button.y;
        if (ui->pressed_tb_btn >= 0) {
            int pbtn = ui->pressed_tb_btn;
            ui->pressed_tb_btn = -1;
            bs_tb_btn_t btns[TB_COUNT];
            build_toolbar_buttons(ui, btns);
            if (pbtn < TB_COUNT && btns[pbtn].enabled && pt_in_rect(mx, my, btns[pbtn].rect)) {
                static const int k_tb_cmds[TB_COUNT] = {
                    CMD_NEW_DEAL, CMD_RESTART_DEAL, CMD_DEAL,
                    CMD_UNDO, CMD_REDO, CMD_HINT,
                    CMD_SELECT_GAME, CMD_STATISTICS, CMD_TOGGLE_FAVORITE
                };
                execute_command(ui, k_tb_cmds[pbtn]);
            }
            return true;
        }

        if (bs_ctrl_wants_capture(ui->ctrl) || ui->mouse_captured) {
            uint64_t before_clicks = bs_ctrl_single_click_count(ui->ctrl);
            bool was_drag = bs_ctrl_is_dragging(ui->ctrl);
            bs_sdl_rect_t br = bs_retro_ui_board_rect(ui);
            bs_ctrl_on_mouse_up(ui->ctrl, (double)(mx - br.x), (double)(my - br.y));
            if (ui->mouse_captured) {
                ui->api->CaptureMouse(0);
                ui->mouse_captured = false;
            }
            if (was_drag || bs_ctrl_single_click_count(ui->ctrl) != before_clicks) {
                play_cue(ui, BS_SOUND_MOVE);
            }
            bs_retro_ui_maybe_prompt_outcome(ui);
            return true;
        }
    }

    return false;
}

/* --- Rendering --- */

static void draw_card_at(bs_retro_ui_t *ui, bs_card_t card, int x, int y, int w, int h, bool lifted) {
    if (w <= 0 || h <= 0) return;
    int sx = x + (lifted ? 3 : 1);
    int sy = y + (lifted ? 5 : 2);
    bs_color_t scol = lifted ? (bs_color_t){0, 0, 0, 110} : (bs_color_t){0, 0, 0, 65};
    if (w > 6 && h > 6) {
        fill_rect(ui, sx + 2, sy, w - 4, h, scol);
        fill_rect(ui, sx, sy + 2, w, h - 4, scol);
    } else {
        fill_rect(ui, sx, sy, w, h, scol);
    }

    bs_sdl_texture_t *tex = card_texture_for(ui, card);
    if (tex) {
        bs_sdl_rect_t dst = {x, y, w, h};
        ui->api->RenderCopy(ui->renderer, tex, NULL, &dst);
        return;
    }

    /* Crisp 90's vector fallback if deck PNGs unavailable */
    if (!bs_card_face_up(card)) {
        draw_bevel_panel(ui, x, y, w, h, false, false, (bs_color_t){24, 86, 52, 255});
        draw_rect(ui, x + 3, y + 3, w - 6, h - 6, k_col_hi_inner);
        return;
    }
    fill_rect(ui, x, y, w, h, (bs_color_t){248, 247, 242, 255});
    draw_rect(ui, x, y, w, h, k_col_sh_outer);
    uint8_t r = bs_card_rank(card);
    uint8_t s = bs_card_suit(card);
    static const char *const k_rn[15] = {"JK","A","2","3","4","5","6","7","8","9","10","J","Q","K","A"};
    static const char *const k_sn[4] = {"♣","♦","♥","♠"};
    char lbl[12];
    snprintf(lbl, sizeof(lbl), "%s%s", (r <= 14u) ? k_rn[r] : "?", (r == 0u) ? "★" : k_sn[s & 3u]);
    bs_color_t tc = (s == 1u || s == 2u) ? (bs_color_t){192, 24, 32, 255} : k_col_black;
    draw_text_raw(ui, x + 4, y + 3, w - 6, lbl, tc);
}

static void draw_highlight_box(bs_retro_ui_t *ui, int ox, int oy, bs_rect_t r, bs_color_t col, int thickness) {
    int x = ox + (int)llround(r.x) - 2;
    int y = oy + (int)llround(r.y) - 2;
    int w = (int)llround(r.w) + 4;
    int h = (int)llround(r.h) + 4;
    for (int t = 0; t < thickness; ++t) {
        draw_rect(ui, x - t, y - t, w + t * 2, h + t * 2, col);
    }
}

static void render_board(bs_retro_ui_t *ui) {
    bs_sdl_rect_t br = bs_retro_ui_board_rect(ui);
    bs_felt_theme_t theme = bs_ctrl_felt_theme(ui->ctrl);

    bs_color_t felt = {14, 90, 52, 255};
    bs_color_t slot_bg = {9, 63, 35, 255};
    bs_color_t slot_hi = {42, 132, 82, 255};
    bs_color_t slot_sh = {6, 40, 22, 255};
    if (theme == BS_FELT_DEEP_NAVY) {
        felt = (bs_color_t){18, 38, 74, 255};
        slot_bg = (bs_color_t){11, 24, 48, 255};
        slot_hi = (bs_color_t){46, 76, 128, 255};
        slot_sh = (bs_color_t){6, 14, 28, 255};
    } else if (theme == BS_FELT_WARM_SLATE) {
        felt = (bs_color_t){46, 51, 56, 255};
        slot_bg = (bs_color_t){30, 34, 38, 255};
        slot_hi = (bs_color_t){88, 94, 102, 255};
        slot_sh = (bs_color_t){18, 20, 22, 255};
    } else if (theme == BS_THEME_TEAL_95) {
        felt = (bs_color_t){0, 128, 128, 255}; /* #008080 classic 95 Desktop Teal */
        slot_bg = (bs_color_t){0, 96, 96, 255};
        slot_hi = (bs_color_t){48, 168, 168, 255};
        slot_sh = (bs_color_t){0, 64, 64, 255};
    }

    fill_rect(ui, br.x, br.y, br.w, br.h, felt);

    const bs_board_layout_t *lay = bs_ctrl_layout(ui->ctrl);
    if (!lay) return;

    /* Empty slot frames */
    for (size_t i = 0; i < lay->slot_count; ++i) {
        const bs_layout_slot_t *ls = &lay->slots[i];
        if (!ls->visible) continue;
        int sx = br.x + (int)llround(ls->slot_rect.x);
        int sy = br.y + (int)llround(ls->slot_rect.y);
        int sw = (int)llround(ls->slot_rect.w);
        int sh = (int)llround(ls->slot_rect.h);
        if (sw <= 2 || sh <= 2) continue;

        fill_rect(ui, sx, sy, sw, sh, slot_bg);
        draw_line(ui, sx, sy, sx + sw - 1, sy, slot_sh);
        draw_line(ui, sx, sy, sx, sy + sh - 1, slot_sh);
        draw_line(ui, sx, sy + sh - 1, sx + sw - 1, sy + sh - 1, slot_hi);
        draw_line(ui, sx + sw - 1, sy, sx + sw - 1, sy + sh - 1, slot_hi);

        if (ls->type == BS_SLOT_FOUNDATION || ls->type == BS_SLOT_STOCK) {
            const char *g = (ls->type == BS_SLOT_FOUNDATION) ? "A" : "↻";
            draw_text_raw(ui, sx + (sw - BS_FONT_W) / 2, sy + (sh - BS_FONT_H) / 2, sw, g, slot_hi);
        }
    }

    bool dragging = bs_ctrl_is_dragging(ui->ctrl);
    int drop_hl = bs_ctrl_highlighted_drop_slot_id(ui->ctrl);

    for (size_t i = 0; i < lay->slot_count; ++i) {
        const bs_layout_slot_t *ls = &lay->slots[i];
        if (!ls->visible) continue;
        for (size_t k = 0; k < ls->visible_count; ++k) {
            const bs_layout_card_t *lc = &ls->cards[k];
            draw_card_at(ui, lc->card,
                         br.x + (int)llround(lc->rect.x),
                         br.y + (int)llround(lc->rect.y),
                         (int)llround(lc->rect.w),
                         (int)llround(lc->rect.h),
                         false);
        }
        if (dragging && ls->slot_id == drop_hl) {
            bs_rect_t hr = (ls->visible_count > 0u) ? ls->cards[ls->visible_count - 1u].rect : ls->slot_rect;
            draw_highlight_box(ui, br.x, br.y, hr, k_col_cyan, 2);
        }
    }

    if (dragging) {
        size_t dcount = 0u;
        const bs_card_t *dcards = bs_ctrl_drag_cards(ui->ctrl, &dcount);
        bs_rect_t lead = bs_ctrl_drag_lead_rect(ui->ctrl);
        double sx = bs_ctrl_drag_step_x(ui->ctrl);
        double sy = bs_ctrl_drag_step_y(ui->ctrl);
        for (size_t k = 0; k < dcount; ++k) {
            int cx = br.x + (int)llround(lead.x + (double)k * sx);
            int cy = br.y + (int)llround(lead.y + (double)k * sy);
            draw_card_at(ui, dcards[k], cx, cy, (int)llround(lead.w), (int)llround(lead.h), true);
        }
    }

    if (bs_ctrl_has_pickup(ui->ctrl)) {
        int psid = bs_ctrl_pickup_slot_id(ui->ctrl);
        int pcidx = bs_ctrl_pickup_card_index(ui->ctrl);
        const bs_layout_slot_t *pls = bs_layout_find_slot_by_id(lay, psid);
        if (pls && pls->visible && pls->visible_count > 0u) {
            bool have_r = false;
            bs_rect_t pr = {0, 0, 0, 0};
            for (size_t k = 0; k < pls->visible_count; ++k) {
                if ((int)pls->cards[k].card_index >= pcidx) {
                    bs_rect_t cr = pls->cards[k].rect;
                    if (!have_r) {
                        pr = cr;
                        have_r = true;
                    } else {
                        double rx = fmin(pr.x, cr.x);
                        double ry = fmin(pr.y, cr.y);
                        double rr = fmax(pr.x + pr.w, cr.x + cr.w);
                        double rb = fmax(pr.y + pr.h, cr.y + cr.h);
                        pr = (bs_rect_t){rx, ry, rr - rx, rb - ry};
                    }
                }
            }
            if (have_r) {
                draw_highlight_box(ui, br.x, br.y, pr, k_col_gold, 2);
            }
        }
    }

    if (bs_ctrl_has_focus(ui->ctrl)) {
        int fsid = bs_ctrl_focused_slot_id(ui->ctrl);
        int fcidx = bs_ctrl_focused_card_index(ui->ctrl);
        const bs_layout_slot_t *fls = bs_layout_find_slot_by_id(lay, fsid);
        if (fls && fls->visible) {
            bs_rect_t fr = fls->slot_rect;
            if (fcidx >= 0) {
                for (size_t k = 0; k < fls->visible_count; ++k) {
                    if ((int)fls->cards[k].card_index == fcidx) {
                        fr = fls->cards[k].rect;
                        break;
                    }
                }
            }
            draw_highlight_box(ui, br.x, br.y, fr, k_col_cyan, 2);
        }
    }
}

static void render_menubar_and_toolbar(bs_retro_ui_t *ui) {
    /* Menu bar */
    fill_rect(ui, 0, 0, ui->win_w, BS_MENUBAR_H, k_col_face);
    draw_line(ui, 0, BS_MENUBAR_H - 1, ui->win_w - 1, BS_MENUBAR_H - 1, k_col_sh_inner);

    static const char *const k_menus[4] = {"Game", "Options", "View", "Help"};
    for (int m = 0; m < 4; ++m) {
        bs_sdl_rect_t hr = {0, 0, 0, 0};
        if (!bs_retro_ui_menu_header_rect(ui, m, &hr)) continue;
        if (ui->open_menu == m) {
            fill_rect(ui, hr.x, hr.y, hr.w, hr.h, k_col_navy);
            draw_text_raw(ui, hr.x + 8, hr.y + 2, hr.w - 8, k_menus[m], k_col_white);
        } else {
            draw_text_raw(ui, hr.x + 8, hr.y + 2, hr.w - 8, k_menus[m], k_col_black);
        }
    }

    /* Toolbar */
    fill_rect(ui, 0, BS_MENUBAR_H, ui->win_w, BS_TOOLBAR_H, k_col_face);
    draw_line(ui, 0, BS_MENUBAR_H, ui->win_w - 1, BS_MENUBAR_H, k_col_hi_outer);
    draw_line(ui, 0, BS_CHROME_TOP_H - 1, ui->win_w - 1, BS_CHROME_TOP_H - 1, k_col_sh_inner);

    bs_tb_btn_t btns[TB_COUNT];
    build_toolbar_buttons(ui, btns);
    bool fav = bs_ctrl_is_favorite(ui->ctrl, bs_ctrl_game_id(ui->ctrl));
    for (int i = 0; i < TB_COUNT; ++i) {
        if (btns[i].separator_before) {
            int sx = btns[i].rect.x - 5;
            draw_line(ui, sx, BS_MENUBAR_H + 5, sx, BS_CHROME_TOP_H - 6, k_col_sh_inner);
            draw_line(ui, sx + 1, BS_MENUBAR_H + 5, sx + 1, BS_CHROME_TOP_H - 6, k_col_hi_outer);
        }
        const char *lbl = (i == TB_FAV) ? (fav ? "★ Fav" : "☆ Fav") : btns[i].label;
        bool pressed = (ui->pressed_tb_btn == i) || (i == TB_FAV && fav);
        draw_button_90s(ui, btns[i].rect, lbl, btns[i].enabled, pressed, false, false);
    }
}

static void render_statusbar(bs_retro_ui_t *ui) {
    int sy = ui->win_h - BS_STATUSBAR_H;
    fill_rect(ui, 0, sy, ui->win_w, BS_STATUSBAR_H, k_col_face);
    draw_line(ui, 0, sy, ui->win_w - 1, sy, k_col_hi_outer);

    char seedbuf[48];
    snprintf(seedbuf, sizeof(seedbuf), "Seed #%llu", (unsigned long long)bs_ctrl_seed(ui->ctrl));
    int w = ui->win_w;
    int seed_w = measure_text_px(seedbuf) + 14;
    if (seed_w < 110) seed_w = 110;
    if (seed_w > 220) seed_w = 220;
    int time_w = 72;
    int score_w = 112;
    int status_w = w - seed_w - time_w - score_w - 14;
    if (status_w < 80) status_w = 80;

    int x0 = 4;
    int x1 = x0 + status_w + 2;
    int x2 = x1 + score_w + 2;
    int x3 = x2 + time_w + 2;
    int py = sy + 3;
    int ph = BS_STATUSBAR_H - 6;

    draw_bevel_panel(ui, x0, py, status_w, ph, true, false, k_col_face);
    draw_bevel_panel(ui, x1, py, score_w, ph, true, false, k_col_face);
    draw_bevel_panel(ui, x2, py, time_w, ph, true, false, k_col_face);
    draw_bevel_panel(ui, x3, py, w - x3 - 4, ph, true, false, k_col_face);

    const char *sb = bs_ctrl_status_text(ui->ctrl);
    draw_text_clipped(ui, x0 + 6, py + 1, status_w - 12, (sb && sb[0]) ? sb : "Ready.", k_col_black);

    const bs_engine_t *eng = bs_ctrl_engine(ui->ctrl);
    bool score_hidden = eng && ((bs_engine_get_features(eng) & BS_FEATURE_SCORE_HIDDEN) != 0u);
    if (!score_hidden) {
        const char *sc = eng ? bs_engine_get_score(eng) : "0";
        char sbuf[48];
        snprintf(sbuf, sizeof(sbuf), "Score: %s", (sc && sc[0]) ? sc : "0");
        draw_text_clipped(ui, x1 + 6, py + 1, score_w - 10, sbuf, k_col_black);
    }

    char tbuf[24] = {0};
    bs_ctrl_format_seconds(bs_ctrl_elapsed_seconds(ui->ctrl), tbuf, sizeof(tbuf));
    draw_text_clipped(ui, x2 + 6, py + 1, time_w - 10, tbuf, k_col_black);

    draw_text_clipped(ui, x3 + 6, py + 1, (w - x3 - 10), seedbuf, k_col_black);
}

static void render_menu_popup(bs_retro_ui_t *ui,
                              bs_sdl_rect_t r,
                              const bs_menu_item_t *items,
                              int count,
                              int hover_idx) {
    fill_rect(ui, r.x + 2, r.y + 2, r.w, r.h, (bs_color_t){0, 0, 0, 80});
    draw_bevel_panel(ui, r.x, r.y, r.w, r.h, false, true, k_col_face);

    int y = r.y + 3;
    for (int i = 0; i < count; ++i) {
        const bs_menu_item_t *it = &items[i];
        int h = menu_item_height(it);
        if (it->separator) {
            draw_line(ui, r.x + 6, y + 3, r.x + r.w - 7, y + 3, k_col_sh_inner);
            draw_line(ui, r.x + 6, y + 4, r.x + r.w - 7, y + 4, k_col_hi_outer);
            y += h;
            continue;
        }
        bool hi = (i == hover_idx && it->enabled);
        if (hi) {
            fill_rect(ui, r.x + 3, y, r.w - 6, h, k_col_navy);
        }
        bs_color_t tc = hi ? k_col_white : k_col_black;
        if (it->checked) {
            const char *ind = it->is_radio ? "•" : "✓";
            if (it->enabled) draw_text_raw(ui, r.x + 8, y + 3, 16, ind, tc);
            else draw_text_disabled(ui, r.x + 8, y + 3, 16, ind);
        }
        if (it->enabled) {
            draw_text_raw(ui, r.x + 24, y + 3, r.w - 32, it->label, tc);
        } else {
            draw_text_disabled(ui, r.x + 24, y + 3, r.w - 32, it->label);
        }
        if (it->shortcut[0] != '\0') {
            int sw = measure_text_px(it->shortcut);
            int sx = r.x + r.w - sw - 10;
            if (it->enabled) draw_text_raw(ui, sx, y + 3, sw + 4, it->shortcut, tc);
            else draw_text_disabled(ui, sx, y + 3, sw + 4, it->shortcut);
        }
        y += h;
    }
}

static void draw_modal_frame(bs_retro_ui_t *ui, bs_sdl_rect_t mr, const char *title) {
    /* Subtle 90's backdrop dim & drop shadow */
    fill_rect(ui, 0, 0, ui->win_w, ui->win_h, (bs_color_t){0, 0, 0, 64});
    fill_rect(ui, mr.x + 4, mr.y + 4, mr.w, mr.h, (bs_color_t){0, 0, 0, 110});
    draw_bevel_panel(ui, mr.x, mr.y, mr.w, mr.h, false, true, k_col_face);

    /* Classic 90's active navy titlebar */
    fill_rect(ui, mr.x + 3, mr.y + 3, mr.w - 6, 22, k_col_navy);
    fill_rect(ui, mr.x + mr.w / 2, mr.y + 3, mr.w / 2 - 3, 22, k_col_navy_hi);
    draw_text_clipped(ui, mr.x + 9, mr.y + 6, mr.w - 40, title, k_col_white);

    bs_sdl_rect_t close_r = {mr.x + mr.w - 22, mr.y + 5, 16, 16};
    draw_button_90s(ui, close_r, "X", true, false, false, false);
}

static void render_modal(bs_retro_ui_t *ui) {
    if (ui->modal == BS_MODAL_SELECT_GAME) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 680, 490);
        draw_modal_frame(ui, mr, "Select Solitaire Game");

        char all_lbl[32];
        snprintf(all_lbl, sizeof(all_lbl), "All (%zu)", bs_catalog_count());
        const char *tabs[4] = {all_lbl, "Flagships", "Favorites", "Recent"};
        for (int t = 0; t < 4; ++t) {
            bs_sdl_rect_t tr = {mr.x + 12 + t * 116, mr.y + 32, 110, 24};
            draw_button_90s(ui, tr, tabs[t], true, ui->sg_tab == t, false, ui->modal_focus == t);
        }

        draw_text_raw(ui, mr.x + 12, mr.y + 67, 60, "Search:", k_col_black);
        bs_sdl_rect_t sr = {mr.x + 76, mr.y + 64, mr.w - 88, 22};
        draw_bevel_panel(ui, sr.x, sr.y, sr.w, sr.h, true, true, k_col_white);
        char sdisp[104];
        snprintf(sdisp, sizeof(sdisp), "%s%s", ui->sg_search, (ui->modal_focus == 4) ? "_" : "");
        draw_text_clipped(ui, sr.x + 5, sr.y + 3, sr.w - 10, sdisp, k_col_black);

        int lx = mr.x + 12, ly = mr.y + 94, lw = mr.w - 24, lh = mr.h - 144;
        draw_bevel_panel(ui, lx, ly, lw, lh, true, true, k_col_white);
        /* Table header */
        fill_rect(ui, lx + 2, ly + 2, lw - 4, 20, k_col_face);
        draw_line(ui, lx + 2, ly + 21, lx + lw - 3, ly + 21, k_col_sh_inner);
        draw_text_raw(ui, lx + 8, ly + 4, 24, "★", k_col_black);
        draw_text_raw(ui, lx + 34, ly + 4, 180, "Game", k_col_black);
        draw_text_raw(ui, lx + 240, ly + 4, 130, "ID", k_col_black);
        draw_text_raw(ui, lx + 382, ly + 4, 96, "Won/Play", k_col_black);
        draw_text_raw(ui, lx + 486, ly + 4, 52, "Win%", k_col_black);
        draw_text_raw(ui, lx + 550, ly + 4, 80, "BestTime", k_col_black);

        int row_h = 20;
        int vis_rows = (lh - 24) / row_h;
        for (int r = 0; r < vis_rows; ++r) {
            int idx = ui->sg_scroll + r;
            if ((size_t)idx >= ui->sg_row_count) break;
            int ry = ly + 22 + r * row_h;
            bool sel = (idx == ui->sg_sel);
            if (sel) {
                fill_rect(ui, lx + 2, ry, lw - 22, row_h, k_col_navy);
            }
            bs_color_t tc = sel ? k_col_white : k_col_black;
            const char *gid = ui->sg_rows[idx];
            bool fav = bs_ctrl_is_favorite(ui->ctrl, gid);
            char disp[64] = {0};
            bs_catalog_format_display_name(gid, disp, sizeof(disp));

            bs_game_stats_t gs = {0};
            bool has_gs = bs_ctrl_stats_for_game(ui->ctrl, gid, &gs);
            int64_t played = has_gs ? gs.played : 0;
            int64_t won = has_gs ? gs.won : 0;
            char wp[32], pct[16], tm[24] = {0};
            snprintf(wp, sizeof(wp), "%lld/%lld", (long long)won, (long long)played);
            if (played > 0) snprintf(pct, sizeof(pct), "%ld%%", (long)llround(100.0 * (double)won / (double)played));
            else snprintf(pct, sizeof(pct), "-");
            bs_ctrl_format_seconds(has_gs ? gs.best_time_s : -1, tm, sizeof(tm));

            draw_text_raw(ui, lx + 8, ry + 2, 20, fav ? "★" : "☆", sel ? k_col_gold : k_col_black);
            draw_text_clipped(ui, lx + 34, ry + 2, 200, disp, tc);
            draw_text_clipped(ui, lx + 240, ry + 2, 136, gid, tc);
            draw_text_clipped(ui, lx + 382, ry + 2, 96, wp, tc);
            draw_text_clipped(ui, lx + 486, ry + 2, 56, pct, tc);
            draw_text_clipped(ui, lx + 550, ry + 2, 76, tm, tc);
        }

        /* Simple 90's scrollbar */
        int sbx = lx + lw - 18;
        fill_rect(ui, sbx, ly + 22, 16, lh - 24, k_col_hi_inner);
        draw_button_90s(ui, (bs_sdl_rect_t){sbx, ly + 22, 16, 18}, "^", ui->sg_scroll > 0, false, false, false);
        draw_button_90s(ui, (bs_sdl_rect_t){sbx, ly + lh - 20, 16, 18}, "v",
                        ui->sg_scroll + vis_rows < (int)ui->sg_row_count, false, false, false);

        bool has_sel = (ui->sg_sel >= 0 && (size_t)ui->sg_sel < ui->sg_row_count);
        bool sel_fav = has_sel && bs_ctrl_is_favorite(ui->ctrl, ui->sg_rows[ui->sg_sel]);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + 12, mr.y + mr.h - 38, 152, 26},
                        has_sel ? (sel_fav ? "Remove Favorite" : "Add Favorite") : "Toggle Favorite",
                        has_sel, false, false, ui->modal_focus == 6);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 208, mr.y + mr.h - 38, 96, 26},
                        "Play Game", has_sel, false, true, ui->modal_focus == 7);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 104, mr.y + mr.h - 38, 92, 26},
                        "Cancel", true, false, false, ui->modal_focus == 8);
        return;
    }

    if (ui->modal == BS_MODAL_SEEDED_DEAL) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 380, 156);
        draw_modal_frame(ui, mr, "New Seeded Deal");
        draw_text_raw(ui, mr.x + 14, mr.y + 34, mr.w - 28, "Enter a positive integer seed:", k_col_black);
        bs_sdl_rect_t er = {mr.x + 14, mr.y + 56, mr.w - 28, 24};
        draw_bevel_panel(ui, er.x, er.y, er.w, er.h, true, true, k_col_white);
        char buf[40];
        snprintf(buf, sizeof(buf), "%s%s", ui->seed_text, (ui->modal_focus == 0) ? "_" : "");
        draw_text_clipped(ui, er.x + 6, er.y + 4, er.w - 12, buf, k_col_black);
        if (ui->seed_err[0] != '\0') {
            draw_text_clipped(ui, mr.x + 14, mr.y + 86, mr.w - 28, ui->seed_err, k_col_red);
        }
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 196, mr.y + mr.h - 38, 86, 26},
                        "Deal", true, false, true, ui->modal_focus == 1);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 100, mr.y + mr.h - 38, 86, 26},
                        "Cancel", true, false, false, ui->modal_focus == 2);
        return;
    }

    if (ui->modal == BS_MODAL_STATISTICS) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 640, 450);
        draw_modal_frame(ui, mr, "Statistics");

        const char *cur_gid = bs_ctrl_game_id(ui->ctrl);
        char disp[64] = {0};
        bs_catalog_format_display_name(cur_gid, disp, sizeof(disp));
        char hdr[96];
        snprintf(hdr, sizeof(hdr), "Current Game: %s", disp);
        draw_text_clipped(ui, mr.x + 12, mr.y + 32, mr.w - 24, hdr, k_col_black);

        bs_game_stats_t cur = {0};
        bool has_cur = bs_ctrl_stats_for_game(ui->ctrl, cur_gid, &cur);
        char sum[160];
        if (has_cur && cur.played > 0) {
            char tb[24] = {0};
            bs_ctrl_format_seconds(cur.best_time_s, tb, sizeof(tb));
            long pct = (long)llround(100.0 * (double)cur.won / (double)cur.played);
            snprintf(sum, sizeof(sum), "Played: %lld | Won: %lld (%ld%%) | Streak: %lld (Best: %lld) | Best: %s",
                     (long long)cur.played, (long long)cur.won, pct,
                     (long long)cur.current_streak, (long long)cur.best_streak, tb);
        } else {
            snprintf(sum, sizeof(sum), "Played: 0 | Won: 0 (0%%) | Streak: 0 (Best: 0) | Best: --:--");
        }
        draw_text_clipped(ui, mr.x + 12, mr.y + 52, mr.w - 24, sum, k_col_black);

        int lx = mr.x + 12, ly = mr.y + 74, lw = mr.w - 24, lh = mr.h - 124;
        draw_bevel_panel(ui, lx, ly, lw, lh, true, true, k_col_white);
        fill_rect(ui, lx + 2, ly + 2, lw - 4, 20, k_col_face);
        draw_line(ui, lx + 2, ly + 21, lx + lw - 3, ly + 21, k_col_sh_inner);
        draw_text_raw(ui, lx + 8, ly + 4, 180, "Game", k_col_black);
        draw_text_raw(ui, lx + 220, ly + 4, 70, "Played", k_col_black);
        draw_text_raw(ui, lx + 300, ly + 4, 60, "Won", k_col_black);
        draw_text_raw(ui, lx + 370, ly + 4, 60, "Win%", k_col_black);
        draw_text_raw(ui, lx + 440, ly + 4, 80, "Streak", k_col_black);
        draw_text_raw(ui, lx + 520, ly + 4, 80, "BestTime", k_col_black);

        int vis_rows = (lh - 24) / 20;
        for (int r = 0; r < vis_rows; ++r) {
            int idx = ui->st_scroll + r;
            if ((size_t)idx >= ui->st_row_count) break;
            int ry = ly + 22 + r * 20;
            const bs_game_stats_t *e = &ui->st_rows[idx];
            char gname[64] = {0}, pl[16], wn[16], pct[16], stk[16], tb[24] = {0};
            bs_catalog_format_display_name(e->game_id, gname, sizeof(gname));
            snprintf(pl, sizeof(pl), "%lld", (long long)e->played);
            snprintf(wn, sizeof(wn), "%lld", (long long)e->won);
            snprintf(pct, sizeof(pct), "%ld%%", e->played > 0 ? (long)llround(100.0 * (double)e->won / (double)e->played) : 0L);
            snprintf(stk, sizeof(stk), "%lld", (long long)e->best_streak);
            bs_ctrl_format_seconds(e->best_time_s, tb, sizeof(tb));
            draw_text_clipped(ui, lx + 8, ry + 2, 206, gname, k_col_black);
            draw_text_clipped(ui, lx + 220, ry + 2, 70, pl, k_col_black);
            draw_text_clipped(ui, lx + 300, ry + 2, 60, wn, k_col_black);
            draw_text_clipped(ui, lx + 370, ry + 2, 60, pct, k_col_black);
            draw_text_clipped(ui, lx + 440, ry + 2, 70, stk, k_col_black);
            draw_text_clipped(ui, lx + 520, ry + 2, 76, tb, k_col_black);
        }

        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + 12, mr.y + mr.h - 38, 148, 26},
                        "Reset Current", has_cur && cur.played > 0, false, false, ui->modal_focus == 0);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + 168, mr.y + mr.h - 38, 108, 26},
                        "Reset All", ui->st_row_count > 0u, false, false, ui->modal_focus == 1);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 102, mr.y + mr.h - 38, 90, 26},
                        "Close", true, false, true, ui->modal_focus == 2);
        return;
    }

    if (ui->modal == BS_MODAL_OUTCOME) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 430, 165);
        draw_modal_frame(ui, mr, ui->outcome_won ? "You Won!" : "No More Moves");
        if (ui->outcome_won) {
            char disp[64] = {0}, tb[24] = {0}, l1[128], l2[128];
            bs_catalog_format_display_name(bs_ctrl_game_id(ui->ctrl), disp, sizeof(disp));
            bs_ctrl_format_seconds(bs_ctrl_elapsed_seconds(ui->ctrl), tb, sizeof(tb));
            const bs_engine_t *eng = bs_ctrl_engine(ui->ctrl);
            bool score_hidden = eng && ((bs_engine_get_features(eng) & BS_FEATURE_SCORE_HIDDEN) != 0u);
            const char *sc = eng ? bs_engine_get_score(eng) : "0";
            snprintf(l1, sizeof(l1), "Congratulations! You won %s!", disp);
            if (!score_hidden && sc && sc[0] != '\0') {
                snprintf(l2, sizeof(l2), "Time: %s  |  Score: %s%s", tb, sc,
                         bs_ctrl_is_new_best_time(ui->ctrl) ? "  (★ New Best!)" : "");
            } else {
                snprintf(l2, sizeof(l2), "Time: %s%s", tb,
                         bs_ctrl_is_new_best_time(ui->ctrl) ? "  (★ New Best!)" : "");
            }
            draw_text_clipped(ui, mr.x + 16, mr.y + 42, mr.w - 32, l1, k_col_black);
            draw_text_clipped(ui, mr.x + 16, mr.y + 66, mr.w - 32, l2, k_col_black);
        } else {
            draw_text_clipped(ui, mr.x + 16, mr.y + 42, mr.w - 32, "There are no more valid moves available.", k_col_black);
            draw_text_clipped(ui, mr.x + 16, mr.y + 66, mr.w - 32, "Try Undo, Restart, or start a New Deal.", k_col_black);
        }
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + 14, mr.y + mr.h - 38, 94, 26}, "New Deal", true, false, true, ui->modal_focus == 0);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + 116, mr.y + mr.h - 38, 90, 26}, "Restart", true, false, false, ui->modal_focus == 1);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + 214, mr.y + mr.h - 38, 90, 26}, "Undo", bs_ctrl_can_undo(ui->ctrl), false, false, ui->modal_focus == 2);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 100, mr.y + mr.h - 38, 86, 26}, "Close", true, false, false, ui->modal_focus == 3);
        return;
    }

    if (ui->modal == BS_MODAL_CONFIRM) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 420, 145);
        draw_modal_frame(ui, mr, ui->confirm_title);
        draw_text_clipped(ui, mr.x + 16, mr.y + 48, mr.w - 32, ui->confirm_msg, k_col_black);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 196, mr.y + mr.h - 38, 86, 26}, "Yes", true, false, true, ui->modal_focus == 0);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 100, mr.y + mr.h - 38, 86, 26}, "No", true, false, false, ui->modal_focus == 1);
        return;
    }

    if (ui->modal == BS_MODAL_ABOUT) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 490, 215);
        draw_modal_frame(ui, mr, "About BetterSolitaire");
        draw_text_raw(ui, mr.x + 16, mr.y + 38, mr.w - 32, "BetterSolitaire - 90's Linux Edition v1.0", k_col_black);
        draw_text_raw(ui, mr.x + 16, mr.y + 60, mr.w - 32, "Built for Devuan & The Lunduke Operating System", k_col_black);
        draw_text_raw(ui, mr.x + 16, mr.y + 84, mr.w - 32, "91 games from GNOME AisleRiot (GPL-3.0-or-later)", k_col_black);
        draw_text_raw(ui, mr.x + 16, mr.y + 104, mr.w - 32, "Embedded Scheme runtime: s7 (0BSD)", k_col_black);
        draw_text_raw(ui, mr.x + 16, mr.y + 124, mr.w - 32, "7 Uniform SVG-derived card decks (PNG / Pure-C)", k_col_black);
        draw_text_raw(ui, mr.x + 16, mr.y + 144, mr.w - 32, "See Licenses/ for full copyright & license notices.", k_col_black);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 102, mr.y + mr.h - 38, 88, 26}, "OK", true, false, true, true);
        return;
    }

    if (ui->modal == BS_MODAL_NOTICE) {
        bs_sdl_rect_t mr = calc_modal_rect(ui, 430, 145);
        draw_modal_frame(ui, mr, ui->notice_title);
        draw_text_clipped(ui, mr.x + 16, mr.y + 48, mr.w - 32, ui->notice_msg, k_col_black);
        draw_button_90s(ui, (bs_sdl_rect_t){mr.x + mr.w - 102, mr.y + mr.h - 38, 88, 26}, "OK", true, false, true, true);
    }
}

void bs_retro_ui_render(bs_retro_ui_t *ui) {
    if (!ui || !ui->renderer || !ui->api) return;
    ui->api->SetRenderDrawBlendMode(ui->renderer, BS_SDL_BLENDMODE_BLEND);
    set_col(ui, k_col_face);
    ui->api->RenderClear(ui->renderer);

    render_board(ui);
    render_menubar_and_toolbar(ui);
    render_statusbar(ui);

    if (ui->open_menu >= 0) {
        bs_sdl_rect_t main_r, sub_r;
        get_open_menu_rects(ui, &main_r, &sub_r);
        render_menu_popup(ui, main_r, ui->menu_items, ui->menu_item_count, ui->hover_menu_item);
        if (ui->open_submenu != SUBMENU_NONE && ui->sub_item_count > 0) {
            render_menu_popup(ui, sub_r, ui->sub_items, ui->sub_item_count, ui->hover_sub_item);
        }
    }

    if (ui->modal != BS_MODAL_NONE) {
        render_modal(ui);
    }

    ui->api->RenderPresent(ui->renderer);
}

/* --- Lifecycle & Inspection --- */

bs_retro_ui_t *bs_retro_ui_create(bs_sdl2_api_t *api,
                                  bs_sdl_renderer_t *renderer,
                                  bs_ctrl_t *ctrl,
                                  const char *decks_dir,
                                  const bs_retro_host_cbs_t *cbs,
                                  int win_w,
                                  int win_h) {
    if (!api || !ctrl) return NULL;
    bs_retro_ui_t *ui = (bs_retro_ui_t *)calloc(1u, sizeof(bs_retro_ui_t));
    if (!ui) return NULL;
    ui->api = api;
    ui->renderer = renderer;
    ui->ctrl = ctrl;
    if (cbs) ui->cbs = *cbs;
    copy_str(ui->decks_dir, sizeof(ui->decks_dir), decks_dir ? decks_dir : "");
    ui->win_w = win_w > 1 ? win_w : 1120;
    ui->win_h = win_h > 1 ? win_h : 750;
    ui->open_menu = -1;
    ui->hover_menu_item = -1;
    ui->hover_sub_item = -1;
    ui->pressed_tb_btn = -1;
    ui->hover_tb_btn = -1;
    ui->card_px_w = 240u;
    ui->card_px_h = 336u;
    ui->card_aspect = 240.0 / 336.0;
    sync_board_view_size(ui);
    return ui;
}

void bs_retro_ui_destroy(bs_retro_ui_t *ui) {
    if (!ui) return;
    set_text_input(ui, false);
    free_deck_textures(ui);
    if (ui->font_tex && ui->api && ui->api->DestroyTexture) {
        ui->api->DestroyTexture(ui->font_tex);
        ui->font_tex = NULL;
    }
    free(ui);
}

void bs_retro_ui_set_renderer(bs_retro_ui_t *ui, bs_sdl_renderer_t *renderer) {
    if (!ui) return;
    free_deck_textures(ui);
    if (ui->font_tex && ui->api && ui->api->DestroyTexture) {
        ui->api->DestroyTexture(ui->font_tex);
        ui->font_tex = NULL;
    }
    ui->renderer = renderer;
}

void bs_retro_ui_resize(bs_retro_ui_t *ui, int win_w, int win_h) {
    if (!ui) return;
    if (win_w > 1) ui->win_w = win_w;
    if (win_h > 1) ui->win_h = win_h;
    sync_board_view_size(ui);
}

bool bs_retro_ui_is_menu_open(const bs_retro_ui_t *ui) {
    return ui && ui->open_menu >= 0;
}

bs_retro_modal_t bs_retro_ui_modal_kind(const bs_retro_ui_t *ui) {
    return ui ? ui->modal : BS_MODAL_NONE;
}

size_t bs_retro_ui_select_game_row_count(const bs_retro_ui_t *ui) {
    return ui ? ui->sg_row_count : 0u;
}

const char *bs_retro_ui_select_game_selected_id(const bs_retro_ui_t *ui) {
    if (!ui || ui->sg_sel < 0 || (size_t)ui->sg_sel >= ui->sg_row_count) return "";
    return ui->sg_rows[ui->sg_sel];
}

int bs_retro_ui_modal_focus_index(const bs_retro_ui_t *ui) {
    return ui ? ui->modal_focus : -1;
}

const char *bs_retro_ui_select_game_search(const bs_retro_ui_t *ui) {
    return ui ? ui->sg_search : "";
}

double bs_retro_ui_card_aspect(const bs_retro_ui_t *ui) {
    return ui ? ui->card_aspect : (240.0 / 336.0);
}
