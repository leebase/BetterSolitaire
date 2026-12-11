#include "bs_win32_dialogs.h"
#include "bs_catalog.h"

#include <commctrl.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static HFONT create_ui_font(void) {
    NONCLIENTMETRICSW ncm;
    memset(&ncm, 0, sizeof(ncm));
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        HFONT f = CreateFontIndirectW(&ncm.lfMessageFont);
        if (f) return f;
    }
    return (HFONT)GetStockObject(DEFAULT_GUI_FONT);
}

static void set_child_font(HWND hwnd, HFONT font) {
    if (hwnd && font) {
        SendMessageW(hwnd, WM_SETFONT, (WPARAM)font, TRUE);
    }
}

static void utf8_to_wide(const char *src, wchar_t *dst, int cap) {
    if (!dst || cap <= 0) return;
    dst[0] = L'\0';
    if (!src || src[0] == '\0') return;
    if (MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap) <= 0) {
        dst[0] = L'\0';
    }
}

static void wide_to_utf8(const wchar_t *src, char *dst, int cap) {
    if (!dst || cap <= 0) return;
    dst[0] = '\0';
    if (!src || src[0] == L'\0') return;
    if (WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, cap, NULL, NULL) <= 0) {
        dst[0] = '\0';
    }
}

static void center_over_owner(HWND dlg, HWND owner) {
    RECT dr, or;
    GetWindowRect(dlg, &dr);
    int dw = dr.right - dr.left;
    int dh = dr.bottom - dr.top;
    if (owner && GetWindowRect(owner, &or)) {
        int x = or.left + ((or.right - or.left) - dw) / 2;
        int y = or.top + ((or.bottom - or.top) - dh) / 2;
        SetWindowPos(dlg, NULL, x, y, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
    } else {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        SetWindowPos(dlg, NULL, (sw - dw) / 2, (sh - dh) / 2, 0, 0, SWP_NOZORDER | SWP_NOSIZE);
    }
}

static void run_modal_loop(HWND dlg, HWND owner, bool *done_flag) {
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg;
    while (!(*done_flag)) {
        BOOL gm = GetMessageW(&msg, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
    }
    DestroyWindow(dlg);
}

static void register_modal_class(HINSTANCE hinst, const wchar_t *cls_name, WNDPROC proc) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    if (GetClassInfoExW(hinst, cls_name, &wc)) {
        return;
    }
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = cls_name;
    RegisterClassExW(&wc);
}

static bool ci_contains(const char *hay, const char *needle) {
    if (!needle || needle[0] == '\0') return true;
    if (!hay) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; ++p) {
        size_t k = 0;
        while (k < nlen && p[k] != '\0' && tolower((unsigned char)p[k]) == tolower((unsigned char)needle[k])) {
            k++;
        }
        if (k == nlen) return true;
    }
    return false;
}

/* ========================================================================= */
/* 1. Select Game Dialog (Ctrl+G)                                            */
/* ========================================================================= */

enum {
    ID_SG_TAB_ALL = 2001,
    ID_SG_TAB_FLAG = 2002,
    ID_SG_TAB_FAV = 2003,
    ID_SG_TAB_REC = 2004,
    ID_SG_SEARCH = 2005,
    ID_SG_LIST = 2006,
    ID_SG_FAV_BTN = 2007,
    ID_SG_PLAY_BTN = IDOK,
    ID_SG_CANCEL_BTN = IDCANCEL
};

typedef struct {
    bs_ctrl_t *ctrl;
    bs_win32_save_cb save_cb;
    void *save_ctx;
    HFONT font;
    HWND tab_btns[4];
    HWND search_edit;
    HWND list_view;
    HWND fav_btn;
    HWND play_btn;

    int active_tab; /* 0=All, 1=Flagships, 2=Favorites, 3=Recent */
    char row_ids[128][64];
    size_t row_count;

    char selected_game_id[64];
    bool accepted;
    bool done;
} select_game_state_t;

