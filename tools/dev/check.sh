#!/usr/bin/env bash
# Every CI check, run locally: to be run before each commit.
#
#   tools/dev/check.sh
#
# The documents (twins and links), the list of files to download, the portable
# part (tests and protocol vectors), the fake phone, the firmware and the
# Android app (tests, lint, release APK). The firmware comes first: the app
# carries the one just built, to put it on the device. The environment must be
# ready: ESP-IDF loaded (idf.py) and a JDK for Gradle (JAVA_HOME), as in the
# README.
set -euo pipefail
cd "$(dirname "$0")/../.."

log=$(mktemp)
trap 'rm -f "$log"' EXIT
step() { printf '== %s\n' "$1"; }
# Runs a command quietly; on failure shows the end of what it said.
quiet() {
    if ! "$@" > "$log" 2>&1; then
        tail -n 40 "$log"
        printf '\nFAILED: %s\n' "$*"
        exit 1
    fi
}

step "documents"
quiet python3 tools/dev/check_docs.py
quiet python3 tools/dev/data_list.py --check
quiet python3 tools/dev/schematic.py --check
quiet python3 tools/dev/case_layout.py --check

step "portable part and protocol vectors"
quiet cmake -S tools/sim -B build -G Ninja
quiet cmake --build build
quiet ctest --test-dir build --output-on-failure
quiet uv run tools/fakephone/fakephone.py --self-test protocol/test-vectors.json

step "firmware"
if ! command -v idf.py > /dev/null; then
    echo "no idf.py: load the ESP-IDF environment (see the README) and try again"
    exit 1
fi
(cd firmware && quiet idf.py build)

step "Android app: tests, lint, APK"
(cd android && quiet ./gradlew testDebugUnitTest lintDebug assembleRelease)

echo "all checks pass"
