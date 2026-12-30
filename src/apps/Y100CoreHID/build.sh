#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
export CLANG_MODULE_CACHE_PATH="$PWD/build/clang-cache"
uid="$(id -u)"
if [ "$uid" -eq 0 ]; then echo 'Build as the target desktop user.' >&2; exit 2; fi
corehid="${COREHID_SRC:-../../../../corehid}"
if [ "$(git -C "$corehid" rev-parse HEAD)" != "344e0c4c6d821f82346d67502eb5c7b2a1e408ae" ]; then
    echo "Expected Karabiner-CoreHID-VirtualHIDDevice 2.2.0" >&2; exit 2
fi
exe=Karabiner-VirtualHIDDevice-Daemon
app="build/$exe.app"
mkdir -p "$app/Contents/MacOS"
xcrun clang++ -std=c++23 -Wall -Wextra test_health.cpp -o build/test_health
build/test_health
cp Info.plist "$app/Contents/Info.plist"
xcrun clang -fno-objc-arc -I"$corehid/vendor/vendor/include" -c "$corehid/vendor/vendor/src/pqrs/osx/autorelease_pool/PQRSOSXAutoreleasePoolImpl.m" -o build/pool.o
xcrun clang++ -std=c++23 -O2 -Wall -Wextra -fblocks "-DY100_UID=$uid" \
  -isystem "$corehid/vendor/vendor/include" -isystem "$corehid/include" \
  -isystem ../../../vendor/Karabiner-DriverKit-VirtualHIDDevice/include -isystem ../../../vendor/vendor/include \
  adapter.cpp build/pool.o -framework Foundation -framework CoreFoundation -framework IOKit \
  -o "$app/Contents/MacOS/$exe"
codesign -s - --force --options runtime --identifier local.y100.Karabiner-CoreHID-Adapter "$app"
codesign --verify --strict "$app"
python3 test_config.py "$app/Contents/MacOS/$exe"
xcrun swiftc -module-cache-path "$PWD/build/swift-cache" test.swift -o build/Y100-Verify
xcrun swiftc -module-cache-path "$PWD/build/swift-cache" ime_test.swift -o build/Y100-IME
