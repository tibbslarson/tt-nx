/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2022 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <vector>

#include <rex/chrono/clock.h>
#include <rex/stream.h>
#include <rex/system/kernel_state.h>
#include <rex/system/util/string_utils.h>  // For TranslateAnsiStringAddress
#include <rex/system/xobject.h>
// #include <rex/kernel/xboxkrnl/private.h>  // TODO: JIT only
#include <rex/system/xenumerator.h>
#include <rex/system/xevent.h>
#include <rex/system/xfile.h>
#include <rex/system/xmodule.h>
#include <rex/system/xmutant.h>
#include <rex/system/xnotifylistener.h>
#include <rex/system/xsemaphore.h>
#include <rex/system/xsymboliclink.h>
#include <rex/system/xthread.h>
#include <rex/sys_counters.h>

#include "global_lock_spin.h"
#include "guest_wait_profile.h"  // tt-nx

#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <fmt/format.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/thread_state.h>
#include <rex/types.h>
#include <rex/cvar.h>
#include <unordered_map>

// tt-nx (2026-11-29): the wake profile (GuestWaitScope below).
REXCVAR_DEFINE_BOOL(guest_wake_profile, false, "Kernel",
                    "Wake profile of the guest waits: per waiting guest thread and per object that ended its waits "
                    "(the one signalled last, for a wait for all), which thread signalled it, the wait time and how "
                    "long after the signal the waiter ran (mean and max). One [wake] summary every 10 s with the "
                    "[waits] lines. Costs a lock per event set, semaphore release and wait. Read at start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace rex::system {

void ApplyGuestCoreLayoutAtWait();  // sa2-nx (2026-10-20): xthread.cpp, RexSetGuestThreadCoreLayout

XObject::XObject(Type type) : kernel_state_(nullptr), pointer_ref_count_(1), type_(type) {
  handles_.reserve(10);
}

XObject::XObject(KernelState* kernel_state, Type type)
    : kernel_state_(kernel_state),
      type_(type),
      pointer_ref_count_(1),
      guest_object_ptr_(0),
      allocated_guest_object_(false) {
  handles_.reserve(10);

  // TODO: Assert kernel_state != nullptr in this constructor.
  if (kernel_state) {
    kernel_state->object_table()->AddHandle(this, nullptr);
  }
}

XObject::~XObject() {
  // TODO: these are being asserted true... find out why
  // assert_true(handles_.empty());
  // assert_zero(pointer_ref_count_);

  if (allocated_guest_object_) {
    uint32_t ptr = guest_object_ptr_ - sizeof(X_OBJECT_HEADER);
    auto header = memory()->TranslateVirtual<X_OBJECT_HEADER*>(ptr);

    // Free the object creation info
    if (header->object_type_ptr) {
      memory()->SystemHeapFree(header->object_type_ptr);
    }

    memory()->SystemHeapFree(ptr);
  }
}

rex::Runtime* XObject::emulator() const {
  return kernel_state_->emulator_;
}
KernelState* XObject::kernel_state() const {
  return kernel_state_;
}
rex::memory::Memory* XObject::memory() const {
  return kernel_state_->memory();
}

XObject::Type XObject::type() const {
  return type_;
}

void XObject::RetainHandle() {
  kernel_state_->object_table()->RetainHandle(handles_[0]);
}

bool XObject::ReleaseHandle() {
  // FIXME: Return true when handle is actually released.
  return kernel_state_->object_table()->ReleaseHandle(handles_[0]) == X_STATUS_SUCCESS;
}

X_STATUS XObject::Delete() {
  if (kernel_state_ == nullptr) {
    // Fake return value for api-scanner
    return X_STATUS_SUCCESS;
  } else {
    if (!name_.empty()) {
      kernel_state_->object_table()->RemoveNameMapping(name_);
    }
    return kernel_state_->object_table()->RemoveHandle(handles_[0]);
  }
}

bool XObject::SaveObject(stream::ByteStream* stream) {
  stream->Write<uint32_t>(allocated_guest_object_);
  stream->Write<uint32_t>(guest_object_ptr_);

  stream->Write(uint32_t(handles_.size()));
  stream->Write(&handles_[0], handles_.size() * sizeof(X_HANDLE));

  return true;
}

bool XObject::RestoreObject(stream::ByteStream* stream) {
  allocated_guest_object_ = stream->Read<uint32_t>() > 0;
  guest_object_ptr_ = stream->Read<uint32_t>();

  handles_.resize(stream->Read<uint32_t>());
  stream->Read(&handles_[0], handles_.size() * sizeof(X_HANDLE));

  // Restore our pointer to our handles in the object table.
  for (size_t i = 0; i < handles_.size(); i++) {
    kernel_state_->object_table()->RestoreHandle(handles_[i], this);
  }

  return true;
}

object_ref<XObject> XObject::Restore(KernelState* kernel_state, Type type,
                                     stream::ByteStream* stream) {
  switch (type) {
    case Type::Enumerator:
      break;
    case Type::Event:
      return XEvent::Restore(kernel_state, stream);
    case Type::File:
      return XFile::Restore(kernel_state, stream);
    case Type::IOCompletion:
      break;
    case Type::Module:
      return XModule::Restore(kernel_state, stream);
    case Type::Mutant:
      return XMutant::Restore(kernel_state, stream);
    case Type::NotifyListener:
      return XNotifyListener::Restore(kernel_state, stream);
    case Type::Semaphore:
      return XSemaphore::Restore(kernel_state, stream);
    case Type::Session:
      break;
    case Type::Socket:
      break;
    case Type::SymbolicLink:
      return XSymbolicLink::Restore(kernel_state, stream);
    case Type::Thread:
      return XThread::Restore(kernel_state, stream);
    case Type::Timer:
      break;
    case Type::Undefined:
      break;
  }

  assert_always("No restore handler exists for this object!");
  return nullptr;
}

void XObject::SetAttributes(uint32_t obj_attributes_ptr) {
  if (!obj_attributes_ptr) {
    return;
  }

  auto name = util::TranslateAnsiStringAddress(
      memory(),
      memory::load_and_swap<uint32_t>(memory()->TranslateVirtual(obj_attributes_ptr + 4)));
  if (!name.empty()) {
    name_ = std::string(name);
    kernel_state_->object_table()->AddNameMapping(name_, handles_[0]);
  }
}

uint32_t XObject::TimeoutTicksToMs(int64_t timeout_ticks) {
  if (timeout_ticks > 0) {
    // Absolute time, based on January 1, 1601.
    // TODO(benvanik): convert time to relative time.
    assert_always();
    return 0;
  } else if (timeout_ticks < 0) {
    // Relative time.
    return (uint32_t)(-timeout_ticks / 10000);  // Ticks -> MS
  } else {
    return 0;
  }
}

// tt-nx (2026-11-26): guest wait profile. Every guest wait (XObject::Wait / SignalAndWait / WaitMultiple and
// XThread::Delay) is timed and summed per guest thread and call site (the import's return address, ctx.lr, and the
// caller one frame up the back chain), so a frame that is long while no thread is busy shows who waits for whom.
// RexGuestWaitReport (called every 10 s by the app) logs and clears it. Costs a clock read and a lock per wait.
namespace {
struct WaitSite {
  double ms = 0.0;
  uint32_t n = 0;
};
struct WaitThread {
  std::string name;
  double ms = 0.0;
  uint32_t n = 0;
  std::map<uint64_t, WaitSite> sites;  // (kind << 56) | (lr2 << 32)... see WaitKey
};
std::mutex g_wait_prof_mutex;
std::map<uint32_t, WaitThread> g_wait_prof;  // by guest thread id

uint64_t WaitKey(uint32_t kind, uint32_t lr, uint32_t lr2) {
  return (uint64_t(kind) << 62) | (uint64_t(lr2 & 0x3FFFFFFF) << 32) | lr;
}

// tt-nx (2026-11-29, guest_wake_profile): the last signal of each object (time, signalling guest thread, handle), and
// per waiting thread and (object handle, signalling thread) what its waits that this object ended cost.
bool WakeProfileOn() {
  static const bool on = REXCVAR_GET(guest_wake_profile);
  return on;
}
int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
struct LastSignal {
  int64_t ns = 0;
  uint32_t tid = 0, handle = 0;
};
struct WakeStat {
  double wait_ms = 0.0, latency_us = 0.0, max_latency_us = 0.0;
  uint32_t n = 0, already = 0;  // already: signalled before the wait began (no wake to time)
};
std::mutex g_wake_mutex;
std::unordered_map<const void*, LastSignal> g_last_signal;
std::map<uint32_t, std::map<uint64_t, WakeStat>> g_wake_prof;  // waiter tid -> (handle << 32 | signaller tid)

}  // namespace

GuestWaitScope::GuestWaitScope(uint32_t kind) : kind_(kind), start_(std::chrono::steady_clock::now()) {
  auto* ts = rex::runtime::ThreadState::Get();
  if (ts && ts->context()) {
    const ::PPCContext& c = *ts->context();
    lr_ = static_cast<uint32_t>(c.lr);
    // One frame up: the back chain word at 0(r1), the saved LR at back_chain - 8.
    if (auto* ks = kernel_state(); ks && c.r1.u32 >= 0x10000) {
      auto* mem = ks->memory();
      const uint32_t back = rex::byte_swap(*mem->TranslateVirtual<const uint32_t*>(c.r1.u32));
      if (back > c.r1.u32 && back - c.r1.u32 < 0x100000)
        lr2_ = rex::byte_swap(*mem->TranslateVirtual<const uint32_t*>(back - 8));
    }
  }
}

void NoteGuestSignal(const void* object, uint32_t handle) {
  if (!WakeProfileOn()) return;
  XThread* thread = XThread::GetCurrentThread();
  LastSignal s{NowNs(), thread ? thread->thread_id() : 0, handle};
  std::lock_guard lock(g_wake_mutex);
  g_last_signal[object] = s;
}

void GuestWaitScope::WokenAll(const void* const* objects, uint32_t count) {
  if (!WakeProfileOn()) return;
  std::lock_guard lock(g_wake_mutex);
  int64_t latest = INT64_MIN;
  for (uint32_t i = 0; i < count; ++i) {
    auto it = g_last_signal.find(objects[i]);
    if (it != g_last_signal.end() && it->second.ns > latest) {
      latest = it->second.ns;
      woken_ = objects[i];
    }
  }
}

GuestWaitScope::~GuestWaitScope() {
  const auto end = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(end - start_).count();
  XThread* thread = XThread::GetCurrentThread();
  const uint32_t tid = thread ? thread->thread_id() : 0;
  if (woken_ && WakeProfileOn()) {
    const int64_t end_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end.time_since_epoch()).count();
    const int64_t start_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(start_.time_since_epoch()).count();
    std::lock_guard lock(g_wake_mutex);
    auto it = g_last_signal.find(woken_);
    if (it != g_last_signal.end()) {
      WakeStat& w = g_wake_prof[tid][(uint64_t(it->second.handle) << 32) | it->second.tid];
      ++w.n;
      w.wait_ms += ms;
      if (it->second.ns < start_ns) {
        ++w.already;
      } else {
        const double us = double(end_ns - it->second.ns) / 1000.0;
        w.latency_us += us;
        if (us > w.max_latency_us) w.max_latency_us = us;
      }
    }
  }
  std::lock_guard lock(g_wait_prof_mutex);
  WaitThread& t = g_wait_prof[tid];
  if (t.name.empty() && thread) t.name = thread->name();
  t.ms += ms;
  ++t.n;
  WaitSite& site = t.sites[WaitKey(kind_, lr_, lr2_)];
  site.ms += ms;
  ++site.n;
}

