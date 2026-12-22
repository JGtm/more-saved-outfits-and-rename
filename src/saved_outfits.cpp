// More Saved Outfits and Rename: more than 10 saved outfits per character in the wardrobe, with the names you type.
// GTA VI v1.0.2.1, VISE plugin. MIT license, (c) 2026 Vausito.
//
// The game has 10 named slots for saved outfits. Two things are changed, in memory only (nothing is written to disk):
//  - engine: the list of outfit slots is refilled each time the characters' storage is built (start and save loading).
//    The one call to that fill function is redirected here: the original runs, then our slots are added. The engine then
//    creates, checks, saves and loads them like its own;
//  - scripts: the test "is this a saved outfit slot?" (17 copies in 4 scripts) also accepts our slots, and the loops over
//    the slot type hand out our slots. Scripts are changed once they have been in memory, unchanged, for 5 seconds.
//  - menu: each row of Saved Outfits is a catalogue item holding its slot. The game's one "find this item" function also
//    answers for our item ids (a copy of an original saved outfit item, with our slot), and the row lists of the two
//    wardrobes are extended in memory. "Save outfit" takes the first row whose slot is empty, so it needs the rows.
//    A row is only shown if the character owns its item: the three script natives that look an item up in an inventory
//    are answered, for our item ids only, with an original saved outfit item (the game gives those to both characters).
//  - RENAME: the button opens a box to type any name, instead of the list of ready-made names (rename.h).
// Settings: saved_outfits.txt. Names typed: saved_outfits_names.txt. Log: saved_outfits.log.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <algorithm>
#include "sites.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef unsigned long long u64;

