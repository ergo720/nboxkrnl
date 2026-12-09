#include "mbedtls/rsa.h"
#include "mbedtls/ctr_drbg.h"
#include "kernel_mbedtls_ext.h"
#include "xc.hpp"
#include "mm.hpp"
#include "ke.hpp"
#include "rtl.hpp"
#include "ex.hpp"
#include <string.h>

#define BSAFE_MAGIC1   0x31415352u  /* "RSA1", little-endian */
#define BSAFE_MAGIC2   0x32415352u  /* "RSA2", little-endian */

struct bsafe_key_parts {
	const uint8_t *modulus, *prvexp, *prime1, *prime2, *exp1, *exp2,
		*coef, *invmod, *invpr1, *invpr2;
};

static constexpr unsigned char RSApkcs1paddingtable[3][16] = {
	{ 0x0F, 0x14,0x04,0x00,0x05,0x1A,0x02,0x03,0x0E,0x2B,0x05,0x06,0x09,0x30,0x21,0x30 },
	{ 0x0D, 0x14,0x04,0x1A,0x02,0x03,0x0E,0x2B,0x05,0x06,0x07,0x30,0x1F,0x30,0x00,0x00 },
	{ 0x00, 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 }
};

static int ctr_drbg_was_seeded = 0;
static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context ctr_drbg;
static INITIALIZE_GLOBAL_CRITICAL_SECTION(ctr_drbg_lock);


static void reverse_bytes(uint8_t *dst, const uint8_t *src, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		dst[i] = src[n - 1 - i];
	}
}

static void fill_from_words(unsigned char *out, size_t len, const void *src, size_t src_len)
{
	const unsigned char *s = (const unsigned char *)src;
	size_t i;
	for (i = 0; i < len; i++) {
		out[i] = s[i % src_len] ^ (unsigned char)(i * 31);
	}
}

static int poll_tsc(void *d, unsigned char *out, size_t len, size_t *olen)
{
	DBG_UNREFERENCED_LOCAL_VARIABLE(d);
	unsigned int lo, hi;
	// clang-format off
	__asm {
		rdtsc
		mov lo, eax
		mov hi, edx
	}
	// clang-format on
	unsigned int words[2] = { lo, hi };
	fill_from_words(out, len, words, sizeof(words));
	*olen = len;
	return 0;
}

static int poll_kernel_time(void *d, unsigned char *out, size_t len, size_t *olen)
{
	DBG_UNREFERENCED_LOCAL_VARIABLE(d);
	LARGE_INTEGER t;
	KeQuerySystemTime(&t);
	ULONG ticks = KeTickCount;
	unsigned char buf[12];
	memcpy(buf, &t.LowPart, 4);
	memcpy(buf + 4, &t.HighPart, 4);
	memcpy(buf + 8, &ticks, 4);
	fill_from_words(out, len, buf, sizeof(buf));
	*olen = len;
	return 0;
}

static int poll_memory(void *d, unsigned char *out, size_t len, size_t *olen)
{
	DBG_UNREFERENCED_LOCAL_VARIABLE(d);
	MM_STATISTICS stats;
	stats.Length = sizeof(stats);
	MmQueryStatistics(&stats);
	fill_from_words(out, len, &stats.AvailablePages, sizeof(stats.AvailablePages));
	*olen = len;
	return 0;
}

static int seed_xbox_drbg()
{
	int ret = 1;
	RtlEnterCriticalSection(&ctr_drbg_lock);

	mbedtls_entropy_init(&entropy);
	mbedtls_ctr_drbg_init(&ctr_drbg);

	if (mbedtls_entropy_add_source(&entropy, poll_tsc, NULL, 16, MBEDTLS_ENTROPY_SOURCE_STRONG) != 0) {
		goto done;
	}

	if (mbedtls_entropy_add_source(&entropy, poll_kernel_time, NULL, 8, MBEDTLS_ENTROPY_SOURCE_WEAK) != 0) {
		goto done;
	}

	if (mbedtls_entropy_add_source(&entropy, poll_memory, NULL, 4, MBEDTLS_ENTROPY_SOURCE_WEAK) != 0) {
		goto done;
	}

	if (mbedtls_ctr_drbg_seed(&ctr_drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)"xbox_rsa", 8) != 0) {
		goto done;
	}
	ctr_drbg_was_seeded = 1;
	ret = 0;

done:
	RtlLeaveCriticalSection(&ctr_drbg_lock);
	return ret;
}

