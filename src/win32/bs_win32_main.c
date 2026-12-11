#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_IE
#define _WIN32_IE 0x0600
#endif

#include "bs_catalog.h"
#include "bs_controller_core.h"
#include "bs_win32_decks.h"
#include "bs_win32_dialogs.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <shlobj.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CLOCK_TIMER_ID ((UINT_PTR)-1)

enum {
    IDM_GAME_NEW = 1001,
    IDM_GAME_RESTART = 1002,
    IDM_GAME_SEEDED = 1003,
    IDM_GAME_SELECT = 1004,
    IDM_GAME_FAVORITE = 1005,
    IDM_GAME_STATS = 1006,
    IDM_GAME_DEAL = 1007,
    IDM_GAME_UNDO = 1008,
    IDM_GAME_REDO = 1009,
    IDM_GAME_HINT = 1010,
    IDM_GAME_EXIT = 1011,

    IDM_QUICK_KLONDIKE = 1020,
    IDM_QUICK_FREECELL = 1021,
    IDM_QUICK_SPIDER = 1022,

    IDM_HELP_ABOUT = 1030,

    IDM_RECENT_BASE = 1100, /* up to 12 items */
    IDM_OPTION_BASE = 1200, /* up to 32 items */
    IDM_DECK_BASE = 1300,   /* up to 16 items */
    IDM_THEME_BASE = 1400   /* 0..3 */
};

#define IDC_STATUSBAR 1500

typedef struct {
    HINSTANCE hinst;
    HWND hwnd;
    HWND status_hwnd;
    HMENU hmenu;
    HMENU options_menu;
    HMENU recents_menu;
    HMENU decks_menu;
    HMENU themes_menu;
    HICON icon_big;
    HICON icon_small;

    bs_ctrl_t *ctrl;
    bs_win32_deck_t deck;

    wchar_t exe_dir_w[32768];
    wchar_t games_dir_w[32768];
    wchar_t decks_dir_w[32768];
    wchar_t ini_dir_w[32768];
    wchar_t ini_path_w[32768];
    bool has_ini_path;

    uint64_t armed_timer_id;
    bool releasing_capture;
    int modal_depth;
    uint32_t save_seq;
    bool save_error_shown;

    uint32_t option_bits[32];
    size_t option_count;
    char recent_ids[12][64];
    size_t recent_count;

    uint64_t last_prompted_deal_gen;
    bs_game_state_t last_prompted_state;

    LARGE_INTEGER qpc_freq;
} bs_win32_app_t;

static bs_win32_app_t g_app;

static double win32_qpc_clock(void *ctx) {
    const bs_win32_app_t *app = (const bs_win32_app_t *)ctx;
    if (app && app->qpc_freq.QuadPart > 0) {
        LARGE_INTEGER now;
        if (QueryPerformanceCounter(&now)) {
            return (double)now.QuadPart / (double)app->qpc_freq.QuadPart;
        }
    }
    return (double)GetTickCount64() / 1000.0;
}

static void utf8_to_wide_s(const char *src, wchar_t *dst, int cap) {
    if (!dst || cap <= 0) return;
    dst[0] = L'\0';
    if (!src || src[0] == '\0') return;
    if (MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap) <= 0) {
        dst[0] = L'\0';
    }
}

static char *wide_to_utf8_alloc(const wchar_t *src) {
    if (!src) return NULL;
    int len = WideCharToMultiByte(CP_UTF8, 0, src, -1, NULL, 0, NULL, NULL);
    if (len <= 0) return NULL;
    char *out = (char *)malloc((size_t)len);
    if (!out) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, src, -1, out, len, NULL, NULL) <= 0) {
        free(out);
        return NULL;
    }
    return out;
}

static bool resolve_module_dir(wchar_t *out_dir, size_t out_cap) {
    if (!out_dir || out_cap < 4u) return false;
    DWORD cap = 512u;
    wchar_t *buf = NULL;
    while (cap <= 32768u) {
        buf = (wchar_t *)malloc((size_t)cap * sizeof(wchar_t));
        if (!buf) return false;
        DWORD len = GetModuleFileNameW(NULL, buf, cap);
        if (len == 0u) {
            free(buf);
            return false;
        }
        if (len < cap - 1u) {
            wchar_t *slash = wcsrchr(buf, L'\\');
            wchar_t *fslash = wcsrchr(buf, L'/');
            if (fslash && (!slash || fslash > slash)) slash = fslash;
            if (!slash || (size_t)(slash - buf) + 1u > out_cap) {
                free(buf);
                return false;
            }
            *slash = L'\0';
            wcsncpy(out_dir, buf, out_cap - 1u);
            out_dir[out_cap - 1u] = L'\0';
            free(buf);
            return true;
        }
        free(buf);
        if (cap == 32768u) break;
        cap *= 2u;
        if (cap > 32768u) cap = 32768u;
    }
    return false;
}

static void init_paths(bs_win32_app_t *app) {
    if (!resolve_module_dir(app->exe_dir_w, sizeof(app->exe_dir_w) / sizeof(app->exe_dir_w[0]))) {
        app->exe_dir_w[0] = L'.';
        app->exe_dir_w[1] = L'\0';
    }
    _snwprintf(app->games_dir_w, 32768, L"%s\\games", app->exe_dir_w);
    _snwprintf(app->decks_dir_w, 32768, L"%s\\decks", app->exe_dir_w);

    wchar_t appdata_w[MAX_PATH + 64] = {0};
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, SHGFP_TYPE_CURRENT, appdata_w)) &&
        appdata_w[0] != L'\0') {
        _snwprintf(app->ini_dir_w, 32768, L"%s\\BetterSolitaire", appdata_w);
    } else {
        _snwprintf(app->ini_dir_w, 32768, L"%s", app->exe_dir_w);
    }
    _snwprintf(app->ini_path_w, 32768, L"%s\\BetterSolitaire.ini", app->ini_dir_w);
    app->has_ini_path = true;
}

static void load_ini_if_present(bs_win32_app_t *app) {
    if (!app->has_ini_path || !app->ctrl) return;
    FILE *f = _wfopen(app->ini_path_w, L"rb");
    if (!f) return;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return;
    }
    long sz = ftell(f);
    if (sz <= 0 || sz > 4L * 1024L * 1024L || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return;
    }
    char *buf = (char *)malloc((size_t)sz);
    if (!buf) {
        fclose(f);
        return;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (n == (size_t)sz) {
        (void)bs_ctrl_parse_ini(app->ctrl, buf, n);
    }
    free(buf);
}

