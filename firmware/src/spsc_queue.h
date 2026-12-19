// spsc_queue.h
// Lock-free queues for one producer and one consumer, which may be on different
// cores or in an interrupt. Neither side ever waits for the other.
// Status: complete
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

// Queue of whole items, filled and read in place.
template <typename T, uint32_t kSize>
class SpscQueue {
    static_assert((kSize & (kSize - 1)) == 0, "size must be a power of two");

public:
    // Producer: the slot to fill, or nullptr when full. push() hands it over.
    T* back() {
        const uint32_t head = head_.load(std::memory_order_relaxed);
        return head - tail_.load(std::memory_order_acquire) == kSize ? nullptr : &slots_[head & (kSize - 1)];
    }
    void push() { head_.store(head_.load(std::memory_order_relaxed) + 1, std::memory_order_release); }

    // Consumer: the oldest item, or nullptr when empty. pop() frees it.
    T* front() {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        return head_.load(std::memory_order_acquire) == tail ? nullptr : &slots_[tail & (kSize - 1)];
    }
    void pop() { tail_.store(tail_.load(std::memory_order_relaxed) + 1, std::memory_order_release); }

private:
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    T slots_[kSize];
};

// Queue of bytes.
template <uint32_t kSize>
class ByteRing {
    static_assert((kSize & (kSize - 1)) == 0, "size must be a power of two");

public:
    bool put(uint8_t value) {
        const uint32_t head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) == kSize) return false;
        data_[head & (kSize - 1)] = value;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }
    bool get(uint8_t& value) {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        if (head_.load(std::memory_order_acquire) == tail) return false;
        value = data_[tail & (kSize - 1)];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }
    uint32_t used() const {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }
    uint32_t space() const { return kSize - used(); }

private:
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    uint8_t data_[kSize];
};
