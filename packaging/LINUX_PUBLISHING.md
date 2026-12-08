# Hướng dẫn phát hành Lotus Key lên các kho Linux

Tài liệu tổng hợp toàn bộ bộ cấu hình đã chuẩn bị sẵn cho từng hệ sinh thái Linux (mỗi kho Linux chỉ đọc mã nguồn / gói release Linux và **không** ảnh hưởng tới bản Windows trên Microsoft Store).

---

## 1. Arch Linux / Manjaro / EndeavourOS — Arch AUR
- **Thư mục chuẩn bị sẵn:** `packaging/aur/` (`PKGBUILD`, `.SRCINFO`, `ibus-lotuskey.install`)
- **Các bước đẩy lên AUR (`aur.archlinux.org`):**
  ```bash
  git clone ssh://aur@aur.archlinux.org/ibus-lotuskey-bin.git /tmp/aur-lotuskey
  cp packaging/aur/PKGBUILD packaging/aur/.SRCINFO packaging/aur/ibus-lotuskey.install /tmp/aur-lotuskey/
  cd /tmp/aur-lotuskey
  git add PKGBUILD .SRCINFO ibus-lotuskey.install
  git commit -m "Release v2.5.0"
  git push
  ```
- Người dùng cài đặt bằng: `yay -S ibus-lotuskey-bin` (hoặc `paru -S ibus-lotuskey-bin`).

---

## 2. Fedora / RHEL / Rocky / Alma — Fedora COPR
- **File chuẩn bị sẵn:** `packaging/copr/ibus-lotuskey.spec`
- **Các bước submit (tự build & ký GPG tự động cho `x86_64` và `aarch64`):**
  1. Đăng nhập https://copr.fedorainfracloud.org bằng tài khoản Fedora (FAS).
  2. Chọn **New Project** -> đặt tên **`lotuskey`** -> bật chroots Fedora (`fedora-40`, `fedora-41`, `fedora-rawhide` cho `x86_64` & `aarch64`).
  3. Vào **Packages -> New Package -> Build with SCM**:
     - Clone URL: `https://github.com/victorpham1995/lotuskey.git`
     - Committish: `main`
     - Spec File: `packaging/copr/ibus-lotuskey.spec`
     - Bật **Auto-rebuild** nếu muốn COPR tự build lại khi đẩy code mới.
- Người dùng cài đặt bằng:
  ```bash
  sudo dnf copr enable <username>/lotuskey
  sudo dnf install ibus-lotuskey
  ```

---

## 3. Ubuntu / Linux Mint / Pop!_OS — Ubuntu PPA (Launchpad)
- **PPA chính thức đã kích hoạt & build xong (`22.04 jammy`, `24.04 noble`, `26.04 resolute` — `amd64` & `arm64`):**
  - URL: https://launchpad.net/~victorpham/+archive/ubuntu/lotuskey
  - Thư mục cấu hình nguồn: `packaging/debian/` (`source/format`, `control`, `rules`, `changelog`, `copyright`, `ibus-lotuskey.conffiles`, `ibus-lotuskey.postinst`, `ibus-lotuskey.postrm`)
- Người dùng cài đặt bằng:
  ```bash
  sudo add-apt-repository ppa:victorpham/lotuskey
  sudo apt update && sudo apt install ibus-lotuskey
  ```
- Để cập nhật bản mới lên PPA sau này (trên Ubuntu/WSL Ubuntu):
  ```bash
  VER=2.5.0
  git archive --format=tar.gz --prefix="ibus-lotuskey-${VER}/" HEAD -o "../ibus-lotuskey_${VER}.orig.tar.gz"
  ln -s packaging/debian debian
  debuild -S -sa -k3C430A0D64C57C23E00BD7D1A81B251857D7FD4C
  rm debian
  dput ppa:victorpham/lotuskey "../ibus-lotuskey_${VER}-1_source.changes"
  ```

---

## 4. Đa distro (Ubuntu + Debian + Fedora + openSUSE) — openSUSE Build Service (OBS)
- **File chuẩn bị sẵn:** Dùng chung `packaging/copr/ibus-lotuskey.spec` (cho RPM) và `packaging/debian/` (cho DEB).
- Đăng ký miễn phí tại https://build.opensuse.org -> tạo package `ibus-lotuskey`, thêm các repository Ubuntu (`xUbuntu_22.04`, `xUbuntu_24.04`), Debian (`Debian_12`), Fedora, và openSUSE Tumbleweed.
- Tải tarball nguồn `https://github.com/victorpham1995/lotuskey/archive/6d251957cdc0d51b7d97491bb7b1572e85a7e010/lotuskey-6d251957cdc0d51b7d97491bb7b1572e85a7e010.tar.gz` kèm `ibus-lotuskey.spec` và `debian.*` (hoặc tạo `debian.tar.xz` từ `packaging/debian/`) -> OBS tự biên dịch và xuất trang cài đặt trực tiếp trên `software.opensuse.org`.

---

## 5. Pacstall (Ubuntu / Debian community store)
- **File chuẩn bị sẵn:** `packaging/pacstall/ibus-lotuskey-deb.pacscript` và `packaging/pacstall/.SRCINFO`
- **Pull Request đã mở:** https://github.com/pacstall/pacstall-programs/pull/9726 (`pre-commit.ci - pr` đã PASS)
- Sau khi PR được merge, người dùng cài đặt bằng: `pacstall -I ibus-lotuskey-deb`.

---

## 6. AppImageHub (`appimage.github.io`)
- **File chuẩn bị sẵn:** `packaging/appimagehub/LotusKey`
- **Pull Request đã mở:** https://github.com/AppImage/appimage.github.io/pull/13263
- *Lưu ý:* CI của AppImageHub chạy thử trong container tối giản không cài sẵn `gir1.2-gtk-3.0` nên báo thiếu `Namespace Gtk` — bản AppImage của LotusKey dùng GTK3/IBus của hệ thống host.

---

## 7. Nixpkgs (`NixOS`)
- Repo đã có sẵn `flake.nix` chạy trực tiếp qua `nix run github:victorpham1995/lotuskey`.
- Để đưa vào kênh chính thức `NixOS/nixpkgs`, mở PR thêm `pkgs/by-name/ib/ibus-lotuskey/package.nix` tham chiếu `flake.nix`.
