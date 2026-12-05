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

#include "nt.hpp"
#include "rtl.hpp"
#include "halp.hpp"


static INITIALIZE_GLOBAL_CRITICAL_SECTION(NtSetTimeLock);

EXPORTNUM(228) NTSTATUS XBOXAPI NtSetSystemTime
(
	PLARGE_INTEGER SystemTime,
	PLARGE_INTEGER PreviousTime
)
{
	if ((SystemTime->HighPart < 0) || (SystemTime->HighPart > 0x20000000)) {
		return STATUS_INVALID_PARAMETER;
	}

	RtlEnterCriticalSectionAndRegion(&NtSetTimeLock);

	LARGE_INTEGER NewSystemTime = *SystemTime, OldSystemTime;
	KeSetSystemTime(&NewSystemTime, &OldSystemTime);
	TIME_FIELDS TimeFields;
	RtlTimeToTimeFields(&NewSystemTime, &TimeFields);
	HalpWriteCmosTime(&TimeFields);
	HalpSetCmosAsValid();

	if (PreviousTime) {
		*PreviousTime = OldSystemTime;
	}

	RtlLeaveCriticalSectionAndRegion(&NtSetTimeLock);

	return STATUS_SUCCESS;
}
