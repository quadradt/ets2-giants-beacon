/*
 * inflate.c – kleiner zlib/DEFLATE-Entpacker (RFC 1950/1951).
 *
 * Eigene Umsetzung nach dem Aufbau von "puff" (Mark Adler): kanonische
 * Huffman-Tabellen, bitweises Dekodieren. Langsamer als zlib, für einen
 * Spielstand (einige MB) aber schnell genug und ohne externe Bibliothek –
 * so läuft das Plugin unter Linux und Windows gleich.
 */
#include "inflate.h"

#include <setjmp.h>
#include <string.h>

#define MAXBITS 15
#define MAXLCODES 286
#define MAXDCODES 30
#define FIXLCODES 288

typedef struct {
	unsigned char *out;
	size_t outlen, outcnt;
	const unsigned char *in;
	size_t inlen, incnt;
	unsigned bitbuf, bitcnt;
	jmp_buf env;
} state_t;

typedef struct {
	short count[MAXBITS + 1];
	short symbol[FIXLCODES];
} huff_t;

static unsigned bits(state_t *s, int need)
{
	unsigned long val = s->bitbuf;
	while (s->bitcnt < (unsigned)need) {
		if (s->incnt == s->inlen)
			longjmp(s->env, 1);   /* Eingabe zu kurz */
		val |= (unsigned long)s->in[s->incnt++] << s->bitcnt;
		s->bitcnt += 8;
	}
	s->bitbuf = (unsigned)(val >> need);
	s->bitcnt -= need;
	return (unsigned)(val & ((1UL << need) - 1));
}

static int stored(state_t *s)
{
	s->bitbuf = 0;
	s->bitcnt = 0;
	if (s->incnt + 4 > s->inlen)
		return 2;
	unsigned len = s->in[s->incnt] | (s->in[s->incnt + 1] << 8);
	unsigned nlen = s->in[s->incnt + 2] | (s->in[s->incnt + 3] << 8);
	s->incnt += 4;
	if (len != (~nlen & 0xffff))
		return -2;
	if (s->incnt + len > s->inlen)
		return 2;
	if (s->outcnt + len > s->outlen)
		return 1;
	memcpy(s->out + s->outcnt, s->in + s->incnt, len);
	s->outcnt += len;
	s->incnt += len;
	return 0;
}

static int decode(state_t *s, const huff_t *h)
{
	int code = 0, first = 0, index = 0;
	for (int len = 1; len <= MAXBITS; len++) {
		code |= (int)bits(s, 1);
		int count = h->count[len];
		if (code - count < first)
			return h->symbol[index + (code - first)];
		index += count;
		first += count;
		first <<= 1;
		code <<= 1;
	}
	return -10;   /* ungültiger Code */
}

static int construct(huff_t *h, const short *length, int n)
{
	short offs[MAXBITS + 1];
	for (int len = 0; len <= MAXBITS; len++)
		h->count[len] = 0;
	for (int sym = 0; sym < n; sym++)
		h->count[length[sym]]++;
	if (h->count[0] == n)
		return 0;
	int left = 1;
	for (int len = 1; len <= MAXBITS; len++) {
		left <<= 1;
		left -= h->count[len];
		if (left < 0)
			return left;   /* überbelegt */
	}
	offs[1] = 0;
	for (int len = 1; len < MAXBITS; len++)
		offs[len + 1] = offs[len] + h->count[len];
	for (int sym = 0; sym < n; sym++)
		if (length[sym] != 0)
			h->symbol[offs[length[sym]]++] = (short)sym;
	return left;
}

