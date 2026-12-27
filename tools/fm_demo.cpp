// Standalone faithful replica of the DIGILORD FM-KIT drum voice, to render audio demos.
// Mirrors renderDrum()'s FM branch + triggerDrum()'s per-voice config exactly.
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <random>

static const double SR = 48000.0;
static const double TWO_PI = 2.0 * M_PI;
static std::mt19937 rngE(1234);
static float noise(){ return (float)(rngE()/4294967295.0)*2.0f-1.0f; }

struct FmCfg { float base,pDepth,pRate,natIdx,idxRate,natRatio,metalRatio,natFb,noiseMix; };
static const FmCfg cfg[8] = {
    {   55.0f, 2.2f,  48.0f, 0.15f, 70.0f,  1.0f, 3.3f, 0.00f, 0.00f }, // kick
    {  180.0f, 0.25f, 40.0f, 0.00f, 45.0f,  1.83f,4.7f, 0.20f, 0.60f }, // snare
    {  120.0f, 1.1f,  26.0f, 0.20f, 40.0f,  1.0f, 2.7f, 0.00f, 0.00f }, // tom
    { 1700.0f, 0.0f,  30.0f, 1.60f, 120.0f, 1.0f, 5.1f, 0.20f, 0.15f }, // rim
    { 1100.0f, 0.0f,  30.0f, 1.00f, 40.0f,  1.0f, 3.7f, 0.40f, 0.70f }, // clap
    { 8000.0f, 0.0f,  30.0f, 2.40f, 80.0f,  1.4f, 7.0f, 0.60f, 0.35f }, // c.hat
    { 7000.0f, 0.0f,  30.0f, 2.40f, 45.0f,  1.4f, 7.0f, 0.60f, 0.35f }, // o.hat
    {  540.0f, 0.0f,  30.0f, 0.80f, 35.0f,  1.5f, 2.4f, 0.00f, 0.00f }, // cowbell
};
// decRate per voice at default decay knobs (from the analog switch formulas)
static const float decRate[8] = { 5.0f, 39.8f, 5.78f, 42.1f, 25.3f, 55.0f, 31.0f, 46.5f };

