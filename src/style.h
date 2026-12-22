// The RENAME box in the look of the game's own menus: its fonts, a white row for the text, key caps, no frame. Drawn through
// VISE only. The fonts come from a picture VISE (0.9.5 or later) makes from the game's files at run time; without it, the
// same box is written in VISE's own font. Sizes: measured on the game's screens by VISE's UI kit, for a screen 1080 high.
#pragma once
#include "vise_side.h"
#include <string>
#include <cctype>
namespace style {
// Two tables of vise_core.dll that are not in vise.h: core/include/vise/game_ui.hpp and dx12_imgui_overlay.hpp. Only grown at
// the end, and they give their size.
struct Glyph { u32 code; u16 x, y, w, h; short xoff, advance; };
struct Font { const char* face; u32 size; int line, ascent, descent, pad, cap_top, cap; u32 count; const Glyph* glyphs; };
struct Rect { const char* name; u16 x, y, w, h; };
struct Atlas { u64 key; u32 hash, width, height, font_count; const Font* fonts; u32 shape_count; const Rect* shapes; u32 icon_count; const Rect* icons; };
typedef vise_status_t (VISE_CALL* AtlasFn)(void*, const Atlas**, const char**);
typedef int (VISE_CALL* DrawFn)(void*, float x, float y, float w, float h, float u0, float v0, float u1, float v1, float r, float g, float b, float a);
struct GameUi { u32 size, version, available, reserved; void* ctx; void* others[36]; AtlasFn game_atlas; };
struct Bridge { u32 size; void* ctx; void* others[28]; DrawFn draw_game_atlas; };
static_assert(offsetof(GameUi, game_atlas) == 312 && offsetof(Bridge, draw_game_atlas) == 240 && sizeof(Atlas) == 64 && sizeof(Font) == 48 && sizeof(Glyph) == 16, "VISE's tables");
static const Atlas* volatile g_atlas = 0;  // VISE's own, the same for the whole session
static Bridge g_bridge = {};               // filled before g_atlas

template <class T> static bool table(const char* name, T* t) {
    typedef int (VISE_CALL* Get)(void*, u32); HMODULE core = GetModuleHandleW(L"vise_core.dll");
    Get get = core ? (Get)GetProcAddress(core, name) : 0; memset(t, 0, sizeof *t);
    return get && get(t, sizeof *t) && t->size >= sizeof *t;
}
static const Font* font(const Atlas* a, const char* face, float cap) {  // the smallest one big enough, or the biggest
    const Font* best = 0;
    for (u32 i = 0; i < a->font_count; i++) {
        const Font* f = a->fonts + i; if (!f->face || strcmp(f->face, face) || f->cap <= 0 || !f->glyphs) continue;
        bool big = f->cap >= cap * 0.95f; if (!best || (big ? best->cap < cap * 0.95f || f->cap < best->cap : f->cap > best->cap)) best = f;
    }
    return best;
}
// Game thread, about every second until the fonts are there (VISE waits for the game to open its files), ten minutes at most.
static void ask() {
    static int left = 600; static ULONGLONG last = 0; ULONGLONG now = GetTickCount64();
    if (g_atlas || left <= 0 || now - last < 1000) return;
    last = now; left--;
    GameUi ui; const Atlas* a = 0; const char* why = 0; vise_status_t s = VISE_ERR_NOT_SUPPORTED;
    if (table("vise_core_get_gameui_api", &ui) && ui.game_atlas && table("vise_core_get_ui_bridge", &g_bridge) && g_bridge.draw_game_atlas) s = ui.game_atlas(ui.ctx, &a, &why);
    if (s == VISE_OK && a) {
        bool ok = a->width && a->height && a->font_count <= 64 && a->fonts; for (const char* f : {"plain", "condensed", "heavy"}) ok = ok && font(a, f, 20);
        if (ok) { g_atlas = a; say("rename: box in the game's fonts"); return; }
        left = 0;
    } else if (s != VISE_OK && s != VISE_ERR_NOT_FOUND && s != VISE_ERR_UNAVAILABLE) left = 0;
    if (!left) say("rename: box in VISE's font (%s)", why && *why ? why : "this VISE does not give the game's");
}

struct Colour { float r, g, b, a; };
static const Colour WORD = {0.976f, 0.976f, 0.976f, 1}, INK = {0.125f, 0.125f, 0.173f, 1}, EDGE = {0.01f, 0.01f, 0.016f, 1}, PINK = {0.992f, 0.541f, 0.706f, 1}, GREY = {0.65f, 0.64f, 0.66f, 1};
// The game's picture has few accented letters: the others are a letter of its own and a mark drawn here.
struct Letter { const Glyph* glyph; wchar_t mark; bool low, dot; };

struct Pen {
    const vise_draw_api_v1* d; const Atlas* a; float u;  // a: 0 = VISE's font; u: 1/1080 of the height
    Pen(const vise_draw_api_v1* api) : d(api), a(g_atlas), u(api->viewport_height / 1080) {
        if (a && !part(a->fonts[0].glyphs, a->fonts, 0, 0, 1, 0, {0, 0, 0, 0})) a = 0;  // VISE has not got the picture ready for drawing
    }
    void rect(float x, float y, float w, float h, Colour c, float round = 0) { d->draw_rect(d->ctx, x, y, w, h, c.r, c.g, c.b, c.a, round); }
    void fade(float x, float y, float w, float h, Colour c, float to, bool down = false) {  // from c to the same colour at `to`
        if (d->size >= offsetof(vise_draw_api_v1, draw_rect_gradient) + sizeof(void*)) return d->draw_rect_gradient(d->ctx, x, y, w, h, c.r, c.g, c.b, c.a, c.r, c.g, c.b, to, down ? VISE_GRADIENT_VERTICAL : VISE_GRADIENT_HORIZONTAL);
        const int N = 16; for (int i = 0; i < N; i++) { Colour s = c; s.a += (to - c.a) * (i + 0.5f) / N; if (down) rect(x, y + h * i / N, w, h / N, s); else rect(x + w * i / N, y, w / N, h, s); }
    }
    // One letter; cut: rows left out at its top.
    bool part(const Glyph* g, const Font* f, float x, float y, float k, float cut, Colour c) {
        float W = (float)a->width, H = (float)a->height;
        return g_bridge.draw_game_atlas(g_bridge.ctx, x + g->xoff * k, y + (cut - f->cap_top) * k, g->w * k, (g->h - cut) * k, g->x / W, (g->y + cut) / H, (g->x + g->w) / W, (g->y + g->h) / H, c.r, c.g, c.b, c.a) != 0;
    }
    static const Glyph* glyph(const Font* f, u32 c) { for (u32 i = 0; i < f->count; i++) if (f->glyphs[i].code == c) return f->glyphs + i; return 0; }
    static bool letter(const Font* f, wchar_t c, Letter* l) {
        *l = {glyph(f, c), 0, false, false}; if (l->glyph) return true;
        wchar_t p[4]; if (FoldStringW(MAP_COMPOSITE, &c, 1, p, 4) != 2 || !wcschr(L"\x0300\x0301\x0302\x0303\x0304\x0307\x0308\x030A\x030C", p[1])) return false;
        *l = {glyph(f, p[0]), p[1], wcschr(L"acegijmnopqrsuvwxyz", p[0]) != 0, p[0] == L'i' || p[0] == L'j'}; return l->glyph != 0;
    }
    // The font for the whole text, or 0 if a letter is missing: then all of it is written in VISE's font.
    const Font* pick(const std::wstring& t, const char* face, float cap) const {
        const Font* f = a ? font(a, face, cap) : 0; Letter l; for (wchar_t c : t) if (f && !letter(f, c, &l)) f = 0; return f;
    }
    static std::string bytes(const std::wstring& w) { std::string s(w.size() * 4 + 1, 0); s.resize(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], (int)s.size(), 0, 0)); return s; }
    // Width of the first n letters.
    float width(const std::wstring& t, const char* face, float cap, float space, size_t n = std::wstring::npos) {
        n = std::min(n, t.size()); const Font* f = pick(t, face, cap); float w = 0; Letter l;
        if (f) { for (size_t i = 0; i < n; i++) { letter(f, t[i], &l); w += l.glyph->advance * cap / f->cap + space; } return w; }
        if (!n) return 0;
        float h = 0, bar = 0; std::string s = bytes(t.substr(0, n)) + "|";  // a mark after the text: trailing spaces are not always measured
        d->measure_text_px(d->ctx, {s.data(), s.size()}, cap / 0.7f, VISE_TEXT_WEIGHT_REGULAR, &w, &h); d->measure_text_px(d->ctx, {"|", 1}, cap / 0.7f, VISE_TEXT_WEIGHT_REGULAR, &bar, &h); return w - bar;
    }
    void mark(wchar_t m, float x, float y, float s, float thick, Colour c) {  // x: middle, y: bottom, s: height of the capitals
        auto line = [&](float x1, float y1, float x2, float y2) { d->draw_line(d->ctx, x + x1 * s, y - y1 * s, x + x2 * s, y - y2 * s, c.r, c.g, c.b, c.a, thick); };
        auto dot = [&](float at) { float r = thick * 0.62f; rect(x + at * s - r, y - 0.10f * s - r, 2 * r, 2 * r, c, r); };
        switch (m) {
            case 0x0300: line(-0.13f, 0.21f, 0.06f, 0.02f); break;
            case 0x0301: line(0.13f, 0.21f, -0.06f, 0.02f); break;
            case 0x0302: line(-0.17f, 0.02f, 0.01f, 0.20f); line(-0.01f, 0.20f, 0.17f, 0.02f); break;
            case 0x030C: line(-0.17f, 0.20f, 0.01f, 0.02f); line(-0.01f, 0.02f, 0.17f, 0.20f); break;
            case 0x0303: line(-0.19f, 0.05f, -0.07f, 0.15f); line(-0.08f, 0.15f, 0.08f, 0.07f); line(0.07f, 0.07f, 0.19f, 0.17f); break;
            case 0x0304: line(-0.17f, 0.10f, 0.17f, 0.10f); break;
            case 0x0307: dot(0); break;
            case 0x0308: dot(-0.14f); dot(0.14f); break;
            case 0x030A: { float r = 0.13f * s; d->draw_rect_outline(d->ctx, x - r, y - 0.11f * s - r, 2 * r, 2 * r, c.r, c.g, c.b, c.a, r, thick * 0.8f); break; }
        }
    }
    void word(const std::wstring& t, float x, float y, const char* face, float cap, float space, Colour c) {  // y: top of the capitals
        const Font* f = pick(t, face, cap);
        if (!f) { std::string s = bytes(t); d->draw_text_px(d->ctx, x, y - cap / 0.7f * 0.2f, {s.data(), s.size()}, cap / 0.7f, VISE_TEXT_WEIGHT_REGULAR, c.r, c.g, c.b, c.a, VISE_TEXT_ALIGN_LEFT); return; }
        float k = cap / f->cap, thick = cap * (strcmp(face, "plain") ? 0.16f : 0.11f); Letter l;
        for (wchar_t ch : t) {
            letter(f, ch, &l); const Glyph* g = l.glyph;
            if (ch != L' ' && ch != 0xA0) part(g, f, x, y, k, l.dot ? f->cap_top + 0.20f * f->cap : 0, c);
            if (l.mark) mark(l.mark, x + (g->xoff + g->w / 2.0f) * k, y + (l.low ? 0.17f : -0.09f) * cap, cap, thick, c);
            x += g->advance * k + space;
        }
    }
    // A or B as the game shows it, or drawn here without its picture. Its left is at x, its middle at y.
    void button(const wchar_t* letter, const char* icon, float x, float y, float side) {
        if (a && a->icons) for (u32 i = 0; i < a->icon_count; i++) {
            const Rect& r = a->icons[i]; if (!r.name || strcmp(r.name, icon) || !r.w || !r.h) continue;
            float W = (float)a->width, H = (float)a->height; if (g_bridge.draw_game_atlas(g_bridge.ctx, x, y - side / 2, side, side, r.x / W, r.y / H, (r.x + r.w) / W, (r.y + r.h) / H, 1, 1, 1, 1)) return;
        }
        rect(x, y - side / 2, side, side, INK, side / 2); rect(x + 2 * u, y - side / 2 + 2 * u, side - 4 * u, side - 4 * u, WORD, side / 2 - 2 * u);
        float c = side * 0.45f; word(letter, x + (side - width(letter, "heavy", c, 0)) / 2, y - c / 2, "heavy", c, 0, INK);
    }
    // WORD [KEY], ending at `right`, its middle at y. Returns where it starts.
    float hint(const std::wstring& w, const wchar_t* key, float right, float y, const char* icon = 0) {  // icon: a controller button, not a key
        const float cap = 17.6f * u, space = 1.35f * u, side = 28 * u, kc = 9 * u, e = 1.55f * u;
        float kw = width(key, "heavy", kc, 0.6f * u) - 0.6f * u, box = icon ? 30 * u : std::max(side, kw + 11 * u);
        if (icon) button(key, icon, right - box, y, box);
        else {
            rect(right - box, y - side / 2, box, side, WORD, 5 * u);
            word(key, right - (box + kw) / 2, y - kc / 2, "heavy", kc, 0.6f * u, INK);
        }
        float x = right - box - 11 * u - width(w, "heavy", cap, space);
        for (int i = 0; i < 4; i++) word(w, x + (i & 1 ? e : -e), y - cap / 2 + (i & 2 ? e : -e), "heavy", cap, space, EDGE);
        word(w, x, y - cap / 2, "heavy", cap, space, WORD); return x;
    }
};

