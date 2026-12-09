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

#include "xc.hpp"
#include <string.h>


 // The following are the default implementations of the crypto functions

VOID XBOXAPI JumpedSHAInit
(
	PUCHAR pbSHAContext
)
{
	A_SHAInit((PSHA_CTX)pbSHAContext);
}

VOID XBOXAPI JumpedSHAUpdate
(
	PUCHAR pbSHAContext,
	PUCHAR pbInput,
	ULONG dwInputLength
)
{
	A_SHAUpdate((PSHA_CTX)pbSHAContext, pbInput, dwInputLength);
}

VOID XBOXAPI JumpedSHAFinal
(
	PUCHAR pbSHAContext,
	PUCHAR pbDigest
)
{
	A_SHAFinal((PSHA_CTX)pbSHAContext, (PULONG)pbDigest);
}

VOID XBOXAPI JumpedRC4Key
(
	PUCHAR pbKeyStruct,
	ULONG dwKeyLength,
	PUCHAR pbKey
)
{
	rc4_init((RC4_CONTEXT *)pbKeyStruct, pbKey, dwKeyLength);
}

VOID XBOXAPI JumpedRC4Crypt
(
	PUCHAR pbKeyStruct,
	ULONG dwInputLength,
	PUCHAR pbInput
)
{
	rc4_crypt((RC4_CONTEXT *)pbKeyStruct, pbInput, dwInputLength);
}

VOID XBOXAPI JumpedHMAC
(
	PBYTE pbKeyMaterial,
	ULONG cbKeyMaterial,
	PBYTE pbData,
	ULONG cbData,
	PBYTE pbData2,
	ULONG cbData2,
	PBYTE pbDigest
)
{
	if (cbKeyMaterial > 64) {
		cbKeyMaterial = 64;
	}

	BYTE Pad1[64];
	memset(Pad1, 0, 64);
	memcpy(Pad1, pbKeyMaterial, cbKeyMaterial);

	BYTE Pad2[64];
	memset(Pad2, 0, 64);
	memcpy(Pad2, pbKeyMaterial, cbKeyMaterial);

	for (ULONG dwBlock = 0; dwBlock< 64 / sizeof(DWORD); dwBlock++) {
		((DWORD*)Pad1)[dwBlock] ^= ((DWORD)0x36363636);
		((DWORD*)Pad2)[dwBlock] ^= ((DWORD)0x5C5C5C5C);
	}

	SHA_CTX ShaContext;
	A_SHAInit(&ShaContext);
	A_SHAUpdate(&ShaContext, Pad1, 64);

	if (cbData != 0) {
		A_SHAUpdate(&ShaContext, pbData, cbData);
	}

	if (cbData2 != 0) {
		A_SHAUpdate(&ShaContext, pbData2, cbData2);
	}

	BYTE Temp[64 + A_SHA_DIGEST_LEN];
	A_SHAFinal(&ShaContext, (PULONG)(Temp + 64));
	memcpy(Temp, Pad2, 64);

	A_SHAInit(&ShaContext);
	A_SHAUpdate(&ShaContext, Temp, sizeof(Temp));
	A_SHAFinal(&ShaContext, (PULONG)pbDigest);
}

ULONG XBOXAPI JumpedPKEncPublic
(
	PUCHAR pbPubKey,
	PUCHAR pbInput,
	PUCHAR pbOutput
)
{
	return bsafe_enc_public(pbPubKey, pbInput, pbOutput);
}

ULONG XBOXAPI JumpedPKDecPrivate
(
	PUCHAR pbPrvKey,
	PUCHAR pbInput,
	PUCHAR pbOutput
)
{
	return bsafe_dec_private(pbPrvKey, pbInput, pbOutput);
}

ULONG XBOXAPI JumpedPKGetKeyLen
(
	PUCHAR pbPubKey
)
{
	return PBSAFE_KEY(pbPubKey)->keylen;
}

BOOLEAN XBOXAPI JumpedVerifyPKCS1Signature
(
	PUCHAR pbSig,
	PUCHAR pbPubKey,
	PUCHAR pbDigest
)
{
	return legacy_verify_sha1(pbSig, pbPubKey, pbDigest);
}

ULONG XBOXAPI JumpedExpMod
(
	LPDWORD pA,
	LPDWORD pB,
	LPDWORD pC,
	LPDWORD pD,
	ULONG dwN
)
{
	return exp_mod((uint8_t *)pA, (uint8_t *)pB, (uint8_t *)pC, (uint8_t *)pD, dwN * 4);
}

VOID XBOXAPI JumpedDESKeyParity
(
	PUCHAR pbKey,
	ULONG dwKeyLength
)
{
	des_key_set_parity(pbKey);
}

VOID XBOXAPI JumpedKeyTable
(
	ULONG dwCipher,
	PUCHAR pbKeyTable,
	PUCHAR pbKey
)
{
	des_set_key(dwCipher, pbKeyTable, pbKey);
}