static void save_ini_atomic(bs_win32_app_t *app) {
    if (!app || !app->has_ini_path || !app->ctrl) return;
    size_t len = 0u;
    char *data = bs_ctrl_serialize_ini(app->ctrl, &len);
    if (!data) return;

    (void)CreateDirectoryW(app->ini_dir_w, NULL);

    wchar_t tmp_path[32768];
    _snwprintf(tmp_path, 32768, L"%s\\BetterSolitaire.ini.tmp.%lu.%lu",
               app->ini_dir_w, (unsigned long)GetCurrentProcessId(), (unsigned long)(++app->save_seq));
    tmp_path[32767] = L'\0';

    HANDLE h = CreateFileW(tmp_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        free(data);
        if (!app->save_error_shown && app->hwnd) {
            app->save_error_shown = true;
            app->modal_depth++;
            MessageBoxW(app->hwnd, L"Unable to create temporary settings file.", L"Save Warning", MB_OK | MB_ICONWARNING);
            app->modal_depth--;
        }
        return;
    }

    size_t written_total = 0u;
    bool write_ok = true;
    while (written_total < len) {
        DWORD chunk = (len - written_total > 65536u) ? 65536u : (DWORD)(len - written_total);
        DWORD wrote = 0u;
        if (!WriteFile(h, data + written_total, chunk, &wrote, NULL) || wrote == 0u) {
            write_ok = false;
            break;
        }
        written_total += (size_t)wrote;
    }
    if (write_ok && !FlushFileBuffers(h)) {
        write_ok = false;
    }
    if (!CloseHandle(h)) {
        write_ok = false;
    }
    free(data);

    if (!write_ok || !MoveFileExW(tmp_path, app->ini_path_w, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp_path);
        if (!app->save_error_shown && app->hwnd) {
            app->save_error_shown = true;
            app->modal_depth++;
            MessageBoxW(app->hwnd, L"Unable to save settings to BetterSolitaire.ini.", L"Save Warning", MB_OK | MB_ICONWARNING);
            app->modal_depth--;
        }
        return;
    }
    app->save_error_shown = false;
}

static void save_cb_bridge(void *ctx) {
    save_ini_atomic((bs_win32_app_t *)ctx);
}

/* --- Shared Authoritative Board Rect --- */

static RECT get_board_rect(const bs_win32_app_t *app) {
    RECT rc = {0, 0, 0, 0};
    if (!app || !app->hwnd) return rc;
    GetClientRect(app->hwnd, &rc);
    if (app->status_hwnd) {
        RECT sr = {0, 0, 0, 0};
        GetWindowRect(app->status_hwnd, &sr);
        int sh = sr.bottom - sr.top;
        if (sh > 0 && rc.bottom > sh) {
            rc.bottom -= sh;
        }
    }
    return rc;
}

static void sync_layout_to_board_rect(bs_win32_app_t *app) {
    RECT br = get_board_rect(app);
    double w = (double)(br.right - br.left);
    double h = (double)(br.bottom - br.top);
    if (w > 1.0 && h > 1.0 && app->ctrl) {
        bs_ctrl_set_view_size(app->ctrl, w, h, app->deck.card_aspect);
    }
}

/* --- Timer Reconciliation --- */

static void reconcile_autoplay_timer(bs_win32_app_t *app) {
    if (!app || !app->hwnd || !app->ctrl) return;
    uint64_t want = bs_ctrl_active_timer_id(app->ctrl);
    if (app->armed_timer_id != want) {
        if (app->armed_timer_id != 0u) {
            KillTimer(app->hwnd, (UINT_PTR)app->armed_timer_id);
        }
        app->armed_timer_id = want;
        if (want != 0u) {
            SetTimer(app->hwnd, (UINT_PTR)want, 60u, NULL);
        }
    }
}

/* --- Dynamic Menus & Status Bar --- */

static void rebuild_dynamic_menus(bs_win32_app_t *app) {
    if (!app || !app->ctrl) return;

    if (app->options_menu) {
        while (GetMenuItemCount(app->options_menu) > 0) {
            DeleteMenu(app->options_menu, 0, MF_BYPOSITION);
        }
        app->option_count = 0u;
        bs_option_t *opts = NULL;
        size_t count = 0u;
        bs_engine_t *eng = bs_ctrl_engine_mut(app->ctrl);
        if (eng && bs_engine_get_options(eng, &opts, &count) == BS_OK && count > 0u) {
            uint32_t prev_group = 0u;
            bs_option_type_t prev_type = opts[0].type;
            size_t radio_start_pos = 0u;
            bool in_radio_group = (opts[0].type == BS_OPTION_RADIO);

            for (size_t i = 0; i < count && i < 32u; ++i) {
                if (i > 0u && (opts[i].type != prev_type || opts[i].group_id != prev_group)) {
                    if (in_radio_group) {
                        int cur_pos = GetMenuItemCount(app->options_menu);
                        for (size_t r = radio_start_pos; r < (size_t)cur_pos; ++r) {
                            /* Check radio dot on selected item */
                            size_t opt_idx = i - ((size_t)cur_pos - r);
                            if (opts[opt_idx].set) {
                                CheckMenuRadioItem(app->options_menu, (UINT)radio_start_pos, (UINT)(cur_pos - 1),
                                                   (UINT)r, MF_BYPOSITION);
                                break;
                            }
                        }
                    }
                    AppendMenuW(app->options_menu, MF_SEPARATOR, 0, NULL);
                    radio_start_pos = (size_t)GetMenuItemCount(app->options_menu);
                    in_radio_group = (opts[i].type == BS_OPTION_RADIO);
                }

                wchar_t w_title[128] = {0};
                utf8_to_wide_s(opts[i].display_name ? opts[i].display_name : "Option", w_title, 128);
                UINT flags = MF_STRING;
                if (opts[i].type == BS_OPTION_CHECK && opts[i].set) {
                    flags |= MF_CHECKED;
                }
                UINT cmd_id = (UINT)(IDM_OPTION_BASE + app->option_count);
                app->option_bits[app->option_count++] = opts[i].bit;
                AppendMenuW(app->options_menu, flags, cmd_id, w_title);
                prev_group = opts[i].group_id;
                prev_type = opts[i].type;
            }
            if (in_radio_group) {
                int cur_pos = GetMenuItemCount(app->options_menu);
                for (size_t r = radio_start_pos; r < (size_t)cur_pos; ++r) {
                    size_t opt_idx = count - ((size_t)cur_pos - r);
                    if (opt_idx < count && opts[opt_idx].set) {
                        CheckMenuRadioItem(app->options_menu, (UINT)radio_start_pos, (UINT)(cur_pos - 1),
                                           (UINT)r, MF_BYPOSITION);
                        break;
                    }
                }
            }
            bs_options_free(opts, count);
        } else {
            if (opts) bs_options_free(opts, count);
            AppendMenuW(app->options_menu, MF_STRING | MF_GRAYED, 0, L"No Options for This Game");
        }
    }

    if (app->recents_menu) {
        while (GetMenuItemCount(app->recents_menu) > 0) {
            DeleteMenu(app->recents_menu, 0, MF_BYPOSITION);
        }
        size_t rc = bs_ctrl_recent_count(app->ctrl);
        if (rc == 0u) {
            app->recent_count = 0u;
            AppendMenuW(app->recents_menu, MF_STRING | MF_GRAYED, 0, L"No Recent Games");
        } else {
            size_t lim = rc < 8u ? rc : 8u;
            app->recent_count = lim;
            for (size_t i = 0; i < lim; ++i) {
                const char *gid = bs_ctrl_recent_at(app->ctrl, i);
                snprintf(app->recent_ids[i], sizeof(app->recent_ids[i]), "%s", gid ? gid : "");
                char disp[128] = {0};
                bs_catalog_format_display_name(app->recent_ids[i], disp, sizeof(disp));
                wchar_t w_disp[128] = {0};
                utf8_to_wide_s(disp, w_disp, 128);
                UINT flags = MF_STRING;
                if (strcmp(app->recent_ids[i], bs_ctrl_game_id(app->ctrl)) == 0) {
                    flags |= MF_CHECKED;
                }
                AppendMenuW(app->recents_menu, flags, (UINT)(IDM_RECENT_BASE + i), w_disp);
            }
        }
    }

    if (app->decks_menu) {
        const char *active = bs_ctrl_active_deck(app->ctrl);
        size_t dc = bs_ctrl_deck_count();
        for (size_t i = 0; i < dc; ++i) {
            const char *did = bs_ctrl_deck_id(i);
            if (did && strcmp(did, active) == 0) {
                CheckMenuRadioItem(app->decks_menu, IDM_DECK_BASE, (UINT)(IDM_DECK_BASE + dc - 1u),
                                   (UINT)(IDM_DECK_BASE + i), MF_BYCOMMAND);
                break;
            }
        }
    }

    if (app->themes_menu) {
        bs_felt_theme_t th = bs_ctrl_felt_theme(app->ctrl);
        int th_idx = (th >= BS_FELT_EMERALD && th <= BS_THEME_TEAL_95) ? (int)th : 0;
        CheckMenuRadioItem(app->themes_menu, IDM_THEME_BASE, IDM_THEME_BASE + 3,
                           (UINT)(IDM_THEME_BASE + th_idx), MF_BYCOMMAND);
    }

    if (app->hmenu) {
        bool fav = bs_ctrl_is_favorite(app->ctrl, bs_ctrl_game_id(app->ctrl));
        ModifyMenuW(app->hmenu, IDM_GAME_FAVORITE, MF_BYCOMMAND | MF_STRING, IDM_GAME_FAVORITE,
                    fav ? L"Remove from Favorites\tCtrl+Shift+F" : L"Add to Favorites\tCtrl+Shift+F");
        CheckMenuItem(app->hmenu, IDM_GAME_FAVORITE, MF_BYCOMMAND | (fav ? MF_CHECKED : MF_UNCHECKED));
    }
}

