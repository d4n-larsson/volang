#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <time.h>
#include <poll.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/resource.h>
static int fd;
static void rd(void*p,long n){char*q=p;while(n){long k=read(fd,q,n);if(k<=0){perror("read");exit(1);}q+=k;n-=k;}}
static void wr(const void*p,long n){const char*q=p;while(n){long k=write(fd,q,n);if(k<=0){perror("write");exit(1);}q+=k;n-=k;}}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
static double cpu(void){struct rusage r;getrusage(RUSAGE_SELF,&r);return r.ru_utime.tv_sec*1e3+r.ru_utime.tv_usec/1e3+r.ru_stime.tv_sec*1e3+r.ru_stime.tv_usec/1e3;}
static void draw(int64_t*c,int W,int H,const int64_t*s,int w,int h,int x,int y){
  for(int j=0;j<h;j++){ if(y+j<0||y+j>=H)continue; for(int i=0;i<w;i++){ if(x+i<0||x+i>=W)continue;
    uint32_t p=(uint32_t)s[j*w+i],a=p>>24; int64_t*d=c+(y+j)*W+x+i; if(!a)continue; if(a==255){*d=p;continue;}
    uint32_t q=(uint32_t)*d,o=0xff000000; for(int k=0;k<24;k+=8){uint32_t v=(((p>>k)&255)*a+((q>>k)&255)*(255-a)+127)/255;o|=v<<k;} *d=o; }}}
int main(int ac,char**av){
  int W=atoi(av[2]),H=atoi(av[3]),S=atoi(av[4]),F=atoi(av[5]),alpha=atoi(av[6]);
  struct sockaddr_un a={AF_UNIX}; sprintf(a.sun_path,"/tmp/.X11-unix/X%s",av[1]);
  fd=socket(AF_UNIX,SOCK_STREAM,0); if(connect(fd,(void*)&a,sizeof a)){perror("connect");return 1;}
  uint8_t h[12]={'l',0,11,0}; wr(h,12); uint8_t r[8]; rd(r,8); long n=(r[6]|r[7]<<8)*4; uint8_t*b=malloc(n); rd(b,n);
  printf("status %d setup %ld bytes maxreq %d words\n",r[0],n,b[18]|b[19]<<8);
  uint32_t base=*(uint32_t*)(b+4); int vl=b[16]|b[17]<<8,nf=b[21]; uint8_t*sc=b+32+((vl+3)&~3)+8*nf; uint32_t root=*(uint32_t*)sc,vis=*(uint32_t*)(sc+32); int depth=sc[38];
  printf("depth %d image order %d\n",depth,b[22]);
  uint32_t win=base|1,gc=base|2;
  {uint32_t q[9]={1|0<<8|(9u<<16),win,root,0,(W*S)|(H*S)<<16,0|1<<16,0,0x800,0}; q[8]=0x8000|1; q[6]=0; /*bw 0,class*/ wr(q,36);}
  {uint32_t q[2]={8|2u<<16,win};wr(q,8);} {uint32_t q[4]={55|4u<<16,gc,win,0};wr(q,16);}
  int64_t*c=malloc(8L*W*H),*sp=malloc(8*1024); for(int i=0;i<1024;i++)sp[i]=((i%7)?(alpha?0x80:0xff):0)*0x1000000LL|i*77;
  long ow=W*S,oh=H*S; uint32_t*out=malloc(4*ow*oh); long maxrow=(262140-24)/(ow*4); 
  double tc=0,td=0,ts=0,tw=0,t0=now(),c0=cpu();
  for(int f=0;f<F;f++){
    double t=now(); for(long i=0;i<(long)W*H;i++)c[i]=0xff202040; for(int k=0;k<200;k++)draw(c,W,H,sp,32,32,(k*37+f)%(W-16),(k*53)%(H-16));
    double t1=now(); td+=t1-t;
    for(int y=0;y<H;y++){uint32_t*o=out+(long)y*S*ow; if(S==1)for(int x=0;x<W;x++)o[x]=(uint32_t)c[y*W+x]; else if(S==2)for(int x=0;x<W;x++)o[2*x]=o[2*x+1]=(uint32_t)c[y*W+x]; else for(int x=0;x<W;x++)for(int k=0;k<S;k++)o[x*S+k]=(uint32_t)c[y*W+x];
      for(int k=1;k<S;k++)memcpy(o+k*ow,o,ow*4);}
    double t2=now(); ts+=t2-t1;
    for(long y=0;y<oh;y+=maxrow){long rows=oh-y<maxrow?oh-y:maxrow; uint32_t q[6]={72|2<<8|(uint32_t)(6+rows*ow)<<16,win,gc,(uint32_t)(ow|rows<<16),(uint32_t)(y<<16),(uint32_t)depth<<8}; wr(q,24);wr(out+y*ow,rows*ow*4);}
    uint32_t q=43|1u<<16;wr(&q,4); uint8_t e[32]; do{rd(e,32);if(e[0]==0)printf("X error %d op %d\n",e[1],e[10]);}while(e[0]!=1);
    tw+=now()-t2;
    double next=t0+(f+1)*1000./60; double w=next-now(); if(ac>7&&w>0)usleep(w*1000);
  }
  double wall=now()-t0; printf("%dx%d x%d alpha%d: draw %.2f scale %.2f send+sync %.2f ms/frame; cpu %.2f ms/frame = %.0f%% of a core at 60 fps; %.1f fps\n",W,H,S,alpha,td/F,ts/F,tw/F,(cpu()-c0)/F,(cpu()-c0)/F*6,F*1000/wall);
}
