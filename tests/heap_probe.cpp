// Linux glibc-only test interposer. Never linked into the shipped VST3.
#include "heap_probe.h"
#include <cstdlib>
#include <cerrno>
#include <cstddef>
#include <limits>
#include <new>
#include <malloc.h>
#include <unistd.h>
#include <features.h>
#if !defined(__GLIBC__)
#error Heap probe requires glibc
#endif
extern "C" {
void* __libc_malloc(size_t) noexcept;
void* __libc_calloc(size_t,size_t) noexcept;
void* __libc_realloc(void*,size_t) noexcept;
void* __libc_memalign(size_t,size_t) noexcept;
void __libc_free(void*) noexcept;
}
namespace {
thread_local bool active=false;
thread_local heapProbe::Counts counts{};
void alloc() noexcept {if(active)++counts.allocations;}
void freed(void* p) noexcept {if(active&&p)++counts.frees;}
bool power2(size_t n) noexcept {return n && !(n&(n-1));}
}
extern "C" void* malloc(size_t n) noexcept {alloc();return __libc_malloc(n);}
extern "C" void* calloc(size_t n,size_t s) noexcept {alloc();return __libc_calloc(n,s);}
extern "C" void* realloc(void* p,size_t n) noexcept {alloc();return __libc_realloc(p,n);}
extern "C" void* reallocarray(void* p,size_t n,size_t s) noexcept {alloc();if(s&&n>SIZE_MAX/s){errno=ENOMEM;return nullptr;}return __libc_realloc(p,n*s);}
extern "C" void free(void* p) noexcept {freed(p);__libc_free(p);}
extern "C" void* memalign(size_t a,size_t n) noexcept {alloc();return __libc_memalign(a,n);}
extern "C" void* aligned_alloc(size_t a,size_t n) noexcept {alloc();if(!power2(a)||n%a){errno=EINVAL;return nullptr;}return __libc_memalign(a,n);}
extern "C" int posix_memalign(void** p,size_t a,size_t n) noexcept {alloc();if(a<sizeof(void*)||!power2(a))return EINVAL;if(void* q=__libc_memalign(a,n)){*p=q;return 0;}return ENOMEM;}
extern "C" void* valloc(size_t n) noexcept {alloc();return __libc_memalign(size_t(sysconf(_SC_PAGESIZE)),n);}
extern "C" void* pvalloc(size_t n) noexcept {alloc();const size_t a=size_t(sysconf(_SC_PAGESIZE));if(n>SIZE_MAX-(a-1)){errno=ENOMEM;return nullptr;}return __libc_memalign(a,n?(n+a-1)&~(a-1):a);}
namespace heapProbe {
void start() noexcept {counts={};active=true;}
Counts stop() noexcept {active=false;return counts;}
// Volatile indirect calls prevent compiler removal of matched heap calls.
bool selfTest() noexcept {
    void* (*volatile m)(size_t)=malloc;void* (*volatile c)(size_t,size_t)=calloc;
    void* (*volatile r)(void*,size_t)=realloc;void* (*volatile ra)(void*,size_t,size_t)=reallocarray;
    void* (*volatile a)(size_t,size_t)=aligned_alloc;void* (*volatile ma)(size_t,size_t)=memalign;
    int (*volatile pa)(void**,size_t,size_t)=posix_memalign;
    void* (*volatile v)(size_t)=valloc;void* (*volatile pv)(size_t)=pvalloc;
    void (*volatile f)(void*)=free;
    start();auto* p=m(64);p=r(p,128);p=ra(p,2,128);f(p);f(c(4,16));f(a(64,128));f(ma(64,128));void* q=nullptr;const int status=pa(&q,64,128);f(q);f(v(64));f(pv(64));
    void* (*volatile an)(size_t,std::align_val_t)=::operator new;void (*volatile ad)(void*,std::align_val_t) noexcept=::operator delete;
    ad(an(128,std::align_val_t(64)),std::align_val_t(64));
    auto result=stop();return status==0&&result.allocations==10&&result.frees==8;
}
}
