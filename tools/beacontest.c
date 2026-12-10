/* beacontest – Rundumleuchten ohne Spiel testen (Linux und Windows).
 * Aufruf: beacontest [--list] | [round|blink|off] [Sekunden] */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "platform.h"

static const unsigned char P_OFF[10]   = {0x00, 0xFF, 0x00, 0x00, 0x64, 0x00, 0x32, 0x9E, 0xD7, 0x0D};
static const unsigned char P_BLINK[10] = {0x00, 0xFF, 0x07, 0xFF, 0x64, 0xFF, 0xEB, 0x7D, 0x9A, 0x03};
static const unsigned char P_ROUND[10] = {0x00, 0xFF, 0x01, 0x66, 0xC8, 0xFF, 0xAD, 0x52, 0x81, 0xD6};

int main(int argc, char **argv)
{
	plat_dev_t devs[8];
	char err[200];
	int n = plat_dev_scan(devs, 8, err, sizeof err);
	printf("%d Rundumleuchte(n) gefunden", n);
	for (int i = 0; i < n; i++)
		printf("%s outlen=%d", i ? "," : ":", devs[i].outlen);
	printf("\n");
	if (err[0])
		printf("Fehler: %s\n", err);
	if (argc < 2 || !strcmp(argv[1], "--list"))
		return n ? 0 : 1;
	const unsigned char *p = !strcmp(argv[1], "blink") ? P_BLINK : !strcmp(argv[1], "off") ? P_OFF : P_ROUND;
	int sec = argc > 2 ? atoi(argv[2]) : 5;
	double end = plat_now() + sec;
	do {
		for (int i = 0; i < n; i++)
			printf("Leuchte %d: %s\n", i + 1, plat_dev_write(&devs[i], p) == 0 ? "ok" : "Fehler");
		plat_sleep_ms(3000);
	} while (p != P_OFF && plat_now() < end);
	for (int i = 0; i < n; i++) {
		plat_dev_write(&devs[i], P_OFF);
		plat_dev_close(&devs[i]);
	}
	return 0;
}
