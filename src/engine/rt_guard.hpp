// Marks code that runs on the audio thread. In rt_check builds, allocating,
// freeing or locking a mutex inside the marked scope aborts the program.
#pragma once

namespace eightbus {

#ifdef EIGHTBUS_RT_CHECK
extern thread_local int rtDepth;
struct RtScope {
    RtScope() { ++rtDepth; }
    ~RtScope() { --rtDepth; }
    RtScope(const RtScope&) = delete;
    RtScope& operator=(const RtScope&) = delete;
};
#else
struct RtScope {
    RtScope() {}
    ~RtScope() {}
};
#endif

}  // namespace eightbus
