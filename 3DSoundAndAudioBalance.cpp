// 3DSoundAndAudioBalance.asi - 3D headphone sound and audio balance for BioShock 2 Remastered / BioShock 2: Legacy Edition (Steam, 32-bit Bioshock2HD.exe).
//
// 1. Surround:    1 = 3D sound for headphones, made in here with Steam Audio by Valve (phonon.dll): each sound of the level is heard from where it is.
//                 2 = 7.1 for Dolby Atmos for Headphones, Windows Sonic or DTS. The game only sends what Windows calls the default format, which is stereo
//                 with headphones. If Windows accepts 7.1 (tried once at the start), FMOD, the game's sound engine, is told 7.1.
// 2. MaxSounds:   how many sounds FMOD really mixes at once. The Remaster never sets it, FMOD's default is 32 (64 in the 2010 game).
// 3. MixTweaks:   small changes to the volume mixes that the game has loaded from SoundMixStates.ini, in memory: explosions, voices and the machine guns of
//                 turrets and security bots are louder than in the ini, but never louder than the game was made for. All audio logs are equally loud and all
//                 radio calls are equally loud: every recording was measured, and the mod knows which one the game plays.
// 4. SoundFixes:  single sounds that are too loud or too quiet for their distance get the kind of fading most other sounds of the game have. Set for each sound
//                 right before it starts, like the game does itself. A few sounds of weapons get more volume or bass.
// 5. SoftPeaks:   the last step of FMOD's mix. Where all sounds together go over the maximum, everything is turned down for a moment instead of being cut off.
// 6. AlphaScream: the game has a scream for Alphas that are about to charge, but asks for it by a wrong name ("FrenzyBeginSpeech" instead of "FrenzyBegin"),
//                 in the 2010 game too. The name is put right in memory each time a level starts.
//
// Settings: 3DSoundAndAudioBalance.ini, only read when the game starts. No game file is changed. In memory, some entries in the game's lists of functions lead here first.
// Nothing is written to disk, and the network, the registry, the keyboard and the mouse are not used.

#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>

typedef unsigned int u32;
extern "C" void* _ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)

static char g_ini[MAX_PATH]; static LARGE_INTEGER g_qf, g_q0;
static int g_way = 1; static bool g_spatial = false;           // Surround in the ini; is Atmos, Sonic or DTS on in Windows?
static bool g_tweaks = true, g_fixes = true, g_soft = true, g_mixOk = true, g_scream = true; static int g_wantMax = 128;

static double NowMs() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)(t.QuadPart - g_q0.QuadPart) * 1000.0 / (double)g_qf.QuadPart; }

// ---------------------------------------------------------------- the game's list of imported functions
// returns the place in that list that holds the address of one function, 0 = not there
static BYTE* FindImport(BYTE* base, const char* dll, const char* name)
{
    u32 pe, dir; memcpy(&pe, base + 0x3C, 4); memcpy(&dir, base + pe + 0x80, 4); if (!dir) return 0;
    for (BYTE* d = base + dir; ; d += 20) {
        u32 v[5]; memcpy(v, d, 20); if (!v[3]) return 0;                // names, -, -, dll name, addresses
        if (_stricmp((const char*)(base + v[3]), dll) || !v[0]) continue;
        for (u32 i = 0; ; i++) {
            u32 n; memcpy(&n, base + v[0] + i * 4, 4); if (!n) break;
            if (!(n >> 31) && !strcmp((const char*)(base + n + 2), name)) return base + v[4] + i * 4;
        }
    }
}
static bool Swap(BYTE* at, void* to, void* orig)
{
    if (!at) return false;
    DWORD old = 0; if (!VirtualProtect(at, 4, PAGE_READWRITE, &old)) return false;
    memcpy(orig, at, 4);
    InterlockedExchange((volatile LONG*)at, (LONG)(size_t)to);
    VirtualProtect(at, 4, old, &old);
    return true;
}

// ---------------------------------------------------------------- Windows sound (COM objects, called by position in their function list)
struct Guid { u32 a; WORD b, c; BYTE d[8]; };
static const Guid ID_Enumerator   = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E,0x3D,0xC4,0x57,0x92,0x91,0x69,0x2E } };
static const Guid ID_IEnumerator  = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7,0x46,0xDE,0x8D,0xB6,0x36,0x17,0xE6 } };
static const Guid ID_IAudioClient = { 0x1CB9AD4C, 0xDBFA, 0x4C32, { 0xB1,0x78,0xC2,0xF5,0x68,0xA7,0x03,0xB2 } };
static const Guid ID_ISpatial     = { 0xBBF8E066, 0xAAAA, 0x49BE, { 0x9A,0x4D,0xFD,0x2A,0x85,0x8E,0xA2,0x7F } };
static const Guid ID_Pcm          = { 1, 0, 0x10, { 0x80,0,0,0xAA,0,0x38,0x9B,0x71 } };

#pragma pack(push, 1)
struct Format { WORD tag, channels; u32 rate, bytesPerSec; WORD frame, bits, extra, validBits; u32 speakers; Guid sub; };     // 40 bytes
#pragma pack(pop)
typedef char CheckSize[sizeof(Format) == 40 ? 1 : -1];

typedef long (__stdcall *FnCoInit)(void*);
typedef void (__stdcall *FnCoUninit)();
typedef long (__stdcall *FnCoCreate)(const Guid*, void*, DWORD, const Guid*, void**);
typedef void*(__stdcall *FnCoAlloc)(size_t);
typedef void (__stdcall *FnCoFree)(void*);
static FnCoAlloc c_alloc; static FnCoFree c_free;

typedef unsigned long (__stdcall *FnRelease)(void*);
typedef long (__stdcall *FnDefault)(void*, int, int, void**);
typedef long (__stdcall *FnActivate)(void*, const Guid*, DWORD, void*, void**);
typedef long (__stdcall *FnClientInit)(void*, int, DWORD, LONGLONG, LONGLONG, const Format*, const Guid*);
typedef long (__stdcall *FnSupported)(void*, int, const Format*, Format**);
typedef long (__stdcall *FnMix)(void*, Format**);
typedef long (__stdcall *FnObjects)(void*, u32*);
template <class T> static T Fn(void* obj, int index) { return ((T**)obj)[0][index]; }
static void Release(void* obj) { if (obj) Fn<FnRelease>(obj, 2)(obj); }

static FnMix o_mix = 0;
static bool g_on = false;               // FMOD gets 7.1 as the answer
static bool g_float = false;            // Windows takes 7.1 only as "float" samples
static void* g_keep = 0;                // stays open, so that the changed function list stays loaded
static BYTE *g_fmodA = 0, *g_fmodB = 0; // where fmodex.dll is in memory

static Format Make71(u32 rate, bool flt)
{
    Format f; memset(&f, 0, sizeof(f));
    f.tag = 0xFFFE; f.channels = 8; f.rate = rate; f.bits = (WORD)(flt ? 32 : 16); f.frame = (WORD)(f.channels * f.bits / 8);
    f.bytesPerSec = rate * f.frame; f.extra = 22; f.validBits = f.bits; f.speakers = 0x63F;        // front L R, center, sub, back L R, side L R
    f.sub = ID_Pcm; f.sub.a = flt ? 3 : 1;
    return f;
}

// Windows' answer to "what is the default format?". Only FMOD gets a different one, everything else in the game's process sees the real one.
static long __stdcall H_Mix(void* client, Format** out)
{
    BYTE* from = (BYTE*)_ReturnAddress();
    long r = o_mix(client, out);
    if (r < 0 || !g_on || !out || !*out || from < g_fmodA || from >= g_fmodB || (*out)->channels != 2) return r;
    Format* n = (Format*)c_alloc(sizeof(Format)); if (!n) return r;
    *n = Make71((*out)->rate, true);
    c_free(*out); *out = n;
    return r;
}

// opens the default device once with 7.1 and closes it again; returns Windows' answer (0 = accepted)
static long Try71(void* dev, u32 rate, bool flt)
{
    void* c = 0; long r = Fn<FnActivate>(dev, 3)(dev, &ID_IAudioClient, 0x17, 0, &c); if (r < 0 || !c) return r ? r : -1;
    Format f = Make71(rate, flt), *near71 = 0;
    Fn<FnSupported>(c, 7)(c, 0, &f, &near71); if (near71) c_free(near71);
    r = Fn<FnClientInit>(c, 3)(c, 0, 0, (LONGLONG)1000000, 0, &f, 0);      // shared with other programs, 100 ms
    Release(c);
    return r;
}

static void Prepare()
{
    HMODULE ole = GetModuleHandleA("ole32.dll"), fm = GetModuleHandleA("fmodex.dll");
    if (!ole || !fm) return;
    g_fmodA = (BYTE*)fm; u32 pe, size; memcpy(&pe, g_fmodA + 0x3C, 4); memcpy(&size, g_fmodA + pe + 0x50, 4); g_fmodB = g_fmodA + size;
    FnCoInit   coInit   = (FnCoInit)(size_t)GetProcAddress(ole, "CoInitialize");
    FnCoUninit coUninit = (FnCoUninit)(size_t)GetProcAddress(ole, "CoUninitialize");
    FnCoCreate coCreate = (FnCoCreate)(size_t)GetProcAddress(ole, "CoCreateInstance");
    c_alloc = (FnCoAlloc)(size_t)GetProcAddress(ole, "CoTaskMemAlloc"); c_free = (FnCoFree)(size_t)GetProcAddress(ole, "CoTaskMemFree");
    if (!coInit || !coUninit || !coCreate || !c_alloc || !c_free) return;

    long ci = coInit(0);
    void *en = 0, *dev = 0, *sp = 0; Format* mix = 0; u32 objects = 0;
    long r = coCreate(&ID_Enumerator, 0, 0x17, &ID_IEnumerator, &en);
    if (r >= 0 && en)  r = Fn<FnDefault>(en, 4)(en, 0, 0, &dev);           // the default playback device
    if (r >= 0 && dev) r = Fn<FnActivate>(dev, 3)(dev, &ID_IAudioClient, 0x17, 0, &g_keep);
    if (r >= 0 && g_keep) r = Fn<FnMix>(g_keep, 8)(g_keep, &mix);
    if (r < 0 || !mix) goto done;

    r = Fn<FnActivate>(dev, 3)(dev, &ID_ISpatial, 0x17, 0, &sp);
    if (r >= 0 && sp) r = Fn<FnObjects>(sp, 5)(sp, &objects);
    g_spatial = r >= 0 && objects;

    if (g_way != 2 || mix->channels != 2) goto done;        // more than 2 channels: nothing to change
    {
        bool pcm = Try71(dev, mix->rate, false) >= 0, flt = Try71(dev, mix->rate, true) >= 0;
        if (!pcm && !flt) goto done;
        g_float = !pcm;
        g_on = Swap((BYTE*)(*(void***)g_keep + 8), (void*)H_Mix, &o_mix);
    }
done:
    if (mix) c_free(mix);
    Release(sp); Release(dev); Release(en);
    if (ci >= 0 && !g_keep) coUninit();
}

