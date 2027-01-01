// The real presenter (native/nr_api.c) and vsync reader (native/nr_vsync.c) on a phone made up here, in real time: a display whose refresh rate changes, a window
//   that gives its images back at the screen's own pace, and one GPU queue that runs in order and waits for what a submission waits for. The game around it does what
//   nvn/nvn_frame.c does: work, submit, present, then the frame's start on the vsync link. Each case is a process of its own, all side by side (about 25 s).
//   bash t_present_sim.sh      (API=<file> VSYNC=<file>: other versions of the two; SAY=1: their log lines too)
#include "nr.h"
#include "nr_fence_time.h"
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#define __ANDROID__ 1
#define VK_USE_PLATFORM_ANDROID_KHR 1
#include API_FILE
// ---- the clock, the display's vsyncs (Choreographer: nr_vsync.c finds these through sim_dlsym)
static void until(uint64_t t) { struct timespec s = { (time_t)(t / 1000000000ull), (long)(t % 1000000000ull) }; while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &s, NULL) == EINTR) ; }
static _Atomic int hz = 120; static _Atomic uint64_t vs_last; static _Atomic double pic_ms;   // (pic_ms: a picture stays at least so long; 0: a refresh)
static void (*cb_fn)(int64_t, void *); static int dummy;
static void *ch_get(void) { return &dummy; } static void *lp_prepare(int o) { (void)o; return &dummy; }
static void ch_post64(void *c, void (*fn)(int64_t, void *), void *d) { (void)c; (void)d; cb_fn = fn; }
static int lp_poll(int ms, int *fd, int *ev, void **d) { (void)ms; (void)fd; (void)ev; (void)d; static uint64_t next; if (!next) next = mono(); next += 1000000000ull / (uint64_t)atomic_load(&hz); until(next); atomic_store(&vs_last, next); void (*f)(int64_t, void *) = cb_fn; if (f) f((int64_t)next, NULL); return 0; }
void *sim_dlopen(const char *n, int f) { (void)n; (void)f; return &dummy; }
void *sim_dlsym(void *l, const char *n) { (void)l; return !strcmp(n, "AChoreographer_getInstance") ? (void *)ch_get : !strcmp(n, "AChoreographer_postFrameCallback64") ? (void *)ch_post64 : !strcmp(n, "ALooper_prepare") ? (void *)lp_prepare : !strcmp(n, "ALooper_pollOnce") ? (void *)lp_poll : NULL; }
// ---- the driver: semaphores and fences are the time they are signalled at
typedef struct { _Atomic uint64_t t; } sig; static pthread_mutex_t qm = PTHREAD_MUTEX_INITIALIZER; static uint64_t gpu_end; static double blit_ms = 0.5;
#define NEVER (UINT64_MAX / 2)
#define S(h) ((sig *)(uintptr_t)(h))
static VkResult f_sem(VkDevice d, const VkSemaphoreCreateInfo *i, const VkAllocationCallbacks *a, VkSemaphore *s) { (void)d; (void)i; (void)a; *s = (VkSemaphore)(uintptr_t)calloc(1, sizeof(sig)); return VK_SUCCESS; }
static void f_nosem(VkDevice d, VkSemaphore s, const VkAllocationCallbacks *a) { (void)d; (void)s; (void)a; }   // (kept: something may still look at it)
static VkResult f_fence(VkDevice d, const VkFenceCreateInfo *i, const VkAllocationCallbacks *a, VkFence *f) { (void)d; (void)a; sig *s = calloc(1, sizeof *s); s->t = i->flags & VK_FENCE_CREATE_SIGNALED_BIT ? 0 : NEVER; *f = (VkFence)(uintptr_t)s; return VK_SUCCESS; }
static VkResult f_reset(VkDevice d, uint32_t n, const VkFence *f) { (void)d; while (n--) S(f[n])->t = NEVER; return VK_SUCCESS; }
static VkResult f_status(VkDevice d, VkFence f) { (void)d; return mono() >= S(f)->t ? VK_SUCCESS : VK_NOT_READY; }
static VkResult f_wait(VkDevice d, uint32_t n, const VkFence *f, VkBool32 all, uint64_t to) { (void)d; (void)all; uint64_t e = to > NEVER ? NEVER : mono() + to; for (uint32_t i = 0; i < n; i++) while (mono() < S(f[i])->t) { if (mono() >= e) return VK_TIMEOUT; uint64_t t = S(f[i])->t, m = mono() + 1000000; until(t < m ? t : m); } return VK_SUCCESS; }
static uint64_t gpu_run(const VkSubmitInfo *si, double ms) { uint64_t s = mono(); if (gpu_end > s) s = gpu_end; for (uint32_t i = 0; si && i < si->waitSemaphoreCount; i++) if (S(si->pWaitSemaphores[i])->t > s) s = S(si->pWaitSemaphores[i])->t; return gpu_end = s + (uint64_t)(ms * 1e6); }
static VkResult f_submit(VkQueue q, uint32_t n, const VkSubmitInfo *si, VkFence f) { (void)q; pthread_mutex_lock(&qm); for (uint32_t k = 0; k < n; k++) { uint64_t e = gpu_run(si + k, blit_ms); for (uint32_t i = 0; i < si[k].signalSemaphoreCount; i++) S(si[k].pSignalSemaphores[i])->t = e; if (f) S(f)->t = e; } pthread_mutex_unlock(&qm); return VK_SUCCESS; }
// the window: FIFO; a picture comes on at the first vsync after it is ready and after the one before has had its time, and that one's image is free then
enum { NI = 6 }; static struct { int st; uint64_t free_at; } im[NI]; static pthread_mutex_t wm = PTHREAD_MUTEX_INITIALIZER; static uint64_t on_t; static int on_i = -1, sc_makes; static _Atomic int npics; static int lose;   // (lose: the next image asked for finds the window gone)
static VkResult f_acquire(VkDevice d, VkSwapchainKHR sc, uint64_t to, VkSemaphore s, VkFence f, uint32_t *idx) {
    (void)d; (void)sc; (void)to; if (lose) { lose = 0; return VK_ERROR_OUT_OF_DATE_KHR; }
    pthread_mutex_lock(&wm); int b = -1; for (int i = 0; i < NI; i++) if (!im[i].st && (b < 0 || im[i].free_at < im[b].free_at)) b = i;
    if (b < 0) { pthread_mutex_unlock(&wm); return VK_NOT_READY; }
    im[b].st = 1; if (s) S(s)->t = im[b].free_at; if (f) S(f)->t = im[b].free_at; *idx = (uint32_t)b; pthread_mutex_unlock(&wm); return VK_SUCCESS; }
