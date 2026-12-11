#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#if !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "bs_catalog.h"
#include "bs_controller_core.h"
#include "bs_png.h"
#include "bs_retro_ui.h"
#include "bs_sdl2_loader.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
    int16_t *pcm;
    uint32_t bytes;
} bs_audio_clip_t;

typedef struct {
    bs_sdl2_api_t sdl;
    bs_sdl_window_t *window;
    bs_sdl_renderer_t *renderer;
    bs_ctrl_t *ctrl;
    bs_retro_ui_t *ui;

    char exe_dir[4096];
    char games_dir[4096];
    char decks_dir[4096];
    char config_dir[4096];
    char ini_path[4200];
    bool has_config_override;
    bool smoke_mode;
    bool running;

    uint64_t perf_freq;
    uint64_t armed_timer_id;
    uint64_t timer_deadline_ticks;
    uint64_t last_clock_draw_sec;

    uint32_t save_seq;
    bool save_error_shown;
    size_t real_user_config_writes;

    bool sound_enabled;
    size_t audio_open_count;
    bs_sdl_audio_device_id_t audio_dev;
    bs_audio_clip_t clips[4];
} bs_linux_host_t;

/* --- Path & Directory Helpers --- */

static bool mkdir_p_mode(const char *path, mode_t mode) {
    if (!path || path[0] == '\0') return false;
    char tmp[4096];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    while (len > 1u && tmp[len - 1u] == '/') {
        tmp[--len] = '\0';
    }
    for (size_t i = 1u; i < len; ++i) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (mkdir(tmp, mode) != 0 && errno != EEXIST) {
                return false;
            }
            tmp[i] = '/';
        }
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) {
        return false;
    }
    return true;
}

static bool resolve_exe_dir(char *out_dir, size_t cap) {
    if (!out_dir || cap < 4u) return false;
    char *raw = NULL;

#if defined(__linux__)
    size_t bcap = 512u;
    while (bcap <= 65536u) {
        char *buf = (char *)malloc(bcap);
        if (!buf) return false;
        ssize_t n = readlink("/proc/self/exe", buf, bcap - 1u);
        if (n < 0) {
            free(buf);
            break;
        }
        if ((size_t)n < bcap - 1u) {
            buf[n] = '\0';
            raw = buf;
            break;
        }
        free(buf);
        bcap *= 2u;
    }
#elif defined(__APPLE__)
    uint32_t sz = 0u;
    (void)_NSGetExecutablePath(NULL, &sz);
    if (sz > 0u) {
        char *buf = (char *)malloc((size_t)sz + 1u);
        if (buf) {
            if (_NSGetExecutablePath(buf, &sz) == 0) {
                raw = buf;
            } else {
                free(buf);
            }
        }
    }
#endif

    if (!raw) {
        snprintf(out_dir, cap, ".");
        return false;
    }

    char *resolved = realpath(raw, NULL);
    const char *use = resolved ? resolved : raw;
    char *slash = strrchr((char *)use, '/');
    if (slash && slash != use) {
        size_t dlen = (size_t)(slash - use);
        if (dlen >= cap) dlen = cap - 1u;
        memcpy(out_dir, use, dlen);
        out_dir[dlen] = '\0';
    } else if (slash == use) {
        snprintf(out_dir, cap, "/");
    } else {
        snprintf(out_dir, cap, ".");
    }
    free(resolved);
    free(raw);
    return true;
}

static bool resolve_xdg_config_dir(const char *override_dir, char *out_dir, size_t cap) {
    if (!out_dir || cap == 0u) return false;
    if (override_dir && override_dir[0] != '\0') {
        snprintf(out_dir, cap, "%s", override_dir);
        return true;
    }
    /* XDG Base Directory spec: only honor $XDG_CONFIG_HOME if non-empty AND absolute */
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0] == '/') {
        size_t l = strlen(xdg);
        while (l > 1u && xdg[l - 1u] == '/') l--;
        snprintf(out_dir, cap, "%.*s/bettersolitaire", (int)l, xdg);
        return true;
    }
    const char *home = getenv("HOME");
    if (home && home[0] == '/') {
        size_t l = strlen(home);
        while (l > 1u && home[l - 1u] == '/') l--;
        snprintf(out_dir, cap, "%.*s/.config/bettersolitaire", (int)l, home);
        return true;
    }
    out_dir[0] = '\0';
    return false;
}

/* --- Atomic INI Persistence --- */

static bool write_all_fd(int fd, const char *data, size_t len) {
    size_t off = 0u;
    while (off < len) {
        ssize_t w = write(fd, data + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        off += (size_t)w;
    }
    return true;
}

static bool write_ini_atomic_to(const char *dir_path,
                                const char *ini_path,
                                const char *data,
                                size_t len,
                                uint32_t seq,
                                char *err_buf,
                                size_t err_cap) {
    if (!dir_path || !dir_path[0] || !ini_path || !ini_path[0]) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Invalid configuration directory.");
        return false;
    }
    if (!mkdir_p_mode(dir_path, 0700)) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Cannot create config dir (%s).", strerror(errno));
        return false;
    }

    char tmp_path[4352];
    snprintf(tmp_path, sizeof(tmp_path), "%s/.BetterSolitaire.ini.tmp.%ld.%u",
             dir_path, (long)getpid(), (unsigned)seq);

    int fd = open(tmp_path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Cannot create temp settings file (%s).", strerror(errno));
        return false;
    }

    bool ok = write_all_fd(fd, data, len);
    int saved_err = ok ? 0 : errno;
    if (ok && fsync(fd) != 0) {
        ok = false;
        saved_err = errno;
    }
    if (close(fd) != 0 && ok) {
        ok = false;
        saved_err = errno;
    }
    if (!ok) {
        (void)unlink(tmp_path);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed writing settings (%s).", strerror(saved_err));
        return false;
    }

    if (rename(tmp_path, ini_path) != 0) {
        saved_err = errno;
        (void)unlink(tmp_path);
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Failed replacing BetterSolitaire.ini (%s).", strerror(saved_err));
        return false;
    }

    int dfd = open(dir_path, O_RDONLY);
    if (dfd < 0) {
        saved_err = errno;
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed opening config dir for sync (%s).", strerror(saved_err));
        }
        return false;
    }
    if (fsync(dfd) != 0) {
        saved_err = errno;
        /* Exotic filesystems may reject directory fsync with EINVAL/EROFS/EBADF/ENOTSUP; surface real I/O errors. */
        if (saved_err != EINVAL && saved_err != EROFS && saved_err != EBADF
#ifdef ENOTSUP
            && saved_err != ENOTSUP
#endif
        ) {
            (void)close(dfd);
            if (err_buf && err_cap) {
                snprintf(err_buf, err_cap, "Failed syncing config directory (%s).", strerror(saved_err));
            }
            return false;
        }
    }
    if (close(dfd) != 0) {
        saved_err = errno;
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed closing config directory (%s).", strerror(saved_err));
        }
        return false;
    }
    return true;
}

