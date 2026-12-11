#ifndef BS_SDL2_DYNAMIC
#define BS_SDL2_DYNAMIC 1
#endif

#if BS_SDL2_DYNAMIC && defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include "bs_sdl2_loader.h"

#include <stdio.h>
#include <string.h>

#if BS_SDL2_DYNAMIC
#include <dlfcn.h>

static int version_lt(bs_sdl_version_t v, uint8_t maj, uint8_t min, uint8_t pat) {
    if (v.major != maj) return v.major < maj;
    if (v.minor != min) return v.minor < min;
    return v.patch < pat;
}

static bool resolve_sym(void *handle, const char *name, void *dst_fn_ptr, char *err_buf, size_t err_cap) {
    (void)dlerror();
    void *sym = dlsym(handle, name);
    const char *dlerr = dlerror();
    if (dlerr != NULL || sym == NULL) {
        if (err_buf && err_cap > 0u) {
            snprintf(err_buf, err_cap,
                     "Incompatible SDL2 library: required symbol '%s' missing (%s).",
                     name, dlerr ? dlerr : "NULL");
        }
        return false;
    }
    memcpy(dst_fn_ptr, &sym, sizeof(sym));
    return true;
}

bs_sdl2_load_status_t bs_sdl2_load_from(bs_sdl2_api_t *api,
                                        const char *lib_override,
                                        uint8_t min_major,
                                        uint8_t min_minor,
                                        uint8_t min_patch,
                                        char *err_buf,
                                        size_t err_cap) {
    if (!api) return BS_SDL2_ERR_MISSING_LIB;
    memset(api, 0, sizeof(*api));
    if (err_buf && err_cap > 0u) err_buf[0] = '\0';

    const char *candidates[4] = {NULL, NULL, NULL, NULL};
    size_t ncand = 0u;
    if (lib_override && lib_override[0] != '\0') {
        candidates[ncand++] = lib_override;
    } else {
#ifdef __APPLE__
        candidates[ncand++] = "/opt/homebrew/lib/libSDL2-2.0.0.dylib";
        candidates[ncand++] = "/usr/local/lib/libSDL2-2.0.0.dylib";
        candidates[ncand++] = "libSDL2-2.0.0.dylib";
#else
        candidates[ncand++] = "libSDL2-2.0.so.0";
#endif
    }

    void *handle = NULL;
    const char *last_err = NULL;
    for (size_t i = 0; i < ncand; ++i) {
        (void)dlerror();
        handle = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (handle != NULL) break;
        last_err = dlerror();
    }

    if (!handle) {
        if (err_buf && err_cap > 0u) {
#ifdef __APPLE__
            snprintf(err_buf, err_cap,
                     "Unable to load SDL2 shared library (%s). Install via Homebrew: brew install sdl2",
                     last_err ? last_err : "dlopen failed");
#else
            snprintf(err_buf, err_cap,
                     "Unable to load libSDL2-2.0.so.0 (%s). Install SDL2: sudo apt install libsdl2-2.0-0",
                     last_err ? last_err : "dlopen failed");
#endif
        }
        return BS_SDL2_ERR_MISSING_LIB;
    }

    if (!resolve_sym(handle, "SDL_GetVersion", &api->GetVersion, err_buf, err_cap)) {
        dlclose(handle);
        memset(api, 0, sizeof(*api));
        return BS_SDL2_ERR_MISSING_SYMBOL;
    }

    bs_sdl_version_t ver = {0, 0, 0};
    api->GetVersion(&ver);
    api->linked_version = ver;
    if (version_lt(ver, min_major, min_minor, min_patch)) {
        if (err_buf && err_cap > 0u) {
            snprintf(err_buf, err_cap,
                     "Incompatible SDL2 version %u.%u.%u (requires >= %u.%u.%u).",
                     (unsigned)ver.major, (unsigned)ver.minor, (unsigned)ver.patch,
                     (unsigned)min_major, (unsigned)min_minor, (unsigned)min_patch);
        }
        dlclose(handle);
        memset(api, 0, sizeof(*api));
        return BS_SDL2_ERR_OLD_VERSION;
    }

#define BS_RESOLVE(field, sym_name) \
    do { \
        if (!resolve_sym(handle, sym_name, &api->field, err_buf, err_cap)) { \
            dlclose(handle); \
            memset(api, 0, sizeof(*api)); \
            return BS_SDL2_ERR_MISSING_SYMBOL; \
        } \
    } while (0)

    BS_RESOLVE(GetError, "SDL_GetError");
    BS_RESOLVE(Init, "SDL_Init");
    BS_RESOLVE(Quit, "SDL_Quit");
    BS_RESOLVE(SetHint, "SDL_SetHint");

    BS_RESOLVE(CreateWindow, "SDL_CreateWindow");
    BS_RESOLVE(DestroyWindow, "SDL_DestroyWindow");
    BS_RESOLVE(SetWindowTitle, "SDL_SetWindowTitle");
    BS_RESOLVE(SetWindowMinimumSize, "SDL_SetWindowMinimumSize");
    BS_RESOLVE(SetWindowIcon, "SDL_SetWindowIcon");
    BS_RESOLVE(GetWindowSize, "SDL_GetWindowSize");

    BS_RESOLVE(CreateRenderer, "SDL_CreateRenderer");
    BS_RESOLVE(CreateSoftwareRenderer, "SDL_CreateSoftwareRenderer");
    BS_RESOLVE(DestroyRenderer, "SDL_DestroyRenderer");
    BS_RESOLVE(GetRendererOutputSize, "SDL_GetRendererOutputSize");
    BS_RESOLVE(SetRenderDrawColor, "SDL_SetRenderDrawColor");
    BS_RESOLVE(SetRenderDrawBlendMode, "SDL_SetRenderDrawBlendMode");
    BS_RESOLVE(RenderClear, "SDL_RenderClear");
    BS_RESOLVE(RenderFillRect, "SDL_RenderFillRect");
    BS_RESOLVE(RenderDrawRect, "SDL_RenderDrawRect");
    BS_RESOLVE(RenderDrawLine, "SDL_RenderDrawLine");
    BS_RESOLVE(RenderCopy, "SDL_RenderCopy");
    BS_RESOLVE(RenderPresent, "SDL_RenderPresent");
    BS_RESOLVE(RenderReadPixels, "SDL_RenderReadPixels");

    BS_RESOLVE(CreateTexture, "SDL_CreateTexture");
    BS_RESOLVE(DestroyTexture, "SDL_DestroyTexture");
    BS_RESOLVE(UpdateTexture, "SDL_UpdateTexture");
    BS_RESOLVE(SetTextureBlendMode, "SDL_SetTextureBlendMode");
    BS_RESOLVE(SetTextureColorMod, "SDL_SetTextureColorMod");

    BS_RESOLVE(CreateRGBSurfaceWithFormat, "SDL_CreateRGBSurfaceWithFormat");
    BS_RESOLVE(CreateRGBSurfaceWithFormatFrom, "SDL_CreateRGBSurfaceWithFormatFrom");
    BS_RESOLVE(FreeSurface, "SDL_FreeSurface");

    BS_RESOLVE(PollEvent, "SDL_PollEvent");
    BS_RESOLVE(WaitEventTimeout, "SDL_WaitEventTimeout");
    BS_RESOLVE(PushEvent, "SDL_PushEvent");
    BS_RESOLVE(StartTextInput, "SDL_StartTextInput");
    BS_RESOLVE(StopTextInput, "SDL_StopTextInput");
    BS_RESOLVE(CaptureMouse, "SDL_CaptureMouse");
    BS_RESOLVE(GetModState, "SDL_GetModState");

    BS_RESOLVE(GetPerformanceCounter, "SDL_GetPerformanceCounter");
    BS_RESOLVE(GetPerformanceFrequency, "SDL_GetPerformanceFrequency");
    BS_RESOLVE(Delay, "SDL_Delay");

    BS_RESOLVE(OpenAudioDevice, "SDL_OpenAudioDevice");
    BS_RESOLVE(CloseAudioDevice, "SDL_CloseAudioDevice");
    BS_RESOLVE(PauseAudioDevice, "SDL_PauseAudioDevice");
    BS_RESOLVE(QueueAudio, "SDL_QueueAudio");
    BS_RESOLVE(ClearQueuedAudio, "SDL_ClearQueuedAudio");
    BS_RESOLVE(GetQueuedAudioSize, "SDL_GetQueuedAudioSize");

#undef BS_RESOLVE

    api->dl_handle = handle;
    return BS_SDL2_LOAD_OK;
}