X_STATUS XObject::Wait(uint32_t wait_reason, uint32_t processor_mode, uint32_t alertable,
                       uint64_t* opt_timeout) {
  ApplyGuestCoreLayoutAtWait();  // sa2-nx (2026-10-20)
  GuestWaitScope wait_scope(0);  // tt-nx
  REX_SYS_CENSUS(rex::syscount::kCensusWait, 1);
  auto wait_handle = GetWaitHandle();
  if (!wait_handle) {
    // Object doesn't support waiting.
    return X_STATUS_SUCCESS;
  }

  auto timeout_ms = opt_timeout ? std::chrono::milliseconds(chrono::Clock::ScaleGuestDurationMillis(
                                      TimeoutTicksToMs(*opt_timeout)))
                                : std::chrono::milliseconds::max();

  XThread::CheckTitleTermination();
  auto result = rex::thread::Wait(wait_handle, alertable ? true : false, timeout_ms);
  XThread::CheckTitleTermination();
  switch (result) {
    case rex::thread::WaitResult::kSuccess:
      wait_scope.Woken(this);  // tt-nx (2026-11-29)
      WaitCallback();
      return X_STATUS_SUCCESS;
    case rex::thread::WaitResult::kUserCallback:
      // Or X_STATUS_ALERTED?
      return X_STATUS_USER_APC;
    case rex::thread::WaitResult::kTimeout:
      rex::thread::MaybeYield();
      return X_STATUS_TIMEOUT;
    default:
    case rex::thread::WaitResult::kAbandoned:
    case rex::thread::WaitResult::kFailed:
      return X_STATUS_ABANDONED_WAIT_0;
  }
}

