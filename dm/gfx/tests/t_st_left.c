// Stores left out (nr_exec.c), through the whole renderer on lavapipe, with what a tiler does to them: after a pass that does not store a target, the target is filled
//   with garbage (the calls that begin and end a pass are watched here, dynamic rendering's and render passes'). Then every picture that reads one shows it. t_st_left.sh
//   builds and runs it. Three frames of a game:
//   A  under 100 % 3D a scaled picture that only full-size passes read, through its full-size copy (nr_sgsr.c): the copy reads it (DM_NR_SGSR_READ=0: not counted)
//   B  a picture read once a frame and then drawn over; when the weather changes, something reads it after its last pass, for the first time there (DM_NR_ST_PLACE=1: learnt by the place alone)
//   C  a loading screen: a map is drawn every frame and nothing reads it yet; the world's first frame does (DM_NR_ST_QUIET=0: learnt in near-empty frames too)
//   And a target nothing ever reads must still lose its stores, in the frames of a world
#define main static golden_synth_main   // (its frames are not used here, only its helpers)
#include "../golden/golden_synth.c"
#undef main
#include "nr.h"
int g_golden; void golden_sub_begin(int n, const uint64_t *h) { (void)n; (void)h; } void golden_sub_end(void) {} void golden_present(const tex_t *t, const int c[4]) { (void)t; (void)c; }   // (no recorder here)
void nr_golden_frame_mark(const tex_t *t);
static int bad, cnt; static void ok(int c, const char *w) { cnt++; if (!c) bad++; printf("%s %s\n", c ? "ok  " : "FAIL", w); }
// ---------- the driver's calls watched ----------
typedef struct { VkImageView v; VkImage img; VkImageSubresourceRange r; } wview; static wview g_wv[4096]; static int g_nwv; static pthread_mutex_t g_wmu = PTHREAD_MUTEX_INITIALIZER;   // (pipelines and their passes are made on other threads too)
typedef struct { VkRenderPass rp; uint32_t n, dc; } wpass; static wpass g_wp[1024]; static int g_nwp; typedef struct { VkFramebuffer fb; uint32_t n; VkImageView v[9]; } wfb; static wfb g_wf[1024]; static int g_nwf;   // (dc: a bit for every attachment not stored)
static PFN_vkCreateImageView R_cv; static PFN_vkCmdBeginRendering R_br; static PFN_vkCmdEndRendering R_er; static PFN_vkCreateRenderPass R_cp; static PFN_vkCreateFramebuffer R_cf; static PFN_vkCmdBeginRenderPass R_bp; static PFN_vkCmdEndRenderPass R_ep;
static const wview *g_lost[9]; static int g_nlost; static unsigned long g_left, g_unread_left, g_npass[2]; static VkImage g_unread;
static void full(int n, int max) { if (n >= max) { fprintf(stderr, "a table of the test is full\n"); _exit(3); } }
static VKAPI_ATTR VkResult VKAPI_CALL w_cv(VkDevice d, const VkImageViewCreateInfo *ci, const VkAllocationCallbacks *a, VkImageView *o) { VkResult r = R_cv(d, ci, a, o); pthread_mutex_lock(&g_wmu); full(g_nwv, 4096); if (!r) g_wv[g_nwv++] = (wview){ *o, ci->image, ci->subresourceRange }; pthread_mutex_unlock(&g_wmu); return r; }
static VKAPI_ATTR VkResult VKAPI_CALL w_cp(VkDevice d, const VkRenderPassCreateInfo *ci, const VkAllocationCallbacks *a, VkRenderPass *o) { VkResult r = R_cp(d, ci, a, o); pthread_mutex_lock(&g_wmu); full(g_nwp, 1024);
    if (!r) { wpass w = { *o, ci->attachmentCount, 0 }; for (uint32_t i = 0; i < w.n; i++) w.dc |= (uint32_t)(ci->pAttachments[i].storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE) << i; g_wp[g_nwp++] = w; } pthread_mutex_unlock(&g_wmu); return r; }
static VKAPI_ATTR VkResult VKAPI_CALL w_cf(VkDevice d, const VkFramebufferCreateInfo *ci, const VkAllocationCallbacks *a, VkFramebuffer *o) { VkResult r = R_cf(d, ci, a, o); pthread_mutex_lock(&g_wmu); full(g_nwf, 1024);
    if (!r) { wfb w = { .fb = *o, .n = ci->pAttachments ? ci->attachmentCount : 0 }; for (uint32_t i = 0; i < w.n; i++) w.v[i] = ci->pAttachments[i]; g_wf[g_nwf++] = w; } pthread_mutex_unlock(&g_wmu); return r; }
