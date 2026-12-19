#include "logic.h"
#include <string.h>
int CPU_OpportunityC(int numerator, int percent){return percent>0&&percent<=100?numerator*100/percent:0;}
void CPU_DefaultConfig(CPU_Config *c){
    const double lp[4]={40,80,90,96},lr[4]={2,4,6,16},sp[4]={20,40,60,80},sr[4]={6,4,5,10};
    memset(c,0,sizeof(*c));c->remove_halfway_gate=1;c->scoring_opportunity_acceleration_divisor=1;
    c->fix_live_chase_run_rate = 1;
    memcpy(c->twenty.percent,sp,sizeof(sp));memcpy(c->twenty.run_rate,sr,sizeof(sr));
    memcpy(c->fifty.percent,lp,sizeof(lp));memcpy(c->fifty.run_rate,lr,sizeof(lr));
    c->twenty.chase_threshold=c->fifty.chase_threshold=7;
    c->twenty.opportunity_percent=62;c->fifty.opportunity_percent=45;
    c->twenty.boundary_percent[0]=c->fifty.boundary_percent[0]=24;
    c->twenty.boundary_percent[1]=c->fifty.boundary_percent[1]=16;
    c->twenty.boundary_percent[2]=c->fifty.boundary_percent[2]=8;
    for(int i=0;i<2;i++){CPU_Format *f=i?&c->fifty:&c->twenty;
        f->six_percent[0]=10;f->six_percent[1]=10;f->six_percent[2]=5;f->acceleration_percent=300;
        f->c=CPU_OpportunityC(i?120:150,f->opportunity_percent);
        for(int j=0;j<3;j++)f->cutoff[j]=(int)(f->boundary_percent[j]*5.0);
    }
}
static const CPU_Format *fmt(const CPU_Config *c,int overs){return overs>20?&c->fifty:&c->twenty;}
int CPU_ShouldAccelerateFirst(const CPU_Config *c,int overs,int completed,int balls,int runs){
    if(!c||overs<=0)return 0;
    if(completed<0)completed=0;if(balls<0)balls=0;if(balls>5)balls=5;if(runs<0)runs=0;
    int elapsed=completed*6+balls,total=overs*6,rr=completed?runs/completed:0;
    if(elapsed>total)elapsed=total;
    double progress=100.0*(double)elapsed/(double)total;
    const CPU_Format *f=fmt(c,overs);
    for (int phase = 0; phase < 4; ++phase) {
        if (progress < f->percent[phase]) {
            return (double)rr < f->run_rate[phase];
        }
    }
    return 0;
}
int CPU_PassesScoringCutoff(const CPU_Config *c,int overs,int type,int value){
    if(!c)return 0;if(type<0||type>2)type=2;return value<fmt(c,overs)->cutoff[type];
}
int CPU_BoundaryRuns(const CPU_Config *c,int overs,int type,int random_percent){
    if(!c)return 4;if(type<0||type>2)type=2;return random_percent<fmt(c,overs)->six_percent[type]?6:4;
}
int CPU_AcceleratedT(const CPU_Config *c,int overs,int t){
    if(!c)return t;return (int)((long long)t*100/(100+fmt(c,overs)->acceleration_percent));
}
