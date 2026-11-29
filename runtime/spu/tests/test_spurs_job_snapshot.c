/* Real job staging/snapshot code; instruction execution and MFC/coherency
 * cleanup are hooks here. Concurrency checks exercise real host locks. */
#include "spurs_job.c"
#include <assert.h>

static uint8_t guest[1 << 20];
uint8_t* vm_base = guest;
static volatile LONG failures, borrowed_runs, fallback_runs, reads;
static SPURS_JOB_TLS unsigned pattern = 0x31;
static SPURS_JOB_TLS int nesting;
static SPURS_JOB_TLS int check_previous;
static uint64_t repeat(unsigned byte, unsigned size)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < size && i < 8; ++i) value = (value << 8) | byte;
    return value;
}
#define CHECK(x) do { if (!(x)) { InterlockedIncrement(&failures); \
    fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); exit(1); } } while (0)

void spu_mfc_release(spu_context* ctx)
{
    if (ctx == &s_snapshot_contexts[0] || ctx == &s_snapshot_contexts[1])
        CHECK(InterlockedCompareExchange(&s_snapshot_lease, 1, 1) == 1);
}
void spu_coh_unregister(spu_context* ctx) { spu_mfc_release(ctx); }
int spu_run_with_halt(void (*entry)(spu_context*), spu_context* ctx) { entry(ctx); return 0; }

static void entry(spu_context* ctx);
static void run_job(uint32_t handle, uint32_t owner)
{
    uint32_t prior = spurs_job_ls_scope_enter(handle);
    CHECK(spu_run_spurs_job_owned(entry, 3, 0x10000, 256, owner) == 0);
    spurs_job_ls_scope_leave(prior);
}
static void entry(spu_context* ctx)
{
    CHECK(ctx->ls == ctx->ls_store);
    CHECK(ctx->ls[0x20000] == 0); /* every borrowed context is still zeroed */
    CHECK(ctx->spurs_ea == (pattern << 8));
    if (ctx == &s_snapshot_contexts[0] || ctx == &s_snapshot_contexts[1])
        InterlockedIncrement(&borrowed_runs);
    else InterlockedIncrement(&fallback_runs);
    if (check_previous) {
        uint64_t value;
        CHECK(spurs_job_read_ls(0x11, 0x20000, 8, &value));
        CHECK(value == repeat(0x31, 8)); /* spare initialization cannot alter last LS */
    }
    memset(ctx->ls, pattern, SPU_LS_SIZE);
    if (nesting == 1) {
        nesting = 2; pattern = 0x62;
        run_job(0x22, pattern << 8);
        uint64_t value;
        CHECK(spurs_job_read_ls(0x22, 0x20000, 8, &value));
        CHECK(value == repeat(0x62, 8));
        pattern = 0x31; nesting = 0;
    }
    ctx->ch_out_mbox.count = 1; ctx->ch_out_mbox.value = pattern;
}
static DWORD WINAPI writer(void* arg)
{
    unsigned which = (unsigned)(uintptr_t)arg;
    pattern = which ? 0x62 : 0x31;
    for (unsigned i = 0; i < 2000; ++i) {
        run_job(which ? 0x22 : 0x11, pattern << 8);
        CHECK(g_spurs_job_mbox == pattern);
    }
    return 0;
}
static DWORD WINAPI reader(void* arg)
{
    (void)arg;
    for (unsigned i = 0; i < 400000; ++i) {
        uint64_t value; unsigned handle = (i & 1) ? 0x11 : 0x22;
        if (spurs_job_read_ls(handle, (i * 131u) % (SPU_LS_SIZE - 8), 8, &value)) {
            CHECK(value == repeat(handle == 0x11 ? 0x31 : 0x62, 8));
            InterlockedIncrement(&reads);
        }
    }
    return 0;
}
int main(int argc, char** argv)
{
    (void)argc;(void)argv;
    /* A 1024-byte binary, default stack, no inputs. All guest bytes immutable
     * throughout concurrent execution; each job has private host context. */
    guest[0x10004 + 1] = 2; /* binary EA = 0x20000 */
    guest[0x10008 + 1] = 64; /* sizeBinary = 64 quadwords */
    pattern = 0x31;
    run_job(0x11, pattern << 8);
    CHECK(g_spurs_job_mbox == pattern);
    uint64_t value;
    unsigned long offsets = 0;
    for (unsigned size = 0; size <= 8; ++size)
        for (unsigned off = 0; off <= SPU_LS_SIZE - size; ++off) {
            CHECK(spurs_job_read_ls(0x11, off, size, &value));
            CHECK(value == repeat(0x31, size)); ++offsets;
        }
    CHECK(!spurs_job_read_ls(0x11, UINT32_MAX, 8, &value));
    CHECK(!spurs_job_read_ls(0x11, SPU_LS_SIZE, 1, &value));
    CHECK(!spurs_job_read_ls(0x22, 0, 8, &value));
    CHECK(!spurs_job_read_ls(0x11, 0, 8, NULL));
    if (spurs_snapshot_enabled()) {
        check_previous = 1; run_job(0x11, pattern << 8); check_previous = 0;
        nesting = 1; run_job(0x11, pattern << 8);
        CHECK(s_job_ls_scope == 0);
        CHECK(spurs_job_read_ls(0x11, 0x20000, 8, &value));
        CHECK(value == repeat(0x31, 8));
        CHECK(fallback_runs > 0 && borrowed_runs > 0);
        /* Fill first-N diagnostics before starting concurrent workers. */
        run_job(0x11, pattern << 8);
        HANDLE threads[4];
        threads[0] = CreateThread(NULL,0,writer,(void*)0,0,NULL);
        threads[1] = CreateThread(NULL,0,writer,(void*)1,0,NULL);
        threads[2] = CreateThread(NULL,0,reader,NULL,0,NULL);
        threads[3] = CreateThread(NULL,0,reader,NULL,0,NULL);
        for (unsigned i=0;i<4;++i) {
            CHECK(threads[i] != NULL); WaitForSingleObject(threads[i],INFINITE); CloseHandle(threads[i]);
        }
        CHECK(reads > 0 && s_snapshot_lease == 0);
    }
    printf("snapshot: offsets=%lu borrowed=%ld fallback=%ld successful_concurrent_reads=%ld failures=%ld\n",
           offsets,(long)borrowed_runs,(long)fallback_runs,(long)reads,(long)failures);
    return failures ? 1 : 0;
}