bs_sdl2_load_status_t bs_sdl2_load(bs_sdl2_api_t *api, char *err_buf, size_t err_cap) {
    return bs_sdl2_load_from(api, NULL, 2u, 0u, 14u, err_buf, err_cap);
}

void bs_sdl2_unload(bs_sdl2_api_t *api) {
    if (!api) return;
    if (api->dl_handle) {
        dlclose(api->dl_handle);
    }
    memset(api, 0, sizeof(*api));
}

#else /* BS_SDL2_DYNAMIC == 0 (direct link mode for linux-native) */

#include <SDL2/SDL.h>

static void wrap_get_version(bs_sdl_version_t *ver) {
    SDL_version v;
    SDL_GetVersion(&v);
    if (ver) {
        ver->major = v.major;
        ver->minor = v.minor;
        ver->patch = v.patch;
    }
}

static int wrap_set_hint(const char *name, const char *value) {
    return (int)SDL_SetHint(name, value);
}

static int wrap_set_render_draw_blend_mode(bs_sdl_renderer_t *r, int bm) {
    return SDL_SetRenderDrawBlendMode(r, (SDL_BlendMode)bm);
}

static int wrap_render_fill_rect(bs_sdl_renderer_t *r, const bs_sdl_rect_t *rect) {
    return SDL_RenderFillRect(r, (const SDL_Rect *)rect);
}