static void host_save_ini(void *ctx) {
    bs_linux_host_t *host = (bs_linux_host_t *)ctx;
    if (!host || !host->ctrl || host->ini_path[0] == '\0') return;
    if (host->smoke_mode && !host->has_config_override) {
        /* Smoke test must never touch real user config */
        return;
    }

    size_t len = 0u;
    char *data = bs_ctrl_serialize_ini(host->ctrl, &len);
    if (!data) return;

    if (!host->has_config_override) {
        host->real_user_config_writes++;
    }

    char err[256] = {0};
    bool ok = write_ini_atomic_to(host->config_dir, host->ini_path, data, len, ++host->save_seq, err, sizeof(err));
    free(data);

    if (!ok) {
        if (!host->save_error_shown && host->ui && !host->smoke_mode) {
            host->save_error_shown = true;
            bs_retro_ui_show_notice(host->ui, "Save Warning", err);
        }
    } else {
        host->save_error_shown = false;
    }
}

static void host_load_ini_if_present(bs_linux_host_t *host) {
    if (!host || !host->ctrl || host->ini_path[0] == '\0') return;
    FILE *f = fopen(host->ini_path, "rb");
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
    size_t got = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    if (got == (size_t)sz) {
        (void)bs_ctrl_parse_ini(host->ctrl, buf, got);
    }
    free(buf);
}

/* --- Synthesized 16-bit PCM Audio Cues --- */

static double audio_env(double t, double dur, double att, double rel) {
    if (t < 0.0 || t > dur) return 0.0;
    double e = 1.0;
    if (att > 0.0 && t < att) e *= (t / att);
    if (rel > 0.0 && t > dur - rel) {
        double r = (dur - t) / rel;
        e *= (r > 0.0) ? r : 0.0;
    }
    return e;
}

static void build_audio_clips(bs_linux_host_t *host) {
    const double sr = 22050.0;
    const double two_pi = 2.0 * M_PI;
    const double durs[4] = {0.048, 0.065, 0.085, 0.420};

    for (int c = 0; c < 4; ++c) {
        size_t n = (size_t)(sr * durs[c]);
        host->clips[c].pcm = (int16_t *)malloc(n * sizeof(int16_t));
        host->clips[c].bytes = host->clips[c].pcm ? (uint32_t)(n * sizeof(int16_t)) : 0u;
        if (!host->clips[c].pcm) continue;

        for (size_t i = 0; i < n; ++i) {
            double t = (double)i / sr;
            double v = 0.0;
            if (c == BS_SOUND_MOVE) {
                double e = audio_env(t, durs[c], 0.004, 0.030);
                v = 0.16 * e * (0.7 * sin(two_pi * 640.0 * t) + 0.3 * sin(two_pi * 1180.0 * t));
            } else if (c == BS_SOUND_DEAL) {
                double e = audio_env(t, durs[c], 0.005, 0.040);
                double freq = 520.0 + 360.0 * (t / durs[c]);
                v = 0.14 * e * sin(two_pi * freq * t);
            } else if (c == BS_SOUND_REJECTED) {
                double e = audio_env(t, durs[c], 0.006, 0.055);
                v = 0.17 * e * (0.75 * sin(two_pi * 165.0 * t) + 0.25 * sin(two_pi * 110.0 * t));
            } else {
                static const double freqs[3] = {523.25, 659.25, 783.99};
                for (int k = 0; k < 3; ++k) {
                    double st = 0.08 * (double)k;
                    double ld = 0.24;
                    if (t >= st && t <= st + ld) {
                        double lt = t - st;
                        double e = audio_env(lt, ld, 0.012, 0.140);
                        v += 0.11 * e * sin(two_pi * freqs[k] * lt);
                    }
                }
            }
            if (v > 0.35) v = 0.35;
            if (v < -0.35) v = -0.35;
            long s = lrint(v * 32767.0);
            if (s > 32767L) s = 32767L;
            if (s < -32768L) s = -32768L;
            host->clips[c].pcm[i] = (int16_t)s;
        }
    }
}

static void free_audio_clips(bs_linux_host_t *host) {
    for (int c = 0; c < 4; ++c) {
        free(host->clips[c].pcm);
        host->clips[c].pcm = NULL;
        host->clips[c].bytes = 0u;
    }
}

static void init_audio_device(bs_linux_host_t *host) {
    if (!host || host->smoke_mode) return;
    if (host->sdl.Init(BS_SDL_INIT_AUDIO) != 0) {
        return; /* Graceful silent fallback */
    }
    bs_sdl_audio_spec_t desired;
    memset(&desired, 0, sizeof(desired));
    desired.freq = 22050;
    desired.format = BS_SDL_AUDIO_S16LSB;
    desired.channels = 1;
    desired.samples = 1024;
    bs_sdl_audio_spec_t obtained;
    memset(&obtained, 0, sizeof(obtained));

    bs_sdl_audio_device_id_t dev = host->sdl.OpenAudioDevice(NULL, 0, &desired, &obtained, 0);
    if (dev != 0u) {
        host->audio_open_count++;
        host->audio_dev = dev;
        host->sdl.PauseAudioDevice(dev, 0);
        build_audio_clips(host);
    }
}

static void host_play_cue(void *ctx, bs_sound_cue_t cue) {
    bs_linux_host_t *host = (bs_linux_host_t *)ctx;
    if (!host || host->smoke_mode || !host->sound_enabled || host->audio_dev == 0u) return;
    if (cue < 0 || cue > 3 || !host->clips[cue].pcm || host->clips[cue].bytes == 0u) return;
    host->sdl.ClearQueuedAudio(host->audio_dev);
    (void)host->sdl.QueueAudio(host->audio_dev, host->clips[cue].pcm, host->clips[cue].bytes);
}

static bool host_get_sound_enabled(void *ctx) {
    return ctx ? ((const bs_linux_host_t *)ctx)->sound_enabled : false;
}

static void host_set_sound_enabled(void *ctx, bool enabled) {
    bs_linux_host_t *host = (bs_linux_host_t *)ctx;
    if (host) host->sound_enabled = enabled;
}

static void host_request_quit(void *ctx) {
    bs_linux_host_t *host = (bs_linux_host_t *)ctx;
    if (host) host->running = false;
}

static void host_update_title(void *ctx, const char *title) {
    bs_linux_host_t *host = (bs_linux_host_t *)ctx;
    if (host && host->window && title) {
        host->sdl.SetWindowTitle(host->window, title);
    }
}

static double host_perf_clock(void *ctx) {
    const bs_linux_host_t *host = (const bs_linux_host_t *)ctx;
    if (host && host->perf_freq > 0u && host->sdl.GetPerformanceCounter) {
        return (double)host->sdl.GetPerformanceCounter() / (double)host->perf_freq;
    }
    return 0.0;
}

/* --- Autoplay Main-Thread Timer Reconciliation --- */

static void reconcile_autoplay_timer(bs_linux_host_t *host) {
    if (!host || !host->ctrl) return;
    uint64_t want = bs_ctrl_active_timer_id(host->ctrl);
    if (want == 0u) {
        host->armed_timer_id = 0u;
        host->timer_deadline_ticks = 0u;
    } else if (want != host->armed_timer_id) {
        host->armed_timer_id = want;
        uint64_t now = host->sdl.GetPerformanceCounter();
        uint64_t step = (host->perf_freq * 60u) / 1000u; /* 60ms interval */
        host->timer_deadline_ticks = now + step;
    }
}

