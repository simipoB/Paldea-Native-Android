// A copy into a linear texture and the game's memory behind it (nr_exec.c linear_wb), on lavapipe through the whole renderer; t_linear_wb.sh builds and runs it.
//   Scarlet / Violet's ID photo: the screen copied into a linear texture, whose rows the CPU then reads and compresses. Checked: the copied area is in memory, texel
//   for texel, and nothing beside it (the rows' padding, the texels around a part copy, a block-linear destination); the source under a resolution scale; what the
//   CPU puts there afterwards still reaches the GPU. DM_VK_NO_LINEAR_WB=1: memory left alone, the image itself as before; so on Mesa Turnip (T_DRIVER=18: this
//   test's own nr_driver_id says so), unless DM_VK_LINEAR_WB_STAGED=0
#define main static golden_synth_main   // (its frames are not used here, only its helpers)
#include "../golden/golden_synth.c"
#undef main
#include "nr.h"
int g_golden; void golden_sub_begin(int n, const uint64_t *h) { (void)n; (void)h; } void golden_sub_end(void) {} void golden_present(const tex_t *t, const int c[4]) { (void)t; (void)c; }   // (no recorder here)
int nr_driver_id(void) { const char *e = getenv("T_DRIVER"); return e ? atoi(e) : -1; }
static int bad, cnt; static void ok(int c, const char *w) { cnt++; if (!c) bad++; printf("%s %s\n", c ? "ok  " : "FAIL", w); }
static uint32_t px(int x, int y, uint32_t k) { uint32_t h = (uint32_t)(y * 4099 + x + 1) * 2654435761u + k; return h ^ h >> 15; }
static tex_t *lin(int fmt, uint32_t w, uint32_t h, uint32_t stride) { tex_t *t = mk_tex_lin(fmt, w, h, stride); memset(t->mem, 0xA5, t->L.size); return t; }
static void region(const tex_t *s, NVNcopyRegion sr, const tex_t *d, NVNcopyRegion dr, int flags) { p_copy_t2t c; memset(&c, 0, sizeof c); c.src = s; c.dst = d; c.sr = sr; c.dr = dr; c.flags = flags; cmd(OP_COPY_T2T, &c, sizeof c); }
static NVNcopyRegion R(int x, int y, int w, int h) { NVNcopyRegion r = { x, y, 0, w, h, 1 }; return r; }
static void go(void) { submit(cmd_end()); mtl_finish(); g_cmd = g_pool_mem; cmd_begin(); }
// the texture's memory against what it should hold: want (tight rows of w texels) inside the rectangle, 0xA5 everywhere else. written 0: 0xA5 everywhere
static int mem_is(const tex_t *t, uint32_t stride, int rx, int ry, int rw, int rh, const uint32_t *want, int written) {
    int off = 0; for (size_t i = 0; i < (size_t)stride * t->d.height; i++) { int y = (int)(i / stride), x = (int)(i % stride) / 4, in = written && x >= rx && x < rx + rw && y >= ry && y < ry + rh;
        uint8_t w = in ? (uint8_t)(want[(y - ry) * rw + x - rx] >> 8 * (i % 4)) : 0xA5; off += t->mem[i] != w; }
    return off; }
