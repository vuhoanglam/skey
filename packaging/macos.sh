#!/bin/bash
# Run after the smoke-tested universal build. Do not install on this machine.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
version=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' platform/macos/Info.plist)
arch=universal
case "$*" in
    ""|--universal) ;;
    *) echo "usage: bash packaging/macos.sh [--universal]" >&2; exit 2 ;;
esac
# Xcode 27's lipo rejects several architectures in one -verify_arch.
for slice in arm64 x86_64; do
    xcrun lipo build/macos/SKey.app/Contents/MacOS/SKey -verify_arch "$slice"
done
out="build/packages/SKey-$version-macOS-$arch.pkg"
mkdir -p "$root/files/Applications" build/packages
app="$root/files/Applications/SKey.app"
ditto build/macos/SKey.app "$app"

if [[ -n "${APPLE_SIGN_APP_IDENTITY:-}" ]]; then
    codesign --force --options runtime --timestamp --sign "$APPLE_SIGN_APP_IDENTITY" "$app"
fi
codesign --verify --strict --verbose=2 "$app"

pkgbuild --analyze --root "$root/files" "$root/bundles.plist"
# Never relocate an upgrade to a developer's build directory.
python3 - "$root/bundles.plist" <<'PY'
import plistlib, sys
from pathlib import Path
path = Path(sys.argv[1])
entries = plistlib.loads(path.read_bytes())
if len(entries) != 1 or entries[0]['RootRelativeBundlePath'] != 'Applications/SKey.app':
    raise SystemExit('Expected only Applications/SKey.app')
for entry in entries:
    entry['BundleIsRelocatable'] = False
    entry['BundleOverwriteAction'] = 'upgrade'
path.write_bytes(plistlib.dumps(entries))
PY
mkdir "$root/scripts"
/usr/bin/install -m 755 packaging/macos/postinstall "$root/scripts/postinstall"
pkg_args=(
    --scripts "$root/scripts"
    --root "$root/files"
    --identifier org.skey.desktop
    --version "$version"
    --component-plist "$root/bundles.plist"
    --install-location /
)
if [[ -n "${APPLE_SIGN_INSTALLER_IDENTITY:-}" ]]; then
    pkg_args+=(--sign "$APPLE_SIGN_INSTALLER_IDENTITY" --timestamp)
fi
pkgbuild "${pkg_args[@]}" "$out"

if [[ -n "${APPLE_NOTARY_APPLE_ID:-}" && -n "${APPLE_NOTARY_TEAM_ID:-}" && -n "${APPLE_NOTARY_PASSWORD:-}" ]]; then
    xcrun notarytool submit "$out" \
        --apple-id "$APPLE_NOTARY_APPLE_ID" \
        --team-id "$APPLE_NOTARY_TEAM_ID" \
        --password "$APPLE_NOTARY_PASSWORD" \
        --wait
    xcrun stapler staple "$out"
    xcrun stapler validate "$out"
fi
shasum -a 256 "$out"
