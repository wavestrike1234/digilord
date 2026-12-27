// Standalone prototype: synthesize a TR-606-style open hat and compare to the sample.
// TPT (trapezoidal) state-variable bandpass resonators -> stable to Nyquist, so we can place
// the 606's 6.3-9.4 kHz inharmonic cluster accurately. Noise excitation + two-stage decay.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <stdint.h>

#define SR 44100.0
static uint32_t rs=0x12345;
static float noise(){ rs=rs*1664525u+1013904223u; return (rs>>8)*(2.0f/16777216.0f)-1.0f; }

typedef struct { double g,k,denom,s1,s2; } TPT;
static void tpt_set(TPT*f,double fc,double Q){ if(fc>SR*0.49)fc=SR*0.49; f->g=tan(M_PI*fc/SR); f->k=1.0/Q;
    f->denom=1.0+f->k*f->g+f->g*f->g; }
static double tpt_bp(TPT*f,double in){ double hp=(in-(f->k+f->g)*f->s1-f->s2)/f->denom;
    double bp=f->g*hp+f->s1; f->s1=f->g*hp+bp; double lp=f->g*bp+f->s2; f->s2=f->g*bp+lp; return bp; }

int main(int argc,char**argv){
    double metal = argc>1?atof(argv[1]):1.0;   // 0..1
    double dec   = argc>2?atof(argv[2]):1.0;    // 0..1 decay amount (open=1)
    int N=(int)(SR*1.4);
    // 606 open-hat inharmonic partials (from the sample's spectral peaks): a dense 6-9 kHz cluster
    // plus brighter partials to ~13 kHz to match the 606's sizzle.
    double pf[8]={6300,6800,7300,8000,8700,9400,11000,13200};
    double pg[8]={1.0, 0.95, 0.9, 0.95, 0.75,0.6, 0.6,  0.6};
    // Metallic RING: moderate-high Q so each resonator sings its partial (the metal "ting"), but we
    // NORMALIZE at the end so it never clips (clipping was the earlier "distortion"). Continuous noise
    // excitation keeps the partials dense/blended (a metal wash, not isolated whistles).
    TPT res[8]; double Q=22.0+metal*28.0;                 // 22..50 - clear metallic partials, still blended
    for(int i=0;i<8;i++){ memset(&res[i],0,sizeof(TPT)); tpt_set(&res[i],pf[i],Q); }
    TPT hib; memset(&hib,0,sizeof(TPT)); tpt_set(&hib,12500,1.3);
    double lpA=0;
    double tauF=0.05, tauS=0.09+dec*0.55;
    short*out=malloc(sizeof(short)*N);
    double*buf=malloc(sizeof(double)*N); double peak=1e-9;
    for(int i=0;i<N;i++){
        double t=i/SR;
        double n=noise();
        double exc=n;                                     // continuous noise -> dense smooth metal
        double metalv=0;
        for(int k=0;k<8;k++) metalv+=tpt_bp(&res[k],exc)*pg[k];
        metalv*=0.5;
        double hiss=tpt_bp(&hib,n);
        lpA+=0.5*(n-lpA); double air=n-lpA;
        double sig=metalv*(0.85+metal*0.4)+hiss*0.4+air*0.22;
        double env=0.5*exp(-t/tauF)+0.6*exp(-t/tauS);
        double y=sig*env;
        if(t<0.0010) y+=n*0.35*(1.0-t/0.0010);
        buf[i]=y; double a=fabs(y); if(a>peak)peak=a;
    }
    double g=0.85/peak;                                   // normalize so nothing clips -> smooth
    for(int i=0;i<N;i++){ double y=buf[i]*g; if(y>1)y=1; if(y<-1)y=-1; out[i]=(short)(y*30000); }
    free(buf);
    // write wav
    FILE*fp=fopen(argv[argc-1],"wb"); int sr=(int)SR, br=sr*2, ds=N*2, rc=36+ds;
    fwrite("RIFF",1,4,fp); fwrite(&rc,4,1,fp); fwrite("WAVEfmt ",1,8,fp);
    int f16=16; short one=1,bps=16; fwrite(&f16,4,1,fp); fwrite(&one,2,1,fp); fwrite(&one,2,1,fp);
    fwrite(&sr,4,1,fp); fwrite(&br,4,1,fp); fwrite(&bps,2,1,fp); fwrite(&bps,2,1,fp);
    fwrite("data",1,4,fp); fwrite(&ds,4,1,fp); fwrite(out,2,N,fp); fclose(fp);
    free(out); return 0;
}
