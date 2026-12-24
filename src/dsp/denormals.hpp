#pragma once

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace eightbus {

// Tiny leftover numbers are very slow to compute with, so treat them as zero.
class FlushDenormals {
public:
#if defined(__SSE__)
    FlushDenormals() : saved_(_mm_getcsr()) { _mm_setcsr(saved_ | 0x8040); }
    ~FlushDenormals() { _mm_setcsr(saved_); }

private:
    unsigned saved_;
#else
    FlushDenormals() {}
    ~FlushDenormals() {}
#endif
};

}  // namespace eightbus