struct Voice {
    int lane; double t=0, phase=0, phase2=0, phaseM=0; float amp=1, lp=0, fmFbState=0;
    float fmBase,fmRatio,fmIndex,fmIdxRate,fmPEnvDepth,fmPEnvRate,fmFb,fmDrive,fmNoise; bool active=false;
    bool fmHat=false,fmClap=false; double hatPh[6]={}; float svfL1=0,svfB1=0,svfL2=0,svfB2=0,hpz=0,hatSpread=1,hatQ=1;
    float clapT[12]={}; int clapCount=0; bool fmCow=false,fmRim=false; float svfL3=0,svfB3=0;
    float hatS1[8]={},hatS2[8]={};
};
static void trig(Voice&v,int lane,float fm,float metal,float drive){
    const FmCfg&c=cfg[lane];
    float fmA=fm/10, met=metal/10, drv=drive/10;
    v=Voice(); v.lane=lane; v.active=true;
    v.fmBase=c.base; v.fmRatio=c.natRatio+met*(c.metalRatio-c.natRatio);
    v.fmIndex=c.natIdx+fmA*3.5f; v.fmIdxRate=c.idxRate;
    v.fmPEnvDepth=c.pDepth; v.fmPEnvRate=c.pRate;
    v.fmFb=std::min(0.95f,c.natFb+met*0.30f+drv*0.25f); v.fmDrive=drv; v.fmNoise=c.noiseMix;
    v.hatSpread=1.0f+met*0.6f; v.hatQ=1.0f+met*3.0f+fmA*1.0f;
    v.fmHat=(lane==5||lane==6);
    if(v.fmHat){ v.fmRatio=1.0f; v.fmIndex=fmA*3.5f; v.hatQ=1.0f+met*3.0f;
        v.svfL1=v.svfB1=v.svfL2=v.svfB2=v.svfL3=v.svfB3=v.lp=v.hpz=0; for(int k=0;k<8;k++){v.hatS1[k]=0;v.hatS2[k]=0;} }
    v.fmRim=(lane==3);
    if(v.fmRim){ v.fmBase=905.0f; v.fmRatio=1.71f*(1.0f+met*0.35f); v.fmIndex=fmA*1.5f; v.hatQ=1.0f+met*2.0f; }
    v.fmCow=(lane==7);
    if(v.fmCow){ v.fmBase=800.0f; v.fmRatio=540.0f/800.0f; v.fmBase*=(1.0f+met*0.6f);
        v.fmIndex=fmA*2.0f; v.hatQ=1.0f+met*2.0f+fmA; }
    v.fmClap=(lane==4);
    if(v.fmClap){ int n=std::max(1,std::min(12,1+(int)std::lround(fmA*11.0f))); float sp=0.005f+met*0.085f;
        v.clapCount=n; float tt=0; for(int i=0;i<n;i++){ v.clapT[i]=tt;
        float jit=(i==0)?0.0f:((rngE()/4294967295.0f)-0.5f)*sp*(n>3?0.6f:0.25f); tt+=sp+std::max(0.0f,jit); } }
}
static float render(Voice&v){
    if(!v.active) return 0;
    float env=(float)std::exp(-v.t*decRate[v.lane]);
    if(v.fmHat){
        // TR-606-modeled hat: 8 TPT bandpass resonators on the 606 partial cluster + sizzle + two-stage decay
        static const float pf[8]={6300,6800,7300,8000,8700,9400,11000,13200};
        static const float pg[8]={1.0f,0.95f,0.9f,0.95f,0.75f,0.6f,0.6f,0.6f};
        const float met=std::max(0.0f,std::min(1.0f,(v.hatQ-1.0f)/3.0f));
        const float n=noise();
        const float tune=std::max(0.5f,std::min(2.0f,(float)v.fmRatio));
        const float sprd=1.0f+v.fmIndex*0.03f;
        const float Qr=22.0f+met*28.0f;
        auto tptBP=[&](float in,float fc,float Q,float&s1,float&s2){ fc=std::max(200.0f,std::min((float)SR*0.49f,fc));
            float g=(float)std::tan(M_PI*fc/SR),k=1.0f/Q; float hp=(in-(k+g)*s1-s2)/(1.0f+k*g+g*g);
            float bp=g*hp+s1; s1=g*hp+bp; float lp=g*bp+s2; s2=g*bp+lp; return bp; };
        float metal=0; for(int k=0;k<8;k++) metal+=tptBP(n,pf[k]*tune*(k>=3?sprd:1.0f),Qr,v.hatS1[k],v.hatS2[k])*pg[k];
        metal*=0.5f;
        float hiss=tptBP(n,12500.0f,1.3f,v.svfL1,v.svfB1);
        v.lp+=0.5f*(n-v.lp); float air=n-v.lp;
        float sig=metal*(0.85f+met*0.4f)+hiss*0.4f+air*0.22f;
        if(v.fmDrive>0) sig=std::tanh(sig*(1.0f+v.fmDrive*4.0f));
        const float rFast=std::max((float)decRate[v.lane]*1.4f,20.0f);
        const float rSlow=(float)decRate[v.lane]*(0.5f-met*0.28f);
        float env=0.5f*(float)std::exp(-(float)v.t*rFast)+0.6f*(float)std::exp(-(float)v.t*rSlow);
        float o=std::tanh(sig*env*0.5f);
        if(v.t<0.0010) o+=n*0.35f*(float)(1.0-v.t/0.0010);
        v.t+=1.0/SR; if(env<0.0006f) v.active=false;
        return std::max(-1.0f,std::min(1.0f,o*v.amp));
    }
    if(v.fmRim){
        float t=(float)v.t; float ring=v.hatQ;
        double fA=(double)v.fmBase, fB=fA*(double)v.fmRatio;
        float exc=noise()*std::exp(-t*500.0f);
        v.lp+=0.34f*(exc-v.lp); exc=v.lp;
        float qr=std::max(0.06f,std::min(0.45f,0.22f/ring));
        auto reson=[&](float in,float fc,float&lo,float&bp){ float f=std::min(0.99f,2.0f*(float)std::sin(M_PI*fc/SR));
            float hp=in-lo-qr*bp; bp+=f*hp; lo+=f*bp; return bp; };
        float r1=reson(exc,(float)fA,v.svfL1,v.svfB1), r2=reson(exc,(float)fB,v.svfL2,v.svfB2), r3=reson(exc,(float)(fA*2.5),v.svfL3,v.svfB3);
        float sig=exc*0.22f+r1*0.85f+r2*1.0f+r3*0.4f;
        sig=std::tanh(sig*(2.6f+v.fmDrive*6.0f));
        v.hpz+=0.035f*(sig-v.hpz); sig-=v.hpz;
        float o=std::tanh(sig*env*0.5f); v.t+=1.0/SR; if(env<0.0008f) v.active=false;
        return std::max(-1.0f,std::min(1.0f,o*v.amp));
    }
    if(v.fmCow){
        double f1=(double)v.fmBase, f2=f1*(double)v.fmRatio;
        float sq1=(v.phase-std::floor(v.phase))<0.5?1.0f:-1.0f;
        float pm=v.phase2+(double)(v.fmIndex*sq1*0.15f);
        float sq2=(pm-std::floor(pm))<0.5?1.0f:-1.0f;
        float mix=(sq1+sq2)*0.5f; v.phase+=f1/SR; v.phase2+=f2/SR;
        float q=std::max(0.2f,std::min(1.2f,1.2f/std::max(0.6f,v.hatQ)));
        float fc=2640.0f; float f=std::min(0.99f,2.0f*(float)std::sin(M_PI*fc/SR));
        float hp=mix-v.svfL1-q*v.svfB1; v.svfB1+=f*hp; v.svfL1+=f*v.svfB1;
        float bp=v.svfB1; v.hpz+=0.015f*(bp-v.hpz); bp-=v.hpz;
        float sig=bp*env;
        if(v.t<0.0012) sig+=(sq1*0.5f)*(float)(1.0-v.t/0.0012)*env;
        if(v.fmDrive>0) sig=std::tanh(sig*(1.0f+v.fmDrive*4.0f));
        float o=sig*2.2f; v.t+=1.0/SR; if(env<0.0008f) v.active=false;
        return std::max(-1.0f,std::min(1.0f,o*v.amp));
    }
    if(v.fmClap){
        float n=noise();
        float fcC=950.0f+(v.hatQ-1.0f)*300.0f;
        float f=std::min(0.99f,2.0f*(float)std::sin(M_PI*fcC/SR));
        float qC=std::max(0.20f,std::min(0.9f,0.85f-(v.hatQ-1.0f)*0.10f));
        float bpf=n-v.svfL1-qC*v.svfB1; v.svfB1+=f*bpf; v.svfL1+=f*v.svfB1;
        float bp=v.svfB1; v.hpz+=0.03f*(bp-v.hpz); bp-=v.hpz;
        float t=(float)v.t; float env=0.0f;
        for(int i=0;i<v.clapCount;i++){ float dt=t-v.clapT[i]; if(dt>=0.0f) env=std::max(env,std::exp(-dt*300.0f)); }
        float lastT=v.clapCount>0?v.clapT[v.clapCount-1]:0.0f;
        float tailRate=std::max(5.0f,std::min(45.0f,decRate[v.lane]*0.7f));
        if(t>lastT) env=std::max(env,std::exp(-(t-lastT)*tailRate)*0.85f);
        float sig=bp*env;
        if(v.fmDrive>0) sig=std::tanh(sig*(1.0f+v.fmDrive*4.0f));
        float o=sig*2.1f; v.t+=1.0/SR; if(t>lastT+0.004f&&env<0.0008f) v.active=false;
        return std::max(-1.0f,std::min(1.0f,o*v.amp));
    }
    if(v.lane==1){ // TR-808 SNARE: parallel sine bodies + white-noise wires + pitch snap
        const float t=(float)v.t; const float wireDec=std::max(6.0f,std::min(60.0f,(float)decRate[1]*0.5f));
        double pEnv=1.0+3.0*std::exp(-v.t*55.0);
        double f1=(double)v.fmBase*pEnv, f2=(double)v.fmBase*(double)v.fmRatio*pEnv;
        float mod=(float)std::sin(TWO_PI*v.phaseM+(double)(v.fmFb*v.fmFbState)); v.fmFbState=0.5f*mod+0.5f*v.fmFbState;
        float idx=v.fmIndex*(0.3f+0.7f*(float)std::exp(-v.t*(double)v.fmIdxRate));
        float o1=(float)std::sin(TWO_PI*v.phase+(double)(idx*mod));
        float o2=(float)std::sin(TWO_PI*v.phase2+(double)(idx*mod*0.7f));
        v.phase+=f1/SR; v.phase2+=f2/SR; v.phaseM+=f2/SR;
        float eA=std::exp(-t*30.0f), eB=std::exp(-t*46.0f);
        float body=o1*1.1f*eA+o2*0.65f*eB; body=std::tanh(body*2.0f);
        float n=noise(); v.svfL1+=0.035f*(n-v.svfL1); float wires=n-v.svfL1; v.svfL2+=0.55f*(wires-v.svfL2); wires=v.svfL2;
        float eC=std::exp(-t*wireDec);
        float sig=body*1.15f+wires*(0.4f+v.fmNoise*0.6f)*eC;
        if(t<0.006f) sig+=(n*0.5f+o1*0.7f)*(float)std::exp(-t*500.0f)*1.3f;
        v.hpz+=0.018f*(sig-v.hpz); sig-=v.hpz;
        if(v.fmDrive>0) sig=std::tanh(sig*(1.0f+v.fmDrive*4.0f));
        float o=sig*0.7f; v.t+=1.0/SR; if(std::max(eA,eC)<0.0008f) v.active=false;
        return std::max(-1.0f,std::min(1.0f,o*v.amp));
    }
    double pEnv=1.0+(double)v.fmPEnvDepth*std::exp(-v.t*(double)v.fmPEnvRate);
    double fCar=(double)v.fmBase*pEnv, fMod=fCar*(double)v.fmRatio;
    float mod=(float)std::sin(TWO_PI*v.phaseM+(double)(v.fmFb*v.fmFbState)); v.fmFbState=0.5f*mod+0.5f*v.fmFbState;
    float nf=std::max(0.0f,std::min(1.3f,20.0f*std::pow(std::max(0.0f,0.5f-(float)(fMod/SR)),4.0f)));
    float idxEnv=v.fmIndex*(0.3f+0.7f*(float)std::exp(-v.t*(double)v.fmIdxRate));
    float car=(float)std::sin(TWO_PI*v.phase+(double)(idxEnv*mod*nf));
    v.phase+=fCar/SR; v.phaseM+=fMod/SR;
    if(v.fmDrive>0){ car=(float)std::sin((double)car*(1.0+(double)v.fmDrive*4.0)); car=std::tanh(car*(1.0f+v.fmDrive*1.5f)); }
    float sig=car;
    if(v.fmNoise>0){ float n=noise(); v.lp+=0.5f*(n-v.lp); float hp=n-v.lp; sig=car*(1.0f-v.fmNoise)+hp*v.fmNoise; }
    if((v.lane==0||v.lane==2)&&v.t<0.0025) sig+=noise()*(v.lane==0?0.4f:0.3f)*(float)(1.0-v.t/0.0025);
    float out=sig*env; v.t+=1.0/SR; if(env<0.0008f) v.active=false; return out*v.amp;
}

