/*
 * platform.h – alles, was zwischen Linux und Windows verschieden ist:
 * Threads, Zeit, USB-Zugriff auf die Rundumleuchte, Dateien und Pfade.
 * Pfade sind überall UTF-8 mit '/' als Trenner (Windows-APIs akzeptieren das).
 */
#ifndef ETS2_BEACON_PLATFORM_H
#define ETS2_BEACON_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
/* Windows 7+ (SRWLOCK, RegGetValueW, SHGetKnownFolderPath); ältere MinGW setzen sonst XP */
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0601
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef SRWLOCK plat_mutex_t;
#define PLAT_MUTEX_INIT SRWLOCK_INIT
static inline void plat_lock(plat_mutex_t *m) { AcquireSRWLockExclusive(m); }
static inline void plat_unlock(plat_mutex_t *m) { ReleaseSRWLockExclusive(m); }
#define PLAT_EXPORT __declspec(dllexport)
#else
#include <pthread.h>
typedef pthread_mutex_t plat_mutex_t;
#define PLAT_MUTEX_INIT PTHREAD_MUTEX_INITIALIZER
static inline void plat_lock(plat_mutex_t *m) { pthread_mutex_lock(m); }
static inline void plat_unlock(plat_mutex_t *m) { pthread_mutex_unlock(m); }
#define PLAT_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Zeit und Threads ---- */
double plat_now(void);                 /* Sekunden, monoton */
void plat_sleep_ms(int ms);
typedef struct { void *h; } plat_thread_t;
int plat_thread_start(plat_thread_t *t, void (*fn)(void));
void plat_thread_join(plat_thread_t *t);

/* ---- USB-Rundumleuchten (VID 340d, PID 1710) ---- */
typedef struct {
	intptr_t h;       /* fd bzw. HANDLE */
	int outlen;       /* Windows: Länge eines Output-Reports inkl. Report-ID */
} plat_dev_t;
/* Sucht alle Leuchten und öffnet sie. Fehler beim Öffnen landen in err. */
int plat_dev_scan(plat_dev_t *devs, int max, char *err, size_t errn);
/* report: Report-ID (0) + 9 Byte Nutzdaten. Rückgabe 0 = ok, 1 = später nochmal, -1 = Gerät weg. */
int plat_dev_write(plat_dev_t *d, const unsigned char report[10]);
void plat_dev_close(plat_dev_t *d);

/* ---- Dateien ---- */
FILE *plat_fopen(const char *path, const char *mode);
int plat_mtime(const char *path, long long *mtime);
/* Ruft cb für jeden Eintrag (ohne "." / "..") auf. */
int plat_list_dir(const char *dir, void (*cb)(void *ctx, const char *name), void *ctx);

/* ---- Orte ---- */
/* Ordner für config und beacons.tsv (ohne abschließenden '/'). */
void plat_config_dir(char *out, size_t n);
/* Liefert Ordner, die Profile enthalten (".../profiles", ".../steam_profiles",
 * Steam-Cloud ".../remote/profiles"). Rückgabe: Anzahl. */
int plat_profile_roots(const char *game_id, char roots[][1024], int max);

#ifdef __cplusplus
}
#endif
#endif
