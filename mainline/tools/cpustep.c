// Step the CPUs through all cpufreq operating points (userspace governor) and
// check each one: real speed (a dependent add takes one cycle on the A53),
// voltages, temperature, and that four threads compute the right results.
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <glob.h>
#include <unistd.h>
#define P "/sys/devices/system/cpu/cpufreq/policy0/"
static char *rd(const char *p){static char b[4][512];static int k;char*s=b[k=(k+1)%4];FILE*f=fopen(p,"r");s[0]=0;if(f){if(!fgets(s,512,f))s[0]=0;fclose(f);}s[strcspn(s,"\n")]=0;return s;}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static double secs=0.4;
static uint32_t buf[4][65536];
struct r{double mhz;uint64_t sum;int n;};
static uint64_t work(int c){uint64_t h=1469598103934665603ull;uint32_t x=12345;double d=1.0;
 for(int i=0;i<65536;i++){x=x*1664525u+1013904223u;buf[c][i]=x;}
 for(int i=0;i<65536;i++){h=(h^buf[c][i])*1099511628211ull;d=d*1.0000001+buf[c][i]*1e-12;}
 uint64_t u;memcpy(&u,&d,8);return h^u;}
static uint64_t want;
static void *th(void*a){long c=(long)a;cpu_set_t s;CPU_ZERO(&s);CPU_SET(c,&s);sched_setaffinity(0,sizeof s,&s);struct r*r=calloc(1,sizeof*r);
 double t=now();uint64_t n=20000000,x=n;__asm__ volatile("1: subs %0,%0,#1\n add x9,x9,#1\n add x9,x9,#1\n add x9,x9,#1\n add x9,x9,#1\n add x9,x9,#1\n add x9,x9,#1\n add x9,x9,#1\n b.ne 1b":"+r"(x)::"x9","cc");
 r->mhz=n*7/(now()-t)/1e6;double e=now()+secs;while(now()<e){r->n++;if(work(c)!=want)r->sum++;}return r;}
int main(int c,char**v){if(c>1)secs=atof(v[1]);want=work(0);glob_t g;char vp[256]="",vs[256]="",tz[256]="";
 glob("/sys/class/regulator/regulator.*",0,0,&g);for(size_t i=0;i<g.gl_pathc;i++){char p[300];snprintf(p,300,"%s/name",g.gl_pathv[i]);char*n=rd(p);if(!strcmp(n,"vproc"))snprintf(vp,256,"%s/microvolts",g.gl_pathv[i]);if(!strcmp(n,"vsram-proc"))snprintf(vs,256,"%s/microvolts",g.gl_pathv[i]);}
 glob("/sys/class/thermal/thermal_zone*",0,0,&g);for(size_t i=0;i<g.gl_pathc;i++){char p[300];snprintf(p,300,"%s/type",g.gl_pathv[i]);if(!strcmp(rd(p),"cpu-thermal"))snprintf(tz,256,"%s/temp",g.gl_pathv[i]);}
 char l[512];strcpy(l,rd(P "scaling_available_frequencies"));int bad=0;
 for(char*q=strtok(l," ");q;q=strtok(0," ")){FILE*f=fopen(P "scaling_setspeed","w");if(!f||fprintf(f,"%s",q)<0||fclose(f)){perror("setspeed");return 1;}
  pthread_t t[4];struct r*r;double lo=1e9;int e=0,n=0;for(long i=0;i<4;i++)pthread_create(t+i,0,th,(void*)i);
  for(int i=0;i<4;i++){pthread_join(t[i],(void**)&r);if(r->mhz<lo)lo=r->mhz;e+=r->sum;n+=r->n;}
  printf("%7s kHz  measured >= %4.0f MHz  vproc %s vsram %s  temp %s  %d rounds, %d wrong\n",q,lo,rd(vp),rd(vs),rd(tz),n,e);fflush(stdout);bad+=e;}
 return bad!=0;}