static bool pump_autoplay_if_due(bs_linux_host_t *host, bool force_due) {
    if (!host || !host->ctrl || host->armed_timer_id == 0u) return false;
    uint64_t now = host->sdl.GetPerformanceCounter();
    if (!force_due && now < host->timer_deadline_ticks) return false;

    uint64_t tid = host->armed_timer_id;
    host->armed_timer_id = 0u;
    host->timer_deadline_ticks = 0u;
    if (bs_ctrl_on_timer(host->ctrl, tid)) {
        host_play_cue(host, BS_SOUND_MOVE);
        bs_retro_ui_maybe_prompt_outcome(host->ui);
        reconcile_autoplay_timer(host);
        return true;
    }
    reconcile_autoplay_timer(host);
    return false;
}

/* --- Smoke-Test Helpers & Suite --- */

#define SM_ASSERT(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "SMOKE FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

#define SM_ASSERT_BOOL(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "SMOKE FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return false; \
    } \
} while (0)

static bool smoke_pump_event(bs_linux_host_t *host, bs_sdl_event_t *ev) {
    if (host->sdl.PushEvent(ev) != 1) return false;
    bs_sdl_event_t polled;
    memset(&polled, 0, sizeof(polled));
    while (host->sdl.PollEvent(&polled)) {
        (void)bs_retro_ui_handle_event(host->ui, &polled);
    }
    reconcile_autoplay_timer(host);
    return true;
}

static bool smoke_click(bs_linux_host_t *host, int x, int y, uint8_t clicks) {
    bs_sdl_event_t down;
    memset(&down, 0, sizeof(down));
    down.type = BS_SDL_MOUSEBUTTONDOWN;
    down.button.button = BS_SDL_BUTTON_LEFT;
    down.button.state = BS_SDL_PRESSED;
    down.button.clicks = clicks;
    down.button.x = x;
    down.button.y = y;
    if (!smoke_pump_event(host, &down)) return false;

    bs_sdl_event_t up;
    memset(&up, 0, sizeof(up));
    up.type = BS_SDL_MOUSEBUTTONUP;
    up.button.button = BS_SDL_BUTTON_LEFT;
    up.button.state = BS_SDL_RELEASED;
    up.button.clicks = clicks;
    up.button.x = x;
    up.button.y = y;
    return smoke_pump_event(host, &up);
}

static bool smoke_key(bs_linux_host_t *host, int32_t sym, uint16_t mod) {
    bs_sdl_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_KEYDOWN;
    ev.key.state = BS_SDL_PRESSED;
    ev.key.keysym.sym = sym;
    ev.key.keysym.mod = mod;
    return smoke_pump_event(host, &ev);
}

static bool smoke_text(bs_linux_host_t *host, const char *txt) {
    bs_sdl_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_TEXTINPUT;
    snprintf(ev.text.text, sizeof(ev.text.text), "%s", txt);
    return smoke_pump_event(host, &ev);
}

static bool smoke_navigate_to_slot(bs_linux_host_t *host, int target_slot_id) {
    if (!bs_ctrl_has_focus(host->ctrl)) {
        if (!smoke_key(host, BS_SDLK_RIGHT, 0u)) return false;
    }
    for (int step = 0; step < 48; ++step) {
        if (bs_ctrl_has_focus(host->ctrl) && bs_ctrl_focused_slot_id(host->ctrl) == target_slot_id) {
            return true;
        }
        const bs_board_layout_t *lay = bs_ctrl_layout(host->ctrl);
        const bs_layout_slot_t *cur = bs_layout_find_slot_by_id(lay, bs_ctrl_focused_slot_id(host->ctrl));
        const bs_layout_slot_t *dst = bs_layout_find_slot_by_id(lay, target_slot_id);
        if (!cur || !dst || !dst->visible) {
            return false;
        }
        double cx = cur->slot_rect.x + cur->slot_rect.w * 0.5;
        double cy = cur->slot_rect.y + cur->slot_rect.h * 0.5;
        double tx = dst->slot_rect.x + dst->slot_rect.w * 0.5;
        double ty = dst->slot_rect.y + dst->slot_rect.h * 0.5;
        if (fabs(ty - cy) > lay->card_h * 0.5) {
            if (!smoke_key(host, (ty < cy) ? BS_SDLK_UP : BS_SDLK_DOWN, 0u)) return false;
        } else if (fabs(tx - cx) > 1.0) {
            if (!smoke_key(host, (tx < cx) ? BS_SDLK_LEFT : BS_SDLK_RIGHT, 0u)) return false;
        } else {
            break;
        }
    }
    return bs_ctrl_has_focus(host->ctrl) && bs_ctrl_focused_slot_id(host->ctrl) == target_slot_id;
}

static size_t smoke_count_engine_cards(const bs_ctrl_t *ctrl) {
    const bs_engine_t *eng = bs_ctrl_engine(ctrl);
    if (!eng) return 0u;
    size_t total = 0u;
    size_t sc = bs_engine_get_slot_count(eng);
    for (size_t i = 0; i < sc; ++i) {
        const bs_slot_t *sl = bs_engine_get_slot(eng, i);
        if (sl) total += sl->card_count;
    }
    return total;
}

static bool smoke_verify_render_pixels(bs_linux_host_t *host, int w, int h) {
    bs_retro_ui_render(host->ui);
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (!rgba) return false;
    int rc = host->sdl.RenderReadPixels(host->renderer, NULL, BS_SDL_PIXELFORMAT_RGBA32, rgba, w * 4);
    free(rgba);
    return rc == 0;
}

static bool smoke_save_screenshot(bs_linux_host_t *host, const char *out_dir, const char *filename, int w, int h) {
    bs_retro_ui_render(host->ui);
    uint8_t *rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (!rgba) return false;
    if (host->sdl.RenderReadPixels(host->renderer, NULL, BS_SDL_PIXELFORMAT_RGBA32, rgba, w * 4) != 0) {
        free(rgba);
        return false;
    }
    char path[4352];
    snprintf(path, sizeof(path), "%s/%s", out_dir, filename);
    char err[256] = {0};
    bool ok = bs_png_write_rgba(path, (uint32_t)w, (uint32_t)h, rgba, err, sizeof(err));
    free(rgba);
    if (!ok) fprintf(stderr, "SMOKE PNG WRITE FAIL (%s): %s\n", path, err);
    return ok;
}