X_STATUS XObject::SignalAndWait(XObject* signal_object, XObject* wait_object, uint32_t wait_reason,
                                uint32_t processor_mode, uint32_t alertable,
                                uint64_t* opt_timeout) {
  ApplyGuestCoreLayoutAtWait();  // sa2-nx (2026-10-20)
  GuestWaitScope wait_scope(1);  // tt-nx
  auto timeout_ms = opt_timeout ? std::chrono::milliseconds(chrono::Clock::ScaleGuestDurationMillis(
                                      TimeoutTicksToMs(*opt_timeout)))
                                : std::chrono::milliseconds::max();

  auto result =
      rex::thread::SignalAndWait(signal_object->GetWaitHandle(), wait_object->GetWaitHandle(),
                                 alertable ? true : false, timeout_ms);
  switch (result) {
    case rex::thread::WaitResult::kSuccess:
      wait_scope.Woken(wait_object);  // tt-nx (2026-11-29)
      wait_object->WaitCallback();
      return X_STATUS_SUCCESS;
    case rex::thread::WaitResult::kUserCallback:
      // Or X_STATUS_ALERTED?
      return X_STATUS_USER_APC;
    case rex::thread::WaitResult::kTimeout:
      rex::thread::MaybeYield();
      return X_STATUS_TIMEOUT;
    default:
    case rex::thread::WaitResult::kAbandoned:
    case rex::thread::WaitResult::kFailed:
      return X_STATUS_ABANDONED_WAIT_0;
  }
}

