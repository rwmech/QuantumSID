/*
 * File: test.h
 * Description: A tiny test runner. TEST(name) registers a test, CHECK and the
 *   others count and report failures without stopping the test.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_TEST_H
#define QSID_TEST_H

#include <stdint.h>
#include <stdio.h>

namespace test {

struct Case {
  const char *name;
  void (*run)();
  Case *next;
};

extern Case *first;
extern unsigned checks;
extern unsigned failures;

struct Register {
  Case entry;
  Register(const char *name, void (*run)()) : entry{name, run, nullptr} {
    Case **at = &first;
    while (*at != nullptr) at = &(*at)->next;
    *at = &entry;
  }
};

// Returns `ok`, so a test can stop itself with: if (!CHECK(...)) return;
bool check(bool ok, const char *text, const char *file, int line);
bool check_eq(long long got, long long want, const char *text, const char *file,
              int line);
bool check_near(double got, double want, double tolerance, const char *text,
                const char *file, int line);

// A fixed-seed generator, so a failure repeats.
class Random {
 public:
  explicit Random(uint32_t seed) : state_(seed != 0 ? seed : 1) {}
  uint32_t next() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return state_;
  }
  uint32_t below(uint32_t limit) { return next() % limit; }
  uint8_t byte() { return static_cast<uint8_t>(next() >> 11); }

 private:
  uint32_t state_;
};

}  // namespace test

#define TEST(name)                                        \
  static void test_##name();                              \
  static test::Register register_##name(#name, test_##name); \
  static void test_##name()

#define CHECK(x) test::check((x), #x, __FILE__, __LINE__)
#define CHECK_EQ(got, want)                                              \
  test::check_eq(static_cast<long long>(got), static_cast<long long>(want), \
                 #got, __FILE__, __LINE__)
#define CHECK_NEAR(got, want, tolerance) \
  test::check_near((got), (want), (tolerance), #got, __FILE__, __LINE__)

#endif  // QSID_TEST_H
