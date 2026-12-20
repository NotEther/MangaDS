// 3DS side of MangaDS: displays, buttons, threads and the system keyboard.
#include "core/limits.h"
#include "platform.h"
#include "ui/app.h"
#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

// Image decoders need far more than the default 32 KB stack.
extern "C" {
u32 __stacksize__ = 256 * 1024;
// Only the displays and sound need this kind of memory. The default would take half of what
// older models have; now the rest goes to pages.
u32 __ctru_linear_heap_size = 8 * 1024 * 1024;

// Replaces libctru's startup step that reserves the app's memory. That one asks for everything
// the console reports as free and stops with an error if it gets less, which happens when other
// software (such as a plugin loader) holds part of it. This one asks for a little less each time.
extern u32 __ctru_heap, __ctru_heap_size, __ctru_linear_heap;
extern char *fake_heap_start, *fake_heap_end;

void __system_allocateHeaps(void) {
    Handle limit = 0;
    if (R_FAILED(svcGetResourceLimit(&limit, CUR_PROCESS_HANDLE))) svcBreak(USERBREAK_PANIC);
    s64 most = 0, used = 0;
    ResourceLimitType type = RESLIMIT_COMMIT;
    svcGetResourceLimitLimitValues(&most, limit, &type, 1);
    svcGetResourceLimitCurrentValues(&used, limit, &type, 1);
    svcCloseHandle(limit);
    const u32 free = (u32)(most - used) & ~0xFFFu, least = 24u << 20, step = 1u << 20;
    if (free < least + __ctru_linear_heap_size) svcBreak(USERBREAK_PANIC);
    for (u32 size = free - __ctru_linear_heap_size; size >= least; size -= step) {
        if (R_FAILED(svcControlMemory(&__ctru_heap, OS_HEAP_AREA_BEGIN, 0, size, MEMOP_ALLOC, MEMPERM_READWRITE)))
            continue;
        if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, __ctru_linear_heap_size, MEMOP_ALLOC_LINEAR,
                                      MEMPERM_READWRITE))) {
            u32 unused;
            svcControlMemory(&unused, OS_HEAP_AREA_BEGIN, 0, size, MEMOP_FREE, MEMPERM_DONTCARE);
            continue;
        }
        __ctru_heap_size = size;
        mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);
        fake_heap_start = (char*)__ctru_heap;
        fake_heap_end = fake_heap_start + size;
        return;
    }
    svcBreak(USERBREAK_PANIC);
}
}

// The default handler prints C++ type names, which costs about 100 KB for nothing.
namespace __gnu_cxx {
void __verbose_terminate_handler() { abort(); }
}

static_assert((int)kA == (int)KEY_A && (int)kStart == (int)KEY_START && (int)kRight == (int)KEY_DRIGHT &&
                  (int)kDown == (int)KEY_DDOWN && (int)kR == (int)KEY_R && (int)kY == (int)KEY_Y,
              "button bits must match libctru");

static int g_redraw = 0;  // frames to redraw after coming back from the HOME Menu or sleep