VOID XBOXAPI JumpedBlockCrypt
(
	ULONG dwCipher,
	PUCHAR pbOutput,
	PUCHAR pbInput,
	PUCHAR pbKeyTable,
	ULONG dwOp
)
{
	des_crypt_ecb(dwCipher, pbOutput, pbInput, pbKeyTable, dwOp);
}

VOID XBOXAPI JumpedBlockCryptCBC
(
	ULONG dwCipher,
	ULONG dwInputLength,
	PUCHAR pbOutput,
	PUCHAR pbInput,
	PUCHAR pbKeyTable,
	ULONG dwOp,
	PUCHAR pbFeedback
)
{
	des_crypt_cbc(dwCipher, dwInputLength, pbOutput, pbInput, pbKeyTable, dwOp, pbFeedback);
}

ULONG XBOXAPI JumpedCryptService
(
	ULONG dwOp,
	VOID *pArgs
)
{
	// Dummy function, it simply return zero and does nothing

	return 0;
}


/* This struct contains the original crypto functions exposed by the kernel */
const CRYPTO_VECTOR DefaultCryptoStruct = {
	JumpedSHAInit,
	JumpedSHAUpdate,
	JumpedSHAFinal,
	JumpedRC4Key,
	JumpedRC4Crypt,
	JumpedHMAC,
	JumpedPKEncPublic,
	JumpedPKDecPrivate,
	JumpedPKGetKeyLen,
	JumpedVerifyPKCS1Signature,
	JumpedExpMod,
	JumpedDESKeyParity,
	JumpedKeyTable,
	JumpedBlockCrypt,
	JumpedBlockCryptCBC,
	JumpedCryptService
};

/* This struct contains the updated crypto functions which can be changed by the title with XcUpdateCrypto */
CRYPTO_VECTOR UpdatedCryptoStruct = DefaultCryptoStruct;

EXPORTNUM(335) VOID XBOXAPI XcSHAInit
(
	PUCHAR pbSHAContext
)
{
	UpdatedCryptoStruct.pXcSHAInit(pbSHAContext);
}

EXPORTNUM(336) VOID XBOXAPI XcSHAUpdate
(
	PUCHAR pbSHAContext,
	PUCHAR pbInput,
	ULONG dwInputLength
)
{
	UpdatedCryptoStruct.pXcSHAUpdate(pbSHAContext, pbInput, dwInputLength);
}

EXPORTNUM(337) VOID XBOXAPI XcSHAFinal
(
	PUCHAR pbSHAContext,
	PUCHAR pbDigest
)
{
	UpdatedCryptoStruct.pXcSHAFinal(pbSHAContext, pbDigest);
}

EXPORTNUM(338) VOID XBOXAPI XcRC4Key
(
	PUCHAR pbKeyStruct,
	ULONG dwKeyLength,
	PUCHAR pbKey
)
{
	UpdatedCryptoStruct.pXcRC4Key(pbKeyStruct, dwKeyLength, pbKey);
}

EXPORTNUM(339) VOID XBOXAPI XcRC4Crypt
(
	PUCHAR pbKeyStruct,
	ULONG dwInputLength,
	PUCHAR pbInput
)
{
	UpdatedCryptoStruct.pXcRC4Crypt(pbKeyStruct, dwInputLength, pbInput);
}

EXPORTNUM(340) VOID XBOXAPI XcHMAC
(
	PBYTE pbKeyMaterial,
	ULONG cbKeyMaterial,
	PBYTE pbData,
	ULONG cbData,
	PBYTE pbData2,
	ULONG cbData2,
	PBYTE pbDigest
)
{
	UpdatedCryptoStruct.pXcHMAC(pbKeyMaterial, cbKeyMaterial, pbData, cbData, pbData2, cbData2, pbDigest);
}

EXPORTNUM(341) ULONG XBOXAPI XcPKEncPublic
(
	PUCHAR pbPubKey,
	PUCHAR pbInput,
	PUCHAR pbOutput
)
{
	return UpdatedCryptoStruct.pXcPKEncPublic(pbPubKey, pbInput, pbOutput);
}

EXPORTNUM(342) ULONG XBOXAPI XcPKDecPrivate
(
	PUCHAR pbPrvKey,
	PUCHAR pbInput,
	PUCHAR pbOutput
)
{
	return UpdatedCryptoStruct.pXcPKDecPrivate(pbPrvKey, pbInput, pbOutput);
}

EXPORTNUM(343) ULONG XBOXAPI XcPKGetKeyLen
(
	PUCHAR pbPubKey
)
{
	return UpdatedCryptoStruct.pXcPKGetKeyLen(pbPubKey);
}

EXPORTNUM(344) BOOLEAN XBOXAPI XcVerifyPKCS1Signature
(
	PUCHAR pbSig,
	PUCHAR pbPubKey,
	PUCHAR pbDigest
)
{
	return UpdatedCryptoStruct.pXcVerifyPKCS1Signature(pbSig, pbPubKey, pbDigest);
}

