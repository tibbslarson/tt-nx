// tt-nx (2026-11-26): the guest wait profile (xobject.cpp): every guest wait timed per guest thread and call site.
#pragma once

#include <chrono>
#include <cstdint>

namespace rex::system {

class GuestWaitScope {
 public:
  // kind: 0 wait, 1 signal-and-wait, 2 wait-multiple, 3 delay.
  explicit GuestWaitScope(uint32_t kind);
  ~GuestWaitScope();
  // tt-nx (2026-11-29, guest_wake_profile): the object whose signal ended this wait (for a wait for all of several,
  // the one signalled last), for the wake profile: who signalled it and how long after the signal this thread ran.
  void Woken(const void* object) { woken_ = object; }
  void WokenAll(const void* const* objects, uint32_t count);
  GuestWaitScope(const GuestWaitScope&) = delete;
  GuestWaitScope& operator=(const GuestWaitScope&) = delete;

 private:
  uint32_t kind_;
  uint32_t lr_ = 0, lr2_ = 0;
  const void* woken_ = nullptr;
  std::chrono::steady_clock::time_point start_;
};

}  // namespace rex::system

// Logs the profile since the last call and clears it (the app calls it every 10 s).
extern "C" void RexGuestWaitReport(double seconds, uint32_t frames);

namespace rex::system {
// tt-nx (2026-11-29, guest_wake_profile): an event set or a semaphore released by the current thread (xevent.cpp,
// xsemaphore.cpp). Free when the profile is off.
void NoteGuestSignal(const void* object, uint32_t handle);
}  // namespace rex::system