/* Raw RSA public-key operation, compatible with BSafeEncPublic. Returns 1 on success, 0 on failure. */
unsigned XBOXAPI bsafe_enc_public(const uint8_t *key, const uint8_t *buff_in, uint8_t *buff_out)
{
	uint8_t *buff, *n_be, *in_be, *out_be;
	uint8_t e_be[4];
	mbedtls_rsa_context ctx;
	const PBSAFE_KEY key1 = (const PBSAFE_KEY)key;
	const uint8_t *modulus_le = (const uint8_t *)(key1 + 1);
	size_t keylen;
	unsigned ok = 0;

	if (!key || !buff_in || !buff_out) {
		return 0;
	}

	if (key1->magic != BSAFE_MAGIC1) {
		return 0;
	}

	keylen = (key1->bitlen + 7) / 8;

	/* Exponent 1 is the identity: BSafe copies input to output. */
	if (key1->pubexp == 1) {
		memcpy(buff_out, buff_in, keylen);
		return 1;
	}

	buff = (uint8_t *)ExAllocatePoolWithTag(keylen * 3, 'cneB');
	if (buff == nullptr) {
		return 0;
	}

	n_be = buff;
	in_be = n_be + keylen;
	out_be = in_be + keylen;

	reverse_bytes(n_be, modulus_le, keylen);
	reverse_bytes(in_be, buff_in, keylen);

	e_be[0] = (uint8_t)(key1->pubexp >> 24);
	e_be[1] = (uint8_t)(key1->pubexp >> 16);
	e_be[2] = (uint8_t)(key1->pubexp >> 8);
	e_be[3] = (uint8_t)(key1->pubexp);

	mbedtls_rsa_init(&ctx);

	if (mbedtls_rsa_import_raw(&ctx,
		n_be, keylen,
		NULL, 0, NULL, 0, NULL, 0,
		e_be, sizeof(e_be)) != 0) {
		goto done;
	}

	if (mbedtls_rsa_check_pubkey(&ctx) != 0) {
		goto done;
	}

	if (mbedtls_rsa_public(&ctx, in_be, out_be) != 0) {
		goto done;
	}

	reverse_bytes(buff_out, out_be, keylen);
	ok = 1;

done:
	ExFreePool(buff);
	mbedtls_rsa_free(&ctx);
	return ok;
}

/* Fills pointers into the key blob, compatible with BSafeGetPrvKeyParts. */
static int bsafe_get_prv_key_parts(const PBSAFE_KEY key, bsafe_key_parts *parts)
{
	uint32_t L, h;
	const uint8_t *b;

	if (key->magic != BSAFE_MAGIC2) {
		return 0;
	}

	L = key->keylen;            /* modulus length in bytes */
	h = L / 2;                      /* length of each prime / CRT value */
	b = (const uint8_t *)(key + 1);

	parts->modulus = b;                       /* n    offset 0       */
	parts->prime1  = b + L;                   /* p    offset L       */
	parts->prime2  = parts->prime1 + h;       /* q    offset 1.5L    */
	parts->exp1    = parts->prime2 + h;       /* dp   offset 2L      */
	parts->exp2    = parts->exp1 + h;         /* dq   offset 2.5L    */
	parts->coef    = parts->exp2 + h;         /* qinv offset 3L      */
	parts->prvexp  = parts->coef + h;         /* d    offset 3.5L    */
	parts->invmod  = parts->prvexp + h;       /*      offset 4.5L    */
	parts->invpr1  = parts->invmod + L;       /*      offset 5.5L    */
	parts->invpr2  = parts->invpr1 + h;       /*      offset 6L      */

	return 1;
}

/* Raw RSA private-key operation, compatible with BSafeDecPrivate. Returns 1 on success, 0 on failure. */
unsigned XBOXAPI bsafe_dec_private(const uint8_t *key, const uint8_t *buff_in, uint8_t *buff_out)
{
	uint8_t *buff, *n_be, *d_be, *prime1_be, *prime2_be, *in_be, *out_be;
	bsafe_key_parts parts;
	mbedtls_rsa_context ctx;
	uint32_t keylen, pubexp, h;
	uint8_t e[4];
	const PBSAFE_KEY key1 = (const PBSAFE_KEY)key;
	unsigned ok = 0;

	if (!bsafe_get_prv_key_parts(key1, &parts)) {
		return 0;
	}

	keylen = (key1->bitlen + 7) / 8;
	pubexp = key1->pubexp;
	h = keylen / 2;

	/* With e = 1, the RSA operation is the identity, so BSAFE copies the input. */
	if (pubexp == 1) {
		memcpy(buff_out, buff_in, keylen);
		return 1;
	}

	buff = (uint8_t *)ExAllocatePoolWithTag(keylen * 5, 'cedB');
	if (buff == nullptr) {
		return 0;
	}

	n_be = buff;
	d_be = n_be + keylen;
	prime1_be = d_be + keylen;
	prime2_be = prime1_be + h;
	in_be = prime2_be + h;
	out_be = in_be + keylen;
	reverse_bytes(n_be, parts.modulus, keylen);
	reverse_bytes(d_be, parts.prvexp, keylen);
	reverse_bytes(in_be, buff_in, keylen);
	reverse_bytes(prime1_be, parts.prime1, h);
	reverse_bytes(prime2_be, parts.prime2, h);

	e[0] = (uint8_t)(pubexp >> 24);
	e[1] = (uint8_t)(pubexp >> 16);
	e[2] = (uint8_t)(pubexp >> 8);
	e[3] = (uint8_t)(pubexp);

	if (ctr_drbg_was_seeded == 0) {
		if (seed_xbox_drbg() != 0) {
			SecureZeroMemory(buff, keylen * 5);
			ExFreePool(buff);
			return 0;
		}
	}
	mbedtls_rsa_init(&ctx);

	if (mbedtls_rsa_import_raw(&ctx,
		n_be, keylen,
		prime1_be,  h,
		prime2_be,  h,
		d_be,  keylen,
		e, sizeof(e)) != 0) {
		goto done;
	}

	if (mbedtls_rsa_complete(&ctx) != 0) {
		goto done;
	}

	RtlEnterCriticalSection(&ctr_drbg_lock);
	if (mbedtls_rsa_private(&ctx, mbedtls_ctr_drbg_random, &ctr_drbg, in_be, out_be) != 0) {
		RtlLeaveCriticalSection(&ctr_drbg_lock);
		goto done;
	}

	RtlLeaveCriticalSection(&ctr_drbg_lock);
	reverse_bytes(buff_out, out_be, keylen);
	ok = 1;

done:
	SecureZeroMemory(buff, keylen * 5);
	ExFreePool(buff);
	mbedtls_rsa_free(&ctx);
	return ok;
}

/* Verify a legacy PKCS#1 v1.5 SHA-1 signature. Returns 1 on success, 0 on failure. */
unsigned XBOXAPI legacy_verify_sha1(const unsigned char *sig_le, const uint8_t *key, const unsigned char *digest)
{
	uint8_t *buff;
	unsigned zero_position = 20;
	unsigned char cmphash[A_SHA_DIGEST_LEN];
	const PBSAFE_KEY key1 = (const PBSAFE_KEY)key;
	size_t keylen = (key1->bitlen + 7) / 8;

	buff = (uint8_t *)ExAllocatePoolWithTag(keylen, 'sckP');
	if (buff == nullptr) {
		return 0;
	}

	if (bsafe_enc_public(key, sig_le, buff) == 0) {
		ExFreePool(buff);
		return 0;
	}

	// Convert Hash to "Big-Endian Format"
	for (unsigned a = 0; a < 20; ++a) {
		cmphash[a] = digest[19 - a];
	}

	// Compare if the Hash Results (first 20 Bytes) are the same
	if (memcmp(buff, cmphash, 20) != 0) {
		return 0;
	}

	unsigned char *pkcspad;
	for (int tableIndex = 0; RSApkcs1paddingtable[tableIndex][0] != 0; ++tableIndex) {
		pkcspad = (unsigned char*)RSApkcs1paddingtable[tableIndex];
		int difference = memcmp(pkcspad + 1, &buff[20], *pkcspad);

		if (!difference) {
			zero_position = *pkcspad + 20;
			break;
		}
	}

	// Padding checking, xbox does exactly the same 
	if (buff[zero_position] != 0x00) {
		return 0;
	}

	if (buff[key1->datalen] != 0x00) {
		return 0;
	}

	if (buff[key1->datalen - 1] != 0x01) {
		return 0;
	}

	for (unsigned int i = zero_position + 1; i < (key1->datalen - 1); ++i) {
		if (buff[i] != 0xFF) {
			return 0;
		}
	}

	ExFreePool(buff);
	return 1;
}

unsigned XBOXAPI exp_mod(uint8_t *pA, uint8_t *pB, uint8_t *pC, uint8_t *pD, size_t N)
{
	mbedtls_mpi local_a, local_b, local_c, local_d;
	mbedtls_mpi_init(&local_a);
	mbedtls_mpi_init(&local_b);
	mbedtls_mpi_init(&local_c);
	mbedtls_mpi_init(&local_d);
	mbedtls_mpi_read_binary_le(&local_b, pB, N);
	mbedtls_mpi_read_binary_le(&local_c, pC, N);
	mbedtls_mpi_read_binary_le(&local_d, pD, N);
	if (mbedtls_mpi_exp_mod(&local_a, &local_b, &local_c, &local_d, nullptr) != 0) {
		return 0;
	}
	mbedtls_mpi_write_binary_le(&local_a, pA, N);
	return 1;
}
