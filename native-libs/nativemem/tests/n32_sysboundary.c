#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#define E extern
E int irix_open(const char*,int,...),irix_fcntl(int,int,...),irix_waitpid(int,int*,int),irix_sigemptyset(uint32_t*),irix_sigaddset(uint32_t*,int),irix_sigprocmask(int,uint32_t*,uint32_t*),irix_sigaction(int,void*,void*),irix_kill(int,int),irix_uname(char*);
E int irix_socket(int,int,int),irix_bind(int,void*,int),irix_getsockname(int,void*,int*),irix_connect(int,void*,int),irix_accept(int,void*,int*),irix_getsockopt(int,int,int,void*,int*),irix_setsockopt(int,int,int,void*,int),listen(int,int);
E uint32_t irix_inet_addr(const char*); E char*irix_inet_ntoa(uint64_t); E void*irix_gethostbyname(const char*),*irix_getservbyname(const char*,const char*);
static volatile int got; static void h(int s){got=s;}
struct sin{uint16_t f,p;uint32_t a;uint32_t z[2];};
#define T(x) printf("%-4s %s\n",(x)?"ok":"BAD",#x)
int main(void){char p[]="/tmp/sysXXXXXX";int fd=mkstemp(p),st,k;unlink(p);
 fd=irix_open(p,0x100|1|0x400,0600); T(fd>=0); T(irix_open(p,0x100|1|0x400,0600)<0); T(irix_fcntl(fd,3)==1); irix_fcntl(fd,4,0x80|8); T(irix_fcntl(fd,3)==(1|0x80|8)); unlink(p);
 k=fork(); if(!k){sleep(1);_exit(3);} T(irix_waitpid(k,&st,0100)==0); T(irix_waitpid(k,&st,0)==k&&st==0x300);
 k=fork(); if(!k){pause();_exit(0);} irix_kill(k,16); T(irix_waitpid(k,&st,0)==k&&(st&0177)==16);
 {struct{uint32_t s[4],guard;}a;uint32_t o[4];a.guard=77;irix_sigemptyset(a.s);T(a.guard==77);irix_sigaddset(a.s,18);irix_sigprocmask(1,a.s,0);irix_sigprocmask(3,0,o);T(o[0]==1u<<17&&!o[1]);irix_sigprocmask(2,a.s,0);}
 {struct{int f;void(*fn)(int);uint32_t m[4];int r[2];}a={4,h},o;irix_sigaction(17,&a,0);irix_kill(getpid(),17);T(got==17);irix_sigaction(17,0,&o);T(o.fn==h&&o.f==4);}
 {static char u[1285];irix_uname(u);T(!strcmp(u,"Linux")&&u[257]);}
 {struct sin a={2,0,0x7f000001},b,c;int n=16,v,l=irix_socket(2,2,0),s,q; T(irix_bind(l,&a,16)==0);T(irix_getsockname(l,&b,&n)==0&&b.a==0x7f000001&&b.p>1024);listen(l,1);s=irix_socket(2,2,0);T(irix_connect(s,&b,16)==0);n=16;q=irix_accept(l,&c,&n);T(q>=0&&c.a==0x7f000001);
  v=0;n=4;irix_getsockopt(s,0xffff,0x1008,&v,&n);T(v==2);v=1;T(irix_setsockopt(s,0xffff,4,&v,4)==0);}
 T(irix_inet_addr("127.0.0.1")==0x7f000001);T(!strcmp(irix_inet_ntoa(0x7f00000100000000ull),"127.0.0.1"));
 {struct{char*n,**al;int t,l;uint32_t**a;}*e=irix_gethostbyname("localhost");T(e&&e->a[0][0]==0x7f000001);}
 {struct{char*n,**a;int p;char*pr;}*e=irix_getservbyname("ssh","tcp");T(e&&e->p==22);}
 return 0;}