// ---------------------------------------------------------------- the volume mixes
// The game makes one object per mix when its sound starts and keeps them until it closes; it reads the volumes from them all the time.
// Values start at 0x40: priority, fades, reverb names, reverb levels, and at 0x64 the list of volumes (address, number, room).
struct Values { u32 v[12]; };                       // 0x40-0x6F; [9] = address, [10] = number, [11] = room
enum { LIST = 9, NUM = 10, MAXMIX = 512 };
static Values g_mix[MAXMIX]; static int g_mixes = 0; static BYTE*** g_names = 0;
static BYTE *g_exeA = 0, *g_exeB = 0, *g_textB = 0;
static char g_map[128];                             // the last level file that the game opened
static char g_mixName[MAXMIX][48]; static float g_lift = 0;      // dB that the dialogue group was raised by
static float g_up = 0;                              // how much louder most voices are to be than in the ini; at most what the group was raised by
static float g_guns = 0; static bool g_den = false; // the same for the group of enemy guns; are we in Minerva's Den?
static float g_sister = 0;                               // a mix of the prologue that sets the dialogue group for one scripted line

static BYTE* FindBytes(const char* pat)             // "8B ?? 40", 0 = not found or found more than once
{
    int b[64], n = 0; BYTE* hit = 0;
    for (const char* p = pat; *p && n < 64; ) { while (*p == ' ') p++; if (!*p) break; b[n++] = *p == '?' ? -1 : (int)strtoul(p, 0, 16); p += 2; }
    for (BYTE* a = g_exeA + 0x1000; a + n < g_textB; a++) {
        if (*a != b[0]) continue;
        int i = 1; while (i < n && (b[i] < 0 || a[i] == b[i])) i++;
        if (i == n) { if (hit) return 0; hit = a; }
    }
    return hit;
}
static BYTE* CallTarget(BYTE* e8) { int d; memcpy(&d, e8 + 1, 4); return e8 + 5 + d; }
static void Narrow(char* to, int room, const WCHAR* from) { int i = 0; for (; i < room - 1 && from[i]; i++) to[i] = from[i] < 127 ? (char)from[i] : '?'; to[i] = 0; }
static bool HasText(const char* s, const char* part) { size_t n = strlen(part); for (; *s; s++) if (!_strnicmp(s, part, n)) return true; return false; }

// One volume in a mix is 32 bytes: group name (address, length, room), fade in, fade out, volume in dB, effects.
// The game adds it to the group's own volume. When several mixes are on, the one with the lowest priority number decides, they are not added up.
// More than full volume does not exist: whatever goes above is cut to 0 dB by FMOD, and a group inside another one is turned down with it.
static int MixNamed(const char* name) { for (int i = 0; i < g_mixes; i++) if (!_stricmp(g_mixName[i], name)) return i; return -1; }
static float* Volume(int mix, const char* group)
{
    if (mix < 0) return 0;
    const u32* v = g_mix[mix].v;
    for (u32 k = 0; k < v[NUM] && k < 64; k++) {
        BYTE* e = (BYTE*)(size_t)(v[LIST] + k * 32); u32 t[2]; memcpy(t, e, 8);
        if (!t[0] || t[1] < 2 || t[1] > 100) continue;
        const WCHAR* w = (const WCHAR*)(size_t)t[0]; u32 i = 0;
        while (i < t[1] && group[i] && w[i] < 128 && tolower((int)w[i]) == tolower((unsigned char)group[i])) i++;
        if (i < t[1] && !group[i] && !w[i]) return (float*)(e + 20);
    }
    return 0;
}
static float* g_raised[96]; static int g_raisedN = 0;                       // nothing is raised twice
static bool WasRaised(const float* x) { for (int i = 0; i < g_raisedN; i++) if (g_raised[i] == x) return true; return false; }
static bool Raise(float* x, float by) { if (g_raisedN >= 96) return false; g_raised[g_raisedN++] = x; *x += by; return true; }
static void Tweak(bool stereo)
{
    const char* const mains[3] = { "master_stereo", "master_mono", "master_main" };
    for (int i = 0; i < 3; i++) { float* x = Volume(MixNamed(mains[i]), "SFX_A/SFX_B/Explosions"); if (x && *x < -2.0f && *x > -30.0f) *x = -2.0f; }
    if (!stereo) return;                            // mono: the game uses another main mix

    // Turrets and security bots have no volume of their own left, but their group does: 3 dB. The other guns in it are turned down by the same amount
    // when they start, see StartSound. Every mix that turns this group down is changed too, so that nothing else changes.
    const char* const guns = "SFX_A/SFX_B/Weapons/NPC"; float* w = Volume(MixNamed("master_stereo"), guns);
    if (w && *w > -30.0f && *w <= 0.0f && Raise(w, 3.0f)) {
        for (int i = 0; i < g_mixes; i++) { float* x = Volume(i, guns); if (x && !WasRaised(x) && *x > -30.0f && *x <= 0.0f) Raise(x, 3.0f); }
        g_guns = 3.0f;
    }

    // The dialogue group is raised by up to 8 dB, to full volume. Every voice in it is then turned down when it starts, by as much as it needs: see GroupChange.
    // This way quiet audio logs can be made louder too.
    float* d = Volume(MixNamed("master_stereo"), "Dialogue"); if (!d) return;
    float was = *d; g_lift = was < 0.0f && was > -30.0f ? (was < -8.0f ? 8.0f : -was) : 0.0f; *d = was + g_lift; g_up = g_lift < 4.0f ? g_lift : 4.0f;
    float* c = Volume(MixNamed("pre_gatherercommentbigsister"), "Dialogue");
    if (c && *c > -8.0f && *c < 0.0f && g_lift >= -*c) { g_sister = *c; Raise(c, -*c); }
    // six mixes of Minerva's Den were made for a dialogue group at 0 dB and would make all voices jump, for example while a Gravity Well is open
    const char* const den[6] = { "minerva_boardroom", "minerva_clock_machine", "plasmid_biogrenade_vortex", "minerva_reduce_ambs", "minerva_ambs_down_machs_up", "minerva_ambs_down_machs_down" };
    for (int i = 0; i < 6; i++) { float* x = Volume(MixNamed(den[i]), "Dialogue"); if (x && *x > *d) *x = *d; }
}
static void LearnMixes(BYTE* audio, bool stereo)
{
    BYTE* m = *(BYTE**)(audio + 0x1D0); if (!m) return;
    BYTE* list = *(BYTE**)(m + 4); int n = *(int*)(m + 8); u32 kind = 0; if (!list || n < 50 || n > MAXMIX) return;
    for (int i = 0; i < n; i++) {
        BYTE* o = *(BYTE**)(list + i * 16 + 12); if (!o) return;
        u32 vt = *(u32*)o; if (!i) kind = vt;
        if (vt != kind || (BYTE*)vt < g_exeA || (BYTE*)vt >= g_exeB || *(u32*)(o + 0x68) > 64) return;       // not what we expect: leave everything
        memcpy(g_mix[i].v, o + 0x40, 48);
    }
    BYTE* b = FindBytes("8B 53 4C 89 4B 20 8B 0D ?? ?? ?? ?? 8B 0C 91 8B 41 04 81 49 08 00 20 00 00"); if (!b) return;
    memcpy(&g_names, b + 8, 4); g_mixes = n;                                // the game's list of names
    for (int i = 0; i < n; i++) {                   // number of the name at +4; a name's text starts at 0x10
        BYTE* e = (*g_names)[*(u32*)(list + i * 16 + 4)]; g_mixName[i][0] = 0;
        if (e && !IsBadReadPtr(e, 0x20)) Narrow(g_mixName[i], sizeof(g_mixName[i]), (const WCHAR*)(e + 0x10));
    }
    if (g_tweaks) Tweak(stereo);
}