VkResult nr_queue_present(const VkPresentInfoKHR *pi) {
    int i = (int)pi->pImageIndices[0]; uint64_t rdy = mono(), r = 1000000000ull / (uint64_t)atomic_load(&hz), v = atomic_load(&vs_last); if (S(pi->pWaitSemaphores[0])->t > rdy) rdy = S(pi->pWaitSemaphores[0])->t;
    pthread_mutex_lock(&wm); double pm = atomic_load(&pic_ms); uint64_t least = on_t + (pm > 0 ? (uint64_t)(pm * 1e6) : r / 2), t = rdy > least ? rdy : least; if (v) t = t > v ? v + (t - v + r - 1) / r * r : v;
    if (on_i >= 0) { im[on_i].st = 0; im[on_i].free_at = t; }
    if (im[i].st != 1) { printf("WRONG: an image shown that was not acquired\n"); exit(3); }
    im[i].st = 2; on_i = i; on_t = t; atomic_fetch_add(&npics, 1); pthread_mutex_unlock(&wm); return VK_SUCCESS; }
static VkResult f_sc(VkDevice d, const VkSwapchainCreateInfoKHR *i, const VkAllocationCallbacks *a, VkSwapchainKHR *s) { (void)d; (void)i; (void)a; sc_makes++; memset(im, 0, sizeof im); on_i = -1; *s = (VkSwapchainKHR)(uintptr_t)&dummy; return VK_SUCCESS; }
static VkResult f_imgs(VkDevice d, VkSwapchainKHR s, uint32_t *n, VkImage *im_) { (void)d; (void)s; *n = NI; if (im_) for (uintptr_t i = 0; i < NI; i++) im_[i] = (VkImage)(i + 1); return VK_SUCCESS; }
static VkResult f_support(VkPhysicalDevice p, uint32_t q, VkSurfaceKHR s, VkBool32 *ok) { (void)p; (void)q; (void)s; *ok = 1; return VK_SUCCESS; }
static VkResult f_caps(VkPhysicalDevice p, VkSurfaceKHR s, VkSurfaceCapabilitiesKHR *c) { (void)p; (void)s; memset(c, 0, sizeof *c); c->minImageCount = 4; c->maxImageCount = 64; c->currentExtent = (VkExtent2D){ 1920, 1080 }; c->maxImageExtent = (VkExtent2D){ 4096, 4096 }; c->supportedTransforms = c->currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR; c->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR; return VK_SUCCESS; }
static VkResult f_fmts(VkPhysicalDevice p, VkSurfaceKHR s, uint32_t *n, VkSurfaceFormatKHR *f) { (void)p; (void)s; *n = 1; if (f) f[0].format = VK_FORMAT_R8G8B8A8_UNORM; return VK_SUCCESS; }
static VkResult f_surf(VkInstance i, const VkAndroidSurfaceCreateInfoKHR *c, const VkAllocationCallbacks *a, VkSurfaceKHR *s) { (void)i; (void)c; (void)a; *s = (VkSurfaceKHR)(uintptr_t)&dummy; return VK_SUCCESS; }
static PFN_vkVoidFunction f_gipa(VkInstance i, const char *n) { (void)i; return !strcmp(n, "vkCreateAndroidSurfaceKHR") ? (PFN_vkVoidFunction)f_surf : NULL; }
static VkResult ok(void) { return VK_SUCCESS; }
// ---- the rest of the renderer
nr_vkfn nrv; nr_dev N; pthread_mutex_t g_nr_qmu = PTHREAD_MUTEX_INITIALIZER; static nr_img timg; static _Atomic double gpu_ms = 20; static int no_times, ahead = 2; static uint64_t subs, subs_done; static char seen[8192];   // (ahead: the frame the game waits for at its start: two back with a window of two images, three back where that wait ends early)
void *front_metal_layer(void) { return &dummy; } int32_t ANativeWindow_getWidth(ANativeWindow *w) { (void)w; return 1920; } int32_t ANativeWindow_getHeight(ANativeWindow *w) { (void)w; return 1080; }
void nr_log(const char *f, ...) { char b[700]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); size_t n = strlen(seen); snprintf(seen + n, sizeof seen - n, "%s\n", b); if (getenv("SAY")) fprintf(stderr, "    %s\n", b); }
nr_img *nr_img_for(const tex_t *t) { (void)t; return &timg; } void nr_img_read(nr_img *x) { (void)x; } void nr_exec_frame_end(void) {} uint64_t nr_last_fence(void) { return subs; } uint64_t nr_done_fence(void) { return subs_done; } void nr_mw_frame(nr_img *x, const int c[4]) { (void)x; (void)c; } void nr_debug_img_stats_at(uint64_t p) { (void)p; }
int nr_fg_on(void) { return 0; } void nr_barrier_all(VkCommandBuffer c) { (void)c; } void nr_queue_idle_all(void) {} void nr_scale_sc_drop(void) {} void nr_ovl_sc_drop(void) {} int nr_scale_ready(VkFormat f) { (void)f; return 1; }
int nr_scale_draw(VkCommandBuffer cb, nr_img *src, int32_t cx, int32_t cy, int32_t cw, int32_t ch, int flip, VkImage dst, VkFormat fmt, VkExtent2D ext, const int32_t box[4], int slot) { (void)cb; (void)src; (void)cx; (void)cy; (void)cw; (void)ch; (void)flip; (void)dst; (void)fmt; (void)ext; (void)box; (void)slot; return 1; }
int nr_ovl_draw(VkCommandBuffer cb, VkImage i, VkFormat f, VkExtent2D e) { (void)cb; (void)i; (void)f; (void)e; return 0; }
// the GPU's time as nr_core.c reads it: the submission's own (timestamps), or from fences (by_fence: Mali, PowerVR), seen in their order once they are signalled
static int by_fence; static struct { ft_part p; uint64_t done; } fq[64]; static unsigned fh, ft_; static ft_open fo; static ft_sum fs; static double f_last = -1; static uint32_t f_sub;
static void f_push(int mark, uint64_t handed, uint64_t done) { if (!by_fence || fh - ft_ == 64) return; fq[fh % 64].p = mark ? (ft_part){ .handed = handed, .mark = 1 } : ft_handed(&fo, ++f_sub, f_sub, handed, 1); fq[fh++ % 64].done = done; }   // (under qm)
void nr_gpu_time_mark(void) { const char *e = getenv("DM_NR_GPUTIME_MARK"); if (e && !strcmp(e, "0")) return; pthread_mutex_lock(&qm); f_push(1, mono(), gpu_end); pthread_mutex_unlock(&qm); }
double nr_gpu_last_ms(void) { if (no_times) return -1; if (!by_fence) return gpu_ms; pthread_mutex_lock(&qm); for (; ft_ != fh && fq[ft_ % 64].done <= mono(); ft_++) { double w; ft_end(&fs, &fq[ft_ % 64].p, fq[ft_ % 64].done, 1, &w); if (w > 0) f_last = w; } double r = f_last; pthread_mutex_unlock(&qm); return r; }
static void phone(void) {
    void **p = (void **)&nrv; for (size_t i = 0; i < sizeof nrv / sizeof *p; i++) p[i] = (void *)ok;
    nrv.vkGetInstanceProcAddr = f_gipa; nrv.vkCreateSemaphore = f_sem; nrv.vkDestroySemaphore = f_nosem; nrv.vkCreateFence = f_fence; nrv.vkResetFences = f_reset; nrv.vkGetFenceStatus = f_status; nrv.vkWaitForFences = f_wait; nrv.vkQueueSubmit = f_submit;
    nrv.vkAcquireNextImageKHR = f_acquire; nrv.vkCreateSwapchainKHR = f_sc; nrv.vkGetSwapchainImagesKHR = f_imgs; nrv.vkGetPhysicalDeviceSurfaceSupportKHR = f_support; nrv.vkGetPhysicalDeviceSurfaceCapabilitiesKHR = f_caps; nrv.vkGetPhysicalDeviceSurfaceFormatsKHR = f_fmts;
    N.dev = (VkDevice)&dummy; N.q = (VkQueue)&dummy; timg.img = (VkImage)(uintptr_t)&dummy; timg.aspect = VK_IMAGE_ASPECT_COLOR_BIT; timg.w = 1920; timg.h = 1080; timg.fmt = VK_FORMAT_R8G8B8A8_UNORM; }