static void writeWav(const std::string&fn,const std::vector<float>&x){
    FILE*f=fopen(fn.c_str(),"wb"); int n=(int)x.size(); int br=(int)SR*2;
    auto w32=[&](uint32_t v){fwrite(&v,4,1,f);}; auto w16=[&](uint16_t v){fwrite(&v,2,1,f);};
    fwrite("RIFF",1,4,f); w32(36+n*2); fwrite("WAVE",1,4,f); fwrite("fmt ",1,4,f);
    w32(16); w16(1); w16(1); w32((uint32_t)SR); w32(br); w16(2); w16(16);
    fwrite("data",1,4,f); w32(n*2);
    for(float s:x){ int v=(int)std::lround(std::max(-1.f,std::min(1.f,s))*32767); w16((uint16_t)v); }
    fclose(f);
}

int main(){
    const char* nm[8]={"kick","snare","tom","rim","clap","chat","ohat","cowbell"};
    // Per voice: 4 hits = clean, FM, metallic, distorted
    for(int l=0;l<8;l++){
        std::vector<float> buf; Voice v;
        struct S{float fm,met,drv;}; S sets[4]={{0,0,0},{6,0,0},{3,8,0},{4,6,7}};
        if(l==4){ S c[4]={{0,0,0},{10,0,0},{5,9,0},{8,5,6}}; for(int s=0;s<4;s++) sets[s]=c[s]; } // clap: 1 / crowd / slow / wild
        double dur=(l==4)?1.4:0.55;
        for(int s=0;s<4;s++){
            trig(v,l,sets[s].fm,sets[s].met,sets[s].drv);
            for(int i=0;i<(int)(dur*SR);i++) buf.push_back(render(v)*0.8f);
        }
        writeWav(std::string("/tmp/fm_")+nm[l]+".wav",buf);
    }
    // Full-kit groove: a 2-bar pattern mixing clean + a metallic/distorted variant
    { std::vector<float> mix((int)(4.0*SR),0.0f); Voice vs[16]; int nv=0;
      auto hit=[&](int lane,double tsec,float fm,float met,float drv,float vel){
          Voice v; trig(v,lane,fm,met,drv); v.amp=vel; int off=(int)(tsec*SR);
          for(int i=0;i<(int)(0.6*SR)&&off+i<(int)mix.size();i++) mix[off+i]+=render(v); (void)nv;(void)vs; };
      double step=0.125; // 16th at 120bpm
      for(int bar=0;bar<2;bar++){ double b=bar*2.0;
        float met = bar==1? 7.f:0.f, drv = bar==1? 5.f:0.f, fm = bar==1? 5.f:0.f;
        for(int s=0;s<16;s++){ double t=b+s*step;
          if(s%4==0) hit(0,t,fm,met,drv,0.9f);               // kick 1/4
          if(s==4||s==12) hit(1,t,fm,met,drv,0.8f);          // snare backbeat
          hit(5,t,fm,met,drv,s%2? 0.35f:0.5f);               // hats 8ths
          if(s==14) hit(6,t,fm,met,drv,0.5f);                // open hat
          if(bar==1&&s==10) hit(7,t,fm,met,drv,0.6f);        // cowbell accent
        } }
      for(float&s:mix) s=std::tanh(s*0.9f);
      writeWav("/tmp/fm_groove.wav",mix);
    }
    // MODULATION demo: cowbell with METAL moved PER HIT - first by Sample&Hold (random each hit), then by a Sine sweep
    { std::vector<float> buf;
      for(int h=0;h<8;h++){ Voice v; float metal=(rngE()/4294967295.0f)*10.0f; trig(v,7,3.0f,metal,0.0f); v.amp=0.9f;
        for(int i=0;i<(int)(0.33*SR);i++) buf.push_back(render(v)*0.85f); }
      for(int i=0;i<(int)(0.25*SR);i++) buf.push_back(0.0f);
      for(int h=0;h<8;h++){ Voice v; float metal=5.0f+4.5f*std::sin(h*0.8f); trig(v,7,3.0f,metal,0.0f); v.amp=0.9f;
        for(int i=0;i<(int)(0.33*SR);i++) buf.push_back(render(v)*0.85f); }
      writeWav("/tmp/fm_mod.wav",buf);
    }
    printf("done\n"); return 0;
}
