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

#include "kernel_mbedtls_ext.h"
#include "ex.hpp"
#include "rtl.hpp"


void *kcalloc(size_t num, size_t size)
{
	SIZE_T tot = num * size;
	PVOID ptr = ExAllocatePoolWithTag(tot, 'debM');
	if (ptr) {
		SecureZeroMemory(ptr, tot);
	}

	return ptr;
}

void kfree(void *ptr)
{
	ExFreePool(ptr);
}

unsigned short _kbyteswap_ushort(unsigned short val)
{
	return RtlUshortByteSwap(val);
}

unsigned long _kbyteswap_ulong(unsigned long val)
{
	return RtlUlongByteSwap(val);
}

unsigned __int64 _kbyteswap_uint64(unsigned __int64 val)
{
	return ((val & 0x00000000000000FFULL) << 56) |
		((val & 0x000000000000FF00ULL) << 40) |
		((val & 0x0000000000FF0000ULL) << 24) |
		((val & 0x00000000FF000000ULL) <<  8) |
		((val & 0x000000FF00000000ULL) >>  8) |
		((val & 0x0000FF0000000000ULL) >> 24) |
		((val & 0x00FF000000000000ULL) >> 40) |
		((val & 0xFF00000000000000ULL) >> 56);
}