// ---- the game: secs of play at itv sixtieths a frame; what came of it
static int slots = 2; typedef struct { double fps, pics, longest; int frames, late; } played;
static played play(double secs) {
    static uint64_t done[4], at; static unsigned f; static tex_t tex; uint64_t t0 = mono(), last = t0, end = t0 + (uint64_t)(secs * 1e9); int p0 = npics; played r = { 0 };
    do { uint64_t per = (uint64_t)slots * 16666667ull;
        if (subs >= (uint64_t)ahead) { until(done[(f - (unsigned)ahead) % 4]); subs_done = subs + 1 - (uint64_t)ahead; } until(mono() + 3000000);   // (the image's sync, then 3 ms of its own work)
        pthread_mutex_lock(&qm); done[f % 4] = gpu_run(NULL, gpu_ms); subs++; f_push(0, mono(), done[f % 4]); pthread_mutex_unlock(&qm); f++;
        nr_present(&tex, (double)per / 1e9, NULL);
        if (nr_link_active()) { if (!nr_link_wait_tick(slots, 2 * per) && at > mono()) until(at); } else if (at > mono()) until(at);
        uint64_t t = mono(); at = t + per; double d = (t - last) / 1e6; if (d > r.longest) r.longest = d; if (d > per / 1e6 * 1.4) r.late++; last = t; r.frames++;
    } while (last < end);
    double s = (last - t0) / 1e9; r.fps = r.frames / s; r.pics = (npics - p0) / s; return r; }
