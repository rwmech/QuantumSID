/*
 * File: band_renew.h
 * Description: Makes an object as new where it is, without a second one on the stack
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_RENEW_H
#define BAND_RENEW_H

#include <new>
#include <type_traits>

namespace band {

// The same as x = T(), which builds a whole T on the stack first. That was 3.2 KB for a Take, in a
// task that had 5 KB. The constructor does it, so a member that is added later is never left out.
template <class T>
void renew(T &x) {
  static_assert(std::is_trivially_destructible<T>::value, "nothing in it needs an end");
  new (static_cast<void *>(&x)) T();
}

}  // namespace band

#endif  // BAND_RENEW_H
