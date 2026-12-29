/* ViceBounce for VCS 20th Anniversary.
 * Cars and people bounce to your music.
 * It only changes how things are drawn, the game itself doesn't know. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <d3d9.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "vcsplugin.h"
#include "beat.h"
#include "cars.h"

typedef IDirect3D9 *(WINAPI *Create9Fn)(UINT);
typedef HRESULT (WINAPI *CreateDevFn)(void*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, void**);
typedef HRESULT (WINAPI *PresentFn)(void*, const RECT*, const RECT*, HWND, const void*);
typedef HRESULT (WINAPI *DrawFn)(void*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (WINAPI *DrawIdxFn)(void*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT (WINAPI *SetConstFn)(void*, UINT, const float*, UINT);

static VCSPluginFiles F;
static uintptr_t g_base;
static size_t g_size;
static Create9Fn o_create9;
static CreateDevFn o_createdev;
static PresentFn o_present;
static DrawFn o_draw;
static DrawIdxFn o_drawidx;
static SetConstFn o_setconst;

/* settings */
static int g_mode = 0;            /* 0 cars+people, 1 people, 2 everything, 3 off */
static int g_test;                /* F5: bounce at fixed bpm, no song */
static float g_bpm = 135.f, g_amp = .25f;
static int g_key_mode = VK_F6, g_key_test = VK_F5, g_key_song = VK_F7, g_key_tap = VK_F4;

/* song */
static CRITICAL_SECTION g_cs;
static HWAVEOUT g_wo; static WAVEHDR g_hdr; static short *g_pcm;
static float *g_loud; static int g_nloud;
static float g_song_bpm, g_first; static unsigned long g_frames_total;
static volatile LONG g_busy;
static char g_msg[96] = "VICEBOUNCE: F7 SONG  F5 TEST  F6 MODE  ,. STRENGTH";
static DWORD g_msg_until;
static Rec g_rec[MAX_REC]; static int g_nrec;
static Car g_cars[MAX_CAR], g_next[MAX_CAR]; static int g_ncar;
static unsigned long g_ndraw, g_nworld, g_ncomb, g_nbones;
/* stuff about the thing being drawn right now */
static float g_world[16], g_comb[16];
static int g_have_world, g_have_comb, g_skinned, g_dirty;
static float g_sz = 1.f, g_sxy = 1.f;
static unsigned long g_scaled;

/* ---------- the bounce itself ---------- */
static int identity_world(void)
{
    const float *w = g_world;
    return fabsf(w[12]) < .001f && fabsf(w[13]) < .001f && fabsf(w[14]) < .001f &&
           fabsf(w[0] - 1.f) < .001f && fabsf(w[5] - 1.f) < .001f;
}

/* Squash or stretch whatever is about to be drawn.
 * piv is the point that stays still, n is which way is up for it.
 * All parts of a car use the same two, so it doesn't fall apart. */