static int wrap_render_draw_rect(bs_sdl_renderer_t *r, const bs_sdl_rect_t *rect) {
    return SDL_RenderDrawRect(r, (const SDL_Rect *)rect);
}

static int wrap_render_copy(bs_sdl_renderer_t *r, bs_sdl_texture_t *t, const bs_sdl_rect_t *s, const bs_sdl_rect_t *d) {
    return SDL_RenderCopy(r, t, (const SDL_Rect *)s, (const SDL_Rect *)d);
}

static int wrap_render_read_pixels(bs_sdl_renderer_t *r, const bs_sdl_rect_t *rect, uint32_t fmt, void *px, int pitch) {
    return SDL_RenderReadPixels(r, (const SDL_Rect *)rect, fmt, px, pitch);
}

static int wrap_update_texture(bs_sdl_texture_t *t, const bs_sdl_rect_t *rect, const void *px, int pitch) {
    return SDL_UpdateTexture(t, (const SDL_Rect *)rect, px, pitch);
}

static int wrap_set_texture_blend_mode(bs_sdl_texture_t *t, int bm) {
    return SDL_SetTextureBlendMode(t, (SDL_BlendMode)bm);
}

static int wrap_poll_event(bs_sdl_event_t *ev) {
    return SDL_PollEvent((SDL_Event *)ev);
}

static int wrap_wait_event_timeout(bs_sdl_event_t *ev, int timeout) {
    return SDL_WaitEventTimeout((SDL_Event *)ev, timeout);
}

static int wrap_push_event(bs_sdl_event_t *ev) {
    return SDL_PushEvent((SDL_Event *)ev);
}

static int wrap_capture_mouse(int enabled) {
    return SDL_CaptureMouse(enabled ? SDL_TRUE : SDL_FALSE);
}

static uint16_t wrap_get_mod_state(void) {
    return (uint16_t)SDL_GetModState();
}

static bs_sdl_audio_device_id_t wrap_open_audio(const char *dev,
                                                int iscap,
                                                const bs_sdl_audio_spec_t *des,
                                                bs_sdl_audio_spec_t *obt,
                                                int allowed) {
    return (bs_sdl_audio_device_id_t)SDL_OpenAudioDevice(dev, iscap, (const SDL_AudioSpec *)des, (SDL_AudioSpec *)obt, allowed);
}

