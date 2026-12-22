// RENAME with a free text. The game keeps a name as a 32-bit text label, never as text. So a typed name gets a label of ours
// (0x5AFC0001, 0x5AFC0002...: a new one each time, so that an older save keeps its own names), saved by the game like its own;
// the text is in saved_outfits_names.txt. The game finds every text with one function, called from two places: there we answer
// for our labels. (ViceHook's textLabelSet only replaces texts the game already has: a new label stayed blank.)
// The RENAME button (script "shared", g_ren in sites.h) asks us through a native instead of opening the list of ready-made names:
//   REN_ASK, then the character, then the item of the row: opens the box; REN_WAIT, every 100 ms: still open?; REN_DRAW: redraw?
#pragma once
#include "input_shield.h"
#include "style.h"
#include <vector>
#include <string>
namespace ren {
static const u32 KEY = 0x5AFC0000, GENERIC = 0xCBE62F7C;  // GENERIC: "Outfit", shown with the number + 1
static const int MAXLEN = 24;
static const u64 R_SETNAME = 0x27C4DA0, R_SETNUM = 0x27C4F50;  // (character, slot, value)
static const u8 S_SET[7] = {0x56,0x57,0x53,0x85,0xC9,0x0F,0x84};
typedef void (*SetCase)(u32, u32, u32);
typedef void (*KeyFn)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);
static struct {
    void (*scriptRegister)(HMODULE, void (*)()); void (*scriptWait)(DWORD); void (*keyboardHandlerRegister)(KeyFn); void (*blockGameInput)(uint32_t);
    void (*drawRect)(float, float, float, float, uint32_t); void (*drawText)(const char*, float, float, float, uint32_t, int); float (*getTextWidth)(const char*, float);
    int (*textLabelGet)(uint32_t, char*, int);
    void (*release)();  // only through VISE: gives the keys back
} V;
bool g_on = true; static HMODULE g_self = 0;
static volatile LONG g_ready = 0;

// ---- names file ----
struct Name { u32 key; std::string text; };
static std::vector<Name> g_names; static u32 g_next = KEY + 1;
static std::string utf8(const std::wstring& w) { char b[256]; int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), b, 255, 0, 0); return std::string(b, std::max(0, n)); }
static std::wstring wide(const std::string& s) { wchar_t b[256]; int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), b, 255); return std::wstring(b, std::max(0, n)); }
static bool allowed(wchar_t c) { return c >= 32 && c != 127 && !(c >= 0x80 && c < 0xA0) && !(c >= 0xD800 && c < 0xE000) && c < 0xFFF0 && !wcschr(L"~<>{}\\%", c); }  // the rest could be read as formatting
static std::wstring clean(std::wstring w) {
    std::wstring r; for (wchar_t c : w) if (allowed(c) && r.size() < MAXLEN) r += c;
    while (!r.empty() && r.back() == L' ') r.pop_back(); while (!r.empty() && r[0] == L' ') r.erase(0, 1); return r;
}
static void file(char* f) { snprintf(f, MAX_PATH, "%ssaved_outfits_names.txt", g_dir); }
static void load() {
    char f[MAX_PATH], l[600]; file(f); FILE* i = fopen(f, "rb"); if (!i) return;
    while (fgets(l, sizeof l, i)) {
        u32 k; int at = 0; if (sscanf(l, "%8x=%n", &k, &at) != 1 || !at || (k & 0xFFFF0000) != KEY) continue;
        l[strcspn(l, "\r\n")] = 0; std::wstring t = clean(wide(l + at)); if (t.empty()) continue;
        g_names.push_back({k, utf8(t)}); g_next = std::max(g_next, k + 1);
    }
    fclose(i); say("rename: %d names in saved_outfits_names.txt", (int)g_names.size());
}
static const char* find(u32 key) { for (size_t i = g_names.size(); i--;) if (g_names[i].key == key) return g_names[i].text.c_str(); return 0; }
static bool save(u32 key, const std::string& t) {
    char f[MAX_PATH]; file(f); bool fresh = GetFileAttributesA(f) == INVALID_FILE_ATTRIBUTES; FILE* o = fopen(f, "ab"); if (!o) return false;
    if (fresh) fprintf(o, "# More Saved Outfits and Rename: the names you typed. The save game only holds the number: keep this file with your saves.\r\n");
    bool ok = fprintf(o, "%08X=%s\r\n", key, t.c_str()) > 0; return fclose(o) == 0 && ok;
}