static void apply_bounce(void *dev)
{
    float m[16], inv[9], V[3][4], piv[3], n[3] = {0, 0, 1}, det, h = g_sxy, s = g_sz;
    const float *w = g_world, *c = g_comb;
    int i, j, k;

    g_dirty = 0;
    if (g_mode == 3 || !g_have_world || !g_have_comb || identity_world()) return;
    {
        const Car *car = car_at(g_cars, g_ncar, w + 12);
        if (car && g_mode != 1) {                 /* part of a car (or sitting in it) */
            for (k = 0; k < 3; k++) { n[k] = car->n[k]; piv[k] = car->c[k] + car->vel[k] - n[k] * .35f; }
        } else if (g_skinned) {                   /* a person, keep feet on the ground */
            piv[0] = w[12]; piv[1] = w[13]; piv[2] = w[14] - 1.f;
        } else if (g_mode == 2) {                 /* buildings etc, only a little */
            piv[0] = w[12]; piv[1] = w[13]; piv[2] = w[14];
            h = 1.f; s = 1.f + (g_sz - 1.f) * .25f;
        } else return;
    }
    if (fabsf(s - 1.f) < .001f && fabsf(h - 1.f) < .001f) return;

#define W(r,col) w[(r)*4+(col)]
    det = W(0,0)*(W(1,1)*W(2,2)-W(1,2)*W(2,1)) - W(0,1)*(W(1,0)*W(2,2)-W(1,2)*W(2,0))
        + W(0,2)*(W(1,0)*W(2,1)-W(1,1)*W(2,0));
    if (fabsf(det) < 1e-6f) return;
    inv[0]=(W(1,1)*W(2,2)-W(1,2)*W(2,1))/det; inv[1]=(W(0,2)*W(2,1)-W(0,1)*W(2,2))/det; inv[2]=(W(0,1)*W(1,2)-W(0,2)*W(1,1))/det;
    inv[3]=(W(1,2)*W(2,0)-W(1,0)*W(2,2))/det; inv[4]=(W(0,0)*W(2,2)-W(0,2)*W(2,0))/det; inv[5]=(W(0,2)*W(1,0)-W(0,0)*W(1,2))/det;
    inv[6]=(W(1,0)*W(2,1)-W(1,1)*W(2,0))/det; inv[7]=(W(0,1)*W(2,0)-W(0,0)*W(2,1))/det; inv[8]=(W(0,0)*W(1,1)-W(0,1)*W(1,0))/det;
    for (j = 0; j < 3; j++)                       /* where world x, y, z end up on screen */
        for (k = 0; k < 4; k++)
            V[j][k] = inv[j*3+0]*c[k] + inv[j*3+1]*c[4+k] + inv[j*3+2]*c[8+k];
    memcpy(m, c, sizeof(m));
    for (i = 0; i < 4; i++) {                     /* move the matrix by the same amount */
        float v[3], dv[3], dot;
        for (j = 0; j < 3; j++) v[j] = i < 3 ? W(i,j) : w[12+j] - piv[j];
        dot = v[0]*n[0] + v[1]*n[1] + v[2]*n[2];
        for (j = 0; j < 3; j++) dv[j] = (h - 1.f) * v[j] + (s - h) * dot * n[j];
        for (k = 0; k < 4; k++) m[i*4+k] += dv[0]*V[0][k] + dv[1]*V[1][k] + dv[2]*V[2][k];
    }
#undef W
    o_setconst(dev, 0, m, 4);
    g_scaled++;
}

/* write down where things are, we look for wheels in this later */
static void note_draw(UINT a, UINT b, UINT c)
{
    Rec *r;
    if (g_skinned || !g_have_world || identity_world() || g_nrec >= MAX_REC) return;
    r = &g_rec[g_nrec++];
    r->key = ((unsigned long long)a << 42) ^ ((unsigned long long)b << 21) ^ c;
    memcpy(r->p, g_world + 12, 12);
}

static void end_frame_cars(void)
{
    int n = find_cars(g_rec, g_nrec, g_next), i, j, k;
    for (i = 0; i < n; i++) {                     /* cars are found a frame late, so guess where they moved */
        float best = 2.5f;
        for (j = 0; j < g_ncar; j++) {
            float d = dist3(g_next[i].c, g_cars[j].c);
            if (d < best) { best = d; for (k = 0; k < 3; k++) g_next[i].vel[k] = g_next[i].c[k] - g_cars[j].c[k]; }
        }
    }
    memcpy(g_cars, g_next, n * sizeof(Car));
    g_ncar = n; g_nrec = 0;
}