X_STATUS XObject::WaitMultiple(uint32_t count, XObject** objects, uint32_t wait_type,
                               uint32_t wait_reason, uint32_t processor_mode, uint32_t alertable,
                               uint64_t* opt_timeout) {
  ApplyGuestCoreLayoutAtWait();  // sa2-nx (2026-10-20)
  GuestWaitScope wait_scope(2);  // tt-nx
  std::vector<rex::thread::WaitHandle*> wait_handles(count);
  for (size_t i = 0; i < count; ++i) {
    wait_handles[i] = objects[i]->GetWaitHandle();
    assert_not_null(wait_handles[i]);
  }

  auto timeout_ms = opt_timeout ? std::chrono::milliseconds(chrono::Clock::ScaleGuestDurationMillis(
                                      TimeoutTicksToMs(*opt_timeout)))
                                : std::chrono::milliseconds::max();

  XThread::CheckTitleTermination();
  if (wait_type) {
    auto result =
        rex::thread::WaitAny(std::move(wait_handles), alertable ? true : false, timeout_ms);
    XThread::CheckTitleTermination();
    switch (result.first) {
      case rex::thread::WaitResult::kSuccess:
        wait_scope.Woken(objects[result.second]);  // tt-nx (2026-11-29)
        objects[result.second]->WaitCallback();

        return X_STATUS(result.second);
      case rex::thread::WaitResult::kUserCallback:
        // Or X_STATUS_ALERTED?
        return X_STATUS_USER_APC;
      case rex::thread::WaitResult::kTimeout:
        rex::thread::MaybeYield();
        return X_STATUS_TIMEOUT;
      default:
      case rex::thread::WaitResult::kAbandoned:
        return X_STATUS(X_STATUS_ABANDONED_WAIT_0 + result.second);
      case rex::thread::WaitResult::kFailed:
        return X_STATUS_UNSUCCESSFUL;
    }
  } else {
    auto result =
        rex::thread::WaitAll(std::move(wait_handles), alertable ? true : false, timeout_ms);
    XThread::CheckTitleTermination();
    switch (result) {
      case rex::thread::WaitResult::kSuccess:
        wait_scope.WokenAll(reinterpret_cast<const void* const*>(objects), count);  // tt-nx (2026-11-29)
        for (uint32_t i = 0; i < count; i++) {
          objects[i]->WaitCallback();
        }

        return X_STATUS_SUCCESS;
      case rex::thread::WaitResult::kUserCallback:
        // Or X_STATUS_ALERTED?
        return X_STATUS_USER_APC;
      case rex::thread::WaitResult::kTimeout:
        rex::thread::MaybeYield();
        return X_STATUS_TIMEOUT;
      default:
      case rex::thread::WaitResult::kAbandoned:
      case rex::thread::WaitResult::kFailed:
        return X_STATUS_ABANDONED_WAIT_0;
    }
  }
}

