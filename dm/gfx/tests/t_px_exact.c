// Full-screen steps under 100 % 3D read the pixel they draw (nr.h nr_px_scale, nr_exec.c sup_prepare, gr_vk.c gr_sup), on lavapipe through the whole renderer; t_px_exact.sh
//   builds and runs it. One pass writes every pixel's own place into a scaled target, the next one, as large, fetches "its" pixel from it the way the translated
//   shaders do, and says where it got another one: by gl_FragCoord (px_place.frag) and by the texture's size times an interpolated 0 .. 1 (px_size.frag, a reflection
//   step does it so). Also: the size the shaders are told is the game's, and a half-size picture read in the same pass (it keeps the plain way) reads no worse.
//   DM_NR_PIXEL_EXACT=0: the old reads, and the test must see them; T_OLD=<per cent>: how much those had wrong by the size (a place that divides to a whole number is a
//   matter of luck there, both ways)
#define main static golden_synth_main   // (its frames are not used here, only its helpers)
#include "../golden/golden_synth.c"
#undef main
#include "nr.h"
int g_golden; void golden_sub_begin(int n, const uint64_t *h) { (void)n; (void)h; } void golden_sub_end(void) {} void golden_present(const tex_t *t, const int c[4]) { (void)t; (void)c; }   // (no recorder here)
static int bad, cnt; static void ok(int c, const char *w) { cnt++; if (!c) bad++; printf("%s %s\n", c ? "ok  " : "FAIL", w); }
static uint8_t *raw(nr_img *x) {   // the image's own texels, not stretched
    nr_finish(); void *map; VkBuffer rb = nr_buf_make((VkDeviceSize)x->w * x->h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &map, NULL);
    VkCommandBuffer cb = nr_once_begin(); nr_barrier_all(cb); VkBufferImageCopy rg = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { x->w, x->h, 1 } };
    nrv.vkCmdCopyImageToBuffer(cb, x->img, VK_IMAGE_LAYOUT_GENERAL, rb, 1, &rg); nr_once_end(cb); return map; }