static void sg_add_row(select_game_state_t *st, const char *gid) {
    if (!gid || st->row_count >= 128u) return;
    char disp[128] = {0};
    bs_catalog_format_display_name(gid, disp, sizeof(disp));

    wchar_t q_w[128] = {0};
    GetWindowTextW(st->search_edit, q_w, 128);
    char q[128] = {0};
    wide_to_utf8(q_w, q, sizeof(q));
    if (q[0] != '\0' && !ci_contains(disp, q) && !ci_contains(gid, q)) {
        return;
    }

    size_t idx = st->row_count++;
    snprintf(st->row_ids[idx], sizeof(st->row_ids[idx]), "%s", gid);

    bool fav = bs_ctrl_is_favorite(st->ctrl, gid);
    bs_game_stats_t gs = {0};
    bool has_gs = bs_ctrl_stats_for_game(st->ctrl, gid, &gs);
    int64_t played = has_gs ? gs.played : 0;
    int64_t won = has_gs ? gs.won : 0;

    wchar_t w_disp[128], w_id[64], w_wp[48], w_pct[24], w_time[24];
    utf8_to_wide(disp, w_disp, 128);
    utf8_to_wide(gid, w_id, 64);
    _snwprintf(w_wp, 48, L"%lld / %lld", (long long)won, (long long)played);
    if (played > 0) {
        long pct = (long)llround(100.0 * (double)won / (double)played);
        _snwprintf(w_pct, 24, L"%ld%%", pct);
    } else {
        _snwprintf(w_pct, 24, L"-");
    }
    char tbuf[24] = {0};
    bs_ctrl_format_seconds(has_gs ? gs.best_time_s : -1, tbuf, sizeof(tbuf));
    utf8_to_wide(tbuf, w_time, 24);

    LVITEMW item;
    memset(&item, 0, sizeof(item));
    item.mask = LVIF_TEXT;
    item.iItem = (int)idx;
    item.pszText = fav ? L"\x2605" : L"\x2606";
    int inserted = ListView_InsertItem(st->list_view, &item);
    if (inserted >= 0) {
        ListView_SetItemText(st->list_view, inserted, 1, w_disp);
        ListView_SetItemText(st->list_view, inserted, 2, w_id);
        ListView_SetItemText(st->list_view, inserted, 3, w_wp);
        ListView_SetItemText(st->list_view, inserted, 4, w_pct);
        ListView_SetItemText(st->list_view, inserted, 5, w_time);
    }
}

static void sg_update_buttons(select_game_state_t *st) {
    int sel = ListView_GetNextItem(st->list_view, -1, LVNI_SELECTED);
    bool valid = (sel >= 0 && (size_t)sel < st->row_count);
    EnableWindow(st->play_btn, valid ? TRUE : FALSE);
    EnableWindow(st->fav_btn, valid ? TRUE : FALSE);
    if (valid) {
        bool fav = bs_ctrl_is_favorite(st->ctrl, st->row_ids[sel]);
        SetWindowTextW(st->fav_btn, fav ? L"Remove Favorite" : L"Add Favorite");
    } else {
        SetWindowTextW(st->fav_btn, L"Toggle Favorite");
    }
}