static int codes(state_t *s, const huff_t *lencode, const huff_t *distcode)
{
	static const short lens[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	                               35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
	static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	                               3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
	static const short dists[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	                                257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
	                                8193, 12289, 16385, 24577};
	static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	                               7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
	int symbol;
	do {
		symbol = decode(s, lencode);
		if (symbol < 0)
			return symbol;
		if (symbol < 256) {
			if (s->outcnt == s->outlen)
				return 1;
			s->out[s->outcnt++] = (unsigned char)symbol;
		} else if (symbol > 256) {
			symbol -= 257;
			if (symbol >= 29)
				return -10;
			size_t len = (size_t)lens[symbol] + bits(s, lext[symbol]);
			symbol = decode(s, distcode);
			if (symbol < 0 || symbol >= 30)
				return -10;
			size_t dist = (size_t)dists[symbol] + bits(s, dext[symbol]);
			if (dist > s->outcnt)
				return -11;   /* Abstand zu weit zurück */
			if (s->outcnt + len > s->outlen)
				return 1;
			unsigned char *p = s->out + s->outcnt;
			for (size_t i = 0; i < len; i++)
				p[i] = p[(ptrdiff_t)i - (ptrdiff_t)dist];
			s->outcnt += len;
		}
	} while (symbol != 256);
	return 0;
}

static int fixed(state_t *s)
{
	static int virgin = 1;
	static huff_t lencode, distcode;
	if (virgin) {
		short lengths[FIXLCODES];
		int sym = 0;
		for (; sym < 144; sym++) lengths[sym] = 8;
		for (; sym < 256; sym++) lengths[sym] = 9;
		for (; sym < 280; sym++) lengths[sym] = 7;
		for (; sym < FIXLCODES; sym++) lengths[sym] = 8;
		construct(&lencode, lengths, FIXLCODES);
		for (sym = 0; sym < MAXDCODES; sym++) lengths[sym] = 5;
		construct(&distcode, lengths, MAXDCODES);
		virgin = 0;   /* einmalig, vor dem ersten Thread-Zugriff unkritisch */
	}
	return codes(s, &lencode, &distcode);
}

static int dynamic(state_t *s)
{
	static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
	short lengths[MAXLCODES + MAXDCODES];
	huff_t lencode, distcode;
	int nlen = (int)bits(s, 5) + 257;
	int ndist = (int)bits(s, 5) + 1;
	int ncode = (int)bits(s, 4) + 4;
	if (nlen > MAXLCODES || ndist > MAXDCODES)
		return -3;
	int index;
	for (index = 0; index < ncode; index++)
		lengths[order[index]] = (short)bits(s, 3);
	for (; index < 19; index++)
		lengths[order[index]] = 0;
	if (construct(&lencode, lengths, 19) != 0)
		return -4;
	index = 0;
	while (index < nlen + ndist) {
		int symbol = decode(s, &lencode);
		if (symbol < 0)
			return symbol;
		if (symbol < 16)
			lengths[index++] = (short)symbol;
		else {
			int len = 0;
			if (symbol == 16) {
				if (index == 0)
					return -5;
				len = lengths[index - 1];
				symbol = 3 + (int)bits(s, 2);
			} else if (symbol == 17)
				symbol = 3 + (int)bits(s, 3);
			else
				symbol = 11 + (int)bits(s, 7);
			if (index + symbol > nlen + ndist)
				return -6;
			while (symbol--)
				lengths[index++] = (short)len;
		}
	}
	if (lengths[256] == 0)
		return -9;
	int err = construct(&lencode, lengths, nlen);
	if (err && (err < 0 || nlen != lencode.count[0] + lencode.count[1]))
		return -7;
	err = construct(&distcode, lengths + nlen, ndist);
	if (err && (err < 0 || ndist != distcode.count[0] + distcode.count[1]))
		return -8;
	return codes(s, &lencode, &distcode);
}

int zlib_inflate(unsigned char *dest, size_t *destlen, const unsigned char *src, size_t srclen)
{
	if (srclen < 2 || (src[0] & 0x0f) != 8 || ((src[0] << 8) | src[1]) % 31 != 0 || (src[1] & 0x20))
		return -20;   /* kein zlib-Kopf (oder Preset-Wörterbuch) */
	state_t s;
	s.out = dest;
	s.outlen = *destlen;
	s.outcnt = 0;
	s.in = src + 2;
	s.inlen = srclen - 2;
	s.incnt = 0;
	s.bitbuf = 0;
	s.bitcnt = 0;
	int err;
	if (setjmp(s.env) != 0)
		err = 2;
	else {
		int last;
		do {
			last = (int)bits(&s, 1);
			int type = (int)bits(&s, 2);
			err = type == 0 ? stored(&s) : type == 1 ? fixed(&s) : type == 2 ? dynamic(&s) : -1;
			if (err)
				break;
		} while (!last);
	}
	*destlen = s.outcnt;
	return err;
}
