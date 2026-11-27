// tt-nx: the PC side of tools/flush_mode_flow.py (from sa2-nx's app/src/cpu/sa2_enhancements.cpp, GPL-3.0).
//
// Off the Switch, every flush-mode check the control flow proved redundant keeps its test (REX_FLUSH_KNOWN_ON / _OFF in
// the generated pch), counts itself here and calls RexFlushFlowMismatch when the proof was wrong, before the mode is
// switched after all. So every PC run checks the proofs it executes; the Switch build has no code at these places.
#include <rex/logging.h>
#include <rex/platform.h>

#include <atomic>
#include <cstdint>

#if !REX_PLATFORM_SWITCH
extern "C" {
volatile unsigned long long g_rex_flush_flow_checked = 0;  // a plain lossy count: "at least this many"
// rex/ppc/diet_ops.h, REX_DIET_CENSUS_ON: executions of the any-mode float helpers (plain lossy counts too).
volatile unsigned long long g_rex_diet_census[6] = {};
}

namespace {
std::atomic<uint64_t> g_flush_flow_mismatches{0};
}

extern "C" void RexFlushFlowMismatch(int on) noexcept {
  if (g_flush_flow_mismatches.fetch_add(1, std::memory_order_relaxed) < 16) {
    REXLOG_ERROR("[tt] DIFFERENCE: flush-mode flow: a check proven redundant had to switch the mode {} (return "
                 "address {})",
                 on ? "on" : "off", static_cast<const void*>(__builtin_return_address(0)));
  }
}
#endif