static int bad; static void ck(int c, const char *f, ...) { char b[400]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); printf("%s %s\n", c ? "ok  " : "FAIL", b); bad += !c; }
static int said(const char *s) { return strstr(seen, s) != NULL; }
// the screen goes from 120 to 60 Hz and back, six times (each first half second after it is counted)
static played turns(int n) { played a = { 0 }; for (int i = 0; i < n; i++) { hz = 120; play(1); hz = 60; played p = play(0.5); a.frames += p.frames; a.late += p.late; if (p.longest > a.longest) a.longest = p.longest; play(0.7); } return a; }
static void rate_old(void) { play(2); played a = turns(6); ck(a.frames < 70 && a.longest > 55, "before: 120 -> 60 Hz six times: %d frames in the half seconds after it (90 are due), up to %.0f ms apart (the fault)", a.frames, a.longest); }
static void rate_30(void) { play(2); played a = turns(6); ck(a.frames >= 82 && a.late <= 6, "30 fps, 120 -> 60 Hz six times: %d frames in the half seconds after it (90 are due), %d late", a.frames, a.late); a = play(3); ck(a.fps > 29 && a.fps < 31, "and %.1f fps after it", a.fps); }
static void rate_60(void) { slots = 1; gpu_ms = 9; played a = play(3); ck(a.fps > 57 && a.fps < 61.5, "60 fps at 120 Hz: %.1f", a.fps); a = turns(6); ck(a.frames >= 160, "120 -> 60 Hz six times: %d frames in the half seconds after it (180 are due)", a.frames); hz = 60; a = play(3); ck(a.fps > 57 && a.fps < 61.5, "60 fps at 60 Hz: %.1f", a.fps); }
static void rescue(void) { play(2); gpu_ms = 50; play(4); ck(said("the gate stands aside"), "a GPU that can not fit the frame: the gate stands aside"); gpu_ms = 20; hz = 60; played a = play(3); ck(said("the grid again") && a.fps > 28.5, "the screen's rate changes: the grid again at once (%.1f fps)", a.fps); }
// touch protection over the game (slow_screen.h): the display at 60 Hz, a picture on for 66.7 ms and up to the next refresh, 12 to 15 a second; then a touch
static played stall(int on) { hz = on ? 60 : 120; pic_ms = on ? 66.7 : 0; return play(on ? 3.5 : 2); }
static void slow_old(void) { gpu_ms = 22; play(3); stall(1); played a = play(4); ck(a.fps < 17, "before: a screen that takes 12 to 15 pictures a second: the game at %.1f fps (the fault)", a.fps); stall(0); a = play(2); ck(a.fps > 28.5, "a touch: %.1f fps", a.fps); }
static void slow_30(void) {
    gpu_ms = 22; play(3); ck(!said("takes pictures slower"), "play at 30: not a slow screen"); stall(1); ck(said("takes pictures slower"), "a screen that takes 12 to 15 pictures a second: noticed within 3.5 s");
    played a = play(4); ck(a.fps > 28.5 && a.pics > 10.5 && a.pics < 17, "the game keeps its speed: %.1f fps, %.1f of them shown", a.fps, a.pics); stall(0); ck(said("keeps up again"), "a touch: noticed within 2 s");
    a = play(3); ck(a.fps > 28.5 && a.pics > 28.5, "and every frame shown again: %.1f fps, %.1f pictures", a.fps, a.pics); ck(!g_link_rescued && nr_link_active() && !rescue_until, "the game's start stays on the display's vsyncs"); }