// ---------------------------------------------------------------- the scream of the Alphas
// The game's voices: a list in the object for the rules of the level. Each one has its own name and the name of the sound it asks for.
static BYTE* g_screamAt = 0; static double g_screamNext = 0; static int g_screamTries = 0;
static bool NameText(u32 i, char* to, int room)
{
    to[0] = 0; if (!g_names || i > 1000000 || IsBadReadPtr(&(*g_names)[i], 4)) return false;
    BYTE* e = (*g_names)[i]; if (!e || IsBadReadPtr(e, 0x14)) return false;
    Narrow(to, room, (const WCHAR*)(e + 0x10)); return true;
}
static BYTE* Next(BYTE* at, int offset) { if (!at || IsBadReadPtr(at + offset, 4)) return 0; BYTE* p = *(BYTE**)(at + offset); return IsBadReadPtr(p, 0x70) ? 0 : p; }
static int FixScream(BYTE* level)                   // 1 = done, 0 = the game is not ready yet, -1 = something is different, left alone
{
    BYTE *info = Next(Next(level, 0x44), 0), *rules = Next(info, 0x774), *voices = Next(rules, 0x6BC); if (!voices) return 0;
    BYTE** list = *(BYTE***)(voices + 0x58); int n = *(int*)(voices + 0x5C);
    if (n < 50 || n > 2000 || IsBadReadPtr(list, n * 4)) return 0;
    for (int i = 0; i < n; i++) {
        BYTE* v = list[i]; char own[40], asks[40]; if (!v || IsBadReadPtr(v, 0x60) || !NameText(*(u32*)(v + 0x28), own, sizeof(own)) || _stricmp(own, "FrenzyBegin")) continue;
        if (!NameText(*(u32*)(v + 0x50), asks, sizeof(asks))) return -1;
        if (!_stricmp(asks, "FrenzyBegin")) return 1;
        if (_stricmp(asks, "FrenzyBeginSpeech")) return -1;
        *(u32*)(v + 0x50) = *(u32*)(v + 0x28); *(u32*)(v + 0x54) = *(u32*)(v + 0x2C);
        return 1;
    }
    return -1;
}
static void TryScream()
{
    if (!g_scream || !g_screamAt || NowMs() < g_screamNext) return;
    int r = 0; g_screamNext = NowMs() + 500.0;
    __try { r = FixScream(g_screamAt); } __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    if (r || ++g_screamTries >= 120) g_screamAt = 0;
}
typedef void (__fastcall *FnLevel)(void*, void*, BYTE*);
static FnLevel o_level = 0;
static void __fastcall H_Level(void* self, void* edx, BYTE* level)          // a level starts
{
    g_screamAt = level; g_screamNext = 0; g_screamTries = 0;
    o_level(self, edx, level);
}
// the game asks FMOD for the speaker mode in one place only: when a level starts, right before it chooses the main mix
typedef int (__stdcall *FnMode)(void*, int*);
static FnMode o_getMode = 0;
static int __stdcall AtLevelStart(void* sys, int* mode, BYTE* ret, BYTE* audio)
{
    int r = o_getMode(sys, mode); static bool first = true;
    if (first) {
        first = false;
        __try { LearnMixes(audio, mode && *mode >= 2); } __except (EXCEPTION_EXECUTE_HANDLER) { g_mixOk = false; }
        __try {                                     // from now on, the level itself is seen too
            BYTE* f = 0; const BYTE start[9] = { 0x55, 0x8B, 0xEC, 0x56, 0xFF, 0x75, 0x08, 0x8B, 0xF1 };
            for (BYTE* p = ret; p > ret - 0x60; p--) if (!memcmp(p, start, 9)) { f = p; break; }
            BYTE** vt = *(BYTE***)audio;
            for (int i = 0; f && i < 0xC0 && vt[i] >= g_exeA && vt[i] < g_exeB; i++) {
                BYTE* t = vt[i]; if (*t == 0xE9) t = CallTarget(t);
                if (t == f) { Swap((BYTE*)&vt[i], (void*)H_Level, &o_level); break; }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) { }
    }
    g_den = HasText(g_map, "minerva_");
    if (mode && *mode > 2) *mode = 2;               // the game has another main mix for surround; the one for stereo is the one that is balanced
    return r;
}
__declspec(naked) static void H_GetMode()           // (system, mode); the game's sound object is in esi here
{
    __asm {
        push esi
        push dword ptr [esp + 4]
        push dword ptr [esp + 16]
        push dword ptr [esp + 16]
        call AtLevelStart
        ret 8
    }
}
typedef HANDLE (__stdcall *FnOpen)(const WCHAR*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
static FnOpen o_open = 0;
static HANDLE __stdcall H_Open(const WCHAR* file, DWORD a, DWORD b, void* c, DWORD d, DWORD e, HANDLE t)
{
    HANDLE h = o_open(file, a, b, c, d, e, t);
    if (file && h != (HANDLE)(size_t)-1) {
        int n = 0; while (n < 1000 && file[n]) n++;
        if (n > 4 && n < 1000 && file[n - 4] == '.' && (file[n - 3] | 32) == 'b' && (file[n - 2] | 32) == 's' && (file[n - 1] | 32) == 'm') {
            int s = n; while (s && file[s - 1] != '\\' && file[s - 1] != '/') s--;
            char x[128]; Narrow(x, sizeof(x), file + s);
            strcpy(g_map, x);
        }
    }
    return h;
}

// ---------------------------------------------------------------- FMOD (all these functions return 0 when they worked)
typedef int (__stdcall *FnCaps)(void*, int, u32*, int*, int*);
typedef int (__stdcall *FnI)(void*, int);
typedef int (__stdcall *FnSet)(void*, int, int, int, int, int);
typedef int (__stdcall *FnGet)(void*, int*, int*, int*, int*, int*, int*);
typedef int (__stdcall *FnInit)(void*, int, u32, void*, u32);
typedef int (__stdcall *Fn0)(void*);
static FnCaps o_caps; static FnI o_mode; static FnSet o_format; static FnInit o_init; static Fn0 o_update;
typedef int (__stdcall *Fn1)(void*, void*);
static void* g_sys = 0; static FnI f_setMax; static Fn1 f_getMax, f_playing, o_adv;

// the game asks FMOD for the Windows speaker layout, right before it sets FMOD up
static int __stdcall H_Caps(void* sys, int id, u32* caps, int* rate, int* mode)
{
    static bool done = false;
    if (!done) { done = true; __try { Prepare(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_on = false; } }
    return o_caps(sys, id, caps, rate, mode);
}
static int __stdcall H_Mode(void* sys, int mode)
{
    g_sys = sys; return o_mode(sys, mode);
}
static int __stdcall H_Format(void* sys, int rate, int format, int outputs, int inputs, int resampler)
{
    g_sys = sys;
    if (g_on && g_float) format = 5;
    return o_format(sys, rate, format, outputs, inputs, resampler);
}
static bool GetFunctions()
{
    HMODULE h = GetModuleHandleA("fmodex.dll"); if (!h) return false;
    #define F(var, type, name) var = (type)(size_t)GetProcAddress(h, name)
    F(f_setMax,  FnI,   "?setSoftwareChannels@System@FMOD@@QAG?AW4FMOD_RESULT@@H@Z");
    F(f_getMax,  Fn1,   "?getSoftwareChannels@System@FMOD@@QAG?AW4FMOD_RESULT@@PAH@Z");
    F(f_playing, Fn1,   "?isPlaying@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PA_N@Z");
    return f_setMax && f_getMax && f_playing;
}

// the game calls this once, right before it starts FMOD: the only moment at which the limit can be set
static int g_advOld[64]; static bool g_advMore = false;
static int __stdcall H_Adv(void* sys, void* settings)
{
    g_sys = sys; if (!GetFunctions()) return o_adv(sys, settings);
    int before = 0; f_getMax(sys, &before); if (g_wantMax != before) f_setMax(sys, g_wantMax);
    int* s = (int*)settings;                        // size, then the decoders: MPEG, ADPCM, XMA, CELT, Vorbis (0 = FMOD's default of 32)
    if (g_wantMax > 32 && s && s[0] >= 24 && s[0] <= (int)sizeof(g_advOld)) {
        memcpy(g_advOld, s, s[0]);                  // kept, in case FMOD does not start with more
        const int which[3] = { 1, 2, 5 };           // nearly all sounds of the game are Vorbis
        for (int i = 0; i < 3; i++) if (s[which[i]] < g_wantMax) s[which[i]] = g_wantMax;
        int r = o_adv(sys, settings);
        if (r) { memcpy(s, g_advOld, s[0]); r = o_adv(sys, settings); }
        else g_advMore = true;
        return r;
    }
    return o_adv(sys, settings);
}

// ---------------------------------------------------------------- soft peaks
// FMOD calls Peaks for every block of finished sound, right before it goes to Windows. The sound is delayed by 2 ms, so that a peak is known before it is
// heard: the volume goes down within those 2 ms and comes back within about a tenth of a second, for all speakers together, so directions stay right.
// Below the limit nothing is touched. No file, no memory and no Windows function is used in here.
enum { AHEAD = 96, MAXOUT = 8 };
static const float LIMIT = 0.891f;                  // -1 dB
static float g_ring[AHEAD][MAXOUT], g_need[AHEAD], g_gain[AHEAD], g_env = 1.0f, g_back = 0.0002f; static double g_sum = AHEAD; static int g_at = 0, g_idle = 0, g_ringCh = 0;
static void ResetPeaks(int ch)
{
    memset(g_ring, 0, sizeof(g_ring)); for (int i = 0; i < AHEAD; i++) g_need[i] = g_gain[i] = 1.0f;
    g_env = 1.0f; g_sum = AHEAD; g_at = 0; g_idle = 0; g_ringCh = ch;
}
static int __stdcall Peaks(void*, float* in, float* out, u32 length, int chIn, int chOut)
{
    if (chIn != chOut || chIn < 1 || chIn > MAXOUT) {                       // not expected: pass the sound on as it is
        for (u32 i = 0; i < length; i++) for (int c = 0; c < chOut; c++) out[i * chOut + c] = c < chIn ? in[i * chIn + c] : 0.0f;
        return 0;
    }
    if (chIn != g_ringCh) ResetPeaks(chIn);
    for (u32 i = 0; i < length; i++) {
        const float* x = in + i * chIn; float* y = out + i * chIn; float p = 0.0f;
        for (int c = 0; c < chIn; c++) { float a = x[c] < 0.0f ? -x[c] : x[c]; if (a > p) p = a; }
        float need = p > LIMIT && p < 1000.0f ? LIMIT / p : 1.0f;
        g_need[g_at] = need; if (need < 1.0f) g_idle = 0;
        float g = 1.0f;
        if (g_idle < 65536) {                                               // the lowest volume that any of the waiting samples needs, then smoothed
            float m = 1.0f;
            for (int k = 0; k < AHEAD; k++) if (g_need[k] < m) m = g_need[k];
            float e = g_env + (1.0f - g_env) * g_back; if (e > 0.9999f) e = 1.0f;
            g_env = m < e ? m : e;
            g_sum += (double)g_env - (double)g_gain[g_at]; g_gain[g_at] = g_env; g = (float)(g_sum / AHEAD); if (g > 1.0f) g = 1.0f;
            if (g_env == 1.0f && ++g_idle == 65536) { g_sum = AHEAD; g_env = 1.0f; for (int k = 0; k < AHEAD; k++) g_gain[k] = 1.0f; }      // nothing to do for a while
        }
        if (g >= 0.9995f) g = 1.0f;
        float* r = g_ring[(g_at + 1) % AHEAD];                              // the oldest one
        float now[MAXOUT]; for (int c = 0; c < chIn; c++) now[c] = x[c];
        for (int c = 0; c < chIn; c++) y[c] = r[c] * g;
        r = g_ring[g_at]; for (int c = 0; c < chIn; c++) r[c] = now[c];
        g_at = (g_at + 1) % AHEAD;
    }
    return 0;
}
typedef int (__stdcall *FnNewDsp)(void*, void*, void**);
typedef int (__stdcall *FnAddDsp)(void*, void*, void**);
static void AddPeaks(HMODULE h, int rate, int out)
{
    if (out < 1 || out > MAXOUT || rate < 8000) return;
    FnNewDsp make = (FnNewDsp)(size_t)GetProcAddress(h, "?createDSP@System@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_DSP_DESCRIPTION@@PAPAVDSP@2@@Z");
    FnAddDsp add  = (FnAddDsp)(size_t)GetProcAddress(h, "?addDSP@System@FMOD@@QAG?AW4FMOD_RESULT@@PAVDSP@2@PAPAVDSPConnection@2@@Z");
    if (!make || !add) return;
    ResetPeaks(out); g_back = 1.0f / (0.06f * (float)rate);                 // 63 percent of the way back in 60 ms
    static u32 d[32]; memset(d, 0, sizeof(d)); strcpy((char*)d, "3DSoundAndAudioBalance peaks"); d[8] = 0x10100; d[13] = (u32)(size_t)Peaks;      // name (32 bytes), version, channels, create, release, reset, read
    void* unit = 0; if (!make(g_sys, d, &unit)) add(g_sys, unit, 0);
}

static bool Start3D(HMODULE h, int rate, int speakers); static void StartBoost(HMODULE h); static void NoteBoost(void* ev);
static int __stdcall H_Init(void* ev, int channels, u32 flags, void* extra, u32 evFlags)
{
    int r = o_init(ev, channels, flags, extra, evFlags);
    if (r && g_advMore && g_sys) { g_advMore = false; o_adv(g_sys, g_advOld); r = o_init(ev, channels, flags, extra, evFlags); }     // not with more decoders, then
    if (r && g_on && g_sys) { g_on = false; o_mode(g_sys, 2); r = o_init(ev, channels, flags, extra, evFlags); }                         // not in 7.1, then
    HMODULE h = GetModuleHandleA("fmodex.dll"); if (r || !h || !g_sys) return r;
    int rate = 0, fmt = 0, out = 0;
    FnGet get = (FnGet)(size_t)GetProcAddress(h, "?getSoftwareFormat@System@FMOD@@QAG?AW4FMOD_RESULT@@PAHPAW4FMOD_SOUND_FORMAT@@00PAW4FMOD_DSP_RESAMPLER@@0@Z");
    if (get) get(g_sys, &rate, &fmt, &out, 0, 0, 0);
    if (g_soft) { __try { AddPeaks(h, rate, out); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
    __try { StartBoost(h); } __except (EXCEPTION_EXECUTE_HANDLER) { }
    // only for stereo, and not on top of Atmos, Sonic or DTS: both together sound wrong
    if (g_way == 1 && out == 2 && !g_spatial) { __try { Start3D(h, rate, out); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
    return r;
}

// ---------------------------------------------------------------- single sounds: how they fade with distance, and how loud they are
struct Vec { float x, y, z; };
typedef int (__stdcall *FnEvInfo)(void*, int*, char**, void*);
typedef int (__stdcall *FnProp)(void*, int, void*, bool);           // the last one: true = only this one sound, false = the original
typedef int (__stdcall *FnPos)(void*, Vec*, Vec*, Vec*);
typedef int (__stdcall *FnEar)(void*, int, Vec*, Vec*, Vec*, Vec*);
static Fn0 o_start; static FnEvInfo f_evInfo; static FnProp f_getProp, f_setProp; static FnPos f_evPos; static FnEar f_ear; static Fn1 f_evCat; static void* g_evSys = 0;
enum { P_VOLUME = 1, P_MODE = 0x0E, P_CURVE = 0x10, P_FULL = 0x11, P_END = 0x12, C_LOG = 0x100000, C_LINEAR = 0x200000, IS_3D = 0x10 };
static const float UNITS = 50.0f;                                   // game units in a metre, the value the game gives FMOD

// Name, the curve and the distance for full volume in the game's files (to be sure it is what we think it is), our distance (game units), dB quieter (minus = louder).
// Afterwards all of them lose 6 dB each time the distance doubles.
struct Fix { const char* name; int curve; float was, full, down; };
static const Fix g_fix[] = {
    { "WEAP_PIST_npc_fire",       C_LINEAR, 1000, 600, 0 },      // splicers
    { "WEAP_MACH_npc_fire",       C_LINEAR,  600, 600, 0 },
    { "WEAP_SHOT_npc_fire",       C_LINEAR,  600, 600, 0 },
    { "WEAP_MACH_maddad_fire",    C_LINEAR,  600, 600, 0 },      // Alpha Series
    { "WEAP_SHOT_maddad_fire",    C_LINEAR,  600, 600, 3 },
    { "WEAP_LASR_Laser_Lancer",   C_LINEAR,  600, 600, 0 },
    { "WEAP_LASR_Laser_Bot",      C_LINEAR,  600, 600, 3 },      // security bots
    { "securityBot_miniGun",      C_LOG,     500, 800, 0 },
    { "MACH_TURT_MiniGun_Firing", C_LINEAR,  500, 800, 0 },      // turrets
    { "MACH_TURT_RPG_Launch",     C_LINEAR,  800, 800, 0 },
    { "MACH_TURT_RPG_FireRocket", C_LINEAR,  800, 800, 0 },
    { "Crawler_Hooks_Throw",      C_LOG,     300, 600, 0 },      // spider splicer
    { "Crawler_Hooks_Whoosh",     C_LOG,     300, 600, 0 },
    { "Crawler_Hooks_Fly",        C_LOG,     400, 600, 0 },
    { "WEAP_SHOT_PhosBuck_Explosion_Single",     C_LOG,  500, 400, 9 },      // the player's
    { "WEAP_SPER_Rocket_Explosion_DistanceTest", C_LOG, 1000, 600, 6 },
    { "PLSM_BioGrenade_vortex",   C_LOG,    4000, 600, 0 },      // Gravity Well
    { "EFCT_EXPL_can",            C_LOG,     600, 1200, -3 },    // frag grenades (player and splicers), see g_boost too
    { "EFCT_EXPL_stickygrenade",  C_LOG,     600, 1200, -3 },    // proximity mines and the grenades of Rosies
};
static bool SetFade(void* ev, int curve, float full, float end)
{
    int a = f_setProp(ev, P_CURVE, &curve, true), b = f_setProp(ev, P_FULL, &full, true), c = f_setProp(ev, P_END, &end, true);
    return !a && !b && !c;
}
// Sounds that are changed on their own, dB. Louder is only possible for sounds that the game plays at less than full volume. * = all that start like this
struct Loud { const char* name; float up; };
static const Loud g_loud[] = {
    { "WEAP_RVET_FireRivet_Main", 2 }, { "WEAP_RVET_FireRivet_Upgrade1", 2 }, { "WEAP_RVET_FireMagnum_Main", 2 }, { "WEAP_RVET_FireMagnum_Upgrade1", 2 },
    { "WEAP_RVET_FireTrap_Main", 2 },  { "WEAP_RVET_FireTrap_Upgrade1", 2 },          // the player's rivet gun
    { "EFCT_EXPL_bot", 3 },                                                           // a security bot blows up
    { "EFCT_EXPL_barrel", -2 }, { "EFCT_EXPL_cannister", -2 },                                 // barrels, gas cylinders
    { "MadDaddy_Speech", 2 },                                                         // Alpha Series
    { "MUS_SCOR_DLC3*", -3 },                                                         // Protector Trials: the combat music never stops
};
static bool Fits(const char* name, const char* want)
{
    size_t n = strlen(want); return n && want[n - 1] == '*' ? !_strnicmp(name, want, n - 1) : !_stricmp(name, want);
}
// ---------------------------------------------------------------- which recording
// Audio logs and radio calls all use a few sounds of FMOD; the recording itself comes from the game, by file and number in that file.
// How loud each recording is: its loudness (ITU-R BS.1770, measured by us) times -4, plus 128 for audio logs. 0 = not a log or a radio call.
static const unsigned char g_rec0[] = {
    204,209,219,207,205,205,207,209,215,217,223,218,224,212,211,222,227,214,210,222,73,77,73,68,74,71,55,58,58,55,61,60,59,60,56,60,60,61,58,60,58,55,62,
    60,58,58,62,58,56,59,56,57,59,58,56,60,56,59,60,57,65,60,58,58,60,58,56,56,213,214,219,208,203,218,202,218,58,74,58,215,197,217,196,206,212,216,220,
    59,70,68,59,62,63,70,56,60,59,62,58,64,60,60,59,62,53,56 };
static const unsigned char g_rec1[] = {
    204,202,208,206,213,218,209,220,215,207,200,218,224,216,211,212,217,220,222,213,50,60,60,59,57,57,59,60,62,67,62,70,72,55,54,60,56,57,55,58,56,57,58,
    57,55,54,57,54,53,55,59,58,64,57,55,50,57,56,53,56,58,60,61,63,56,53,60,62,57,52,61,61,0,0,215,203,210,211,218,212,202,220,217,221,210,216,206,188,
    204,211,220,216,211,208,213,64,59,56,58,56,55,61,69,69,71,55,60,58,58,57,58,60,55,54,58,56,60,58,57,58,58,55,56,56,58,55,54,59,55,54,65,59,58,62,56,
    62,60,58,59,59,59,55,55,59,58,58,59,62,56,59,59,58,57,56,62,206,206,208,209,212,211,221,204,201,210,201,220,206,203,210,206,207,207,208,207,67,73,73,
    71,73,70,76,73,50,54,49,54,57,51,59,58,54,59,51,55,52,55,58,58,60,59,57,60,54,55,51,55,59,58,52,62,54,55,63,59,55,54,58,58,53,62,60 };
static const unsigned char g_rec2[] = {
    210,218,198,219,209,216,211,204,213,227,220,216,214,209,218,214,216,212,55,57,48,48,54,52,52,40,51,52,51,57,65,51,56,51,67,52,62,60,57,58,62,79,66,72,
    74,68,70,58,64,56,56,58,57,54,58,58,58,58,58,63,56,55,60,56,52,58,55,58,65,54,58,61,0,0,0,0,0,0,0,0,0,0,0,0,210,208,216,215,214,60,52,50,66,54,56,60,
    60,62,60,63,60,64,62,61,62,57,60,60,58,59,61,60,60,60,60,61,62,60,58,59,60,56,57,60,57,60,58,59,66,58,59,62,60,64,62,62,62,58,54,58,55,55,69,72,68,72,
    70,68,71,70,54,54,53,54,57,68,60,51,60,57,58,58,57,0,206,219,212,184,215,207,202,208,220,221,200,209,214,218,206,200,206,212,207,217,60,58,61,69,67,
    57,58,58,58,56,53,59,55,66,54,57,58,65,60,58,58,56,59,51,58,58,54,52,50,58,53,56,56,54,60,69,59,55,57,52,53,59,63,58,51,62,59,63,53,54,58,57,56,55,54,
    57,54,54,56,60,57,58,54,51,52,54,56,56,58,58,62,58,62,58,58,60,59,52,55,56,67,64,74,71,69,75,69,64,67,69,69,70,67,77,72,72,67,67,68,66,70,60,60,63,64,
    64,62,61,61,60,60,63,60,62,59,63,64,62,65 };
static const unsigned char g_rec3[] = {
    178,189,180,172,186,187,190,182,185,184,189,179,184,176,190,187,185,188,191,174,183,185,194,185,179,194,180,178,183,179,176,176,178,185,188,185,186,
    186,176,192,188,192,191,56,52,61,52,53,58,68,59,60,57,54,54,59,59,62,57,58,58,59,58,62,54,59,55,58,59,59,60,57,60,62,60,60,62,61,62,60,61,52,56,55,59,
    56,62,64,60,56,60,56,57,57,57,59,61,60,57,58,58,57,58,48,54,55,59,53,60,54,59,64,63,47,66,66,61,59,56,53,48,50,48,58,54,59,62,61,65,74,61,64,54,67,60,
    61,54,56,55,52,58,60,48,54,62,55,57,57,59,58,52,52,54,49,51,56,53,54,58,56,53,53,54,55,58,58,55,49,55,56,54,45,43,42,44,43,41,45,48,46,48,44 };
static const unsigned char g_rec4[] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,61,61,61,58,64,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const unsigned char g_rec5[] = {
    0,0,0,56,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const unsigned char g_rec6[] = {
    0,61,57,60,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const unsigned char g_rec7[] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,66,65,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const unsigned char g_rec8[] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,64,60,58,60,60,65,59,60,61,57,54,59,60,55,60,60,58,59,58,58,62,67,63,60,60,62,62,59,62,62,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
static const unsigned char g_rec9[] = {
    55,56,54,51,59,59,57,54,53,53,57,53,60,60,58,59,57,61,62,60,58,59,58,58,57,59,61,64,60,58,59,59,60,62,62,61,62,59,66,66,62,61,57,60,64,60,65,66,62,60,
    59 };
// The length of each recording in samples, modulo 251. If it is different, it is another recording (another language, for example), and it is left alone.
static const unsigned char g_len0[] = {
    202,166,17,116,86,223,150,43,8,68,134,96,104,30,118,70,27,95,61,53,164,17,52,211,84,138,165,40,105,176,216,172,162,7,98,165,139,192,127,30,82,155,227,224,
    157,171,55,142,36,221,160,0,239,123,50,234,114,193,3,119,7,19,70,243,92,120,181,181,175,1,198,166,100,23,109,216,179,101,236,210,175,133,88,7,210,205,180,
    28,76,243,225,242,51,233,176,46,127,60,155,89,225,9,215,234,0,13 };
static const unsigned char g_len1[] = {
    123,26,88,74,180,97,72,218,133,138,193,192,155,84,129,111,180,220,151,42,185,194,247,93,140,199,173,116,81,180,215,71,107,30,55,202,126,7,180,225,84,46,
    206,225,120,60,77,33,62,144,91,193,234,213,157,44,219,1,219,239,158,39,206,1,161,144,57,187,70,152,231,115,35,216,15,0,40,70,117,57,133,31,38,238,202,149,
    212,128,142,217,207,51,42,19,141,95,157,98,220,220,41,43,21,238,52,223,38,82,176,53,169,170,178,198,96,222,246,217,127,204,55,123,213,221,18,247,10,40,65,
    6,135,106,146,67,24,48,217,195,181,61,94,176,181,38,38,221,90,181,28,159,242,213,63,4,122,95,128,39,86,132,99,43,3,174,201,130,158,244,238,84,169,38,161,
    214,218,110,233,160,181,174,100,8,106,79,87,126,240,176,166,143,91,244,97,207,21,68,113,233,243,90,140,219,115,152,143,32,196,193,215,101,55,46,124,141,
    11,141,53,90,225,185,66,162 };
static const unsigned char g_len2[] = {
    143,154,159,142,139,56,210,220,133,178,211,103,1,219,44,78,184,69,43,159,31,108,185,152,191,183,244,104,159,38,132,75,169,68,53,202,182,135,165,161,38,11,
    148,150,208,154,130,20,186,181,4,130,61,14,197,163,154,55,96,31,131,91,55,140,104,37,188,150,74,72,88,107,145,239,75,202,198,243,14,224,71,229,92,69,5,46,
    134,215,8,141,223,2,195,202,2,64,154,42,147,195,124,222,187,227,248,149,63,9,9,44,166,187,242,185,222,49,68,35,101,92,219,77,69,64,225,236,76,165,155,116,
    68,28,2,132,178,228,88,144,75,1,36,200,242,249,216,74,82,4,197,105,250,202,195,138,157,105,91,162,32,95,142,171,42,141,232,79,250,7,117,214,103,58,249,54,
    143,170,216,234,144,155,162,90,91,211,195,136,144,86,115,191,45,13,183,77,168,106,47,184,7,182,5,228,105,204,138,20,201,125,201,0,87,159,204,247,189,76,
    170,24,146,77,106,216,128,15,98,195,207,11,186,35,48,231,115,144,24,158,129,53,69,94,180,201,69,83,86,243,218,71,55,138,79,88,225,125,84,223,73,74,173,
    103,176,225,95,171,143,89,99,94,63,7,143,95,95,154,144,138,248,157,151,102,123,67,94,245,118,193,55,228,85,245,228,90,13,236,55,213,9,170,235,150,185,241,
    32 };
static const unsigned char g_len3[] = {
    149,238,246,33,39,22,148,93,70,192,210,246,208,154,32,231,53,224,16,97,14,100,103,70,174,171,14,200,169,104,138,72,114,218,21,25,195,181,29,158,35,183,
    207,142,61,50,224,103,247,171,230,66,210,74,235,128,192,111,203,92,2,171,57,53,211,8,86,23,32,123,172,247,70,0,178,200,172,65,200,202,96,81,110,150,160,
    11,141,56,184,246,121,110,32,102,53,71,200,200,155,13,213,159,141,204,88,104,37,62,115,4,93,131,111,12,24,42,226,39,102,192,91,139,211,90,217,101,0,75,44,
    135,63,229,90,2,46,202,194,104,125,104,148,48,66,198,192,152,242,74,44,249,184,11,138,82,152,214,201,171,27,93,221,75,160,249,221,229,105,118,182,95,88,
    140,118,28,155,18,133,151,147,181,51,190 };
static const unsigned char g_len4[] = {
    177,72,228,22,16,27,98,109,204,79,121,238,101,115,22,138,105,113,126,123,62,133,173,130,177,8,63,192,222,209,51,230,73,154,47,14,35,148,14,43,145,173,109,
    125,46 };
static const unsigned char g_len5[] = {
    192,186,192,159,0,117,226,51,22,151,46,212,84,178,170,139,168,115,17,3,37,236,194,151,78,138,201,231,44,201,247,43,210,236,209,214,72,210,178,30,73,228,
    230,230,220,5,39,64,26,242,160,69,249,27,239 };
static const unsigned char g_len6[] = {
    153,141,41,53,35,139,70,6,60,96,81,53,15,83,60,246,55,198,83,1,151,230,200,221,26,227,110,102,96,93,123,105,218,240,125,2,9,31,109,2,228,57,3,23,54,22,
    120 };
static const unsigned char g_len7[] = {
    91,72,175,170,157,44,173,102,49,130,119,219,70,207,195,130,105,207,130,68,82,154,117,174,145,1,110,161,103,216,30,109,212,90,212,208,243,142,134,45,162,
    120,160,235,167,198,203,38,17,51,247,201,178,246,92,57,8,16,56,80,45,18,9,122,150,110,123,112 };
static const unsigned char g_len8[] = {
    132,205,197,81,110,39,241,59,132,165,233,148,205,234,247,156,144,92,76,238,243,217,93,178,144,39,244,85,8,185,81,68,154,51,97,115,172,122,196,174,36,109,
    6,160,242,55,131,171,138,173,192,70,175,37,211,170,165,96,204,246,32,12,168,91,20,103,39,114,21,162,123,189,154,247,117,30,105,89,106,45,27,244,96,223,64,
    96,227,74,207,215,228,12,64,69,6,209,212,15,60,121,208,176,143,60,165,208,213,243,197,164,178,176,20,122,105,139,91,223,57,125,162,39,170,69,164,59,181,
    152,212,235,20 };
static const unsigned char g_len9[] = {
    88,82,133,43,166,48,60,224,119,179,184,194,31,225,39,63,6,19,53,114,127,167,115,250,205,230,89,173,185,65,17,53,163,208,111,246,96,179,137,173,217,224,
    197,183,70,101,144,115,149,246,194 };
struct Bank { const char* file; const unsigned char *level, *length; int n; };
static const Bank g_bank[] = {
    { "Bio2_DX_01_02_03_ALL_Stream", g_rec0, g_len0, 106 },
    { "Bio2_DX_04_05_06_ALL_Stream", g_rec1, g_len1, 222 },
    { "Bio2_DX_07_08_09_ALL_Stream", g_rec2, g_len2, 303 },
    { "Bio2_DX_DLC4_Stream", g_rec3, g_len3, 182 },
    { "Bio2_DX_03-EDU_SPC_Stream", g_rec4, g_len4, 45 },
    { "Bio2_DX_05-RED_SPC_Stream", g_rec5, g_len5, 55 },
    { "Bio2_DX_06-GAL_SPC_Stream", g_rec6, g_len6, 47 },
    { "Bio2_DX_07-ABY_SPC_Stream", g_rec7, g_len7, 68 },
    { "Bio2_DX_Common_SPC_Stream", g_rec8, g_len8, 131 },
    { "Bio2_DX_DLC3_Stream", g_rec9, g_len9, 51 } };
static const float LOGS = -20.3f, CALLS = -18.9f;         // Mark Meltzer's logs; Eleanor's childhood logs
typedef int (__stdcall *FnNewSound)(void*, const char*, u32, void*, void**);
typedef int (__stdcall *FnSub)(void*, int, void**);
typedef int (__stdcall *FnLen)(void*, u32*, u32);
static FnNewSound o_newSound; static FnSub o_sub; static FnLen f_length;
struct Opened { void* sound; int bank; };
static Opened g_open[64]; static int g_opens = 0;
struct Talk { void* ev; double at; float vol, base; };
struct Wait { void* sound; const Bank* bank; int index; double until; }; static Wait g_wait;                // a recording whose length is not known yet       // the log or call that started last
static Talk g_talk; static float g_recDb = 0; static double g_recAt = -1e9;
static void SetTalk(float db)
{
    float now = g_talk.vol * powf(10.0f, (g_talk.base + db) / 20.0f); if (now > 1.0f) now = 1.0f;
    f_setProp(g_talk.ev, P_VOLUME, &now, true);
}
static int __stdcall H_NewSound(void* sys, const char* name, u32 flags, void* ex, void** out)
{
    int r = o_newSound(sys, name, flags, ex, out);
    if (r || !out || !*out) return r;
    int bank = -1;
    if (name && !(flags & 0x10000800)) {                            // a file name, not a place in memory
        const char* f = name; for (const char* p = name; *p; p++) if (*p == '\\' || *p == '/') f = p + 1;
        for (int i = 0; i < (int)(sizeof(g_bank) / sizeof(g_bank[0])); i++) { size_t n = strlen(g_bank[i].file); if (!_strnicmp(f, g_bank[i].file, n) && (f[n] == '.' || !f[n])) bank = i; }
    }
    int k = 0; while (k < g_opens && g_open[k].sound != *out) k++;
    if (k < g_opens) g_open[k].bank = bank;
    else if (bank >= 0) { if (g_opens < 64) k = g_opens++; else { static int next = 0; k = next++ & 63; } g_open[k].sound = *out; g_open[k].bank = bank; }
    return r;
}
static void Recording(void* parent, int index, void* sound)
{
    int k = 0; while (k < g_opens && g_open[k].sound != parent) k++;
    if (k == g_opens || g_open[k].bank < 0) return;
    const Bank* b = &g_bank[g_open[k].bank]; if (index < 0 || index >= b->n || !b->level[index]) return;
    g_wait.sound = sound; g_wait.bank = b; g_wait.index = index; g_wait.until = NowMs() + 3000.0;
}
// The game opens these files in the background, so FMOD knows the length of a recording only a moment later, but before it can be heard.
static void Measured()
{
    if (!g_wait.sound) return;
    u32 length = 0; int r = f_length ? f_length(g_wait.sound, &length, 2) : 1; if (r == 54 && NowMs() < g_wait.until) return;          // 2 = in samples; 54 = not ready yet
    const Bank* b = g_wait.bank; int index = g_wait.index; g_wait.sound = 0; if (r) return;
    if (length % 251 != b->length[index]) return;                           // not the recording that was measured
    int v = b->level[index]; bool log = v >= 128; float loud = -(float)(v & 127) / 4.0f, db = (log ? LOGS : CALLS) - loud; double now = NowMs();
    g_recDb = db; g_recAt = now;
    if (g_talk.ev && now - g_talk.at < 3000.0) { SetTalk(db); g_talk.ev = 0; g_recAt = -1e9; }
}
static int __stdcall H_Sub(void* parent, int index, void** out)
{
    const BYTE* from = (const BYTE*)_ReturnAddress(); int r = o_sub(parent, index, out);
    // the game also walks through whole files when it opens them; there the code goes on with "cmp dword ptr [ebp+8], 0"
    if (!r && out && *out && f_setProp && g_tweaks && g_mixOk && !(from[0] == 0x83 && from[1] == 0x7D && from[2] == 0x08)) {
        __try { Recording(parent, index, *out); } __except (EXCEPTION_EXECUTE_HANDLER) { g_talk.ev = 0; }
    }
    return r;
}

// The group of a sound, and how many dB it is changed by because of its group. false = a group that is left alone
static bool GroupChange(void* ev, const char* name, float* db, bool* talk)
{
    static char at[8][32]; int n = 0; void* c = 0; *db = 0; *talk = false;   // from the sound's own group up to the top
    if (f_evCat(ev, &c)) return false;
    while (c && n < 8) {
        char* t = 0; if (Fn<int (__stdcall*)(void*, int*, char**)>(c, 0)(c, 0, &t) || !t) return false;
        strncpy(at[n], t, 31); at[n][31] = 0; n++;
        void* up = 0; if (Fn<Fn1>(c, 6)(c, &up) || up == c) break;
        c = up;
    }
    if (n > 1 && !_stricmp(at[0], "NPC") && !_stricmp(at[1], "Weapons")) {
        if (_stricmp(name, "securityBot_miniGun") && _stricmp(name, "MACH_TURT_MiniGun_Firing")) *db = -g_guns;
        return true;
    }
    int k = 0; while (k < n && _stricmp(at[k], "Dialogue")) k++;
    if (k == n || k == 0) return false;
    const char *inner = at[k - 1], *own = k > 1 ? at[k - 2] : "";
    float gain = 0;                                                         // against the ini
    if (!_stricmp(inner, "RadiosLogs") || !_stricmp(inner, "AlexTheGreat")) {
        gain = g_up;
        int mode = 0; f_getProp(ev, P_MODE, &mode, false);
        if (!(mode & IS_3D) && !HasText(name, "PairBond")) {                // not the ones that come from a place in the level, and not the scripted scenes
            *talk = true;                                                   // until the recording is known: what most of them need
            gain += !_stricmp(name, "Main_NonCritLogs") ? (g_den ? -5.8f : 0.0f) : -4.3f;
        }
    }
    else if (!_stricmp(inner, "CarriedGatherers") || !_stricmp(own, "Gatherers")) {
        float own1 = 1.0f; f_getProp(ev, P_VOLUME, &own1, false);
        gain = g_up + (own1 < 0.8f ? 2.0f : 0.0f);                          // some of her lines are louder than the rest already
    }
    else if (!_stricmp(own, "Aggressors")) gain = g_up;                             // splicers, Alphas
    else if (!_strnicmp(name, "BigSister", 9)) gain = 2.0f;
    else if (!_stricmp(own, "Protectors")) gain = g_up;
    else if (!_stricmp(name, "PRE_GathererCommentBigSister")) gain = g_lift + g_sister;
    *db = gain - g_lift;
    return true;
}
static void StartSound(void* ev)
{
    char* name = 0; if (f_evInfo(ev, 0, &name, 0) || !name) return;
    const Fix* f = 0; if (g_fixes) for (int i = 0; i < (int)(sizeof(g_fix) / sizeof(g_fix[0])); i++) if (!_stricmp(name, g_fix[i].name)) { f = &g_fix[i]; break; }
    float extra = 0; bool talk = false, change = g_tweaks && g_mixOk && GroupChange(ev, name, &extra, &talk);
    if (g_fixes) for (int i = 0; i < (int)(sizeof(g_loud) / sizeof(g_loud[0])); i++) if (Fits(name, g_loud[i].name)) { extra += g_loud[i].up; change = true; }
    if (!f) {
        if (!change) return;
        float was = 0; if (f_getProp(ev, P_VOLUME, &was, false)) return;        // always from the original, so nothing adds up
        float now = was * powf(10.0f, extra / 20.0f); if (now > 1.0f) now = 1.0f;
        f_setProp(ev, P_VOLUME, &now, true);
        if (talk) {
            g_talk.ev = ev; g_talk.at = NowMs(); g_talk.vol = was; g_talk.base = g_up - g_lift;
            if (g_talk.at - g_recAt < 1500.0) SetTalk(g_recDb);             // in case the game picked the recording first
        }
        return;
    }
    int curve = 0; float full = 0, end = 0, vol = 0;                // the original values from the game's sound files
    if (f_getProp(ev, P_CURVE, &curve, false) || f_getProp(ev, P_FULL, &full, false) || f_getProp(ev, P_END, &end, false) || f_getProp(ev, P_VOLUME, &vol, false)) return;
    if (curve != f->curve || fabsf(full - f->was) > 1.0f || end <= full || end <= f->full) return;       // not what the game normally has: leave it
    if (curve == C_LINEAR) {                                        // out of earshot in the game: stays that way
        Vec p, v, o, ep, ev2, fw, up; float d = -1.0f;
        if (g_evSys && !f_evPos(ev, &p, &v, &o) && !f_ear(g_evSys, 0, &ep, &ev2, &fw, &up)) { float x = p.x - ep.x, y = p.y - ep.y, z = p.z - ep.z; d = sqrtf(x * x + y * y + z * z); }
        if (d >= end) { SetFade(ev, curve, full, end); f_setProp(ev, P_VOLUME, &vol, true); return; }
    }
    float now = vol * powf(10.0f, (extra - f->down) / 20.0f); if (now > 1.0f) now = 1.0f;
    if (!SetFade(ev, C_LOG, f->full, end) || f_setProp(ev, P_VOLUME, &now, true)) { SetFade(ev, curve, full, end); f_setProp(ev, P_VOLUME, &vol, true); }
}
static int __stdcall H_Start(void* ev)
{
    if (f_setProp) { __try { StartSound(ev); } __except (EXCEPTION_EXECUTE_HANDLER) { f_setProp = 0; } }
    NoteBoost(ev);
    return o_start(ev);
}
static bool ConnectFade(BYTE* base)
{
    HMODULE h = GetModuleHandleA("fmod_event.dll"); if (!h) return false;
    F(f_evInfo,  FnEvInfo, "?getInfo@Event@FMOD@@QAG?AW4FMOD_RESULT@@PAHPAPADPAUFMOD_EVENT_INFO@@@Z");
    F(f_getProp, FnProp,   "?getPropertyByIndex@Event@FMOD@@QAG?AW4FMOD_RESULT@@HPAX_N@Z");
    F(f_evPos,   FnPos,    "?get3DAttributes@Event@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_VECTOR@@00@Z");
    F(f_ear,     FnEar,    "?get3DListenerAttributes@EventSystem@FMOD@@QAG?AW4FMOD_RESULT@@HPAUFMOD_VECTOR@@000@Z");
    F(f_evCat,   Fn1,      "?getCategory@Event@FMOD@@QAG?AW4FMOD_RESULT@@PAPAVEventCategory@2@@Z");
    F(f_setProp, FnProp,   "?setPropertyByIndex@Event@FMOD@@QAG?AW4FMOD_RESULT@@HPAX_N@Z");
    if (!f_evInfo || !f_getProp || !f_evPos || !f_ear || !f_evCat) f_setProp = 0;
    return f_setProp && Swap(FindImport(base, "fmod_event.dll", "?start@Event@FMOD@@QAG?AW4FMOD_RESULT@@XZ"), (void*)H_Start, &o_start);
}

// ---------------------------------------------------------------- 3D headphone sound (Steam Audio by Valve, phonon.dll)
// Normally FMOD only makes a sound louder on one side. Here every sound that has a place in the level gets what the two ears would really hear from there:
// front, back, above and below. FMOD keeps doing everything else: fading, volumes, mixes, pitch, muffling. The reverb takes its sound before this step.
//   sound -> Tap (takes the sound out of FMOD's own path) -> FMOD's left/right step (gets silence)
//            Ears (puts it back in with the 3D effect)    -> the same group of sounds, at the volume that FMOD has just calculated
// Tap and Ears are FMOD's own kind of effect units. They run on FMOD's mixing thread: no file, no memory and no Windows function is used in them.
typedef int (__stdcall *IplNewContext)(void* settings, void** context);
typedef int (__stdcall *IplNewHrtf)(void* context, void* audio, void* settings, void** hrtf);
typedef int (__stdcall *IplNewEffect)(void* context, void* audio, void* settings, void** effect);
typedef void (__stdcall *IplReset)(void* effect);
typedef int (__stdcall *IplApply)(void* effect, void* params, void* in, void* out);
struct IplBuffer { int channels, samples; float** data; };
struct IplParams { float dir[3]; int smooth; float blend; void* hrtf; float* delays; };
struct IplAudio { int rate, frame; };
struct IplHrtf { int type; const char* file; const void* data; int size; float volume; int norm; };
struct IplContext { u32 version; void *log, *alloc, *free; int simd, flags; };
static IplReset i_reset; static IplApply i_apply; static void *g_ctx = 0, *g_hrtf = 0;

typedef int (__stdcall *Fn2)(void*, void*, void*);
typedef int (__stdcall *Fn3)(void*, int, void*, void*);
typedef int (__stdcall *FnF)(void*, float);
typedef int (__stdcall *FnLev)(void*, int, float*, int);
typedef int (__stdcall *FnB)(void*, bool);
typedef int (__stdcall *FnBB)(void*, bool, bool);
typedef int (__stdcall *FnEar5)(void*, int, Vec*, Vec*, Vec*, Vec*);
static Fn1 h_mode, h_head, h_getMix, h_block; static Fn2 h_pos, h_addDsp, h_addInput; static Fn3 h_output; static FnF h_setMix; static FnLev h_getLev, h_setLev; static FnBB h_cut; static FnB h_active;
static Fn0 h_lock, h_unlock; static FnEar5 h_ear; static FnB o_pause; static CRITICAL_SECTION g_3dLock;

enum { SPOTS = 128, FRAME = 2048 };
struct Spot {
    void *ch, *head, *group, *tap, *ears, *link, *fx;       // the FMOD sound, its last own unit, its group, our two units, the way back in, Steam Audio's memory
    volatile float dir[3], blend; volatile long fresh, clean; bool used; float gain;
};
static Spot g_spot[SPOTS]; static bool g_3d = false; static int g_frame = 0, g_speakers = 2; static Spot* g_making = 0;
static float g_raw[SPOTS][FRAME]; static float g_earL[FRAME], g_earR[FRAME];
static float g_even = 0.8035f;                               // keeps the average loudness as it was

struct DspState { void* unit; void* own; WORD mask; };
static int __stdcall OnMake(DspState* s) { s->own = g_making; return 0; }
static int __stdcall Tap(DspState* s, float* in, float* out, u32 length, int chIn, int chOut)
{
    Spot* p = (Spot*)s->own; float* raw = g_raw[p - g_spot];
    if (!p->used || length != (u32)g_frame || chIn < 1 || chIn > 2) {       // not ours at the moment: the sound goes on the normal way
        for (u32 i = 0; i < length; i++) for (int c = 0; c < chOut; c++) out[i * chOut + c] = c < chIn ? in[i * chIn + c] : 0.0f;
        p->fresh = 0; return 0;
    }
    if (chIn == 1) memcpy(raw, in, length * 4); else for (u32 i = 0; i < length; i++) raw[i] = in[i * 2] + in[i * 2 + 1];
    memset(out, 0, length * chOut * 4);
    p->fresh = 1; return 0;
}
static int __stdcall Ears(DspState* s, float*, float* out, u32 length, int, int chOut)
{
    Spot* p = (Spot*)s->own; memset(out, 0, length * chOut * 4);
    if (!p->fresh || !p->used || chOut < 2 || length != (u32)g_frame) return 0;
    p->fresh = 0;
    if (p->clean) { p->clean = 0; i_reset(p->fx); }
    float *in1[1] = { g_raw[p - g_spot] }, *out2[2] = { g_earL, g_earR };
    IplBuffer i = { 1, (int)length, in1 }, o = { 2, (int)length, out2 };
    IplParams q; q.dir[0] = p->dir[0]; q.dir[1] = p->dir[1]; q.dir[2] = p->dir[2]; q.smooth = 1; q.blend = p->blend; q.hrtf = g_hrtf; q.delays = 0;
    i_apply(p->fx, &q, &i, &o);
    for (u32 k = 0; k < length; k++) { out[k * chOut] = g_earL[k]; out[k * chOut + 1] = g_earR[k]; }
    return 0;
}
// where the sound is, seen from the head: right, up, back
static bool Aim(Spot* p)
{
    Vec at, v, ear, ev, fw, up; if (h_pos(p->ch, &at, &v) || h_ear(g_sys, 0, &ear, &ev, &fw, &up)) return false;
    float x = at.x - ear.x, y = at.y - ear.y, z = at.z - ear.z, d = sqrtf(x * x + y * y + z * z);
    if (!(d >= 0.0f && d < 1e9f)) return false;
    if (d < 1.0f) { p->dir[0] = 0; p->dir[1] = 0; p->dir[2] = -1; p->blend = 0; return true; }
    Vec r = { up.y * fw.z - up.z * fw.y, up.z * fw.x - up.x * fw.z, up.x * fw.y - up.y * fw.x };
    float a = (r.x * x + r.y * y + r.z * z) / d, b = (up.x * x + up.y * y + up.z * z) / d, c = -(fw.x * x + fw.y * y + fw.z * z) / d, n = sqrtf(a * a + b * b + c * c);
    if (!(n > 0.01f)) return false;
    p->dir[0] = a / n; p->dir[1] = b / n; p->dir[2] = c / n;
    p->blend = d >= 0.5f * UNITS ? 1.0f : d / (0.5f * UNITS);               // right at the head there is no direction
    return true;
}
// FMOD's own volume for this sound at this moment: distance, volume, mutes; the left/right step always adds up to 1
static float FmodGain(void* link)
{
    float mix = 0, sum = 0; if (h_getMix(link, &mix)) return 0;
    for (int s = 0; s < g_speakers; s++) { float l[2] = { 0, 0 }; if (!h_getLev(link, s, l, 2)) sum += l[0] * l[0]; }
    return mix * sqrtf(sum);
}
static void LetGo(Spot* p, bool tap)
{
    p->used = false; h_lock(g_sys); h_cut(p->ears, true, true); if (tap) h_cut(p->tap, true, true); h_unlock(g_sys); p->ch = 0;
}
static bool Take(void* ch)
{
    u32 mode = 0; if (h_mode(ch, &mode) || !(mode & IS_3D) || (mode & 0x40000)) return false;      // no place in the level, or one that moves with the head
    void *head = 0, *group = 0, *link = 0; if (h_head(ch, &head) || h_output(head, 0, &group, &link) || !group || !link) return false;
    Spot* p = 0; for (int i = 0; i < SPOTS; i++) if (!g_spot[i].used) { p = &g_spot[i]; break; }
    if (!p) return false;
    p->ch = ch; p->head = head; p->group = group; if (!Aim(p)) return false;
    p->fresh = 0; p->clean = 1; p->gain = FmodGain(link) * g_even;
    h_lock(g_sys);
    int a = h_addInput(group, p->ears, &p->link), b = a ? -1 : h_addDsp(ch, p->tap, 0);
    if (!a && !b) {
        for (int s = 0; s < g_speakers; s++) { float l[2] = { s == 0 ? 1.0f : 0.0f, s == 1 ? 1.0f : 0.0f }; h_setLev(p->link, s, l, 2); }
        h_setMix(p->link, p->gain); h_active(p->ears, true); p->used = true;
    } else if (!a) h_cut(p->ears, true, true);
    h_unlock(g_sys);
    return p->used;
}
static Spot* SpotOf(void* ch) { for (int i = 0; i < SPOTS; i++) if (g_spot[i].used && g_spot[i].ch == ch) return &g_spot[i]; return 0; }
// after each update of FMOD: follow all sounds
static void Follow()
{
    for (int i = 0; i < SPOTS; i++) {
        Spot* p = &g_spot[i]; if (!p->used) continue;
        BYTE on = 0; void *head = 0, *group = 0, *link = 0;
        if (f_playing(p->ch, &on) || !on) { LetGo(p, true); continue; }
        if (h_head(p->ch, &head) || h_output(head, 0, &group, &link) || head != p->head || group != p->group) {     // FMOD gave the sound another place in its mixer
            void* ch = p->ch; LetGo(p, true); Take(ch); continue;
        }
        Aim(p); float g = FmodGain(link) * g_even; if (g != p->gain) { p->gain = g; h_setMix(p->link, g); }
    }
}
static void Follow3D()
{
    EnterCriticalSection(&g_3dLock); __try { Follow(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_3d = false; } LeaveCriticalSection(&g_3dLock);
}

// Sounds that are at full volume already and still too quiet: a unit of ours makes them louder than FMOD can and rounds off
// the highest peaks, otherwise the soft peaks part would turn all of it down again.
struct Boost { const char* name; float db, bass, knee, roof; };               // dB, dB more below 200 Hz, where the rounding starts, where it ends
static const Boost g_boost[] = {
    { "WEAP_LASR_Burst_Fire*",   3, 0,    0.46f, 0.81f }, { "WEAP_LASR_Burst_Start*", 3, 0, 0.46f, 0.81f }, { "WEAP_LASR_Burst_Hold*", 3, 0, 0.46f, 0.81f },     // the player's Burst Cell
    { "EFCT_EXPL_can",           0.5f, 5, 0.7f, 1.5f },                    // frag grenades and proximity mines: as heavy as a rocket
    { "EFCT_EXPL_stickygrenade", 2, 7,    0.7f, 1.5f },
};
enum { BOOSTS = 32, GROUPS = 32 };
struct Booster { void *unit, *ch; volatile float by, low; float knee, roof, z[2]; };
static Booster g_booster[BOOSTS]; static Booster* g_boostMaking = 0; static bool g_boostOn = false; static Fn1 b_evGroup, b_chGroup, b_parent; static Fn2 b_add; static FnBB b_cut;
struct LoudGroup { void* group; const Boost* b; }; static LoudGroup g_loudGroup[GROUPS]; static int g_loudGroups = 0, g_loudNext = 0;        // groups of the sounds in the list above
static int __stdcall BoostMake(DspState* s) { s->own = g_boostMaking; return 0; }
static int __stdcall BoostRun(DspState* s, float* in, float* out, u32 length, int chIn, int chOut)
{
    Booster* u = (Booster*)s->own; float by = u->by, low = u->low, knee = u->knee, roof = u->roof;
    for (u32 i = 0; i < length; i++) for (int c = 0; c < chOut; c++) {
        float v = c < chIn ? in[i * chIn + c] * by : 0.0f;
        if (low > 0 && c < 2) { u->z[c] += 0.02584f * (v - u->z[c]); v += u->z[c] * low; }      // the part below 200 Hz (at 48000 Hz), once more
        float a = fabsf(v); if (a > knee) { a = knee + (roof - knee) * tanhf((a - knee) / (roof - knee)); v = v < 0 ? -a : a; }
        out[i * chOut + c] = v;
    }
    for (int c = 0; c < 2; c++) if (fabsf(u->z[c]) < 1e-12f) u->z[c] = 0;
    return 0;
}
static void StartBoost(HMODULE h)                   // called once FMOD runs, before the 3D part
{
    InitializeCriticalSection(&g_3dLock); if (!g_fixes) return;
    HMODULE fe = GetModuleHandleA("fmod_event.dll"); if (fe) b_evGroup = (Fn1)(size_t)GetProcAddress(fe, "?getChannelGroup@Event@FMOD@@QAG?AW4FMOD_RESULT@@PAPAVChannelGroup@2@@Z");
    F(b_chGroup, Fn1, "?getChannelGroup@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAPAVChannelGroup@2@@Z");
    F(b_parent, Fn1, "?getParentGroup@ChannelGroup@FMOD@@QAG?AW4FMOD_RESULT@@PAPAV12@@Z");
    F(b_add,   Fn2,  "?addDSP@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAVDSP@2@PAPAVDSPConnection@2@@Z");
    F(b_cut,   FnBB, "?disconnectAll@DSP@FMOD@@QAG?AW4FMOD_RESULT@@_N0@Z");
    FnNewDsp make = (FnNewDsp)(size_t)GetProcAddress(h, "?createDSP@System@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_DSP_DESCRIPTION@@PAPAVDSP@2@@Z");
    if (!make || !b_evGroup || !b_chGroup || !b_parent || !b_add || !b_cut || !f_playing) return;
    static u32 d[32]; strcpy((char*)d, "3DSoundAndAudioBalance boost"); d[8] = 0x10100; d[10] = (u32)(size_t)BoostMake; d[13] = (u32)(size_t)BoostRun;
    for (int i = 0; i < BOOSTS; i++) { g_boostMaking = &g_booster[i]; g_booster[i].by = 1; g_booster[i].knee = 1; g_booster[i].roof = 2; if (make(g_sys, d, &g_booster[i].unit)) return; }
    g_boostOn = true;
}
static void NoteGroup(void* ev)                     // before a sound starts: is it one of the list?
{
    char* name = 0; if (f_evInfo(ev, 0, &name, 0) || !name) return;
    const Boost* b = 0; for (int i = 0; i < (int)(sizeof(g_boost) / sizeof(g_boost[0])); i++) if (Fits(name, g_boost[i].name)) { b = &g_boost[i]; break; }
    if (!b && !g_loudGroups) return;
    void* group = 0; if (b_evGroup(ev, &group) || !group) return;
    int at = -1; for (int i = 0; i < g_loudGroups; i++) if (g_loudGroup[i].group == group) at = i;
    if (!b) { if (at >= 0) g_loudGroup[at].group = 0; return; }              // FMOD uses the group for something else now
    if (at < 0) { at = g_loudNext++ % GROUPS; if (g_loudGroups < GROUPS) g_loudGroups++; }
    g_loudGroup[at].group = group; g_loudGroup[at].b = b;
}
static void AddBoost(void* ch)                      // a sound is about to be heard: does it belong to one of those groups?
{
    if (!g_loudGroups) return;
    void* group = 0; const Boost* b = 0; if (b_chGroup(ch, &group)) return;
    for (int up = 0; up < 3 && group && !b; up++) {
        for (int i = 0; i < g_loudGroups; i++) if (g_loudGroup[i].group == group) b = g_loudGroup[i].b;
        void* above = 0; if (b_parent(group, &above)) break;
        group = above;
    }
    if (!b) return;
    Booster* u = 0;
    for (int i = 0; i < BOOSTS; i++) { if (g_booster[i].ch == ch) return; if (!g_booster[i].ch && !u) u = &g_booster[i]; }
    if (!u) return;
    u->by = powf(10.0f, b->db / 20.0f); u->low = powf(10.0f, b->bass / 20.0f) - 1.0f; u->knee = b->knee; u->roof = b->roof; u->z[0] = u->z[1] = 0; if (!b_add(ch, u->unit, 0)) u->ch = ch;
}
static void NoteBoost(void* ev)
{
    if (!g_boostOn) return;
    EnterCriticalSection(&g_3dLock);
    __try { NoteGroup(ev); } __except (EXCEPTION_EXECUTE_HANDLER) { g_boostOn = false; }
    LeaveCriticalSection(&g_3dLock);
}
static void FollowBoost()                           // after each update of FMOD: units of sounds that are over are free again
{
    if (!g_boostOn) return;
    EnterCriticalSection(&g_3dLock);
    __try { for (int i = 0; i < BOOSTS; i++) { BYTE on = 0; Booster* u = &g_booster[i]; if (u->ch && (f_playing(u->ch, &on) || !on)) { b_cut(u->unit, true, true); u->ch = 0; } } }
    __except (EXCEPTION_EXECUTE_HANDLER) { g_boostOn = false; }
    LeaveCriticalSection(&g_3dLock);
}
// the last step before a sound is heard: FMOD's event part has set everything else by then
static int __stdcall H_Pause(void* ch, bool pause)
{
    if (!pause && g_boostOn) {
        EnterCriticalSection(&g_3dLock);
        __try { AddBoost(ch); } __except (EXCEPTION_EXECUTE_HANDLER) { g_boostOn = false; }
        LeaveCriticalSection(&g_3dLock);
    }
    if (!g_3d || pause) return o_pause(ch, pause);
    Spot* p = 0; int r = 0; bool done = false;
    EnterCriticalSection(&g_3dLock);
    __try {
        p = SpotOf(ch); if (!p && Take(ch)) p = SpotOf(ch);
        r = o_pause(ch, pause); done = true;
        void *group = 0, *link = 0;                                         // FMOD knows the volume only now
        if (p && !h_output(p->head, 0, &group, &link) && group == p->group) { p->gain = FmodGain(link) * g_even; h_setMix(p->link, p->gain); }
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_3d = false; }
    LeaveCriticalSection(&g_3dLock);
    return done ? r : o_pause(ch, pause);
}
// loads Steam Audio and makes the units; called once FMOD runs
static bool Start3D(HMODULE h, int rate, int speakers)
{
    char file[MAX_PATH + 16]; strcpy(file, g_ini); char* e = strrchr(file, '\\'); strcpy(e ? e + 1 : file, "phonon.dll");
    HMODULE ph = LoadLibraryA(file); if (!ph) return false;
    #define I(var, type, name) type var = (type)(size_t)GetProcAddress(ph, name)
    I(newCtx, IplNewContext, "_iplContextCreate@8"); I(newHrtf, IplNewHrtf, "_iplHRTFCreate@16"); I(newFx, IplNewEffect, "_iplBinauralEffectCreate@16");
    i_reset = (IplReset)(size_t)GetProcAddress(ph, "_iplBinauralEffectReset@4"); i_apply = (IplApply)(size_t)GetProcAddress(ph, "_iplBinauralEffectApply@16");
    if (!newCtx || !newHrtf || !newFx || !i_reset || !i_apply) return false;
    F(h_mode,     Fn1,   "?getMode@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAI@Z");
    F(h_head,     Fn1,   "?getDSPHead@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAPAVDSP@2@@Z");
    F(h_pos,      Fn2,   "?get3DAttributes@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_VECTOR@@0@Z");
    F(h_addDsp,   Fn2,   "?addDSP@Channel@FMOD@@QAG?AW4FMOD_RESULT@@PAVDSP@2@PAPAVDSPConnection@2@@Z");
    F(h_addInput, Fn2,   "?addInput@DSP@FMOD@@QAG?AW4FMOD_RESULT@@PAV12@PAPAVDSPConnection@2@@Z");
    F(h_output,   Fn3,   "?getOutput@DSP@FMOD@@QAG?AW4FMOD_RESULT@@HPAPAV12@PAPAVDSPConnection@2@@Z");
    F(h_cut,      FnBB,  "?disconnectAll@DSP@FMOD@@QAG?AW4FMOD_RESULT@@_N0@Z");
    F(h_active,   FnB,   "?setActive@DSP@FMOD@@QAG?AW4FMOD_RESULT@@_N@Z");
    F(h_getMix,   Fn1,   "?getMix@DSPConnection@FMOD@@QAG?AW4FMOD_RESULT@@PAM@Z");
    F(h_setMix,   FnF,   "?setMix@DSPConnection@FMOD@@QAG?AW4FMOD_RESULT@@M@Z");
    F(h_getLev,   FnLev, "?getLevels@DSPConnection@FMOD@@QAG?AW4FMOD_RESULT@@W4FMOD_SPEAKER@@PAMH@Z");
    F(h_setLev,   FnLev, "?setLevels@DSPConnection@FMOD@@QAG?AW4FMOD_RESULT@@W4FMOD_SPEAKER@@PAMH@Z");
    F(h_lock,     Fn0,   "?lockDSP@System@FMOD@@QAG?AW4FMOD_RESULT@@XZ");
    F(h_unlock,   Fn0,   "?unlockDSP@System@FMOD@@QAG?AW4FMOD_RESULT@@XZ");
    F(h_ear,      FnEar5,"?get3DListenerAttributes@System@FMOD@@QAG?AW4FMOD_RESULT@@HPAUFMOD_VECTOR@@000@Z");
    F(h_block,    Fn1,   "?getDSPBufferSize@System@FMOD@@QAG?AW4FMOD_RESULT@@PAIPAH@Z");
    FnNewDsp make = (FnNewDsp)(size_t)GetProcAddress(h, "?createDSP@System@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_DSP_DESCRIPTION@@PAPAVDSP@2@@Z");
    if (!make || !f_playing || !h_mode || !h_head || !h_pos || !h_addDsp || !h_addInput || !h_output || !h_cut || !h_active || !h_getMix || !h_setMix || !h_getLev || !h_setLev || !h_lock || !h_unlock || !h_ear || !h_block) return false;
    int block = 0, number = 0; ((Fn2)(size_t)h_block)(g_sys, &block, &number);
    if (block < 64 || block > FRAME) return false;
    IplContext c = { 0x040801, 0, 0, 0, 3, 0 }; IplAudio a = { rate, block }; IplHrtf t = { 0, 0, 0, 0, 1.0f, 1 };
    int r = newCtx(&c, &g_ctx); if (!r) r = newHrtf(g_ctx, &a, &t, &g_hrtf);
    if (r) return false;
    static u32 d1[32], d2[32]; strcpy((char*)d1, "3DSoundAndAudioBalance tap"); strcpy((char*)d2, "3DSoundAndAudioBalance ears");
    d1[8] = d2[8] = 0x10100; d2[9] = 2; d1[10] = d2[10] = (u32)(size_t)OnMake; d1[13] = (u32)(size_t)Tap; d2[13] = (u32)(size_t)Ears;
    for (int i = 0; i < SPOTS && !r; i++) {
        g_making = &g_spot[i]; void* set[1] = { g_hrtf };
        r = make(g_sys, d1, &g_spot[i].tap); if (!r) r = make(g_sys, d2, &g_spot[i].ears); if (!r) r = newFx(g_ctx, &a, set, &g_spot[i].fx);
    }
    if (r) return false;
    g_frame = block; g_speakers = speakers < 1 ? 2 : speakers > 8 ? 8 : speakers; g_3d = true;
    return true;
}
static int __stdcall H_Update(void* ev)
{
    g_evSys = ev;
    __try { Measured(); } __except (EXCEPTION_EXECUTE_HANDLER) { g_wait.sound = 0; }
    int r = o_update(ev);
    FollowBoost();
    if (g_3d) Follow3D();
    TryScream();
    return r;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        HMODULE other = GetModuleHandleA("dsound.dll"); if (other && GetProcAddress(other, "Bioshock2AudioFixVersion")) return TRUE;       // another audio mod does the same: stay off
        QueryPerformanceFrequency(&g_qf); QueryPerformanceCounter(&g_q0);
        char p[MAX_PATH]; GetModuleFileNameA(mod, p, MAX_PATH - 1); p[MAX_PATH - 1] = 0;
        char* s = strrchr(p, '\\'); if (!s || (s - p) + 40 > MAX_PATH) return TRUE;
        strcpy(s + 1, "3DSoundAndAudioBalance.ini"); strcpy(g_ini, p);
        g_way     = (int)GetPrivateProfileIntA("Sound", "Surround", 1, g_ini);
        g_tweaks  = GetPrivateProfileIntA("Sound", "MixTweaks", 1, g_ini) != 0;
        g_fixes   = GetPrivateProfileIntA("Sound", "SoundFixes", 1, g_ini) != 0;
        g_soft    = GetPrivateProfileIntA("Sound", "SoftPeaks", 1, g_ini) != 0;
        g_scream  = GetPrivateProfileIntA("Sound", "AlphaScream", 1, g_ini) != 0;
        g_wantMax = (int)GetPrivateProfileIntA("Sound", "MaxSounds", 128, g_ini);
        if (g_wantMax < 32) g_wantMax = 32;
        if (g_wantMax > 128) g_wantMax = 128;       // the game lets FMOD keep track of 128, more can never play
        BYTE* base = (BYTE*)GetModuleHandleA(NULL);
        u32 pe, size, text; memcpy(&pe, base + 0x3C, 4); memcpy(&size, base + pe + 0x50, 4); memcpy(&text, base + pe + 0x1C, 4);
        g_exeA = base; g_exeB = base + size; g_textB = base + 0x1000 + text; if (g_textB > g_exeB) g_textB = g_exeB;
        BYTE *fm = (BYTE*)GetModuleHandleA("fmodex.dll"), *fe = (BYTE*)GetModuleHandleA("fmod_event.dll"); if (!fm || !fe) return TRUE;         // not the Remaster
        f_length = (FnLen)(size_t)GetProcAddress((HMODULE)fm, "?getLength@Sound@FMOD@@QAG?AW4FMOD_RESULT@@PAII@Z");
        Swap(FindImport(base, "fmodex.dll", "?getDriverCaps@System@FMOD@@QAG?AW4FMOD_RESULT@@HPAIPAHPAW4FMOD_SPEAKERMODE@@@Z"), (void*)H_Caps, &o_caps);
        Swap(FindImport(base, "fmodex.dll", "?setSpeakerMode@System@FMOD@@QAG?AW4FMOD_RESULT@@W4FMOD_SPEAKERMODE@@@Z"), (void*)H_Mode, &o_mode);
        Swap(FindImport(base, "fmodex.dll", "?setSoftwareFormat@System@FMOD@@QAG?AW4FMOD_RESULT@@HW4FMOD_SOUND_FORMAT@@HHW4FMOD_DSP_RESAMPLER@@@Z"), (void*)H_Format, &o_format);
        Swap(FindImport(base, "fmodex.dll", "?setAdvancedSettings@System@FMOD@@QAG?AW4FMOD_RESULT@@PAUFMOD_ADVANCEDSETTINGS@@@Z"), (void*)H_Adv, &o_adv);
        Swap(FindImport(base, "fmodex.dll", "?getSpeakerMode@System@FMOD@@QAG?AW4FMOD_RESULT@@PAW4FMOD_SPEAKERMODE@@@Z"), (void*)H_GetMode, &o_getMode);
        Swap(FindImport(base, "fmod_event.dll", "?init@EventSystem@FMOD@@QAG?AW4FMOD_RESULT@@HIPAXI@Z"), (void*)H_Init, &o_init);
        Swap(FindImport(base, "fmod_event.dll", "?update@EventSystem@FMOD@@QAG?AW4FMOD_RESULT@@XZ"), (void*)H_Update, &o_update);
        Swap(FindImport(base, "kernel32.dll", "CreateFileW"), (void*)H_Open, &o_open);
        ConnectFade(base);
        Swap(FindImport(base, "fmodex.dll", "?createSound@System@FMOD@@QAG?AW4FMOD_RESULT@@PBDIPAUFMOD_CREATESOUNDEXINFO@@PAPAVSound@2@@Z"), (void*)H_NewSound, &o_newSound);
        Swap(FindImport(base, "fmodex.dll", "?getSubSound@Sound@FMOD@@QAG?AW4FMOD_RESULT@@HPAPAV12@@Z"), (void*)H_Sub, &o_sub);
        Swap(FindImport(fe, "fmodex.dll", "?setPaused@Channel@FMOD@@QAG?AW4FMOD_RESULT@@_N@Z"), (void*)H_Pause, &o_pause);
    }
    return TRUE;
}
