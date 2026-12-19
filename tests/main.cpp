/*
 * File: main.cpp
 * Description: Runs the registered tests. With an argument, only the tests
 *   whose name contains it. Exit code 0 if everything passed.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <string.h>

#include "test.h"

namespace test {

Case *first = nullptr;
unsigned checks = 0;
unsigned failures = 0;

namespace {
unsigned reported = 0;
constexpr unsigned kMaxReports = 12;  // per test, so a broken loop stays readable

bool count(bool ok) {
  checks++;
  if (!ok) failures++;
  return !ok && reported++ < kMaxReports;
}
}  // namespace

bool check(bool ok, const char *text, const char *file, int line) {
  if (count(ok)) printf("    %s:%d: %s\n", file, line, text);
  return ok;
}

bool check_eq(long long got, long long want, const char *text, const char *file,
              int line) {
  const bool ok = got == want;
  if (count(ok)) {
    printf("    %s:%d: %s is %lld, expected %lld\n", file, line, text, got, want);
  }
  return ok;
}

bool check_near(double got, double want, double tolerance, const char *text,
                const char *file, int line) {
  const bool ok = fabs(got - want) <= tolerance;
  if (count(ok)) {
    printf("    %s:%d: %s is %g, expected %g within %g\n", file, line, text, got,
           want, tolerance);
  }
  return ok;
}

}  // namespace test

int main(int argc, char **argv) {
  unsigned run = 0;
  unsigned failed = 0;
  for (test::Case *c = test::first; c != nullptr; c = c->next) {
    if (argc > 1 && strstr(c->name, argv[1]) == nullptr) continue;
    const unsigned before = test::failures;
    test::reported = 0;
    c->run();
    const bool ok = test::failures == before;
    printf("%s %s\n", ok ? "pass" : "FAIL", c->name);
    fflush(stdout);
    run++;
    if (!ok) failed++;
  }
  printf("%u tests, %u passed, %u failed, %u checks\n", run, run - failed, failed,
         test::checks);
  return failed == 0 && run != 0 ? 0 : 1;
}
