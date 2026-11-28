#include <stdbool.h>
// Does ngspice's EXTERNAL source + sync callbacks behave the way Phase 5 assumes?
// Three questions, and the whole design depends on all three:
//   1. what deck syntax does a SHARED_MODULE build accept for an external source?
//   2. is GetVSRCData called per timepoint, with the SOURCE INSTANCE name?
//   3. can GetSyncData clamp the timestep (that is how we stop ngspice stepping
//      over a scheduled digital edge), and does redostep really fire?
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sharedspice.h>
#include <sys/stat.h>

// Same fix as SpiceEngine::fakeProcMeminfo(): without /proc/meminfo ngspice
// computes "memory available (0 Bytes)" and refuses every analysis.
static void fakeProcMeminfo(void){
    mkdir("/proc", 0777);
    FILE* m = fopen("/proc/meminfo","w");
    if(!m) return;
    fputs("MemTotal:       2097152 kB\nMemFree:        1572864 kB\n"
          "MemAvailable:   1572864 kB\nBuffers:              0 kB\n"
          "Cached:               0 kB\nSwapTotal:            0 kB\n"
          "SwapFree:             0 kB\n", m);
    fclose(m);
}

static int   vsrcCalls = 0, syncCalls = 0, redoCalls = 0, dataPts = 0;
static double lastT = -1, minDelta = 1e30, maxDelta = 0;
static double clampTo = 0;          // our "next digital event"
static int   clampHonoured = 0, clampViolated = 0;
static char  seenName[64] = "";

static int sendChar(char* m, int id, void* u){ (void)id;(void)u;
    if( strstr(m,"rror")||strstr(m,"arning") ) printf("   ng: %s\n", m); return 0; }
static int sendStat(char* m, int id, void* u){ (void)m;(void)id;(void)u; return 0; }
static int ctrlExit(int s, NG_BOOL i, NG_BOOL q, int id, void* u){
    (void)i;(void)q;(void)id;(void)u; printf("   ng: controlled_exit(%d)\n", s); return 0; }
static int bgRun(NG_BOOL r, int id, void* u){ (void)r;(void)id;(void)u; return 0; }
static int sendData(pvecvaluesall v, int n, int id, void* u){
    (void)v;(void)n;(void)id;(void)u; dataPts++; return 0; }

// value, time, source instance name, ident, userdata
static int getVSRC(double* v, double t, char* name, int id, void* u){
    (void)id;(void)u;
    vsrcCalls++; lastT = t;
    if( !seenName[0] && name ) snprintf(seenName,sizeof seenName,"%s",name);
    *v = (t < 1e-3) ? 1.0 : 4.0;      // a deliberate step at 1 ms
    return 0;
}
// actual time, delta(in/out), olddelta, redostep, ident, location, userdata
static int getSync(double t, double* delta, double olddelta, int redostep,
                   int id, int loc, void* u){
    (void)olddelta;(void)id;(void)loc;(void)u;
    syncCalls++;
    if( redostep ) redoCalls++;
    if( *delta < minDelta ) minDelta = *delta;
    if( *delta > maxDelta ) maxDelta = *delta;
    if( clampTo > t ){                       // never step past the next "event"
        double allowed = clampTo - t;
        if( *delta > allowed ){ *delta = allowed; clampViolated++; }
        else clampHonoured++;
    }
    return 0;
}

int main(int argc, char** argv){
    fakeProcMeminfo();
    ngSpice_nospinit();
    ngSpice_Init(sendChar, sendStat, ctrlExit, sendData, NULL, bgRun, NULL);
    int ident = 0;
    int rc = ngSpice_Init_Sync(getVSRC, NULL, getSync, &ident, NULL);
    printf("ngSpice_Init_Sync -> %d\n", rc);

    const char* syntax = (argc > 1) ? argv[1] : "V1 1 0 external";
    printf("trying deck line: \"%s\"\n", syntax);

    char l0[]="* cosim probe", l2[]="R1 1 0 1k", l3[]="C1 1 0 1u", l4[]=".end";
    char l1[128]; snprintf(l1,sizeof l1,"%s",syntax);
    char* deck[] = { l0, l1, l2, l3, l4, NULL };
    rc = ngSpice_Circ(deck);
    printf("ngSpice_Circ     -> %d\n", rc);

    clampTo = 1e-3;                    // pretend a digital edge lands at 1 ms
    ngSpice_Command((char*)"tran 10u 2m");

    printf("\n--- results ---\n");
    printf("GetVSRCData calls : %d   (source name seen: \"%s\")\n", vsrcCalls, seenName);
    printf("GetSyncData calls : %d   redostep fired: %d\n", syncCalls, redoCalls);
    printf("accepted points   : %d\n", dataPts);
    printf("delta range       : %g .. %g\n", minDelta, maxDelta);
    printf("clamp honoured/violated at t<1ms: %d / %d\n", clampHonoured, clampViolated);
    printf("last time seen    : %g\n", lastT);
    return vsrcCalls ? 0 : 1;
}