static HRESULT WINAPI h_setconst(void *dev, UINT reg, const float *data, UINT count)
{
    if (data) {
        if (reg == 4 && count == 4) {
            g_nworld++;
            memcpy(g_world, data, 64); g_have_world = 1;
            g_have_comb = 0; g_skinned = 0;
        } else if (reg == 0) {
            if (count == 4 && g_have_world) { memcpy(g_comb, data, 64); g_ncomb++; g_have_comb = 1; g_dirty = 1; }
            else { g_have_comb = g_have_world = 0; }   /* 2D/other shader */
        } else if (reg >= 32 && count >= 30) {          /* bones, so this is a person */
            g_skinned = 1; g_dirty = 1; g_nbones++;
        }
    }
    return o_setconst(dev, reg, data, count);
}

static HRESULT WINAPI h_draw(void *d, D3DPRIMITIVETYPE t, UINT start, UINT n)
{
    g_ndraw++;
    if (g_dirty) { note_draw(start, n, 0); apply_bounce(d); }
    return o_draw(d, t, start, n);
}

static HRESULT WINAPI h_drawidx(void *d, D3DPRIMITIVETYPE t, INT bv, UINT mv, UINT nv, UINT si, UINT pc)
{
    g_ndraw++;
    if (g_dirty) { note_draw(si, nv, pc); apply_bounce(d); }
    return o_drawidx(d, t, bv, mv, nv, si, pc);
}

/* ---------- song ---------- */
static void say(const char *m)
{
    lstrcpynA(g_msg, m, sizeof(g_msg)); g_msg_until = GetTickCount() + 7000;
    vcs_plugin_log(F.log_path, "%s", m);
}

static void stop_song(void)
{
    EnterCriticalSection(&g_cs);
    if (g_wo) {
        waveOutReset(g_wo); waveOutUnprepareHeader(g_wo, &g_hdr, sizeof(g_hdr));
        waveOutClose(g_wo); g_wo = NULL;
    }
    free(g_pcm); free(g_loud); g_pcm = NULL; g_loud = NULL;
    LeaveCriticalSection(&g_cs);
}

/* let Windows read the file, mp3 or whatever */
static short *decode(const wchar_t *path, unsigned long *frames)
{
    IMFSourceReader *r = NULL; IMFMediaType *t = NULL;
    BYTE *out = NULL; size_t len = 0, cap = 0; const size_t max = 44100u * 4 * 60 * 20;
    *frames = 0;
    if (FAILED(MFCreateSourceReaderFromURL(path, NULL, &r))) return NULL;
    MFCreateMediaType(&t);
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, 2);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 176400);
    if (SUCCEEDED(IMFSourceReader_SetCurrentMediaType(r, MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, t))) {
        for (;;) {
            IMFSample *s = NULL; IMFMediaBuffer *b = NULL; DWORD flags = 0, n = 0; BYTE *p;
            if (FAILED(IMFSourceReader_ReadSample(r, MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &s))) break;
            if (s) {
                if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b)) && SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &n))) {
                    if (len + n > cap) {
                        BYTE *bigger = realloc(out, cap = (len + n) * 2);
                        if (bigger) out = bigger; else { free(out); out = NULL; len = 0; flags = MF_SOURCE_READERF_ENDOFSTREAM; n = 0; }
                    }
                    if (out && n) { memcpy(out + len, p, n); len += n; }
                    IMFMediaBuffer_Unlock(b);
                }
                if (b) IMFMediaBuffer_Release(b);
                IMFSample_Release(s);
            }
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) || len >= max) break;
        }
    }
    IMFMediaType_Release(t); IMFSourceReader_Release(r);
    *frames = (unsigned long)(len / 4);
    return (short*)out;
}

