// The RENAME box through VISE's own plugin interface (vise.h), used when the ViceHook.dll in place lacks a function it needs
// (ViceHook 0.9.0 has no getTextWidth and no textLabelGet). Fills the same table of functions (V), so the box is the same.
//   tick (game thread): the box's steps, the game's texts;  HUD (render thread): drawing;  keys: the game window's thread.
#pragma once
#include "vise.h"
namespace vs {
static const u32 HOST_NEEDS = offsetof(vise_host_api_v1, unregister_key) + sizeof(void*), DRAW_NEEDS = offsetof(vise_draw_api_v1, measure_text_px) + sizeof(void*);
static const u64 N_LABEL = 0x5649534554584C47ULL, N_DISABLE = 0xF863094301664992ULL, N_LANGUAGE = 0x397CA033246E825AULL;  // VISE::_GET_TEXT_LABEL, DISABLE_CONTROL_ACTION, GET_CURRENT_LANGUAGE
static const vise_host_api_v1* volatile g_host = 0;
static volatile LONG g_use = 0; static volatile LONG64 g_ticked = 0, g_drawn = 0;  // use: the box goes through VISE; then: last tick, last frame
static vise_handle_t g_tick = {0, 0}, g_hud = {0, 0}, g_key = {0, 0};
static const vise_draw_api_v1* g_d = 0;  // render thread, during a frame
static vise_str_view_t view(const char* s) { return {s, strlen(s)}; }
static bool usable(const vise_host_api_v1* h) { return h && h->abi_major == VISE_ABI_MAJOR && h->abi_minor >= 8 && h->size >= HOST_NEEDS; }
static bool alive() { LONG64 now = (LONG64)GetTickCount64(); return now - g_ticked < 2000 && now - g_drawn < 2000; }  // a box nobody sees or runs must not open

static u8* game_base() {
    const vise_host_api_v1* h = g_host; if (!h) return 0;
    vise_target_image_info_v1 i = {}; i.size = sizeof i;
    return h->target_image(h->ctx, &i) == VISE_OK ? (u8*)i.base_address : 0;
}
static bool native(u64 id, const u64* a, u32 n, u64* out) {  // game thread
    const vise_host_api_v1* h = g_host; if (!h) return false;
    vise_native_ctx_v1 c = {}; c.size = sizeof c; c.arg_count = n; if (n) memcpy(c.args, a, n * 8);
    if (h->invoke_native(h->ctx, id, &c) != VISE_OK) return false;
    if (out) *out = c.returns[0]; return true;
}
static int text(uint32_t label, char* b, int size) {
    char full[512] = ""; u64 a[3] = {label, (u64)full, sizeof full}, n = 0;  // VISE gives nothing if the text does not fit: read it whole
    b[0] = 0; if (!native(N_LABEL, a, 3, &n) || !n || n >= sizeof full) return 0;
    snprintf(b, size, "%s", full); return (int)n;
}
// Same units as ViceHook: parts of the screen, 0xRRGGBBAA, text size in parts of the height; align 0 left, 1 centre, 2 right.
static float part(uint32_t c, int shift) { return (c >> shift & 0xFF) / 255.0f; }
static void rect(float x, float y, float w, float h, uint32_t c) {
    if (g_d) g_d->draw_rect(g_d->ctx, x * g_d->viewport_width, y * g_d->viewport_height, w * g_d->viewport_width, h * g_d->viewport_height, part(c, 24), part(c, 16), part(c, 8), part(c, 0), 0);
}
static void words(const char* s, float x, float y, float size, uint32_t c, int align) {
    if (g_d) g_d->draw_text_px(g_d->ctx, x * g_d->viewport_width, y * g_d->viewport_height, view(s), size * g_d->viewport_height, VISE_TEXT_WEIGHT_REGULAR, part(c, 24), part(c, 16), part(c, 8), part(c, 0), align);
}
static float width(const char* s, float size) {
    float w = 0, h = 0; if (!g_d || g_d->viewport_width < 1) return 0;
    g_d->measure_text_px(g_d->ctx, view(s), size * g_d->viewport_height, VISE_TEXT_WEIGHT_REGULAR, &w, &h); return w / g_d->viewport_width;
}
// Keys: VISE keeps the window's messages from the game. The controls are also disabled, as VISE's console does.
static void capture(bool on) {
    static bool is = false; if (is == on) return;
    typedef void (VISE_CALL* Set)(int); HMODULE core = GetModuleHandleW(L"vise_core.dll");
    if (Set f = core ? (Set)GetProcAddress(core, "vise_core_set_input_capture") : 0) f(on);
    is = on;
}
static u32 joaat(const char* s) { u32 h = 0; for (; *s; s++) { h += (u8)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s); h += h << 10; h ^= h >> 6; } h += h << 3; h ^= h >> 11; return h + (h << 15); }
static void block(uint32_t) {
    static const char* const N[] = {"INPUT_FRONTEND_PAUSE", "INPUT_FRONTEND_PAUSE_ALTERNATE", "INPUT_FRONTEND_UP", "INPUT_FRONTEND_DOWN", "INPUT_FRONTEND_LEFT",
        "INPUT_FRONTEND_RIGHT", "INPUT_FRONTEND_ACCEPT", "INPUT_FRONTEND_CANCEL", "INPUT_FRONTEND_X", "INPUT_FRONTEND_Y", "INPUT_GAME_MENU_UP", "INPUT_GAME_MENU_DOWN",
        "INPUT_GAME_MENU_LEFT", "INPUT_GAME_MENU_RIGHT", "INPUT_GAME_MENU_ACCEPT", "INPUT_GAME_MENU_CANCEL", "INPUT_GAME_MENU_OPTION", "INPUT_GAME_MENU_TAB_LEFT",
        "INPUT_GAME_MENU_TAB_RIGHT", "INPUT_PHONE", "INPUT_CELLPHONE_CANCEL", "INPUT_CHARACTER_WHEEL", "INPUT_CONTEXT", "INPUT_CONTEXT_Y"};
    static u32 k[sizeof N / sizeof N[0]] = {0}; if (!k[0]) for (int i = 0; i < (int)(sizeof N / sizeof N[0]); i++) k[i] = joaat(N[i]);
    capture(true);
    for (u64 group = 0; group <= 2; group += 2) for (u32 x : k) { u64 a[3] = {group, x, 1}; native(N_DISABLE, a, 3, 0); }
}
static void release() { capture(false); }
}