struct Text { std::wstring title, save, cancel, empty, name; size_t caret, most; bool all, pad; };
static void box(const vise_draw_api_v1* d, const Text& t) {
    Pen p(d); const float u = p.u, W = d->viewport_width, H = d->viewport_height, w = std::min(660 * u, W * 0.9f), x = (W - w) / 2, y = H * 0.40f;
    const Colour dark = {0.063f, 0.063f, 0.098f, 0.93f};  // the menu behind goes dark, most of all behind the box: no edge anywhere
    Colour none = dark; none.a = 0.45f;
    p.rect(0, 0, W, y - 230 * u, none); p.fade(0, y - 230 * u, W, 150 * u, none, dark.a, true); p.rect(0, y - 80 * u, W, 300 * u, dark);
    p.fade(0, y + 220 * u, W, 150 * u, dark, none.a, true); p.rect(0, y + 370 * u, W, H - y - 370 * u, none);
    float fit = std::min(1.0f, w / std::max(1.0f, p.width(t.title, "condensed", 32 * u, 1.6f * u)));  // never wider than the row
    p.word(t.title, x, y - (14 + 32 * fit) * u, "condensed", 32 * u * fit, 1.6f * u * fit, WORD);
    p.rect(x, y + 2 * u, w * 0.35f, 2 * u, PINK); p.fade(x + w * 0.35f, y + 2 * u, w * 0.65f, 2 * u, PINK, 0);
    // the row: white, thinner to the right, as the one the game highlights
    const float ry = y + 28 * u, rh = 62 * u, thin = std::min(1.0f, (w - 34 * u) / std::max(1.0f, p.width(t.name, "plain", 18.5f * u, 0.95f * u)));  // a long name of wide letters gets smaller
    const float cap = 18.5f * u * thin, space = 0.95f * u * thin, tx = x + 17 * u, ty = ry + (rh - cap) / 2;
    p.rect(x, ry, w * 0.62f, rh, WORD); p.fade(x + w * 0.62f, ry, w * 0.38f, rh, WORD, 0.45f);
    if (t.all && !t.name.empty()) p.rect(tx - 4 * u, ry + 12 * u, p.width(t.name, "plain", cap, space) + 7 * u, rh - 24 * u, PINK, 4 * u);
    p.word(t.name, tx, ty, "plain", cap, space, INK);
    if (!t.all && GetTickCount64() / 500 % 2 == 0) p.rect(tx + p.width(t.name, "plain", cap, space, t.caret) - 0.5f * u, ry + 15 * u, 2 * u, rh - 30 * u, INK);
    std::wstring n = std::to_wstring(t.name.size()), of = L"/ " + std::to_wstring(t.most); const float cy = ry + rh + 22 * u, c2 = 17 * u;
    p.word(n, x + 3 * u, cy, "plain", c2, space, WORD); p.word(of, x + 3 * u + p.width(n, "plain", c2, space) + 14 * u, cy, "plain", c2, space, GREY);
    p.word(t.empty, x + w - p.width(t.empty, "plain", c2, space), cy, "plain", c2, space, GREY);
    float left = p.hint(t.cancel, t.pad ? L"B" : L"ESC", x + w, cy + 74 * u, t.pad ? "btn_b" : 0);
    p.hint(t.save, t.pad ? L"A" : L"ENTER", left - 26 * u, cy + 74 * u, t.pad ? "btn_a" : 0);
}
}
