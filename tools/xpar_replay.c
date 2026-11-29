/* Replay a dumped token list: phase-2 cost estimate (match copies only). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static inline void cm(uint8_t *o, size_t dist, size_t len){
  const uint8_t *s=o-dist;
  if(dist>=len) memcpy(o,s,len); else if(dist>=16){ size_t k=0; for(;k+16<=len;k+=16) memcpy(o+k,s+k,16); for(;k<len;k++) o[k]=s[k]; }
  else for(size_t k=0;k<len;k++) o[k]=s[k];
}
int main(int c,char**v){
  FILE*f=fopen(v[1],"rb"); fseek(f,0,2); long n=ftell(f); rewind(f);
  uint8_t*src=malloc(n+64); fread(src,1,n,f); fclose(f);
  f=fopen(v[2],"rb"); fseek(f,0,2); long tn=ftell(f)/12; rewind(f);
  uint32_t*t=malloc(tn*12); fread(t,12,tn,f); fclose(f);
  uint8_t*o=malloc(n+64); memcpy(o,src,n);
  long nm=0; for(long i=0;i<tn;i++) if(t[3*i+1]) nm++;
  for(int mode=0;mode<2;mode++){
    double best=1e9;
    for(int r=0;r<5;r++){
      if(mode) memset(o,0,n);
      double t0=now(); size_t p=0;
      for(long i=0;i<tn;i++){
        uint32_t ll=t[3*i],ml=t[3*i+1],d=t[3*i+2];
        if(mode){ for(size_t k=0;k<ll;k+=16) memcpy(o+p+k,src+p+k,16); }
        p+=ll; if(ml){ cm(o+p,d,ml); p+=ml; }
      }
      double dt=now()-t0; if(dt<best)best=dt;
      if(p!=(size_t)n){fprintf(stderr,"size mismatch %zu %ld\n",p,n);}
    }
    printf("%s mode=%s %.3f s  %.0f MB/s  matches=%ld ok=%d\n",v[1],mode?"lits+matches":"matches",best,n/best/1e6,nm,memcmp(o,src,n)==0);
  }
}
