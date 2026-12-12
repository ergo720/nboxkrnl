/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2022
* PatrickvL              Copyright (c) 2017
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
#include "hdd/hdd.hpp"
#include <string.h>

#define XC_END_MARKER (XC_VALUE_INDEX)-1

#define EEPROM_INFO_ENTRY(XC, Member, REG_Type) \
	{ XC, offsetof(XBOX_EEPROM, Member), REG_Type, sizeof(((XBOX_EEPROM *)0)->Member) }


struct EepromInfo {
	XC_VALUE_INDEX Index;
	INT ValueOffset;
	INT ValueType;
	INT ValueLength;
};

// Source: Cxbx-Reloaded
static const EepromInfo EepromInfos[] = {
	EEPROM_INFO_ENTRY(XC_TIMEZONE_BIAS,         UserSettings.TimeZoneBias,                REG_DWORD),
	EEPROM_INFO_ENTRY(XC_TZ_STD_NAME,           UserSettings.TimeZoneStdName,             REG_BINARY),
	EEPROM_INFO_ENTRY(XC_TZ_STD_DATE,           UserSettings.TimeZoneStdDate,             REG_DWORD),
	EEPROM_INFO_ENTRY(XC_TZ_STD_BIAS,           UserSettings.TimeZoneStdBias,             REG_DWORD),
	EEPROM_INFO_ENTRY(XC_TZ_DLT_NAME,           UserSettings.TimeZoneDltName,             REG_BINARY),
	EEPROM_INFO_ENTRY(XC_TZ_DLT_DATE,           UserSettings.TimeZoneDltDate,             REG_DWORD),
	EEPROM_INFO_ENTRY(XC_TZ_DLT_BIAS,           UserSettings.TimeZoneDltBias,             REG_DWORD),
	EEPROM_INFO_ENTRY(XC_LANGUAGE,              UserSettings.Language,                    REG_DWORD),
	EEPROM_INFO_ENTRY(XC_VIDEO,                 UserSettings.VideoFlags,                  REG_DWORD),
	EEPROM_INFO_ENTRY(XC_AUDIO,                 UserSettings.AudioFlags,                  REG_DWORD),
	EEPROM_INFO_ENTRY(XC_P_CONTROL_GAMES,       UserSettings.ParentalControlGames,        REG_DWORD),
	EEPROM_INFO_ENTRY(XC_P_CONTROL_PASSWORD,    UserSettings.ParentalControlPassword,     REG_DWORD),
	EEPROM_INFO_ENTRY(XC_P_CONTROL_MOVIES,      UserSettings.ParentalControlMovies,       REG_DWORD),
	EEPROM_INFO_ENTRY(XC_ONLINE_IP_ADDRESS,     UserSettings.OnlineIpAddress,             REG_DWORD),
	EEPROM_INFO_ENTRY(XC_ONLINE_DNS_ADDRESS,    UserSettings.OnlineDnsAddress,            REG_DWORD),
	EEPROM_INFO_ENTRY(XC_ONLINE_DEFAULT_GATEWAY_ADDRESS, UserSettings.OnlineDefaultGatewayAddress, REG_DWORD),
	EEPROM_INFO_ENTRY(XC_ONLINE_SUBNET_ADDRESS, UserSettings.OnlineSubnetMask,            REG_DWORD),
	EEPROM_INFO_ENTRY(XC_MISC,                  UserSettings.MiscFlags,                   REG_DWORD),
	EEPROM_INFO_ENTRY(XC_DVD_REGION,            UserSettings.DvdRegion,                   REG_DWORD),
	// XC_MAX_OS is called to return a complete XBOX_USER_SETTINGS structure
	EEPROM_INFO_ENTRY(XC_MAX_OS,                UserSettings,                             REG_BINARY),
	EEPROM_INFO_ENTRY(XC_FACTORY_SERIAL_NUMBER, FactorySettings.SerialNumber,             REG_BINARY),
	EEPROM_INFO_ENTRY(XC_FACTORY_ETHERNET_ADDR, FactorySettings.EthernetAddr,             REG_BINARY),
	EEPROM_INFO_ENTRY(XC_FACTORY_ONLINE_KEY,    FactorySettings.OnlineKey,                REG_BINARY),
	EEPROM_INFO_ENTRY(XC_FACTORY_AV_REGION,     FactorySettings.AVRegion,                 REG_DWORD),
	// Note : XC_FACTORY_GAME_REGION is linked to a separate ULONG XboxFactoryGameRegion (of type REG_DWORD)
	EEPROM_INFO_ENTRY(XC_FACTORY_GAME_REGION,   EncryptedSettings.GameRegion,             REG_DWORD),
	EEPROM_INFO_ENTRY(XC_ENCRYPTED_SECTION,     EncryptedSettings,                        REG_BINARY),
	{ XC_MAX_ALL, 0, REG_BINARY, sizeof(XBOX_EEPROM) },
	{ XC_END_MARKER }
};

static INITIALIZE_GLOBAL_CRITICAL_SECTION(ExpEepromLock);

// Source: Cxbx-Reloaded
static const EepromInfo *ExpFindEepromInfo(XC_VALUE_INDEX Index)
{
	for (int i = 0; EepromInfos[i].Index != XC_END_MARKER; ++i) {
		if (EepromInfos[i].Index == Index) {
			return &EepromInfos[i];
		}
	}

	return nullptr;
}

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

			*Type = ValueType;
			memset(Value, 0, ValueLength);
			memcpy(Value, ValueAddr, ActualLength);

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

EXPORTNUM(25) NTSTATUS ExReadWriteRefurbInfo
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
