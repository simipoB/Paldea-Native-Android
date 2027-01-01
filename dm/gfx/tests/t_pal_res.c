// Scarlet / Violet's automatic resolution as a whole: the renderer's part as it is built (t_pal_res.sh cuts it out of native/nr_tex.c), host/pal_res.c with the call it makes once a frame, a stand-in for
//   the game's function that keeps to the rule pal_res.c describes, and a phone made up here: its GPU slows down until a frame takes what the clocks are asked for (75 % of it, battery saver 85 %),
//   within what it can do. First as it was (DM_PAL_RES=0, DM_NR_RES_JUDGE=0): that must show the faults. Every case is a process of its own: the code reads its settings once
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
static int quiet = 1;
#define NLOG(...) do { if (!quiet) { printf("      "); printf(__VA_ARGS__); putchar('\n'); } } while (0)
#define LOG NLOG
// ---- what the piece of nr_tex.c needs around it
static uint64_t sim_ns = 1000000000ull; static int sim_clock(clockid_t c, struct timespec *t) { (void)c; t->tv_sec = (time_t)(sim_ns / 1000000000ull); t->tv_nsec = (long)(sim_ns % 1000000000ull); return 0; }
#define clock_gettime sim_clock
typedef struct nr_img { struct nr_img *next; int half, elig; void *img; } nr_img; enum { IMG_HASH = 1 }; static nr_img *g_imgs[1]; typedef void *VkCommandBuffer;
static struct { void *dev; struct { uint32_t vendorID; } props; } N = { &N, { 0x5143 } }; static int g_nr_sub; static uint64_t g_res_frames; static _Atomic int g_half_want; static struct { _Atomic int state; float f; } g_rp;
_Atomic uint64_t g_nr_shown_total, g_nr_uneven_total; static int remade;
static int nr_arm_own_driver(void) { return 0; } static void nr_pool_late_frame(void) {} static void grave_tick(void) {} static VkCommandBuffer nr_once_begin(void) { return 0; } static void nr_once_end(VkCommandBuffer c) { (void)c; } static void nr_rp_drop_view_fbs(void) {}
static float img_f(const nr_img *x, float f) { (void)x; return f; } static int res_remake(nr_img *x, float f, VkCommandBuffer c, nr_img *p) { (void)x; (void)f; (void)c; (void)p; return 0; }
static void res_apply_with(float f, int pre); static void res_request(float f);
#include "res_part.inc"
static void res_apply_with(float f, int pre) { (void)pre; g_res_cur = f; atomic_store(&g_rp.state, 0); remade++; }
static int prep; static void res_request(float f) { if (atomic_load(&g_rp.state)) return; g_rp.f = f; atomic_store(&g_rp.state, 1); prep = 6; }   // (made ahead on a helper thread: a few frames)
// ---- the phone
static double full, top_clk, clk, aim, period, shown_ms, gpu_seen, noise, odd; static int no_times, renderer_native = 1; static double lagged[3];   // (the time the judges see is that of a level set four frames ago: recorded, drawn, finished)
double nr_gpu_last_ms(void) { return no_times ? 0 : gpu_seen; }
double dm_clock_target_ms(void) { return aim * period / 100; }
int rsel_native(void) { return renderer_native; }
// ---- the game's side
#include "../../host/pal_res.c"
static uint8_t c[256]; static int blocked, ours, want60, k_now = 1; static int G(int o) { int v; memcpy(&v, c + o, 4); return v; } static void P(int o, int v) { memcpy(c + o, &v, 4); }
static void rule(uint8_t *ctl) {   // (by the rule, not the game's code)
    int mode = G(SR_FORCED) < 8 ? G(SR_FORCED) : G(SR_FIXED), l = G(SR_LEVEL), to = l; double sum; (void)ctl; if (mode != 1 || blocked) return;
    if (G(SR_WAIT) > 0) { P(SR_WAIT, G(SR_WAIT) - 1); return; }
    memcpy(&sum, c + SR_SUM, 8); sum += nr_gpu_last_ms(); int calls = G(SR_CALLS) + 1; double share = sum / calls / (want60 ? 1000 / 60.0 : 1000 / 30.0);
    if (calls < G(SR_FRAMES)) { memcpy(c + SR_SUM, &sum, 8); P(SR_CALLS, calls); return; }
    sum = 0; memcpy(c + SR_SUM, &sum, 8); P(SR_CALLS, 0);
    if (share >= 0.95) { P(SR_LOW, 0); if (to < G(SR_DEEP)) to++; else to = G(SR_DEEP); }
    else if (share <= 0.8) { int low = G(SR_LOW) + 1; if (low >= G(SR_LOWS)) { low = 0; if (to > 0) to--; } P(SR_LOW, low); }
    if (to != l) { P(SR_LEVEL, to); P(SR_WAIT, 2); }
}
// ---- the 60 fps hold (nvn_frame.c dyn_tick): two refreshes while frames do not fit in one
#include "../nvn/nvn_fstep.h"
static nvn_fstep hold;
static int frames, late, lv_changes, sc_changes; static double t_sum, pix, least_total, most_total; static float heat_now = 1;
static double total(void) { return zr_share(G(SR_LEVEL)) * (g_res_cur < 0 ? 1 : g_res_cur); }
static void play(double sec) {
    frames = late = lv_changes = sc_changes = 0; t_sum = pix = 0; least_total = 9; most_total = 0; double t0 = (double)sim_ns;
    while (((double)sim_ns - t0) / 1e9 < sec) {
        int was = G(SR_LEVEL), deep = G(SR_DEEP); float sc = g_res_cur;
        if (ours) pal_res_step(c); else rule(c);
        if (G(SR_DEEP) != deep) { printf("WRONG: the deepest level is not put back\n"); exit(1); }
        double share = total(), w = full * (0.3 + 0.7 * share * share) * (1 + noise * (rand() / (double)RAND_MAX * 2 - 1)), t = w / clk, want = aim * period / 100;
        double to = w / want; to = to > top_clk ? top_clk : to < 0.12 ? 0.12 : to; clk += (to - clk) * (to > clk ? 0.3 : 0.08); if (clk > top_clk) clk = top_clk;   // (up in a few frames, down slower)
        gpu_seen = lagged[2]; lagged[2] = lagged[1]; lagged[1] = lagged[0]; lagged[0] = t;
        shown_ms = t > period ? ceil(t / (1000 / 60.0) - 0.02) * 1000 / 60.0 : period; late += t > 1.02 * period; frames++; t_sum += t; pix += share * share;
        atomic_fetch_add(&g_nr_shown_total, 1); if (rand() < odd * RAND_MAX) atomic_fetch_add(&g_nr_uneven_total, 1);
        if (want60) { nvn_fstep_next(&hold, shown_ms / (1000 / 60.0), t / (1000 / 60.0), 1, 2, 0); k_now = hold.k; period = k_now * 1000 / 60.0; }
        nr_res_heat(heat_now); if (prep && !--prep) atomic_store(&g_rp.state, 2);
        nr_res_frame(); sim_ns += (uint64_t)(shown_ms * 1e6);
        lv_changes += G(SR_LEVEL) != was; sc_changes += g_res_cur != sc && sc > 0; share = total(); if (share < least_total) least_total = share;
        if (share > most_total) most_total = share;
    }
}
static void say(const char *what) { printf("   %-34s level %d, scale %3.0f %%, together %3.0f %% of the width (least %.0f); %d + %d changes, GPU %.1f ms, %.1f %% late, %.0f fps\n", what, G(SR_LEVEL), g_res_cur * 100, total() * 100, least_total * 100, lv_changes, sc_changes, t_sum / frames, 100.0 * late / frames, frames ? 1000 / (period) : 0); }
static int bad; static void ck(int ok, const char *w) { printf("%s: %s\n", ok ? "ok" : "WRONG", w); bad += !ok; }
static void start(double ms) {   // ms: the full picture at the GPU's highest clock
    srand(5); full = ms; top_clk = clk = 1; noise = 0.04; period = want60 ? 1000 / 60.0 : 1000 / 30.0; if (!aim) aim = 75;
    memset(c, 0, sizeof c); P(SR_FIXED, 1); P(SR_FORCED, 8); P(SR_DEEP, 4); P(SR_LOWS, 15); P(SR_FRAMES, 2); g_game_step = rule; zr_reset(1); res_init();
}
static int run(const char *name, void (*f)(void), int old, const char *floor, const char *env) {   // old: 1 as it was before 12-31, 2 the renderer's alone by the new rule (DM_PAL_RES=0)
    fflush(stdout); pid_t p = fork();
    if (!p) { bad = 0; printf("%s\n", name); setenv("DM_NR_RES_SCALE", "auto", 1); setenv("DM_NR_RES_MIN", floor, 1); if (old == 1) setenv("DM_NR_RES_JUDGE", "0", 1);
        ours = !old; if (env && *env) { char b[128]; snprintf(b, sizeof b, "%s", env); char *e = strchr(b, '='); *e = 0; setenv(b, e + 1, 1); if (!strcmp(b, "DM_FPS_TARGET")) want60 = 1; }
        quiet = !getenv("SAY"); f(); fflush(stdout); _exit(bad ? 1 : 0); }
    int st; waitpid(p, &st, 0); return !(WIFEXITED(st) && !WEXITSTATUS(st));
}
// ---- as it was
static void old_warm(void) { start(24); play(30); heat_now = 0.7f; play(150); say("warm"); heat_now = 1; play(180); say("cool for three minutes"); ck(total() < 0.9, "the picture sinks on a warm phone and stays down (the fault)"); }
static void old_edge(void) { start(36); play(20); play(120); say("a scene that does not quite fit"); ck(lv_changes + sc_changes > 20, "the two of them never settle (the fault)"); }
static void old_saver(void) { aim = 100; start(20); play(120); say("battery saver, a light scene"); ck(total() < 0.7, "clocks aimed at the whole frame pull the picture down in a light scene (the fault)"); }
// ---- and now
static void warm(void) { start(24); play(60); say("cool"); ck(total() > 0.99 && !lv_changes && !sc_changes, "a cool phone: the full picture, always");
    heat_now = 0.7f; play(150); say("warm"); ck(G(SR_LEVEL) == 2 && g_res_cur > 0.99 && least_total > 0.79, "a warm phone: 80 % by the game's level, no lower, nothing made anew");
    heat_now = 1; play(20); say("cool again"); ck(total() > 0.99, "cool again: the full picture within 20 s"); heat_now = 0.86f; play(60); ck(G(SR_LEVEL) == 1, "a little warm: one level"); }
