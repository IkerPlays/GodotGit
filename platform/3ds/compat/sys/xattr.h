/**************************************************************************/
/*  xattr.h                                                               */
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

// 3DS file systems have no extended attributes.
#include <errno.h>
#include <sys/types.h>
static inline ssize_t getxattr(const char *p, const char *n, void *v, size_t s) {
	(void)p;
	(void)n;
	(void)v;
	(void)s;
	errno = ENOTSUP;
	return -1;
}
static inline int setxattr(const char *p, const char *n, const void *v, size_t s, int f) {
	(void)p;
	(void)n;
	(void)v;
	(void)s;
	(void)f;
	errno = ENOTSUP;
	return -1;
}
static inline int removexattr(const char *p, const char *n) {
	(void)p;
	(void)n;
	errno = ENOTSUP;
	return -1;
}
static inline ssize_t listxattr(const char *p, char *l, size_t s) {
	(void)p;
	(void)l;
	(void)s;
	errno = ENOTSUP;
	return -1;
}