static void play_file(const wchar_t *path)
{
    unsigned long frames, i; short *pcm; float *on, *loud, lp = 0, prev = 0, bpm, first, peak = 1e-6f;
    int n, k;
    WAVEFORMATEX wf = {WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0};
    char m[96];

    say("LOADING SONG...");
    pcm = decode(path, &frames);
    if (!pcm || frames < 44100 * 5) { free(pcm); say("CANNOT READ THIS FILE"); return; }
    say("FINDING BPM...");
    n = frames / 441;
    on = calloc(n, sizeof(float)); loud = calloc(n, sizeof(float));
    if (!on || !loud) { free(pcm); free(on); free(loud); say("OUT OF MEMORY"); return; }
    for (k = 0; k < n; k++) {
        float e = 0, l;
        for (i = k * 441u; i < (k + 1) * 441u; i++) {
            float x = (pcm[i*2] + pcm[i*2+1]) / 65536.f;
            lp += .0212f * (x - lp);              /* keep only the bass */
            e += lp * lp;
        }
        e = sqrtf(e / 441); l = logf(1e-3f + e);
        on[k] = k && l > prev ? (l - prev) * e : 0; prev = l;
        loud[k] = e; if (e > peak) peak = e;
    }
    for (k = 0; k < n; k++) loud[k] /= peak;
    find_beat(on, n, &bpm, &first);
    free(on);

    stop_song();
    EnterCriticalSection(&g_cs);
    g_pcm = pcm; g_loud = loud; g_nloud = n; g_frames_total = frames;
    g_song_bpm = bpm; g_first = first;
    memset(&g_hdr, 0, sizeof(g_hdr));
    g_hdr.lpData = (LPSTR)pcm; g_hdr.dwBufferLength = frames * 4;
    g_hdr.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP; g_hdr.dwLoops = 1000;
    if (waveOutOpen(&g_wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
        DWORD fl = g_hdr.dwFlags;
        waveOutPrepareHeader(g_wo, &g_hdr, sizeof(g_hdr));
        g_hdr.dwFlags |= fl;
        waveOutWrite(g_wo, &g_hdr, sizeof(g_hdr));
        snprintf(m, sizeof(m), "PLAYING  BPM %.1f  F4 TAP TO FIX", bpm);
    } else { g_wo = NULL; snprintf(m, sizeof(m), "NO AUDIO DEVICE"); }
    LeaveCriticalSection(&g_cs);
    say(m);
}

static DWORD WINAPI pick_thread(LPVOID param)
{
    HWND game = (HWND)param;
    wchar_t path[1024] = L"";
    OPENFILENAMEW o = {0};
    BOOL ok;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    MFStartup(MF_VERSION, MFSTARTUP_FULL);
    o.lStructSize = sizeof(o);
    o.lpstrFilter = L"Music\0*.mp3;*.wav;*.m4a;*.aac;*.flac;*.wma\0All files\0*.*\0";
    o.lpstrFile = path; o.nMaxFile = 1024;
    o.lpstrTitle = L"ViceBounce - choose a song";
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (game) { ShowWindowAsync(game, SW_MINIMIZE); Sleep(400); }
    ShowCursor(TRUE); ClipCursor(NULL);
    ok = GetOpenFileNameW(&o);
    if (ok) play_file(path);
    if (game) { ShowWindowAsync(game, SW_RESTORE); SetForegroundWindow(game); }
    MFShutdown(); CoUninitialize();
    InterlockedExchange(&g_busy, 0);
    return 0;
}

/* ---------- once per frame ---------- */
static int key_hit(int vk, int *was)
{
    int down = (GetAsyncKeyState(vk) & 0x8000) != 0, hit = down && !*was;
    DWORD pid = 0;
    *was = down;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return hit && pid == GetCurrentProcessId();
}

static double song_seconds(void)     /* < 0 when no song */
{
    MMTIME mt = {0}; double s = -1;
    mt.wType = TIME_BYTES;
    if (!TryEnterCriticalSection(&g_cs)) return -1;
    if (g_wo && waveOutGetPosition(g_wo, &mt, sizeof(mt)) == MMSYSERR_NOERROR)
        s = (mt.u.cb / 4 % g_frames_total) / 44100.0;
    LeaveCriticalSection(&g_cs);
    return s;
}

static void update_beat(void)
{
    static int w_mode, w_test, w_song, w_tap, ntap;
    static DWORD tap0, taplast;
    DWORD now = GetTickCount();
    double pos = song_seconds();

    if (key_hit(g_key_mode, &w_mode)) {
        static const char *names[] = {"BOUNCE: CARS AND PEOPLE", "BOUNCE: PEOPLE", "BOUNCE: EVERYTHING", "BOUNCE: OFF"};
        g_mode = (g_mode + 1) % 4; say(names[g_mode]);
    }
    if (key_hit(g_key_test, &w_test)) {
        char m[96]; g_test = !g_test;
        snprintf(m, sizeof(m), "TEST BOUNCE %s  CARS SEEN %d", g_test ? "ON" : "OFF", g_ncar); say(m);
    }
    {
        static int w_less, w_more, w_slow, w_fast;
        char m[96]; float *bpm = pos >= 0 ? &g_song_bpm : &g_bpm;
        int less = key_hit(VK_OEM_COMMA, &w_less), more = key_hit(VK_OEM_PERIOD, &w_more);
        int slow = key_hit(VK_OEM_MINUS, &w_slow), fast = key_hit(VK_OEM_PLUS, &w_fast);
        if (less || more) {
            g_amp += more ? .025f : -.025f;
            g_amp = g_amp < 0 ? 0 : g_amp > .6f ? .6f : g_amp;
            snprintf(m, sizeof(m), "STRENGTH %.3f", g_amp); say(m);
        }
        if (slow || fast) {
            *bpm += fast ? 5.f : -5.f;
            *bpm = *bpm < 30 ? 30 : *bpm > 300 ? 300 : *bpm;
            snprintf(m, sizeof(m), "BPM %.1f", *bpm); say(m);
        }
    }
    if (key_hit(g_key_song, &w_song)) {
        if (GetAsyncKeyState(VK_SHIFT) & 0x8000) { stop_song(); say("SONG STOPPED"); }
        else if (!InterlockedCompareExchange(&g_busy, 1, 0)) {
            HANDLE h = CreateThread(NULL, 0, pick_thread, GetForegroundWindow(), 0, NULL);
            if (h) CloseHandle(h); else g_busy = 0;
        }
    }
    if (key_hit(g_key_tap, &w_tap) && pos >= 0) {
        char m[96];
        if (now - taplast > 2000) { ntap = 0; tap0 = now; }
        taplast = now; ntap++;
        if (ntap >= 4) {
            g_song_bpm = 60000.f * (ntap - 1) / (now - tap0);
            g_first = (float)fmod(pos, 60.0 / g_song_bpm);
            snprintf(m, sizeof(m), "TAPPED BPM %.1f", g_song_bpm);
        } else snprintf(m, sizeof(m), "KEEP TAPPING %d/4", ntap);
        say(m);
    }

    /* same feel as ViceBounce: lowest and widest right on the beat */
    {
        double beats = -1; float wave = 0;
        if (pos >= 0) beats = (pos - g_first) * g_song_bpm / 60.0;
        else if (g_test) beats = (now % 3600000u) * (double)g_bpm / 60000.0;
        if (pos >= 0 || g_test) wave = (float)cos(6.283185307179586 * (beats - floor(beats)));
        g_sxy = 1.f + g_amp * wave;
        g_sz = 1.f - g_amp * wave;
    }
}

/* ---------- on-screen text (3x5 font) ---------- */
static void draw_text(IDirect3DDevice9 *d, const char *s)
{
    static const int az[26] = {025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,055655,044447,057755,
                               065555,025552,065644,025563,065655,034216,072222,055557,055552,055775,055255,055222,071247};
    static const int dg[10] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717};
    IDirect3DSurface9 *bb = NULL; D3DSURFACE_DESC ds; RECT rc; int px, x, r, c;
    if (FAILED(IDirect3DDevice9_GetBackBuffer(d, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    IDirect3DSurface9_GetDesc(bb, &ds);
    px = ds.Height / 270; if (px < 2) px = 2;
    x = px * 8;
    SetRect(&rc, x - 2*px, px*6, x + (int)strlen(s)*4*px + px, px*15);
    IDirect3DDevice9_ColorFill(d, bb, &rc, D3DCOLOR_XRGB(0,0,0));
    for (; *s; s++, x += 4*px) {
        int ch = *s, g = 0;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch >= 'A' && ch <= 'Z') g = az[ch-'A'];
        else if (ch >= '0' && ch <= '9') g = dg[ch-'0'];
        else if (ch == ':') g = 002020; else if (ch == '.') g = 000002;
        else if (ch == '-') g = 000700; else if (ch == '/') g = 011244; else if (ch == '+') g = 002720;
        for (r = 0; r < 5; r++) for (c = 0; c < 3; c++)
            if (g >> ((4-r)*3 + (2-c)) & 1) {
                SetRect(&rc, x + c*px, px*8 + r*px, x + (c+1)*px, px*8 + (r+1)*px);
                IDirect3DDevice9_ColorFill(d, bb, &rc, D3DCOLOR_XRGB(255,110,200));
            }
    }
    IDirect3DSurface9_Release(bb);
}

static void rehook(void *d);
static HRESULT WINAPI h_present(void *d, const RECT *a, const RECT *b, HWND w, const void *r)
{
    static unsigned long frame;
    static DWORD shown;
    end_frame_cars();
    update_beat();
    if (!shown) { shown = 1; g_msg_until = GetTickCount() + 30000; }
    if ((int)(g_msg_until - GetTickCount()) > 0) draw_text(d, g_msg);
    rehook(d);
    if (++frame % 900 == 0)
        vcs_plugin_log(F.log_path, "frame=%lu mode=%d draws=%lu world=%lu combined=%lu bones=%lu scaled=%lu cars=%d",
                       frame, g_mode, g_ndraw, g_nworld, g_ncomb, g_nbones, g_scaled, g_ncar);
    return o_present(d, a, b, w, r);
}

/* ---------- hooking ---------- */
static void patch(void **slot, void *fn, void **orig)
{
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return;
    if (orig) *orig = *slot;
    *slot = fn;
    VirtualProtect(slot, sizeof(void*), old, &old);
}

/* d3d9 sometimes undoes our hooks, so put them back.
 * If another mod hooked on top of us, leave it alone. */
static void reslot(void **slot, void *fn, void **orig)
{
    HMODULE m = NULL;
    if (*slot == fn) return;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)*slot, &m) && m == GetModuleHandleA("d3d9.dll"))
        patch(slot, fn, orig);
}

