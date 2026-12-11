/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2018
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

#pragma once

#include "..\types.hpp"


#define A_SHA_DIGEST_LEN 20

// Our implementation of SHA does not use the first two members Flag and Hash
struct SHA_CTX {
	ULONG FinishFlag;
	BYTE Hash[A_SHA_DIGEST_LEN];
	ULONG State[5];
	ULONG Count[2];
	UCHAR Buffer[64];
};
using PSHA_CTX = SHA_CTX *;

struct RC4_CONTEXT {
	unsigned char state[256];
	unsigned char x, y;
};

struct BSAFE_KEY {
	DWORD magic;
	DWORD keylen;
	DWORD bitlen;
	DWORD datalen;
	DWORD pubexp;
};
using PBSAFE_KEY = BSAFE_KEY *;

void XBOXAPI A_SHAInit(PSHA_CTX Context);
void XBOXAPI A_SHAUpdate(PSHA_CTX Context, const unsigned char *Buffer, UINT BufferSize);
void XBOXAPI A_SHAFinal(PSHA_CTX Context, PULONG Result);
void XBOXAPI A_SHACalculate(const unsigned char *Buffer, UINT BufferSize, PULONG Digest);
void XBOXAPI rc4_init(RC4_CONTEXT *a4i, const unsigned char *key, unsigned int keyLen);
void XBOXAPI rc4_crypt(RC4_CONTEXT *a4i, unsigned char *inoutString, unsigned int length);
unsigned XBOXAPI bsafe_enc_public(const uint8_t *key, const uint8_t *buff_in, uint8_t *buff_out);
unsigned XBOXAPI bsafe_dec_private(const uint8_t *key, const uint8_t *in, uint8_t *out);
unsigned XBOXAPI legacy_verify_sha1(const unsigned char *sig_le, const uint8_t *key, const unsigned char *digest);
unsigned XBOXAPI exp_mod(uint8_t *pA, uint8_t *pB, uint8_t *pC, uint8_t *pD, size_t N);
void XBOXAPI des_key_set_parity(uint8_t *key);
void XBOXAPI des_set_key(uint32_t cipher, uint8_t *table, const uint8_t *key);
void XBOXAPI des_crypt_ecb(uint32_t cipher, uint8_t *buff_out, uint8_t *buff_in, uint8_t *table, uint32_t op);
void XBOXAPI des_crypt_cbc(uint32_t cipher, size_t in_len, uint8_t *buff_out, uint8_t *buff_in, uint8_t *table, uint32_t op, uint8_t *iv);

// Source: Cxbx-Reloaded
/* Function pointers which point to all the kernel crypto functions. Used by PCRYPTO_VECTOR. */
using pfXcSHAInit = VOID(XBOXAPI *)(PUCHAR pbSHAContext);
using pfXcSHAUpdate = VOID(XBOXAPI *)(PUCHAR pbSHAContext, PUCHAR pbInput, ULONG dwInputLength);
using pfXcSHAFinal = VOID(XBOXAPI *)(PUCHAR pbSHAContext, PUCHAR pbDigest);
using pfXcRC4Key = VOID(XBOXAPI *)(PUCHAR pbKeyStruct, ULONG dwKeyLength, PUCHAR pbKey);
using pfXcRC4Crypt = VOID(XBOXAPI *)(PUCHAR pbKeyStruct, ULONG dwInputLength, PUCHAR pbInput);
using pfXcHMAC = VOID(XBOXAPI *)(PBYTE pbKeyMaterial, ULONG cbKeyMaterial, PBYTE pbData, ULONG cbData, PBYTE pbData2, ULONG cbData2, PBYTE HmacData);
using pfXcPKEncPublic = ULONG(XBOXAPI *)(PUCHAR pbPubKey, PUCHAR pbInput, PUCHAR pbOutput);
using pfXcPKDecPrivate = ULONG(XBOXAPI *)(PUCHAR pbPrvKey, PUCHAR pbInput, PUCHAR pbOutput);
using pfXcPKGetKeyLen = ULONG(XBOXAPI *)(PUCHAR pbPubKey);
using pfXcVerifyPKCS1Signature = BOOLEAN(XBOXAPI *)(PUCHAR pbSig, PUCHAR pbPubKey, PUCHAR pbDigest);
using pfXcModExp = ULONG(XBOXAPI *)(LPDWORD pA, LPDWORD pB, LPDWORD pC, LPDWORD pD, ULONG dwN);
using pfXcDESKeyParity = VOID(XBOXAPI *)(PUCHAR pbKey, ULONG dwKeyLength);
using pfXcKeyTable = VOID(XBOXAPI *)(ULONG dwCipher, PUCHAR pbKeyTable, PUCHAR pbKey);
using pfXcBlockCrypt = VOID(XBOXAPI *)(ULONG dwCipher, PUCHAR pbOutput, PUCHAR pbInput, PUCHAR pbKeyTable, ULONG dwOp);
using pfXcBlockCryptCBC = VOID(XBOXAPI *)(ULONG dwCipher, ULONG dwInputLength, PUCHAR pbOutput, PUCHAR pbInput, PUCHAR pbKeyTable, ULONG dwOp, PUCHAR pbFeedback);
using pfXcCryptService = ULONG(XBOXAPI *)(ULONG dwOp, PVOID pArgs);

