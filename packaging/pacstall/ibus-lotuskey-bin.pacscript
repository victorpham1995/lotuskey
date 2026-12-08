pkgname="ibus-lotuskey-bin"
gives="ibus-lotuskey"
pkgver="2.5.0"
pkgdesc="Vietnamese Input Method Engine for Linux (IBus / Fcitx5 / UInput)"
arch=("amd64" "arm64")
url="https://github.com/victorpham1995/lotuskey"
license=("MIT")
maintainer=("Victor Pham <longphamhoang108@gmail.com>")
repology=("project: ibus-lotuskey")
depends=("ibus" "libibus-1.0-5" "python3" "python3-gi" "gir1.2-gtk-3.0" "gir1.2-gdkpixbuf-2.0" "librsvg2-common")
optdepends=(
  "gir1.2-ibus-1.0: IBus introspection support"
  "libnotify-bin: desktop notifications"
  "fcitx5: Fcitx5 synchronization"
  "wtype: Wayland UInput daemon support"
  "xdotool: X11 UInput daemon support"
)
breaks=("ibus-lotuskey" "ibus-lotuskey-git")
replaces=("ibus-lotuskey")
source_amd64=("https://github.com/victorpham1995/lotuskey/releases/download/v${pkgver}/ibus-lotuskey_${pkgver}_amd64.deb")
sha256_amd64=("36984d672cb9f107eca8b02a5bc66bcd50c724c6c7015900a88c8dd6d3ee9a26")
source_arm64=("https://github.com/victorpham1995/lotuskey/releases/download/v${pkgver}/ibus-lotuskey_${pkgver}_arm64.deb")
sha256_arm64=("405e96e11276836b57a89403d653a9810907a354610c81525cae214b92135d28")
