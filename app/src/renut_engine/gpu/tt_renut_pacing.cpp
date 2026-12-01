// sa2-nx (2026-10-20): the game's frame pacing with Renut's renderer (tt_renderer = "renut").
//
// On the console SA2's frames are paced by the vertical blank: after each Swap the GPU waits for the flip (a flag the
// game's vblank interrupt callback clears), and the game thread blocks on its fences once it is a frame or two ahead.
// SA2's game speed follows its frame rate, so that wait is what keeps the game at its speed. Renut's renderer has no
// GPU ring and no vblank interrupt: without this the game ran as fast as the host could go (300-1,900 frames a second
// on the PC test with the window minimized).
//
// Here each Swap is released at the presentation interval the game asked for (D3DPRESENT_PARAMETERS::
// PresentationInterval, which SA2's Direct3D keeps in the device: InitializePresentationParameters copies the parameters
// to +13948, so the interval is at +14000; SynchronizeToPresentationInterval reads it there): ONE (or DEFAULT) one
// refresh of 60 Hz, TWO two, THREE three, IMMEDIATE none. A frame that is late:
//   - tt_vsync_relaxed on (the player's default): goes at once, and the next one is due an interval after it (the
//     native renderer's relaxed vsync: 50-59 fps instead of a fall to 30);
//   - off: waits for the next refresh of the 60 Hz grid, as fixed vsync does.
#include "renut_engine/gpu/tt_renut_pacing.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

#include <fmt/format.h>
#include <rex/cvar.h>
#include <rex/logging.h>

#include "renut_engine/gpu/backend/queued.h"
#include "renut_engine/perf/frame_stats.h"  // tt-nx: TakeWaits

