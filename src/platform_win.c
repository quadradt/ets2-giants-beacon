/*
 * platform_win.c – Windows-Umsetzung von platform.h.
 *
 * Läuft auch unter Proton/Wine. Dort findet es die Steam-Cloud-Spielstände
 * zusätzlich über WINEHOMEDIR im Linux-Home.
 */
#include "platform.h"

#include <initguid.h>
#include <knownfolders.h>

#include <hidsdi.h>
#include <setupapi.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define VID 0x340D
#define PID 0x1710

/* ---- UTF-8 <-> UTF-16 ---- */

static wchar_t *widen(const char *s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
	wchar_t *w = (wchar_t *)malloc((size_t)n * sizeof *w);
	if (w)
		MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
	return w;
}

static void narrow(const wchar_t *w, char *out, size_t n)
{
	if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL) && n)
		out[0] = 0;
}

/* ---- Zeit und Threads ---- */

double plat_now(void)
{
	static LARGE_INTEGER freq;
	LARGE_INTEGER c;
	if (!freq.QuadPart)
		QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&c);
	return (double)c.QuadPart / (double)freq.QuadPart;
}

void plat_sleep_ms(int ms) { Sleep((DWORD)ms); }

static DWORD WINAPI thread_tramp(LPVOID fn)
{
	((void (*)(void))fn)();
	return 0;
}

int plat_thread_start(plat_thread_t *t, void (*fn)(void))
{
	HANDLE h = CreateThread(NULL, 0, thread_tramp, (LPVOID)fn, 0, NULL);
	if (!h)
		return -1;
	t->h = h;
	return 0;
}

void plat_thread_join(plat_thread_t *t)
{
	if (!t->h)
		return;
	WaitForSingleObject((HANDLE)t->h, INFINITE);
	CloseHandle((HANDLE)t->h);
	t->h = NULL;
}

/* ---- USB über die HID-API ---- */

int plat_dev_scan(plat_dev_t *devs, int max, char *err, size_t errn)
{
	int n = 0;
	if (err && errn)
		err[0] = 0;
	GUID guid;
	HidD_GetHidGuid(&guid);
	HDEVINFO set = SetupDiGetClassDevsW(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
	if (set == INVALID_HANDLE_VALUE)
		return 0;
	SP_DEVICE_INTERFACE_DATA ifd;
	ifd.cbSize = sizeof ifd;
	for (DWORD i = 0; n < max && SetupDiEnumDeviceInterfaces(set, NULL, &guid, i, &ifd); i++) {
		DWORD need = 0;
		SetupDiGetDeviceInterfaceDetailW(set, &ifd, NULL, 0, &need, NULL);
		if (!need)
			continue;
		SP_DEVICE_INTERFACE_DETAIL_DATA_W *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)malloc(need);
		if (!det)
			break;
		det->cbSize = sizeof *det;
		if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, need, NULL, NULL)) {
			free(det);
			continue;
		}
		/* Erst ohne Zugriffsrechte öffnen, um VID/PID zu lesen (klappt auch bei gesperrten Geräten) */
		HANDLE probe = CreateFileW(det->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
		                           OPEN_EXISTING, 0, NULL);
		HIDD_ATTRIBUTES attr;
		attr.Size = sizeof attr;
		int match = probe != INVALID_HANDLE_VALUE && HidD_GetAttributes(probe, &attr) &&
		            attr.VendorID == VID && attr.ProductID == PID;
		if (probe != INVALID_HANDLE_VALUE)
			CloseHandle(probe);
		if (match) {
			HANDLE h = CreateFileW(det->DevicePath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
			                       OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
			if (h == INVALID_HANDLE_VALUE) {
				if (err && errn)
					snprintf(err, errn, "Rundumleuchte nicht oeffenbar (Fehler %lu)", GetLastError());
			} else {
				int outlen = 0;
				PHIDP_PREPARSED_DATA pp;
				if (HidD_GetPreparsedData(h, &pp)) {
					HIDP_CAPS caps;
					if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS)
						outlen = caps.OutputReportByteLength;
					HidD_FreePreparsedData(pp);
				}
				devs[n].h = (intptr_t)h;
				devs[n].outlen = outlen;
				n++;
			}
		}
		free(det);
	}
	SetupDiDestroyDeviceInfoList(set);
	return n;
}

int plat_dev_write(plat_dev_t *d, const unsigned char report[10])
{
	HANDLE h = (HANDLE)d->h;
	/* Windows verlangt genau OutputReportByteLength (bei der Leuchte 65 = Report-ID + 64 Byte),
	 * Rest mit Nullen auffüllen – wie hidapi. */
	unsigned char buf[1024];
	DWORD len = d->outlen > 0 && d->outlen <= (int)sizeof buf ? (DWORD)d->outlen : 10;
	memset(buf, 0, sizeof buf);
	memcpy(buf, report, len < 10 ? len : 10);
	if (d->outlen <= 0)   /* kein Interrupt-OUT bekannt: Control-Transfer */
		return HidD_SetOutputReport(h, buf, 10) ? 0 : -1;

	OVERLAPPED ov;
	memset(&ov, 0, sizeof ov);
	ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
	if (!ov.hEvent)
		return 1;
	DWORD written = 0;
	int rc = 0;
	if (!WriteFile(h, buf, len, NULL, &ov)) {
		DWORD e = GetLastError();
		if (e != ERROR_IO_PENDING)
			rc = -1;
		else if (WaitForSingleObject(ov.hEvent, 500) != WAIT_OBJECT_0) {
			CancelIo(h);
			GetOverlappedResult(h, &ov, &written, TRUE);
			rc = 1;
		} else if (!GetOverlappedResult(h, &ov, &written, FALSE))
			rc = -1;
	}
	CloseHandle(ov.hEvent);
	return rc;
}