int main(int argc, char **argv) {
    if (argc < 2) return 2; int wb = getenv("DM_VK_NO_LINEAR_WB") == NULL && (nr_driver_id() != 18 || getenv("DM_VK_LINEAR_WB_STAGED")), scaled = getenv("DM_NR_RES_SCALE") != NULL;
    char exe[1024], in[1100]; ssize_t el = readlink("/proc/self/exe", exe, sizeof exe - 1); if (el <= 0) return 2; exe[el] = 0; *strrchr(exe, '/') = 0; snprintf(in, sizeof in, "%s", getenv("SYNTH") ? getenv("SYNTH") : exe);
    setenv("DM_PROGRAM_ID", DM_GAME_ID, 1); if (!shaders_setup(in, argv[1])) return 2;
    g_pool_mem = mmap((void *)(uintptr_t)POOL_ADDR, POOL_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0); g_heap = mmap((void *)(uintptr_t)HEAP_ADDR, 1 << 16, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (g_pool_mem != (void *)(uintptr_t)POOL_ADDR || g_heap != (void *)(uintptr_t)HEAP_ADDR) return 2;
    g_pool = heap_alloc_(sizeof *g_pool); g_pool->magic = MAGIC('P', 'O', 'O', 'L'); g_pool->flags = NVN_MEMORY_POOL_FLAGS_CPU_CACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED; g_pool->mem = g_pool_mem; g_pool->size = POOL_SIZE;
    mtl_set_depth_zero(1); mtl_set_origin_lower_left(0); mtl_pool_add(g_pool_mem, POOL_SIZE); nvn_dirty_add_range(g_pool_mem, POOL_SIZE);
    enum { SW = 90, SH = 60, ST = 384 }; static uint32_t want[SW * SH], back[SW * SH]; const uint64_t SRC = POOL_ADDR + 0x100000, OUT = POOL_ADDR + 0x180000;
    for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++) want[y * SW + x] = px(x, y, 0); memcpy((void *)(uintptr_t)SRC, want, sizeof want);
    tex_t *S = mk_tex(NVN_FORMAT_RGBA8, SW, SH), *L = lin(NVN_FORMAT_RGBA8, SW, SH, ST), *P = lin(NVN_FORMAT_RGBA8, SW, SH, ST), *B = lin(NVN_FORMAT_BGRA8, SW, SH, ST), *H = lin(NVN_FORMAT_RGBA8, SW / 2, SH / 2, 192), *K = mk_tex(NVN_FORMAT_RGBA8, SW, SH), *N2 = mk_tex(NVN_FORMAT_RGBA8, SW, SH);
    memset(K->mem, 0xA5, K->L.size); g_cmd = g_pool_mem; cmd_begin();
    copy_tb(OP_COPY_B2T, S, SRC, SW, SH); region(S, R(0, 0, SW, SH), L, R(0, 0, SW, SH), 0); region(S, R(7, 5, 40, 30), P, R(21, 13, 40, 30), 0); region(S, R(0, 0, SW, SH), B, R(0, 0, SW, SH), 0);
    region(S, R(0, 0, SW, SH), H, R(0, 0, SW / 2, SH / 2), NVN_COPY_FLAGS_LINEAR_FILTER_BIT); region(S, R(0, 0, SW, SH), K, R(0, 0, SW, SH), 0); copy_tb(OP_COPY_T2B, H, OUT, SW / 2, SH / 2); go();
    printf("%s\n", wb ? "copies into a linear texture also go into its memory" : "the image only");
    ok(!mem_is(L, ST, 0, 0, SW, SH, want, wb), wb ? "the whole texture, row by row at its stride, the padding untouched" : "memory left alone");
    static uint32_t part[40 * 30]; for (int y = 0; y < 30; y++) for (int x = 0; x < 40; x++) part[y * 40 + x] = want[(y + 5) * SW + x + 7];
    ok(!mem_is(P, ST, 21, 13, 40, 30, part, wb), wb ? "a part of it: that part alone" : "a part copy: memory left alone");
    ok(!mem_is(B, ST, 0, 0, SW, SH, want, wb), "into the other byte order: the same raw texels");
    memcpy(back, (void *)(uintptr_t)OUT, (size_t)SW / 2 * (SH / 2) * 4); ok(!mem_is(H, 192, 0, 0, SW / 2, SH / 2, back, wb), "a smaller, filtered copy: memory as the image has it");
    { size_t off = 0; for (size_t i = 0; i < K->L.size; i++) off += K->mem[i] != 0xA5; ok(!off, "a block-linear destination: its memory left alone"); }
    {   // the CPU's turn: it reads the rows (above), then puts its own there, and the GPU must take those
        for (int y = 0; y < SH; y++) for (int x = 0; x < SW; x++) { uint32_t v = px(x, y, 77); memcpy(L->mem + y * ST + x * 4, &v, 4); } mtl_tex_cpu_written(L);
        region(L, R(0, 0, SW, SH), N2, R(0, 0, SW, SH), 0); copy_tb(OP_COPY_T2B, N2, OUT, SW, SH); go(); int off = 0; memcpy(back, (void *)(uintptr_t)OUT, sizeof back); for (int i = 0; i < SW * SH; i++) off += back[i] != px(i % SW, i / SW, 77);
        ok(!off, "what the CPU writes there afterwards reaches the GPU"); }
    if (scaled) {   // the screen drawn under 100 %: what lands in the linear texture (full size) is what lands in its memory
        tex_t *W = mk_tex(NVN_FORMAT_RGBA8, WW, WH), *D = mk_tex(NVN_FORMAT_DEPTH32F, WW, WH), *Q = lin(NVN_FORMAT_RGBA8, WW, WH, WW * 4); static uint32_t img[WW * WH]; prog_t *flat = mk_prog(0, 1); const uint64_t VB = POOL_ADDR + 0x140000, IB = VB + 0x1000;
        float tri[] = { 0, -0.8f, 0, 1, 0.2f, 0.1f,  0.8f, 0.8f, 0, 0.1f, 1, 0.2f,  -0.8f, 0.8f, 0, 0.2f, 0.3f, 1 }; memcpy((void *)(uintptr_t)VB, tri, sizeof tri); uint16_t qi[] = { 0, 1, 2 }; memcpy((void *)(uintptr_t)IB, qi, sizeof qi); static const int f[2] = { NVN_FORMAT_RGB32F, NVN_FORMAT_RGB32F }, o[2] = { 0, 12 };
        for (int k = 0; k < 3; k++) { set_rt(W, D); viewport(WW, WH); clear(0.25f, 0.5f, 0.75f); p_clear_ds c = { 1, 1, 0, 0 }; cmd(OP_CLEAR_DS, &c, sizeof c); depth_state(1); blend0(0, 1, 1); program(flat); vlayout(2, f, o, 24); vbuf(VB, sizeof tri); draw_idx(3, IB);
            region(W, R(0, 0, WW, WH), Q, R(0, 0, WW, WH), NVN_COPY_FLAGS_LINEAR_FILTER_BIT); copy_tb(OP_COPY_T2B, Q, OUT, WW, WH); go(); }
        nr_img *x = nr_img_for(W), *q = nr_img_for(Q); memcpy(img, (void *)(uintptr_t)OUT, sizeof img); int lit = 0; for (int i = 0; i < WW * WH; i++) lit += img[i] != img[0];
        printf("     the screen %ux%u drawn at %ux%u, the linear texture at %ux%u, %d texels of the triangle\n", x->lw, x->lh, x->w, x->h, q->w, q->h, lit);
        ok(x->scaled && !q->scaled && lit > 5000, "the source is scaled, the linear texture is not"); ok(!mem_is(Q, WW * 4, 0, 0, WW, WH, img, wb), "a scaled screen copied into it: memory as the image has it"); }
    printf("%d of %d\n", cnt - bad, cnt); fflush(stdout); _exit(bad != 0);
}
