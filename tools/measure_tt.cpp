// measure_tt.cpp - measure a Technics turntable photo so the DIGILORD vinyl deck can be traced
// from real numbers instead of guesses. Reads a binary PPM (P6); reports pixels + deck-normalised.
//   g++ -O2 -o measure_tt tools/measure_tt.cpp && ./measure_tt /tmp/tt.ppm
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <algorithm>

struct Img { int w=0,h=0; std::vector<unsigned char> p;
    int gray(int x,int y) const { const unsigned char* q=&p[(size_t)(y*w+x)*3]; return (q[0]+q[1]+q[2])/3; }
    int warm(int x,int y) const { const unsigned char* q=&p[(size_t)(y*w+x)*3]; return (int)q[0]-(int)q[2]; } // R-B
    int sat (int x,int y) const { const unsigned char* q=&p[(size_t)(y*w+x)*3];
        int mx=std::max({q[0],q[1],q[2]}), mn=std::min({q[0],q[1],q[2]}); return mx-mn; } };

static bool loadPPM (const char* fn, Img& im) {
    FILE* f=fopen(fn,"rb"); if(!f){perror("open");return false;}
    char m[3]={0}; if(fscanf(f,"%2s",m)!=1||m[0]!='P'||m[1]!='6'){fclose(f);return false;}
    int mv; if(fscanf(f,"%d %d %d",&im.w,&im.h,&mv)!=3){fclose(f);return false;}
    fgetc(f); im.p.resize((size_t)im.w*im.h*3);
    size_t got=fread(im.p.data(),1,im.p.size(),f); fclose(f); return got==im.p.size();
}

int main(int argc,char**argv){
    const char* fn = argc>1?argv[1]:"/tmp/tt.ppm";
    Img im; if(!loadPPM(fn,im)){fprintf(stderr,"load failed\n");return 1;}
    printf("image %dx%d\n", im.w, im.h);

    // ---- PLATTER via BOUNDED HOUGH CIRCLE: the strobe ring is a true circle, so score each candidate
    //      (cx,cy) by the tallest spike in its distance histogram. A solid blob (the arm) can't beat a
    //      full ring of ~thousands of dots sharing one radius. ----
    std::vector<int> bx,by;
    for(int y=650;y<1980;y++) for(int x=200;x<1600;x++) if(im.gray(x,y)>205){ bx.push_back(x); by.push_back(y); }
    double cx=877,cy=1310,R=600; long best=-1;
    for(int Cy=1120;Cy<=1520;Cy+=12) for(int Cx=640;Cx<=1120;Cx+=12){
        const int NB=170; std::vector<long> h(NB,0);                 // 4px bins
        for(size_t i=0;i<bx.size();i++){ int b=(int)(hypot(bx[i]-Cx,by[i]-Cy)/4); if(b>=0&&b<NB)h[b]++; }
        for(int b=120;b<=175&&b<NB;b++){ long s=h[b]+h[b-1]+h[b+1<NB?b+1:b]; // radius 480..700, 3-bin window
            if(s>best){ best=s; cx=Cx; cy=Cy; R=b*4.0+2.0; } }
    }
    printf("platter     centre=(%.0f,%.0f) R=%.0f  (ring votes=%ld)\n", cx,cy,R,best);

    // ---- DECK PLATE edges: scan OUTWARD from the platter centre (starts inside the matte-black deck);
    //      stop where a sustained lighter/warmer run (wood/shelf) begins. ----
    auto sur=[&](int x,int y){ if(x<0||y<0||x>=im.w||y>=im.h) return true; return im.gray(x,y)>95 || im.warm(x,y)>42; };
    auto scan=[&](int sx,int sy,int dx,int dy){ int x=sx,y=sy;
        for(int s=0;s<1500;s++){ int c=0; for(int k=6;k<22;k++) if(sur(x+dx*k,y+dy*k)) c++; if(c>=14) break; x+=dx; y+=dy; }
        return dx?x:y; };
    int dl=scan((int)cx,(int)cy,-1,0);
    int dr=scan((int)cx,(int)cy, 1,0);
    int dt=scan((int)(cx-0.15*R),(int)(cy-0.1*R),0,-1);
    int dw=dr-dl; int db=dt+(int)std::round(dw*1.28);
    printf("deck plate  left=%d right=%d top=%d  w=%d  bottom(1.28)=%d  h=%d\n", dl,dr,dt,dw,db,db-dt);

    // ---- LABEL: colourful disc at the centre; radius = 95th-percentile saturated distance within 0.5R ----
    std::vector<double> ld;
    for(int y=(int)(cy-0.5*R);y<(int)(cy+0.5*R);y++) for(int x=(int)(cx-0.5*R);x<(int)(cx+0.5*R);x++){
        if(x<0||y<0||x>=im.w||y>=im.h) continue; double d=hypot(x-cx,y-cy);
        if(d<0.5*R && im.sat(x,y)>70) ld.push_back(d); }
    std::sort(ld.begin(),ld.end()); double lr = ld.empty()?0:ld[(size_t)(ld.size()*0.95)];
    printf("label       radius=%.0f\n", lr);

    // ---- normalised report (0..1 across the plate), radii as fraction of plate WIDTH / platter R ----
    auto nx=[&](double x){return (x-dl)/dw;}; auto ny=[&](double y){return (y-dt)/(db-dt);};
    printf("\n--- normalised to deck plate (x:[%d,%d] w=%d  y:[%d,%d] h=%d) ---\n", dl,dr,dw,dt,db,db-dt);
    printf("platter centre  (%.3f, %.3f)   R = %.3f W\n", nx(cx),ny(cy), R/dw);
    printf("label radius    %.3f of platter R\n", lr/R);
    printf("(real SL-1210 spec check: platter dia 332 / deck width 353 = 0.941  -> R = 0.470 W)\n");
    return 0;
}