struct CRYPTO_VECTOR {
	pfXcSHAInit pXcSHAInit;
	pfXcSHAUpdate pXcSHAUpdate;
	pfXcSHAFinal pXcSHAFinal;
	pfXcRC4Key pXcRC4Key;
	pfXcRC4Crypt pXcRC4Crypt;
	pfXcHMAC pXcHMAC;
	pfXcPKEncPublic pXcPKEncPublic;
	pfXcPKDecPrivate pXcPKDecPrivate;
	pfXcPKGetKeyLen pXcPKGetKeyLen;
	pfXcVerifyPKCS1Signature pXcVerifyPKCS1Signature;
	pfXcModExp pXcExpMod;
	pfXcDESKeyParity pXcDESKeyParity;
	pfXcKeyTable pXcKeyTable;
	pfXcBlockCrypt pXcBlockCrypt;
	pfXcBlockCryptCBC pXcBlockCryptCBC;
	pfXcCryptService pXcCryptService;
};
using PCRYPTO_VECTOR = CRYPTO_VECTOR *;


#ifdef __cplusplus
extern "C" {
#endif

EXPORTNUM(335) DLLEXPORT VOID XBOXAPI XcSHAInit
(
	PUCHAR pbSHAContext
);

EXPORTNUM(336) DLLEXPORT VOID XBOXAPI XcSHAUpdate
(
	PUCHAR pbSHAContext,
	PUCHAR pbInput,
	ULONG dwInputLength
);

EXPORTNUM(337) DLLEXPORT VOID XBOXAPI XcSHAFinal
(
	PUCHAR pbSHAContext,
	PUCHAR pbDigest
);

EXPORTNUM(338) DLLEXPORT VOID XBOXAPI XcRC4Key
(
	PUCHAR pbKeyStruct,
	ULONG dwKeyLength,
	PUCHAR pbKey
);

EXPORTNUM(339) DLLEXPORT VOID XBOXAPI XcRC4Crypt
(
	PUCHAR pbKeyStruct,
	ULONG dwInputLength,
	PUCHAR pbInput
);

EXPORTNUM(340) DLLEXPORT VOID XBOXAPI XcHMAC
(
	PBYTE pbKeyMaterial,
	ULONG cbKeyMaterial,
	PBYTE pbData,
	ULONG cbData,
	PBYTE pbData2,
	ULONG cbData2,
	PBYTE pbDigest
);

EXPORTNUM(341) DLLEXPORT ULONG XBOXAPI XcPKEncPublic
(
	PUCHAR pbPubKey,
	PUCHAR pbInput,
	PUCHAR pbOutput
);

EXPORTNUM(342) DLLEXPORT ULONG XBOXAPI XcPKDecPrivate
(
	PUCHAR pbPrvKey,
	PUCHAR pbInput,
	PUCHAR pbOutput
);

EXPORTNUM(343) DLLEXPORT ULONG XBOXAPI XcPKGetKeyLen
(
	PUCHAR pbPubKey
);

EXPORTNUM(344) DLLEXPORT BOOLEAN XBOXAPI XcVerifyPKCS1Signature
(
	PUCHAR pbSig,
	PUCHAR pbPubKey,
	PUCHAR pbDigest
);

EXPORTNUM(345) DLLEXPORT ULONG XBOXAPI XcModExp
(
	LPDWORD pA,
	LPDWORD pB,
	LPDWORD pC,
	LPDWORD pD,
	ULONG dwN
);

EXPORTNUM(346) DLLEXPORT VOID XBOXAPI XcDESKeyParity
(
	PUCHAR pbKey,
	ULONG dwKeyLength
);

EXPORTNUM(347) DLLEXPORT VOID XBOXAPI XcKeyTable
(
	ULONG dwCipher,
	PUCHAR pbKeyTable,
	PUCHAR pbKey
);

EXPORTNUM(348) DLLEXPORT VOID XBOXAPI XcBlockCrypt
(
	ULONG dwCipher,
	PUCHAR pbOutput,
	PUCHAR pbInput,
	PUCHAR pbKeyTable,
	ULONG dwOp
);

EXPORTNUM(349) DLLEXPORT VOID XBOXAPI XcBlockCryptCBC
(
	ULONG dwCipher,
	ULONG dwInputLength,
	PUCHAR pbOutput,
	PUCHAR pbInput,
	PUCHAR pbKeyTable,
	ULONG dwOp,
	PUCHAR pbFeedback
);

EXPORTNUM(350) DLLEXPORT ULONG XBOXAPI XcCryptService
(
	ULONG dwOp,
	VOID *pArgs
);

EXPORTNUM(351) DLLEXPORT VOID XBOXAPI XcUpdateCrypto
(
	PCRYPTO_VECTOR pNewVector,
	PCRYPTO_VECTOR pROMVector
);

#ifdef __cplusplus
}
#endif
