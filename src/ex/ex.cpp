/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2022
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

#include "ex.hpp"
#include "ke.hpp"
#include "ob.hpp"
#include "nt.hpp"
#include "obp.hpp"
#include "rtl.hpp"
#include "eeprom.hpp"
#include "hdd/hdd.hpp"
#include <string.h>


static INITIALIZE_GLOBAL_CRITICAL_SECTION(ExpEepromLock);

EXPORTNUM(19) LARGE_INTEGER XBOXAPI ExInterlockedAddLargeInteger
(
	PLARGE_INTEGER Addend,
	LARGE_INTEGER Increment,
	PKSPIN_LOCK Lock
)
{
	DBG_UNREFERENCED_LOCAL_VARIABLE(Lock);

	DWORD OldEflags = save_int_state_and_disable();

	LARGE_INTEGER OldValue = *Addend;
	Addend->QuadPart += Increment.QuadPart;

	restore_int_state(OldEflags);

	return OldValue;
}

EXPORTNUM(20) VOID FASTCALL ExInterlockedAddLargeStatistic
(
	PLARGE_INTEGER Addend,
	ULONG Increment
)
{
	DWORD OldEflags = save_int_state_and_disable();

	Addend->QuadPart += Increment;

	restore_int_state(OldEflags);
}

EXPORTNUM(21) __declspec(naked) LONGLONG FASTCALL ExInterlockedCompareExchange64
(
	PLONGLONG Destination,
	PLONGLONG Exchange,
	PLONGLONG Comparand
)
{
	// clang-format off
	__asm {
		push ebx
		push esi
		push edi
		mov  esi, ecx
		mov  edi, edx
		mov  eax, [esp + 16]
		mov  ebx, [edi]
		mov  ecx, [edi+4]
		mov  edx, [eax+4]
		mov  eax, [eax]
		cmpxchg8b qword ptr [esi]
		pop  edi
		pop  esi
		pop  ebx
		ret 4
	}
	// clang-format on
}

// Source: Cxbx-Reloaded
EXPORTNUM(24) NTSTATUS XBOXAPI ExQueryNonVolatileSetting
(
	DWORD ValueIndex,
	DWORD *Type,
	PVOID Value,
	SIZE_T ValueLength,
	PSIZE_T ResultLength
)
{
	NTSTATUS Status = STATUS_SUCCESS;
	PVOID ValueAddr = nullptr;
	INT ValueType;
	SIZE_T ActualLength;

	if (ValueIndex == XC_FACTORY_GAME_REGION) {
		ValueAddr = &XboxFactoryGameRegion;
		ValueType = REG_DWORD;
		ActualLength = sizeof(ULONG);
	}
	else {
		const EepromInfo *Info = ExpFindEepromInfo((XC_VALUE_INDEX)ValueIndex);
		if (Info) {
			ValueAddr = (PVOID)((PUCHAR)&CachedEeprom + Info->ValueOffset);
			ValueType = Info->ValueType;
			ActualLength = Info->ValueLength;
		}
	}

	if (ValueAddr) {
		if (ResultLength) {
			*ResultLength = ActualLength;
		}

		if (ValueLength >= ActualLength) {
			RtlEnterCriticalSectionAndRegion(&ExpEepromLock);

			if (ExpVerifyEepromIntegrity((XC_VALUE_INDEX)ValueIndex)) {
				*Type = ValueType;
				memset(Value, 0, ValueLength);
				memcpy(Value, ValueAddr, ActualLength);
			}
			else {
				Status = STATUS_DEVICE_DATA_ERROR;
			}

			RtlLeaveCriticalSectionAndRegion(&ExpEepromLock);
		}
		else {
			Status = STATUS_BUFFER_TOO_SMALL;
		}
	}
	else {
		Status = STATUS_OBJECT_NAME_NOT_FOUND;
	}

	return Status;
}

EXPORTNUM(25) NTSTATUS XBOXAPI ExReadWriteRefurbInfo
(
	XBOX_REFURB_INFO *RefurbInfo,
	ULONG ValueLength,
	BOOLEAN DoWrite
)
{
	if (ValueLength != sizeof(XBOX_REFURB_INFO)) {
		return STATUS_INVALID_PARAMETER;
	}

	OBJECT_ATTRIBUTES ObjectAttributes;
	INITIALIZE_GLOBAL_OBJECT_STRING(Partition0, "\\Device\\Harddisk0\\partition0");
	InitializeObjectAttributes(&ObjectAttributes, &Partition0, OBJ_CASE_INSENSITIVE, nullptr);

	HANDLE Handle;
	IO_STATUS_BLOCK IoStatusBlock;
	NTSTATUS Status = NtOpenFile(&Handle,
		GENERIC_READ | (DoWrite ? GENERIC_WRITE : 0) | SYNCHRONIZE,
		&ObjectAttributes,
		&IoStatusBlock,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		FILE_SYNCHRONOUS_IO_ALERT
	);

	if (NT_SUCCESS(Status)) {
		CHAR Buffer[HDD_SECTOR_SIZE];
		LARGE_INTEGER RefurbOffset{ .QuadPart = HDD_REFURB_OFFSET };

		if (DoWrite) {
			memset(Buffer, 0, sizeof(Buffer));
			memcpy(Buffer, RefurbInfo, sizeof(XBOX_REFURB_INFO));
			Status = NtWriteFile(Handle, nullptr, nullptr, nullptr, &IoStatusBlock, Buffer, HDD_SECTOR_SIZE, &RefurbOffset);
		}
		else {
			Status = NtReadFile(Handle, nullptr, nullptr, nullptr, &IoStatusBlock, Buffer, HDD_SECTOR_SIZE, &RefurbOffset);
			if (NT_SUCCESS(Status)) {
				if (PXBOX_REFURB_INFO(Buffer)->Signature != XBOX_REFURB_INFO_SIGNATURE) {
					memset(RefurbInfo, 0, sizeof(XBOX_REFURB_INFO));
				}
				else {
					memcpy(RefurbInfo, Buffer, sizeof(XBOX_REFURB_INFO));
				}
			}
		}
		NtClose(Handle);
	}

	return Status;
}