static void slow_30_in(void) { ahead = 3; slow_30(); }
static void slow_fence_old(void) { by_fence = 1; slow_old(); ck(!said("takes pictures slower"), "and the screen was never taken for slow: the wait for its image counted as the GPU's work (%.0f ms last)", f_last); }
static void slow_fence(void) { by_fence = 1; slow_30(); double g = nr_gpu_last_ms(); ck(g > 20 && g < 26, "the GPU's time from fences: %.1f ms of 22", g); } static void slow_fence_in(void) { ahead = 3; slow_fence(); }
static void slow_60(void) { slots = 1; gpu_ms = 11; play(3); stall(1); played a = play(4); ck(a.fps > 56 && a.pics < 17, "60 fps under it: %.1f fps, %.1f shown", a.fps, a.pics); stall(0); a = play(3); ck(a.fps > 56 && a.pics > 56, "a touch: %.1f fps, %.1f shown", a.fps, a.pics); }
static void slow_not(void) { gpu_ms = 50; play(6); gpu_ms = 25; play(1); hz = 60; play(4); no_times = 1; gpu_ms = 50; hz = 120; play(6); ck(!said("takes pictures slower"), "a GPU that can not fit the frame, with and without GPU times: not a slow screen"); }
static void slow_not_fence(void) { by_fence = 1; slow_not(); }
static void slow_lost(void) { gpu_ms = 22; play(2); stall(1); int m = sc_makes; lose = 1; played a = play(3); ck(sc_makes == m + 1 && a.frames > 45, "the window lost while the screen is slow: made again %d time(s), judged anew, the game goes on (%d frames in 3 s, 36 to 45 at the screen's pace)", sc_makes - m, a.frames); stall(1); stall(0); a = play(3); ck(a.fps > 28.5 && a.pics > 28.5, "and %.1f fps, %.1f pictures after it", a.fps, a.pics); }
static int run(const char *name, void (*fn)(void), const char *env) {
    fflush(stdout); int fd[2]; if (pipe(fd)) return -1;
    pid_t p = fork(); if (p) { close(fd[1]); return fd[0]; }
    dup2(fd[1], 1); setvbuf(stdout, NULL, _IOLBF, 0); char b[200]; snprintf(b, sizeof b, "%s", env); for (char *s = strtok(b, " "); s; s = strtok(NULL, " ")) putenv(strdup(s));
    printf("-- %s%s%s\n", name, *env ? "   " : "", env); phone(); fn(); fflush(stdout); _exit(bad != 0); }
