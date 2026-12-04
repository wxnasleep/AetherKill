#pragma once
#include <Windows.h>

namespace ak {
// std::mutex built with a recent STL requires a recent msvcp140.dll; some game folders ship
// an old one (Amazing Online has 14.0) and crash inside _Mtx_lock. SRWLOCK has no such dependency.
struct Lock {
    SRWLOCK lock_=SRWLOCK_INIT;
    void lock() {AcquireSRWLockExclusive(&lock_);}
    void unlock() {ReleaseSRWLockExclusive(&lock_);}
};
}
