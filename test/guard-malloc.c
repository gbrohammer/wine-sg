#define _GNU_SOURCE
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <execinfo.h>
#include <signal.h>
#include <sys/syscall.h>
/* A guard allocator to preload into Wine: every block has guard bytes behind it, freed blocks are
 * poisoned and kept for a while, and both are checked. What it finds it prints with the stacks of the
 * allocation and of the free ("HG:"), and it ends the process. GUARD_MB: how much freed memory to keep.
 * Build: cc -O2 -g -shared -fPIC -o guard-malloc.so guard-malloc.c */
extern void *__libc_malloc(size_t); extern void __libc_free(void *); extern void *__libc_memalign(size_t, size_t);
#define N 14
#define LIVE 0x4c49564547554152ull
#define DEAD 0x4445414447554152ull
struct hd { void *raw; size_t size; void *a[N], *f[N]; struct hd *next; uint32_t atid, ftid; uint64_t magic; uint64_t pre; };
_Static_assert(sizeof(struct hd) % 16 == 0, "");
#define PAT 0xfbfbfbfbfbfbfbfbull
#define TAIL 32
static __thread int in; static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER; static struct hd *qh, *qt; static size_t qs; static int ready; static size_t quarantine = 256ull << 20;
static void out(const char *s){ (void)!write(2, s, strlen(s)); }
static void st(const char *t, void **p){ int n=0; while(n<N&&p[n])n++; out(t); backtrace_symbols_fd(p,n,2); }
static void grab(void **p){ memset(p,0,N*sizeof(*p)); if(!ready||in)return; in=1; void *b[N+2]; int n=backtrace(b,N+2); for(int i=2;i<n;i++)p[i-2]=b[i]; in=0; }
static void report(const char *w, struct hd *h){ static int once; if(__sync_lock_test_and_set(&once,1)) for(;;) pause(); in=1; char b[200]; snprintf(b,sizeof b,"\nHG: %s block %p size %zu pid %d tid %ld alloc-tid %u free-tid %u\n",w,(void*)(h+1),h->size,getpid(),(long)syscall(SYS_gettid),h->atid,h->ftid); out(b);
  void *n[N+2]={0}; backtrace(n,N); st("HG now:\n",n); st("HG allocated:\n",h->a); st("HG freed:\n",h->f); uint64_t *q=(uint64_t*)(h+1); size_t m=h->size/8; if(m>24)m=24; for(size_t i=0;i<m;i++){snprintf(b,sizeof b," %016lx%s",q[i],i%4==3?"\n":"");out(b);} out("\nHG end\n"); _exit(86); }
static void *mk(size_t al,size_t n){ if(n>(1ull<<46)){errno=ENOMEM;return 0;} if(al<16)al=16; size_t off=(sizeof(struct hd)+al-1)&~(al-1); char *r=al==16?__libc_malloc(off+n+TAIL):__libc_memalign(al,off+n+TAIL); if(!r)return 0; struct hd *h=(struct hd*)(r+off)-1; h->raw=r;h->size=n;h->next=0;h->ftid=0;h->atid=syscall(SYS_gettid);grab(h->a);memset(h->f,0,sizeof h->f);h->pre=PAT;h->magic=LIVE;memset(r+off+n,0xfb,TAIL);return h+1; }
static void chk(struct hd *h,const char *w){ if(h->pre!=PAT) report("underflow",h); unsigned char *t=(unsigned char*)(h+1)+h->size; for(int i=0;i<TAIL;i++) if(t[i]!=0xfb) report(w,h); }
void *malloc(size_t n){ return mk(16,n); }
void *calloc(size_t a,size_t b){ size_t n; if(__builtin_mul_overflow(a,b,&n)){errno=ENOMEM;return 0;} void *p=mk(16,n); if(p)memset(p,0,n); return p; }
void free(void *p){ if(!p)return; int e=errno; struct hd *h=(struct hd*)p-1; if(h->magic==DEAD) report("DOUBLE FREE",h); if(h->magic!=LIVE){ struct hd z={0}; z.size=0; report("free of a bad pointer",&z);} chk(h,"overflow (seen at free)");
  h->magic=DEAD; h->ftid=syscall(SYS_gettid); grab(h->f); memset(p,0xdf,h->size<4096?h->size:4096);
  pthread_mutex_lock(&mx); if(qt)qt->next=h; else qh=h; qt=h; qs+=h->size+sizeof(*h); struct hd *o=0; if(qs>(quarantine)){o=qh;qh=o->next;if(!qh)qt=0;qs-=o->size+sizeof(*o);} struct hd *o2=0; if(qs>(quarantine)&&qh){o2=qh;qh=o2->next;if(!qh)qt=0;qs-=o2->size+sizeof(*o2);} pthread_mutex_unlock(&mx);
  for(int k=0;k<2;k++){ struct hd *x=k?o2:o; if(!x)continue; unsigned char *c=(void*)(x+1); size_t m=x->size<4096?x->size:4096; for(size_t i=0;i<m;i++) if(c[i]!=0xdf) report("WRITE AFTER FREE",x); chk(x,"overflow after free"); x->magic=0; __libc_free(x->raw);} errno=e; }
void *realloc(void *p,size_t n){ if(!p)return malloc(n); if(!n){free(p);return 0;} struct hd *h=(struct hd*)p-1; if(h->magic==DEAD)report("REALLOC AFTER FREE",h); void *q=malloc(n); if(!q)return 0; memcpy(q,p,h->size<n?h->size:n); free(p); return q; }
void *reallocarray(void *p,size_t a,size_t b){ size_t n; if(__builtin_mul_overflow(a,b,&n)){errno=ENOMEM;return 0;} return realloc(p,n); }
void *memalign(size_t a,size_t n){ return mk(a,n); } void *aligned_alloc(size_t a,size_t n){ return mk(a,n); }
int posix_memalign(void **o,size_t a,size_t n){ void *p=mk(a,n); if(!p)return ENOMEM; *o=p; return 0; }
void *valloc(size_t n){ return mk(4096,n); } size_t malloc_usable_size(void *p){ return p?((struct hd*)p-1)->size:0; }
__attribute__((constructor)) static void init(void){ const char *e=getenv("GUARD_MB"); if(e) quarantine=strtoul(e,0,10)<<20; void *b[4]; in=1; backtrace(b,4); in=0; ready=1; }
