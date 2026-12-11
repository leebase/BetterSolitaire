#include "bs_sdl2_loader.h"
#include <SDL2/SDL.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

/* Compile-time ABI parity checks against real <SDL2/SDL.h> */
_Static_assert(sizeof(bs_sdl_version_t) == sizeof(SDL_version), "SDL_version size mismatch");
_Static_assert(sizeof(bs_sdl_rect_t) == sizeof(SDL_Rect), "SDL_Rect size mismatch");
_Static_assert(sizeof(bs_sdl_keysym_t) == sizeof(SDL_Keysym), "SDL_Keysym size mismatch");
_Static_assert(sizeof(bs_sdl_window_event_t) == sizeof(SDL_WindowEvent), "SDL_WindowEvent size mismatch");
_Static_assert(sizeof(bs_sdl_keyboard_event_t) == sizeof(SDL_KeyboardEvent), "SDL_KeyboardEvent size mismatch");
_Static_assert(sizeof(bs_sdl_text_input_event_t) == sizeof(SDL_TextInputEvent), "SDL_TextInputEvent size mismatch");
_Static_assert(sizeof(bs_sdl_mouse_motion_event_t) == sizeof(SDL_MouseMotionEvent), "SDL_MouseMotionEvent size mismatch");
_Static_assert(sizeof(bs_sdl_mouse_button_event_t) == sizeof(SDL_MouseButtonEvent), "SDL_MouseButtonEvent size mismatch");
_Static_assert(sizeof(bs_sdl_event_t) == sizeof(SDL_Event), "SDL_Event size mismatch");
_Static_assert(_Alignof(bs_sdl_event_t) == _Alignof(SDL_Event), "SDL_Event alignment mismatch");
_Static_assert(sizeof(bs_sdl_audio_spec_t) == sizeof(SDL_AudioSpec), "SDL_AudioSpec size mismatch");
_Static_assert(sizeof(SDL_Keymod) == sizeof(uint32_t), "SDL_Keymod ABI size mismatch");

/* Field offset parity checks */
_Static_assert(offsetof(bs_sdl_rect_t, x) == offsetof(SDL_Rect, x), "rect.x");
_Static_assert(offsetof(bs_sdl_rect_t, y) == offsetof(SDL_Rect, y), "rect.y");
_Static_assert(offsetof(bs_sdl_rect_t, w) == offsetof(SDL_Rect, w), "rect.w");
_Static_assert(offsetof(bs_sdl_rect_t, h) == offsetof(SDL_Rect, h), "rect.h");

_Static_assert(offsetof(bs_sdl_event_t, type) == offsetof(SDL_Event, type), "event.type");

_Static_assert(offsetof(bs_sdl_window_event_t, event) == offsetof(SDL_WindowEvent, event), "window.event");
_Static_assert(offsetof(bs_sdl_window_event_t, data1) == offsetof(SDL_WindowEvent, data1), "window.data1");
_Static_assert(offsetof(bs_sdl_window_event_t, data2) == offsetof(SDL_WindowEvent, data2), "window.data2");

_Static_assert(offsetof(bs_sdl_keyboard_event_t, state) == offsetof(SDL_KeyboardEvent, state), "key.state");
_Static_assert(offsetof(bs_sdl_keyboard_event_t, repeat) == offsetof(SDL_KeyboardEvent, repeat), "key.repeat");
_Static_assert(offsetof(bs_sdl_keyboard_event_t, keysym) == offsetof(SDL_KeyboardEvent, keysym), "key.keysym");
_Static_assert(offsetof(bs_sdl_keysym_t, scancode) == offsetof(SDL_Keysym, scancode), "keysym.scancode");
_Static_assert(offsetof(bs_sdl_keysym_t, sym) == offsetof(SDL_Keysym, sym), "keysym.sym");
_Static_assert(offsetof(bs_sdl_keysym_t, mod) == offsetof(SDL_Keysym, mod), "keysym.mod");

_Static_assert(offsetof(bs_sdl_text_input_event_t, text) == offsetof(SDL_TextInputEvent, text), "text.text");