// ---- texts, as the game's own text table gives them: { functions, words } ----
static const u64 R_TEXT = 0x37580D0, R_TEXT_AT[2] = {0xC3F5FB, 0x375D28C}, R_TEXT_VT = 0x6501A20, R_TEXT_WORDS = 0x3756770;  // [0]: menus, [1]: scripts
struct Text { void* vt; const char* words; };
static Text* volatile g_texts[0x10000]; static bool g_hooked = false;  // never freed: the menus keep the pointers
static volatile LONG g_shown[2] = {0, 0}; static volatile LONG g_last = 0;
typedef Text* (*FindText)(u64*, u32, u8, u64*);
template <int K> static Text* my_text(u64* ref, u32 key, u8 exact, u64* held) {
    Text* r = ((FindText)(g_game + R_TEXT))(ref, key, exact, held);
    if (!r && (key & 0xFFFF0000) == KEY && (r = g_texts[key & 0xFFFF])) { InterlockedIncrement(&g_shown[K]); g_last = (LONG)key; }
    return r;
}
static void give(u32 key, const char* words) {
    Text* t = new Text{g_game + R_TEXT_VT, _strdup(words)};
    InterlockedExchangePointer((void* volatile*)&g_texts[key & 0xFFFF], t);
}
static bool hook_texts() {
    __try {
        if (!g_page || !is_call(R_TEXT_AT[0], R_TEXT) || !is_call(R_TEXT_AT[1], R_TEXT) || *(u8**)(g_game + R_TEXT_VT + 8) != g_game + R_TEXT_WORDS) return false;
        void* f[2] = {(void*)my_text<0>, (void*)my_text<1>}; const u8 j[6] = {0xFF, 0x25, 0, 0, 0, 0}; long long d[2];
        for (int k = 0; k < 2; k++) { u8* s = g_page + 208 + 16 * k; memcpy(s, j, 6); memcpy(s + 6, &f[k], 8); d[k] = s - (g_game + R_TEXT_AT[k] + 5); if (d[k] > 0x7FFFFFFFLL || d[k] < -0x7FFFFFFFLL) return false; }
        FlushInstructionCache(GetCurrentProcess(), g_page, 256);
        for (int k = 0; k < 2; k++) {
            u8* c = g_game + R_TEXT_AT[k]; DWORD old; if (!VirtualProtect(c, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
            InterlockedExchange((LONG*)(c + 1), (LONG)d[k]); VirtualProtect(c, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 5);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool texts_ok() {  // both calls still lead to our stubs. (ViceHook's textLabelGet does not go through them: no use asking it.)
    for (int k = 0; k < 2; k++) {
        const u8* c = g_game + R_TEXT_AT[k]; u8 b[5]; int d; if (!peek(c, b, 5)) return false; memcpy(&d, b + 1, 4);
        if (b[0] != 0xE8 || c + 5 + d != g_page + 208 + 16 * k) return false;
    }
    return true;
}

// ---- the engine's storage ----
struct Case { u32 slot, outfit, name, number; };
static Case* cases(u32 who, int* n) {
    u8* e = *(u8**)(g_game + R_STORE); u16 c = *(u16*)(g_game + R_STORE + 8); if (!e || c > 16) return 0;
    for (int i = 0; i < c; i++, e += 0x948) if (*(u32*)e == who) { *n = *(u16*)(e + 0x18); return *n <= 256 ? *(Case**)(e + 0x10) : 0; }
    return 0;
}
static Case* one(u32 who, u32 slot) { int n; Case* c = cases(who, &n); for (int i = 0; c && i < n; i++) if (c[i].slot == slot) return &c[i]; return 0; }
static bool used(u32* k, int* n, int cap) {  // every label of ours in the storage
    *n = 0;
    __try { static const u32 W[2] = {0x072B3FF4, 0xD058819F}; for (u32 w : W) { int m; Case* c = cases(w, &m); for (int i = 0; c && i < m; i++) if ((c[i].name & 0xFFFF0000) == KEY && *n < cap) k[(*n)++] = c[i].name; } return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// ---- box: opened and read on the game's side, drawn and typed in on ViceHook's ----
enum { CLOSED, ASKED, OPEN, READY, CANCEL };
static volatile LONG g_state = CLOSED, g_draw = 0; static volatile LONG64 g_poll = 0;
static u32 g_who = 0, g_slot = 0, g_was = 0, g_new = 0;
static SRWLOCK g_edit = SRWLOCK_INIT;  // the text: typed, drawn and read on different threads
struct Edit { Edit() { AcquireSRWLockExclusive(&g_edit); } ~Edit() { ReleaseSRWLockExclusive(&g_edit); } };
static std::wstring g_text; static size_t g_caret = 0; static bool g_all = false; static wchar_t g_dead = 0; static bool g_fresh[256];

static bool open(u32 who, u32 item) {  // game thread: RENAME pressed
    if (!g_ready || g_state != CLOSED || !g_db) return false;
    if (vs::g_use && !vs::alive()) { say("rename: VISE does not draw or run right now, box not opened"); return false; }
    __try {
        u8* m = my_find(g_db, item); if (!m || *(u32*)(m + 0xC) != TYPE_OUTFIT) { say("rename: %08X is not a saved outfit", item); return false; }
        u32 slot = *(u32*)(m + 0x28); Case* c = one(who, slot);
        if (!c || !c->name) { say("rename: nothing saved in %08X of %08X", slot, who); return false; }
        g_who = who; g_slot = slot; g_was = c->name;
    } __except (EXCEPTION_EXECUTE_HANDLER) { say("rename: error while opening"); return false; }
    g_draw = 0; g_poll = GetTickCount64(); InterlockedExchange(&g_state, ASKED); return true;
}
static void apply() {  // game thread
    __try {
        Case* c = one(g_who, g_slot); if (!c || !c->name) { say("rename: the outfit is gone"); return; }
        u32 num = 0;
        if (g_new == GENERIC) {  // first free number, as the game does
            int n; Case* a = cases(g_who, &n); u64 bits = 0;
            for (int i = 0; i < n; i++) if (a + i != c && a[i].name == GENERIC && a[i].number < 64) bits |= 1ull << a[i].number;
            while (num < 63 && (bits >> num & 1)) num++;
        }
        ((SetCase)(g_game + R_SETNUM))(g_who, g_slot, num); ((SetCase)(g_game + R_SETNAME))(g_who, g_slot, g_new);
        g_draw = c->name == g_new; say("rename: %08X %08X, name %08X -> %08X number %u%s", g_who, g_slot, g_was, g_new, num, g_draw ? "" : " NOT TAKEN");
    } __except (EXCEPTION_EXECUTE_HANDLER) { say("rename: error while writing the name"); }
}
static bool ask(u32 id, u8* out) {  // every call of the native goes through here; true = it was for us
    static DWORD thread = 0; static int step = 0; static u32 who = 0;
    if (id == REN_ASK) { thread = GetCurrentThreadId(); step = 1; *out = 0; return true; }
    if (id == REN_WAIT) {
        step = 0; g_poll = GetTickCount64(); LONG s = g_state;
        if (vs::g_use && (s == ASKED || s == OPEN) && !vs::alive()) { say("rename: VISE stopped, box closed"); InterlockedExchange(&g_state, CLOSED); s = CLOSED; vs::release(); shield::down(); }  // never leave the game waiting
        if (s == READY) { apply(); InterlockedExchange(&g_state, CLOSED); } else if (s == CANCEL) InterlockedExchange(&g_state, CLOSED);
        *out = s == ASKED || s == OPEN; return true;
    }
    if (id == REN_DRAW) { *out = (u8)InterlockedExchange(&g_draw, 0); return true; }
    if (!step || thread != GetCurrentThreadId()) return false;
    if (step == 1) { who = id; step = 2; *out = 0; } else { step = 0; *out = open(who, id); }
    return true;
}

static void insert(wchar_t c) {
    if (!allowed(c)) return;
    if (g_all) { g_text.clear(); g_caret = 0; g_all = false; }
    if (g_text.size() < MAXLEN) g_text.insert(g_caret++, 1, c);
}
static HKL layout() { HWND w = GetForegroundWindow(); return GetKeyboardLayout(w ? GetWindowThreadProcessId(w, 0) : 0); }
#ifndef REN_LAYOUT  // the tests give their own
#define REN_LAYOUT layout
#endif
static u32 g_mods = 0;  // Shift, Ctrl and Alt as VISE gives them with the key
static void type(DWORD vk, BYTE scan) {  // with the player's own layout, accents included
    u8 st[256] = {0}; auto held = [&](int k) { if (GetAsyncKeyState(k) < 0) st[k] = 0x80; };
    for (int k : {VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU, VK_LMENU, VK_RMENU}) held(k);
    if (g_mods & VISE_KEY_MOD_SHIFT) st[VK_SHIFT] = 0x80; if (g_mods & VISE_KEY_MOD_CTRL) st[VK_CONTROL] = 0x80; if (g_mods & VISE_KEY_MOD_ALT) st[VK_MENU] = 0x80;
    if (GetKeyState(VK_CAPITAL) & 1) st[VK_CAPITAL] = 1;
    HKL kl = REN_LAYOUT();
    wchar_t o[8]; int n = ToUnicodeEx(vk, scan, st, o, 8, 4, kl);  // 4: does not touch the keyboard's own state
    static const wchar_t D[] = L"^\x00A8`\x00B4~\x02C6\x02DC'\"", M[] = L"\x0302\x0308\x0300\x0301\x0303\x0302\x0303\x0301\x0308";  // the last two: US-International
    // The game's own window translates the key before we see it: Windows then has the ^ waiting already and gives it twice.
    if (n < 0 || (n == 2 && o[0] == o[1] && wcschr(D, o[0]))) { if (g_dead) { insert(g_dead); insert(o[0]); g_dead = 0; } else g_dead = o[0]; return; }
    for (int i = 0; i < n; i++) {
        wchar_t c = o[i];
        if (g_dead) {  // ^ then e: one accented letter
            const wchar_t* p = wcschr(D, g_dead); wchar_t two[2] = {c, p ? M[p - D] : L'\0'}, r[4]; wchar_t d = g_dead; g_dead = 0;
            if ((d == L'\'' || d == L'"') && !wcschr(L"aeiouyAEIOUY", c)) {  // US-International: Lucia's keeps its 's, 'c is a c with a cedilla
                if (d == L'\'' && (c == L'c' || c == L'C')) { insert(c == L'c' ? L'\x00E7' : L'\x00C7'); continue; }
                p = 0;
            }
            if (p && c != L' ' && FoldStringW(MAP_PRECOMPOSED, two, 2, r, 4) == 1 && r[0] < 0x180) { insert(r[0]); continue; }
            insert(d == 0x02C6 ? L'^' : d); if (c == L' ') continue;
        }
        insert(c);
    }
}
// Ctrl+V: the first line of the clipboard. Read before the text is locked: another program may take its time to give it.
static std::wstring clipboard() {
    std::wstring r; if (!OpenClipboard(0)) return r;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) { r.assign(p, wcsnlen(p, std::min<size_t>(GlobalSize(h) / 2, 1000))); GlobalUnlock(h); }
    CloseClipboard(); return r;
}
#ifndef REN_CLIPBOARD  // the tests give their own
#define REN_CLIPBOARD clipboard
#endif
static void paste(std::wstring t) {
    t.erase(0, t.find_first_not_of(L" \t\r\n")); t.resize(std::min(t.size(), t.find_first_of(L"\r\n"))); if (t.empty()) return;
    wchar_t b[1100]; int n = FoldStringW(MAP_PRECOMPOSED, t.c_str(), (int)t.size(), b, 1100); if (n > 0) t.assign(b, n);  // e + accent: one letter
    g_dead = 0; for (wchar_t c : t) insert(c == L'\t' ? L' ' : c);
}
static int g_done = 0;  // 1 = Enter or A, 2 = Esc or B

// ---- controller: A and B, read with XInput (VISE only gives the keyboard) ----
struct Pad { u32 packet; u16 buttons; u8 lt, rt; short stick[4]; };  // XINPUT_STATE
static const u16 PAD_A = 0x1000, PAD_B = 0x2000;
static volatile LONG g_pad = 0;  // the box shows the controller's buttons: it was used last
static bool pad(Pad* p) {  // p: zeros; game thread; false: no controller, or another window is in front
    typedef DWORD (WINAPI* Get)(DWORD, Pad*); static Get get = 0; static bool asked = false, there[4] = {false}; static ULONGLONG next = 0;
    if (!asked) { asked = true; if (HMODULE x = LoadLibraryW(L"xinput1_4.dll")) get = (Get)GetProcAddress(x, "XInputGetState"); }
    DWORD in_front = 0; GetWindowThreadProcessId(GetForegroundWindow(), &in_front); if (!get || in_front != GetCurrentProcessId()) return false;
    ULONGLONG now = GetTickCount64(); bool look = now >= next, any = false; if (look) next = now + 1000;  // asking for one that is not there is slow
    for (int i = 0; i < 4; i++) {  // all of them together: a second one may be the player's
        Pad q = {}; if (!there[i] && !look) continue;
        there[i] = !get(i, &q); if (!there[i]) continue;
        any = true; p->buttons |= q.buttons; p->lt = std::max(p->lt, q.lt); p->rt = std::max(p->rt, q.rt);
        for (int k = 0; k < 4; k++) if (abs(q.stick[k]) > abs(p->stick[k])) p->stick[k] = q.stick[k];
    }
    return any;
}
#ifndef REN_PAD  // the tests give their own
#define REN_PAD pad
#endif
static bool pad_held() { Pad p = {}; return REN_PAD(&p) && (p.buttons & (PAD_A | PAD_B)); }
static void pad_step(bool opening) {  // game thread, while the box is open
    static u16 before = 0; Pad p = {}; if (!REN_PAD(&p)) { before = 0xFFFF; if (opening) g_pad = 0; return; }
    bool used = p.buttons || p.lt > 60 || p.rt > 60; for (short v : p.stick) used |= v > 16000 || v < -16000;
    if (opening) {  // opened with the controller? A button is still down, or the keyboard and mouse were quiet
        LASTINPUTINFO l = {sizeof l, 0}; g_pad = used || (GetLastInputInfo(&l) && GetTickCount() - l.dwTime > 1000); before = p.buttons; return;
    }
    if (used) g_pad = 1;
    u16 fresh = p.buttons & ~before; before = p.buttons;  // not the button that opened the box
    Edit lock; if (!g_done && (fresh & (PAD_A | PAD_B))) g_done = fresh & PAD_B ? 2 : 1;
}
static void on_key(DWORD vk, WORD, BYTE scan, BOOL, BOOL, BOOL was, BOOL up) {
    if (g_state != OPEN || vk > 255) return;
    auto held = [](int k, u32 m) { return (g_mods & m) || GetAsyncKeyState(k) < 0; };
    bool v = vk == 'V' && !up && !was && held(VK_CONTROL, VISE_KEY_MOD_CTRL) && !held(VK_MENU, VISE_KEY_MOD_ALT); std::wstring clip; if (v) clip = REN_CLIPBOARD();
    Edit lock;
    if (up) { g_fresh[vk] = false; return; }
    if (!was) g_fresh[vk] = true;
    if (!(vk >= 0xC3 && vk <= 0xDA)) g_pad = 0;
    if (!g_fresh[vk] || g_done) return;  // held since before the box opened (the RENAME key itself)
    if (v) { paste(clip); return; }
    switch (vk) {
        case VK_RETURN: case VK_GAMEPAD_A: g_done = 1; return;
        case VK_ESCAPE: case VK_GAMEPAD_B: g_done = 2; return;
        case VK_BACK: if (g_all) { g_text.clear(); g_caret = 0; } else if (g_caret) g_text.erase(--g_caret, 1); g_all = false; g_dead = 0; return;
        case VK_DELETE: if (g_all) { g_text.clear(); g_caret = 0; } else if (g_caret < g_text.size()) g_text.erase(g_caret, 1); g_all = false; return;
        case VK_LEFT: if (g_all) g_caret = 0; else if (g_caret) g_caret--; g_all = false; return;
        case VK_RIGHT: if (g_all) g_caret = g_text.size(); else if (g_caret < g_text.size()) g_caret++; g_all = false; return;
        case VK_HOME: case VK_UP: g_caret = 0; g_all = false; return;
        case VK_END: case VK_DOWN: g_caret = g_text.size(); g_all = false; return;
        case VK_TAB: return;
    }
    if (vk < 0xC3 || vk > 0xDA) type(vk, scan);  // not the pad's buttons
}
// The box in the game's language (UTF-8, as bytes); English for the languages not listed.
struct Words { const char *code, *title, *enter, *save, *esc, *cancel, *empty; };
static const Words WORDS[] = {
    {"en", "RENAME OUTFIT", "ENTER", "Save", "ESC", "Cancel", "Empty = Outfit 1, 2, 3..."},
    {"fr", "RENOMMER LA TENUE", "ENTR\xC3\x89" "E", "Enregistrer", "\xC3\x89" "CHAP", "Annuler", "Vide = nom par d\xC3\xA9" "faut"},
    {"de", "OUTFIT UMBENENNEN", "EINGABE", "Speichern", "ESC", "Abbrechen", "Leer = Standardname"},
    {"it", "RINOMINA COMPLETO", "INVIO", "Salva", "ESC", "Annulla", "Vuoto = nome predefinito"},
    {"es", "CAMBIAR NOMBRE DEL CONJUNTO", "INTRO", "Guardar", "ESC", "Cancelar", "Vac\xC3\xADo = nombre predeterminado"},
    {"mx", "CAMBIAR NOMBRE DEL CONJUNTO", "INTRO", "Guardar", "ESC", "Cancelar", "Vac\xC3\xADo = nombre predeterminado"},
    {"pt", "RENOMEAR TRAJE", "ENTER", "Salvar", "ESC", "Cancelar", "Vazio = nome padr\xC3\xA3o"},
};
static const Words* volatile g_words = WORDS;
static void language() {  // game thread: the game gives the joaat of a code, "fr" or "fr-fr"
    u64 v = 0; if (!vs::native(vs::N_LANGUAGE, 0, 0, &v)) return;
    const Words* found = WORDS;
    for (auto& w : WORDS) for (const char* end : {"", "-fr", "-de", "-it", "-es", "-mx", "-br", "-pt"}) if ((u32)v == vs::joaat((std::string(w.code) + end).c_str())) found = &w;
    g_words = found;
}
static void draw() {
    std::wstring g_text; size_t g_caret; bool g_all; { Edit lock; g_text = ren::g_text; g_caret = ren::g_caret; g_all = ren::g_all; }  // a copy
    static const float X = 0.32f, W = 0.36f, Y = 0.38f, S = 0.030f;
    V.drawRect(0, 0, 1, 1, 0x00000070); V.drawRect(X, Y, W, 0.205f, 0x101014F2); V.drawRect(X, Y, W, 0.004f, 0xF2709CFF);
    const Words* w = g_words; V.drawText(w->title, X + 0.014f, Y + 0.020f, 0.024f, 0xFFFFFFFF, 0);
    char n[16]; snprintf(n, sizeof n, "%d/%d", (int)g_text.size(), MAXLEN); V.drawText(n, X + W - 0.014f, Y + 0.022f, 0.020f, 0xA0A0A8FF, 2);
    const float fx = X + 0.014f, fy = Y + 0.066f, fh = 0.056f, tx = fx + 0.008f, ty = fy + 0.012f;
    V.drawRect(fx, fy, W - 0.028f, fh, 0x2A2A32FF);
    std::string t = utf8(g_text), l = utf8(g_text.substr(0, g_caret));
    // a mark after the text: its own width is taken off, as trailing spaces are not always measured
    auto width = [](const std::string& s) { return s.empty() ? 0.0f : V.getTextWidth((s + "|").c_str(), S) - V.getTextWidth("|", S); };
    if (g_all && !t.empty()) V.drawRect(tx - 0.002f, fy + 0.008f, width(t) + 0.004f, fh - 0.016f, 0xF2709CA0);
    V.drawText(t.c_str(), tx, ty, S, 0xFFFFFFFF, 0);
    if (!g_all && GetTickCount64() / 500 % 2 == 0) V.drawRect(tx + width(l), fy + 0.010f, 0.0012f, fh - 0.020f, 0xFFFFFFFF);
    char help[200]; snprintf(help, sizeof help, "%s  %s      %s  %s      %s", g_pad ? "A" : w->enter, w->save, g_pad ? "B" : w->esc, w->cancel, w->empty);
    float hs = 0.019f, hw = V.getTextWidth(help, hs); if (hw > W - 0.028f) hs *= (W - 0.028f) / hw;  // never wider than the box
    V.drawText(help, X + W / 2, Y + 0.152f, hs, 0xC8C8D0FF, 1);
}

// Worker thread: a label of ours in the storage without a text (names file lost) reads "Outfit", not a blank row.
static void missing() {
    if (!g_hooked) return;
    u32 k[128]; int n; if (used(k, &n, 128)) for (int i = 0; i < n; i++) if (!g_texts[k[i] & 0xFFFF]) { give(k[i], "Outfit"); say("rename: %08X is missing from the names file, shown as \"Outfit\"", k[i]); }
    static bool told[2] = {false, false};
    for (int i = 0; i < 2; i++) if (g_shown[i] && !told[i]) { told[i] = true; say("rename: %s asked for a name of ours (%08X)", i ? "a script" : "a menu", g_last); }
}
static bool label_exists(u32 k) { char b[16]; return V.textLabelGet(k, b, sizeof b) > 0; }
static void begin() {
    char b[256] = ""; const char* t = find(g_was); if (!t && g_was != GENERIC && V.textLabelGet(g_was, b, sizeof b) > 0) t = b;
    { Edit lock; g_dead = 0; g_done = 0; memset(g_fresh, 0, sizeof g_fresh); g_text = t ? clean(wide(t)) : L""; g_caret = g_text.size(); g_all = !g_text.empty(); }
    pad_step(true); shield::hold(300); int n = shield::up(g_game); say("rename: box opened, %d input functions held", n);
    InterlockedExchange(&g_state, OPEN);
}
static void finish() {
    std::wstring t; { Edit lock; t = clean(g_text); } std::string u = utf8(t); const char* old = find(g_was);
    if (g_done == 2 || (old && u == old)) { g_done = 0; InterlockedExchange(&g_state, CANCEL); return; }
    if (t.empty()) g_new = GENERIC;
    else {
        u32 held[128]; int n = 0; if (g_game && used(held, &n, 128)) for (int i = 0; i < n; i++) g_next = std::max(g_next, held[i] + 1);  // even if the names file was lost
        while ((g_next & 0xFFFF0000) == KEY && label_exists(g_next)) g_next++;  // a text of the game, by chance
        if ((g_next & 0xFFFF0000) != KEY || !save(g_next, u)) { say("rename: could not save the name, nothing changed"); g_done = 0; InterlockedExchange(&g_state, CANCEL); return; }
        g_new = g_next++; g_names.push_back({g_new, u}); give(g_new, u.c_str());
        say("rename: text of %08X ready%s", g_new, texts_ok() ? "" : ": UNEXPECTED, the game no longer asks the plugin for texts (another mod?)");
    }
    g_done = 0; if (g_state == OPEN) InterlockedExchange(&g_state, READY);
}
static void tick() {
    static ULONGLONG close = 0; static bool held = false; LONG s = g_state; ULONGLONG now = GetTickCount64();
    if (!g_ready) {  // ready once the game answers for one of its own names
        static ULONGLONG last = 0, t0 = now; static bool told = false; if (now - last < 1000) return; last = now;
        if (g_game && label_exists(0xA1C4C511) && label_exists(0x740DD39B)) { g_ready = 1; say("rename: ready"); }
        else if (!told && now - t0 > 300000) { told = true; say("rename: the game's texts are not readable: RENAME stays as it was"); }
        return;
    }
    if (s == ASKED) { begin(); s = OPEN; held = true; }
    if (s != CLOSED && now - (ULONGLONG)g_poll > 5000) { say("rename: the menu is gone, box closed"); InterlockedExchange(&g_state, CLOSED); s = CLOSED; }
    if (s == OPEN) pad_step(false);
    if (s == OPEN && g_done) { finish(); s = g_state; }
    if (s == OPEN && !vs::g_use) draw();  // through VISE: on_hud
    if (s != CLOSED) close = now;
    if (!held) return;
    // the game gets its keys back once Enter / Esc, or A / B, is up again (1.5 s at most)
    bool down = pad_held(); for (int k : {VK_RETURN, VK_ESCAPE, VK_LBUTTON}) down |= GetAsyncKeyState(k) < 0;
    if (s != CLOSED || now - close < 200 || (down && now - close < 1500)) { V.blockGameInput(1 | 2 | 4); shield::hold(150); }
    else { held = false; if (V.release) V.release(); shield::down(); }
}
static void safe_tick() { __try { tick(); } __except (EXCEPTION_EXECUTE_HANDLER) { static int n = 0; if (n++ < 5) say("rename: error in the box"); InterlockedExchange(&g_state, CLOSED); } }
static void main_loop() {
    V.keyboardHandlerRegister(on_key);
    for (;;) { safe_tick(); V.scriptWait(0); }
}

// ---- through VISE ----
static void VISE_CALL on_tick(void*, double) {
    ULONGLONG now = GetTickCount64(); InterlockedExchange64(&vs::g_ticked, (LONG64)now);
    static ULONGLONG last = 0; if (now - last > 5000) { last = now; language(); }  // also when the box goes through ViceHook
    if (vs::g_use) { safe_tick(); if (g_ready) style::ask(); }
}
static void VISE_CALL on_hud(void*, const vise_draw_api_v1* d) {
    if (!d || d->size < vs::DRAW_NEEDS || d->viewport_width < 1 || d->viewport_height < 1) return;
    InterlockedExchange64(&vs::g_drawn, (LONG64)GetTickCount64());
    if (g_state != OPEN) return;
    style::Text t; { Edit lock; t.name = g_text; t.caret = g_caret; t.all = g_all; }  // a copy
    const Words* w = g_words; auto caps = [](const char* s) { std::wstring o = wide(s); for (wchar_t& c : o) c = towupper(c); return o; };
    t.title = wide(w->title); t.save = caps(w->save); t.cancel = caps(w->cancel); t.empty = wide(w->empty); t.most = MAXLEN; t.pad = g_pad != 0;
    style::box(d, t);
}
static void VISE_CALL on_vise_key(void*, uint32_t vk, int32_t down, uint32_t mods) {
    if (vk > 255) return;
    g_mods = mods; on_key(vk, 1, (BYTE)MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, REN_LAYOUT()), FALSE, (mods & VISE_KEY_MOD_ALT) != 0, !down || (mods & VISE_KEY_MOD_REPEAT), !down);
}
static void vise_stop() {  // VISE is about to forget our callbacks; the hooks stay
    const vise_host_api_v1* h = vs::g_host; if (!h) return;
    if (vs::g_use) { g_ready = 0; InterlockedExchange(&g_state, CLOSED); vs::release(); shield::down(); }
    if (vs::g_hud.id) h->unregister_hud(h->ctx, vs::g_hud); if (vs::g_key.id) h->unregister_key(h->ctx, vs::g_key); if (vs::g_tick.id) h->unregister_tick(h->ctx, vs::g_tick);
    vs::g_hud = vs::g_key = vs::g_tick = {0, 0}; InterlockedExchange(&vs::g_use, 0); vs::g_host = 0;
}
static bool vise_start() {
    const vise_host_api_v1* h = 0; for (int t = 0; t < 100 && !(h = vs::g_host) && GetModuleHandleW(L"vise_core.dll"); t++) Sleep(50);  // VISE calls vise_plugin_init right after loading us
    if (!h || !vs::g_tick.id) return false;
    V.textLabelGet = vs::text; V.blockGameInput = vs::block; V.release = vs::release;
    vise_status_t a = h->register_hud(h->ctx, on_hud, 0, &vs::g_hud), b = h->register_key(h->ctx, on_vise_key, 0, &vs::g_key);
    if (!a && !b) { InterlockedExchange(&vs::g_use, 1); return true; }
    say("rename: VISE refused (drawing %d, keys %d)", a, b);
    if (!a) h->unregister_hud(h->ctx, vs::g_hud); if (!b) h->unregister_key(h->ctx, vs::g_key); vs::g_hud = vs::g_key = {0, 0};
    return false;
}
static void start(HMODULE vh) {
    load(); g_hooked = hook_texts();  // first of all: names already typed must show, even with rename=0
    if (!g_hooked) { say("rename: text search not as expected (other game version, or another mod): RENAME stays as it was"); return; }
    for (auto& n : g_names) give(n.key, n.text.c_str());
    if (!g_on) { say("rename: off (rename=0)"); return; }
    const char* miss = vh ? 0 : "ViceHook.dll";
#define GET(f) if (vh && !(*(void**)&V.f = (void*)GetProcAddress(vh, #f))) miss = #f
    GET(scriptRegister); GET(scriptWait); GET(keyboardHandlerRegister); GET(blockGameInput); GET(drawRect); GET(drawText); GET(getTextWidth); GET(textLabelGet);
#undef GET
    __try { if (memcmp(g_game + R_SETNAME, S_SET, 7) || memcmp(g_game + R_SETNUM, S_SET, 7)) { say("rename: engine code not as expected: RENAME stays as it was"); return; } }
    __except (EXCEPTION_EXECUTE_HANDLER) { say("rename: engine code not readable: RENAME stays as it was"); return; }
    if (!miss) { say("rename: box through ViceHook"); V.scriptRegister(g_self, main_loop); return; }
    if (vise_start()) say("rename: box through VISE (no %s in this ViceHook)", miss); else say("rename: no %s, and VISE cannot replace it: RENAME stays as it was", miss);
}
// Worker thread, all the time. base: script "shared", or 0. Like the slots, the button is only changed once it has been in memory,
// unchanged, for 5 seconds: writing while the game loads the script crashes it.
static void watch(u8* base, bool go) {
    static u8* was = 0; static int st = 0; static DWORD since = 0; static bool told = false;
    if (!base) { was = 0; return; }
    int x = look(base, g_ren); DWORD now = GetTickCount();
    if (base != was || x != st) { was = base; st = x; since = now; return; }
    if (x == 0 && !told && now - since > 10000) { told = true; say("rename: button not as expected (other game version, or another mod), left alone"); }
    if (x != 1 || !g_ready || !go || now - since < 5000) return;
    __try { put(base, g_ren); } __except (EXCEPTION_EXECUTE_HANDLER) { say("rename: button could not be changed"); }
    st = look(base, g_ren); since = now; say("rename: button changed: %s", st == 2 ? "checked OK" : "UNEXPECTED, read back differs");
}
}
