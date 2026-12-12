/**************************************************************************/
/*  ifaddrs.h                                                             */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#pragma once

// libctru has no getifaddrs(); report the console's one Wi-Fi address
// (gethostid() returns it once soc:u is up).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef IFF_UP
#define IFF_UP 0x1
#endif

struct ifaddrs {
	struct ifaddrs *ifa_next;
	char *ifa_name;
	unsigned int ifa_flags;
	struct sockaddr *ifa_addr;
	struct sockaddr *ifa_netmask;
	struct sockaddr *ifa_dstaddr;
	void *ifa_data;
};

static inline int getifaddrs(struct ifaddrs **r_ifap) {
	long id = gethostid();
	if (id == 0 || id == -1) {
		*r_ifap = NULL;
		return -1;
	}
	struct {
		struct ifaddrs ifa;
		struct sockaddr_in addr;
		char name[8];
	} *blk = (decltype(blk))calloc(1, sizeof(*blk));
	if (!blk) {
		return -1;
	}
	blk->addr.sin_family = AF_INET;
	blk->addr.sin_addr.s_addr = (in_addr_t)id;
	strcpy(blk->name, "wlan0");
	blk->ifa.ifa_name = blk->name;
	blk->ifa.ifa_flags = IFF_UP;
	blk->ifa.ifa_addr = (struct sockaddr *)&blk->addr;
	*r_ifap = &blk->ifa;
	return 0;
}

static inline void freeifaddrs(struct ifaddrs *p_ifa) {
	free(p_ifa);
}