static int run_smoke_test(bs_linux_host_t *host, const char *out_dir) {
    if (!mkdir_p_mode(out_dir, 0755)) {
        fprintf(stderr, "SMOKE FAIL: cannot create %s\n", out_dir);
        return 1;
    }

    const int W = 1120;
    const int H = 750;
    bs_sdl_surface_t *surf = host->sdl.CreateRGBSurfaceWithFormat(0u, W, H, 32, BS_SDL_PIXELFORMAT_RGBA32);
    if (!surf) {
        fprintf(stderr, "SMOKE FAIL: CreateRGBSurfaceWithFormat: %s\n", host->sdl.GetError());
        return 1;
    }
    bs_sdl_renderer_t *rend = host->sdl.CreateSoftwareRenderer(surf);
    if (!rend) {
        host->sdl.FreeSurface(surf);
        fprintf(stderr, "SMOKE FAIL: CreateSoftwareRenderer: %s\n", host->sdl.GetError());
        return 1;
    }
    host->renderer = rend;
    bs_retro_ui_set_renderer(host->ui, rend);
    bs_retro_ui_resize(host->ui, W, H);
    SM_ASSERT(bs_retro_ui_load_deck(host->ui, "anglo_poker"));
    SM_ASSERT(bs_ctrl_load_game(host->ctrl, "klondike", 1ULL));
    bs_retro_ui_resize(host->ui, W, H);

    /* 1. Klondike 90's screenshot */
    SM_ASSERT(smoke_save_screenshot(host, out_dir, "klondike_90s.png", W, H));

    /* 2. Menu open + overlay click isolation (click outside dropdown on rightmost tableau must not leak to board!) */
    bs_sdl_rect_t game_hdr = {0, 0, 0, 0};
    SM_ASSERT(bs_retro_ui_menu_header_rect(host->ui, 0, &game_hdr));
    SM_ASSERT(smoke_click(host, game_hdr.x + 10, game_hdr.y + 8, 1));
    SM_ASSERT(bs_retro_ui_is_menu_open(host->ui));
    bs_sdl_rect_t br = bs_retro_ui_board_rect(host->ui);
    const bs_board_layout_t *lay = bs_ctrl_layout(host->ctrl);
    const bs_layout_slot_t *rightmost = (lay->slot_count > 0u) ? &lay->slots[lay->slot_count - 1u] : NULL;
    SM_ASSERT(rightmost != NULL);
    int board_wx = br.x + (int)llround(rightmost->slot_rect.x + rightmost->slot_rect.w * 0.5);
    int board_wy = br.y + (int)llround(rightmost->slot_rect.y + rightmost->slot_rect.h * 0.5);
    uint64_t clicks_before = bs_ctrl_single_click_count(host->ctrl);
    SM_ASSERT(smoke_click(host, board_wx, board_wy, 1));
    SM_ASSERT(!bs_retro_ui_is_menu_open(host->ui));
    SM_ASSERT(bs_ctrl_single_click_count(host->ctrl) == clicks_before);

    /* 3. Toolbar Hint click */
    bs_sdl_rect_t hint_btn = {0, 0, 0, 0};
    SM_ASSERT(bs_retro_ui_toolbar_button_rect(host->ui, 5, &hint_btn)); /* TB_HINT */
    SM_ASSERT(smoke_click(host, hint_btn.x + 10, hint_btn.y + 10, 1));
    SM_ASSERT(bs_ctrl_transient_hint(host->ctrl)[0] != '\0');

    /* 4. Captured drag outside board bounds + SDL_WINDOWEVENT_FOCUS_LOST */
    int drag_src = -1, drag_dst = -1;
    for (uint64_t s = 1; s <= 30 && drag_src < 0; ++s) {
        SM_ASSERT(bs_ctrl_load_game(host->ctrl, "klondike", s));
        bs_retro_ui_resize(host->ui, W, H);
        bs_engine_t *eng = bs_ctrl_engine_mut(host->ctrl);
        size_t sc = bs_engine_get_slot_count(eng);
        for (size_t i = 2; i < sc && drag_src < 0; ++i) {
            const bs_slot_t *sl = bs_engine_get_slot(eng, i);
            if (!sl || sl->card_count == 0u) continue;
            bool dok = false;
            (void)bs_engine_drag_valid(eng, sl->id, 1u, &dok);
            if (!dok) continue;
            for (size_t j = 2; j < sc; ++j) {
                if (i == j) continue;
                const bs_slot_t *dl = bs_engine_get_slot(eng, j);
                bool drop_ok = false;
                if (dl && bs_engine_drop_valid(eng, sl->id, dl->id, 1u, &drop_ok) == BS_OK && drop_ok) {
                    drag_src = sl->id;
                    drag_dst = dl->id;
                    break;
                }
            }
        }
    }
    SM_ASSERT(drag_src >= 0 && drag_dst >= 0);
    lay = bs_ctrl_layout(host->ctrl);
    const bs_layout_slot_t *ls_src = bs_layout_find_slot_by_id(lay, drag_src);
    const bs_layout_slot_t *ls_dst = bs_layout_find_slot_by_id(lay, drag_dst);
    SM_ASSERT(ls_src && ls_dst && ls_src->visible_count > 0u);
    bs_rect_t sr_rect = ls_src->cards[ls_src->visible_count - 1u].rect;
    bs_rect_t dr_rect = ls_dst->visible_count > 0u ? ls_dst->cards[ls_dst->visible_count - 1u].rect : ls_dst->slot_rect;
    int sx = br.x + (int)llround(sr_rect.x + sr_rect.w * 0.5);
    int sy = br.y + (int)llround(sr_rect.y + sr_rect.h * 0.5);
    int dx = br.x + (int)llround(dr_rect.x + dr_rect.w * 0.5);
    int dy = br.y + (int)llround(dr_rect.y + dr_rect.h * 0.5);

    /* Start drag, move outside board bounds (y=10 over menu bar), verify capture active, then FOCUS_LOST cancels! */
    bs_sdl_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEBUTTONDOWN;
    ev.button.button = BS_SDL_BUTTON_LEFT; ev.button.state = BS_SDL_PRESSED; ev.button.clicks = 1;
    ev.button.x = sx; ev.button.y = sy;
    SM_ASSERT(smoke_pump_event(host, &ev));
    SM_ASSERT(bs_ctrl_wants_capture(host->ctrl));

    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEMOTION;
    ev.motion.x = sx + 20; ev.motion.y = 10; /* Outside board bounds! */
    SM_ASSERT(smoke_pump_event(host, &ev));
    SM_ASSERT(bs_ctrl_is_dragging(host->ctrl));
    SM_ASSERT(bs_ctrl_wants_capture(host->ctrl));

    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_WINDOWEVENT;
    ev.window.event = BS_SDL_WINDOWEVENT_FOCUS_LOST;
    SM_ASSERT(smoke_pump_event(host, &ev));
    SM_ASSERT(!bs_ctrl_is_dragging(host->ctrl));
    SM_ASSERT(!bs_ctrl_wants_capture(host->ctrl));

    /* Now complete a full drag that detours outside board bounds and lands on dst */
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEBUTTONDOWN;
    ev.button.button = BS_SDL_BUTTON_LEFT; ev.button.state = BS_SDL_PRESSED; ev.button.clicks = 1;
    ev.button.x = sx; ev.button.y = sy;
    SM_ASSERT(smoke_pump_event(host, &ev));
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEMOTION; ev.motion.x = sx; ev.motion.y = 8;
    SM_ASSERT(smoke_pump_event(host, &ev));
    SM_ASSERT(bs_ctrl_is_dragging(host->ctrl));
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEMOTION; ev.motion.x = dx; ev.motion.y = dy;
    SM_ASSERT(smoke_pump_event(host, &ev));
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEBUTTONUP;
    ev.button.button = BS_SDL_BUTTON_LEFT; ev.button.state = BS_SDL_RELEASED; ev.button.clicks = 1;
    ev.button.x = dx; ev.button.y = dy;
    SM_ASSERT(smoke_pump_event(host, &ev));
    SM_ASSERT(bs_ctrl_can_undo(host->ctrl));

    /* 5. Select Game modal (Ctrl+G), Tab/Shift+Tab, TextInput, Backspace, Esc isolation, Enter -> FreeCell */
    SM_ASSERT(smoke_key(host, 'g', BS_KMOD_CTRL));
    SM_ASSERT(bs_retro_ui_modal_kind(host->ui) == BS_MODAL_SELECT_GAME);
    SM_ASSERT(smoke_text(host, "free"));
    SM_ASSERT(strcmp(bs_retro_ui_select_game_search(host->ui), "free") == 0);
    SM_ASSERT(bs_retro_ui_select_game_row_count(host->ui) >= 1u);
    SM_ASSERT(strcmp(bs_retro_ui_select_game_selected_id(host->ui), "freecell") == 0);
    SM_ASSERT(smoke_save_screenshot(host, out_dir, "picker_90s.png", W, H));

    SM_ASSERT(smoke_key(host, BS_SDLK_BACKSPACE, 0u));
    SM_ASSERT(strcmp(bs_retro_ui_select_game_search(host->ui), "fre") == 0);
    int f0 = bs_retro_ui_modal_focus_index(host->ui);
    SM_ASSERT(smoke_key(host, BS_SDLK_TAB, 0u));
    SM_ASSERT(bs_retro_ui_modal_focus_index(host->ui) != f0);
    SM_ASSERT(smoke_key(host, BS_SDLK_TAB, BS_KMOD_SHIFT));
    SM_ASSERT(bs_retro_ui_modal_focus_index(host->ui) == f0);

    SM_ASSERT(smoke_key(host, BS_SDLK_ESCAPE, 0u));
    SM_ASSERT(bs_retro_ui_modal_kind(host->ui) == BS_MODAL_NONE);
    SM_ASSERT(!bs_ctrl_has_focus(host->ctrl)); /* Esc did not leak to board */

    /* Reopen via Games... toolbar button and launch freecell via Enter */
    bs_sdl_rect_t games_btn = {0, 0, 0, 0};
    SM_ASSERT(bs_retro_ui_toolbar_button_rect(host->ui, 6, &games_btn)); /* TB_GAMES */
    SM_ASSERT(smoke_click(host, games_btn.x + 10, games_btn.y + 10, 1));
    SM_ASSERT(bs_retro_ui_modal_kind(host->ui) == BS_MODAL_SELECT_GAME);
    SM_ASSERT(smoke_text(host, "freecell"));
    SM_ASSERT(smoke_key(host, BS_SDLK_RETURN, 0u));
    SM_ASSERT(bs_retro_ui_modal_kind(host->ui) == BS_MODAL_NONE);
    SM_ASSERT(strcmp(bs_ctrl_game_id(host->ctrl), "freecell") == 0);
    SM_ASSERT(smoke_save_screenshot(host, out_dir, "freecell_90s.png", W, H));

    /* 6. FreeCell autoplay via real 60ms SDL_GetPerformanceCounter deadline + bs_ctrl_on_timer */
    uint64_t fc_seed = 0u;
    int fc_src = -1, fc_dst = -1;
    for (uint64_t s = 1; s <= 100 && fc_src < 0; ++s) {
        SM_ASSERT(bs_ctrl_load_game(host->ctrl, "freecell", s));
        bs_engine_t *eng = bs_ctrl_engine_mut(host->ctrl);
        size_t sc = bs_engine_get_slot_count(eng);
        for (size_t i = 0; i < sc && fc_src < 0; ++i) {
            const bs_slot_t *sl = bs_engine_get_slot(eng, i);
            if (!sl || sl->card_count == 0u) continue;
            bool dok = false;
            (void)bs_engine_drag_valid(eng, sl->id, 1u, &dok);
            if (!dok) continue;
            for (size_t j = 0; j < sc; ++j) {
                if (i == j) continue;
                const bs_slot_t *dl = bs_engine_get_slot(eng, j);
                bool ok = false;
                if (!dl || bs_engine_drop_valid(eng, sl->id, dl->id, 1u, &ok) != BS_OK || !ok) continue;
                if (bs_engine_move_cards(eng, sl->id, dl->id, 1u) == BS_OK) {
                    if (bs_engine_has_delayed_call(eng)) {
                        fc_seed = s;
                        fc_src = sl->id;
                        fc_dst = dl->id;
                        break;
                    }
                    (void)bs_engine_undo(eng);
                }
            }
        }
    }
    SM_ASSERT(fc_seed != 0u && fc_src >= 0 && fc_dst >= 0);
    SM_ASSERT(bs_ctrl_load_game(host->ctrl, "freecell", fc_seed));
    size_t fc_found_before = 0u;
    {
        const bs_engine_t *feng = bs_ctrl_engine(host->ctrl);
        for (size_t i = 0; i < bs_engine_get_slot_count(feng); ++i) {
            const bs_slot_t *s = bs_engine_get_slot(feng, i);
            if (s && s->type == BS_SLOT_FOUNDATION) fc_found_before += s->card_count;
        }
    }
    SM_ASSERT(bs_ctrl_move_cards(host->ctrl, fc_src, fc_dst, 1u) == BS_OK);
    reconcile_autoplay_timer(host);
    SM_ASSERT(bs_ctrl_active_timer_id(host->ctrl) != 0u);
    /* Verify autoplay does NOT fire early before the 60ms deadline */
    if (host->sdl.GetPerformanceCounter() < host->timer_deadline_ticks) {
        SM_ASSERT(!pump_autoplay_if_due(host, false));
        SM_ASSERT(bs_ctrl_active_timer_id(host->ctrl) != 0u);
    }
    int autoplay_ticks = 0;
    int wait_iters = 0;
    while (bs_ctrl_active_timer_id(host->ctrl) != 0u && autoplay_ticks < 64 && wait_iters < 400) {
        if (pump_autoplay_if_due(host, false)) {
            autoplay_ticks++;
        } else {
            host->sdl.Delay(10u);
            wait_iters++;
        }
    }
    SM_ASSERT(autoplay_ticks >= 1);
    SM_ASSERT(bs_ctrl_active_timer_id(host->ctrl) == 0u);
    {
        const bs_engine_t *feng = bs_ctrl_engine(host->ctrl);
        size_t fc_found_after = 0u;
        for (size_t i = 0; i < bs_engine_get_slot_count(feng); ++i) {
            const bs_slot_t *s = bs_engine_get_slot(feng, i);
            if (s && s->type == BS_SLOT_FOUNDATION) fc_found_after += s->card_count;
        }
        SM_ASSERT(fc_found_after > fc_found_before);
    }

    /* 7. Spider & Fourteen load + layout + card count + render verification */
    SM_ASSERT(bs_ctrl_load_game(host->ctrl, "spider", 1ULL));
    bs_retro_ui_resize(host->ui, W, H);
    SM_ASSERT(bs_ctrl_layout(host->ctrl)->slot_count >= 12u);
    SM_ASSERT(smoke_count_engine_cards(host->ctrl) == 104u);
    SM_ASSERT(smoke_verify_render_pixels(host, W, H));

    SM_ASSERT(bs_ctrl_load_game(host->ctrl, "fourteen", 1ULL));
    bs_retro_ui_resize(host->ui, W, H);
    lay = bs_ctrl_layout(host->ctrl);
    SM_ASSERT(lay->slot_count >= 12u);
    SM_ASSERT(smoke_count_engine_cards(host->ctrl) == 52u);
    const bs_layout_slot_t *off_slot = bs_layout_find_slot_by_id(lay, 12);
    SM_ASSERT(off_slot != NULL && !off_slot->visible);
    for (int step = 0; step < 16; ++step) {
        SM_ASSERT(smoke_key(host, BS_SDLK_RIGHT, 0u));
        SM_ASSERT(bs_ctrl_focused_slot_id(host->ctrl) != 12);
    }
    SM_ASSERT(smoke_key(host, BS_SDLK_ESCAPE, 0u));
    SM_ASSERT(smoke_verify_render_pixels(host, W, H));

    /* 8. Deterministic Treize same-pile keyboard pairing (UI/keyboard path + wrong-card refusal) */
    uint64_t tr_seed = 0u;
    int tr_clicks = 0;
    for (uint64_t s = 1; s <= 300 && tr_seed == 0u; ++s) {
        SM_ASSERT(bs_ctrl_load_game(host->ctrl, "treize", s));
        bs_engine_t *te = bs_ctrl_engine_mut(host->ctrl);
        for (int c = 1; c <= 14; ++c) {
            if (bs_engine_click(te, 0) != BS_OK) break;
            const bs_slot_t *s2 = bs_engine_get_slot(te, 2);
            if (s2 && s2->card_count >= 3u) {
                bool ok_drop = false;
                (void)bs_engine_drop_valid(te, 2, 2, 1u, &ok_drop);
                if (ok_drop) {
                    tr_seed = s;
                    tr_clicks = c;
                    break;
                }
            }
        }
    }
    SM_ASSERT(tr_seed != 0u && tr_clicks >= 1);
    SM_ASSERT(bs_ctrl_load_game(host->ctrl, "treize", tr_seed));
    bs_retro_ui_resize(host->ui, W, H);
    for (int c = 0; c < tr_clicks; ++c) {
        SM_ASSERT(smoke_navigate_to_slot(host, 0));
        SM_ASSERT(smoke_key(host, BS_SDLK_RETURN, 0u));
    }
    size_t trk_pre = bs_engine_get_slot(bs_ctrl_engine(host->ctrl), 2)->card_count;
    SM_ASSERT(trk_pre >= 3u && smoke_navigate_to_slot(host, 2));
    int top_cidx = (int)(trk_pre - 1u);
    SM_ASSERT(bs_ctrl_focused_card_index(host->ctrl) == top_cidx);
    SM_ASSERT(smoke_key(host, BS_SDLK_SPACE, 0u));
    SM_ASSERT(bs_ctrl_has_pickup(host->ctrl) && bs_ctrl_pickup_slot_id(host->ctrl) == 2 &&
              bs_ctrl_pickup_card_index(host->ctrl) == top_cidx);
    /* Left x2 -> sel_card_index - 2 -> Space must refuse */
    SM_ASSERT(smoke_key(host, BS_SDLK_LEFT, 0u));
    SM_ASSERT(smoke_key(host, BS_SDLK_LEFT, 0u));
    SM_ASSERT(bs_ctrl_focused_slot_id(host->ctrl) == 2 && bs_ctrl_focused_card_index(host->ctrl) == top_cidx - 2);
    SM_ASSERT(smoke_key(host, BS_SDLK_SPACE, 0u));
    SM_ASSERT(bs_engine_get_slot(bs_ctrl_engine(host->ctrl), 2)->card_count == trk_pre &&
              bs_ctrl_has_pickup(host->ctrl));
    /* Right -> sel_card_index - 1 -> Space must pair and remove both cards */
    SM_ASSERT(smoke_key(host, BS_SDLK_RIGHT, 0u));
    SM_ASSERT(bs_ctrl_focused_slot_id(host->ctrl) == 2 && bs_ctrl_focused_card_index(host->ctrl) == top_cidx - 1);
    SM_ASSERT(smoke_key(host, BS_SDLK_SPACE, 0u));
    SM_ASSERT(bs_engine_get_slot(bs_ctrl_engine(host->ctrl), 2)->card_count == trk_pre - 2u &&
              !bs_ctrl_has_pickup(host->ctrl));
    SM_ASSERT(smoke_key(host, BS_SDLK_ESCAPE, 0u));

    /* 8. Teal 95 theme (3) + neoclassical_4_color screenshot */
    SM_ASSERT(bs_retro_ui_load_deck(host->ui, "neoclassical_4_color"));
    SM_ASSERT(bs_ctrl_set_active_deck(host->ctrl, "neoclassical_4_color"));
    bs_ctrl_set_felt_theme(host->ctrl, BS_THEME_TEAL_95);
    SM_ASSERT(bs_ctrl_load_game(host->ctrl, "klondike", 1ULL));
    bs_retro_ui_resize(host->ui, W, H);
    SM_ASSERT(smoke_save_screenshot(host, out_dir, "klondike_teal_4color_90s.png", W, H));

    /* 9. XDG relative-path rejection, atomic INI round-trip & failed-save preservation */
    char rel_chk[4096] = {0};
    const char *orig_xdg = getenv("XDG_CONFIG_HOME");
    char saved_xdg[4096] = {0};
    if (orig_xdg) snprintf(saved_xdg, sizeof(saved_xdg), "%s", orig_xdg);
    setenv("XDG_CONFIG_HOME", "relative/should/ignore", 1);
    SM_ASSERT(resolve_xdg_config_dir(NULL, rel_chk, sizeof(rel_chk)));
    SM_ASSERT(strstr(rel_chk, "relative/should/ignore") == NULL);

    char tmp_xdg[128];
    snprintf(tmp_xdg, sizeof(tmp_xdg), "/tmp/bs_xdg_smoke.%ld", (long)getpid());
    (void)rmdir(tmp_xdg);
    SM_ASSERT(mkdir(tmp_xdg, 0700) == 0);
    setenv("XDG_CONFIG_HOME", tmp_xdg, 1);
    char xdg_dir[4096] = {0};
    SM_ASSERT(resolve_xdg_config_dir(NULL, xdg_dir, sizeof(xdg_dir)));
    SM_ASSERT(strncmp(xdg_dir, tmp_xdg, strlen(tmp_xdg)) == 0);
    char xdg_ini[4200] = {0};
    snprintf(xdg_ini, sizeof(xdg_ini), "%s/BetterSolitaire.ini", xdg_dir);

    size_t ini_len = 0u;
    char *ini_txt = bs_ctrl_serialize_ini(host->ctrl, &ini_len);
    SM_ASSERT(ini_txt != NULL && ini_len > 0u);
    SM_ASSERT(strstr(ini_txt, "felt_theme=3\n") != NULL);
    SM_ASSERT(write_ini_atomic_to(xdg_dir, xdg_ini, ini_txt, ini_len, 1u, NULL, 0u));

    char err[256] = {0};
    bs_ctrl_t *reloaded = bs_ctrl_create(host->games_dir, err, sizeof(err));
    SM_ASSERT(reloaded != NULL);
    FILE *rf = fopen(xdg_ini, "rb");
    SM_ASSERT(rf != NULL);
    char rbuf[16384];
    size_t rn = fread(rbuf, 1u, sizeof(rbuf), rf);
    fclose(rf);
    SM_ASSERT(rn == ini_len && bs_ctrl_parse_ini(reloaded, rbuf, rn));
    SM_ASSERT(bs_ctrl_felt_theme(reloaded) == BS_THEME_TEAL_95);
    SM_ASSERT(strcmp(bs_ctrl_active_deck(reloaded), "neoclassical_4_color") == 0);
    bs_ctrl_destroy(reloaded);

    /* Simulate failed save on read-only config dir -> existing BetterSolitaire.ini must stay intact! */
    if (geteuid() != 0) {
        SM_ASSERT(chmod(xdg_dir, 0555) == 0);
        char fail_err[256] = {0};
        SM_ASSERT(!write_ini_atomic_to(xdg_dir, xdg_ini, "corrupt", 7u, 2u, fail_err, sizeof(fail_err)));
        SM_ASSERT(fail_err[0] != '\0');
        SM_ASSERT(chmod(xdg_dir, 0700) == 0);

        FILE *vf = fopen(xdg_ini, "rb");
        SM_ASSERT(vf != NULL);
        char vbuf[16384];
        size_t vn = fread(vbuf, 1u, sizeof(vbuf), vf);
        fclose(vf);
        SM_ASSERT(vn == ini_len && memcmp(vbuf, ini_txt, ini_len) == 0);
    }

    free(ini_txt);
    unlink(xdg_ini);
    rmdir(xdg_dir);
    rmdir(tmp_xdg);
    if (orig_xdg) setenv("XDG_CONFIG_HOME", saved_xdg, 1);
    else unsetenv("XDG_CONFIG_HOME");

    SM_ASSERT(host->real_user_config_writes == 0u);
    SM_ASSERT(host->audio_open_count == 0u);

    bs_retro_ui_set_renderer(host->ui, NULL);
    host->renderer = NULL;
    host->sdl.DestroyRenderer(rend);
    host->sdl.FreeSurface(surf);

    printf("ALL LINUX 90S UI SMOKE TESTS PASSED (dlopen SDL %u.%u.%u, writes=%zu, audio=%zu)\n",
           (unsigned)host->sdl.linked_version.major,
           (unsigned)host->sdl.linked_version.minor,
           (unsigned)host->sdl.linked_version.patch,
           host->real_user_config_writes,
           host->audio_open_count);
    return 0;
}

