// Kept separate from the Arduino shim because <windows.h> clashes with Arduino macros (e.g. INPUT).
#define NOMINMAX
#include <windows.h>

#include "host_runtime.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// Plain Sleep() has a granularity of ~15 ms, which is too coarse to poll the rotary encoder.
void host_sleep_us(uint32_t us) {
    static thread_local HANDLE timer = CreateWaitableTimerExW(
        nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer == nullptr) {
        Sleep(us < 1000 ? 1 : us / 1000);
        return;
    }
    LARGE_INTEGER due;
    due.QuadPart = -(LONGLONG)us * 10;
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    WaitForSingleObject(timer, INFINITE);
}