static void rehook(void *d)
{
    void **vt = *(void ***)d;
    reslot(&vt[94], h_setconst, (void**)&o_setconst);
    reslot(&vt[81], h_draw, (void**)&o_draw);
    reslot(&vt[82], h_drawidx, (void**)&o_drawidx);
}

static HRESULT WINAPI h_createdev(void *self, UINT a, D3DDEVTYPE ty, HWND w, DWORD fl, D3DPRESENT_PARAMETERS *pp, void **dev)
{
    HRESULT hr = o_createdev(self, a, ty, w, fl, pp, dev);
    if (SUCCEEDED(hr) && dev && *dev) {
        void **vt = *(void ***)*dev;
        if (vt[94] != (void*)h_setconst) {
            patch(&vt[94], h_setconst, (void**)&o_setconst);
            patch(&vt[81], h_draw, (void**)&o_draw);
            patch(&vt[82], h_drawidx, (void**)&o_drawidx);
            patch(&vt[17], h_present, (void**)&o_present);
            vcs_plugin_log(F.log_path, "device hooked");
        }
    }
    return hr;
}

static IDirect3D9 *WINAPI h_create9(UINT ver)
{
    IDirect3D9 *d3d = o_create9(ver);
    if (d3d) {
        void **vt = *(void ***)d3d;
        if (vt[16] != (void*)h_createdev) patch(&vt[16], h_createdev, (void**)&o_createdev);
    }
    return d3d;
}