static void sg_rebuild_list(select_game_state_t *st, const char *preserve_gid) {
    ListView_DeleteAllItems(st->list_view);
    st->row_count = 0u;

    static const char *const k_flagships[3] = {"klondike", "freecell", "spider"};
    if (st->active_tab == 1) {
        for (size_t i = 0; i < 3u; ++i) {
            sg_add_row(st, k_flagships[i]);
        }
    } else if (st->active_tab == 2) {
        size_t n = bs_catalog_count();
        for (size_t i = 0; i < n; ++i) {
            const char *gid = bs_catalog_game_id(i);
            if (gid && bs_ctrl_is_favorite(st->ctrl, gid)) {
                sg_add_row(st, gid);
            }
        }
    } else if (st->active_tab == 3) {
        size_t n = bs_ctrl_recent_count(st->ctrl);
        for (size_t i = 0; i < n; ++i) {
            const char *gid = bs_ctrl_recent_at(st->ctrl, i);
            if (gid && bs_catalog_contains(gid)) {
                sg_add_row(st, gid);
            }
        }
    } else {
        size_t n = bs_catalog_count();
        for (size_t i = 0; i < n; ++i) {
            const char *gid = bs_catalog_game_id(i);
            if (gid) sg_add_row(st, gid);
        }
    }

    const char *want = (preserve_gid && preserve_gid[0]) ? preserve_gid : bs_ctrl_game_id(st->ctrl);
    int sel_idx = -1;
    for (size_t i = 0; i < st->row_count; ++i) {
        if (strcmp(st->row_ids[i], want) == 0) {
            sel_idx = (int)i;
            break;
        }
    }
    if (sel_idx < 0 && st->row_count > 0u) {
        sel_idx = 0;
    }
    if (sel_idx >= 0) {
        ListView_SetItemState(st->list_view, sel_idx, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(st->list_view, sel_idx, FALSE);
    }
    sg_update_buttons(st);
}

static void sg_toggle_row_favorite(select_game_state_t *st, int row) {
    if (row < 0 || (size_t)row >= st->row_count) return;
    char gid[64];
    snprintf(gid, sizeof(gid), "%s", st->row_ids[row]);
    bs_ctrl_toggle_favorite(st->ctrl, gid);
    if (st->save_cb) st->save_cb(st->save_ctx);
    sg_rebuild_list(st, gid);
}

static LRESULT CALLBACK select_game_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    select_game_state_t *st = (select_game_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id >= ID_SG_TAB_ALL && id <= ID_SG_TAB_REC) {
                st->active_tab = id - ID_SG_TAB_ALL;
                for (int t = 0; t < 4; ++t) {
                    SendMessageW(st->tab_btns[t], BM_SETCHECK, (t == st->active_tab) ? BST_CHECKED : BST_UNCHECKED, 0);
                }
                sg_rebuild_list(st, NULL);
                return 0;
            }
            if (id == ID_SG_SEARCH && code == EN_CHANGE) {
                sg_rebuild_list(st, NULL);
                return 0;
            }
            if (id == ID_SG_FAV_BTN) {
                int sel = ListView_GetNextItem(st->list_view, -1, LVNI_SELECTED);
                sg_toggle_row_favorite(st, sel);
                return 0;
            }
            if (id == ID_SG_PLAY_BTN) {
                int sel = ListView_GetNextItem(st->list_view, -1, LVNI_SELECTED);
                if (sel >= 0 && (size_t)sel < st->row_count) {
                    snprintf(st->selected_game_id, sizeof(st->selected_game_id), "%s", st->row_ids[sel]);
                    st->accepted = true;
                    st->done = true;
                }
                return 0;
            }
            if (id == ID_SG_CANCEL_BTN) {
                st->accepted = false;
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_NOTIFY: {
            if (!st) break;
            NMHDR *hdr = (NMHDR *)lParam;
            if (hdr->idFrom == ID_SG_LIST) {
                if (hdr->code == LVN_ITEMCHANGED) {
                    sg_update_buttons(st);
                } else if (hdr->code == NM_DBLCLK) {
                    NMITEMACTIVATE *ia = (NMITEMACTIVATE *)lParam;
                    if (ia->iItem >= 0 && (size_t)ia->iItem < st->row_count) {
                        snprintf(st->selected_game_id, sizeof(st->selected_game_id), "%s", st->row_ids[ia->iItem]);
                        st->accepted = true;
                        st->done = true;
                    }
                } else if (hdr->code == NM_CLICK) {
                    NMITEMACTIVATE *ia = (NMITEMACTIVATE *)lParam;
                    if (ia->iItem >= 0 && ia->iSubItem == 0) {
                        sg_toggle_row_favorite(st, ia->iItem);
                    }
                }
            }
            return 0;
        }
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool bs_win32_dialog_select_game(HWND owner,
                                 HINSTANCE hinst,
                                 bs_ctrl_t *ctrl,
                                 bs_win32_save_cb save_cb,
                                 void *save_ctx,
                                 char *out_game_id,
                                 size_t out_cap) {
    if (!ctrl || !out_game_id || out_cap == 0u) return false;
    out_game_id[0] = '\0';

    const wchar_t *cls = L"BSWin32SelectGameDlg";
    register_modal_class(hinst, cls, select_game_proc);

    select_game_state_t st;
    memset(&st, 0, sizeof(st));
    st.ctrl = ctrl;
    st.save_cb = save_cb;
    st.save_ctx = save_ctx;
    st.font = create_ui_font();

    RECT wr = {0, 0, 700, 520};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls, L"Select Solitaire Game", style,
                               CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
                               owner, NULL, hinst, &st);
    if (!dlg) {
        DeleteObject(st.font);
        return false;
    }

    wchar_t all_lbl[32];
    _snwprintf(all_lbl, 32, L"All (%zu)", bs_catalog_count());
    const wchar_t *tab_labels[4] = {all_lbl, L"Flagships", L"Favorites", L"Recent"};
    int tx = 14;
    for (int i = 0; i < 4; ++i) {
        DWORD bstyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON | BS_PUSHLIKE;
        if (i == 0) bstyle |= WS_GROUP;
        st.tab_btns[i] = CreateWindowExW(0, L"BUTTON", tab_labels[i], bstyle,
                                         tx, 12, 110, 28, dlg, (HMENU)(INT_PTR)(ID_SG_TAB_ALL + i), hinst, NULL);
        set_child_font(st.tab_btns[i], st.font);
        tx += 116;
    }
    SendMessageW(st.tab_btns[0], BM_SETCHECK, BST_CHECKED, 0);

    HWND lbl_search = CreateWindowExW(0, L"STATIC", L"Search:", WS_CHILD | WS_VISIBLE,
                                      14, 52, 56, 22, dlg, NULL, hinst, NULL);
    set_child_font(lbl_search, st.font);

    st.search_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                     74, 48, 612, 24, dlg, (HMENU)(INT_PTR)ID_SG_SEARCH, hinst, NULL);
    set_child_font(st.search_edit, st.font);

    st.list_view = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                   14, 82, 672, 382, dlg, (HMENU)(INT_PTR)ID_SG_LIST, hinst, NULL);
    set_child_font(st.list_view, st.font);
    ListView_SetExtendedListViewStyle(st.list_view, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    static const struct { const wchar_t *title; int width; int fmt; } k_cols[6] = {
        {L"\x2605", 34, LVCFMT_CENTER},
        {L"Game", 210, LVCFMT_LEFT},
        {L"ID", 145, LVCFMT_LEFT},
        {L"Won / Played", 100, LVCFMT_RIGHT},
        {L"Win %", 70, LVCFMT_RIGHT},
        {L"Best Time", 90, LVCFMT_RIGHT},
    };
    for (int c = 0; c < 6; ++c) {
        LVCOLUMNW col;
        memset(&col, 0, sizeof(col));
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.cx = k_cols[c].width;
        col.fmt = k_cols[c].fmt;
        col.pszText = (LPWSTR)k_cols[c].title;
        ListView_InsertColumn(st.list_view, c, &col);
    }

    st.fav_btn = CreateWindowExW(0, L"BUTTON", L"Toggle Favorite",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                 14, 476, 136, 30, dlg, (HMENU)(INT_PTR)ID_SG_FAV_BTN, hinst, NULL);
    set_child_font(st.fav_btn, st.font);

    st.play_btn = CreateWindowExW(0, L"BUTTON", L"Play Game",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  486, 476, 98, 30, dlg, (HMENU)(INT_PTR)ID_SG_PLAY_BTN, hinst, NULL);
    set_child_font(st.play_btn, st.font);

    HWND cancel_btn = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      592, 476, 94, 30, dlg, (HMENU)(INT_PTR)ID_SG_CANCEL_BTN, hinst, NULL);
    set_child_font(cancel_btn, st.font);

    sg_rebuild_list(&st, NULL);
    center_over_owner(dlg, owner);
    SetFocus(st.search_edit);
    run_modal_loop(dlg, owner, &st.done);
    DeleteObject(st.font);

    if (st.accepted && st.selected_game_id[0] != '\0') {
        snprintf(out_game_id, out_cap, "%s", st.selected_game_id);
        return true;
    }
    return false;
}

