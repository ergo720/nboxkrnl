/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2026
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

#include "eeprom.hpp"
#include "xc.hpp"
#include "kernel_mbedtls_ext.h"
#include <assert.h>
#include <string.h>

#define XC_END_MARKER (XC_VALUE_INDEX)-1

#define EEPROM_INFO_ENTRY(XC, Member, REG_Type) \
	{ XC, offsetof(XBOX_EEPROM, Member), REG_Type, sizeof(((XBOX_EEPROM *)0)->Member) }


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


const EepromInfo *ExpFindEepromInfo(XC_VALUE_INDEX Index)
{
	for (int i = 0; EepromInfos[i].Index != XC_END_MARKER; ++i) {
		if (EepromInfos[i].Index == Index) {
			return &EepromInfos[i];
		}
	}

	return nullptr;
}

static VOID ExpGenEepromChecksum(PUCHAR OutBuffer, PUCHAR InputBuffer, ULONG Length)
{
	BYTE Buffer[260];
	NT_ASSERT(Length <= (sizeof(Buffer) - 4));

	memset(OutBuffer, 0x00, 4);
	memset(Buffer, 0x00, Length + 4);
	memcpy(Buffer + 0x01, InputBuffer, Length - 1);
	memcpy(Buffer, InputBuffer + Length - 1, 0x01);

	for (unsigned pos = 0; pos < 4; ++pos) {
		USHORT CRCPosVal = 0xFFFF;
		for (unsigned l = pos; l < Length; l += 4) {
			CRCPosVal -= *(PUSHORT)(&Buffer[l]);
		}
		CRCPosVal &= 0xFF00;
		OutBuffer[pos] = (UCHAR)(CRCPosVal >> 8);
	}
}

VOID ExpGenEepromSectionChecksums(XBOX_EEPROM *Eeprom)
{
	const ULONG FactorySize = sizeof(Eeprom->FactorySettings) - sizeof(Eeprom->FactorySettings.Checksum);
	const ULONG UserSize = sizeof(Eeprom->UserSettings) - sizeof(Eeprom->UserSettings.Checksum);

	ExpGenEepromChecksum(
		(PUCHAR)&Eeprom->FactorySettings.Checksum,
		(PUCHAR)&Eeprom->FactorySettings.SerialNumber[0],
		FactorySize
	);
	ExpGenEepromChecksum(
		(PUCHAR)&Eeprom->UserSettings.Checksum,
		(PUCHAR)&Eeprom->UserSettings.TimeZoneBias,
		UserSize
	);
}

static ULONG ExpGenEepromSectionChecksum(const ULONG *SectionData, ULONG SectionDataLength)
{
	const ULONG Bitmask = 0xFFFFFFFF;
	const ULONG NumDwords = SectionDataLength >> 2;
	ULONGLONG Checksum = 0;
	ULONG CarryCount = 0;

	for (ULONG LoopCount = NumDwords; LoopCount > 0; LoopCount--) {
		Checksum += *SectionData;
		if (Checksum > Bitmask) {
			CarryCount++;
			Checksum &= Bitmask;
		}
		SectionData++;
	}

	Checksum += CarryCount;
	if (Checksum > Bitmask) {
		Checksum += 1;
	}

	return (ULONG)(Checksum & Bitmask);
}

BOOL ExpVerifyEepromIntegrity(XC_VALUE_INDEX Index)
{
	const ULONG ValidChecksum = 0xFFFFFFFF;
	const PULONG UserSettings = (PULONG)&CachedEeprom.UserSettings;
	const PULONG FactorySettings = (PULONG)&CachedEeprom.FactorySettings;
	ULONG Checksum = 0;

	if ((Index == XC_FACTORY_GAME_REGION) || (Index == XC_ENCRYPTED_SECTION) || (Index == XC_MAX_ALL)) {
		return true;
	}

	if ((Index >= XC_TIMEZONE_BIAS) && (Index <= XC_MAX_OS)) {
		Checksum = ExpGenEepromSectionChecksum(UserSettings, sizeof(CachedEeprom.UserSettings));
	}
	else if ((Index >= XC_FACTORY_START_INDEX) && (Index <= XC_MAX_FACTORY)) {
		Checksum = ExpGenEepromSectionChecksum(FactorySettings, sizeof(CachedEeprom.FactorySettings));
	}

	return Checksum == ValidChecksum;
}

BOOL ExpDecryptEeprom(BOOL ErrorIsFatal)
{
	XBOX_ENCRYPTED_SETTINGS EncryptedSettings;
	UCHAR AllZeros[8] = { 0 };
	ULONG Scratch;

	memcpy(&EncryptedSettings, &CachedEeprom.EncryptedSettings, sizeof(EncryptedSettings));

	// Devkits can have the encrypted portion already decrypted if their confounder is all zeros
	if ((XboxType != CONSOLE_DEVKIT) || (memcmp(CachedEeprom.EncryptedSettings.Confounder, AllZeros, 8) != 0)) {
		PUCHAR Data = EncryptedSettings.HDKey;
		ULONG DataLength = sizeof(EncryptedSettings.HDKey) + sizeof(EncryptedSettings.GameRegion);
		
		UCHAR Digest[A_SHA_DIGEST_LEN];
		XcHMAC(XboxEEPROMKey, XBOX_KEY_LENGTH, EncryptedSettings.Checksum, A_SHA_DIGEST_LEN, nullptr, 0, Digest);

		RC4_CONTEXT Context;
		rc4_init(&Context, Digest, A_SHA_DIGEST_LEN);
		rc4_crypt(&Context, EncryptedSettings.Confounder, 8);
		rc4_crypt(&Context, Data, DataLength);

		XcHMAC(XboxEEPROMKey, XBOX_KEY_LENGTH, EncryptedSettings.Confounder, 8, Data, DataLength, Digest); // overwrites rc4 decryption key

		if (memcmp(Digest, EncryptedSettings.Checksum, A_SHA_DIGEST_LEN) != 0) {
			goto Error;
		}
	}

	memcpy(XboxHDKey, EncryptedSettings.HDKey, XBOX_KEY_LENGTH);
	XboxFactoryGameRegion = EncryptedSettings.GameRegion;

	if (XboxFactoryGameRegion == 0) {
		XboxFactoryGameRegion = XC_GAME_REGION_MANUFACTURING;
	}

	Scratch = XboxFactoryGameRegion & ~XC_GAME_REGION_MANUFACTURING;
	if ((Scratch & (Scratch - 1)) != 0) { // only one region allowed
		goto Error;
	}

	SecureZeroMemory(&EncryptedSettings, sizeof(EncryptedSettings));

	return true;

Error:
	OutputToHost("Failed to decrypt the EEPROM");
	if (ErrorIsFatal) {
		// TODO: flash the LED to indicate eeprom error
		XboxFactoryGameRegion = XC_GAME_REGION_MANUFACTURING;
	}
	else {
		memset(XboxHDKey, 0, XBOX_KEY_LENGTH);
		XboxFactoryGameRegion = XC_GAME_REGION_NA;
	}

	SecureZeroMemory(&EncryptedSettings, sizeof(EncryptedSettings));
	return !ErrorIsFatal;
}