int main(int argc, char **argv) {
    const char *cli_games = NULL;
    const char *cli_decks = NULL;
    const char *cli_config = NULL;
    const char *smoke_out = NULL;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--games-dir") == 0 && i + 1 < argc) {
            cli_games = argv[++i];
        } else if (strcmp(argv[i], "--decks-dir") == 0 && i + 1 < argc) {
            cli_decks = argv[++i];
        } else if (strcmp(argv[i], "--config-dir") == 0 && i + 1 < argc) {
            cli_config = argv[++i];
        } else if (strcmp(argv[i], "--smoke-test") == 0 && i + 1 < argc) {
            smoke_out = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("Usage: BetterSolitaire [--games-dir DIR] [--decks-dir DIR] [--config-dir DIR] [--smoke-test OUT_DIR]\n");
            return 0;
        } else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            return 2;
        }
    }

    bs_linux_host_t host;
    memset(&host, 0, sizeof(host));
    host.sound_enabled = true;
    host.smoke_mode = (smoke_out != NULL);

    (void)resolve_exe_dir(host.exe_dir, sizeof(host.exe_dir));
    if (cli_games) snprintf(host.games_dir, sizeof(host.games_dir), "%s", cli_games);
    else snprintf(host.games_dir, sizeof(host.games_dir), "%s/games", host.exe_dir);

    if (cli_decks) snprintf(host.decks_dir, sizeof(host.decks_dir), "%s", cli_decks);
    else snprintf(host.decks_dir, sizeof(host.decks_dir), "%s/decks", host.exe_dir);

    host.has_config_override = (cli_config != NULL && cli_config[0] != '\0');
    if (resolve_xdg_config_dir(cli_config, host.config_dir, sizeof(host.config_dir))) {
        snprintf(host.ini_path, sizeof(host.ini_path), "%s/BetterSolitaire.ini", host.config_dir);
    }

    char sdl_err[512] = {0};
    if (bs_sdl2_load(&host.sdl, sdl_err, sizeof(sdl_err)) != BS_SDL2_LOAD_OK) {
        fprintf(stderr, "BetterSolitaire SDL2 Error: %s\n", sdl_err);
        return 1;
    }

    uint32_t init_flags = host.smoke_mode
        ? (BS_SDL_INIT_EVENTS | BS_SDL_INIT_TIMER)
        : (BS_SDL_INIT_VIDEO | BS_SDL_INIT_TIMER);
    if (host.sdl.Init(init_flags) != 0) {
        fprintf(stderr, "BetterSolitaire SDL_Init failed: %s\n", host.sdl.GetError());
        bs_sdl2_unload(&host.sdl);
        return 1;
    }
    host.perf_freq = host.sdl.GetPerformanceFrequency();
    (void)host.sdl.SetHint(BS_SDL_HINT_RENDER_SCALE_QUALITY, "1");

    char eng_err[512] = {0};
    host.ctrl = bs_ctrl_create(host.games_dir, eng_err, sizeof(eng_err));
    if (!host.ctrl) {
        fprintf(stderr, "BetterSolitaire Engine Error: %s\n", eng_err[0] ? eng_err : "Failed to initialize game engine.");
        host.sdl.Quit();
        bs_sdl2_unload(&host.sdl);
        return 1;
    }
    bs_ctrl_set_clock_fn(host.ctrl, host_perf_clock, &host);

    bs_retro_host_cbs_t cbs = {
        .ctx = &host,
        .save_ini = host_save_ini,
        .play_cue = host_play_cue,
        .get_sound_enabled = host_get_sound_enabled,
        .set_sound_enabled = host_set_sound_enabled,
        .request_quit = host_request_quit,
        .update_title = host_update_title
    };

    host.ui = bs_retro_ui_create(&host.sdl, NULL, host.ctrl, host.decks_dir, &cbs, 1120, 750);
    if (!host.ui) {
        bs_ctrl_destroy(host.ctrl);
        host.sdl.Quit();
        bs_sdl2_unload(&host.sdl);
        return 1;
    }

    if (host.smoke_mode) {
        int rc = run_smoke_test(&host, smoke_out);
        bs_retro_ui_destroy(host.ui);
        bs_ctrl_destroy(host.ctrl);
        host.sdl.Quit();
        bs_sdl2_unload(&host.sdl);
        return rc;
    }

    host_load_ini_if_present(&host);
    init_audio_device(&host);

    const int init_w = 1120;
    const int init_h = 750;
    host.window = host.sdl.CreateWindow(
        "BetterSolitaire",
        (int)BS_SDL_WINDOWPOS_CENTERED, (int)BS_SDL_WINDOWPOS_CENTERED,
        init_w, init_h,
        BS_SDL_WINDOW_SHOWN | BS_SDL_WINDOW_RESIZABLE);
    if (!host.window) {
        fprintf(stderr, "BetterSolitaire Window Error: %s\n", host.sdl.GetError());
        if (host.audio_dev) host.sdl.CloseAudioDevice(host.audio_dev);
        free_audio_clips(&host);
        bs_retro_ui_destroy(host.ui);
        bs_ctrl_destroy(host.ctrl);
        host.sdl.Quit();
        bs_sdl2_unload(&host.sdl);
        return 1;
    }
    host.sdl.SetWindowMinimumSize(host.window, 800, 560);

    /* Window icon from <exe_dir>/BetterSolitaire.png or spade_1.png */
    {
        char icon_path[4352];
        snprintf(icon_path, sizeof(icon_path), "%s/BetterSolitaire.png", host.exe_dir);
        bs_png_image_t icon_img = {0};
        if (bs_png_load_rgba_file(icon_path, &icon_img, NULL, 0u)) {
            bs_sdl_surface_t *ico_surf = host.sdl.CreateRGBSurfaceWithFormatFrom(
                icon_img.rgba, (int)icon_img.width, (int)icon_img.height, 32,
                (int)(icon_img.width * 4u), BS_SDL_PIXELFORMAT_RGBA32);
            if (ico_surf) {
                host.sdl.SetWindowIcon(host.window, ico_surf);
                host.sdl.FreeSurface(ico_surf);
            }
            bs_png_free(&icon_img);
        }
    }

    host.renderer = host.sdl.CreateRenderer(host.window, -1,
                                            BS_SDL_RENDERER_ACCELERATED | BS_SDL_RENDERER_PRESENTVSYNC);
    if (!host.renderer) {
        host.renderer = host.sdl.CreateRenderer(host.window, -1, BS_SDL_RENDERER_SOFTWARE);
    }
    if (!host.renderer) {
        fprintf(stderr, "BetterSolitaire Renderer Error: %s\n", host.sdl.GetError());
        host.sdl.DestroyWindow(host.window);
        if (host.audio_dev) host.sdl.CloseAudioDevice(host.audio_dev);
        free_audio_clips(&host);
        bs_retro_ui_destroy(host.ui);
        bs_ctrl_destroy(host.ctrl);
        host.sdl.Quit();
        bs_sdl2_unload(&host.sdl);
        return 1;
    }

    bs_retro_ui_set_renderer(host.ui, host.renderer);
    int cur_w = init_w, cur_h = init_h;
    host.sdl.GetWindowSize(host.window, &cur_w, &cur_h);
    bs_retro_ui_resize(host.ui, cur_w, cur_h);

    const char *want_deck = bs_ctrl_active_deck(host.ctrl);
    if (!bs_retro_ui_load_deck(host.ui, want_deck)) {
        if (bs_retro_ui_load_deck(host.ui, "anglo_poker")) {
            bs_ctrl_set_active_deck(host.ctrl, "anglo_poker");
        }
    }

    const char *start_game = bs_ctrl_last_game_id(host.ctrl);
    if (!start_game || start_game[0] == '\0' || !bs_catalog_contains(start_game)) {
        start_game = "klondike";
    }
    bool loaded = bs_ctrl_load_game(host.ctrl, start_game, 0u);
    if (!loaded && strcmp(start_game, "klondike") != 0) {
        loaded = bs_ctrl_load_game(host.ctrl, "klondike", 0u);
    }
    if (!loaded) {
        const bs_engine_t *eng = bs_ctrl_engine(host.ctrl);
        const char *eng_err = eng ? bs_engine_get_last_error(eng) : NULL;
        char msg[256];
        snprintf(msg, sizeof(msg), "Failed to load starting game (%s). %s",
                 start_game, (eng_err && eng_err[0]) ? eng_err : "Verify games directory.");
        bs_retro_ui_show_notice(host.ui, "Startup Load Error", msg);
    }
    bs_retro_ui_resize(host.ui, cur_w, cur_h);
    {
        char disp[128] = {0}, title[160] = {0};
        bs_catalog_format_display_name(bs_ctrl_game_id(host.ctrl), disp, sizeof(disp));
        snprintf(title, sizeof(title), "BetterSolitaire - %s", disp[0] ? disp : "Solitaire");
        host.sdl.SetWindowTitle(host.window, title);
    }

    reconcile_autoplay_timer(&host);
    bs_retro_ui_render(host.ui);

    host.running = true;
    while (host.running) {
        bool dirty = false;
        bs_sdl_event_t ev;
        memset(&ev, 0, sizeof(ev));

        int wait_ms = (host.armed_timer_id != 0u) ? 20 : 250;
        if (host.sdl.WaitEventTimeout(&ev, wait_ms)) {
            do {
                if (ev.type == BS_SDL_QUIT ||
                    (ev.type == BS_SDL_WINDOWEVENT && ev.window.event == BS_SDL_WINDOWEVENT_CLOSE)) {
                    host.running = false;
                    break;
                }
                if (bs_retro_ui_handle_event(host.ui, &ev)) {
                    dirty = true;
                }
            } while (host.running && host.sdl.PollEvent(&ev));
        }

        if (!host.running) break;

        reconcile_autoplay_timer(&host);
        if (pump_autoplay_if_due(&host, false)) {
            dirty = true;
        }

        int64_t sec = bs_ctrl_elapsed_seconds(host.ctrl);
        if ((uint64_t)sec != host.last_clock_draw_sec && bs_ctrl_deal_started(host.ctrl) && !bs_ctrl_deal_won(host.ctrl)) {
            host.last_clock_draw_sec = (uint64_t)sec;
            dirty = true;
        }

        if (dirty) {
            bs_retro_ui_render(host.ui);
        }
    }

    bs_ctrl_abandon_active_deal(host.ctrl);
    host_save_ini(&host);

    if (host.audio_dev) {
        host.sdl.CloseAudioDevice(host.audio_dev);
        host.audio_dev = 0u;
    }
    free_audio_clips(&host);
    bs_retro_ui_set_renderer(host.ui, NULL);
    bs_retro_ui_destroy(host.ui);
    if (host.renderer) {
        host.sdl.DestroyRenderer(host.renderer);
        host.renderer = NULL;
    }
    if (host.window) {
        host.sdl.DestroyWindow(host.window);
        host.window = NULL;
    }
    bs_ctrl_destroy(host.ctrl);
    host.sdl.Quit();
    bs_sdl2_unload(&host.sdl);
    return 0;
}
