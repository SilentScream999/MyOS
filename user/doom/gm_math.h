/* Freestanding math for the bounded SoundFont pitch/envelope/filter ranges.
 * GPL-2.0-or-later. Kept separate so host tests compare against libm. */
#ifndef DOOM_GM_MATH_H
#define DOOM_GM_MATH_H
#include <stdint.h>
static double gm_exp(double x){
    if(x<-708)return 0;if(x>709)x=709;
    int n=(int)(x*1.4426950408889634+(x>=0?.5:-.5));
    double r=x-n*.6931471805599453,term=1,sum=1;
    for(int i=1;i<=12;++i){term*=r/i;sum+=term;}
    union{uint64_t u;double d;}scale={(uint64_t)(n+1023)<<52};return sum*scale.d;
}
static double gm_log(double x){
    if(x<=0)return -708;
    union{double d;uint64_t u;}v={x};int n=(int)(v.u>>52)-1023;
    v.u=(v.u&UINT64_C(0xfffffffffffff))|(UINT64_C(1023)<<52);
    double z=(v.d-1)/(v.d+1),zz=z*z,term=z,sum=z;
    for(int k=3;k<=25;k+=2){term*=zz;sum+=term/k;}return n*.6931471805599453+2*sum;
}
static double gm_pow(double x,double y){return x>0?gm_exp(gm_log(x)*y):(y==0?1:0);}
static double gm_tan(double x){
    double xx=x*x,s=x,c=1,st=x,ct=1;
    for(int k=1;k<=10;++k){st*=-xx/((2*k)*(2*k+1));ct*=-xx/((2*k-1)*(2*k));s+=st;c+=ct;}return s/c;
}
static float gm_sqrt(float x){
    if(x<=0)return 0;
    // SSE square root is available on every x86-64 target supported by this OS.
    float out;__asm__("sqrtss %1,%0":"=x"(out):"x"(x));return out;
}
#endif
