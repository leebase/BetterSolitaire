#ifndef BS_SDL2_LOADER_H
#define BS_SDL2_LOADER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque SDL 2.0.14 handles */
typedef struct SDL_Window bs_sdl_window_t;
typedef struct SDL_Renderer bs_sdl_renderer_t;
typedef struct SDL_Texture bs_sdl_texture_t;
typedef struct SDL_Surface bs_sdl_surface_t;

typedef uint32_t bs_sdl_audio_device_id_t;
typedef uint16_t bs_sdl_audio_format_t;

typedef struct {
    uint8_t major;
    uint8_t minor;
    uint8_t patch;
} bs_sdl_version_t;

typedef struct {
    int x;
    int y;
    int w;
    int h;
} bs_sdl_rect_t;

typedef struct {
    int32_t scancode;
    int32_t sym;
    uint16_t mod;
    uint32_t unused;
} bs_sdl_keysym_t;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint8_t event;
    uint8_t padding1;
    uint8_t padding2;
    uint8_t padding3;
    int32_t data1;
    int32_t data2;
} bs_sdl_window_event_t;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint8_t state;
    uint8_t repeat;
    uint8_t padding2;
    uint8_t padding3;
    bs_sdl_keysym_t keysym;
} bs_sdl_keyboard_event_t;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    char text[32];
} bs_sdl_text_input_event_t;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint32_t which;
    uint32_t state;
    int32_t x;
    int32_t y;
    int32_t xrel;
    int32_t yrel;
} bs_sdl_mouse_motion_event_t;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint32_t which;
    uint8_t button;
    uint8_t state;
    uint8_t clicks;
    uint8_t padding1;
    int32_t x;
    int32_t y;
} bs_sdl_mouse_button_event_t;

typedef struct {
    uint32_t type;
    uint32_t timestamp;
    uint32_t windowID;
    uint32_t which;
    int32_t x;
    int32_t y;
    uint32_t direction;
} bs_sdl_mouse_wheel_event_t;

typedef union {
    uint32_t type;
    bs_sdl_window_event_t window;
    bs_sdl_keyboard_event_t key;
    bs_sdl_text_input_event_t text;
    bs_sdl_mouse_motion_event_t motion;
    bs_sdl_mouse_button_event_t button;
    bs_sdl_mouse_wheel_event_t wheel;
    uint64_t align_force;
    uint8_t padding[56];
} bs_sdl_event_t;

typedef void (*bs_sdl_audio_callback_t)(void *userdata, uint8_t *stream, int len);

typedef struct {
    int freq;
    bs_sdl_audio_format_t format;
    uint8_t channels;
    uint8_t silence;
    uint16_t samples;
    uint16_t padding;
    uint32_t size;
    bs_sdl_audio_callback_t callback;
    void *userdata;
} bs_sdl_audio_spec_t;

_Static_assert(sizeof(bs_sdl_version_t) == 3, "bs_sdl_version_t must match SDL_version");
_Static_assert(sizeof(bs_sdl_event_t) == 56, "bs_sdl_event_t must be 56 bytes (SDL 2.0.14 ABI)");
_Static_assert(_Alignof(bs_sdl_event_t) == 8, "bs_sdl_event_t must be 8-byte aligned (SDL 2.0.14 ABI)");
_Static_assert(sizeof(bs_sdl_audio_spec_t) == 32, "bs_sdl_audio_spec_t must be 32 bytes (SDL 2.0.14 ABI)");
_Static_assert(offsetof(bs_sdl_audio_spec_t, callback) == 16, "SDL_AudioSpec.callback offset must be 16");
_Static_assert(offsetof(bs_sdl_audio_spec_t, userdata) == 24, "SDL_AudioSpec.userdata offset must be 24");

/* SDL 2.0.14 constants */
enum {
    BS_SDL_INIT_TIMER = 0x00000001u,
    BS_SDL_INIT_AUDIO = 0x00000010u,
    BS_SDL_INIT_VIDEO = 0x00000020u,
    BS_SDL_INIT_EVENTS = 0x00004000u
};

enum {
    BS_SDL_WINDOW_SHOWN = 0x00000004u,
    BS_SDL_WINDOW_RESIZABLE = 0x00000020u,
    BS_SDL_WINDOW_ALLOW_HIGHDPI = 0x00002000u,
    BS_SDL_WINDOWPOS_CENTERED = 0x2FFF0000u
};

