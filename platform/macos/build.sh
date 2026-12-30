#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
if [[ "$(uname -s)" != Darwin ]]; then
    echo "SKey for macOS requires the macOS SDK and Swift." >&2
    exit 1
fi
export MACOSX_DEPLOYMENT_TARGET=13.0
src=platform/macos
out=build/macos
app="$out/SKey.app"
bin="$app/Contents/MacOS"
res="$app/Contents/Resources"
icons="$out/SKey.icon"
case "$*" in
    ""|--universal) ;;
    *) echo "usage: bash platform/macos/build.sh [--universal]" >&2; exit 2 ;;
esac

# Check the selected toolchain before removing the last successful build.
if ! actool_version=$(xcrun actool --version --output-format human-readable-text 2>/dev/null |
    awk '$1 == "short-bundle-version:" { print $2 }') ||
    [[ ! "$actool_version" =~ ^[0-9]+(\.|$) ]] || (( ${actool_version%%.*} < 26 )); then
    echo "SKey's .icon requires actool from full Xcode 26 or later (found: ${actool_version:-unavailable})." >&2
    echo "Select Xcode with DEVELOPER_DIR or xcode-select; Command Line Tools alone are insufficient." >&2
    exit 1
fi

rm -rf "$app" "$out/SKey Settings.app" "$out/objects" "$icons"
mkdir -p "$bin" "$res" "$icons/Assets"
cp "$src/Info.plist" "$app/Contents/Info.plist"

# Let Apple apply the system mask and render the complete legacy ICNS as well.
cp "$src/icon.json" "$icons/"
cp platform/shared/logo.png "$icons/Assets/"
# actool can reuse a different checkout's working directory across builds.
xcrun actool "$PWD/$icons" --compile "$PWD/$res" --platform macosx --target-device mac \
    --minimum-deployment-target "$MACOSX_DEPLOYMENT_TARGET" --app-icon SKey \
    --standalone-icon-behavior all --output-format human-readable-text \
    --output-partial-info-plist "$PWD/$out/icon.plist"
/usr/libexec/PlistBuddy -c "Merge $out/icon.plist" "$app/Contents/Info.plist"
plutil -lint "$app/Contents/Info.plist"

for arch in arm64 x86_64; do
    dir="$out/objects/$arch"
    mkdir -p "$dir"
    objects=()
    for source in src/*.c; do
        object="$dir/$(basename "$source").o"
        xcrun --sdk macosx clang -arch "$arch" -std=c11 -O2 -Iinclude -Isrc -c "$source" -o "$object"
        objects+=("$object")
    done
    swiftc=(xcrun --sdk macosx swiftc -target "$arch-apple-macosx$MACOSX_DEPLOYMENT_TARGET"
            -swift-version 5 -O -import-objc-header include/skey.h)
    common=("$src"/{Preferences,MacroFile,AppQuirks,HookEngine,ReleaseTag,AppUpdate,UpdateWindow,Updater}.swift
            "${objects[@]}" -framework AppKit -framework CryptoKit)
    "${swiftc[@]}" -parse-as-library "${common[@]}" "$src"/{Panels,Settings,Smoke}.swift -o "$dir/smoke"
    "${swiftc[@]}" -parse-as-library "${common[@]}" "$src"/{main,PopoverView,Window,Settings,Panels,AccessibilityGuide}.swift \
        -framework ApplicationServices -framework CoreGraphics -framework SwiftUI \
        -framework ServiceManagement -o "$dir/SKey"
done

xcrun lipo -create "$out"/objects/{arm64,x86_64}/smoke -output "$out/smoke"
"$out/smoke"
xcrun lipo -create "$out"/objects/{arm64,x86_64}/SKey -output "$bin/SKey"
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict "$app"
echo "Built $app (arm64 x86_64)"