// the share of pixels off when a picture of half the size is read the plain way (down to the game's size, halved, back up, cut each time): what the old code gives
static double plain(uint32_t w, uint32_t h, float s) { double in = 1; for (int a = 0; a < 2; a++) { uint32_t n = a ? h : w, k = 0; for (uint32_t i = 0; i < n; i++) k += (uint32_t)(int)((float)((int)(((float)i + 0.5f) / s) >> 1) * s) == i >> 1; in *= (double)k / n; } return 100 * (1 - in); }
int main(int argc, char **argv) {
    if (argc < 2) return 2; const char *pe = getenv("DM_NR_PIXEL_EXACT"); int exact = !(pe && !strcmp(pe, "0")), full = !getenv("DM_NR_RES_SCALE") || atof(getenv("DM_NR_RES_SCALE")) > 0.99; enum { TW = 1920, TH = 1080 }; double old = getenv("T_OLD") ? atof(getenv("T_OLD")) : 5;
    static const char *RD = "b support_buffer support -1 0 0 0 1\nb fp_t0 tex 0 0 0 0 1\nb fp_t1 tex 1 0 0 0 1\ncolors 1 1\n";
    g_sh[1] = (shader_def){ "px_put.frag", "pixel", "colors 1 1\n", { 'P', 'X', 'P', 'U', 'T', 0, 'F', 1 } }; g_sh[2] = (shader_def){ "px_place.frag", "pixel", RD, { 'P', 'X', 'P', 'L', 'A', 'C', 'F', 1 } }; g_sh[3] = (shader_def){ "px_size.frag", "pixel", RD, { 'P', 'X', 'S', 'I', 'Z', 'E', 'F', 1 } };
    setenv("DM_PROGRAM_ID", DM_GAME_ID, 1); if (!shaders_setup(getenv("SYNTH"), argv[1])) return 2;
    g_pool_mem = mmap((void *)(uintptr_t)POOL_ADDR, POOL_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0); g_heap = mmap((void *)(uintptr_t)HEAP_ADDR, 1 << 16, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (g_pool_mem != (void *)(uintptr_t)POOL_ADDR || g_heap != (void *)(uintptr_t)HEAP_ADDR) return 2;
    g_pool = heap_alloc_(sizeof *g_pool); g_pool->magic = MAGIC('P', 'O', 'O', 'L'); g_pool->flags = NVN_MEMORY_POOL_FLAGS_CPU_CACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED; g_pool->mem = g_pool_mem; g_pool->size = POOL_SIZE;
    mtl_set_depth_zero(1); mtl_set_origin_lower_left(0); mtl_pool_add(g_pool_mem, POOL_SIZE); nvn_dirty_add_range(g_pool_mem, POOL_SIZE);
    const uint64_t VB = POOL_ADDR + 0x140000, IB = VB + 0x1000; static const float tri[] = { -1, 1, 0, 0, 0, 0,  3, 1, 0, 2, 0, 0,  -1, -3, 0, 0, 2, 0 }; memcpy((void *)(uintptr_t)VB, tri, sizeof tri);   // (one triangle over the screen; its "colour" runs 0 .. 1 across and down it)
    uint16_t qi[] = { 0, 1, 2 }; memcpy((void *)(uintptr_t)IB, qi, sizeof qi); static const int f[2] = { NVN_FORMAT_RGB32F, NVN_FORMAT_RGB32F }, o[2] = { 0, 12 };
    tex_t *A = mk_tex(NVN_FORMAT_RGBA8, TW, TH), *H = mk_tex(NVN_FORMAT_RGBA8, TW / 2, TH / 2), *B = mk_tex(NVN_FORMAT_RGBA8, TW, TH); mtl_reg_tex(1, A, NULL); mtl_reg_tex(2, H, NULL); mtl_set_tex_pool_n(64);
    samp_par pt = { NVN_MIN_FILTER_NEAREST, NVN_MAG_FILTER_NEAREST, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE, 0, 0, 0, 0, 1000, 0, 1, { 0, 0, 0, 0 } }; mtl_reg_samp(1, &pt);
    prog_t *put = mk_prog(0, 1), *rd[2] = { mk_prog(0, 2), mk_prog(0, 3) }; static const char *how[2] = { "by gl_FragCoord", "by the size times 0 .. 1" };
    for (int s = 0; s < 2; s++) for (int k = 0; k < 2; k++) {   // (each twice: the first draw may have to wait for its pipeline)
        g_cmd = g_pool_mem; cmd_begin(); depth_state(0); blend0(0, 1, 1); vlayout(2, f, o, 24); vbuf(VB, sizeof tri);
        program(put); set_rt(A, NULL); viewport(TW, TH); draw_idx(3, IB); set_rt(H, NULL); viewport(TW / 2, TH / 2); draw_idx(3, IB); { int32_t b = 1; cmd(OP_BARRIER, &b, 4); }
        program(rd[s]); tex_handle(1, 0, 1, 1); tex_handle(1, 1, 2, 1); set_rt(B, NULL); viewport(TW, TH); clear(1, 1, 1); draw_idx(3, IB); submit(cmd_end()); mtl_finish(); if (!k) continue;
        nr_img *x = nr_img_for(B), *a = nr_img_for(A); const uint8_t *p = raw(x); size_t n = (size_t)x->w * x->h, off = 0, sz = 0, half = 0, un = 0; for (size_t i = 0; i < n; i++) { off += p[4 * i] != 0; sz += p[4 * i + 1] != 0; half += p[4 * i + 2] != 0; un += p[4 * i] == 255 && p[4 * i + 1] == 255; }
        double po = 100.0 * (double)off / (double)n, ph = 100.0 * (double)half / (double)n, ps = 100.0 * (double)sz / (double)n;
        printf("     %ux%u drawn at %ux%u, its pixel found %s: %.2f %% read another one, %.1f %% were told a wrong size; the half-size picture: %.2f %% off (%.2f %% the plain way)\n", x->lw, x->lh, x->w, x->h, how[s], po, ps, ph, plain(x->w, x->h, (float)x->w / (float)x->lw));
        ok(!un && a->w == x->w && a->h == x->h && a->scaled == x->scaled && x->scaled == !full, "drawn, both pictures as large");
        if (exact) { ok(s ? po <= old + 0.1 : off == 0, s ? "its own pixel, or no worse than the old reads" : "every pixel reads itself"); ok(!sz, "the size is the game's"); } else if (getenv("T_SEE")) ok(po > 10, "the old reads: the neighbour, and this test sees it");
        if (!s) ok(ph <= plain(x->w, x->h, (float)x->w / (float)x->lw) + 0.5, "a picture of another size: no worse than the plain way"); }
    printf("%d of %d\n", cnt - bad, cnt); fflush(stdout); _exit(bad != 0);
}