uint8_t* XObject::CreateNative(uint32_t size) {
  auto global_lock = rex::thread::global_critical_region::AcquireDirect();

  uint32_t total_size = size + sizeof(X_OBJECT_HEADER);

  auto mem = memory()->SystemHeapAlloc(total_size);
  if (!mem) {
    // Out of memory!
    return nullptr;
  }

  allocated_guest_object_ = true;
  memory()->Zero(mem, total_size);
  SetNativePointer(mem + sizeof(X_OBJECT_HEADER), true);

  auto header = memory()->TranslateVirtual<X_OBJECT_HEADER*>(mem);

  auto object_type = memory()->SystemHeapAlloc(sizeof(X_OBJECT_TYPE));
  if (object_type) {
    // Set it up in the header.
    // Some kernel method is accessing this struct and dereferencing a member
    // @ offset 0x14
    header->object_type_ptr = object_type;
  }

  return memory()->TranslateVirtual(guest_object_ptr_);
}

void XObject::SetNativePointer(uint32_t native_ptr, bool uninitialized) {
  auto global_lock = rex::thread::global_critical_region::AcquireDirect();

  // If hit: We've already setup the native ptr with CreateNative!
  assert_zero(guest_object_ptr_);

  auto header = kernel_state_->memory()->TranslateVirtual<X_DISPATCH_HEADER*>(native_ptr);

  // Memory uninitialized, so don't bother with the check.
  if (!uninitialized) {
    assert_true(!(header->wait_list_blink & 0x1));
  }

  // Stash pointer in struct.
  // FIXME: This assumes the object has a dispatch header (some don't!)
  StashHandle(header, handle());

  guest_object_ptr_ = native_ptr;
}

object_ref<XObject> XObject::GetNativeObject(KernelState* kernel_state, void* native_ptr,
                                             int32_t as_type) {
  assert_not_null(native_ptr);
  REX_SYS_CENSUS(rex::syscount::kCensusNativeObject, 1);

  // Unfortunately the XDK seems to inline some KeInitialize calls, meaning
  // we never see it and just randomly start getting passed events/timers/etc.
  // Luckily it seems like all other calls (Set/Reset/Wait/etc) are used and
  // we don't have to worry about PPC code poking the struct. Because of that,
  // we init on first use, store our handle in the struct, and dereference it
  // each time.
  // We identify this by setting wait_list_flink to a magic value. When set,
  // wait_list_blink will hold a handle to our object.

  auto global_lock = AcquireGlobalSpin(rex::thread::global_critical_region::mutex());

  auto header = reinterpret_cast<X_DISPATCH_HEADER*>(native_ptr);

  if (as_type == -1) {
    as_type = header->type;
  }

  if (header->wait_list_flink == kXObjSignature) {
    // Already initialized.
    // TODO: assert if the type of the object != as_type
    uint32_t handle = header->wait_list_blink;
    auto object = kernel_state->object_table()->LookupObject<XObject>(handle);

    // TODO(benvanik): assert nothing has been changed in the struct.
    return object;
  } else {
    // First use, create new.
    // https://www.nirsoft.net/kernel_struct/vista/KOBJECTS.html
    XObject* object = nullptr;
    switch (as_type) {
      case 0:  // EventNotificationObject
      case 1:  // EventSynchronizationObject
      {
        auto ev = new XEvent(kernel_state);
        ev->InitializeNative(native_ptr, header);
        object = ev;
      } break;
      case 2:  // MutantObject
      {
        auto mutant = new XMutant(kernel_state);
        mutant->InitializeNative(native_ptr, header);
        object = mutant;
      } break;
      case 5:  // SemaphoreObject
      {
        auto sem = new XSemaphore(kernel_state);
        auto success = sem->InitializeNative(native_ptr, header);
        // Can't report failure to the guest at late initialization:
        assert_true(success);
        object = sem;
      } break;
      case 3:   // ProcessObject
      case 4:   // QueueObject
      case 6:   // ThreadObject
      case 7:   // GateObject
      case 8:   // TimerNotificationObject
      case 9:   // TimerSynchronizationObject
      case 18:  // ApcObject
      case 19:  // DpcObject
      case 20:  // DeviceQueueObject
      case 21:  // EventPairObject
      case 22:  // InterruptObject
      case 23:  // ProfileObject
      case 24:  // ThreadedDpcObject
      default:
        assert_always();
        return NULL;
    }

    // Stash pointer in struct.
    // FIXME: This assumes the object contains a dispatch header (some don't!)
    StashHandle(header, object->handle());

    return object_ref<XObject>(object);
  }
}

}  // namespace rex::system

