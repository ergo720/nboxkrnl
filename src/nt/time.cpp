/*
* SPDX-License-Identifier: GPL-2.0+
*
* PatrickvL              Copyright (c) 2026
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

#include "nt.hpp"
#include "rtl.hpp"
#include "halp.hpp"
#include "..\kernel.hpp"


EXPORTNUM(228) NTSTATUS XBOXAPI NtSetSystemTime
(
	PLARGE_INTEGER SystemTime,
	PLARGE_INTEGER PreviousTime
)
{
	LARGE_INTEGER OldTime;

	if (SystemTime) {
		LARGE_INTEGER NewTime = *SystemTime;
		if (NewTime.HighPart & 0xF0000000) {
			// Negative, or too large for KeSetSystemTime
			return STATUS_INVALID_PARAMETER;
		}

		// Update the CMOS clock first, so that the new time survives a reboot, and then the kernel time
		TIME_FIELDS TimeFields;
		RtlTimeToTimeFields(&NewTime, &TimeFields);
		HalpWriteCmosTime(&TimeFields);
		KeSetSystemTime(&NewTime, &OldTime);
	}
	else {
		KeQuerySystemTime(&OldTime);
	}

	if (PreviousTime) {
		*PreviousTime = OldTime;
	}

	return STATUS_SUCCESS;
}
