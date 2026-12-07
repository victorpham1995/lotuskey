#!/usr/bin/env bash
# Builds a distro-agnostic tarball with prebuilt binaries + install.sh
# (works on any glibc >= 2.35 distro: Debian, Ubuntu, Fedora, openSUSE, Arch, Void, Gentoo ...)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"
ROOT_DIR="$(dirname "$SCRIPT_DIR")"
VERSION="$(cat "$SCRIPT_DIR/VERSION")"
ARCH="${ARCH:-$(uname -m)}"
case "$ARCH" in
    aarch64|arm64|armv8*) ARCH="aarch64" ;;
    x86_64|amd64|x64)     ARCH="x86_64" ;;
esac
OUT_DIR="${OUT_DIR:-$ROOT_DIR/dist}"
NAME="lotuskey-${VERSION}-linux-${ARCH}"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf "$WORK_DIR"' EXIT

echo "=== Building generic tarball: ${NAME}.tar.gz ==="
[ "${SKIP_COMPILE:-0}" = "1" ] || "$SCRIPT_DIR/build_binaries.sh"

mkdir -p "$WORK_DIR/$NAME"
cd "$ROOT_DIR"
cp -a assets bin config core engine icons include lib packaging src ui install.sh setup.sh README.md "$WORK_DIR/$NAME/"
if [ -f "$ROOT_DIR/flake.nix" ]; then
    cp -a "$ROOT_DIR/flake.nix" "$WORK_DIR/$NAME/"
fi
cp -a bin/ibus-engine-lotuskey bin/lotuskey-uinput bin/lotuskey-autostart "$WORK_DIR/$NAME/bin/"
find "$WORK_DIR/$NAME" -name '__pycache__' -prune -exec rm -rf {} +

mkdir -p "$OUT_DIR"
tar -C "$WORK_DIR" --owner=0 --group=0 -czf "$OUT_DIR/${NAME}.tar.gz" "$NAME"
rm -rf "$WORK_DIR"
echo "[OK] Built tarball: $OUT_DIR/${NAME}.tar.gz"