/* ========================================================================= */
/* 2. Seeded Deal Dialog (Ctrl+Shift+N)                                      */
/* ========================================================================= */

typedef struct {
    HWND edit;
    uint64_t seed;
    bool accepted;
    bool done;
} seed_dlg_state_t;

static bool parse_strict_u64_seed(const wchar_t *s, uint64_t *out) {
    if (!s || s[0] == L'\0' || !out) return false;
    uint64_t val = 0u;
    for (size_t i = 0; s[i] != L'\0'; ++i) {
        wchar_t ch = s[i];
        if (ch < L'0' || ch > L'9') {
            return false;
        }
        uint64_t digit = (uint64_t)(ch - L'0');
        if (val > (UINT64_MAX - digit) / 10u) {
            return false;
        }
        val = val * 10u + digit;
    }
    if (val == 0u) {
        return false;
    }
    *out = val;
    return true;
}

static LRESULT CALLBACK seed_dlg_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    seed_dlg_state_t *st = (seed_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            if (id == IDOK) {
                wchar_t buf[128] = {0};
                int text_len = GetWindowTextLengthW(st->edit);
                uint64_t v = 0u;
                if (text_len <= 0 || text_len >= (int)(sizeof(buf) / sizeof(buf[0])) ||
                    GetWindowTextW(st->edit, buf, (int)(sizeof(buf) / sizeof(buf[0]))) <= 0 ||
                    !parse_strict_u64_seed(buf, &v)) {
                    MessageBoxW(hwnd,
                                L"Please enter a positive base-10 integer seed (1 to 18446744073709551615).",
                                L"Invalid Seed", MB_OK | MB_ICONWARNING);
                    SetFocus(st->edit);
                    SendMessageW(st->edit, EM_SETSEL, 0, -1);
                    return 0;
                }
                st->seed = v;
                st->accepted = true;
                st->done = true;
                return 0;
            }
            if (id == IDCANCEL) {
                st->accepted = false;
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool bs_win32_dialog_seeded_deal(HWND owner,
                                 HINSTANCE hinst,
                                 uint64_t current_seed,
                                 uint64_t *out_seed) {
    if (!out_seed) return false;
    *out_seed = 0;

    const wchar_t *cls = L"BSWin32SeedDlg";
    register_modal_class(hinst, cls, seed_dlg_proc);

    seed_dlg_state_t st;
    memset(&st, 0, sizeof(st));
    HFONT font = create_ui_font();

    RECT wr = {0, 0, 360, 134};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls, L"New Seeded Deal", style,
                               CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
                               owner, NULL, hinst, &st);
    if (!dlg) {
        DeleteObject(font);
        return false;
    }

    HWND lbl = CreateWindowExW(0, L"STATIC", L"Enter a positive integer seed for a reproducible deal:",
                               WS_CHILD | WS_VISIBLE,
                               14, 14, 332, 20, dlg, NULL, hinst, NULL);
    set_child_font(lbl, font);

    wchar_t seed_w[48];
    _snwprintf(seed_w, 48, L"%llu", (unsigned long long)(current_seed ? current_seed : 1ULL));
    st.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", seed_w,
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER,
                              14, 42, 332, 24, dlg, (HMENU)(INT_PTR)3001, hinst, NULL);
    set_child_font(st.edit, font);

    HWND ok_btn = CreateWindowExW(0, L"BUTTON", L"Deal",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                  160, 84, 88, 30, dlg, (HMENU)(INT_PTR)IDOK, hinst, NULL);
    set_child_font(ok_btn, font);

    HWND cancel_btn = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      258, 84, 88, 30, dlg, (HMENU)(INT_PTR)IDCANCEL, hinst, NULL);
    set_child_font(cancel_btn, font);

    center_over_owner(dlg, owner);
    SetFocus(st.edit);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);
    run_modal_loop(dlg, owner, &st.done);
    DeleteObject(font);

    if (st.accepted && st.seed > 0u) {
        *out_seed = st.seed;
        return true;
    }
    return false;
}

