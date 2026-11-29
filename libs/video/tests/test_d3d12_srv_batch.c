#include "rsx_d3d12_srv_batch.h"
#include <stdio.h>
#include <stdlib.h>
typedef struct { rsx_srv_batch_view view; uint32_t incarnation; } descriptor;
static rsx_srv_batch_cache cache;
static descriptor sources[RSX_SRV_BATCH_SOURCES];
static uint32_t rng=0x73912;
static uint32_t next_random(void) { rng=rng*1664525u+1013904223u;return rng; }
static int equal_descriptor(descriptor a,descriptor b)
{
    /* Independent view oracle: every field and resource incarnation matters. */
    return a.view.resource==b.view.resource && a.view.format==b.view.format &&
           a.view.mapping==b.view.mapping && a.view.cube==b.view.cube && a.incarnation==b.incarnation;
}
int main(void)
{
    rsx_srv_batch_view collision[2]={{0x1000,28,5768,0},{0x1010,28,5768,0}};
    while(rsx_srv_batch_bucket(collision[0])!=rsx_srv_batch_bucket(collision[1]))collision[1].resource+=16;
    unsigned long long tables=0,hits=0,creates=0;
    for(unsigned frame=0;frame<4096;frame++) {
        if(frame==2048)cache.generation=UINT32_MAX; /* exercise invalidation wrap */
        rsx_srv_batch_begin(&cache);
        for(unsigned draw=0;draw<256;draw++) {
            descriptor expected[RSX_SRV_BATCH_UNITS];unsigned selected[RSX_SRV_BATCH_UNITS];
            for(unsigned unit=0;unit<RSX_SRV_BATCH_UNITS;unit++) {
                const unsigned r=next_random();const int stable=(r&3)!=0 || unit<4;
                rsx_srv_batch_view v={(uintptr_t)(0x10000+((r>>4)&63)*16),
                    28+((r>>10)&1),5768+((r>>11)&3)*512,(r>>17)&1};
                if(!stable)v.resource+=0x100000;
                if(unit<2)v=collision[unit];
                if(unit==2) { v=collision[0];v.format^=draw&1; }
                if(unit==3) { v=collision[0];v.mapping^=(draw&1)*512; }
                if(unit==15)v.resource=0;
                expected[unit].view=v;
                expected[unit].incarnation=v.resource?(stable?frame+1:((frame+1)<<12)+draw):0;
                int create=0;
                selected[unit]=rsx_srv_batch_select(&cache,v,unit,draw,stable,&create);
                if(selected[unit]>=RSX_SRV_BATCH_SOURCES) { puts("FAIL out-of-range source");return 1; }
                if(create) { sources[selected[unit]]=expected[unit];creates++; } else hits++;
            }
            /* Model one CopyDescriptors after *all* source writes. Immediate
             * per-unit comparison would miss destructive same-draw collisions. */
            for(unsigned unit=0;unit<RSX_SRV_BATCH_UNITS;unit++) {
                if(!equal_descriptor(sources[selected[unit]],expected[unit])) {
                    fprintf(stderr,"FAIL frame=%u draw=%u unit=%u slot=%u\n",frame,draw,unit,selected[unit]);
                    return 1;
                }
            }
            tables++;
        }
    }
    if(!hits || !creates) { puts("FAIL missing exercised reuse/write paths");return 1; }
    printf("PASS %llu complete tables; %llu reused, %llu created; collisions, view keys, transient views, resource reincarnation, generation wrap\n",tables,hits,creates);
    return 0;
}
