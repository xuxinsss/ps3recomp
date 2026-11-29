/* Opt-in diagnostic only. One render-thread ring, dumped after the window.
 * No allocation, I/O or QPC calls on the disabled path after initialization.
 * Timestamps are absolute QPC ticks, allowing external PresentMon alignment.
 * Stages are nested wall time, never additive CPU usage or GPU execution time. */
#ifndef RSX_D3D12_TIMELINE_H
#define RSX_D3D12_TIMELINE_H
typedef struct {
    unsigned frame, flip, draws, displayed;
    long long begin, head, prep, record, execute0, execute1, present0, present1, end;
    double texture, descriptors, pso;
} rsx_dt_row;
static rsx_dt_row rsx_dt_rows[16384];
static unsigned rsx_dt_count, rsx_dt_dropped;
static int rsx_dt_state;
static long long rsx_dt_first, rsx_dt_last, rsx_dt_hz;
static char rsx_dt_path[1024];
static long long rsx_dt_now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static void rsx_dt_dump(void)
{
    rsx_dt_state=2;
    FILE* f=fopen(rsx_dt_path,"wx");
    if (!f) { fprintf(stderr,"[d3d12-timeline] cannot create output\n"); return; }
    fprintf(f,"# qpc_hz=%lld dropped=%u\n",rsx_dt_hz,rsx_dt_dropped);
    fputs("frame,flip,draws,displayed,begin,head,prep,record,execute0,execute1,present0,present1,end,texture_s,descriptors_inclusive_s,pso_s\n",f);
    for (unsigned i=0;i<rsx_dt_count;i++) {
        const rsx_dt_row* r=&rsx_dt_rows[i];
        fprintf(f,"%u,%u,%u,%u,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%.9f,%.9f,%.9f\n",
            r->frame,r->flip,r->draws,r->displayed,r->begin,r->head,r->prep,r->record,
            r->execute0,r->execute1,r->present0,r->present1,r->end,r->texture,r->descriptors,r->pso);
    }
    fclose(f);
}
static rsx_dt_row* rsx_dt_begin(unsigned frame,unsigned flip,unsigned draws,unsigned displayed)
{
    if (!rsx_dt_state) {
        rsx_dt_state=2;
        const char* e=getenv("PS3RECOMP_D3D12_TIMELINE");
        double start=0,seconds=0;int used=0;
        if (e && sscanf(e,"%lf:%lf:%n",&start,&seconds,&used)==2 && used && seconds>0 && start>=0) {
            LARGE_INTEGER hz;QueryPerformanceFrequency(&hz);rsx_dt_hz=hz.QuadPart;
            snprintf(rsx_dt_path,sizeof(rsx_dt_path),"%s",e+used);
            rsx_dt_first=rsx_dt_now()+(long long)(start*(double)rsx_dt_hz);
            rsx_dt_last=rsx_dt_first+(long long)(seconds*(double)rsx_dt_hz);
            rsx_dt_state=1;
        }
    }
    if (rsx_dt_state!=1)return NULL;
    const long long now=rsx_dt_now();
    if (now>rsx_dt_last) { rsx_dt_dump(); return NULL; }
    if (now<rsx_dt_first)return NULL;
    if (rsx_dt_count>=sizeof(rsx_dt_rows)/sizeof(rsx_dt_rows[0])) { ++rsx_dt_dropped; return NULL; }
    rsx_dt_row* r=&rsx_dt_rows[rsx_dt_count++];
    r->frame=frame;r->flip=flip;r->draws=draws;r->displayed=displayed;r->begin=now;
    return r;
}
#endif
