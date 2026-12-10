# ets2-giants-beacon – Telemetrie-Plugin für ETS2/ATS, Linux (.so) und Windows (.dll).
CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wno-format-truncation
GAME    ?= $(HOME)/.local/share/Steam/steamapps/common/Euro Truck Simulator 2
PLUGIN   = ets2_giants_beacon.so
# Höchste erlaubte glibc-Symbolversion (ältere Steam-Runtimes)
MAX_GLIBC = 2.17

# Windows-Cross-Compiler: MinGW-w64 oder z. B. WIN_CC="zig cc -target x86_64-windows-gnu"
WIN_CC  ?= x86_64-w64-mingw32-gcc
WIN_CFLAGS ?= -O2 -Wall -Wextra -Wno-format-truncation -Wno-cast-function-type -Wno-unknown-warning-option -Wno-dll-attribute-on-redeclaration
WIN_LIBS = -lhid -lsetupapi -lshell32 -lole32 -ladvapi32 -luuid
DLL      = ets2_giants_beacon.dll

COMMON_C = src/savegame.c src/inflate.c
HEADERS  = src/savegame.h src/inflate.h src/platform.h src/beacon_table.h

all: $(PLUGIN) savecheck

build build/win:
	mkdir -p $@

# ---------- Linux ----------
build/ets2_beacon.o: src/ets2_beacon.cpp $(HEADERS) | build
	$(CC) -x c++ -std=gnu++17 -fno-exceptions -fno-rtti -fPIC $(CFLAGS) -Isdk -c -o $@ $<

build/%.o: src/%.c $(HEADERS) | build
	$(CC) -std=gnu11 -fPIC $(CFLAGS) -c -o $@ $<

$(PLUGIN): build/ets2_beacon.o build/savegame.o build/inflate.o build/platform_posix.o
	$(CC) -shared -o $@ $^ -lpthread
	@./tools/check_symbols.sh $@ $(MAX_GLIBC)

savecheck: tools/savecheck.c $(COMMON_C) src/platform_posix.c $(HEADERS)
	$(CC) -std=gnu11 $(CFLAGS) -Isrc -o $@ tools/savecheck.c $(COMMON_C) src/platform_posix.c -lpthread

# ---------- Windows ----------
windows: $(DLL) savecheck.exe beacontest.exe

build/win/ets2_beacon.o: src/ets2_beacon.cpp $(HEADERS) | build/win
	$(WIN_CC) -x c++ -std=gnu++17 -fno-exceptions -fno-rtti $(WIN_CFLAGS) -Isdk -c -o $@ $<

build/win/%.o: src/%.c $(HEADERS) | build/win
	$(WIN_CC) -std=gnu11 $(WIN_CFLAGS) -c -o $@ $<

$(DLL): build/win/ets2_beacon.o build/win/savegame.o build/win/inflate.o build/win/platform_win.o
	$(WIN_CC) -shared -static-libgcc -o $@ $^ $(WIN_LIBS)

savecheck.exe: tools/savecheck.c $(COMMON_C) src/platform_win.c $(HEADERS)
	$(WIN_CC) -std=gnu11 $(WIN_CFLAGS) -static -Isrc -o $@ tools/savecheck.c $(COMMON_C) src/platform_win.c $(WIN_LIBS)

beacontest.exe: tools/beacontest.c src/platform_win.c src/platform.h
	$(WIN_CC) -std=gnu11 $(WIN_CFLAGS) -static -Isrc -o $@ tools/beacontest.c src/platform_win.c $(WIN_LIBS)

# ---------- Installieren / Tests ----------
install: $(PLUGIN)
	mkdir -p "$(GAME)/bin/linux_x64/plugins"
	install -m 755 $(PLUGIN) "$(GAME)/bin/linux_x64/plugins/"

uninstall:
	rm -f "$(GAME)/bin/linux_x64/plugins/$(PLUGIN)"

test: $(PLUGIN) savecheck tests/test_harness.c
	$(CC) -O0 -Wall -o build/test_harness tests/test_harness.c -ldl
	./tests/run_tests.sh

clean:
	rm -rf build $(PLUGIN) savecheck $(DLL) savecheck.exe beacontest.exe *.pdb *.lib
.PHONY: all windows install uninstall test clean
