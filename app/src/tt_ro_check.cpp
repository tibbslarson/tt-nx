// tt-nx: the PC side of tools/ro_constants.py (after sa2-nx's app/src/cpu/sa2_codegen_checks.cpp, GPL-3.0).
//
// Off the Switch, every load from the game's read-only data that the post-codegen step folded to a constant still
// reads guest memory (REX_RO_* in the generated pch), counts itself here and calls RexRoMismatch when memory does not
// hold the folded value. So every PC run checks the constants it executes; the Switch build uses the constants.
#include <rex/logging.h>
#include <rex/platform.h>

#include <atomic>
#include <cstdint>

#if !REX_PLATFORM_SWITCH
extern "C" {
volatile unsigned long long g_rex_ro_checked = 0;  // a plain lossy count: "at least this many"
}

namespace {
std::atomic<uint64_t> g_ro_mismatches{0};
}

extern "C" void RexRoMismatch(unsigned address) noexcept {
  if (g_ro_mismatches.fetch_add(1, std::memory_order_relaxed) < 16) {
    REXLOG_ERROR("[tt] DIFFERENCE: read-only constants: guest memory at {:08X} does not hold the constant the "
                 "generated code uses",
                 address);
  }
}
#endif
