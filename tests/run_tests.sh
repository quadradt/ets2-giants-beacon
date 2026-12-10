#!/bin/sh
# Testet die Spielstand-Erkennung (Text, BSII, verschlüsselt) für Linux und – falls
# savecheck.exe gebaut und Wine vorhanden ist – auch die Windows-Version.
# TEST_HW=1: zusätzlich Probelauf des Plugins mit den echten Leuchten (schaltet sie ~5 s).
set -e
cd "$(dirname "$0")/.."
fx=build/fixtures
python3 tests/make_fixtures.py "$fx" >/dev/null
fail=0
check() {  # Programm, Datei, erwartetes Ergebnis, weitere Argumente
	prog=$1; f=$2; want=$3; shift 3
	got=$($prog "$fx/$f" "$@" 2>/dev/null | tr -d '\r' | sed -n 's/^Ergebnis: *\([a-z]*\).*/\1/p')
	if [ "$got" = "$want" ]; then echo "ok    $prog $f $* -> $got"; else echo "FAIL  $prog $f $* -> $got (erwartet $want)"; fail=1; fi
}
progs="./savecheck"
WINE=$(command -v wine || command -v wine64 || true)
if [ -f savecheck.exe ] && [ -n "$WINE" ]; then
	export WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" WINEPREFIX="${WINEPREFIX:-$PWD/build/wineprefix}"
	progs="$progs wine_savecheck"
fi
wine_savecheck() { f=$1; shift; "$WINE" savecheck.exe "Z:$PWD/$f" "$@"; }
for prog in $progs; do
	for f in text.sii bsii.sii enc_text.sii enc_bsii.sii; do
		check "$prog" $f round                                   # zugewiesener LKW: DAF mit Bonfire
		check "$prog" $f blink --plate "TEST 2"                  # Telemetrie meldet anderen LKW -> per Kennzeichen
		check "$prog" $f round --plate "TEST 1" --truck daf.xf
		check "$prog" $f unbekannt --plate "XX 999"              # LKW nicht im Spielstand
	done
done
if [ "${TEST_HW:-0}" = 1 ]; then
	echo "--- Plugin laden (schaltet angeschlossene Leuchten) ---"
	./build/test_harness ./ets2_giants_beacon.so "TEST 2" | grep -E 'init|ets2-beacon|shutdown'
fi
exit $fail