// tt-nx (2026-11-26): the guest wait profile's report (see GuestWaitScope above): per guest thread, the time it spent
// in waits per game frame, and its three call sites with the most, as kind (wait / signal-and-wait / wait-multiple /
// delay), the import's return address and its caller's.
extern "C" void RexGuestWaitReport(double seconds, uint32_t frames) {
  std::map<uint32_t, rex::system::WaitThread> taken;
  {
    std::lock_guard lock(rex::system::g_wait_prof_mutex);
    taken.swap(rex::system::g_wait_prof);
  }
  if (!frames || taken.empty()) return;
  static const char* kKinds[] = {"wait", "signal+wait", "wait-multiple", "delay"};
  for (auto& [tid, t] : taken) {
    if (t.ms / frames < 0.5) continue;  // threads that hardly wait
    std::vector<std::pair<uint64_t, rex::system::WaitSite>> sites(t.sites.begin(), t.sites.end());
    std::sort(sites.begin(), sites.end(), [](auto& a, auto& b) { return a.second.ms > b.second.ms; });
    std::string top;
    for (size_t i = 0; i < sites.size() && i < 3; ++i) {
      const uint64_t k = sites[i].first;
      top += fmt::format("{}{} at {:08X} (from {:08X}) {:.2f} ms a frame x{}", i ? "; " : "", kKinds[k >> 62],
                         uint32_t(k), uint32_t((k >> 32) & 0x3FFFFFFF) | 0x80000000u, sites[i].second.ms / frames,
                         sites[i].second.n);
    }
    REXLOG_INFO("[waits] {:.1f} s, thread {:X} '{}': {:.2f} ms a frame waiting in {} waits; {}", seconds, tid, t.name,
                t.ms / frames, t.n, top);
  }
  // tt-nx (2026-11-29, guest_wake_profile): per waiting thread, the four objects whose signals cost it the most wait.
  if (!rex::system::WakeProfileOn()) return;
  std::map<uint32_t, std::map<uint64_t, rex::system::WakeStat>> wakes;
  {
    std::lock_guard lock(rex::system::g_wake_mutex);
    wakes.swap(rex::system::g_wake_prof);
  }
  for (auto& [tid, objs] : wakes) {
    std::vector<std::pair<uint64_t, rex::system::WakeStat>> v(objs.begin(), objs.end());
    double total = 0.0;
    for (auto& e : v) total += e.second.wait_ms;
    if (total / frames < 0.5) continue;
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.wait_ms > b.second.wait_ms; });
    std::string top;
    for (size_t i = 0; i < v.size() && i < 4; ++i) {
      const auto& w = v[i].second;
      const uint32_t timed = w.n - w.already;
      top += fmt::format("{}object {:08X} set by thread {:X}: {:.2f} ms a frame x{} ({} already set), signal to run "
                         "{:.0f} us mean, {:.0f} us max",
                         i ? "; " : "", uint32_t(v[i].first >> 32), uint32_t(v[i].first), w.wait_ms / frames, w.n,
                         w.already, timed ? w.latency_us / timed : 0.0, w.max_latency_us);
    }
    REXLOG_INFO("[wake] {:.1f} s, thread {:X}: {}", seconds, tid, top);
  }
}
