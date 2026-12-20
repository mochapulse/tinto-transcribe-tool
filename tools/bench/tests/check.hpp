#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

static int g_failures = 0;

// std::system runs the command through `cmd.exe /c` on Windows, which strips the first and last quote of
// a command line that starts with a quote and holds several quoted arguments. Wrapping the whole command
// in one more pair of quotes keeps it intact; POSIX shells take the command as is.
inline int ShellRun(const std::string& command) {
#ifdef _WIN32
  return std::system(("\"" + command + "\"").c_str());
#else
  return std::system(command.c_str());
#endif
}

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failures;                                                              \
    }                                                                            \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                    \
  do {                                                                           \
    const double va_ = (a), vb_ = (b);                                           \
    if (!(std::fabs(va_ - vb_) <= (eps))) {                                      \
      std::fprintf(stderr, "%s:%d: CHECK_NEAR failed: %s=%g vs %s=%g\n", __FILE__, __LINE__, #a, va_, #b, vb_); \
      ++g_failures;                                                              \
    }                                                                            \
  } while (0)

#define CHECK_EQ(a, b)                                                           \
  do {                                                                           \
    const auto va_ = (a);                                                        \
    const auto vb_ = (b);                                                        \
    if (!(va_ == vb_)) {                                                         \
      std::fprintf(stderr, "%s:%d: CHECK_EQ failed: %s != %s\n", __FILE__, __LINE__, #a, #b); \
      ++g_failures;                                                              \
    }                                                                            \
  } while (0)

#define TEST_MAIN_END() return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE
