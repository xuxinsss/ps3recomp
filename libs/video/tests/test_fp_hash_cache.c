#include "rsx_fp_hash_cache.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); return 1; } } while(0)
static rsx_fp_hash_cache cache;
static u8 code[65536], other[4096];
static void word(u8* p,u32 v) {
    const u32 b=(v<<16)|(v>>16);p[0]=(u8)(b>>24);p[1]=(u8)(b>>16);p[2]=(u8)(b>>8);p[3]=(u8)b;
}
static u32 random_state=0x43e791u;
static u32 next(void) { random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return random_state; }
int main(void) {
    int hit; unsigned queries=0;
    /* Full 4 KiB program, including live tail changes at the same address. */
    for(u32 off=0;off<4096;off+=16) word(code+off,off==4080?1:0);
    const u32 original=rsx_fp_hash_cached(&cache,code,4096,&hit);CHECK(!hit);
    CHECK(original==rsx_fp_code_hash(code,4096));
    CHECK(original==rsx_fp_hash_cached(&cache,code,4096,&hit)&&hit);
    for(u32 i=0;i<4096;++i) {
        code[i]^=0x41;
        CHECK(rsx_fp_hash_cached(&cache,code,4096,&hit)==rsx_fp_code_hash(code,4096));queries++;
        code[i]^=0x41;
        CHECK(rsx_fp_hash_cached(&cache,code,4096,&hit)==original);queries++;
    }
    /* Constant changes retain the code hash and still reach fp_k extraction. */
    memset(code,0,64);word(code+32,1);word(code+4,2);word(code+16,0x3f800000);
    const u32 with_constant=rsx_fp_hash_cached(&cache,code,48,&hit);
    float values[4];CHECK(rsx_fp_extract_consts(code,48,values,1)==1&&values[0]==1.0f);
    word(code+16,0x40000000);
    CHECK(rsx_fp_hash_cached(&cache,code,48,&hit)==with_constant&&hit);
    CHECK(rsx_fp_extract_consts(code,48,values,1)==1&&values[0]==2.0f);
    /* A branch's low bits are not a constant-slot declaration. */
    word(code,0);word(code+8,0x80000002u);word(code+16,1);
    CHECK(rsx_fp_hash_cached(&cache,code,32,&hit)==rsx_fp_code_hash(code,32));
    code[31]^=0x51;
    CHECK(rsx_fp_hash_cached(&cache,code,32,&hit)==rsx_fp_code_hash(code,32));
    /* New END, shortened bounds, address reuse, and overlapping source data. */
    for(u32 round=0;round<300;++round) {
        for(u32 i=0;i<sizeof(other);++i) other[i]=(u8)next();
        for(u32 change=0;change<100;++change) {
            const u32 size=next()%4097;
            other[next()%4096]^=(u8)next();
            CHECK(rsx_fp_hash_cached(&cache,other,size,&hit)==rsx_fp_code_hash(other,size));queries++;
            CHECK(rsx_fp_hash_cached(&cache,other,size,&hit)==rsx_fp_code_hash(other,size));queries++;
        }
    }
    /* Fallback must preserve the tail beyond the cache's storage limit. */
    memset(code,0,sizeof(code));word(code+65520,1);
    CHECK(rsx_fp_hash_cached(&cache,code,sizeof(code),&hit)==rsx_fp_code_hash(code,sizeof(code))&&!hit);
    code[65004]=0x80;
    CHECK(rsx_fp_hash_cached(&cache,code,sizeof(code),&hit)==rsx_fp_code_hash(code,sizeof(code))&&!hit);
    CHECK(rsx_fp_hash_cached(&cache,NULL,0,&hit)==rsx_fp_code_hash(NULL,0)&&!hit);
    printf("PASS %u oracle queries, instruction mutations, live constants, branch/END, bounds and long fallback\n",queries);
    return 0;
}
