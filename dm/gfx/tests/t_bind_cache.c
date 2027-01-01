// What a draw is given for each texture it binds (native/nr_tex.c nr_tex_view, nr_tex_img and their per-thread cache, DM_NR_VIEW_CACHE), run for real on lavapipe with nr_tex.c itself:
//   - a pool goes, and the images of its textures with it: an ID registered there forgets its image (before 12-31 a bind of it afterwards read freed memory: AddressSanitizer),
//   - the view, the sampler and the image are the ones worked out here from the texture itself, asked twice in a row (the second time from the cache), after everything that can change
//     them: the ID registered again (another texture, another view), its sampler registered again, another scale of the 3D targets, a half texture made whole, the CPU writing its memory,
//   - a long random run of all that ("random"; t_bind_cache.sh runs it with DM_NR_VIEW_CACHE=check too: each hit worked out again the long way),
//   - one thread binds while another registers the same IDs again ("threads"): never the old one once the registration has returned (ThreadSanitizer),
//   - "speed": ns for a texture of a draw.          bash t_bind_cache.sh
#ifndef NR_TEX
#define NR_TEX "../native/nr_tex.c"
#endif
#include <pthread.h>
static __thread uint64_t t_locks; static int lock_counted(pthread_mutex_t *m) { t_locks++; return (pthread_mutex_lock)(m); }   // (the locks this thread took in nr_tex.c)
#define pthread_mutex_lock(m) lock_counted(m)
#include NR_TEX
#include <sys/mman.h>
static int fails;
#define CHECK(c, ...) do { int ok_ = (c); printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); puts(""); fflush(stdout); fails += !ok_; } while (0)
enum { MB = 1 << 20 };
static const spv_res R2 = { .kind = SPV_RES_TEX, .dim = SPV_DIM_2D, .count = 1 };
static uint8_t *pages(size_t n) { return mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); }
static tex_t tex(uint8_t *p, int fmt, int w, int h, int levels, int fl) { static uint64_t serial = 1000; tex_t t; memset(&t, 0, sizeof t); t.d.target = NVN_TEXTURE_TARGET_2D; t.d.format = fmt; t.d.width = w; t.d.height = h; t.d.depth = 1;
    t.d.levels = levels; t.d.flags = fl; if (fl & NVN_TEXTURE_FLAGS_LINEAR) t.d.stride = w * 4; nvn_tex_layout(&t.d, &t.L); t.mem = p; t.serial = ++serial; if (levels > 1) { t.has_layout = 1; t.layout[0] = 3; } return t; }
static samp_par samp(int min, int wrap) { samp_par s; memset(&s, 0, sizeof s); s.minf = (uint8_t)min; s.magf = 1; s.ws = s.wt = s.wr = (uint8_t)wrap; s.lod_max = 1000; s.aniso = 1; return s; }
static void frames(int n) { for (int i = 0; i < n; i++) { nr_sub_begin(); nr_sub_commit(); nr_res_frame(); usleep(500); } }
// What a bind of tid / sid gives now, against the image, the view and the sampler of that texture worked out here
static const char *g_why = "";
static int right(int tid, int sid, const tex_t *t, const view_t *v) {
    VkSampler s; VkImageView got = nr_tex_view(tid, &R2, 0, &s, sid); nr_img *x = nr_img_for(t); if (!x) { g_why = "no image"; return 0; }
    uint8_t fs[4], sw[4]; VkFormat f = nr_vkfmt(v && v->set_format ? v->format : t->d.format, fs); uint32_t lv = v && v->set_levels ? v->base_level : 0, nl = v && v->set_levels ? v->nlevels : 0;
    if (x->drop) { uint32_t d = x->drop; if (lv >= d) lv -= d; else { if (nl) nl = nl > d - lv ? nl - (d - lv) : 1; lv = 0; } }
    for (int i = 0; i < 4; i++) sw[i] = fs[v && v->set_swizzle ? v->swz[i] - 2 : i];
    if (lv >= x->levels) { g_why = "a level it has not"; return got == VK_NULL_HANDLE; }
    g_why = nr_tex_img(tid) != x ? "another image" : got != nr_view_get(x, VK_IMAGE_VIEW_TYPE_2D, f, lv, nl, 0, 1, sw, 0) ? "another view" : s != nr_samp(sid, 0) ? "another sampler" : !x->uploaded && (t->has_layout || t->d.flags & NVN_TEXTURE_FLAGS_LINEAR) ? "not uploaded" : "";
    return got && !*g_why; }