/* ========================================================================= */
/* 3. Statistics Dialog (Ctrl+I)                                             */
/* ========================================================================= */

enum {
    ID_ST_LIST = 4001,
    ID_ST_RESET_CUR = 4002,
    ID_ST_RESET_ALL = 4003
};

typedef struct {
    bs_ctrl_t *ctrl;
    bs_win32_save_cb save_cb;
    void *save_ctx;
    HWND title_lbl;
    HWND summary_lbl;
    HWND list_view;
    HWND reset_cur_btn;
    HWND reset_all_btn;
    bool done;
} stats_dlg_state_t;

static void stats_dlg_reload(stats_dlg_state_t *st) {
    const char *cur_gid = bs_ctrl_game_id(st->ctrl);
    char disp[128] = {0};
    bs_catalog_format_display_name(cur_gid, disp, sizeof(disp));
    wchar_t w_disp[128], w_hdr[192];
    utf8_to_wide(disp, w_disp, 128);
    _snwprintf(w_hdr, 192, L"Current Game: %s", w_disp);
    SetWindowTextW(st->title_lbl, w_hdr);

    bs_game_stats_t cur = {0};
    bool has_cur = bs_ctrl_stats_for_game(st->ctrl, cur_gid, &cur);
    if (has_cur && cur.played > 0) {
        double pct = 100.0 * (double)cur.won / (double)cur.played;
        char tbuf[24] = {0};
        bs_ctrl_format_seconds(cur.best_time_s, tbuf, sizeof(tbuf));
        wchar_t w_tbuf[24];
        utf8_to_wide(tbuf, w_tbuf, 24);
        wchar_t w_sum[256];
        if (cur.has_best_score) {
            _snwprintf(w_sum, 256,
                       L"Played: %lld  |  Won: %lld (%.0f%%)  |  Streak: %lld (Best: %lld)  |  Best Time: %s  |  Best Score: %lld",
                       (long long)cur.played, (long long)cur.won, pct,
                       (long long)cur.current_streak, (long long)cur.best_streak,
                       w_tbuf, (long long)cur.best_score);
        } else {
            _snwprintf(w_sum, 256,
                       L"Played: %lld  |  Won: %lld (%.0f%%)  |  Streak: %lld (Best: %lld)  |  Best Time: %s",
                       (long long)cur.played, (long long)cur.won, pct,
                       (long long)cur.current_streak, (long long)cur.best_streak,
                       w_tbuf);
        }
        SetWindowTextW(st->summary_lbl, w_sum);
    } else {
        SetWindowTextW(st->summary_lbl,
                       L"Played: 0  |  Won: 0 (0%)  |  Streak: 0 (Best: 0)  |  Best Time: --:--");
    }

    ListView_DeleteAllItems(st->list_view);
    size_t count = bs_ctrl_played_stats_count(st->ctrl);
    bs_game_stats_t *arr = count > 0u ? (bs_game_stats_t *)malloc(count * sizeof(bs_game_stats_t)) : NULL;
    size_t got = arr ? bs_ctrl_all_played_stats_sorted(st->ctrl, arr, count) : 0u;
    for (size_t i = 0; i < got; ++i) {
        const bs_game_stats_t *e = &arr[i];
        char gname[128] = {0};
        bs_catalog_format_display_name(e->game_id, gname, sizeof(gname));
        wchar_t w_name[128], w_pl[24], w_wn[24], w_pct[24], w_stk[24], w_tm[24];
        utf8_to_wide(gname, w_name, 128);
        _snwprintf(w_pl, 24, L"%lld", (long long)e->played);
        _snwprintf(w_wn, 24, L"%lld", (long long)e->won);
        long pct = e->played > 0 ? (long)llround(100.0 * (double)e->won / (double)e->played) : 0L;
        _snwprintf(w_pct, 24, L"%ld%%", pct);
        _snwprintf(w_stk, 24, L"%lld", (long long)e->best_streak);
        char tb[24] = {0};
        bs_ctrl_format_seconds(e->best_time_s, tb, sizeof(tb));
        utf8_to_wide(tb, w_tm, 24);

        LVITEMW item;
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;
        item.pszText = w_name;
        int ins = ListView_InsertItem(st->list_view, &item);
        if (ins >= 0) {
            ListView_SetItemText(st->list_view, ins, 1, w_pl);
            ListView_SetItemText(st->list_view, ins, 2, w_wn);
            ListView_SetItemText(st->list_view, ins, 3, w_pct);
            ListView_SetItemText(st->list_view, ins, 4, w_stk);
            ListView_SetItemText(st->list_view, ins, 5, w_tm);
        }
    }
    free(arr);

    EnableWindow(st->reset_cur_btn, (has_cur && cur.played > 0) ? TRUE : FALSE);
    EnableWindow(st->reset_all_btn, got > 0u ? TRUE : FALSE);
}