static void **find_iat(const char *mod, const char *name)
{
    IMAGE_NT_HEADERS64 *nt = (void*)(g_base + ((IMAGE_DOS_HEADER*)g_base)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (void*)(g_base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; d++) {
        IMAGE_THUNK_DATA64 *o, *i;
        if (_stricmp((char*)(g_base + d->Name), mod)) continue;
        o = (void*)(g_base + d->OriginalFirstThunk); i = (void*)(g_base + d->FirstThunk);
        for (; o->u1.AddressOfData; o++, i++)
            if (!IMAGE_SNAP_BY_ORDINAL64(o->u1.Ordinal) &&
                !strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(g_base + o->u1.AddressOfData))->Name, name))
                return (void**)&i->u1.Function;
    }
    return NULL;
}

static DWORD WINAPI hook_thread(LPVOID p)
{
    int tries;
    (void)p;
    for (tries = 0; tries < 2400; tries++, Sleep(25)) {
        void **slot = find_iat("d3d9.dll", "Direct3DCreate9");
        uintptr_t cur = slot ? (uintptr_t)*slot : 0;
        /* wait until the import is resolved (points outside the exe) */
        if (cur > 0x10000000 && GetModuleHandleA("d3d9.dll") && (cur < g_base || cur >= g_base + g_size)) {
            patch(slot, h_create9, (void**)&o_create9);
            vcs_plugin_log(F.log_path, "Direct3DCreate9 hooked");
            return 0;
        }
    }
    vcs_plugin_log(F.log_path, "Direct3DCreate9 import not found");
    return 0;
}