static uint64_t g_nolock, g_asked;   // (asked again: how often without a lock)
static int right3(int tid, int sid, const tex_t *t, const view_t *v) { if (!right(tid, sid, t, v) || !right(tid, sid, t, v)) return 0; uint64_t l = t_locks; VkSampler s; nr_tex_img(tid); nr_tex_view(tid, &R2, 0, &s, sid); g_asked++; g_nolock += t_locks == l; return right(tid, sid, t, v); }
#define RIGHT(tid, sid, t, v, ...) do { nr_sub_begin(); int r_ = right3(tid, sid, t, v); nr_sub_commit(); CHECK(r_, __VA_ARGS__); if (!r_) printf("       (%s)\n", g_why); } while (0)
static uint64_t bad(void) {
#ifdef CACHE
    return atomic_load(&g_vc_bad);
#else
    return 0;
#endif
}
static uint64_t hits(void) {
#ifdef CACHE
    return atomic_load(&g_vc_hits);
#else
    return 0;
#endif
}
static uint32_t rnd(void) { static uint32_t s = 12345; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

static void known(void) {
    uint8_t *p = pages(64 * MB), *q = pages(8 * MB); nr_pool_add(p, 64 * MB); nr_pool_add(q, 8 * MB); nvn_dirty_add_range(p, 64 * MB);
    samp_par s0 = samp(5, 1), s1 = samp(0, 4); nr_reg_samp(1, &s0); nr_reg_samp(2, &s1);
    tex_t a = tex(p, NVN_FORMAT_RGBA8, 64, 64, 3, 0), b = tex(p + MB, NVN_FORMAT_RGBA8, 128, 64, 3, 0); nr_reg_tex(5, &a, NULL); RIGHT(5, 1, &a, NULL, "a texture"); RIGHT(5, 2, &a, NULL, "with another sampler");
    nr_reg_tex(5, &b, NULL); RIGHT(5, 1, &b, NULL, "the ID registered again with another texture");
    view_t v; memset(&v, 0, sizeof v); v.set_levels = 1; v.base_level = 1; v.nlevels = 1; nr_reg_tex(5, &b, &v); RIGHT(5, 1, &b, &v, "again with one of its levels");
    v.set_swizzle = 1; v.swz[0] = 4; v.swz[1] = 3; v.swz[2] = 2; v.swz[3] = 5; nr_reg_tex(5, &b, &v); RIGHT(5, 1, &b, &v, "again with its channels swapped");
    nr_reg_samp(1, &s1); RIGHT(5, 1, &b, &v, "its sampler registered again"); nr_reg_samp(1, &s0);
    // a 3D target at another scale: its image is made again, its views gone, the samplers' mip bias another
    tex_t t = tex(p + 4 * MB, NVN_FORMAT_RGBA8, 1280, 720, 1, NVN_TEXTURE_FLAGS_COMPRESSIBLE); nr_reg_tex(6, &t, NULL); RIGHT(6, 1, &t, NULL, "a 3D target"); nr_img *x = nr_img_for(&t); uint32_t w = x->w;
    nr_res_host(0.7f); nr_res_auto(0); frames(30); CHECK(x == nr_img_for(&t) && x->w < w, "the 3D's scale: %u to %u pixels wide", w, x->w); RIGHT(6, 1, &t, NULL, "the target at that scale"); RIGHT(5, 1, &b, &v, "a texture with that scale's sampler");
    nr_res_host(1); frames(30); CHECK(x->w == w, "back to %u", x->w); RIGHT(6, 1, &t, NULL, "the target again"); RIGHT(5, 1, &b, &v, "the texture again");
    // a texture loaded from its second level (DM_NR_TEX_LOD), then made whole by a copy
    tex_t h = tex(p + 16 * MB, NVN_FORMAT_RGBA_DXT1, 1024, 1024, 4, 0); h.layout[0] = 4; nr_reg_tex(7, &h, NULL); RIGHT(7, 1, &h, NULL, "a half texture"); nr_img *hx = nr_img_for(&h); CHECK(hx->drop == 1 && hx->w == 512, "is half (%u)", hx->w);
    nr_sub_begin(); nr_img_undrop(hx); nr_sub_commit(); CHECK(!hx->drop && hx->w == 1024, "made whole by a copy"); RIGHT(7, 1, &h, NULL, "the whole one, uploaded again");
    // the CPU writes a texture (the font's atlas, glyph by glyph): uploaded again at its next bind, and only then
    tex_t c = tex(p + 32 * MB, NVN_FORMAT_RGBA8, 256, 256, 1, NVN_TEXTURE_FLAGS_LINEAR); nr_reg_tex(8, &c, NULL); RIGHT(8, 1, &c, NULL, "a texture the CPU fills"); nr_img *cx = nr_img_for(&c); uint32_t n0 = cx->nup;
    CHECK(n0 == 1 && cx->span, "uploaded once, its pages watched"); c.mem[70000] = 7; RIGHT(8, 1, &c, NULL, "after the CPU wrote it"); CHECK(cx->nup == n0 + 1, "uploaded again, once (%u)", cx->nup);
    p[40 * MB] = 1; RIGHT(8, 1, &c, NULL, "after a write elsewhere"); CHECK(cx->nup == n0 + 1, "not uploaded again (%u)", cx->nup); nr_tex_cpu_written(&c); RIGHT(8, 1, &c, NULL, "told of a write"); CHECK(cx->nup == n0 + 2, "uploaded again (%u)", cx->nup);
    // a pool goes: its texture's image is freed, the ID that was registered there may not hold it any more. The ID is bound again (a list of the game's kept from before; the hazard checks ask for every bound ID)
    tex_t g = tex(q, NVN_FORMAT_RGBA8, 64, 64, 1, NVN_TEXTURE_FLAGS_LINEAR), k = tex(q + MB, NVN_FORMAT_RGBA8, 64, 64, 1, NVN_TEXTURE_FLAGS_LINEAR); nr_reg_tex(9, &g, NULL); nr_reg_tex(10, &k, NULL); RIGHT(9, 1, &g, NULL, "a texture in another pool"); RIGHT(10, 1, &k, NULL, "a second one there");
    nr_pool_del(q); CHECK(!g_treg[9].x && !g_treg[10].x, "the pool gone: the IDs registered there forgot their images (before: freed memory)"); CHECK(g_treg[5].x && g_treg[7].x, "the others kept theirs");
    if (fails) return;   // (what follows reads that memory)
    nr_pool_add(q, 8 * MB); RIGHT(9, 1, &g, NULL, "a pool there again: the ID has an image of its own"); nr_reg_tex(10, &a, NULL); RIGHT(10, 1, &a, NULL, "the other ID given a texture elsewhere"); nr_reg_tex(5, NULL, NULL);
    VkSampler s; CHECK(!nr_tex_view(5, &R2, 0, &s, 1) && !nr_tex_img(5), "an ID taken back binds nothing"); CHECK(!nr_tex_view(0, &R2, 0, &s, 1) && !nr_tex_img(0) && !nr_tex_img(-3) && !nr_tex_img(1 << 20) && !nr_tex_img((1 << 20) + 1) && !nr_tex_img(1 << 30), "IDs that are none");
    nr_reg_tex(1 << 20, &a, NULL); RIGHT(1 << 20, 1, &a, NULL, "the last ID there can be"); samp_par s2 = samp(3, 1); nr_reg_samp(1 << 12, &s2); RIGHT(1 << 20, 1 << 12, &a, NULL, "the last sampler there can be");
#ifdef CACHE
    { const char *e = getenv("DM_NR_VIEW_CACHE"); int off = e && !strcmp(e, "0"); CHECK(off ? !g_nolock : g_nolock + 5 >= g_asked, "%llu of %llu asked again without a lock (a 3D target nothing drew into is asked the long way)", (unsigned long long)g_nolock, (unsigned long long)g_asked); }
#endif
}
// The same things at random: 200 IDs over 60 textures in 4 pools, 20 samplers
static void random_run(int n) {
    enum { NT = 60, NID = 200, NS = 20, NP = 4 }; static tex_t T[NT]; static int pool_of[NT]; uint8_t *P[NP]; static int id_t[NID]; static view_t id_v[NID]; static int id_hv[NID]; int wrong = 0, made = 0; uint64_t binds = 0, whys = 0;
    for (int i = 0; i < NP; i++) { P[i] = pages(32 * MB); nr_pool_add(P[i], 32 * MB); nvn_dirty_add_range(P[i], 32 * MB); }
    for (int i = 0; i < NT; i++) { int p = pool_of[i] = i % NP; uint8_t *m = P[p] + (size_t)(i / NP) * 2 * MB; int k = i % 5;
        T[i] = k == 0 ? tex(m, NVN_FORMAT_RGBA8, 640, 360, 1, NVN_TEXTURE_FLAGS_COMPRESSIBLE) : k == 1 ? tex(m, NVN_FORMAT_RGBA8, 256, 128, 1, NVN_TEXTURE_FLAGS_LINEAR) : k == 2 ? tex(m, NVN_FORMAT_RGBA_DXT1, 512, 512, 3, 0) : tex(m, NVN_FORMAT_RGBA8, 64 << i % 3, 64, 3, 0); }
    for (int i = 0; i < NID; i++) id_t[i] = -1;
    for (int i = 0; i < NS; i++) { samp_par s = samp(i % 6, i % 7); nr_reg_samp(100 + i, &s); }
    nr_sub_begin();
    for (int i = 0; i < n && wrong < 5; i++) { int id = (int)(rnd() % NID), r = (int)(rnd() % 1000);
        if (id_t[id] < 0 || r < 30) { int t = (int)(rnd() % NT); view_t v; memset(&v, 0, sizeof v); int hv = T[t].d.levels > 1 && rnd() % 2; if (hv) { v.set_levels = 1; v.base_level = (uint8_t)(rnd() % 3); v.nlevels = 1; }
            nr_reg_tex(1000 + id, &T[t], hv ? &v : NULL); id_t[id] = t; id_v[id] = v; id_hv[id] = hv; made++; }
        else if (r < 34) { samp_par s = samp((int)(rnd() % 6), (int)(rnd() % 7)); nr_reg_samp(100 + (int)(rnd() % NS), &s); }
        else if (r < 37) { nr_sub_commit(); frames(1); nr_sub_begin(); }
        else if (r < 38) { nr_sub_commit(); nr_res_host(0.6f + 0.1f * (float)(rnd() % 5)); frames(3); nr_sub_begin(); }
        else if (r < 39) { nr_sub_commit(); int p = (int)(rnd() % NP); nr_pool_del(P[p]); nr_pool_add(P[p], 32 * MB); nr_sub_begin(); }
        else if (r < 44) { int t = (int)(rnd() % NT); T[t].mem[rnd() % 4096] = (uint8_t)r; }
        else if (r < 45) { nr_img *x = nr_img_for(&T[rnd() % NT]); if (x && x->drop) nr_img_undrop(x); }
        for (int k = 0; k < 4 && id_t[id] >= 0; k++) { int t = id_t[id]; binds++; if (!right(1000 + id, 100 + (int)(rnd() % NS), &T[t], id_hv[id] ? &id_v[id] : NULL)) { wrong++; printf("     step %d, ID %d, texture %d: %s\n", i, id, t, g_why); } if (rnd() % 3) id = (int)(rnd() % NID); }
        if (bad() && !whys++) printf("     the first hit that differs: step %d\n", i); }
    nr_sub_commit(); CHECK(!wrong && !bad(), "%d random steps (%d registrations): %llu binds right, %llu hits compared with the long way, %llu differ", n, made, (unsigned long long)binds, (unsigned long long)hits(), (unsigned long long)bad());
}
// One thread draws, two register the same IDs again and again (loads do, beside the drawing thread): 2 textures an ID. Asked while no registration was under way, the answer is the last one's
enum { TI = 64 }; static tex_t g_ab[TI][2]; static samp_par g_sp[2]; static _Atomic uint32_t g_ver[TI], g_sver[TI]; static _Atomic int g_stop;
static void *reg_main(void *u) { uint32_t w = (uint32_t)(intptr_t)u, r = 77 + w; while (!atomic_load(&g_stop)) { r = r * 1103515245u + 12345u; int i = (int)(r >> 16) % TI; if ((uint32_t)(i & 1) != w) i ^= 1; uint32_t v = atomic_load(&g_ver[i]), s = atomic_load(&g_sver[i]);
        if (r & 1 << 9) { atomic_store(&g_ver[i], v + 1); nr_reg_tex(2000 + i, &g_ab[i][v / 2 + 1 & 1], NULL); atomic_store(&g_ver[i], v + 2); }
        else { atomic_store(&g_sver[i], s + 1); nr_reg_samp(200 + i, &g_sp[s / 2 + 1 & 1]); atomic_store(&g_sver[i], s + 2); } if (!(r >> 20 & 15)) usleep(1); } return NULL; }
static void threads(double secs) {
    uint8_t *p = pages(64 * MB); nr_pool_add(p, 64 * MB); g_sp[0] = samp(5, 1); g_sp[1] = samp(0, 4); nr_img *X[TI][2]; VkImageView V[TI][2]; uint64_t asked = 0, sure = 0, old_x = 0, old_v = 0, old_s = 0; VkSampler S[TI][2];
    nr_sub_begin(); for (int i = 0; i < TI; i++) for (int k = 1; k >= 0; k--) { g_ab[i][k] = tex(p + (size_t)(i * 2 + k) * 65536, NVN_FORMAT_RGBA8, 64, 64, 1, NVN_TEXTURE_FLAGS_LINEAR); nr_reg_tex(2000 + i, &g_ab[i][k], NULL); nr_reg_samp(200 + i, &g_sp[k]); V[i][k] = nr_tex_view(2000 + i, &R2, 0, &S[i][k], 200 + i); X[i][k] = nr_img_for(&g_ab[i][k]); }
    pthread_t t[2]; for (int i = 0; i < 2; i++) pthread_create(&t[i], NULL, reg_main, (void *)(intptr_t)i);
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); do { for (int j = 0; j < 2000; j++) { int i = (int)(rnd() % TI); uint32_t v0 = atomic_load(&g_ver[i]), s0 = atomic_load(&g_sver[i]); nr_img *x = nr_tex_img(2000 + i); VkSampler s; VkImageView v = nr_tex_view(2000 + i, &R2, 0, &s, 200 + i);
            asked++; if (atomic_load(&g_ver[i]) == v0 && !(v0 & 1)) { sure++; int k = v0 / 2 & 1; old_x += x != X[i][k]; old_v += v != V[i][k]; } if (atomic_load(&g_sver[i]) == s0 && !(s0 & 1)) { int k = s0 / 2 & 1; sreg_t e; pthread_mutex_lock(&g_tmu); e = g_sreg[200 + i]; pthread_mutex_unlock(&g_tmu);
                if (atomic_load(&g_sver[i]) == s0) old_s += e.s != s || memcmp(&e.p, &g_sp[k], sizeof e.p); } }
        clock_gettime(CLOCK_MONOTONIC, &b); } while ((double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9 < secs);
    atomic_store(&g_stop, 1); for (int i = 0; i < 2; i++) pthread_join(t[i], NULL); nr_sub_commit(); unsigned long long regs = 0; for (int i = 0; i < TI; i++) regs += g_ver[i] / 2 + g_sver[i] / 2;
    CHECK(sure > asked / 4 && regs > 1000 && !old_x && !old_v && !old_s, "two threads register (%llu times), one binds: %llu binds, %llu of them between registrations; the image before %llu, the view before %llu, the sampler before %llu", regs, (unsigned long long)asked, (unsigned long long)sure, (unsigned long long)old_x, (unsigned long long)old_v, (unsigned long long)old_s);
}
static void speed(void) {
    uint8_t *p = pages(64 * MB); nr_pool_add(p, 64 * MB); enum { N1 = 400 }; static tex_t t[N1]; samp_par s0 = samp(5, 1); for (int i = 0; i < 8; i++) { s0.lod_bias = (float)i * 0.25f; nr_reg_samp(300 + i, &s0); }
    nr_sub_begin(); for (int i = 0; i < N1; i++) { t[i] = tex(p + (size_t)i * 65536, NVN_FORMAT_RGBA8, 64, 64, 1, NVN_TEXTURE_FLAGS_LINEAR); nr_reg_tex(3000 + i, &t[i], NULL); }
    struct timespec a, b; VkSampler s; uintptr_t sum = 0; double best = 1e9; uint64_t l = 0; for (int r = 0; r < 12; r++) { l = t_locks; clock_gettime(CLOCK_MONOTONIC, &a); for (int k = 0; k < 20; k++) for (int i = 0; i < N1; i++) { nr_img *x = nr_tex_img(3000 + i); sum += (uintptr_t)x + (uintptr_t)nr_tex_view(3000 + i, &R2, 0, &s, 300 + (i & 7)); }
        clock_gettime(CLOCK_MONOTONIC, &b); double ns = ((double)(b.tv_sec - a.tv_sec) * 1e9 + (double)(b.tv_nsec - a.tv_nsec)) / (20 * N1); if (ns < best) best = ns; l = t_locks - l; }
    nr_sub_commit(); printf("     %.0f ns and %.2f locks for a texture of a draw (400 textures in turn; its image and its view)%s\n", best, (double)l / (20 * N1), sum ? "" : "!");
}
int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "known"; setenv("DM_NR_TEX_LOD", "1", 0); setenv("DM_NR_TEX_LOD_MIN", "512", 0); setenv("DM_NR_REUPLOAD", "1", 0);
    nr_init(); if (!N.dev) { puts("no device"); return 2; } nr_tex_setup();
    if (!strcmp(what, "known")) known(); else if (!strcmp(what, "random")) random_run(argc > 2 ? atoi(argv[2]) : 60000); else if (!strcmp(what, "threads")) threads(argc > 2 ? atof(argv[2]) : 2); else speed();
    if (strcmp(what, "speed")) printf("t_bind_cache %s: %s\n", what, fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0);
}