_Static_assert(offsetof(bs_sdl_mouse_motion_event_t, state) == offsetof(SDL_MouseMotionEvent, state), "motion.state");
_Static_assert(offsetof(bs_sdl_mouse_motion_event_t, x) == offsetof(SDL_MouseMotionEvent, x), "motion.x");
_Static_assert(offsetof(bs_sdl_mouse_motion_event_t, y) == offsetof(SDL_MouseMotionEvent, y), "motion.y");

_Static_assert(offsetof(bs_sdl_mouse_button_event_t, button) == offsetof(SDL_MouseButtonEvent, button), "button.button");
_Static_assert(offsetof(bs_sdl_mouse_button_event_t, state) == offsetof(SDL_MouseButtonEvent, state), "button.state");
_Static_assert(offsetof(bs_sdl_mouse_button_event_t, clicks) == offsetof(SDL_MouseButtonEvent, clicks), "button.clicks");
_Static_assert(offsetof(bs_sdl_mouse_button_event_t, x) == offsetof(SDL_MouseButtonEvent, x), "button.x");
_Static_assert(offsetof(bs_sdl_mouse_button_event_t, y) == offsetof(SDL_MouseButtonEvent, y), "button.y");

_Static_assert(offsetof(bs_sdl_mouse_wheel_event_t, x) == offsetof(SDL_MouseWheelEvent, x), "wheel.x");
_Static_assert(offsetof(bs_sdl_mouse_wheel_event_t, y) == offsetof(SDL_MouseWheelEvent, y), "wheel.y");
_Static_assert(offsetof(bs_sdl_mouse_wheel_event_t, direction) == offsetof(SDL_MouseWheelEvent, direction), "wheel.direction");

_Static_assert(offsetof(bs_sdl_audio_spec_t, freq) == offsetof(SDL_AudioSpec, freq), "audio_spec.freq");
_Static_assert(offsetof(bs_sdl_audio_spec_t, format) == offsetof(SDL_AudioSpec, format), "audio_spec.format");
_Static_assert(offsetof(bs_sdl_audio_spec_t, channels) == offsetof(SDL_AudioSpec, channels), "audio_spec.channels");
_Static_assert(offsetof(bs_sdl_audio_spec_t, silence) == offsetof(SDL_AudioSpec, silence), "audio_spec.silence");
_Static_assert(offsetof(bs_sdl_audio_spec_t, samples) == offsetof(SDL_AudioSpec, samples), "audio_spec.samples");
_Static_assert(offsetof(bs_sdl_audio_spec_t, size) == offsetof(SDL_AudioSpec, size), "audio_spec.size");
_Static_assert(offsetof(bs_sdl_audio_spec_t, callback) == offsetof(SDL_AudioSpec, callback), "audio_spec.callback");
_Static_assert(offsetof(bs_sdl_audio_spec_t, userdata) == offsetof(SDL_AudioSpec, userdata), "audio_spec.userdata");

