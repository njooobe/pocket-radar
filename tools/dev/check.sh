#!/usr/bin/env bash
# Tutte le prove della CI, in locale: da lanciare prima di ogni commit.
#
#   tools/dev/check.sh
#
# Parte portabile (test e vettori del protocollo), telefono finto, firmware e
# app Android (test, controlli, APK di rilascio). Il firmware viene prima: l'app
# porta con sé quello appena costruito, per metterlo sulla scheda. Serve
# l'ambiente già pronto: ESP-IDF caricato (idf.py) e un JDK per Gradle
# (JAVA_HOME), come nel README.
set -euo pipefail
cd "$(dirname "$0")/../.."

log=$(mktemp)
trap 'rm -f "$log"' EXIT
step() { printf '== %s\n' "$1"; }
# Runs a command quietly; on failure shows the end of what it said.
quiet() {
    if ! "$@" > "$log" 2>&1; then
        tail -n 40 "$log"
        printf '\nNON PASSA: %s\n' "$*"
        exit 1
    fi
}

step "parte portabile e vettori del protocollo"
quiet cmake -S tools/sim -B build -G Ninja
quiet cmake --build build
quiet ctest --test-dir build --output-on-failure
quiet uv run tools/fakephone/fakephone.py --self-test protocol/test-vectors.json

step "firmware"
if ! command -v idf.py > /dev/null; then
    echo "idf.py non c'è: carica l'ambiente di ESP-IDF (vedi README) e riprova"
    exit 1
fi
(cd firmware && quiet idf.py build)

step "app Android: test, controlli, APK"
(cd android && quiet ./gradlew testDebugUnitTest lintDebug assembleRelease)

echo "tutte le prove passano"