static void edge(void) { for (int f = 34; f <= 60; f += 2) { full = f; play(20); play(120); char b[40]; snprintf(b, sizeof b, "a full picture of %d ms", f); say(b); ck(lv_changes + sc_changes <= 12 && 100 * late <= 5 * frames && (sc_changes == 0 || G(SR_LEVEL) == 4), "few changes, few late frames, the renderer's stands aside above the lowest level"); } }
static void edge0(void) { start(34); edge(); }
static void heavy(void) { start(20); play(20); full = 60; play(10); say("a heavy moment"); ck(total() < 0.8, "too much: lower"); full = 20; play(40); say("over"); ck(total() > 0.99, "over: the full picture within 40 s"); }
static void weak(void) { start(20); play(10); full = 80; play(40); say("far too heavy"); ck(G(SR_LEVEL) == 4 && g_res_cur < 0.71, "the renderer's goes on below the game's lowest level"); play(120); say("for two minutes more"); ck(100 * late <= 6 * frames, "few late frames then");
    full = 20; play(90); say("a light scene again"); ck(total() > 0.99, "all the way back within a minute and a half"); }
static void weak_old(void) { start(20); play(10); full = 80; play(160); say("far too heavy, as it was"); }
static void floor75(void) { start(130); play(120); say("a strong phone's floor"); ck(G(SR_LEVEL) == 4 && g_res_cur > 0.79, "not below 75 %"); }
static void mali(void) { N.props.vendorID = 0x13B5; start(130); play(120); say("Mali"); ck(G(SR_LEVEL) == 4 && g_res_cur > 0.69, "Mali: not below 70 %"); }
static void deep5(void) { start(130); P(SR_DEEP, 5); play(120); say("0.5 x 0.5 allowed"); ck(G(SR_LEVEL) == 5 && g_res_cur < 0.99, "a low tier: the game's 0.5 x 0.5 too, then the renderer's"); full = 20; play(110); say("light again"); ck(total() > 0.99, "and back"); }
static void sixty(void) { start(10); play(60); say("60 fps, light"); ck(k_now == 1 && total() > 0.99 && !lv_changes, "60: the full picture"); heat_now = 0.7f; play(40); ck(G(SR_LEVEL) == 2, "60, warm: 80 %"); heat_now = 1; play(20); ck(total() > 0.99, "and back"); }
static void sixty30(void) { start(45); play(60); say("60 wanted, 30 held"); play(120); say("two minutes more"); ck(k_now == 2 && lv_changes + sc_changes <= 2, "60 wanted, 30 held: no to and fro"); }
static void saver(void) { aim = 85; start(20); play(120); say("battery saver, a light scene"); ck(total() > 0.99 && !lv_changes && !sc_changes, "battery saver at 85 %: the full picture in a light scene"); full = 45; play(20); play(120); say("a heavy one"); ck(lv_changes <= 14 && 100 * late <= 5 * frames, "a heavy one: steady"); full = 20; play(150); say("a light one again"); ck(total() > 0.99, "and back"); }
static void held(void) { nr_res_host(0.7f); start(24); nr_res_auto(0); play(30); say("a percentage held"); ck(fabsf(g_res_cur - 0.7f) < 0.01f && G(SR_LEVEL) == 0, "a percentage held: exactly that"); full = 90; play(30); say("too heavy"); ck(fabsf(g_res_cur - 0.7f) < 0.01f && G(SR_LEVEL) >= 2, "the scale stays, the game's levels work under it"); }
static void ceiling(void) { nr_res_host(0.8f); start(24); play(30); say("the settings' 80 %"); ck(fabsf(g_res_cur - 0.8f) < 0.01f && G(SR_LEVEL) == 0, "the settings' scale is the most"); nr_res_host(1); play(10); say("taken back"); ck(total() > 0.99, "taken back while playing: full"); }
static void fixed(void) { start(45); play(30); say("in play"); double had = total(); P(SR_FIXED, 0); P(SR_LEVEL, 0); play(5); say("a scene with a fixed level"); ck(g_res_cur < 0.99 && g_res_cur > had - 0.06, "a fixed level, too heavy: the renderer's takes over at about the same picture"); int r = remade; play(60); ck(remade - r <= 6, "and stays about there");
    P(SR_FIXED, 1); play(5); say("back in play"); ck(g_res_cur > 0.99 && G(SR_LEVEL) >= 1, "back in play: the game's levels again, the scale back at 100 %"); play(60); ck(!sc_changes, "and it stands aside"); }