static char g_dir[MAX_PATH], g_log[MAX_PATH];
static SRWLOCK g_lk = SRWLOCK_INIT;
static void say(const char* f, ...) {
    char b[700]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a);
    SYSTEMTIME t; GetLocalTime(&t);
    AcquireSRWLockExclusive(&g_lk);
    if (FILE* o = fopen(g_log, "a")) { fprintf(o, "%02d:%02d:%02d.%03d %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, b); fclose(o); }
    ReleaseSRWLockExclusive(&g_lk);
}
// Copies memory without ever raising an exception: false if any byte is not readable. A plain read under __try is not enough
// for memory that can go away: LMB and VODKA write every access violation to their log before __except sees it.
static bool peek(const void* src, void* dst, size_t n) { SIZE_T got = 0; return ReadProcessMemory(GetCurrentProcess(), src, dst, n, &got) && got == n; }
static u64 fnv(const u8* p, unsigned n) { u64 x = 0xcbf29ce484222325ULL; for (unsigned i = 0; i < n; i++) x = (x ^ p[i]) * 0x100000001b3ULL; return x; }

// ---- slots ----
static const u32 TEN[10] = {0x880274E1,0x9C0B9D3B,0x9DC7A0B3,0xB8A05664,0xCA6379EA,0xE251A9C6,0xFD375F91,0xFEFD631D,0x563E915A,0x6D89BEDC};
// The 21 other values of the slot type: in the loops, value v becomes SLOT_BASE | (v & 0xFFFF).
static const u32 OTHER[21] = {0x1116FCCB,0x13CBED55,0x1D58649E,0x2750D0B2,0x3DB5F65A,0x41E5E6B6,0x44A72B72,0x548503AA,0x5CED8CF1,0x5F255430,0x687CB981,
                              0x765D2DBE,0x85CFE63F,0x89DB5AEC,0x9D26590D,0xA1205245,0xA714BF1A,0xD7DCBFC1,0xE2C176D8,0xEBB951C3,0xFAD4D047};
static int g_total = 20, g_extra = 10;
static u32 g_new[21], g_limit = 0;  // our slots, ascending; the scripts accept SLOT_BASE .. SLOT_BASE + g_limit - 1

namespace ren { extern bool g_on; }
static void load_settings() {
    char f[MAX_PATH]; snprintf(f, sizeof f, "%ssaved_outfits.txt", g_dir);
    if (FILE* i = fopen(f, "r")) {
        char l[256]; while (fgets(l, sizeof l, i)) { int v; if (sscanf(l, " saved_outfits = %d", &v) == 1) g_total = v; if (sscanf(l, " rename = %d", &v) == 1) ren::g_on = v != 0; }
        fclose(i);
    } else if (FILE* o = fopen(f, "w")) {
        fprintf(o, "# More Saved Outfits and Rename: how many saved outfits each character can have (the game: 10). From 10 to 31.\n"
                   "# Restart the game after changing it.\n"
                   "# WARNING: if you lower it or remove the plugin, the outfits beyond the limit are lost at the next save.\n"
                   "saved_outfits=20\n"
                   "# 1: RENAME lets you type any name. 0: the game's own list of names.\n"
                   "rename=1\n");
        fclose(o);
    }
    g_total = std::min(31, std::max(10, g_total)); g_extra = g_total - 10;
    for (int i = 0; i < 21; i++) g_new[i] = SLOT_BASE | (OTHER[i] & 0xFFFF);
    std::sort(g_new, g_new + 21);
    g_limit = g_extra ? g_new[g_extra - 1] - SLOT_BASE + 1 : 0;
}

// ---- engine ----
struct SlotDef { u32 hash; u8 flag, pad[3]; };
struct SlotList { SlotDef* p; u16 n, cap; };
static const u64 R_CALL = 0x1C3654C, R_FILL = 0x5C46330, R_GROW = 0x1E3F240, R_LIST = 0x78ABA60, R_STORE = 0x78ABA10;
static const u8 S_CALL[5] = {0xE8,0xDF,0xFD,0x00,0x04};
static const u8 S_FILL[8] = {0x56,0x48,0x83,0xEC,0x20,0x48,0x8B,0x0D};
static const u8 S_GROW[16] = {0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xEC,0x78};
static u8* g_game = 0;
static volatile LONG g_fills = 0;

static void add_slots() {  // game thread, right after the game filled its list
    SlotList* l = (SlotList*)(g_game + R_LIST);
    u16 before = l->n;
    if (!l->p || before < 10 || before > 512) { say("engine: slot list looks wrong (%u), left alone", before); return; }
    if (before + g_extra > l->cap) ((void (*)(SlotList*, int, int))(g_game + R_GROW))(l, before + g_extra + 8, before);
    if (before + g_extra > l->cap) { say("engine: slot list could not grow, left alone"); return; }
    for (int i = 0; i < g_extra; i++) {  // sorted insert, as the engine uses a binary search
        int k = 0; while (k < l->n && l->p[k].hash < g_new[i]) k++;
        if (k < l->n && l->p[k].hash == g_new[i]) continue;
        memmove(l->p + k + 1, l->p + k, (l->n - k) * sizeof(SlotDef));
        l->p[k] = {g_new[i], 0, {0, 0, 0}}; l->n++;
    }
    say("engine: slot list filled, %u -> %u slots", before, l->n);
}
static void my_fill() {
    ((void (*)())(g_game + R_FILL))();
    __try { add_slots(); } __except (EXCEPTION_EXECUTE_HANDLER) { say("engine: error while adding slots"); }
    InterlockedIncrement(&g_fills);
}
// ---- menu rows ----
static const u32 ITEM_BASE = 0x5AFD0000;  // our item ids: ITEM_BASE | (slot & 0xFFFF); in no game catalogue
static const u32 ITEMS[10] = {0x08BD7232,0x1B501757,0x698933EC,0x5B4B9771,0x4CD67A87,0x3EAFDE3A,0xB20AC4EE,0xA518AB0A,0x967E0DD5,0x4C28756B};  // the game's rows, in order
static const u64 R_ITEM = 0xB1ED80;  // u8* find_item(database, id): the 0x60 byte item, or 0
static const u8 S_ITEM[11] = {0x56,0x57,0x48,0x83,0xEC,0x28,0x89,0xD6,0x48,0x89,0xCF};
static const u32 TYPE_OUTFIT = 0x857A36BB;
typedef u8* (*FindItem)(void*, u32);
static FindItem g_find = 0;
alignas(16) static u8 g_item[21][0x60];
static volatile LONG g_asked = 0;
static void* volatile g_db = 0;  // the item database, as the game gives it
static u8* my_find(void* db, u32 id) {
    if (db && !g_db && g_find(db, ITEMS[0])) g_db = db;
    if ((id & 0xFFFF0000) != ITEM_BASE) return g_find(db, id);
    for (int i = 0; i < g_extra; i++) if ((g_new[i] & 0xFFFF) == (id & 0xFFFF)) {
        u8* m = g_find(db, ITEMS[i % 10]);  // same type, tags and texts as an original row
        if (!m || *(u32*)(m + 0xC) != TYPE_OUTFIT) return 0;
        u8 r[0x60]; memcpy(r, m, 0x60);
        *(u32*)(r + 8) = id; *(u32*)(r + 0x28) = g_new[i];
        if (memcmp(g_item[i], r, 0x60)) memcpy(g_item[i], r, 0x60);
        InterlockedExchange(&g_asked, 1);
        return g_item[i];
    }
    return g_find(db, id);  // a game item that happens to start like ours
}

// Does the character own the item? Same functions as the game, called with an original item in place of ours.
static const u64 R_OWN[3] = {0x3E8A238, 0x3E89D2B, 0x3E8A84E};  // the calls in the natives: guid of an item, filtered list, count
static const u8 S_OWN[3][5] = {{0xE8,0x73,0xDF,0x01,0x00}, {0xE8,0xA0,0x1E,0x02,0x00}, {0xE8,0x8D,0xCD,0x01,0x00}};
static const u64 R_GUID = 0x3EA81B0, R_LIST_OF = 0x3EABBD0, R_COUNT = 0x3EA75E0;
typedef u8 (*GuidOf)(u32, void*, u32, u32, void*); typedef int (*ListOf)(u32, u8*, int*); typedef u64 (*CountOf)(u32, u32, u8);
static volatile LONG g_own[3][2];  // for the log: asked, answered yes
static int ours(u32 id) {
    if ((id & 0xFFFF0000) == ITEM_BASE) for (int i = 0; i < g_extra; i++) if ((g_new[i] & 0xFFFF) == (id & 0xFFFF)) return i;
    return -1;
}
static u32 owned(u32 inv, int i) {  // an original item this character has
    for (int j = 0; j < 10; j++) if (((CountOf)(g_game + R_COUNT))(inv, ITEMS[(i + j) % 10], 0)) return ITEMS[(i + j) % 10];
    return ITEMS[i % 10];
}
static u8 my_guid(u32 inv, void* parent, u32 item, u32 slot, void* out) {
    int i = ours(item); GuidOf f = (GuidOf)(g_game + R_GUID);
    if (i < 0) return f(inv, parent, item, slot, out);
    u8 r = f(inv, parent, owned(inv, i), slot, out);
    InterlockedIncrement(&g_own[0][0]); if (r) InterlockedIncrement(&g_own[0][1]);
    return r;
}
static int my_list(u32 inv, u8* filter, int* n) {
    ListOf f = (ListOf)(g_game + R_LIST_OF); int i = filter ? ours(*(u32*)(filter + 4)) : -1;
    if (i < 0) return f(inv, filter, n);
    u32 id = *(u32*)(filter + 4); *(u32*)(filter + 4) = owned(inv, i);
    int r = f(inv, filter, n); *(u32*)(filter + 4) = id;
    InterlockedIncrement(&g_own[1][0]); if (n && *n > 0) InterlockedIncrement(&g_own[1][1]);
    return r;
}
static u64 my_count(u32 inv, u32 item, u8 all) {
    int i = ours(item); CountOf f = (CountOf)(g_game + R_COUNT);
    if (i < 0) return f(inv, item, all);
    u64 r = f(inv, owned(inv, i), all);
    InterlockedIncrement(&g_own[2][0]); if (r) InterlockedIncrement(&g_own[2][1]);
    return r;
}

// Is the item known, visible, unlocked, new...? The game asks its unlock list before anything else and hides a row the list
// does not know. Same functions as the game, asked about an original row in place of ours.
static const int NU = 6;
static const u64 R_UNL[NU] = {0x44CB956, 0x44CB896, 0x44CB7D6, 0x44CB776, 0x44CB8F6, 0x44CB836};  // the calls in the natives
static const u64 T_UNL[NU] = {0x44D2510, 0x1500390, 0x44D2560, 0x44D25B0, 0x20F4270, 0x20F4290};  // where they go
static const char* const N_UNL[NU] = {"visible", "unlocked", "new", "lootable", "known", "flag 8"};
typedef u8 (*Unlock)(u32, u32);
static volatile LONG g_unl[NU][2];
static bool is_call(u64 at, u64 to) { int d; if (g_game[at] != 0xE8) return false; memcpy(&d, g_game + at + 1, 4); return at + 5 + (long long)d == to; }
static int look(const u8* base, const struct Block& b); static void put(u8* base, const struct Block& b);
static u8* g_page = 0;  // our small jumps; 208-239 are for rename.h
#include "rename.h"
template <int K> static u8 my_unlock(u32 id, u32 arg) {
    if (K == 3) { u8 a; if (ren::ask(id, &a)) return a; }  // the RENAME button talks to us through this native
    int i = ours(id); Unlock f = (Unlock)(g_game + T_UNL[K]);
    if (i < 0) return f(id, arg);
    u8 r = 0;
    if (K != 2) for (int j = 0; j < 10 && !r; j++) r = f(ITEMS[(i + j) % 10], arg);  // our rows are never "new"
    InterlockedIncrement(&g_unl[K][0]); if (r) InterlockedIncrement(&g_unl[K][1]);
    return r;
}

// The shop catalogue is loaded as is. A list in it = {u64 address, u16 count, u16 capacity}.
struct Rows { unsigned off, stride, count; const char* name; };  // off = where the first original row is in the file
static const Rows ROWS[4] = {{0x17F80, 24, 10, "rows, wardrobe 1"}, {0x45490, 24, 10, "rows, wardrobe 2"},
                             {0x5AFE0, 8, 0, "item menus, wardrobe 1"}, {0x64438, 8, 0, "item menus, wardrobe 2"}};
static const u32 LINK = 0xD3B360C4, MENU = 0xC2C6A68B;
static u8* g_shop = 0; static u64* g_head[4]; static u8* g_buf[4];
static bool is_shop(const u8* b, u64 size) {
    if (size < 0x100000) return false;
    u32 q[60];
    if (!peek(b + ROWS[0].off, q, 24) || q[0] != ITEMS[0] || q[1] != LINK) return false;  // almost every region stops here
    for (int k = 0; k < 2; k++) {
        if (!peek(b + ROWS[k].off, q, 240)) return false;
        for (int i = 0; i < 10; i++) if (q[6 * i] != ITEMS[i] || q[6 * i + 1] != LINK || q[6 * i + 2] || q[6 * i + 3] || q[6 * i + 4] || q[6 * i + 5]) return false;
    }
    for (int k = 2; k < 4; k++) if (!peek(b + ROWS[k].off, q, 8) || q[0] != ITEMS[0] || q[1] != MENU) return false;
    return true;
}
static bool rows_ok() {
    for (int k = 0; k < 4; k++) { u64 v; if (!peek(g_head[k], &v, 8) || v != (u64)g_buf[k]) return false; }
    return true;
}
static void rows() {  // called every second or so
    if (g_shop && rows_ok()) return;
    if (g_shop) { say("menu: the shop catalogue was loaded again"); g_shop = 0; }
    MEMORY_BASIC_INFORMATION m; u8* found = 0; u64 size = 0; int n = 0;
    for (u8* a = 0; VirtualQuery(a, &m, sizeof m) == sizeof m;) {
        u8* b = (u8*)m.BaseAddress;
        if (m.State == MEM_COMMIT && (m.Protect & PAGE_READWRITE) && !(m.Protect & (PAGE_GUARD | PAGE_WRITECOMBINE | PAGE_NOCACHE)) && is_shop(b, m.RegionSize)) { n++; found = b; size = m.RegionSize; }
        if (b + m.RegionSize <= a) break; a = b + m.RegionSize;
    }
    static int last = -1;
    if (n != 1) { if (n > 1 && n != last) say("menu: %d copies of the shop catalogue in memory, waiting", n); last = n; return; }
    __try {
        u64* h[4] = {0}; int c[4] = {0};
        for (u64 i = 0; i + 16 <= size; i += 8) {
            u64* q = (u64*)(found + i); u64 p = q[0]; u32 cnt = *(u16*)(q + 1), cap = *((u16*)(q + 1) + 1);
            if (p < (u64)found || p >= (u64)found + size || !cnt || cap < cnt) continue;
            for (int k = 0; k < 4; k++) {
                u64 row = (u64)found + ROWS[k].off;
                if (ROWS[k].count ? (p == row && cnt == ROWS[k].count) : (cnt > 1000 && p <= row && row < p + 8ull * cnt && (row - p) % 8 == 0)) { h[k] = q; c[k]++; }
            }
        }
        static bool told = false;
        for (int k = 0; k < 4; k++) if (c[k] != 1) { if (!told) say("menu: list \"%s\" found %d times, nothing changed", ROWS[k].name, c[k]); told = true; return; }
        for (int k = 0; k < 4; k++) {
            u32 cnt = *(u16*)(h[k] + 1), st = ROWS[k].stride; const u8* src = (const u8*)h[k][0];
            u8* b = (u8*)VirtualAlloc(0, (cnt + g_extra) * st, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (!b) { say("menu: no memory"); return; }
            memcpy(b, src, cnt * st);
            for (int i = 0; i < g_extra; i++, cnt++) {
                u32 rec[6] = {ITEM_BASE | (g_new[i] & 0xFFFF), k < 2 ? LINK : MENU, 0, 0, 0, 0};
                u32 at = cnt; if (k >= 2) { at = 0; while (at < cnt && *(u32*)(b + at * st) < rec[0]) at++; }  // the menus are sorted by item
                memmove(b + (at + 1) * st, b + at * st, (cnt - at) * st); memcpy(b + at * st, rec, st);
            }
            g_head[k] = h[k]; g_buf[k] = b;
            *(volatile u64*)h[k] = (u64)b; MemoryBarrier(); *(volatile u32*)(h[k] + 1) = cnt | (cnt << 16);
            say("menu: %s, now %u", ROWS[k].name, cnt);
        }
        g_shop = found;
    } __except (EXCEPTION_EXECUTE_HANDLER) { say("menu: error while adding rows"); }
}

static bool hook_engine() {
    __try {
        if (memcmp(g_game + R_ITEM, S_ITEM, 11)) { say("engine: item search not as expected (other game version, or another mod): nothing will be changed"); return false; }
        if (memcmp(g_game + R_CALL, S_CALL, 5) || memcmp(g_game + R_FILL, S_FILL, 8) || memcmp(g_game + R_GROW, S_GROW, 16) ||
            memcmp(g_game + R_OWN[0], S_OWN[0], 5) || memcmp(g_game + R_OWN[1], S_OWN[1], 5) || memcmp(g_game + R_OWN[2], S_OWN[2], 5)) {
            say("engine: code not as expected (other game version, or another mod): nothing will be changed"); return false; }
        for (int k = 0; k < NU; k++) if (!is_call(R_UNL[k], T_UNL[k])) { say("engine: unlock list not as expected (other game version, or another mod): nothing will be changed"); return false; }
    } __except (EXCEPTION_EXECUTE_HANDLER) { say("engine: code not readable: nothing will be changed"); return false; }
    // a 14 byte jump close enough for a 32-bit call
    u8* site = g_game + R_CALL; u8* t = 0;
    for (u64 d = 0x10000; d < 0x78000000 && !t; d += 0x10000)
        for (int s = 0; s < 2 && !t; s++) t = (u8*)VirtualAlloc((void*)(((u64)site + (s ? d : 0 - d)) & ~0xFFFFull), 256, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!t) { say("engine: no memory near the game: nothing will be changed"); return false; }
    long long rel = t - (site + 5);
    if (rel > 0x7FFFFFFFLL || rel < -0x7FFFFFFFLL) { say("engine: jump too far: nothing will be changed"); return false; }
    const u8 j[6] = {0xFF, 0x25, 0, 0, 0, 0}; memcpy(t, j, 6); void* f = (void*)my_fill; memcpy(t + 6, &f, 8);
    DWORD old;
    // item search: 5 byte jump -> t+16 -> my_find; the original goes on from t+32 (its first 6 bytes, then the rest)
    u8* it = g_game + R_ITEM; f = (void*)my_find; memcpy(t + 16, j, 6); memcpy(t + 22, &f, 8);
    f = it + 6; memcpy(t + 32, S_ITEM, 6); memcpy(t + 38, j, 6); memcpy(t + 44, &f, 8); g_find = (FindItem)(t + 32);
    long long rel2 = (t + 16) - (it + 5);
    if (rel2 > 0x7FFFFFFFLL || rel2 < -0x7FFFFFFFLL || ((u64)it & 7)) { say("engine: jump too far: nothing will be changed"); return false; }
    const int NC = 3 + NU;  // calls to redirect: 3 for ownership, then the unlock list; stubs at t+64, t+80...
    void* own[NC] = {(void*)my_guid, (void*)my_list, (void*)my_count, (void*)my_unlock<0>, (void*)my_unlock<1>, (void*)my_unlock<2>, (void*)my_unlock<3>, (void*)my_unlock<4>, (void*)my_unlock<5>};
    u64 at[NC]; for (int k = 0; k < NC; k++) at[k] = k < 3 ? R_OWN[k] : R_UNL[k - 3];
    static_assert(64 + 16 * NC <= 208, "stubs");
    for (int k = 0; k < NC; k++) {
        memcpy(t + 64 + 16 * k, j, 6); memcpy(t + 70 + 16 * k, &own[k], 8);
        long long d = (t + 64 + 16 * k) - (g_game + at[k] + 5);
        if (d > 0x7FFFFFFFLL || d < -0x7FFFFFFFLL) { say("engine: jump too far: nothing will be changed"); return false; }
    }
    FlushInstructionCache(GetCurrentProcess(), t, 256); g_page = t;
    if (!VirtualProtect(it, 8, PAGE_EXECUTE_READWRITE, &old)) { say("engine: code is write protected (error %lu): nothing will be changed", GetLastError()); return false; }
    { u8 w[8]; memcpy(w, it, 8); w[0] = 0xE9; int r2 = (int)rel2; memcpy(w + 1, &r2, 4); LONG64 v; memcpy(&v, w, 8); InterlockedExchange64((LONG64*)it, v); }  // in one go
    VirtualProtect(it, 8, old, &old); FlushInstructionCache(GetCurrentProcess(), it, 8);
    for (int k = 0; k < NC; k++) {  // before the slots: without these the rows would stay hidden
        u8* c = g_game + at[k]; int d = (int)((t + 64 + 16 * k) - (c + 5));
        if (!VirtualProtect(c, 8, PAGE_EXECUTE_READWRITE, &old)) { say("engine: code is write protected (error %lu): no slot will be added", GetLastError()); return false; }
        u8 w[8]; memcpy(w, c, 8); memcpy(w + 1, &d, 4); LONG64 v; memcpy(&v, w, 8); InterlockedExchange64((LONG64*)c, v);  // in one go (one cache line)
        VirtualProtect(c, 8, old, &old); FlushInstructionCache(GetCurrentProcess(), c, 8);
    }
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old)) { say("engine: code is write protected (error %lu): nothing will be changed", GetLastError()); return false; }
    int r32 = (int)rel; memcpy(site + 1, &r32, 4);
    VirtualProtect(site, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), site, 5);
    u16 n = *(u16*)(g_game + R_LIST + 8);
    say("engine: hooked%s", n ? " (the list was already filled: the new slots come at the next save loading)" : "");
    return true;
}