int main(void) {
    struct { const char *name; void (*fn)(void); const char *env; } c[] = { { "the screen's rate", rate_old, "DM_NR_VSYNC_RATE=0" }, { "the screen's rate", rate_30, "" }, { "the screen's rate, 60 fps", rate_60, "" }, { "the rescue", rescue, "" },
        { "a slow screen", slow_old, "DM_NR_SLOW_SCREEN=0" }, { "a slow screen, the wait at the game's frame start", slow_30, "" }, { "a slow screen, the wait in the present", slow_30_in, "" }, { "a slow screen, 60 fps", slow_60, "" }, { "a slow GPU", slow_not, "" }, { "a slow GPU, its time from fences", slow_not_fence, "" },
        { "a slow screen, the GPU's time from fences", slow_fence_old, "DM_NR_GPUTIME_MARK=0" }, { "a slow screen, the GPU's time from fences", slow_fence, "" }, { "a slow screen, the GPU's time from fences, the wait in the present", slow_fence_in, "" }, { "a slow screen, the window lost", slow_lost, "" } };
    enum { NC = sizeof c / sizeof *c }; int fd[NC], wrong = 0; for (int i = 0; i < NC; i++) fd[i] = run(c[i].name, c[i].fn, c[i].env);
    for (int i = 0; i < NC; i++) { char b[4096]; ssize_t n; while ((n = read(fd[i], b, sizeof b)) > 0) fwrite(b, 1, (size_t)n, stdout); }
    for (int i = 0, st; i < NC; i++) { wait(&st); wrong += !WIFEXITED(st) || WEXITSTATUS(st); }
    printf("t_present_sim: %s\n", wrong ? "WRONG" : "all right"); return wrong != 0;
}
