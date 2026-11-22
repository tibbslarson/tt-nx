// tt-nx's Direct3D census build (step 6, diagnostic only; cmake -DTT_D3D_CENSUS=ON).
//
// tools/tt_d3d_census_gen.py writes one hook per function of Direct3D's block (out/<build>/tt_d3d_census_hooks.cpp):
// each counts its call and runs the original. This file keeps the counts and writes them to out/tt_d3d_census.csv
// (relative to the folder the game was started from, or TT_D3D_CENSUS_FILE) every 5 seconds and at exit, so a short
// play session shows which functions run per frame (draws, state setters), which only at load (creation, shader
// registration) and which never. The frame count comes from the Swap candidate (docs/tt-d3d-notes.md).
//
// The game's behaviour does not change: every hook calls the original function.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>

struct TtCensusEntry {
  uint32_t address;
  const char* name;  // candidate name from docs/tt-d3d-notes.md, or ""
};
extern const TtCensusEntry tt_census_entries[];
extern const uint32_t tt_census_count;
extern const uint32_t tt_census_swap_index;

namespace {

using Clock = std::chrono::steady_clock;

struct Census {
  std::unique_ptr<std::atomic<uint64_t>[]> calls{new std::atomic<uint64_t>[tt_census_count]()};
  std::unique_ptr<uint64_t[]> at_last_dump{new uint64_t[tt_census_count]()};
  std::unique_ptr<std::atomic<uint32_t>[]> first_frame{new std::atomic<uint32_t>[tt_census_count]()};
  std::unique_ptr<std::atomic<uint32_t>[]> first_ms{new std::atomic<uint32_t>[tt_census_count]()};
  std::atomic<uint32_t> frames{0};
  std::atomic<uint64_t> total{0};
  uint32_t frames_at_last_dump = 0;
  Clock::time_point start = Clock::now();
  Clock::time_point last_dump = start;
  std::mutex dump_mutex;

  Census() {
    for (uint32_t i = 0; i < tt_census_count; ++i) {
      first_frame[i].store(UINT32_MAX, std::memory_order_relaxed);
    }
    std::atexit([] { Get().Dump(true); });
  }

  // Never destroyed: the exit dump runs from atexit, which may come after static destructors.
  static Census& Get() {
    static Census* census = new Census;
    return *census;
  }

  void Dump(bool force) {
    std::unique_lock lock(dump_mutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    const auto now = Clock::now();
    if (!force && now - last_dump < std::chrono::seconds(5)) return;
    const char* path = std::getenv("TT_D3D_CENSUS_FILE");
    if (!path || !*path) path = "out/tt_d3d_census.csv";
    FILE* f = std::fopen(path, "w");
    if (!f) return;
    const uint32_t frames_now = frames.load(std::memory_order_relaxed);
    const uint32_t window_frames = frames_now - frames_at_last_dump;
    const double seconds = std::chrono::duration<double>(now - start).count();
    std::fprintf(f, "# tt-nx Direct3D census: %.1f s, %u frames (Swap candidate), last window %u frames\n", seconds,
                 frames_now, window_frames);
    std::fprintf(f, "address,name,calls,calls_last_window,per_frame_last_window,first_frame,first_ms\n");
    for (uint32_t i = 0; i < tt_census_count; ++i) {
      const uint64_t c = calls[i].load(std::memory_order_relaxed);
      const uint64_t w = c - at_last_dump[i];
      at_last_dump[i] = c;
      const uint32_t ff = first_frame[i].load(std::memory_order_relaxed);
      std::fprintf(f, "%08X,%s,%llu,%llu,%.2f,%d,%u\n", tt_census_entries[i].address, tt_census_entries[i].name,
                   static_cast<unsigned long long>(c), static_cast<unsigned long long>(w),
                   window_frames ? static_cast<double>(w) / window_frames : 0.0,
                   ff == UINT32_MAX ? -1 : static_cast<int>(ff), first_ms[i].load(std::memory_order_relaxed));
    }
    std::fclose(f);
    frames_at_last_dump = frames_now;
    last_dump = now;
  }
};

}  // namespace

extern "C" void tt_census_hit(uint32_t index) {
  Census& census = Census::Get();
  if (census.calls[index].fetch_add(1, std::memory_order_relaxed) == 0) {
    census.first_frame[index].store(census.frames.load(std::memory_order_relaxed), std::memory_order_relaxed);
    census.first_ms[index].store(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                           Clock::now() - census.start)
                                                           .count()),
                                 std::memory_order_relaxed);
  }
  if (index == tt_census_swap_index) census.frames.fetch_add(1, std::memory_order_relaxed);
  // Check the clock only every 64 K calls: the draws and setters run thousands of times a frame.
  if ((census.total.fetch_add(1, std::memory_order_relaxed) & 0xFFFF) == 0) census.Dump(false);
}
