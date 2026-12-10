/* platform_posix.c – Linux-Umsetzung von platform.h (natives ETS2/ATS). */
#define _DEFAULT_SOURCE
#include "platform.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

/* Alte Symbolversionen erzwingen, damit das Plugin auch in älteren Steam-
 * Runtimes (glibc < 2.34) lädt. Moderne glibc liefert diese weiterhin mit. */
__asm__(".symver pthread_create,pthread_create@GLIBC_2.2.5");
__asm__(".symver pthread_join,pthread_join@GLIBC_2.2.5");

double plat_now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

void plat_sleep_ms(int ms) { usleep((useconds_t)ms * 1000); }

static void *thread_tramp(void *fn)
{
	((void (*)(void))fn)();
	return NULL;
}

int plat_thread_start(plat_thread_t *t, void (*fn)(void))
{
	pthread_t *p = (pthread_t *)malloc(sizeof *p);
	if (!p || pthread_create(p, NULL, thread_tramp, (void *)fn) != 0) {
		free(p);
		return -1;
	}
	t->h = p;
	return 0;
}

void plat_thread_join(plat_thread_t *t)
{
	if (!t->h)
		return;
	pthread_join(*(pthread_t *)t->h, NULL);
	free(t->h);
	t->h = NULL;
}

/* Sucht /sys/class/hidraw/hidrawN mit HID_ID ...:0000340D:00001710. */
int plat_dev_scan(plat_dev_t *devs, int max, char *err, size_t errn)
{
	int n = 0;
	if (err && errn)
		err[0] = 0;
	DIR *d = opendir("/sys/class/hidraw");
	if (!d)
		return 0;
	struct dirent *e;
	while ((e = readdir(d)) && n < max) {
		if (strncmp(e->d_name, "hidraw", 6) != 0)
			continue;
		char path[300], line[128];
		snprintf(path, sizeof path, "/sys/class/hidraw/%s/device/uevent", e->d_name);
		FILE *f = fopen(path, "r");
		if (!f)
			continue;
		int match = 0;
		while (fgets(line, sizeof line, f))
			if (strncmp(line, "HID_ID=", 7) == 0 && strstr(line, ":0000340D:00001710"))
				match = 1;
		fclose(f);
		if (!match)
			continue;
		snprintf(path, sizeof path, "/dev/%s", e->d_name);
		int fd = open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
		if (fd >= 0) {
			devs[n].h = fd;
			devs[n].outlen = 10;
			n++;
		} else if (err && errn)
			snprintf(err, errn, "%s nicht oeffenbar: %s (udev-Regel installiert?)", path, strerror(errno));
	}
	closedir(d);
	return n;
}

int plat_dev_write(plat_dev_t *d, const unsigned char report[10])
{
	if (write((int)d->h, report, 10) == 10)
		return 0;
	return errno == EAGAIN ? 1 : -1;
}

void plat_dev_close(plat_dev_t *d)
{
	if (d->h >= 0)
		close((int)d->h);
	d->h = -1;
}

FILE *plat_fopen(const char *path, const char *mode) { return fopen(path, mode); }

/* stat() über den Syscall – das glibc-Symbol stat@GLIBC_2.33 wäre zu neu. */
int plat_mtime(const char *path, long long *mtime)
{
	struct stat st;
	if (syscall(SYS_newfstatat, AT_FDCWD, path, &st, 0) != 0)
		return -1;
	*mtime = (long long)st.st_mtime;
	return 0;
}

int plat_list_dir(const char *dir, void (*cb)(void *ctx, const char *name), void *ctx)
{
	DIR *d = opendir(dir);
	if (!d)
		return -1;
	struct dirent *e;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
			cb(ctx, e->d_name);
	closedir(d);
	return 0;
}

void plat_config_dir(char *out, size_t n)
{
	const char *cfg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	if (cfg && *cfg)
		snprintf(out, n, "%s/ets2-beacon", cfg);
	else
		snprintf(out, n, "%s/.config/ets2-beacon", home ? home : "");
}

typedef struct {
	char (*roots)[1024];
	int n, max;
	const char *base, *appid;
} userdata_ctx;

static void userdata_cb(void *vctx, const char *name)
{
	userdata_ctx *c = (userdata_ctx *)vctx;
	if (c->n < c->max)
		snprintf(c->roots[c->n++], 1024, "%s/%s/%s/remote/profiles", c->base, name, c->appid);
}

int plat_profile_roots(const char *game_id, char roots[][1024], int max)
{
	const char *home = getenv("HOME");
	if (!home)
		return 0;
	int ats = game_id && !strcmp(game_id, "ats");
	const char *dir = ats ? "American Truck Simulator" : "Euro Truck Simulator 2";
	const char *appid = ats ? "270880" : "227300";
	int n = 0;
	static const char *data_roots[] = {"%s/.local/share/%s", "%s/.var/app/com.valvesoftware.Steam/.local/share/%s",
	                                   "%s/.var/app/com.valvesoftware.Steam/data/%s"};
	for (size_t i = 0; i < sizeof data_roots / sizeof *data_roots && n + 2 <= max; i++) {
		char base[900];
		snprintf(base, sizeof base, data_roots[i], home, dir);
		snprintf(roots[n++], 1024, "%s/profiles", base);
		snprintf(roots[n++], 1024, "%s/steam_profiles", base);
	}
	static const char *steam_roots[] = {"%s/.local/share/Steam", "%s/.steam/steam",
	                                    "%s/.var/app/com.valvesoftware.Steam/.local/share/Steam",
	                                    "%s/.var/app/com.valvesoftware.Steam/data/Steam"};
	for (size_t i = 0; i < sizeof steam_roots / sizeof *steam_roots; i++) {
		char ud[900];
		snprintf(ud, sizeof ud, steam_roots[i], home);
		strncat(ud, "/userdata", sizeof ud - strlen(ud) - 1);
		userdata_ctx c = {roots, n, max, ud, appid};
		plat_list_dir(ud, userdata_cb, &c);
		n = c.n;
	}
	return n;
}