static void load_cfg(void)
{
    FILE *f = fopen(F.cfg_path, "r");
    char line[128];
    float v;
    if (!f) {
        f = fopen(F.cfg_path, "w");
        if (f) {
            fputs("# bounce: 0 cars+people, 1 people, 2 everything, 3 off\nbounce=0\n"
                  "# squash amount, original ViceBounce uses 0.20\namplitude=0.25\n"
                  "# bpm for the F5 test bounce\nbpm=135\n"
                  "# virtual key codes: F4=115 F5=116 F6=117 F7=118\n"
                  "key_tap=115\nkey_test=116\nkey_mode=117\nkey_song=118\n", f);
            fclose(f);
        }
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "bounce=%f", &v) == 1 && v >= 0 && v <= 3) g_mode = (int)v;
        else if (sscanf(line, "bpm=%f", &v) == 1 && v >= 30 && v <= 300) g_bpm = v;
        else if (sscanf(line, "amplitude=%f", &v) == 1 && v >= 0 && v <= .6f) g_amp = v;
        else if (sscanf(line, "key_mode=%f", &v) == 1) g_key_mode = (int)v;
        else if (sscanf(line, "key_test=%f", &v) == 1) g_key_test = (int)v;
        else if (sscanf(line, "key_song=%f", &v) == 1) g_key_song = (int)v;
        else if (sscanf(line, "key_tap=%f", &v) == 1) g_key_tap = (int)v;
    }
    fclose(f);
}

__declspec(dllexport) int VCSPLUGIN_Init(const VCSPLUGIN_Context *ctx)
{
    HANDLE t;
    if (!ctx || ctx->api_version < 1) return 0;
    g_base = ctx->base; g_size = ctx->image_size;
    if (!vcs_plugin_files_init(&F, (const void*)&VCSPLUGIN_Init, "vicebounce")) return 0;
    InitializeCriticalSection(&g_cs);
    load_cfg();
    t = CreateThread(NULL, 0, hook_thread, NULL, 0, NULL);
    if (!t) return 0;
    CloseHandle(t);
    vcs_plugin_log(F.log_path, "ViceBounce 3.0 loaded (loader api %u)", ctx->api_version);
    return 1;
}
