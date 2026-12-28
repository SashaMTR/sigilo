#!/bin/bash
# Compile zsign (lib OSS, github khcrysalis/Zsign-Package) + OpenSSL.xcframework
# for arm64-apple-ios16.0. Output: build/zsign/libzsign.a
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SDK=${SIGILO_SDK:-$HOME/.local/share/sigilo-sdk/repo/iPhoneOS16.5.sdk}
ZS=${ZSIGN_SRC:-$HOME/.local/share/sigilo-sdk/zsign/zsign-pkg}
OSSL=${OPENSSL_FW:-$HOME/.local/share/sigilo-sdk/zsign/OpenSSL.framework}
OUT="$ROOT/build/zsign"
OBJ="$OUT/obj"
INC="$OUT/inc"
[ -d "$SDK/System/Library/Frameworks" ] || { echo "SDK not found: $SDK"; exit 1; }
[ -d "$ZS/src" ] || { echo "zsign source not found: $ZS"; exit 1; }
[ -d "$OSSL/Headers" ] || { echo "OpenSSL.framework not found: $OSSL"; exit 1; }
rm -rf "$OBJ" "$INC"; mkdir -p "$OBJ" "$INC"
ln -s "$OSSL/Headers" "$INC/openssl"
ln -s "$OSSL/Headers" "$INC/OpenSSL"
CXX="clang++ -target arm64-apple-ios16.0 -isysroot $SDK -std=c++17 -O2 -fPIC -DZSIGN_VERSION=1.1.1 -I$INC -I$ZS/src -I$ZS/src/common"
SRCS="src/archo.cpp src/bundle.cpp src/macho.cpp src/openssl.cpp swift/utils.mm src/signing.cpp swift/zsign.mm src/common/base64.cpp src/common/fs.cpp src/common/json.cpp src/common/log.cpp src/common/sha.cpp src/common/timer.cpp src/common/util.cpp"
for f in $SRCS; do
    out="$OBJ/$(echo "$f" | tr '/' '_').o"
    $CXX -c "$ZS/$f" -o "$out"
done
ar rcs "$OUT/libzsign.a" "$OBJ"/*.o
(llvm-ranlib "$OUT/libzsign.a" 2>/dev/null || ranlib "$OUT/libzsign.a") || true
rm -rf "$OBJ" "$INC"
ls -la "$OUT/libzsign.a"
