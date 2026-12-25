#!/bin/bash
# Build sigilo.ipa (arm64 iOS 26+) from Linux: clang + ld64.lld + iPhoneOS SDK.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SDK=${SIGILO_SDK:-$HOME/.local/share/sigilo-sdk/repo/iPhoneOS16.5.sdk}
OSSL=${OPENSSL_FW:-$HOME/.local/share/sigilo-sdk/zsign/OpenSSL.framework}
MZ=${ZSIGN_SRC:-$HOME/.local/share/sigilo-sdk/zsign/zsign-pkg}/src/third-party/minizip
OUT="$ROOT/build"
APP="$OUT/Payload/sigilo.app"
PAY="$OUT/Payload"
OBJ="$OUT/obj"
CC=clang
CXX=clang++
TARGET=arm64-apple-ios26.0
CFLAGS="-O2 -fPIC -Wall -Wextra -Wno-unused-parameter"
[ -d "$SDK/System/Library/Frameworks" ] || { echo "SDK not found: $SDK"; exit 1; }
[ -d "$OSSL" ] || { echo "OpenSSL.framework not found: $OSSL"; exit 1; }
[ -f "$OUT/zsign/libzsign.a" ] || "$ROOT/tools/build_zsign_ios.sh"
rm -rf "$PAY" "$OBJ"; mkdir -p "$APP" "$OBJ" "$APP/Frameworks"
for f in k2_repo k2_decode k2_search sig_zip; do
    $CC $CFLAGS -Isrc -I"$MZ" -target $TARGET -isysroot "$SDK" -c "$ROOT/src/$f.c" -o "$OBJ/$f.o"
done
for f in ioapi unzip zip; do
    $CC $CFLAGS -target $TARGET -isysroot "$SDK" -Wno-deprecated-declarations -c "$MZ/$f.c" -o "$OBJ/mz_$f.o"
done
mkdir -p "$OBJ/inc"; ln -sfn "$OSSL/Headers" "$OBJ/inc/openssl"; ln -sfn "$OSSL/Headers" "$OBJ/inc/OpenSSL"
$CC $CFLAGS -Isrc -Iios -I"$OBJ/inc" -target $TARGET -isysroot "$SDK" -c "$ROOT/ios/p12check.c" -o "$OBJ/p12check.o"
$CC $CFLAGS -Isrc -Iios -I"$OBJ/inc" -target $TARGET -isysroot "$SDK" -c "$ROOT/ios/ota_server.c" -o "$OBJ/ota_server.o"
$CC $CFLAGS -Isrc -Iios -target $TARGET -isysroot "$SDK" -fobjc-arc -c "$ROOT/ios/main.m" -o "$OBJ/main.o"
FW="$APP/Frameworks/OpenSSL.framework"
mkdir -p "$FW"
cp -a "$OSSL/OpenSSL" "$OSSL/Info.plist" "$OSSL/PrivacyInfo.xcprivacy" "$FW/"
chmod 0755 "$FW/OpenSSL"
$CXX -target $TARGET -isysroot "$SDK" -fuse-ld=lld -Wl,-platform_version,ios,26.0,26.0 \
    "$OBJ"/*.o "$OUT/zsign/libzsign.a" \
    -F "$OSSL/.." -framework OpenSSL \
    -rpath @executable_path/Frameworks \
    -framework UIKit -framework QuartzCore -framework CoreGraphics -framework Foundation -framework MobileCoreServices -framework UniformTypeIdentifiers -framework Security -framework AVFoundation -framework UserNotifications -framework BackgroundTasks -lz \
    -o "$APP/sigilo"
cp "$ROOT/ios/Info.plist" "$ROOT/ios/sources.json" "$APP/"
# Assets.car (light + dark icon) compiled by actool when available
ACTOOL=${SIGILO_ACTOOL:-$HOME/.local/share/sigilo-sdk/actool}
if [ -x "$ACTOOL" ]; then
    mkdir -p "$OUT/assets"
    "$ACTOOL" --compile "$OUT/assets" --platform iphoneos --minimum-deployment-target 26.0 \
        --app-icon AppIcon --output-partial-info-plist "$OUT/assets/partial.plist" \
        "$ROOT/ios/Assets.xcassets" >/dev/null || { echo "actool failed"; exit 1; }
    # Guard: actool must emit the tinted appearance (used by iOS 26 Clear).
    grep -q ISAppearanceTintable "$OUT/assets/Assets.car" || {
        echo "Assets.car missing ISAppearanceTintable (wrong actool?)"; exit 1; }
    cp "$OUT/assets/Assets.car" "$APP/Assets.car"
else
    echo "actool missing: light icon only (flat PNG)"
    for f in "$ROOT"/ios/AppIcon60x60@*.png "$ROOT"/ios/AppIcon76x76*.png "$ROOT"/ios/AppIcon40x40@*.png "$ROOT"/ios/AppIcon29x29@*.png; do cp "$f" "$APP/"; done
fi
# ad-hoc signing with zsign (re-signed afterwards by Feather/KSign/AltStore)
if [ "${SKIP_SIGN:-0}" != "1" ] && command -v zsign >/dev/null 2>&1; then
    zsign -q -a -f "$APP" || { echo "zsign ad-hoc failed"; exit 1; }
fi
rm -f "$OUT/sigilo.ipa"
python3 - "$PAY" "$OUT/sigilo.ipa" <<'PY'
import os, sys, zipfile
pay, ipa = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(ipa, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for base, dirs, files in os.walk(pay):
        dirs.sort(); files.sort()
        if base != pay and not files and not dirs:
            z.writestr(zipfile.ZipInfo(os.path.relpath(base, os.path.dirname(pay)) + "/"), b"")
        for f in files:
            full = os.path.join(base, f)
            arc = os.path.relpath(full, os.path.dirname(pay))
            zi = zipfile.ZipInfo(arc)
            mode = 0o755 if (f == "sigilo" or os.access(full, os.X_OK)) else 0o644
            zi.external_attr = ((mode) | 0o100000) << 16
            zi.compress_type = zipfile.ZIP_DEFLATED
            with open(full, "rb") as src: z.writestr(zi, src.read())
PY
ls -la "$OUT/sigilo.ipa"
file "$APP/sigilo"