static void update_menu_enabled_states(const bs_win32_app_t *app) {
    if (!app || !app->hmenu || !app->ctrl) return;
    EnableMenuItem(app->hmenu, IDM_GAME_DEAL, MF_BYCOMMAND | (bs_ctrl_can_deal(app->ctrl) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(app->hmenu, IDM_GAME_UNDO, MF_BYCOMMAND | (bs_ctrl_can_undo(app->ctrl) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(app->hmenu, IDM_GAME_REDO, MF_BYCOMMAND | (bs_ctrl_can_redo(app->ctrl) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(app->hmenu, IDM_GAME_HINT, MF_BYCOMMAND | (bs_ctrl_can_hint(app->ctrl) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(app->hmenu, IDM_GAME_RESTART, MF_BYCOMMAND | (bs_ctrl_can_restart(app->ctrl) ? MF_ENABLED : MF_GRAYED));
}

static void update_statusbar_parts(const bs_win32_app_t *app) {
    if (!app || !app->hwnd || !app->status_hwnd) return;
    RECT cr;
    GetClientRect(app->hwnd, &cr);
    int w = cr.right - cr.left;
    int parts[4];
    parts[3] = w;
    parts[2] = (w > 130) ? (w - 130) : w;
    parts[1] = (w > 220) ? (w - 220) : w;
    parts[0] = (w > 360) ? (w - 360) : (w / 2);
    SendMessageW(app->status_hwnd, SB_SETPARTS, 4, (LPARAM)parts);
}

static void update_hud(const bs_win32_app_t *app) {
    if (!app || !app->ctrl || !app->hwnd) return;
    const bs_engine_t *eng = bs_ctrl_engine(app->ctrl);

    char disp[128] = {0};
    bs_catalog_format_display_name(bs_ctrl_game_id(app->ctrl), disp, sizeof(disp));
    wchar_t w_disp[128], w_title[192];
    utf8_to_wide_s(disp, w_disp, 128);
    _snwprintf(w_title, 192, L"BetterSolitaire \x2014 %s", w_disp);
    SetWindowTextW(app->hwnd, w_title);

    if (app->status_hwnd) {
        const char *sb = bs_ctrl_status_text(app->ctrl);
        wchar_t w_sb[512] = {0};
        utf8_to_wide_s(sb, w_sb, 512);
        SendMessageW(app->status_hwnd, SB_SETTEXTW, 0, (LPARAM)w_sb);

        bool score_hidden = eng && ((bs_engine_get_features(eng) & BS_FEATURE_SCORE_HIDDEN) != 0u);
        if (score_hidden) {
            SendMessageW(app->status_hwnd, SB_SETTEXTW, 1, (LPARAM)L"");
        } else {
            const char *sc = eng ? bs_engine_get_score(eng) : "";
            wchar_t w_sc[64], w_lbl[96];
            utf8_to_wide_s((sc && sc[0]) ? sc : "0", w_sc, 64);
            _snwprintf(w_lbl, 96, L"Score: %s", w_sc);
            SendMessageW(app->status_hwnd, SB_SETTEXTW, 1, (LPARAM)w_lbl);
        }

        char tbuf[24] = {0};
        bs_ctrl_format_seconds(bs_ctrl_elapsed_seconds(app->ctrl), tbuf, sizeof(tbuf));
        wchar_t w_tm[32];
        utf8_to_wide_s(tbuf, w_tm, 32);
        SendMessageW(app->status_hwnd, SB_SETTEXTW, 2, (LPARAM)w_tm);

        wchar_t w_seed[64];
        _snwprintf(w_seed, 64, L"Seed #%llu", (unsigned long long)bs_ctrl_seed(app->ctrl));
        SendMessageW(app->status_hwnd, SB_SETTEXTW, 3, (LPARAM)w_seed);
    }

    update_menu_enabled_states(app);
}

static void refresh_all_and_maybe_prompt(bs_win32_app_t *app) {
    if (!app || !app->ctrl) return;
    sync_layout_to_board_rect(app);
    reconcile_autoplay_timer(app);
    update_hud(app);
    InvalidateRect(app->hwnd, NULL, FALSE);

    const bs_engine_t *eng = bs_ctrl_engine(app->ctrl);
    bs_game_state_t st = eng ? bs_engine_get_state(eng) : BS_STATE_UNINITIALISED;
    uint64_t gen = bs_ctrl_deal_gen(app->ctrl);

    if (st == BS_STATE_WON || st == BS_STATE_OVER) {
        if (app->modal_depth > 0) {
            return;
        }
        if (app->last_prompted_deal_gen != gen || app->last_prompted_state != st) {
            app->last_prompted_deal_gen = gen;
            app->last_prompted_state = st;
            if (st == BS_STATE_WON) {
                save_ini_atomic(app);
            }
            app->modal_depth++;
            bs_win32_outcome_action_t act = bs_win32_dialog_outcome(app->hwnd, app->hinst, app->ctrl, st == BS_STATE_WON);
            app->modal_depth--;
            if (act == BS_OUTCOME_NEW_DEAL) {
                bs_ctrl_new_deal(app->ctrl, 0u);
                save_ini_atomic(app);
                refresh_all_and_maybe_prompt(app);
            } else if (act == BS_OUTCOME_RESTART) {
                bs_ctrl_restart_deal(app->ctrl);
                refresh_all_and_maybe_prompt(app);
            } else if (act == BS_OUTCOME_UNDO) {
                bs_ctrl_undo(app->ctrl);
                refresh_all_and_maybe_prompt(app);
            }
        }
    } else {
        app->last_prompted_state = st;
    }
}

/* --- GDI+ Double-Buffered Board Painting --- */

static void add_rr_path(GpPath *path, REAL x, REAL y, REAL w, REAL h, REAL r) {
    REAL d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    GdipAddPathArc(path, x, y, d, d, 180.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y, d, d, 270.0f, 90.0f);
    GdipAddPathArc(path, x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    GdipAddPathArc(path, x, y + h - d, d, d, 90.0f, 90.0f);
    GdipClosePathFigure(path);
}

static void draw_felt_background(GpGraphics *g, int w, int h, bs_felt_theme_t theme) {
    ARGB top_c = 0xFF125C36u;
    ARGB bot_c = 0xFF0A381Fu;
    switch (theme) {
        case BS_FELT_DEEP_NAVY:
            top_c = 0xFF14294Du;
            bot_c = 0xFF0A172Eu;
            break;
        case BS_FELT_WARM_SLATE:
            top_c = 0xFF2E3338u;
            bot_c = 0xFF1A1C21u;
            break;
        case BS_THEME_TEAL_95:
            top_c = 0xFF008080u;
            bot_c = 0xFF006666u;
            break;
        case BS_FELT_EMERALD:
        default:
            break;
    }
    GpPoint p1 = {0, 0};
    GpPoint p2 = {0, h > 1 ? h : 1};
    GpLineGradient *grad = NULL;
    if (GdipCreateLineBrushI(&p1, &p2, top_c, bot_c, WrapModeTileFlipXY, &grad) == Ok && grad) {
        GdipFillRectangleI(g, (GpBrush *)grad, 0, 0, w, h);
        GdipDeleteBrush((GpBrush *)grad);
    } else {
        GpSolidFill *sol = NULL;
        if (GdipCreateSolidFill(top_c, &sol) == Ok && sol) {
            GdipFillRectangleI(g, (GpBrush *)sol, 0, 0, w, h);
            GdipDeleteBrush((GpBrush *)sol);
        }
    }
}

static void draw_empty_slot(GpGraphics *g, HDC hdc, const bs_layout_slot_t *ls) {
    int x = (int)llround(ls->slot_rect.x);
    int y = (int)llround(ls->slot_rect.y);
    int w = (int)llround(ls->slot_rect.w);
    int h = (int)llround(ls->slot_rect.h);
    if (w <= 0 || h <= 0) return;

    REAL rad = (REAL)w * 0.055f;
    if (rad < 3.0f) rad = 3.0f;
    if (rad > 9.0f) rad = 9.0f;

    GpPath *path = NULL;
    if (GdipCreatePath(FillModeAlternate, &path) == Ok && path) {
        add_rr_path(path, (REAL)x, (REAL)y, (REAL)w, (REAL)h, rad);
        GpSolidFill *fill = NULL;
        if (GdipCreateSolidFill(0x24000000u, &fill) == Ok && fill) {
            GdipFillPath(g, (GpBrush *)fill, path);
            GdipDeleteBrush((GpBrush *)fill);
        }
        GpPen *pen = NULL;
        if (GdipCreatePen1(0x3DFFFFFFu, 1.25f, UnitPixel, &pen) == Ok && pen) {
            GdipDrawPath(g, pen, path);
            GdipDeletePen(pen);
        }
        GdipDeletePath(path);
    }

    if ((ls->type == BS_SLOT_FOUNDATION || ls->type == BS_SLOT_STOCK) && hdc) {
        const wchar_t *glyph = (ls->type == BS_SLOT_FOUNDATION) ? L"A" : L"\x21BB";
        int fsz = (w / 4 > 14) ? (w / 4) : 14;
        HFONT f = CreateFontW(-fsz, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                              CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        HGDIOBJ old_f = f ? SelectObject(hdc, f) : NULL;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(190, 210, 195));
        RECT tr = {x, y, x + w, y + h};
        DrawTextW(hdc, glyph, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (old_f) SelectObject(hdc, old_f);
        if (f) DeleteObject(f);
    }
}

static void draw_highlight_rect(GpGraphics *g, bs_rect_t r, ARGB stroke_col, ARGB fill_col, REAL width, REAL expand) {
    REAL x = (REAL)(r.x - expand);
    REAL y = (REAL)(r.y - expand);
    REAL w = (REAL)(r.w + 2.0 * expand);
    REAL h = (REAL)(r.h + 2.0 * expand);
    if (w <= 0.0f || h <= 0.0f) return;
    REAL rad = w * 0.065f;
    if (rad < 4.0f) rad = 4.0f;
    if (rad > 12.0f) rad = 12.0f;

    GpPath *p = NULL;
    if (GdipCreatePath(FillModeAlternate, &p) == Ok && p) {
        add_rr_path(p, x, y, w, h, rad);
        if ((fill_col >> 24) != 0u) {
            GpSolidFill *fb = NULL;
            if (GdipCreateSolidFill(fill_col, &fb) == Ok && fb) {
                GdipFillPath(g, (GpBrush *)fb, p);
                GdipDeleteBrush((GpBrush *)fb);
            }
        }
        GpPen *pen = NULL;
        if (GdipCreatePen1(stroke_col, width, UnitPixel, &pen) == Ok && pen) {
            GdipDrawPath(g, pen, p);
            GdipDeletePen(pen);
        }
        GdipDeletePath(p);
    }
}

static void paint_board(bs_win32_app_t *app, HDC hdc, RECT br) {
    int bw = br.right - br.left;
    int bh = br.bottom - br.top;
    if (bw <= 0 || bh <= 0 || !app->ctrl) return;

    HDC mem_dc = CreateCompatibleDC(hdc);
    HBITMAP mem_bmp = CreateCompatibleBitmap(hdc, bw, bh);
    if (!mem_dc || !mem_bmp) {
        if (mem_bmp) DeleteObject(mem_bmp);
        if (mem_dc) DeleteDC(mem_dc);
        return;
    }
    HGDIOBJ old_bmp = SelectObject(mem_dc, mem_bmp);

    GpGraphics *g = NULL;
    if (GdipCreateFromHDC(mem_dc, &g) == Ok && g) {
        GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
        GdipSetInterpolationMode(g, InterpolationModeHighQualityBicubic);

        draw_felt_background(g, bw, bh, bs_ctrl_felt_theme(app->ctrl));

        const bs_board_layout_t *lay = bs_ctrl_layout(app->ctrl);
        for (size_t i = 0; i < lay->slot_count; ++i) {
            const bs_layout_slot_t *ls = &lay->slots[i];
            if (!ls->visible) continue;
            draw_empty_slot(g, mem_dc, ls);
        }

        bool dragging = bs_ctrl_is_dragging(app->ctrl);
        int drop_hl = bs_ctrl_highlighted_drop_slot_id(app->ctrl);

        for (size_t i = 0; i < lay->slot_count; ++i) {
            const bs_layout_slot_t *ls = &lay->slots[i];
            if (!ls->visible) continue;
            for (size_t k = 0; k < ls->visible_count; ++k) {
                const bs_layout_card_t *lc = &ls->cards[k];
                bs_win32_draw_card(g, mem_dc, &app->deck, lc->card,
                                   (int)llround(lc->rect.x),
                                   (int)llround(lc->rect.y),
                                   (int)llround(lc->rect.w),
                                   (int)llround(lc->rect.h),
                                   false);
            }
            if (dragging && ls->slot_id == drop_hl) {
                bs_rect_t hr = (ls->visible_count > 0u)
                    ? ls->cards[ls->visible_count - 1u].rect
                    : ls->slot_rect;
                draw_highlight_rect(g, hr, 0xEBD940FFu, 0x00000000u, 3.0f, 2.0f);
            }
        }

        if (dragging) {
            size_t dcount = 0u;
            const bs_card_t *dcards = bs_ctrl_drag_cards(app->ctrl, &dcount);
            bs_rect_t lead = bs_ctrl_drag_lead_rect(app->ctrl);
            double sx = bs_ctrl_drag_step_x(app->ctrl);
            double sy = bs_ctrl_drag_step_y(app->ctrl);
            for (size_t k = 0; k < dcount; ++k) {
                int cx = (int)llround(lead.x + (double)k * sx);
                int cy = (int)llround(lead.y + (double)k * sy);
                bs_win32_draw_card(g, mem_dc, &app->deck, dcards[k],
                                   cx, cy, (int)llround(lead.w), (int)llround(lead.h), true);
            }
        }

        if (bs_ctrl_has_pickup(app->ctrl)) {
            int psid = bs_ctrl_pickup_slot_id(app->ctrl);
            int pcidx = bs_ctrl_pickup_card_index(app->ctrl);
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
                    draw_highlight_rect(g, pr, 0xF5FFD933u, 0x24FFD933u, 3.0f, 2.5f);
                }
            }
        }

        if (bs_ctrl_has_focus(app->ctrl)) {
            int fsid = bs_ctrl_focused_slot_id(app->ctrl);
            int fcidx = bs_ctrl_focused_card_index(app->ctrl);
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
                draw_highlight_rect(g, fr, 0x8C000000u, 0x00000000u, 4.5f, 3.0f);
                draw_highlight_rect(g, fr, 0xFA4CEBFFu, 0x00000000u, 2.5f, 3.0f);
            }
        }

        GdipDeleteGraphics(g);
    }

    BitBlt(hdc, br.left, br.top, bw, bh, mem_dc, 0, 0, SRCCOPY);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(mem_bmp);
    DeleteDC(mem_dc);
}

/* --- Menu Construction --- */

static HMENU build_main_menu(bs_win32_app_t *app) {
    HMENU menubar = CreateMenu();

    HMENU game_menu = CreatePopupMenu();
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_NEW, L"&New Deal\tCtrl+N");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_RESTART, L"&Restart Deal\tCtrl+R");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_SEEDED, L"New &Seeded Deal...\tCtrl+Shift+N");
    AppendMenuW(game_menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_SELECT, L"Select &Game...\tCtrl+G");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_FAVORITE, L"Add to &Favorites\tCtrl+Shift+F");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_STATS, L"S&tatistics...\tCtrl+I");

    HMENU quick_menu = CreatePopupMenu();
    AppendMenuW(quick_menu, MF_STRING, IDM_QUICK_KLONDIKE, L"Klondike");
    AppendMenuW(quick_menu, MF_STRING, IDM_QUICK_FREECELL, L"FreeCell");
    AppendMenuW(quick_menu, MF_STRING, IDM_QUICK_SPIDER, L"Spider");
    AppendMenuW(game_menu, MF_POPUP, (UINT_PTR)quick_menu, L"&Quick Switch");

    app->recents_menu = CreatePopupMenu();
    AppendMenuW(game_menu, MF_POPUP, (UINT_PTR)app->recents_menu, L"Recent &Games");

    AppendMenuW(game_menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_DEAL, L"&Deal\tCtrl+D");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_UNDO, L"&Undo\tCtrl+Z");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_REDO, L"Re&do\tCtrl+Y");
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_HINT, L"&Hint\tCtrl+H");
    AppendMenuW(game_menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(game_menu, MF_STRING, IDM_GAME_EXIT, L"E&xit");
    AppendMenuW(menubar, MF_POPUP, (UINT_PTR)game_menu, L"&Game");

    app->options_menu = CreatePopupMenu();
    AppendMenuW(menubar, MF_POPUP, (UINT_PTR)app->options_menu, L"&Options");

    HMENU view_menu = CreatePopupMenu();
    app->decks_menu = CreatePopupMenu();
    size_t dc = bs_ctrl_deck_count();
    for (size_t i = 0; i < dc; ++i) {
        const char *did = bs_ctrl_deck_id(i);
        const char *dname = bs_ctrl_deck_display_name(did);
        wchar_t w_name[64];
        utf8_to_wide_s(dname, w_name, 64);
        AppendMenuW(app->decks_menu, MF_STRING, (UINT)(IDM_DECK_BASE + i), w_name);
    }
    AppendMenuW(view_menu, MF_POPUP, (UINT_PTR)app->decks_menu, L"&Card Deck");

    app->themes_menu = CreatePopupMenu();
    AppendMenuW(app->themes_menu, MF_STRING, IDM_THEME_BASE + 0, L"Emerald Felt");
    AppendMenuW(app->themes_menu, MF_STRING, IDM_THEME_BASE + 1, L"Deep Navy");
    AppendMenuW(app->themes_menu, MF_STRING, IDM_THEME_BASE + 2, L"Warm Slate");
    AppendMenuW(app->themes_menu, MF_STRING, IDM_THEME_BASE + 3, L"95 Desktop Teal");
    AppendMenuW(view_menu, MF_POPUP, (UINT_PTR)app->themes_menu, L"&Table Felt");
    AppendMenuW(menubar, MF_POPUP, (UINT_PTR)view_menu, L"&View");

    HMENU help_menu = CreatePopupMenu();
    AppendMenuW(help_menu, MF_STRING, IDM_HELP_ABOUT, L"&About BetterSolitaire...");
    AppendMenuW(menubar, MF_POPUP, (UINT_PTR)help_menu, L"&Help");

    app->hmenu = menubar;
    return menubar;
}

