#ifndef ETS2_BEACON_INFLATE_H
#define ETS2_BEACON_INFLATE_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Entpackt einen zlib-Datenstrom. *destlen: Puffergröße rein, Länge raus.
 * Rückgabe 0 = ok, >0 = Puffer/Eingabe zu kurz, <0 = Daten fehlerhaft. */
int zlib_inflate(unsigned char *dest, size_t *destlen, const unsigned char *src, size_t srclen);

#ifdef __cplusplus
}
#endif
#endif
