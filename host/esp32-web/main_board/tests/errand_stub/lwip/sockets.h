/*
 * sockets.h
 * Description: one connection to an instrument that errand_test.cpp plays. Names of its own, the PC has some of them
 * Status: complete
 * Required: errand_test.cpp, which has what is only declared here
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <time.h>

#include "../errand_idf.h"

struct fake_timeval {
    time_t tv_sec;
    long tv_usec;
};
struct fake_sockaddr {};
struct fake_sockaddr_in {
    int sin_family, sin_port;
    struct {
        uint32_t s_addr;
    } sin_addr;
};
struct fake_fd_set {};
using fake_socklen_t = unsigned;

int fake_socket();
int fake_connect(uint32_t ip);
ssize_t fake_send(const void *data, size_t len);
ssize_t fake_recv(void *data, size_t room);
int fake_close(int s);
// No macros: timing.h has a send() of its own
inline ssize_t send(int, const void *data, size_t len, int) { return fake_send(data, len); }
inline ssize_t recv(int, void *data, size_t room, int) { return fake_recv(data, room); }

#undef FD_ZERO
#undef FD_SET
#undef O_NONBLOCK
#undef F_SETFL
#undef EINPROGRESS
#define timeval fake_timeval
#define suseconds_t long
#define sockaddr fake_sockaddr
#define sockaddr_in fake_sockaddr_in
#define fd_set fake_fd_set
#define socklen_t fake_socklen_t
#define AF_INET 2
#define SOCK_STREAM 1
#define IPPROTO_TCP 6
#define SOL_SOCKET 1
#define SO_ERROR 2
#define SO_SNDTIMEO 3
#define SO_RCVTIMEO 4
#define F_SETFL 5
#define O_NONBLOCK 6
#define EINPROGRESS 119
#define FD_ZERO(set) ((void)(set))
#define FD_SET(s, set) ((void)(s), (void)(set))
#define htons(port) (port)
#define socket(family, type, protocol) fake_socket()
#define connect(s, to, size) fake_connect(reinterpret_cast<fake_sockaddr_in *>(to)->sin_addr.s_addr)
#define select(n, in, out, err, wait) ((void)(wait), 1)
#define fcntl(s, what, value) ((void)(s))
#define getsockopt(s, level, what, value, size) ((void)(size), *(value) = 0)
#define setsockopt(s, level, what, value, size) ((void)(value))
#define close(s) fake_close(s)