static LRESULT CALLBACK stats_dlg_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    stats_dlg_state_t *st = (stats_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            if (id == ID_ST_RESET_CUR) {
                char disp[128] = {0};
                bs_catalog_format_display_name(bs_ctrl_game_id(st->ctrl), disp, sizeof(disp));
                wchar_t w_disp[128], msg_w[256];
                utf8_to_wide(disp, w_disp, 128);
                _snwprintf(msg_w, 256,
                           L"Reset %s statistics? This will clear played, won, streak, and best time records for this game.",
                           w_disp);
                if (MessageBoxW(hwnd, msg_w, L"Reset Game Statistics", MB_YESNO | MB_ICONWARNING) == IDYES) {
                    bs_ctrl_reset_stats_for_game(st->ctrl, bs_ctrl_game_id(st->ctrl));
                    if (st->save_cb) st->save_cb(st->save_ctx);
                    stats_dlg_reload(st);
                }
                return 0;
            }
            if (id == ID_ST_RESET_ALL) {
                if (MessageBoxW(hwnd,
                                L"Reset statistics across all 91 games? This cannot be undone.",
                                L"Reset All Statistics",
                                MB_YESNO | MB_ICONWARNING) == IDYES) {
                    bs_ctrl_reset_all_stats(st->ctrl);
                    if (st->save_cb) st->save_cb(st->save_ctx);
                    stats_dlg_reload(st);
                }
                return 0;
            }
            if (id == IDOK || id == IDCANCEL) {
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void bs_win32_dialog_statistics(HWND owner,
                                HINSTANCE hinst,
                                bs_ctrl_t *ctrl,
                                bs_win32_save_cb save_cb,
                                void *save_ctx) {
    if (!ctrl) return;
    const wchar_t *cls = L"BSWin32StatsDlg";
    register_modal_class(hinst, cls, stats_dlg_proc);

    stats_dlg_state_t st;
    memset(&st, 0, sizeof(st));
    st.ctrl = ctrl;
    st.save_cb = save_cb;
    st.save_ctx = save_ctx;
    HFONT font = create_ui_font();

    RECT wr = {0, 0, 640, 460};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls, L"Statistics", style,
                               CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
                               owner, NULL, hinst, &st);
    if (!dlg) {
        DeleteObject(font);
        return;
    }

    st.title_lbl = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                   14, 12, 612, 20, dlg, NULL, hinst, NULL);
    set_child_font(st.title_lbl, font);

    st.summary_lbl = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                     14, 36, 612, 24, dlg, NULL, hinst, NULL);
    set_child_font(st.summary_lbl, font);

    st.list_view = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL,
                                   14, 68, 612, 336, dlg, (HMENU)(INT_PTR)ID_ST_LIST, hinst, NULL);
    set_child_font(st.list_view, font);
    ListView_SetExtendedListViewStyle(st.list_view, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);

    static const struct { const wchar_t *title; int width; int fmt; } k_cols[6] = {
        {L"Game", 200, LVCFMT_LEFT},
        {L"Played", 70, LVCFMT_RIGHT},
        {L"Won", 70, LVCFMT_RIGHT},
        {L"Win %", 75, LVCFMT_RIGHT},
        {L"Best Streak", 90, LVCFMT_RIGHT},
        {L"Best Time", 90, LVCFMT_RIGHT},
    };
    for (int c = 0; c < 6; ++c) {
        LVCOLUMNW col;
        memset(&col, 0, sizeof(col));
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
        col.cx = k_cols[c].width;
        col.fmt = k_cols[c].fmt;
        col.pszText = (LPWSTR)k_cols[c].title;
        ListView_InsertColumn(st.list_view, c, &col);
    }

    st.reset_cur_btn = CreateWindowExW(0, L"BUTTON", L"Reset Current Game",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                       14, 416, 152, 30, dlg, (HMENU)(INT_PTR)ID_ST_RESET_CUR, hinst, NULL);
    set_child_font(st.reset_cur_btn, font);

    st.reset_all_btn = CreateWindowExW(0, L"BUTTON", L"Reset All",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                       176, 416, 100, 30, dlg, (HMENU)(INT_PTR)ID_ST_RESET_ALL, hinst, NULL);
    set_child_font(st.reset_all_btn, font);

    HWND close_btn = CreateWindowExW(0, L"BUTTON", L"Close",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                     536, 416, 90, 30, dlg, (HMENU)(INT_PTR)IDOK, hinst, NULL);
    set_child_font(close_btn, font);

    stats_dlg_reload(&st);
    center_over_owner(dlg, owner);
    SetFocus(close_btn);
    run_modal_loop(dlg, owner, &st.done);
    DeleteObject(font);
}