// ---- scripts ----
static const int NS = sizeof g_scripts / sizeof g_scripts[0];
static u8 g_lim[2][4];  // the limit as the scripts store it: alone / added to SLOT_BASE
static void prepare() {
    for (int r = 0; r < 2; r++) { u32 v = r ? SLOT_BASE + g_limit : g_limit; for (int k = 0; k < 4; k++) g_lim[r][k] = g_enc[(v >> (8 * k)) & 0xFF] ^ g_key[k]; }
}
// 0 = neither; 1 = original; 2 = changed
static int look(const u8* base, const Block& b) {
    u8 p[256]; if (b.len > sizeof p || !peek(base + b.at, p, b.len)) return 0;
    if (fnv(p, b.len) == b.orig) return 1;
    if (b.thr != 0xFFFF) { if (memcmp(p + b.thr, g_lim[b.rel], 4)) return 0; memset(p + b.thr, 0, 4); }
    return fnv(p, b.len) == b.done ? 2 : 0;
}
static void put(u8* base, const Block& b) {
    u8* p = base + b.at; for (u32 i = 0; i < b.count; i++) p[g_patches[b.first + i].pos] = g_patches[b.first + i].val;
    if (b.thr != 0xFFFF) memcpy(p + b.thr, g_lim[b.rel], 4);
}
// 0 = not this script; 1 = original; 2 = changed; 3 = mixed
static int state(const u8* base, const Script& s) {
    int o = 0, c = 0;
    for (int b = s.first; b < s.first + s.count; b++) { int x = look(base, g_blocks[b]); if (!x) return 0; if (x == 1) o++; else c++; }
    return !c ? 1 : !o ? 2 : 3;
}
static u8* g_at[NS]; static DWORD g_since[NS]; static bool g_done[NS];