enum {
    BS_SDL_RENDERER_SOFTWARE = 0x00000001u,
    BS_SDL_RENDERER_ACCELERATED = 0x00000002u,
    BS_SDL_RENDERER_PRESENTVSYNC = 0x00000004u,
    BS_SDL_RENDERER_TARGETTEXTURE = 0x00000008u
};

enum {
    BS_SDL_BLENDMODE_NONE = 0,
    BS_SDL_BLENDMODE_BLEND = 1
};

enum {
    BS_SDL_TEXTUREACCESS_STATIC = 0,
    BS_SDL_TEXTUREACCESS_STREAMING = 1,
    BS_SDL_TEXTUREACCESS_TARGET = 2
};

#define BS_SDL_PIXELFORMAT_RGBA32 0x16762004u
#define BS_SDL_AUDIO_S16LSB 0x8010u
#define BS_SDL_HINT_RENDER_SCALE_QUALITY "SDL_RENDER_SCALE_QUALITY"

enum {
    BS_SDL_QUIT = 0x100u,
    BS_SDL_WINDOWEVENT = 0x200u,
    BS_SDL_KEYDOWN = 0x300u,
    BS_SDL_KEYUP = 0x301u,
    BS_SDL_TEXTINPUT = 0x303u,
    BS_SDL_MOUSEMOTION = 0x400u,
    BS_SDL_MOUSEBUTTONDOWN = 0x401u,
    BS_SDL_MOUSEBUTTONUP = 0x402u,
    BS_SDL_MOUSEWHEEL = 0x403u
};

enum {
    BS_SDL_WINDOWEVENT_EXPOSED = 3,
    BS_SDL_WINDOWEVENT_SIZE_CHANGED = 6,
    BS_SDL_WINDOWEVENT_FOCUS_LOST = 13,
    BS_SDL_WINDOWEVENT_CLOSE = 14
};

enum {
    BS_SDL_RELEASED = 0,
    BS_SDL_PRESSED = 1,
    BS_SDL_BUTTON_LEFT = 1,
    BS_SDL_BUTTON_RIGHT = 3,
    BS_SDL_MOUSEWHEEL_FLIPPED = 1
};

enum {
    BS_SDLK_BACKSPACE = 8,
    BS_SDLK_TAB = 9,
    BS_SDLK_RETURN = 13,
    BS_SDLK_ESCAPE = 27,
    BS_SDLK_SPACE = 32,
    BS_SDLK_DELETE = 127,
    BS_SDLK_HOME = 1073741898,
    BS_SDLK_PAGEUP = 1073741899,
    BS_SDLK_END = 1073741901,
    BS_SDLK_PAGEDOWN = 1073741902,
    BS_SDLK_RIGHT = 1073741903,
    BS_SDLK_LEFT = 1073741904,
    BS_SDLK_DOWN = 1073741905,
    BS_SDLK_UP = 1073741906,
    BS_SDLK_KP_ENTER = 1073741912
};

enum {
    BS_KMOD_SHIFT = 0x0003u,
    BS_KMOD_CTRL = 0x00C0u,
    BS_KMOD_ALT = 0x0300u,
    BS_KMOD_GUI = 0x0C00u
};