static void lost(VkImageView v) { pthread_mutex_lock(&g_wmu); int i = g_nwv - 1; while (i >= 0 && g_wv[i].v != v) i--; pthread_mutex_unlock(&g_wmu); if (i < 0) { fprintf(stderr, "unknown view\n"); _exit(3); } g_lost[g_nlost++] = &g_wv[i]; g_left++; g_unread_left += g_wv[i].img == g_unread; }
static void att(const VkRenderingAttachmentInfo *a) { if (a && a->imageView && a->storeOp == VK_ATTACHMENT_STORE_OP_DONT_CARE) lost(a->imageView); }
static VKAPI_ATTR void VKAPI_CALL w_br(VkCommandBuffer cb, const VkRenderingInfo *ri) { g_nlost = 0; g_npass[0]++; for (uint32_t i = 0; i < ri->colorAttachmentCount; i++) att(&ri->pColorAttachments[i]); att(ri->pDepthAttachment); R_br(cb, ri); }
static VKAPI_ATTR void VKAPI_CALL w_bp(VkCommandBuffer cb, const VkRenderPassBeginInfo *bi, VkSubpassContents c) {
    g_nlost = 0; g_npass[1]++; pthread_mutex_lock(&g_wmu); int p = g_nwp - 1, f = g_nwf - 1; while (p >= 0 && g_wp[p].rp != bi->renderPass) p--; while (f >= 0 && g_wf[f].fb != bi->framebuffer) f--; pthread_mutex_unlock(&g_wmu);
    if (p < 0 || f < 0) { fprintf(stderr, "unknown pass\n"); _exit(3); } const VkRenderPassAttachmentBeginInfo *ab = bi->pNext; const VkImageView *v = ab ? ab->pAttachments : g_wf[f].v;   // (ab: an imageless framebuffer)
    for (uint32_t i = 0; i < g_wp[p].n; i++) if (g_wp[p].dc >> i & 1) lost(v[i]); R_bp(cb, bi, c); }
static void garbage(VkCommandBuffer cb) {
    if (!g_nlost) return; nr_barrier_all(cb);
    for (int i = 0; i < g_nlost; i++) { VkClearColorValue c = { { 0.9f, 0.1f, 0.8f, 0.3f } }; VkClearDepthStencilValue z = { 0.123f, 0 }; const wview *w = g_lost[i]; VkImageSubresourceRange r = w->r;
        if (r.aspectMask & VK_IMAGE_ASPECT_COLOR_BIT) nrv.vkCmdClearColorImage(cb, w->img, VK_IMAGE_LAYOUT_GENERAL, &c, 1, &r); else nrv.vkCmdClearDepthStencilImage(cb, w->img, VK_IMAGE_LAYOUT_GENERAL, &z, 1, &r); }
    g_nlost = 0; nr_barrier_all(cb); }
