#include "engine/rt_guard.hpp"

#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>

namespace eightbus {
constinit thread_local int rtDepth = 0;
}

namespace {
void check(const char* what) {
    if (eightbus::rtDepth == 0) return;
    eightbus::rtDepth = 0;
    const char* prefix = "rt_check: the audio thread called ";
    [[maybe_unused]] auto a = write(2, prefix, strlen(prefix));
    [[maybe_unused]] auto b = write(2, what, strlen(what));
    [[maybe_unused]] auto c = write(2, "\n", 1);
    abort();
}
}  // namespace

extern "C" {
void* __libc_malloc(size_t);
void* __libc_calloc(size_t, size_t);
void* __libc_realloc(void*, size_t);
void __libc_free(void*);

void* malloc(size_t n) {
    check("malloc");
    return __libc_malloc(n);
}
void* calloc(size_t n, size_t m) {
    check("calloc");
    return __libc_calloc(n, m);
}
void* realloc(void* p, size_t n) {
    check("realloc");
    return __libc_realloc(p, n);
}
void free(void* p) {
    check("free");
    __libc_free(p);
}
int pthread_mutex_lock(pthread_mutex_t* mutex) {
    using Fn = int (*)(pthread_mutex_t*);
    static Fn real = nullptr;
    check("pthread_mutex_lock");
    if (!real) real = reinterpret_cast<Fn>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
    return real(mutex);
}
}