static HACCEL build_accelerators(void) {
    ACCEL acc[] = {
        {FVIRTKEY | FCONTROL, 'N', IDM_GAME_NEW},
        {FVIRTKEY | FCONTROL, 'R', IDM_GAME_RESTART},
        {FVIRTKEY | FCONTROL | FSHIFT, 'N', IDM_GAME_SEEDED},
        {FVIRTKEY | FCONTROL, 'G', IDM_GAME_SELECT},
        {FVIRTKEY | FCONTROL | FSHIFT, 'F', IDM_GAME_FAVORITE},
        {FVIRTKEY | FCONTROL, 'I', IDM_GAME_STATS},
        {FVIRTKEY | FCONTROL, 'D', IDM_GAME_DEAL},
        {FVIRTKEY | FCONTROL, 'Z', IDM_GAME_UNDO},
        {FVIRTKEY | FCONTROL, 'Y', IDM_GAME_REDO},
        {FVIRTKEY | FCONTROL | FSHIFT, 'Z', IDM_GAME_REDO},
        {FVIRTKEY | FCONTROL, 'H', IDM_GAME_HINT},
    };
    return CreateAcceleratorTableW(acc, (int)(sizeof(acc) / sizeof(acc[0])));
}

/* --- Command Handling --- */

static void switch_to_game(bs_win32_app_t *app, const char *game_id, uint64_t seed) {
    if (!app->ctrl || !game_id) return;
    if (bs_ctrl_load_game(app->ctrl, game_id, seed)) {
        app->last_prompted_deal_gen = 0u;
        app->last_prompted_state = BS_STATE_BEGIN;
        rebuild_dynamic_menus(app);
        save_ini_atomic(app);
        refresh_all_and_maybe_prompt(app);
    } else {
        char disp[128] = {0};
        bs_catalog_format_display_name(game_id, disp, sizeof(disp));
        const bs_engine_t *eng = bs_ctrl_engine(app->ctrl);
        const char *eng_err = eng ? bs_engine_get_last_error(eng) : NULL;
        wchar_t w_disp[128] = {0}, w_err[256] = {0}, w_msg[512] = {0};
        utf8_to_wide_s(disp[0] ? disp : game_id, w_disp, 128);
        if (eng_err && eng_err[0] != '\0') {
            utf8_to_wide_s(eng_err, w_err, 256);
            _snwprintf(w_msg, 512,
                       L"Failed to load \"%s\".\r\n\r\n%s",
                       w_disp, w_err);
        } else {
            _snwprintf(w_msg, 512,
                       L"Failed to load \"%s\". Please verify the games directory next to BetterSolitaire.exe.",
                       w_disp);
        }
        w_msg[511] = L'\0';
        app->modal_depth++;
        MessageBoxW(app->hwnd, w_msg, L"Load Game Error", MB_OK | MB_ICONERROR);
        app->modal_depth--;
        rebuild_dynamic_menus(app);
        refresh_all_and_maybe_prompt(app);
    }
}