static void follow(void) { blocked = 1; start(50); play(60); say("the game does not follow"); ck(G(SR_LEVEL) == 0 && g_res_cur < 0.91, "a game that does not change its level (a mod): the renderer's own goes on"); }
static void notimes(void) { no_times = 1; start(50); play(60); ck(G(SR_LEVEL) == 0 && g_res_cur > 0.99, "no GPU times: nothing is judged"); }
static void older(void) { renderer_native = 0; start(50); play(60); ck(G(SR_LEVEL) == 4 || lv_changes > 0, "the older engine: the game's own judging"); }
static void unevenly(void) { odd = 0.1; start(24); play(120); say("a tenth shown unevenly"); ck(total() > 0.99, "frames shown unevenly do not pull the picture down while the game's levels are judged"); }
static void alone(void) { start(24); P(SR_FIXED, 0); play(30); heat_now = 0.7f; play(150); say("the renderer's alone, warm"); ck(fabsf(g_res_cur - 0.8f) < 0.01f, "warm: 80 %"); heat_now = 1; play(60); say("cool again"); ck(g_res_cur > 0.99, "cool again: full within a minute"); }
int main(int argc, char **argv) {
    int w = 0; (void)argc; (void)argv;
    printf("---- as it was: the game's and the renderer's, each by itself\n");
    w += run("a warm spell", old_warm, 1, "0.5", ""); w += run("a scene that does not quite fit", old_edge, 1, "0.5", ""); w += run("battery saver", old_saver, 1, "0.5", ""); w += run("a weak phone", weak_old, 1, "0.5", "");
    printf("---- one automatic resolution\n");
    w += run("a warm spell", warm, 0, "0.5", ""); w += run("scenes that do not quite fit", edge0, 0, "0.5", ""); w += run("a heavy moment", heavy, 0, "0.5", ""); w += run("a weak phone", weak, 0, "0.5", "");
    w += run("tiers", floor75, 0, "0.75", ""); w += run("Mali", mali, 0, "0.5", ""); w += run("DM_PAL_DYNRES_MIN", deep5, 0, "0.5", ""); w += run("60 fps", sixty, 0, "0.5", "DM_FPS_TARGET=60"); w += run("60 fps out of reach", sixty30, 0, "0.5", "DM_FPS_TARGET=60");
    w += run("battery saver", saver, 0, "0.5", ""); w += run("a percentage held", held, 0, "0.5", ""); w += run("the settings' scale", ceiling, 0, "0.5", ""); w += run("a scene with a fixed level", fixed, 0, "0.5", ""); w += run("a mod in the way", follow, 0, "0.5", "");
    w += run("no GPU times", notimes, 0, "0.5", ""); w += run("the older engine", older, 0, "0.5", ""); w += run("uneven frames", unevenly, 0, "0.5", ""); w += run("the renderer's alone (other games)", alone, 0, "0.5", ""); w += run("the same, DM_PAL_RES=0", alone, 2, "0.5", "");
    printf("t_pal_res: %s\n", w ? "WRONG" : "all right"); return w != 0;
}