// Looks for the missing scripts at every multiple of `step` in [a, end). Only pages already in RAM are read (reading the others
// would make the game use more memory).
static void search(u64 a, u64 end, u64 step) {
    static PSAPI_WORKING_SET_EX_INFORMATION w[1024]; static u8 who[1024]; int n = 0; u32 batches = 0; MEMORY_BASIC_INFORMATION m;
    auto flush = [&] {
        if (n && K32QueryWorkingSetEx(GetCurrentProcess(), w, n * sizeof w[0]))
            for (int i = 0; i < n; i++) {
                int s = who[i]; const Block& b = g_blocks[g_scripts[s].first]; u8 q[16];
                if (g_at[s] || !w[i].VirtualAttributes.Valid || !peek(w[i].VirtualAddress, q, 16) || fnv(q, 16) != b.pre) continue;
                u8* base = (u8*)w[i].VirtualAddress - b.at;
                if (state(base, g_scripts[s]) == 1) { g_at[s] = base; g_since[s] = GetTickCount(); say("script %s found at %p", g_scripts[s].name, base); }
            }
        n = 0; if (++batches % 64 == 0) Sleep(1);
    };
    while (a < end && VirtualQuery((void*)a, &m, sizeof m) == sizeof m) {
        u64 r0 = (u64)m.BaseAddress, r1 = r0 + m.RegionSize; if (r1 <= a) break;
        const DWORD ok = PAGE_READWRITE | PAGE_READONLY | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (m.State == MEM_COMMIT && m.Type != MEM_IMAGE && (m.Protect & ok) && !(m.Protect & (PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE)))
            for (int s = 0; s < (g_extra ? NS : 1); s++) if (!g_at[s]) {
                u64 at = g_blocks[g_scripts[s].first].at, b = r0 > at ? (r0 - at + step - 1) & ~(step - 1) : step;
                for (u64 p = b + at; p + 16 <= r1; p += step) { if (n == 1024) flush(); w[n].VirtualAddress = (void*)p; who[n++] = (u8)s; }
            }
        a = r1;
    }
    flush();
}
static bool patch(int s) {
    const Script& c = g_scripts[s];
    __try { for (int b = c.first; b < c.first + c.count; b++) put(g_at[s], g_blocks[b]); }
    __except (EXCEPTION_EXECUTE_HANDLER) { say("script %s: could not write", c.name); return false; }
    bool ok = state(g_at[s], c) == 2;
    say("script %s changed (%d places): %s", c.name, c.count, ok ? "checked OK" : "UNEXPECTED, read back differs");
    return ok;
}