extern "C" void RexGuestWaitReport(double seconds, uint32_t frames);  // sdk/src/system/xobject.cpp (tt-nx)
// tt-nx (2026-11-29): sdk/src/system/xthread.cpp.
extern "C" bool RexAutoPlaceGuestThreads(double seconds, bool boost, bool hard);
// On by default on the Switch (run24, 2026-11-29: 44 -> 48 fps in a match with both); the PC is not affected.
#if REX_PLATFORM_SWITCH
constexpr bool kSchedDefault = true;
#else
constexpr bool kSchedDefault = false;
#endif
REXCVAR_DEFINE_BOOL(tt_thread_cores_auto, kSchedDefault, "TT/Renderer",
                    "The Switch: every 10 s report, the three busiest guest threads besides the main one (each above "
                    "30 % of a core); when they change and stay the same for two reports, the busiest gets core 2, the "
                    "second core 0 and the third core 1 (the render thread's), the main thread core 0, as preferred "
                    "cores only (Horizon may still move them); threads no longer among them go back to the default. At "
                    "most once every 30 s, each placement logged ([threads] tt_thread_cores_auto). Measured by each "
                    "thread's own CPU time. "
                    "On by default on the Switch. Read at start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// tt-nx (2026-11-30): a test of worker 14's start delay (run34: 1.8 ms from the main thread's signal on average).
REXCVAR_DEFINE_BOOL(tt_thread_cores_hard, false, "TT/Renderer",
                    "The Switch, with tt_thread_cores_auto: the busiest guest thread runs on core 2 only (its mask), "
                    "instead of preferring it, so Horizon never moves it to a busy core; the background threads "
                    "pinned to core 2 wait while it works. Read at start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(tt_worker_wake_boost, kSchedDefault, "TT/Renderer",
                    "The Switch, with tt_thread_cores_auto: the three threads it places wait at priority 0x3A, one "
                    "step above the other guest threads (still below the render thread and audio), so a signal wakes "
                    "them at once instead of after another guest thread's time slice on their core; a guest delay "
                    "(sleep, spin back-off) puts them back to 0x3B. On by default on the Switch. Read at start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
#include "renut_engine/display_sync.h"  // sa2-nx (2026-10-20): banjo_display_sync
#include "renut_engine/gpu/guest/guest_memory.h"

REXCVAR_DEFINE_BOOL(tt_renut_vblank_pacing, true, "TT/Renderer",
                    "Renut's renderer (tt_renderer = renut): each Swap is released at the game's presentation interval "
                    "(60 Hz refreshes), as the console's vertical blank paces the game; SA2's game speed follows its "
                    "frame rate (Table Tennis's too). Off: the game runs as fast as the host renders (tests only)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// sa2-nx (2026-10-28, tt_renut_queue_drain's test where there is no display: the PC): a release a refresh later every
// this many seconds, as a queue drain does.
REXCVAR_DEFINE_INT32(tt_diag_swap_hold_every_s, 0, "TT/Diagnostics",
                     "Tests (tt_renut_queue_drain): release the game's next frame one refresh later every this many "
                     "seconds, as a queue drain does; 0 = off")
    .range(0, 3600)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// tt-nx: sa2-nx's relaxed vsync key (its native renderer's, src/me/me_native_system.cpp), the player's setting.
REXCVAR_DEFINE_BOOL(tt_vsync_relaxed, true, "TT/Renderer",
                    "Renut's renderer: a frame that misses 60 FPS is shown as soon as it is ready (50-59 FPS) instead "
                    "of waiting for the next refresh (a fall to 30)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace tt::renut {

namespace {

using Clock = std::chrono::steady_clock;
// tt-nx: Table Tennis's SynchronizeToPresentationInterval (sub_8235B5E0) reads the interval at +13788 and maps it as
// SA2's does (IMMEDIATE 0x80000000: none; 0, 1: one refresh; 2: two; 4: three) [SA2 14000].
constexpr uint32_t kDeviceOffsetPresentationInterval = 13788;
constexpr Clock::duration kRefresh = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / 60.0));

// Refreshes per frame for D3DPRESENT_INTERVAL_*: as SA2's SynchronizeToPresentationInterval (sub_825589D8) maps them.
uint32_t RefreshesPerFrame(uint32_t interval) {
  switch (interval) {
    case 0:  // DEFAULT
    case 1:  // ONE
      return 1;
    case 2:  // TWO
      return 2;
    case 4:  // THREE
      return 3;
    default:  // IMMEDIATE (0x80000000) and anything else
      return 0;
  }
}

Clock::time_point g_grid;  // the first Swap
Clock::time_point g_due;   // when the next Swap may go (on the 60 Hz grid while the game keeps up)
bool g_started = false;

// The 10 s report (2026-10-20, for the console test): the game thread's time from one Swap's release to the next
// Swap (its frame: the game's work, its Direct3D calls, the renderer's hooks, and any wait on the render thread), and
// the pacing's sleeps. Game thread only.
struct Stats {
  Clock::time_point since{};
  Clock::time_point released{};  // the last Swap's release
  uint64_t frames = 0, late = 0;
  uint64_t held = 0;  // sa2-nx (2026-10-28, tt_renut_queue_drain): releases a refresh later
  double work_ms = 0.0, work_max_ms = 0.0, sleep_ms = 0.0;
};
Stats g_stats;

double Ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

// At a Swap's release ('now' the Swap's arrival).
void NoteRelease(Clock::time_point arrived, Clock::time_point released, bool late) {
  Stats &s = g_stats;
  if (s.released != Clock::time_point{}) {
    const double work = Ms(arrived - s.released);
    s.work_ms += work;
    s.work_max_ms = std::max(s.work_max_ms, work);
    s.sleep_ms += Ms(released - arrived);
    ++s.frames;
    s.late += late ? 1 : 0;
  }
  s.released = released;
  if (s.since == Clock::time_point{}) s.since = released;
  if (released - s.since < std::chrono::seconds(10)) return;
  if (s.frames)
    REXLOG_INFO("[renut] game thread, {:.1f} s: {} frames, {:.2f} ms a frame from Swap to Swap (most {:.2f} ms), "
                "{:.2f} ms a frame paced; {} frames late (tt_renut_vblank_pacing){}",
                Ms(released - s.since) / 1000.0, s.frames, s.work_ms / double(s.frames), s.work_max_ms,
                s.sleep_ms / double(s.frames), s.late,
                s.held ? fmt::format("; {} released a refresh later (tt_renut_queue_drain)", s.held) : std::string());
  // tt-nx (2026-11-26): where the guest threads waited for the renderer in these 10 s: is the frame long because the
  // game waits for the render thread / GPU, or because its own threads are busy (or wait for each other)?
  if (s.frames) {
    const auto w = ::renut::frame_stats::TakeWaits();
    REXLOG_INFO("[renut] waits: Swap for the render thread {:.2f} ms a frame ({} waits); fence waits {:.2f} ms a "
                "frame ({} waits, longest {:.2f} ms, any guest thread)",
                w.swap_ms / double(s.frames), w.swap_n, w.fence_ms / double(s.frames), w.fence_n, w.fence_max_ms);
    RexGuestWaitReport(Ms(released - s.since) / 1000.0, uint32_t(s.frames));  // the SDK's guest wait profile
    // tt-nx (2026-11-29): tt_thread_cores_auto, from each thread's CPU time over these 10 s.
    static const bool auto_cores = REXCVAR_GET(tt_thread_cores_auto);
    static const bool wake_boost = REXCVAR_GET(tt_worker_wake_boost);
    static const bool hard_core = REXCVAR_GET(tt_thread_cores_hard);
    if (auto_cores) RexAutoPlaceGuestThreads(Ms(released - s.since) / 1000.0, wake_boost, hard_core);
  }
  // The game thread's other measure: what its draws keep of the device (backend/queued.cpp).
  if (const std::string deltas = ::renut::gpu::SnapshotDeltaReport(); !deltas.empty())
    REXLOG_INFO("[renut] {}", deltas);
  s = Stats{};
  s.since = s.released = released;
}

// Until 't': a high-resolution waitable timer on Windows (a plain sleep there overshoots by up to a couple of
// milliseconds, and yielding under load gives the time slice away for a whole quantum), the kernel's sleep elsewhere
// (the Switch's is precise); the last 200 us spinning.
void SleepUntil(Clock::time_point t) {
  constexpr auto kSpin = std::chrono::microseconds(200);
#if defined(_WIN32)
  static HANDLE timer = [] {
    HANDLE h = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    return h ? h : CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
  }();
#endif
  for (;;) {
    const auto now = Clock::now();
    if (now >= t) return;
    const auto left = t - now;
    if (left <= kSpin) continue;
    const auto wait = left - kSpin;
#if defined(_WIN32)
    LARGE_INTEGER due;
    due.QuadPart = -LONGLONG(std::chrono::duration_cast<std::chrono::nanoseconds>(wait).count() / 100);
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
      WaitForSingleObject(timer, INFINITE);
      continue;
    }
#endif
    std::this_thread::sleep_for(wait);
  }
}

}  // namespace

// sa2-nx (2026-10-20, banjo_display_sync): the last release taken from the display's refresh (steady_clock ns).
uint64_t g_display_previous_ns = 0;

void PaceSwap(uint32_t device_va) {
  static const bool on = REXCVAR_GET(tt_renut_vblank_pacing);
  if (!on || !device_va) return;
  const auto *interval_word = ::renut::gpu::GuestPtr<const be_u32>(device_va + kDeviceOffsetPresentationInterval);
  const uint32_t refreshes = RefreshesPerFrame(interval_word ? uint32_t(*interval_word) : 1);
  const auto now = Clock::now();
  // sa2-nx (2026-10-28, tt_renut_queue_drain): this release a refresh later, once, when the display thread asks
  // (double buffering's queue stuck one image deep: display_sync.h), or the test's timer does. The game's frame starts a
  // refresh later; its speed follows its frames, so it loses that one refresh, as at one slow frame.
  bool hold = ::banjo::display_sync::TakeHold();
  if (static const int32_t every_s = REXCVAR_GET(tt_diag_swap_hold_every_s); every_s > 0) [[unlikely]] {
    static Clock::time_point next = now + std::chrono::seconds(every_s);
    if (now >= next) {
      hold = true;
      next = now + std::chrono::seconds(every_s);
    }
  }
  if (hold) [[unlikely]]
    ++g_stats.held;
  // sa2-nx (2026-10-20, banjo_display_sync, Banjo's latency set): on the Switch the release follows the display's own
  // refresh (its vsync event) plus a measured phase, as late as the frame's image still makes the refresh, instead of
  // this clock's 60 Hz grid, which drifts against the display's. A late frame goes at once (as relaxed vsync); fixed
  // vsync (tt_vsync_relaxed off) and an unknown refresh (the PC, the first frames) keep the grid below.
  ::banjo::display_sync::Start();
  if (g_started && refreshes && REXCVAR_GET(tt_vsync_relaxed)) {
    const auto period = kRefresh * refreshes;
    const uint64_t now_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());
    const uint64_t period_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(period).count());
    bool anchored = false;
    uint64_t release = ::banjo::display_sync::NextRelease(now_ns, g_display_previous_ns, period_ns, &anchored);
    if (release && hold) {
      // One refresh later: on the display's grid when the release was anchored to it, after 'now' when it was a late
      // frame's (at once).
      release += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(kRefresh).count());
    }
    if (release) {
      const auto at = Clock::time_point(std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(release)));
      if (release > now_ns) SleepUntil(at);
      g_display_previous_ns = release;
      g_due = at + period;  // the grid follows, for when the refresh is not known for a while
      ::banjo::display_sync::NoteRelease(release, anchored);
      NoteRelease(now, Clock::now(), !anchored);
      return;
    }
  }
  if (!g_started || !refreshes) {
    g_started = true;
    g_grid = now;
    g_due = now + kRefresh * (refreshes ? refreshes : 1);
    NoteRelease(now, now, false);
    return;
  }
  const auto period = kRefresh * refreshes;
  if (hold)
    g_due = std::max(g_due, now) + kRefresh;  // sa2-nx (tt_renut_queue_drain): this release a refresh later
  if (now <= g_due) {
    // On time: released at the due refresh; the next is due a period after it (a fixed grid, so the sleep's own
    // lateness does not add up).
    SleepUntil(g_due);
    g_due += period;
    NoteRelease(now, Clock::now(), false);
    return;
  }
  if (REXCVAR_GET(tt_vsync_relaxed)) {
    // Late: at once. A little late (under half a refresh: the host's scheduling), the grid is kept; more, the next
    // frame is due a period after this one.
    g_due = now - g_due < kRefresh / 2 ? g_due + period : now + period;
    NoteRelease(now, now, true);
    return;
  }
  // Late, fixed vsync: the next refresh of the grid (g_due lies on it).
  const auto refreshes_late = (now - g_due + kRefresh - Clock::duration(1)) / kRefresh;
  const auto release = g_due + kRefresh * refreshes_late;
  SleepUntil(release);
  g_due = release + period;
  NoteRelease(now, Clock::now(), true);
}

}  // namespace tt::renut
