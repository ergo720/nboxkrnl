/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2026
*
* This program is free software; you can redistribute it
* and/or modify it under the terms of the GNU General Public
* License as published by the Free Software Foundation; either
* version 2 of the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty
* of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software Foundation, Inc.,
* 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*/

#include <stdint.h>
#include <stddef.h>
#include "nanoprintf.h"

#ifdef __cplusplus
extern "C" {
#endif

void *kcalloc(size_t num, size_t size);
void kfree(void *ptr);

unsigned short _kbyteswap_ushort(unsigned short val);
unsigned long _kbyteswap_ulong(unsigned long val);
unsigned __int64 _kbyteswap_uint64(unsigned __int64 val);

static inline void *SecureZeroMemory(void *ptr, size_t cnt)
{
	volatile char *cur_ptr = (volatile char *)ptr;
	volatile char *end_ptr = (volatile char *)ptr + cnt;

	while (cur_ptr < end_ptr) {
		*cur_ptr = 0;
		cur_ptr++;
	}

	return ptr;
}

#ifdef __cplusplus
}
#endif