static VKAPI_ATTR void VKAPI_CALL w_er(VkCommandBuffer cb) { R_er(cb); garbage(cb); }
static VKAPI_ATTR void VKAPI_CALL w_ep(VkCommandBuffer cb) { R_ep(cb); garbage(cb); }
// ---------- the frames ----------
static uint64_t VB, IB, OUT; static prog_t *flat, *smp; static tex_t *X, *Y, *Z, *M, *U, *S;
static void quad(float r, float g, float b, float k) { static uint64_t at; uint64_t a = VB + (at++ % 512) * 128; float v[] = { -k, k, 0, r, g, b,  3 * k, k, 0, r, g, b,  -k, -3 * k, 0, r, g, b }; memcpy((void *)(uintptr_t)a, v, sizeof v); vbuf(a, sizeof v); program(flat); draw_idx(3, IB); }   // (a triangle over the target, or a part of it)
static void sample(int tid) { static const float v[] = { -1, 1, 0, 0, 0, 0,  3, 1, 0, 2, 0, 0,  -1, -3, 0, 0, 2, 0 }; memcpy((void *)(uintptr_t)(VB - 256), v, sizeof v); vbuf(VB - 256, sizeof v); program(smp); tex_handle(1, 0, tid, 1); draw_idx(3, IB); }
static void over(const tex_t *t, int w, int h) { set_rt(t, NULL); viewport(w, h); int32_t b = 1; cmd(OP_BARRIER, &b, 4); }   // (a pass over what is there: it loads the target)
static void on(const tex_t *t, int w, int h) { over(t, w, h); clear(0, 0, 0); }   // (a frame's first pass on a target)
static void begin(void) { static const int f[2] = { NVN_FORMAT_RGB32F, NVN_FORMAT_RGB32F }, o[2] = { 0, 12 }; g_cmd = g_pool_mem; cmd_begin(); depth_state(0); blend0(0, 1, 1); vlayout(2, f, o, 24); }
// the frame's end: its last target read back (the CPU waits for it), then the frame counted as shown
static uint32_t end(const tex_t *t, int w, int h) { copy_tb(OP_COPY_T2B, t, OUT, w, h); submit(cmd_end()); mtl_finish(); nr_golden_frame_mark(t); uint32_t v; memcpy(&v, (void *)(uintptr_t)(OUT + 4 * (uint64_t)(h / 2 * w + w / 2)), 4); return v & 0xffffff; }
static uint32_t rgb(int f, float c[3]) { int r = f * 37 & 255, g = f * 91 & 255, b = f * 53 & 255; c[0] = r / 255.0f; c[1] = g / 255.0f; c[2] = b / 255.0f; return (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16; }
static void world(void) { for (int i = 0; i < 48; i++) { if (i % 24 == 0) on(i ? U : S, 128, 128); quad(0.3f, 0.2f, 0.1f, 0.2f); } }   // (enough draws for a frame of the world; U is read by nothing)
int main(int argc, char **argv) {
    if (argc < 2) return 2; int scaled = getenv("DM_NR_RES_SCALE") != NULL; const char *want = getenv("T_WANT"); int wa = 0, wb = 0, wc = 0, seen = 0; if (want) sscanf(want, "%d,%d,%d", &wa, &wb, &wc);   // (T_WANT=a,b,c: 1 where the old rule is asked for and must show its fault)
    g_sh[3] = (shader_def){ "st_smp.frag", "pixel", "b fp_t0 tex 0 0 0 0 1\ncolors 1 1\n", { 'S', 'T', 'S', 'M', 'P', 0, 'F', 1 } }; setenv("DM_PROGRAM_ID", DM_GAME_ID, 1); if (!shaders_setup(getenv("SYNTH"), argv[1])) return 2;
    g_pool_mem = mmap((void *)(uintptr_t)POOL_ADDR, POOL_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0); g_heap = mmap((void *)(uintptr_t)HEAP_ADDR, 1 << 16, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (g_pool_mem != (void *)(uintptr_t)POOL_ADDR || g_heap != (void *)(uintptr_t)HEAP_ADDR) return 2;
    g_pool = heap_alloc_(sizeof *g_pool); g_pool->magic = MAGIC('P', 'O', 'O', 'L'); g_pool->flags = NVN_MEMORY_POOL_FLAGS_CPU_CACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED; g_pool->mem = g_pool_mem; g_pool->size = POOL_SIZE;
    mtl_set_depth_zero(1); mtl_set_origin_lower_left(0); mtl_pool_add(g_pool_mem, POOL_SIZE); nvn_dirty_add_range(g_pool_mem, POOL_SIZE); mtl_finish();
    if (!nrv.vkCreateImageView || !nrv.vkCreateRenderPass) { fprintf(stderr, "no device yet\n"); return 2; }
#define WATCH(f, r, w) do { r = nrv.f; if (r) nrv.f = w; } while (0)   // (no dynamic rendering on an older GPU)
    WATCH(vkCreateImageView, R_cv, w_cv); WATCH(vkCmdBeginRendering, R_br, w_br); WATCH(vkCmdEndRendering, R_er, w_er);
    WATCH(vkCreateRenderPass, R_cp, w_cp); WATCH(vkCreateFramebuffer, R_cf, w_cf); WATCH(vkCmdBeginRenderPass, R_bp, w_bp); WATCH(vkCmdEndRenderPass, R_ep, w_ep);
    VB = POOL_ADDR + 0x140100; IB = POOL_ADDR + 0x130000; OUT = POOL_ADDR + 0x180000; uint16_t qi[] = { 0, 1, 2 }; memcpy((void *)(uintptr_t)IB, qi, sizeof qi);
    X = mk_tex(NVN_FORMAT_RGBA8, WW, WH); Y = mk_tex(NVN_FORMAT_RGBA8, 128, 128); Z = mk_tex(NVN_FORMAT_RGBA8, 128, 128); M = mk_tex(NVN_FORMAT_RGBA8, 256, 256); U = mk_tex(NVN_FORMAT_RGBA8, 128, 128); S = mk_tex(NVN_FORMAT_RGBA8, 128, 128);
    mtl_reg_tex(1, X, NULL); mtl_reg_tex(2, M, NULL); mtl_reg_tex(3, S, NULL); mtl_set_tex_pool_n(64); samp_par pt = { NVN_MIN_FILTER_NEAREST, NVN_MAG_FILTER_NEAREST, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE, 0, 0, 0, 0, 1000, 0, 1, { 0, 0, 0, 0 } }; mtl_reg_samp(1, &pt);
    flat = mk_prog(0, 1); smp = mk_prog(0, 3); float c[3], d[3]; int off = 0;
    for (int f = 0; f < 6; f++) { begin(); on(X, WW, WH); quad(0, 0, 0, 1); on(Z, 128, 128); sample(1); sample(2); sample(3); end(Z, 128, 128); }   // (the pipelines first)
    if (scaled) {   // A
        off = 0; for (int f = 0; f < 40; f++) { uint32_t w = rgb(f + 3, c); begin(); world(); on(X, WW, WH); quad(c[0], c[1], c[2], 1); on(Y, 128, 128); sample(1); off += end(Y, 128, 128) != w; }
        nr_img *x = nr_img_for(X), *y = nr_img_for(Y); printf("     A: a %ux%u picture drawn at %ux%u, read by a full-size pass only: %d of 40 frames wrong\n", x->lw, x->lh, x->w, x->h, off); ok(x->scaled && !y->scaled, "the picture is scaled, the pass that reads it is not");
        if (wa) { ok(off > 20, "its copy not counted as a read: garbage, and this test sees it"); seen = 1; } else ok(!off, "the scaled picture is there"); }
    {   // B
        off = 0; int rain = 0, dry = 0; for (int f = 0; f < 120; f++) { if (f % 20 == 0) rain = f / 20 & 1; uint32_t w0 = rgb(f + 3, c), w1 = rgb(f + 90, d); int splits = 1 + f / 40; begin(); world(); on(M, 256, 256); quad(c[0], c[1], c[2], 1); on(Y, 128, 128); sample(2);
            for (int k = 0; k < splits; k++) { over(M, 256, 256); quad(d[0], d[1], d[2], 1); on(S, 128, 128); quad(0, 0, 0, 1); }   // (drawn over, in passes that come and go)
            if (rain) { on(Z, 128, 128); sample(2); off += end(Z, 128, 128) != w1; } else { over(Y, 128, 128); quad(c[0], c[1], c[2], 0.5f); dry += end(Y, 128, 128) != w0; } }
        printf("     B: a picture read after its last pass only in rain: %d of 60 frames of rain wrong, %d of 60 dry ones\n", off, dry); if (wb) { ok(off > 0, "learnt by the place alone: garbage as the rain begins, and this test sees it"); seen = 1; } else ok(!off && !dry, "the rain reads what was drawn"); }
    {   // C
        tex_t *N2 = mk_tex(NVN_FORMAT_RGBA8, 256, 256); mtl_reg_tex(4, N2, NULL); off = 0; int first = 0; for (int f = 0; f < 60; f++) { rgb(f + 3, c); begin(); on(N2, 256, 256); quad(c[0], c[1], c[2], 1); on(Y, 128, 128); quad(c[0], c[1], c[2], 1); end(Y, 128, 128); }
        for (int f = 0; f < 20; f++) { uint32_t w = rgb(62, c); begin(); on(Z, 128, 128); sample(4); world(); on(Y, 128, 128); quad(0, 0, 0, 1); int e = end(Z, 128, 128) != w; off += e; if (!f) first = e; }
        printf("     C: a map drawn on a loading screen, read by the world: %d of 20 frames wrong%s\n", off, first ? ", the first one too" : ""); if (wc) { ok(off > 0, "learnt on the loading screen: garbage, and this test sees it"); seen = 1; } else ok(!off, "the world finds its map"); }
    {   // the saving itself
        nr_img *u = nr_img_for(U); g_unread = u->img; unsigned long was = g_unread_left; for (int f = 0; f < 60; f++) { rgb(f, c); begin(); world(); on(Y, 128, 128); quad(c[0], c[1], c[2], 1); end(Y, 128, 128); } was = g_unread_left - was;
        printf("     a target nothing reads: its store left out in %lu of 60 frames; %lu stores left out in all (%lu passes by dynamic rendering, %lu render passes)\n", was, g_left, g_npass[0], g_npass[1]); ok(was >= 55, "a target nothing reads still loses its stores"); }
    if (want && !seen) ok(0, "T_WANT without a case"); printf("%d of %d\n", cnt - bad, cnt); fflush(stdout); _exit(bad != 0);
}