// ---- what the engine holds, for the log ----
static void report() {
    static u64 last = 0;
    char out[600]; int k = 0; u64 h = 1;
    __try {
        u8* e = *(u8**)(g_game + R_STORE); u16 n = *(u16*)(g_game + R_STORE + 8);
        if (!e || !n || n > 16) return;
        for (int i = 0; i < n; i++, e += 0x948) {
            u32 key = *(u32*)e; const u32* t = *(const u32**)(e + 0x10); u16 c = *(u16*)(e + 0x18);
            int ten = 0, ours = 0, used = 0, none = 0;
            for (int j = 0; j < c && j < 256; j++, t += 4) {
                bool is10 = false; for (u32 x : TEN) is10 |= x == t[0];
                if (is10 && t[2]) ten++;
                if ((t[0] & 0xFFFF0000) == SLOT_BASE) { ours++; if (t[2]) used++; }
                if ((t[1] & 0xFFFF) == 0xFFFF) none++;
                h = (h ^ t[0] ^ ((u64)t[2] << 20) ^ t[3]) * 0x100000001b3ULL;
            }
            k += snprintf(out + k, sizeof out - k, "%s%s: %d saved (%d/10 + %d/%d), %u slots%s", i ? " | " : "",
                          key == 0x072B3FF4 ? "Jason" : key == 0xD058819F ? "Lucia" : "?", ten + used, ten, used, ours, c, none ? ", SOME WITHOUT OUTFIT" : "");
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (h != last) { last = h; say("outfits: %s", out); }
}

// What the game asked about our rows and how often the answer was yes: always written, also when it is only "no".
static void asked_report() {
    static LONG last = 0; static int lines = 0;
    char o[500]; int n = 0; LONG sum = 0;
    for (int k = 0; k < NU + 3; k++) {
        const volatile LONG* c = k < NU ? g_unl[k] : g_own[k - NU]; sum += c[0];
        if (c[0]) n += snprintf(o + n, sizeof o - n, "%s%s %ld/%ld", n ? ", " : "", k < NU ? N_UNL[k] : k == NU ? "owned (item)" : k == NU + 1 ? "owned (list)" : "owned (count)", c[1], c[0]);
    }
    if (sum == last || lines >= 40) return;
    last = sum; lines++; say("menu: our rows, yes/asked: %s", o);
}

static DWORD WINAPI worker(LPVOID) {
    for (int t = 0; t < 6000 && !g_game; t++) {
        if (HMODULE vh = GetModuleHandleW(L"ViceHook.dll"))
            if (void* (*g)() = (void* (*)())GetProcAddress(vh, "getGameBase")) g_game = (u8*)g();
        if (!g_game) Sleep(50);
    }
    if (!g_game) { say("ViceHook.dll (getGameBase) not found: nothing will be changed"); return 0; }
    if (!hook_engine()) return 0;
    ren::start(GetModuleHandleW(L"ViceHook.dll"));
    DWORD t0 = GetTickCount(), scan = 0; bool warned = false;
    for (;; Sleep(100)) {
        DWORD now = GetTickCount();
        if (!g_fills) continue;  // scripts are only changed once the engine has the slots
        for (int s = 0; s < NS; s++) if (g_at[s]) {
            if (!g_extra) { if (!look(g_at[s], g_blocks[0])) g_at[s] = 0; continue; }  // 10 outfits: only the RENAME button changes
            int e = state(g_at[s], g_scripts[s]);
            if (e == 2) { g_done[s] = true; continue; }
            if (e != 1) { g_at[s] = 0; g_done[s] = false; continue; }  // gone or loading again: search it again (new 5 s wait)
            if (g_done[s]) { g_done[s] = false; g_since[s] = now; say("script %s was loaded again", g_scripts[s].name); }
            // shared (0) shows the slots: only after native (1), which must accept them
            if (now - g_since[s] >= 5000 && (s != 0 || g_done[1])) { g_done[s] = patch(s); g_since[s] = now; }
        }
        ren::watch(g_at[0], !g_extra || g_done[0]);
        const int ns = g_extra ? NS : 1; bool missing = false; for (int s = 0; s < ns; s++) missing |= !g_at[s];
        // scripts are loaded in the game's resource memory, at round addresses; now and then, look everywhere in it
        if (missing && now - scan >= (now - t0 < 300000 ? 3000u : 20000u)) { search(0x2000000000ULL, 0x3000000000ULL, 0x10000); scan = GetTickCount(); }
        static DWORD wide = 0; if (!wide) wide = now;
        if (missing && now - wide >= 180000) {
            if (g_at[0]) search(0x2000000000ULL, 0x3000000000ULL, 0x1000); else search(0x10000, 0x7FFFFFFF0000ULL, 0x100000);
            wide = GetTickCount();
        }
        if (!warned && now - t0 > 240000) for (int s = 0; s < ns; s++) if (!g_at[s]) { warned = true; say("script %s not found after 4 minutes", g_scripts[s].name); }
        static DWORD row = 0; if (now - row > 1000 && g_done[0] && g_done[1]) { row = now; rows(); }  // rows last: everything behind them is ready
        static bool asked = false; if (g_asked && !asked) { asked = true; say("menu: the game asked for our rows"); }
        static DWORD ask = 0; if (now - ask > 3000) { ask = now; asked_report(); }
        static DWORD rep = 0; if (now - rep > 2000) { rep = now; report(); ren::missing(); }
    }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        GetModuleFileNameA(h, g_dir, MAX_PATH);
        char* s = strrchr(g_dir, '\\'); if (s) s[1] = 0;
        snprintf(g_log, sizeof g_log, "%ssaved_outfits.log", g_dir);
        ren::g_self = h; load_settings(); prepare();
        say("More Saved Outfits and Rename 1.0.0 loaded: %d saved outfits per character", g_total);
        CloseHandle(CreateThread(0, 0, worker, 0, 0, 0));
    }
    return TRUE;
}
