#!/bin/sh
# Builds the Zygisk module zip: zygisk/out/gtasa-de-aml-zygisk.zip
# Needs loader/aml/libs/arm64-v8a/libAML.so (loader/build_aml_arm64.sh).
set -e
cd "$(dirname "$0")"
NDK="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/27.3.13750724}"
BIN="$(echo "$NDK"/toolchains/llvm/prebuilt/*/bin)"
AML=../loader/aml/libs/arm64-v8a/libAML.so
[ -f "$AML" ] || { echo "missing $AML, run loader/build_aml_arm64.sh" >&2; exit 1; }
rm -rf out && mkdir -p out/stage/zygisk
"$BIN/aarch64-linux-android30-clang++" -shared -fPIC -O2 -std=c++17 -fno-exceptions -fno-rtti \
  -static-libstdc++ -Wl,-z,max-page-size=16384 -s -llog jni/main.cpp -o out/stage/zygisk/arm64-v8a.so
cp -R module/. out/stage/
cp "$AML" out/stage/libAML.so
(cd out/stage && zip -qr ../gtasa-de-aml-zygisk.zip .)
echo "out/gtasa-de-aml-zygisk.zip"
