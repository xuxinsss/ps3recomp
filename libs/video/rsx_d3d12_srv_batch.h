/* CPU descriptor sources live until CopyDescriptors returns. Only callers
 * with a resource pinned for this render batch may request stable reuse.
 * A new render batch invalidates pointer identities, including address reuse.
 * Same-draw hash collisions use distinct per-unit scratch slots so staging a
 * later unit cannot overwrite a source already selected by an earlier unit. */
#ifndef RSX_D3D12_SRV_BATCH_H
#define RSX_D3D12_SRV_BATCH_H
#include <stdint.h>
#include <string.h>
enum { RSX_SRV_BATCH_UNITS = 16, RSX_SRV_BATCH_BUCKETS = 1024,
       RSX_SRV_BATCH_SOURCES = RSX_SRV_BATCH_UNITS + RSX_SRV_BATCH_BUCKETS };
typedef struct {
    uintptr_t resource;
    uint32_t format, mapping, cube;
} rsx_srv_batch_view;
typedef struct {
    uint32_t generation, draw;
    rsx_srv_batch_view view;
} rsx_srv_batch_entry;
typedef struct {
    uint32_t generation;
    rsx_srv_batch_entry entries[RSX_SRV_BATCH_BUCKETS];
} rsx_srv_batch_cache;
static inline void rsx_srv_batch_begin(rsx_srv_batch_cache* c)
{
    if (++c->generation == 0) {
        memset(c->entries, 0, sizeof(c->entries));
        c->generation = 1;
    }
}
static inline unsigned rsx_srv_batch_bucket(rsx_srv_batch_view v)
{
    uint64_t k=((uint64_t)v.resource>>4)^((uint64_t)v.resource>>20)^
               ((uint64_t)v.format<<16)^((uint64_t)v.mapping<<1)^v.cube;
    return (unsigned)(k^(k>>17))&(RSX_SRV_BATCH_BUCKETS-1);
}
static inline int rsx_srv_batch_equal(rsx_srv_batch_view a,rsx_srv_batch_view b)
{
    return a.resource==b.resource && a.format==b.format && a.mapping==b.mapping && a.cube==b.cube;
}
static inline unsigned rsx_srv_batch_select(rsx_srv_batch_cache* c,rsx_srv_batch_view v,
                                           unsigned unit,uint32_t draw,int stable,int* create)
{
    *create=1;
    if (!stable)return unit;
    const unsigned bucket=rsx_srv_batch_bucket(v);
    rsx_srv_batch_entry* e=&c->entries[bucket];
    const int current=e->generation==c->generation;
    if (current && rsx_srv_batch_equal(e->view,v)) {
        e->draw=draw;*create=0;
        return RSX_SRV_BATCH_UNITS+bucket;
    }
    if (current && e->draw==draw)return unit;
    e->generation=c->generation;e->draw=draw;e->view=v;
    return RSX_SRV_BATCH_UNITS+bucket;
}
#endif
