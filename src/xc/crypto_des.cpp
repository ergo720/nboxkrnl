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

#include "mbedtls/des.h"
#include "xc.hpp"
#include <string.h>

#define DES_KEY_LEN 8
#define DES3_KEY_LEN 24


void XBOXAPI des_key_set_parity(uint8_t *key)
{
	mbedtls_des_key_set_parity(key);
}

void XBOXAPI des_set_key(uint32_t cipher, uint8_t *table, const uint8_t *key)
{
	memcpy(table, key, cipher ? DES3_KEY_LEN : DES_KEY_LEN);
}

void XBOXAPI des_crypt_ecb(uint32_t cipher, uint8_t *buff_out, uint8_t *buff_in, uint8_t *table, uint32_t op)
{
	if (cipher) {
		mbedtls_des3_context ctx;
		mbedtls_des3_init(&ctx);
		if (op) {
			mbedtls_des3_set3key_enc(&ctx, table);
		}
		else {
			mbedtls_des3_set3key_dec(&ctx, table);
		}
		mbedtls_des3_crypt_ecb(&ctx, buff_in, buff_out);
	}
	else {
		mbedtls_des_context ctx;
		mbedtls_des_init(&ctx);
		if (op) {
			mbedtls_des_setkey_enc(&ctx, table);
		}
		else {
			mbedtls_des_setkey_dec(&ctx, table);
		}
		mbedtls_des_crypt_ecb(&ctx, buff_in, buff_out);
	}
}

void XBOXAPI des_crypt_cbc(uint32_t cipher, size_t in_len, uint8_t *buff_out, uint8_t *buff_in, uint8_t *table, uint32_t op, uint8_t *iv)
{
	if (cipher) {
		mbedtls_des3_context ctx;
		mbedtls_des3_init(&ctx);
		if (op) {
			mbedtls_des3_set3key_enc(&ctx, table);
		}
		else {
			mbedtls_des3_set3key_dec(&ctx, table);
		}
		mbedtls_des3_crypt_cbc(&ctx, op ? MBEDTLS_DES_ENCRYPT : MBEDTLS_DES_DECRYPT, in_len, iv, buff_in, buff_out);
	}
	else {
		mbedtls_des_context ctx;
		mbedtls_des_init(&ctx);
		if (op) {
			mbedtls_des_setkey_enc(&ctx, table);
		}
		else {
			mbedtls_des_setkey_dec(&ctx, table);
		}
		mbedtls_des_crypt_cbc(&ctx, op ? MBEDTLS_DES_ENCRYPT : MBEDTLS_DES_DECRYPT, in_len, iv, buff_in, buff_out);
	}
}