/* ========================================================================= */
/* 4. Win / Game Over Outcome Dialog                                         */
/* ========================================================================= */

enum {
    ID_OC_NEW = 5001,
    ID_OC_RESTART = 5002,
    ID_OC_UNDO = 5003
};

typedef struct {
    bs_win32_outcome_action_t action;
    bool done;
} outcome_dlg_state_t;

static LRESULT CALLBACK outcome_dlg_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    outcome_dlg_state_t *st = (outcome_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            CREATESTRUCTW *cs = (CREATESTRUCTW *)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            if (id == ID_OC_NEW || id == IDOK) {
                st->action = BS_OUTCOME_NEW_DEAL;
                st->done = true;
                return 0;
            }
            if (id == ID_OC_RESTART) {
                st->action = BS_OUTCOME_RESTART;
                st->done = true;
                return 0;
            }
            if (id == ID_OC_UNDO) {
                st->action = BS_OUTCOME_UNDO;
                st->done = true;
                return 0;
            }
            if (id == IDCANCEL) {
                st->action = BS_OUTCOME_NONE;
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) {
                st->action = BS_OUTCOME_NONE;
                st->done = true;
            }
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bs_win32_outcome_action_t bs_win32_dialog_outcome(HWND owner,
                                                  HINSTANCE hinst,
                                                  const bs_ctrl_t *ctrl,
                                                  bool won) {
    if (!ctrl) return BS_OUTCOME_NONE;
    const wchar_t *cls = L"BSWin32OutcomeDlg";
    register_modal_class(hinst, cls, outcome_dlg_proc);

    outcome_dlg_state_t st = {BS_OUTCOME_NONE, false};
    HFONT font = create_ui_font();

    RECT wr = {0, 0, 420, 150};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, cls,
                               won ? L"You Won!" : L"No More Moves",
                               style,
                               CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
                               owner, NULL, hinst, &st);
    if (!dlg) {
        DeleteObject(font);
        return BS_OUTCOME_NONE;
    }

    wchar_t body_w[320];
    if (won) {
        char disp[128] = {0}, tbuf[24] = {0};
        bs_catalog_format_display_name(bs_ctrl_game_id(ctrl), disp, sizeof(disp));
        bs_ctrl_format_seconds(bs_ctrl_elapsed_seconds(ctrl), tbuf, sizeof(tbuf));
        wchar_t w_disp[128], w_tbuf[24];
        utf8_to_wide(disp, w_disp, 128);
        utf8_to_wide(tbuf, w_tbuf, 24);
        const bs_engine_t *eng = bs_ctrl_engine(ctrl);
        bool score_hidden = (bs_engine_get_features(eng) & BS_FEATURE_SCORE_HIDDEN) != 0u;
        const char *sc = bs_engine_get_score(eng);
        wchar_t w_sc[64];
        utf8_to_wide(sc ? sc : "0", w_sc, 64);
        const wchar_t *badge = bs_ctrl_is_new_best_time(ctrl) ? L"\r\n\x2605 New Best Time!" : L"";
        if (!score_hidden && sc && sc[0] != '\0') {
            _snwprintf(body_w, 320, L"Congratulations! You won %s!\r\nTime: %s   |   Score: %s%s",
                       w_disp, w_tbuf, w_sc, badge);
        } else {
            _snwprintf(body_w, 320, L"Congratulations! You won %s!\r\nTime: %s%s",
                       w_disp, w_tbuf, badge);
        }
    } else {
        _snwprintf(body_w, 320, L"There are no more valid moves available.\r\nTry Undo, Restart Deal, or start a New Deal.");
    }

    HWND lbl = CreateWindowExW(0, L"STATIC", body_w, WS_CHILD | WS_VISIBLE,
                               16, 16, 388, 66, dlg, NULL, hinst, NULL);
    set_child_font(lbl, font);

    HWND new_btn = CreateWindowExW(0, L"BUTTON", L"New Deal",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                   16, 102, 92, 30, dlg, (HMENU)(INT_PTR)ID_OC_NEW, hinst, NULL);
    set_child_font(new_btn, font);

    HWND rst_btn = CreateWindowExW(0, L"BUTTON", L"Restart",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   116, 102, 88, 30, dlg, (HMENU)(INT_PTR)ID_OC_RESTART, hinst, NULL);
    set_child_font(rst_btn, font);

    HWND undo_btn = CreateWindowExW(0, L"BUTTON", L"Undo",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                    212, 102, 88, 30, dlg, (HMENU)(INT_PTR)ID_OC_UNDO, hinst, NULL);
    set_child_font(undo_btn, font);
    EnableWindow(undo_btn, bs_ctrl_can_undo(ctrl) ? TRUE : FALSE);

    HWND close_btn = CreateWindowExW(0, L"BUTTON", L"Close",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                     316, 102, 88, 30, dlg, (HMENU)(INT_PTR)IDCANCEL, hinst, NULL);
    set_child_font(close_btn, font);

    center_over_owner(dlg, owner);
    SetFocus(new_btn);
    run_modal_loop(dlg, owner, &st.done);
    DeleteObject(font);
    return st.action;
}

/* ========================================================================= */
/* 5. About Dialog                                                           */
/* ========================================================================= */

void bs_win32_dialog_about(HWND owner) {
    MessageBoxW(
        owner,
        L"BetterSolitaire (Windows Native Desktop)\r\n"
        L"Version 1.0\r\n\r\n"
        L"91 Solitaire games derived from GNOME AisleRiot (GPL-3.0-or-later).\r\n"
        L"Embedded Scheme runtime: s7 (0BSD).\r\n"
        L"Card decks: Anglo Poker, Simplistic, Tango Nuevo, Minimum, Minimum Dark, Neoclassical, Neoclassical 4-Color.\r\n"
        L"See Licenses\\ for full copyright and license notices.",
        L"About BetterSolitaire",
        MB_OK | MB_ICONINFORMATION);
}
