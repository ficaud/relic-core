// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TEST_ZEPHYR_SOCKET_H
#define TEST_ZEPHYR_SOCKET_H
#include <sys/socket.h>
#include <sys/time.h>
#define zsock_timeval    timeval
#define zsock_setsockopt setsockopt
#define zsock_recv       recv
#endif
