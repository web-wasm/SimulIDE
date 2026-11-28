#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sharedspice.h>
// Can a transient be run in SLICES on the calling thread?
//   tran -> halts at a breakpoint -> (host does work) -> resume -> halts again
// If yes, live co-simulation needs no background thread and no re-entrant event
// pumping inside a callback: the UI breathes BETWEEN calls.
static double lastT = 0; static int vsrcCalls = 0;
static void meminfo(void){ mkdir("/proc",0777); FILE*m=fopen("/proc/meminfo","w");
    if(!m)return; fputs("MemTotal: 2097152 kB\nMemFree: 1572864 kB\nMemAvailable: 1572864 kB\n",m); fclose(m);}
static int sc(char* m,int i,void* u){(void)i;(void)u;
    if(strstr(m,"rror")) printf("   ng: %s\n",m); return 0;}
static int ss(char* m,int i,void* u){(void)m;(void)i;(void)u;return 0;}
static int ce(int s,NG_BOOL a,NG_BOOL b,int i,void* u){(void)a;(void)b;(void)i;(void)u;
    printf("   ng: exit(%d)\n",s);return 0;}
static int bg(NG_BOOL r,int i,void* u){(void)i;(void)u;
    printf("   ng: bg_running=%d\n",(int)r);return 0;}
static int gv(double* v,double t,char* n,int i,void* u){(void)n;(void)i;(void)u;
    vsrcCalls++; if(t>lastT) lastT=t; *v = 5.0; return 0;}
static int gs(double t,double* d,double od,int rs,int i,int l,void* u){
    (void)t;(void)d;(void)od;(void)rs;(void)i;(void)l;(void)u; return 0;}

int main(void){
    meminfo(); ngSpice_nospinit();
    ngSpice_Init(sc,ss,ce,NULL,NULL,bg,NULL);
    int id=0; ngSpice_Init_Sync(gv,NULL,gs,&id,NULL);

    char l0[]="* slice probe", l1[]="V1 1 0 external", l2[]="R1 1 2 1k",
         l3[]="C1 2 0 100n", l4[]=".end";
    char* deck[]={l0,l1,l2,l3,l4,NULL};
    printf("ngSpice_Circ -> %d\n", ngSpice_Circ(deck));

    printf("\n-- SetBkpt(1ms), then tran 10u 5m --\n");
    printf("SetBkpt -> %d\n", (int)ngSpice_SetBkpt(1e-3));
    ngSpice_Command((char*)"tran 10u 5m");
    printf("after tran   : last t = %g   vsrc calls = %d   running=%d\n",
           lastT, vsrcCalls, (int)ngSpice_running());

    for( int k=2; k<=4; ++k ){
        double bp = k*1e-3;
        printf("\n-- SetBkpt(%gms) + resume --\n", bp*1e3);
        printf("SetBkpt -> %d\n", (int)ngSpice_SetBkpt(bp));
        ngSpice_Command((char*)"resume");
        printf("after resume : last t = %g   vsrc calls = %d\n", lastT, vsrcCalls);
    }
    printf("\nverdict: %s\n",
        (lastT > 1.5e-3 && lastT < 5e-3) ? "SLICING WORKS (run advanced across calls)"
                                         : "inconclusive - see times above");
    return 0;
}