bs_sdl2_load_status_t bs_sdl2_load_from(bs_sdl2_api_t *api,
                                        const char *lib_override,
                                        uint8_t min_major,
                                        uint8_t min_minor,
                                        uint8_t min_patch,
                                        char *err_buf,
                                        size_t err_cap) {
    (void)lib_override;
    if (!api) return BS_SDL2_ERR_MISSING_LIB;
    memset(api, 0, sizeof(*api));
    if (err_buf && err_cap > 0u) err_buf[0] = '\0';

    bs_sdl_version_t ver = {0, 0, 0};
    wrap_get_version(&ver);
    api->linked_version = ver;
    if (ver.major < min_major ||
        (ver.major == min_major && ver.minor < min_minor) ||
        (ver.major == min_major && ver.minor == min_minor && ver.patch < min_patch)) {
        if (err_buf && err_cap > 0u) {
            snprintf(err_buf, err_cap,
                     "Incompatible SDL2 version %u.%u.%u (requires >= %u.%u.%u).",
                     (unsigned)ver.major, (unsigned)ver.minor, (unsigned)ver.patch,
                     (unsigned)min_major, (unsigned)min_minor, (unsigned)min_patch);
        }
        return BS_SDL2_ERR_OLD_VERSION;
    }

    api->GetVersion = wrap_get_version;
    api->GetError = SDL_GetError;
    api->Init = SDL_Init;
    api->Quit = SDL_Quit;
    api->SetHint = wrap_set_hint;

    api->CreateWindow = SDL_CreateWindow;
    api->DestroyWindow = SDL_DestroyWindow;
    api->SetWindowTitle = SDL_SetWindowTitle;
    api->SetWindowMinimumSize = SDL_SetWindowMinimumSize;
    api->SetWindowIcon = SDL_SetWindowIcon;
    api->GetWindowSize = SDL_GetWindowSize;

    api->CreateRenderer = SDL_CreateRenderer;
    api->CreateSoftwareRenderer = SDL_CreateSoftwareRenderer;
    api->DestroyRenderer = SDL_DestroyRenderer;
    api->GetRendererOutputSize = SDL_GetRendererOutputSize;
    api->SetRenderDrawColor = SDL_SetRenderDrawColor;
    api->SetRenderDrawBlendMode = wrap_set_render_draw_blend_mode;
    api->RenderClear = SDL_RenderClear;
    api->RenderFillRect = wrap_render_fill_rect;
    api->RenderDrawRect = wrap_render_draw_rect;
    api->RenderDrawLine = SDL_RenderDrawLine;
    api->RenderCopy = wrap_render_copy;
    api->RenderPresent = SDL_RenderPresent;
    api->RenderReadPixels = wrap_render_read_pixels;

    api->CreateTexture = SDL_CreateTexture;
    api->DestroyTexture = SDL_DestroyTexture;
    api->UpdateTexture = wrap_update_texture;
    api->SetTextureBlendMode = wrap_set_texture_blend_mode;
    api->SetTextureColorMod = SDL_SetTextureColorMod;

    api->CreateRGBSurfaceWithFormat = SDL_CreateRGBSurfaceWithFormat;
    api->CreateRGBSurfaceWithFormatFrom = SDL_CreateRGBSurfaceWithFormatFrom;
    api->FreeSurface = SDL_FreeSurface;

    api->PollEvent = wrap_poll_event;
    api->WaitEventTimeout = wrap_wait_event_timeout;
    api->PushEvent = wrap_push_event;
    api->StartTextInput = SDL_StartTextInput;
    api->StopTextInput = SDL_StopTextInput;
    api->CaptureMouse = wrap_capture_mouse;
    api->GetModState = wrap_get_mod_state;

    api->GetPerformanceCounter = SDL_GetPerformanceCounter;
    api->GetPerformanceFrequency = SDL_GetPerformanceFrequency;
    api->Delay = SDL_Delay;

    api->OpenAudioDevice = wrap_open_audio;
    api->CloseAudioDevice = SDL_CloseAudioDevice;
    api->PauseAudioDevice = SDL_PauseAudioDevice;
    api->QueueAudio = SDL_QueueAudio;
    api->ClearQueuedAudio = SDL_ClearQueuedAudio;
    api->GetQueuedAudioSize = SDL_GetQueuedAudioSize;
    return BS_SDL2_LOAD_OK;
}

bs_sdl2_load_status_t bs_sdl2_load(bs_sdl2_api_t *api, char *err_buf, size_t err_cap) {
    return bs_sdl2_load_from(api, NULL, 2u, 0u, 14u, err_buf, err_cap);
}

void bs_sdl2_unload(bs_sdl2_api_t *api) {
    if (!api) return;
    memset(api, 0, sizeof(*api));
}

#endif