static void handle_command(bs_win32_app_t *app, UINT cmd_id) {
    if (!app || !app->ctrl) return;

    if (cmd_id == IDM_GAME_NEW) {
        bs_ctrl_new_deal(app->ctrl, 0u);
        save_ini_atomic(app);
        refresh_all_and_maybe_prompt(app);
        return;
    }
    if (cmd_id == IDM_GAME_RESTART) {
        bs_ctrl_restart_deal(app->ctrl);
        refresh_all_and_maybe_prompt(app);
        return;
    }
    if (cmd_id == IDM_GAME_SEEDED) {
        uint64_t seed = 0u;
        app->modal_depth++;
        bool accepted = bs_win32_dialog_seeded_deal(app->hwnd, app->hinst, bs_ctrl_seed(app->ctrl), &seed);
        app->modal_depth--;
        if (accepted) {
            bs_ctrl_new_deal(app->ctrl, seed);
            save_ini_atomic(app);
            refresh_all_and_maybe_prompt(app);
        } else if (app->modal_depth == 0) {
            refresh_all_and_maybe_prompt(app);
        }
        return;
    }
    if (cmd_id == IDM_GAME_SELECT) {
        char gid[64] = {0};
        app->modal_depth++;
        bool accepted = bs_win32_dialog_select_game(app->hwnd, app->hinst, app->ctrl, save_cb_bridge, app, gid, sizeof(gid));
        app->modal_depth--;
        if (accepted) {
            switch_to_game(app, gid, 0u);
        } else {
            rebuild_dynamic_menus(app);
            if (app->modal_depth == 0) {
                refresh_all_and_maybe_prompt(app);
            }
        }
        return;
    }
    if (cmd_id == IDM_GAME_FAVORITE) {
        bs_ctrl_toggle_favorite(app->ctrl, bs_ctrl_game_id(app->ctrl));
        rebuild_dynamic_menus(app);
        save_ini_atomic(app);
        return;
    }
    if (cmd_id == IDM_GAME_STATS) {
        app->modal_depth++;
        bs_win32_dialog_statistics(app->hwnd, app->hinst, app->ctrl, save_cb_bridge, app);
        app->modal_depth--;
        if (app->modal_depth == 0) {
            refresh_all_and_maybe_prompt(app);
        }
        return;
    }
    if (cmd_id == IDM_QUICK_KLONDIKE) { switch_to_game(app, "klondike", 0u); return; }
    if (cmd_id == IDM_QUICK_FREECELL) { switch_to_game(app, "freecell", 0u); return; }
    if (cmd_id == IDM_QUICK_SPIDER)   { switch_to_game(app, "spider", 0u); return; }

    if (cmd_id == IDM_GAME_DEAL) {
        bs_ctrl_deal(app->ctrl);
        refresh_all_and_maybe_prompt(app);
        return;
    }
    if (cmd_id == IDM_GAME_UNDO) {
        bs_ctrl_undo(app->ctrl);
        refresh_all_and_maybe_prompt(app);
        return;
    }
    if (cmd_id == IDM_GAME_REDO) {
        bs_ctrl_redo(app->ctrl);
        refresh_all_and_maybe_prompt(app);
        return;
    }
    if (cmd_id == IDM_GAME_HINT) {
        bs_ctrl_hint(app->ctrl);
        refresh_all_and_maybe_prompt(app);
        return;
    }
    if (cmd_id == IDM_GAME_EXIT) {
        PostMessageW(app->hwnd, WM_CLOSE, 0, 0);
        return;
    }
    if (cmd_id == IDM_HELP_ABOUT) {
        app->modal_depth++;
        bs_win32_dialog_about(app->hwnd);
        app->modal_depth--;
        if (app->modal_depth == 0) {
            refresh_all_and_maybe_prompt(app);
        }
        return;
    }

    if (cmd_id >= IDM_RECENT_BASE && cmd_id < IDM_RECENT_BASE + 12u) {
        size_t idx = (size_t)(cmd_id - IDM_RECENT_BASE);
        if (idx < app->recent_count && app->recent_ids[idx][0] != '\0') {
            switch_to_game(app, app->recent_ids[idx], 0u);
        }
        return;
    }

    if (cmd_id >= IDM_OPTION_BASE && cmd_id < IDM_OPTION_BASE + 32u) {
        size_t idx = (size_t)(cmd_id - IDM_OPTION_BASE);
        if (idx < app->option_count) {
            uint32_t bit = app->option_bits[idx];
            if (bs_ctrl_option_is_noop_radio(app->ctrl, bit)) {
                return;
            }
            if (bs_ctrl_option_needs_confirm(app->ctrl, bit)) {
                app->modal_depth++;
                int res = MessageBoxW(app->hwnd,
                                      L"Changing game options starts a new deal. Continue?",
                                      L"Change Game Option",
                                      MB_YESNO | MB_ICONQUESTION);
                app->modal_depth--;
                if (res != IDYES) {
                    if (app->modal_depth == 0) {
                        refresh_all_and_maybe_prompt(app);
                    }
                    return;
                }
            }
            if (bs_ctrl_toggle_option_bit(app->ctrl, bit, 0u)) {
                rebuild_dynamic_menus(app);
                save_ini_atomic(app);
                refresh_all_and_maybe_prompt(app);
            } else if (app->modal_depth == 0) {
                refresh_all_and_maybe_prompt(app);
            }
        }
        return;
    }

    if (cmd_id >= IDM_DECK_BASE && cmd_id < IDM_DECK_BASE + 16u) {
        size_t idx = (size_t)(cmd_id - IDM_DECK_BASE);
        const char *did = bs_ctrl_deck_id(idx);
        if (did && bs_win32_deck_load(&app->deck, app->decks_dir_w, did)) {
            bs_ctrl_set_active_deck(app->ctrl, did);
            rebuild_dynamic_menus(app);
            save_ini_atomic(app);
            refresh_all_and_maybe_prompt(app);
        }
        return;
    }

    if (cmd_id >= IDM_THEME_BASE && cmd_id <= IDM_THEME_BASE + 3u) {
        bs_felt_theme_t th = (bs_felt_theme_t)(cmd_id - IDM_THEME_BASE);
        bs_ctrl_set_felt_theme(app->ctrl, th);
        rebuild_dynamic_menus(app);
        save_ini_atomic(app);
        InvalidateRect(app->hwnd, NULL, FALSE);
        return;
    }
}

