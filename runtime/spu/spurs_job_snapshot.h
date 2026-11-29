/* Opt-in last-job snapshot storage. No borrowed LS pointer escapes a reader.
 * One execution owner leases the spare context until MFC/coherency cleanup.
 * Concurrent or nested jobs keep stack contexts and publish by copying.
 * Publication waits for readers of the former snapshot before that context
 * can become the spare. Initialization and all guest work remain unchanged. */
#ifndef SPURS_JOB_SNAPSHOT_H
#define SPURS_JOB_SNAPSHOT_H
#include "spu_context.h"
#include "../platform/win32_compat.h"

static SRWLOCK s_snapshot_lock = SRWLOCK_INIT;
static volatile LONG s_snapshot_lease;
static spu_context s_snapshot_contexts[2];
static unsigned s_snapshot_last = 1;
static uint8_t s_snapshot_copy[SPU_LS_SIZE];
static const uint8_t* s_snapshot_ls;
static uint32_t s_snapshot_handle;

static spu_context* spurs_snapshot_borrow(spu_context* fallback)
{
    if (InterlockedCompareExchange(&s_snapshot_lease, 1, 0)) return fallback;
    return &s_snapshot_contexts[s_snapshot_last ^ 1u];
}

static void spurs_snapshot_publish(spu_context* finished, int borrowed, uint32_t handle)
{
    AcquireSRWLockExclusive(&s_snapshot_lock);
    if (borrowed && finished->ls == finished->ls_store) {
        s_snapshot_last = finished == &s_snapshot_contexts[1];
        s_snapshot_ls = finished->ls_store;
    } else {
        memcpy(s_snapshot_copy, finished->ls, SPU_LS_SIZE);
        s_snapshot_ls = s_snapshot_copy;
    }
    s_snapshot_handle = handle;
    ReleaseSRWLockExclusive(&s_snapshot_lock);
}

static int spurs_snapshot_read(uint32_t handle, uint32_t offset, uint32_t size, uint64_t* value)
{
    if (!handle || !value || offset > SPU_LS_SIZE || size > SPU_LS_SIZE - offset) return 0;
    AcquireSRWLockShared(&s_snapshot_lock);
    const int found = s_snapshot_ls && handle == s_snapshot_handle;
    if (found) {
        *value = 0;
        for (uint32_t k = 0; k < size && k < 8; ++k)
            *value = (*value << 8) | s_snapshot_ls[offset + k];
    }
    ReleaseSRWLockShared(&s_snapshot_lock);
    return found;
}

static void spurs_snapshot_release(void)
{
    InterlockedExchange(&s_snapshot_lease, 0);
}
#endif