namespace plat {
const char* const kMangaDir = "sdmc:/manga";
const char* const kDataDir = "sdmc:/3ds/MangaDS";

static LightLock g_lock;
static LightEvent g_event;
static Thread g_thread;

static Console g_console = {"3DS", false, true, true};
const Console& console() { return g_console; }

static void detectConsole() {
    static const char* const names[6] = {"3DS", "3DS XL", "New 3DS", "2DS", "New 3DS XL", "New 2DS XL"};
    bool isNew = false;
    APT_CheckNew3DS(&isNew);
    g_console.isNew = isNew;
    g_console.name = isNew ? "New 3DS" : "3DS";
    // Also when other software left the app much less than a New model normally gives it.
    g_console.smallMemory = osGetMemRegionSize(MEMREGION_APPLICATION) < 100 * 1024 * 1024 || __ctru_heap_size < 96u << 20;
    u8 model = 0;
    if (R_FAILED(cfguInit())) return;
    if (R_SUCCEEDED(CFGU_GetSystemModel(&model)) && model < 6) {
        g_console.name = names[model];
        g_console.wide = model != CFG_MODEL_2DS;
    }
    cfguExit();
}

double nowMs() { return svcGetSystemTick() / CPU_TICKS_PER_MSEC; }

uint64_t freeBytes() {
    struct statvfs s;
    return statvfs("sdmc:/", &s) == 0 ? (uint64_t)s.f_bavail * s.f_frsize : 0;
}

void keepAwake(bool on) { aptSetSleepAllowed(!on); }

bool askText(const char* hint, const std::string& initial, std::string& out, bool digits) {
    static SwkbdState kb;
    char buf[256] = "";
    swkbdInit(&kb, digits ? SWKBD_TYPE_NUMPAD : SWKBD_TYPE_NORMAL, 2, digits ? 5 : 60);
    swkbdSetHintText(&kb, hint);
    swkbdSetInitialText(&kb, initial.c_str());
    swkbdSetValidation(&kb, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    SwkbdButton b = swkbdInputText(&kb, buf, sizeof buf);
    g_redraw = 2;
    if (b != SWKBD_BUTTON_CONFIRM) return false;
    out = buf;
    return true;
}

void lock() { LightLock_Lock(&g_lock); }
void unlock() { LightLock_Unlock(&g_lock); }
void wake() { LightEvent_Signal(&g_event); }
void wait() { LightEvent_Wait(&g_event); }

bool startWorker(void (*fn)(void*), void* arg) {
    LightLock_Init(&g_lock);
    LightEvent_Init(&g_event, RESET_ONESHOT);
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    // The New 3DS has a spare core. If it isn't available, share the main core at a lower
    // priority, so the menu always gets its turn first.
    g_thread = threadCreate(fn, arg, 256 * 1024, prio + 1, 2, false);
    if (!g_thread) g_thread = threadCreate(fn, arg, 256 * 1024, prio + 1, -2, false);
    return g_thread != nullptr;
}

void joinWorker() {
    threadJoin(g_thread, U64_MAX);
    threadFree(g_thread);
}

// ---- Sound. Channel 0 is the music, 1 to 4 take turns playing short sounds.
static const int kMusicBuffers = 8, kMaxSounds = 8;  // 8 x 1024 samples is about 0.4 seconds
static ndspWaveBuf g_music[kMusicBuffers], g_played[4];
static int g_musicAt = 0, g_channel = 0;
static int16_t* g_sounds[kMaxSounds];
static int g_soundLen[kMaxSounds];

static void setVolume(int channel, float v) {
    float mix[12] = {v, v};
    ndspChnSetMix(channel, mix);
}

bool audioStart(int rate) {
    if (R_FAILED(ndspInit())) return false;  // needs sdmc:/3ds/dspfirm.cdc
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (int i = 0; i < 5; i++) {
        ndspChnReset(i);
        ndspChnSetInterp(i, NDSP_INTERP_LINEAR);
        ndspChnSetRate(i, rate);
        ndspChnSetFormat(i, NDSP_FORMAT_MONO_PCM16);
    }
    return true;
}

void audioStop() {
    for (int i = 0; i < 5; i++) ndspChnWaveBufClear(i);
    ndspExit();
    for (auto& b : g_music) linearFree((void*)b.data_vaddr);
    for (auto& s : g_sounds) linearFree(s);
}

int16_t* musicBuffer(int samples) {
    ndspWaveBuf& b = g_music[g_musicAt];
    if (b.status == NDSP_WBUF_QUEUED || b.status == NDSP_WBUF_PLAYING) return nullptr;
    if (!b.data_vaddr) {
        b.data_vaddr = linearAlloc(samples * 2);
        b.nsamples = samples;
    }
    return (int16_t*)b.data_vaddr;
}

void musicSubmit() {
    ndspWaveBuf& b = g_music[g_musicAt];
    DSP_FlushDataCache(b.data_vaddr, b.nsamples * 2);
    ndspChnWaveBufAdd(0, &b);
    g_musicAt = (g_musicAt + 1) % kMusicBuffers;
}

void musicVolume(float v) { setVolume(0, v); }

void soundLoad(int id, const int16_t* data, int samples) {
    g_sounds[id] = (int16_t*)linearAlloc(samples * 2);
    if (!g_sounds[id]) return;
    memcpy(g_sounds[id], data, samples * 2);
    DSP_FlushDataCache(g_sounds[id], samples * 2);
    g_soundLen[id] = samples;
}

void soundPlay(int id, float volume) {
    if (!g_sounds[id]) return;
    int channel = 1 + g_channel;
    ndspWaveBuf& b = g_played[g_channel];
    g_channel = (g_channel + 1) % 4;
    ndspChnWaveBufClear(channel);
    b = {};
    b.data_vaddr = g_sounds[id];
    b.nsamples = g_soundLen[id];
    setVolume(channel, volume);
    ndspChnWaveBufAdd(channel, &b);
}
}  // namespace plat

static void onSystemEvent(APT_HookType hook, void* app) {
    if (hook == APTHOOK_ONRESTORE || hook == APTHOOK_ONWAKEUP) g_redraw = 2;
    if (hook == APTHOOK_ONSUSPEND || hook == APTHOOK_ONSLEEP) ((App*)app)->suspend();
}

// What malloc still has, plus what it can still take from the heap.
static size_t freeHeap() { return (size_t)mallinfo().fordblks + (size_t)(fake_heap_end - (char*)sbrk(0)); }

static void startLog(const App& app) {
    FILE* f = fopen("sdmc:/3ds/MangaDS/timings.csv", "w");
    if (!f) return;
    fprintf(f, "# %s, %s mode, app_memory_kb=%lu\n", plat::console().name,
            app.performance() ? "performance" : "standard",
            (unsigned long)(osGetMemRegionSize(MEMREGION_APPLICATION) / 1024));
    fprintf(f, "book,page,kind,src_w,src_h,kb,read_ms,decode_ms,made,error\n");
    fclose(f);
}

// The Circle Pad's direction bits sit 24 places above the D-pad's.
static u32 withCirclePad(u32 keys) { return keys | (keys >> 24 & 0xf0); }

static float axis(int v) {
    const int dead = 24, full = 145;
    if (abs(v) < dead) return 0;
    float f = (float)(abs(v) - dead) / (full - dead);
    return (v < 0 ? -1 : 1) * (f > 1 ? 1 : f);
}

int main() {
    gfxInit(GSP_BGR8_OES, GSP_BGR8_OES, false);
    osSetSpeedupEnable(true);
    mkdir(plat::kMangaDir, 0777);
    mkdir("sdmc:/3ds", 0777);
    mkdir(plat::kDataDir, 0777);
    mkdir("sdmc:/3ds/MangaDS/covers", 0777);
    plat::detectConsole();
    hidSetRepeatParameters(18, 5);

    freeMemory = freeHeap;
    static App app;
    app.start();
    startLog(app);
    aptHookCookie cookie;
    aptHook(&cookie, onSystemEvent, &app);

    bool wide = false;
    int dirty = kBoth;
    while (aptMainLoop() && !app.quit) {
        hidScanInput();
        Input in;
        in.down = withCirclePad(hidKeysDown());
        in.held = withCirclePad(hidKeysHeld());
        in.repeat = withCirclePad(hidKeysDownRepeat());
        in.stick = hidKeysHeld() >> 24 & 0xf0 & ~hidKeysHeld();
        circlePosition pad;
        hidCircleRead(&pad);
        in.sx = axis(pad.dx);
        in.sy = axis(pad.dy);
        in.touch = in.held & KEY_TOUCH;
        if (in.touch) {
            touchPosition t;
            hidTouchRead(&t);
            in.tx = t.px;
            in.ty = t.py;
        }
        dirty |= app.update(in);
        if (g_redraw > 0) {
            g_redraw--;
            dirty = kBoth;
        }
        if (app.wide() != wide) {
            wide = !wide;
            gfxSetWide(wide);
            dirty = kBoth;
        }
        if (dirty) {
            app.draw(gfxGetFramebuffer(GFX_TOP, GFX_LEFT, nullptr, nullptr),
                     gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, nullptr, nullptr), dirty);
            gfxFlushBuffers();
            if (dirty & kTop) gfxScreenSwapBuffers(GFX_TOP, false);
            if (dirty & kBottom) gfxScreenSwapBuffers(GFX_BOTTOM, false);
            dirty = kNothing;
        }
        gspWaitForVBlank();
    }
    aptUnhook(&cookie);
    app.stop();
    gfxExit();
    return 0;
}