void plat_dev_close(plat_dev_t *d)
{
	if (d->h && (HANDLE)d->h != INVALID_HANDLE_VALUE)
		CloseHandle((HANDLE)d->h);
	d->h = 0;
}

/* ---- Dateien ---- */

FILE *plat_fopen(const char *path, const char *mode)
{
	wchar_t *wp = widen(path), *wm = widen(mode);
	FILE *f = wp && wm ? _wfopen(wp, wm) : NULL;
	free(wp);
	free(wm);
	return f;
}

int plat_mtime(const char *path, long long *mtime)
{
	wchar_t *wp = widen(path);
	WIN32_FILE_ATTRIBUTE_DATA a;
	int ok = wp && GetFileAttributesExW(wp, GetFileExInfoStandard, &a);
	free(wp);
	if (!ok)
		return -1;
	unsigned long long t = ((unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32) |
	                       a.ftLastWriteTime.dwLowDateTime;
	*mtime = (long long)(t / 10000000ULL) - 11644473600LL;
	return 0;
}

int plat_list_dir(const char *dir, void (*cb)(void *ctx, const char *name), void *ctx)
{
	char pat[1100];
	snprintf(pat, sizeof pat, "%s/*", dir);
	wchar_t *wp = widen(pat);
	if (!wp)
		return -1;
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(wp, &fd);
	free(wp);
	if (h == INVALID_HANDLE_VALUE)
		return -1;
	do {
		if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
			continue;
		char name[600];
		narrow(fd.cFileName, name, sizeof name);
		cb(ctx, name);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return 0;
}

/* ---- Orte ---- */

static void slashes(char *s)
{
	for (; *s; s++)
		if (*s == '\\')
			*s = '/';
}

static int env_utf8(const wchar_t *name, char *out, size_t n)
{
	wchar_t buf[1024];
	DWORD r = GetEnvironmentVariableW(name, buf, 1024);
	if (!r || r >= 1024)
		return -1;
	narrow(buf, out, n);
	slashes(out);
	return 0;
}

void plat_config_dir(char *out, size_t n)
{
	char base[900];
	if (env_utf8(L"APPDATA", base, sizeof base))
		snprintf(base, sizeof base, ".");
	snprintf(out, n, "%s/ets2-beacon", base);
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

static int add_userdata(char roots[][1024], int n, int max, const char *steam, const char *appid)
{
	char ud[1024];
	snprintf(ud, sizeof ud, "%s/userdata", steam);
	userdata_ctx c = {roots, n, max, ud, appid};
	plat_list_dir(ud, userdata_cb, &c);
	return c.n;
}

int plat_profile_roots(const char *game_id, char roots[][1024], int max)
{
	int ats = game_id && !strcmp(game_id, "ats");
	const char *dir = ats ? "American Truck Simulator" : "Euro Truck Simulator 2";
	const char *appid = ats ? "270880" : "227300";
	int n = 0;

	/* Dokumente (auch wenn per OneDrive umgeleitet) */
	PWSTR docs = NULL;
	if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Documents, 0, NULL, &docs)) && docs) {
		char d[900];
		narrow(docs, d, sizeof d);
		slashes(d);
		if (n + 2 <= max) {
			snprintf(roots[n++], 1024, "%s/%s/profiles", d, dir);
			snprintf(roots[n++], 1024, "%s/%s/steam_profiles", d, dir);
		}
	}
	if (docs)
		CoTaskMemFree(docs);

	/* Steam-Cloud: <Steam>/userdata/<id>/<appid>/remote/profiles */
	wchar_t sp[1024];
	DWORD sz = sizeof sp;
	if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, NULL, sp, &sz) ==
	    ERROR_SUCCESS) {
		char s[900];
		narrow(sp, s, sizeof s);
		slashes(s);
		n = add_userdata(roots, n, max, s, appid);
	}

	/* Proton/Wine: die Steam-Cloud liegt im Linux-Home ("\??\Z:\home\name") */
	char wh[900];
	if (!env_utf8(L"WINEHOMEDIR", wh, sizeof wh)) {
		const char *h = wh;
		if (!strncmp(h, "/?" "?/", 4))   /* NT-Präfix vor dem Laufwerk */
			h += 4;
		static const char *steam_dirs[] = {"%s/.local/share/Steam", "%s/.var/app/com.valvesoftware.Steam/data/Steam",
		                                   "%s/.var/app/com.valvesoftware.Steam/.local/share/Steam"};
		for (size_t i = 0; i < sizeof steam_dirs / sizeof *steam_dirs; i++) {
			char s[1000];
			snprintf(s, sizeof s, steam_dirs[i], h);
			n = add_userdata(roots, n, max, s, appid);
		}
	}
	return n;
}