typedef struct {
    void *dl_handle;
    bs_sdl_version_t linked_version;

    void (*GetVersion)(bs_sdl_version_t *ver);
    const char *(*GetError)(void);
    int (*Init)(uint32_t flags);
    void (*Quit)(void);
    int (*SetHint)(const char *name, const char *value);

    bs_sdl_window_t *(*CreateWindow)(const char *title, int x, int y, int w, int h, uint32_t flags);
    void (*DestroyWindow)(bs_sdl_window_t *window);
    void (*SetWindowTitle)(bs_sdl_window_t *window, const char *title);
    void (*SetWindowMinimumSize)(bs_sdl_window_t *window, int min_w, int min_h);
    void (*SetWindowIcon)(bs_sdl_window_t *window, bs_sdl_surface_t *icon);
    void (*GetWindowSize)(bs_sdl_window_t *window, int *w, int *h);

    bs_sdl_renderer_t *(*CreateRenderer)(bs_sdl_window_t *window, int index, uint32_t flags);
    bs_sdl_renderer_t *(*CreateSoftwareRenderer)(bs_sdl_surface_t *surface);
    void (*DestroyRenderer)(bs_sdl_renderer_t *renderer);
    int (*GetRendererOutputSize)(bs_sdl_renderer_t *renderer, int *w, int *h);
    int (*SetRenderDrawColor)(bs_sdl_renderer_t *renderer, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    int (*SetRenderDrawBlendMode)(bs_sdl_renderer_t *renderer, int blendMode);
    int (*RenderClear)(bs_sdl_renderer_t *renderer);
    int (*RenderFillRect)(bs_sdl_renderer_t *renderer, const bs_sdl_rect_t *rect);
    int (*RenderDrawRect)(bs_sdl_renderer_t *renderer, const bs_sdl_rect_t *rect);
    int (*RenderDrawLine)(bs_sdl_renderer_t *renderer, int x1, int y1, int x2, int y2);
    int (*RenderCopy)(bs_sdl_renderer_t *renderer,
                      bs_sdl_texture_t *texture,
                      const bs_sdl_rect_t *srcrect,
                      const bs_sdl_rect_t *dstrect);
    void (*RenderPresent)(bs_sdl_renderer_t *renderer);
    int (*RenderReadPixels)(bs_sdl_renderer_t *renderer,
                            const bs_sdl_rect_t *rect,
                            uint32_t format,
                            void *pixels,
                            int pitch);

    bs_sdl_texture_t *(*CreateTexture)(bs_sdl_renderer_t *renderer,
                                       uint32_t format,
                                       int access,
                                       int w,
                                       int h);
    void (*DestroyTexture)(bs_sdl_texture_t *texture);
    int (*UpdateTexture)(bs_sdl_texture_t *texture,
                         const bs_sdl_rect_t *rect,
                         const void *pixels,
                         int pitch);
    int (*SetTextureBlendMode)(bs_sdl_texture_t *texture, int blendMode);
    int (*SetTextureColorMod)(bs_sdl_texture_t *texture, uint8_t r, uint8_t g, uint8_t b);

    bs_sdl_surface_t *(*CreateRGBSurfaceWithFormat)(uint32_t flags,
                                                    int width,
                                                    int height,
                                                    int depth,
                                                    uint32_t format);
    bs_sdl_surface_t *(*CreateRGBSurfaceWithFormatFrom)(void *pixels,
                                                        int width,
                                                        int height,
                                                        int depth,
                                                        int pitch,
                                                        uint32_t format);
    void (*FreeSurface)(bs_sdl_surface_t *surface);

    int (*PollEvent)(bs_sdl_event_t *event);
    int (*WaitEventTimeout)(bs_sdl_event_t *event, int timeout);
    int (*PushEvent)(bs_sdl_event_t *event);
    void (*StartTextInput)(void);
    void (*StopTextInput)(void);
    int (*CaptureMouse)(int enabled);
    uint32_t (*GetModState)(void);

    uint64_t (*GetPerformanceCounter)(void);
    uint64_t (*GetPerformanceFrequency)(void);
    void (*Delay)(uint32_t ms);

    bs_sdl_audio_device_id_t (*OpenAudioDevice)(const char *device,
                                                int iscapture,
                                                const bs_sdl_audio_spec_t *desired,
                                                bs_sdl_audio_spec_t *obtained,
                                                int allowed_changes);
    void (*CloseAudioDevice)(bs_sdl_audio_device_id_t dev);
    void (*PauseAudioDevice)(bs_sdl_audio_device_id_t dev, int pause_on);
    int (*QueueAudio)(bs_sdl_audio_device_id_t dev, const void *data, uint32_t len);
    void (*ClearQueuedAudio)(bs_sdl_audio_device_id_t dev);
    uint32_t (*GetQueuedAudioSize)(bs_sdl_audio_device_id_t dev);
} bs_sdl2_api_t;

typedef enum {
    BS_SDL2_LOAD_OK = 0,
    BS_SDL2_ERR_MISSING_LIB = 1,
    BS_SDL2_ERR_OLD_VERSION = 2,
    BS_SDL2_ERR_MISSING_SYMBOL = 3
} bs_sdl2_load_status_t;

bs_sdl2_load_status_t bs_sdl2_load(bs_sdl2_api_t *api, char *err_buf, size_t err_cap);
bs_sdl2_load_status_t bs_sdl2_load_from(bs_sdl2_api_t *api,
                                        const char *lib_override,
                                        uint8_t min_major,
                                        uint8_t min_minor,
                                        uint8_t min_patch,
                                        char *err_buf,
                                        size_t err_cap);
void bs_sdl2_unload(bs_sdl2_api_t *api);

#ifdef __cplusplus
}
#endif

#endif /* BS_SDL2_LOADER_H */