EXPORTNUM(345) ULONG XBOXAPI XcModExp
(
	LPDWORD pA,
	LPDWORD pB,
	LPDWORD pC,
	LPDWORD pD,
	ULONG dwN
)
{
	return UpdatedCryptoStruct.pXcExpMod(pA, pB, pC, pD, dwN);
}

EXPORTNUM(346) VOID XBOXAPI XcDESKeyParity
(
	PUCHAR pbKey,
	ULONG dwKeyLength
)
{
	UpdatedCryptoStruct.pXcDESKeyParity(pbKey, dwKeyLength);
}

EXPORTNUM(347) VOID XBOXAPI XcKeyTable
(
	ULONG dwCipher,
	PUCHAR pbKeyTable,
	PUCHAR pbKey
)
{
	UpdatedCryptoStruct.pXcKeyTable(dwCipher, pbKeyTable, pbKey);
}

EXPORTNUM(348) VOID XBOXAPI XcBlockCrypt
(
	ULONG dwCipher,
	PUCHAR pbOutput,
	PUCHAR pbInput,
	PUCHAR pbKeyTable,
	ULONG dwOp
)
{
	UpdatedCryptoStruct.pXcBlockCrypt(dwCipher, pbOutput, pbInput, pbKeyTable, dwOp);
}

EXPORTNUM(349) VOID XBOXAPI XcBlockCryptCBC
(
	ULONG dwCipher,
	ULONG dwInputLength,
	PUCHAR pbOutput,
	PUCHAR pbInput,
	PUCHAR pbKeyTable,
	ULONG dwOp,
	PUCHAR pbFeedback
)
{
	UpdatedCryptoStruct.pXcBlockCryptCBC(dwCipher, dwInputLength, pbOutput, pbInput, pbKeyTable, dwOp, pbFeedback);
}

EXPORTNUM(350) ULONG XBOXAPI XcCryptService
(
	ULONG dwOp,
	VOID *pArgs
)
{
	return UpdatedCryptoStruct.pXcCryptService(dwOp, pArgs);
}

// Source: Cxbx-Reloaded
EXPORTNUM(351) VOID XBOXAPI XcUpdateCrypto
(
	PCRYPTO_VECTOR pNewVector,
	PCRYPTO_VECTOR pROMVector
)
{
	// This function changes the default crypto function implementations with those supplied by the title (if not NULL)

	if (pNewVector->pXcSHAInit) {
		UpdatedCryptoStruct.pXcSHAInit = pNewVector->pXcSHAInit;
	}

	if (pNewVector->pXcSHAUpdate) {
		UpdatedCryptoStruct.pXcSHAUpdate = pNewVector->pXcSHAUpdate;
	}

	if (pNewVector->pXcSHAFinal) {
		UpdatedCryptoStruct.pXcSHAFinal = pNewVector->pXcSHAFinal;
	}

	if (pNewVector->pXcRC4Key) {
		UpdatedCryptoStruct.pXcRC4Key = pNewVector->pXcRC4Key;
	}

	if (pNewVector->pXcRC4Crypt) {
		UpdatedCryptoStruct.pXcRC4Crypt = pNewVector->pXcRC4Crypt;
	}

	if (pNewVector->pXcHMAC) {
		UpdatedCryptoStruct.pXcHMAC = pNewVector->pXcHMAC;
	}

	if (pNewVector->pXcPKEncPublic) {
		UpdatedCryptoStruct.pXcPKEncPublic = pNewVector->pXcPKEncPublic;
	}

	if (pNewVector->pXcPKDecPrivate) {
		UpdatedCryptoStruct.pXcPKDecPrivate = pNewVector->pXcPKDecPrivate;
	}

	if (pNewVector->pXcPKGetKeyLen) {
		UpdatedCryptoStruct.pXcPKGetKeyLen = pNewVector->pXcPKGetKeyLen;
	}

	if (pNewVector->pXcVerifyPKCS1Signature) {
		UpdatedCryptoStruct.pXcVerifyPKCS1Signature = pNewVector->pXcVerifyPKCS1Signature;
	}

	if (pNewVector->pXcExpMod) {
		UpdatedCryptoStruct.pXcExpMod = pNewVector->pXcExpMod;
	}

	if (pNewVector->pXcDESKeyParity) {
		UpdatedCryptoStruct.pXcDESKeyParity = pNewVector->pXcDESKeyParity;
	}

	if (pNewVector->pXcKeyTable) {
		UpdatedCryptoStruct.pXcKeyTable = pNewVector->pXcKeyTable;
	}

	if (pNewVector->pXcBlockCrypt) {
		UpdatedCryptoStruct.pXcBlockCrypt = pNewVector->pXcBlockCrypt;
	}

	if (pNewVector->pXcBlockCryptCBC) {
		UpdatedCryptoStruct.pXcBlockCryptCBC = pNewVector->pXcBlockCryptCBC;
	}

	if (pNewVector->pXcCryptService) {
		UpdatedCryptoStruct.pXcCryptService = pNewVector->pXcCryptService;
	}

	// Return to the title the original implementations if it supplied an out buffer

	if (pROMVector) {
		*pROMVector = DefaultCryptoStruct;
	}
}