int main(void) {
    /* Constant parity */
    ASSERT_TRUE(BS_SDL_INIT_TIMER == SDL_INIT_TIMER);
    ASSERT_TRUE(BS_SDL_INIT_AUDIO == SDL_INIT_AUDIO);
    ASSERT_TRUE(BS_SDL_INIT_VIDEO == SDL_INIT_VIDEO);
    ASSERT_TRUE(BS_SDL_INIT_EVENTS == SDL_INIT_EVENTS);
    ASSERT_TRUE(BS_SDL_WINDOW_SHOWN == SDL_WINDOW_SHOWN);
    ASSERT_TRUE(BS_SDL_WINDOW_RESIZABLE == SDL_WINDOW_RESIZABLE);
    ASSERT_TRUE(BS_SDL_WINDOW_ALLOW_HIGHDPI == SDL_WINDOW_ALLOW_HIGHDPI);
    ASSERT_TRUE(BS_SDL_WINDOWPOS_CENTERED == SDL_WINDOWPOS_CENTERED);
    ASSERT_TRUE(BS_SDL_RENDERER_SOFTWARE == SDL_RENDERER_SOFTWARE);
    ASSERT_TRUE(BS_SDL_RENDERER_ACCELERATED == SDL_RENDERER_ACCELERATED);
    ASSERT_TRUE(BS_SDL_RENDERER_PRESENTVSYNC == SDL_RENDERER_PRESENTVSYNC);
    ASSERT_TRUE(BS_SDL_RENDERER_TARGETTEXTURE == SDL_RENDERER_TARGETTEXTURE);
    ASSERT_TRUE(BS_SDL_BLENDMODE_NONE == SDL_BLENDMODE_NONE);
    ASSERT_TRUE(BS_SDL_BLENDMODE_BLEND == SDL_BLENDMODE_BLEND);
    ASSERT_TRUE(BS_SDL_TEXTUREACCESS_STATIC == SDL_TEXTUREACCESS_STATIC);
    ASSERT_TRUE(BS_SDL_TEXTUREACCESS_STREAMING == SDL_TEXTUREACCESS_STREAMING);
    ASSERT_TRUE(BS_SDL_TEXTUREACCESS_TARGET == SDL_TEXTUREACCESS_TARGET);
    ASSERT_TRUE(BS_SDL_PIXELFORMAT_RGBA32 == SDL_PIXELFORMAT_RGBA32);
    ASSERT_TRUE(BS_SDL_AUDIO_S16LSB == AUDIO_S16LSB);
    ASSERT_TRUE(strcmp(BS_SDL_HINT_RENDER_SCALE_QUALITY, SDL_HINT_RENDER_SCALE_QUALITY) == 0);
    ASSERT_TRUE(BS_SDL_QUIT == SDL_QUIT);
    ASSERT_TRUE(BS_SDL_WINDOWEVENT == SDL_WINDOWEVENT);
    ASSERT_TRUE(BS_SDL_KEYDOWN == SDL_KEYDOWN);
    ASSERT_TRUE(BS_SDL_KEYUP == SDL_KEYUP);
    ASSERT_TRUE(BS_SDL_TEXTINPUT == SDL_TEXTINPUT);
    ASSERT_TRUE(BS_SDL_MOUSEMOTION == SDL_MOUSEMOTION);
    ASSERT_TRUE(BS_SDL_MOUSEBUTTONDOWN == SDL_MOUSEBUTTONDOWN);
    ASSERT_TRUE(BS_SDL_MOUSEBUTTONUP == SDL_MOUSEBUTTONUP);
    ASSERT_TRUE(BS_SDL_MOUSEWHEEL == SDL_MOUSEWHEEL);
    ASSERT_TRUE(BS_SDL_WINDOWEVENT_EXPOSED == SDL_WINDOWEVENT_EXPOSED);
    ASSERT_TRUE(BS_SDL_WINDOWEVENT_SIZE_CHANGED == SDL_WINDOWEVENT_SIZE_CHANGED);
    ASSERT_TRUE(BS_SDL_WINDOWEVENT_FOCUS_LOST == SDL_WINDOWEVENT_FOCUS_LOST);
    ASSERT_TRUE(BS_SDL_WINDOWEVENT_CLOSE == SDL_WINDOWEVENT_CLOSE);
    ASSERT_TRUE(BS_SDL_RELEASED == SDL_RELEASED);
    ASSERT_TRUE(BS_SDL_PRESSED == SDL_PRESSED);
    ASSERT_TRUE(BS_SDL_BUTTON_LEFT == SDL_BUTTON_LEFT);
    ASSERT_TRUE(BS_SDL_BUTTON_RIGHT == SDL_BUTTON_RIGHT);
    ASSERT_TRUE(BS_SDL_MOUSEWHEEL_FLIPPED == SDL_MOUSEWHEEL_FLIPPED);
    ASSERT_TRUE(BS_SDLK_RETURN == SDLK_RETURN);
    ASSERT_TRUE(BS_SDLK_ESCAPE == SDLK_ESCAPE);
    ASSERT_TRUE(BS_SDLK_BACKSPACE == SDLK_BACKSPACE);
    ASSERT_TRUE(BS_SDLK_TAB == SDLK_TAB);
    ASSERT_TRUE(BS_SDLK_SPACE == SDLK_SPACE);
    ASSERT_TRUE(BS_SDLK_DELETE == SDLK_DELETE);
    ASSERT_TRUE(BS_SDLK_HOME == SDLK_HOME);
    ASSERT_TRUE(BS_SDLK_END == SDLK_END);
    ASSERT_TRUE(BS_SDLK_PAGEUP == SDLK_PAGEUP);
    ASSERT_TRUE(BS_SDLK_PAGEDOWN == SDLK_PAGEDOWN);
    ASSERT_TRUE(BS_SDLK_RIGHT == SDLK_RIGHT);
    ASSERT_TRUE(BS_SDLK_LEFT == SDLK_LEFT);
    ASSERT_TRUE(BS_SDLK_DOWN == SDLK_DOWN);
    ASSERT_TRUE(BS_SDLK_UP == SDLK_UP);
    ASSERT_TRUE(BS_SDLK_KP_ENTER == SDLK_KP_ENTER);
    ASSERT_TRUE(BS_KMOD_SHIFT == KMOD_SHIFT);
    ASSERT_TRUE(BS_KMOD_CTRL == KMOD_CTRL);
    ASSERT_TRUE(BS_KMOD_ALT == KMOD_ALT);
    ASSERT_TRUE(BS_KMOD_GUI == KMOD_GUI);

    /* Dynamic loader diagnostic checks */
    bs_sdl2_api_t api;
    char err[512] = {0};

    ASSERT_TRUE(bs_sdl2_load_from(&api, "/nonexistent/libSDL2-missing.so", 2u, 0u, 14u, err, sizeof(err)) ==
                BS_SDL2_ERR_MISSING_LIB);
    ASSERT_TRUE(err[0] != '\0');

    ASSERT_TRUE(bs_sdl2_load_from(&api, NULL, 99u, 0u, 0u, err, sizeof(err)) ==
                BS_SDL2_ERR_OLD_VERSION);
    ASSERT_TRUE(strstr(err, "requires >= 99.0.0") != NULL);

#ifdef __APPLE__
    const char *non_sdl_lib = "/usr/lib/libSystem.B.dylib";
#else
    const char *non_sdl_lib = "libc.so.6";
#endif
    ASSERT_TRUE(bs_sdl2_load_from(&api, non_sdl_lib, 2u, 0u, 14u, err, sizeof(err)) ==
                BS_SDL2_ERR_MISSING_SYMBOL);
    ASSERT_TRUE(strstr(err, "SDL_GetVersion") != NULL);

    /* Load real SDL2 dynamically and push/poll synthetic event through SDL's queue (headless events+timer only) */
    ASSERT_TRUE(bs_sdl2_load(&api, err, sizeof(err)) == BS_SDL2_LOAD_OK);
    ASSERT_TRUE(api.linked_version.major >= 2u);
    ASSERT_TRUE(api.Init(BS_SDL_INIT_EVENTS | BS_SDL_INIT_TIMER) == 0);
    (void)api.GetModState();

    bs_sdl_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = BS_SDL_MOUSEBUTTONDOWN;
    ev.button.button = BS_SDL_BUTTON_LEFT;
    ev.button.state = BS_SDL_PRESSED;
    ev.button.clicks = 2;
    ev.button.x = 321;
    ev.button.y = 456;
    ASSERT_TRUE(api.PushEvent(&ev) == 1);

    bs_sdl_event_t polled;
    memset(&polled, 0, sizeof(polled));
    int saw_btn = 0;
    while (api.PollEvent(&polled)) {
        if (polled.type == BS_SDL_MOUSEBUTTONDOWN && polled.button.x == 321 && polled.button.y == 456) {
            ASSERT_TRUE(polled.button.button == BS_SDL_BUTTON_LEFT);
            ASSERT_TRUE(polled.button.state == BS_SDL_PRESSED);
            ASSERT_TRUE(polled.button.clicks == 2);
            saw_btn = 1;
            break;
        }
    }
    ASSERT_TRUE(saw_btn == 1);

    api.Quit();
    bs_sdl2_unload(&api);

    printf("PASS: SDL 2.0.14 ABI parity + dynamic dlopen loader + event queue verified\n");
    return 0;
}
