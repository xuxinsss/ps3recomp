/* Render-thread-local hash memoization. Every instruction byte is compared on
 * every hit. Inline constant values are still read by the normal draw path.
 * The caller keeps the existing live program-size scan and memory lifetime
 * contract. Long programs take the unmodified hash path. */
#ifndef RSX_FP_HASH_CACHE_H
#define RSX_FP_HASH_CACHE_H
#include "rsx_fp_decompiler.h"
#include <stdint.h>
#include <string.h>
#define RSX_FP_HASH_SLOTS 32u
#define RSX_FP_HASH_BYTES 4096u
typedef struct rsx_fp_hash_entry {
    const u8* address;
    u32 size, hash, count;
    u16 instructions[RSX_FP_HASH_BYTES / 16];
    u8 bytes[RSX_FP_HASH_BYTES];
} rsx_fp_hash_entry;
typedef struct rsx_fp_hash_cache {
    rsx_fp_hash_entry entries[RSX_FP_HASH_SLOTS];
} rsx_fp_hash_cache;

static u32 rsx_fp_hash_cached(rsx_fp_hash_cache* cache, const u8* code,
                              u32 size, int* hit)
{
    *hit = 0;
    if (!code || size > RSX_FP_HASH_BYTES || !size)
        return rsx_fp_code_hash(code, size);
    uintptr_t key = (uintptr_t)code;
    key ^= key >> 12; key ^= key >> 20;
    rsx_fp_hash_entry* entry = &cache->entries[(key >> 4) & (RSX_FP_HASH_SLOTS - 1)];
    if (entry->address == code && entry->size == size) {
        u32 i;
        for (i = 0; i < entry->count; ++i) {
            const u32 offset = entry->instructions[i];
            if (memcmp(code + offset, entry->bytes + offset, 16)) break;
        }
        if (i == entry->count) { *hit = 1; return entry->hash; }
    }
    /* Hash and decode the SAME snapshot. Never hash live memory and then copy
     * newer bytes under that old hash. No pointer into guest memory is kept as
     * a readable snapshot; address is only a lookup key. */
    memcpy(entry->bytes, code, size);
    entry->address = code; entry->size = size; entry->count = 0;
    entry->hash = rsx_fp_code_hash(entry->bytes, size);
    for (u32 offset = 0; offset + 16 <= size;) {
        const u8* p = entry->bytes + offset;
        const u32 w0 = rsx_fp_read_word(p), w1 = rsx_fp_read_word(p + 4);
        const u32 w2 = rsx_fp_read_word(p + 8), w3 = rsx_fp_read_word(p + 12);
        entry->instructions[entry->count++] = (u16)offset;
        offset += 16;
        /* Same instruction walk as rsx_fp_code_hash, including branch words. */
        if (!(w2 & (1u << 31)) &&
            ((w1 & 3u) == 2 || (w2 & 3u) == 2 || (w3 & 3u) == 2)) offset += 16;
        if (w0 & 1u) break;
    }
    return entry->hash;
}
#endif
