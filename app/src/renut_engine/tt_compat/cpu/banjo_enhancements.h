// tt-nx: banjo-nx's enhancement switches, as Renut's renderer (through banjo-nx and sa2-nx) asks for them. tt-nx has no
// enhancement groups or masters (sa2-nx's src/cpu/sa2_enhancements.h): a banjo_* key is active when it is on.
#pragma once

namespace banjo {

enum class EnhancementGroup { kCpu, kNonCpu };

inline bool EnhancementActive(EnhancementGroup, bool own_key) { return own_key; }

// The generated code's self-checks: tt-nx has none.
inline void CodegenChecksReport(int) {}

}  // namespace banjo