/* --- Main Window Procedure --- */

static LRESULT CALLBACK main_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    bs_win32_app_t *app = &g_app;
    switch (msg) {
        case WM_CREATE: {
            app->hwnd = hwnd;
            app->status_hwnd = CreateWindowExW(
                0, STATUSCLASSNAMEW, NULL,
                WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)IDC_STATUSBAR, app->hinst, NULL);
            update_statusbar_parts(app);
            SetTimer(hwnd, CLOCK_TIMER_ID, 500u, NULL);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lParam;
            RECT mr = {0, 0, 800, 560};
            DWORD style = (DWORD)GetWindowLongPtrW(hwnd, GWL_STYLE);
            DWORD ex = (DWORD)GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            if (style == 0u) style = WS_OVERLAPPEDWINDOW;
            AdjustWindowRectEx(&mr, style, TRUE, ex);
            mmi->ptMinTrackSize.x = mr.right - mr.left;
            mmi->ptMinTrackSize.y = mr.bottom - mr.top;
            return 0;
        }
        case WM_SIZE: {
            if (app->status_hwnd) {
                SendMessageW(app->status_hwnd, WM_SIZE, 0, 0);
                update_statusbar_parts(app);
            }
            sync_layout_to_board_rect(app);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT br = get_board_rect(app);
            paint_board(app, hdc, br);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_INITMENUPOPUP:
            update_menu_enabled_states(app);
            return 0;
        case WM_COMMAND:
            handle_command(app, LOWORD(wParam));
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            SetFocus(hwnd);
            RECT br = get_board_rect(app);
            double bx = (double)(GET_X_LPARAM(lParam) - br.left);
            double by = (double)(GET_Y_LPARAM(lParam) - br.top);
            int clicks = (msg == WM_LBUTTONDBLCLK) ? 2 : 1;
            bs_ctrl_on_mouse_down(app->ctrl, bx, by, clicks);
            if (bs_ctrl_wants_capture(app->ctrl)) {
                SetCapture(hwnd);
            }
            refresh_all_and_maybe_prompt(app);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (bs_ctrl_wants_capture(app->ctrl)) {
                RECT br = get_board_rect(app);
                double bx = (double)(GET_X_LPARAM(lParam) - br.left);
                double by = (double)(GET_Y_LPARAM(lParam) - br.top);
                bs_ctrl_on_mouse_move(app->ctrl, bx, by);
                reconcile_autoplay_timer(app);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            RECT br = get_board_rect(app);
            double bx = (double)(GET_X_LPARAM(lParam) - br.left);
            double by = (double)(GET_Y_LPARAM(lParam) - br.top);
            bs_ctrl_on_mouse_up(app->ctrl, bx, by);
            if (GetCapture() == hwnd) {
                app->releasing_capture = true;
                ReleaseCapture();
                app->releasing_capture = false;
            }
            refresh_all_and_maybe_prompt(app);
            return 0;
        }
        case WM_CAPTURECHANGED: {
            if (!app->releasing_capture && (HWND)lParam != hwnd && app->ctrl) {
                bs_ctrl_on_capture_lost(app->ctrl);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            uint32_t mods = shift ? BS_MOD_SHIFT : 0u;
            bool handled = false;
            switch (wParam) {
                case VK_LEFT:   handled = bs_ctrl_on_key(app->ctrl, BS_KEY_LEFT, mods); break;
                case VK_RIGHT:  handled = bs_ctrl_on_key(app->ctrl, BS_KEY_RIGHT, mods); break;
                case VK_UP:     handled = bs_ctrl_on_key(app->ctrl, BS_KEY_UP, mods); break;
                case VK_DOWN:   handled = bs_ctrl_on_key(app->ctrl, BS_KEY_DOWN, mods); break;
                case VK_RETURN: handled = bs_ctrl_on_key(app->ctrl, BS_KEY_RETURN, mods); break;
                case VK_SPACE:  handled = bs_ctrl_on_key(app->ctrl, BS_KEY_SPACE, mods); break;
                case VK_ESCAPE: handled = bs_ctrl_on_key(app->ctrl, BS_KEY_ESCAPE, mods); break;
                default: break;
            }
            if (handled) {
                refresh_all_and_maybe_prompt(app);
                return 0;
            }
            break;
        }
        case WM_TIMER: {
            if (wParam == (WPARAM)CLOCK_TIMER_ID) {
                if (app->status_hwnd && app->ctrl) {
                    char tbuf[24] = {0};
                    bs_ctrl_format_seconds(bs_ctrl_elapsed_seconds(app->ctrl), tbuf, sizeof(tbuf));
                    wchar_t w_tm[32];
                    utf8_to_wide_s(tbuf, w_tm, 32);
                    SendMessageW(app->status_hwnd, SB_SETTEXTW, 2, (LPARAM)w_tm);
                }
                return 0;
            }
            KillTimer(hwnd, (UINT_PTR)wParam);
            uint64_t tid = (uint64_t)wParam;
            if (tid == 0u || tid != app->armed_timer_id) {
                return 0;
            }
            app->armed_timer_id = 0u;
            if (bs_ctrl_on_timer(app->ctrl, tid)) {
                refresh_all_and_maybe_prompt(app);
            }
            return 0;
        }
        case WM_CLOSE:
            if (app->armed_timer_id != 0u) {
                KillTimer(hwnd, (UINT_PTR)app->armed_timer_id);
                app->armed_timer_id = 0u;
            }
            KillTimer(hwnd, CLOCK_TIMER_ID);
            if (app->ctrl) {
                bs_ctrl_abandon_active_deal(app->ctrl);
                save_ini_atomic(app);
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nShow) {
    (void)hPrev;
    (void)lpCmd;

    memset(&g_app, 0, sizeof(g_app));
    g_app.hinst = hInst;
    QueryPerformanceFrequency(&g_app.qpc_freq);

    SetProcessDPIAware();

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&icc);

    GdiplusStartupInput gpsi;
    gpsi.GdiplusVersion = 1;
    gpsi.DebugEventCallback = NULL;
    gpsi.SuppressBackgroundThread = FALSE;
    gpsi.SuppressExternalCodecs = FALSE;
    ULONG_PTR gdip_token = 0u;
    if (GdiplusStartup(&gdip_token, &gpsi, NULL) != Ok) {
        MessageBoxW(NULL, L"Failed to initialize GDI+.", L"BetterSolitaire Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    init_paths(&g_app);
    bs_win32_deck_init(&g_app.deck);

    char *games_dir_utf8 = wide_to_utf8_alloc(g_app.games_dir_w);
    char err_buf[512] = {0};
    g_app.ctrl = games_dir_utf8 ? bs_ctrl_create(games_dir_utf8, err_buf, sizeof(err_buf)) : NULL;
    free(games_dir_utf8);

    if (!g_app.ctrl) {
        wchar_t w_err[512] = {0};
        utf8_to_wide_s(err_buf[0] ? err_buf : "Failed to initialize game engine.", w_err, 512);
        MessageBoxW(NULL, w_err, L"BetterSolitaire Startup Error", MB_OK | MB_ICONERROR);
        GdiplusShutdown(gdip_token);
        return 1;
    }

    bs_ctrl_set_clock_fn(g_app.ctrl, win32_qpc_clock, &g_app);
    load_ini_if_present(&g_app);

    const char *want_deck = bs_ctrl_active_deck(g_app.ctrl);
    if (!bs_win32_deck_load(&g_app.deck, g_app.decks_dir_w, want_deck)) {
        if (bs_win32_deck_load(&g_app.deck, g_app.decks_dir_w, "anglo_poker")) {
            bs_ctrl_set_active_deck(g_app.ctrl, "anglo_poker");
        }
    }

    wchar_t ico_path[32768];
    _snwprintf(ico_path, 32768, L"%s\\BetterSolitaire.ico", g_app.exe_dir_w);
    ico_path[32767] = L'\0';
    g_app.icon_big = (HICON)LoadImageW(NULL, ico_path, IMAGE_ICON,
                                       GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE);
    g_app.icon_small = (HICON)LoadImageW(NULL, ico_path, IMAGE_ICON,
                                         GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE);

    const wchar_t *cls_name = L"BetterSolitaireMainWindow";
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = main_wnd_proc;
    wc.hInstance = hInst;
    wc.hIcon = g_app.icon_big ? g_app.icon_big : LoadIconW(NULL, IDI_APPLICATION);
    wc.hIconSm = g_app.icon_small ? g_app.icon_small : LoadIconW(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = cls_name;
    if (!RegisterClassExW(&wc)) {
        bs_ctrl_destroy(g_app.ctrl);
        bs_win32_deck_free(&g_app.deck);
        GdiplusShutdown(gdip_token);
        return 1;
    }

    HMENU menubar = build_main_menu(&g_app);
    HWND hwnd = CreateWindowExW(
        0, cls_name, L"BetterSolitaire",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1180, 780,
        NULL, menubar, hInst, NULL);
    if (!hwnd) {
        DestroyMenu(menubar);
        bs_ctrl_destroy(g_app.ctrl);
        bs_win32_deck_free(&g_app.deck);
        GdiplusShutdown(gdip_token);
        return 1;
    }

    if (g_app.icon_big) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)g_app.icon_big);
    if (g_app.icon_small) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)g_app.icon_small);

    const char *start_game = bs_ctrl_last_game_id(g_app.ctrl);
    if (!start_game || start_game[0] == '\0' || !bs_catalog_contains(start_game)) {
        start_game = "klondike";
    }
    bool loaded = bs_ctrl_load_game(g_app.ctrl, start_game, 0u);
    if (!loaded && strcmp(start_game, "klondike") != 0) {
        loaded = bs_ctrl_load_game(g_app.ctrl, "klondike", 0u);
    }
    rebuild_dynamic_menus(&g_app);
    refresh_all_and_maybe_prompt(&g_app);

    ShowWindow(hwnd, nShow ? nShow : SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    if (!loaded) {
        const bs_engine_t *eng = bs_ctrl_engine(g_app.ctrl);
        const char *eng_err = eng ? bs_engine_get_last_error(eng) : NULL;
        wchar_t w_err[256] = {0}, w_msg[512] = {0};
        if (eng_err && eng_err[0] != '\0') {
            utf8_to_wide_s(eng_err, w_err, 256);
            _snwprintf(w_msg, 512,
                       L"Failed to load starting game.\r\n\r\n%s\r\n\r\nPlease verify the games directory next to BetterSolitaire.exe.",
                       w_err);
        } else {
            _snwprintf(w_msg, 512,
                       L"Failed to load starting game. Please verify the games directory next to BetterSolitaire.exe.");
        }
        w_msg[511] = L'\0';
        g_app.modal_depth++;
        MessageBoxW(hwnd, w_msg, L"Startup Load Error", MB_OK | MB_ICONERROR);
        g_app.modal_depth--;
        rebuild_dynamic_menus(&g_app);
        refresh_all_and_maybe_prompt(&g_app);
    }

    HACCEL haccel = build_accelerators();
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!haccel || !TranslateAcceleratorW(hwnd, haccel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (haccel) DestroyAcceleratorTable(haccel);
    bs_ctrl_destroy(g_app.ctrl);
    g_app.ctrl = NULL;
    bs_win32_deck_free(&g_app.deck);
    if (g_app.icon_big) DestroyIcon(g_app.icon_big);
    if (g_app.icon_small) DestroyIcon(g_app.icon_small);
    GdiplusShutdown(gdip_token);
    return (int)msg.wParam;
}