// Source: Cxbx-Reloaded
EXPORTNUM(29) NTSTATUS XBOXAPI ExSaveNonVolatileSetting
(
	DWORD ValueIndex,
	DWORD Type,
	PVOID Value,
	SIZE_T ValueLength
)
{
	NTSTATUS Status = STATUS_SUCCESS;
	PVOID ValueAddr = nullptr;
	DWORD ResultLength = 0;

	if (ValueIndex == XC_ENCRYPTED_SECTION) {
		return STATUS_OBJECT_NAME_NOT_FOUND;
	}

	if ((XboxType == CONSOLE_DEVKIT) || (ValueIndex <= XC_MAX_OS) || (ValueIndex > XC_MAX_FACTORY)) {
		const EepromInfo *Info = ExpFindEepromInfo((XC_VALUE_INDEX)ValueIndex);
		if (Info) {
			ValueAddr = (PVOID)((PUCHAR)&CachedEeprom + Info->ValueOffset);
			ResultLength = Info->ValueLength;
		};
	}

	if (ValueAddr) {
		if (ValueLength <= ResultLength) {
			RtlEnterCriticalSectionAndRegion(&ExpEepromLock);

			memset(ValueAddr, 0, ResultLength);
			memcpy(ValueAddr, Value, ValueLength);

			if (ValueIndex == XC_FACTORY_GAME_REGION) {
				XboxFactoryGameRegion = *(PULONG)Value;
			}

			ExpGenEepromSectionChecksums(&CachedEeprom);

			RtlLeaveCriticalSectionAndRegion(&ExpEepromLock);
		}
		else {
			Status = STATUS_INVALID_PARAMETER;
		}
	}
	else {
		Status = STATUS_OBJECT_NAME_NOT_FOUND;
	}

	return Status;
}

EXPORTNUM(32) PLIST_ENTRY FASTCALL ExfInterlockedInsertHeadList
(
	PLIST_ENTRY ListHead,
	PLIST_ENTRY ListEntry
)
{
	DWORD OldEflags = save_int_state_and_disable();

	PLIST_ENTRY FirstEntry = ListHead->Flink;
	InsertHeadList(ListHead, ListEntry);

	restore_int_state(OldEflags);

	return FirstEntry == ListHead ? nullptr : FirstEntry;
}

EXPORTNUM(33) PLIST_ENTRY FASTCALL ExfInterlockedInsertTailList
(
	PLIST_ENTRY ListHead,
	PLIST_ENTRY ListEntry
)
{
	DWORD OldEflags = save_int_state_and_disable();

	PLIST_ENTRY LastEntry = ListHead->Blink;
	InsertTailList(ListHead, ListEntry);

	restore_int_state(OldEflags);

	return LastEntry == ListHead ? nullptr : LastEntry;
}

EXPORTNUM(34) PLIST_ENTRY FASTCALL ExfInterlockedRemoveHeadList
(
	PLIST_ENTRY ListHead
)
{
	DWORD OldEflags = save_int_state_and_disable();

	PLIST_ENTRY RemovedEntry = nullptr;
	if (IsListEmpty(ListHead) == FALSE) {
		RemovedEntry = RemoveHeadList(ListHead);
	}

	restore_int_state(OldEflags);

	return RemovedEntry;
}

EXPORTNUM(51) LONG FASTCALL InterlockedCompareExchange
(
	volatile PLONG Destination,
	LONG  Exchange,
	LONG  Comparand
)
{
	// clang-format off
	__asm {
		mov eax, Comparand
		cmpxchg [ecx], edx
	}
	// clang-format on
}

EXPORTNUM(52) LONG FASTCALL InterlockedDecrement
(
	volatile PLONG Addend
)
{
	// clang-format off
	__asm {
		or eax, 0xFFFFFFFF
		xadd [ecx], eax
		dec eax
	}
	// clang-format on
}

EXPORTNUM(53) LONG FASTCALL InterlockedIncrement
(
	volatile PLONG Addend
)
{
	// clang-format off
	__asm {
		mov eax, 1
		xadd [ecx], eax
		inc eax
	}
	// clang-format on
}

EXPORTNUM(54) LONG FASTCALL InterlockedExchange
(
	volatile PLONG Destination,
	LONG Value
)
{
	// clang-format off
	__asm {
		mov eax, Value
		xchg [ecx], eax
	}
	// clang-format on
}

EXPORTNUM(55) LONG FASTCALL InterlockedExchangeAdd
(
	volatile PLONG Addend,
	LONG Value
)
{
	// clang-format off
	__asm {
		xadd [ecx], edx
		mov eax, edx
	}
	// clang-format on
}

PVOID XBOXAPI InterlockedCompareExchangePointer(PVOID volatile *Destination, PVOID Exchange, PVOID Comparand)
{
	PVOID Result;

	// clang-format off
	__asm {
		mov edx, Destination
		mov ecx, Exchange
		mov eax, Comparand
		cmpxchg [edx], ecx
		mov Result, eax
	}
	// clang-format on

	return Result;
}
