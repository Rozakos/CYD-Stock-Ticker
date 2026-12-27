#pragma once
// What the check programs share.

#include <cstdio>
#include <string>

inline int g_failed = 0;

inline void check(const std::string& what, bool ok) {
  if (!ok) ++g_failed;
  std::printf("%-6s %s\n", ok ? "ok" : "FAILED", what.c_str());
}

// Prints the result; its value is the program's exit code.
inline int checked() {
  std::printf(g_failed ? "%d FAILED\n" : "all good\n", g_failed);
  return g_failed ? 1 : 0;
}
