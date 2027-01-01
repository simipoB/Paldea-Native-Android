// Missing pipelines made off the drawing thread (nr_shader.c async_push, async_main), run for real but for the driver's compiler, which here takes 20 ms: a burst of 24 of them, as a new area asks for.
//   - two are made at once on a phone with the memory for it (no cap on its pipelines), one with a cap (DM_VK_PIPE_KEEP), as many as DM_NR_ASYNC_THREADS says;
//   - each is made once, its draws left out until it is there, and each draw then gets its own;
//   - the start's log line says how many workers.   ./t <how many at once are right>   (t_async_pso.sh)
#include "../native/nr_shader.c"
#include <stdatomic.h>
static int fails;
#define CHECK(c, ...) do { int ok_ = (c); printf("%s: ", ok_ ? "ok" : "FAIL"); printf(__VA_ARGS__); puts(""); fflush(stdout); fails += !ok_; } while (0)
enum { NK = 24, MS = 20 };
static _Atomic int in, most, times[NK];
static VKAPI_ATTR VkResult VKAPI_CALL compiler(VkDevice d, VkPipelineCache c, uint32_t n, const VkGraphicsPipelineCreateInfo *ci, const VkAllocationCallbacks *a, VkPipeline *p) {
    (void)d; (void)c; (void)n; (void)a; int now = ++in, m = most; while (now > m && !atomic_compare_exchange_weak(&most, &m, now)) ;
    uint32_t id = ci->pVertexInputState->pVertexBindingDescriptions[0].stride / 4 - 1; if (id < NK) times[id]++;
    usleep(MS * 1000); *p = (VkPipeline)(uintptr_t)(0x1000 + id); in--; return VK_SUCCESS; }
static VKAPI_ATTR void VKAPI_CALL gone(VkDevice d, VkPipeline p, const VkAllocationCallbacks *a) { (void)d; (void)p; (void)a; }
int main(int argc, char **argv) {
    int want = argc > 1 ? atoi(argv[1]) : 2; setenv("DM_NR_ASYNC_PSO", "1", 1); setenv("DM_NR_PLIST", "0", 1); nr_init(); if (!N.dev) return 2;
    nrv.vkCreateGraphicsPipelines = compiler; nrv.vkDestroyPipeline = gone; pthread_once(&g_pc_once, pcache_open);
    static nr_shader vs; static nr_prog pr; vs.vkstage = VK_SHADER_STAGE_VERTEX_BIT; snprintf(vs.hex, sizeof vs.hex, "00000000000000aa"); vs.mod = (VkShaderModule)(uintptr_t)1; pr.sh[0] = &vs; static uint32_t word; vs.code = &word; vs.nw = 1;   // (code in memory, as every shader has when a pipeline is made of it)
    static nr_pkey k[NK]; for (int i = 0; i < NK; i++) { k[i].prog = &pr; k[i].topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; k[i].samples = 1; k[i].stride[0] = 4 * (uint32_t)(i + 1); k[i].attr[0].used = 1; k[i].attr[0].bind = 0; k[i].attr[0].fmt = VK_FORMAT_R32_SFLOAT; }
    nr_pkey first = k[0]; first.stride[0] = 4 * (NK + 1); pso_make(&first); most = 0;   // (what a build reads from the environment once is read, as by a start's pre-build: the thread sanitizer would list each of those)
    uint64_t t0 = pso_clock(); int early = 0, left = NK, frames = 0; for (int i = 0; i < NK; i++) early += nr_pso_find(&k[i]) != VK_NULL_HANDLE;
    double push = (double)(pso_clock() - t0) / 1e6;
    while (left && pso_clock() - t0 < 20000000000ull) { usleep(4000); frames++; left = 0; for (int i = 0; i < NK; i++) left += nr_pso_find(&k[i]) == VK_NULL_HANDLE; }
    double all = (double)(pso_clock() - t0) / 1e6; int own = 0, once = 0; for (int i = 0; i < NK; i++) { own += nr_pso_find(&k[i]) == (VkPipeline)(uintptr_t)(0x1000 + i); once += times[i] == 1; }
    CHECK(!early && push < MS, "%d missing pipelines asked for in %.1f ms: the drawing thread waits for none", NK, push);
    CHECK(!left && own == NK && once == NK, "every one there after %.0f ms (%d frames), each draw's its own (%d), each made once (%d)", all, frames, own, once);
    CHECK(most == want, "at most %d made at once (%d is right here)", (int)most, want);
#ifndef __SANITIZE_THREAD__   // (which slows everything around the 20 ms)
    CHECK(all < 1.6 * NK * MS / want, "a burst of %d takes %.0f ms, %.0f one after the other", NK, all, (double)NK * MS);
#endif
    printf("SUMMARY: %s\n", fails ? "FAILED" : "all right"); fflush(stdout); _exit(fails != 0);
}
