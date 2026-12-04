## Lotus Key v2.4.0

### Điểm nổi bật phiên bản 2.4.0 / Release Highlights
- **Phiên bản Windows native C/C++ (`LotusKey.exe` + Hybrid TSF IME):** Bộ gõ tiếng Việt tốc độ cao trên Windows 10/11 dùng `WH_KEYBOARD_LL` + `SendInput`, cầu nối COM TSF 64-bit/32-bit (`lotuskey_tsf64.dll` & `lotuskey_tsf32.dll`) qua Shared Memory IPC cho trình duyệt và ứng dụng Microsoft Store, nhớ trạng thái Việt/Anh theo từng ứng dụng và hỗ trợ Khởi động cùng Windows / Task Scheduler.
- **Giao diện chuẩn Anti-Slop & Logo `Monogram L·K` + Khay Cờ Việt Nam:** Bề mặt trung tính sắc nét (hỗ trợ Tối/Sáng & Mica/Acrylic), bỏ thẻ bọc thừa, lưu tức thời (*Instant-Apply*), Menu nhanh 1 chạm (`Space`/`1`/`2`/`3`/`C`/`S`/`Esc`), Chuyển mã Clipboard kèm Hoàn tác, và bộ biểu tượng Cờ Việt Nam kèm tùy chọn khi tắt tiếng Anh (`Cờ Mỹ US`, `Cờ Anh UK`, `Chữ E trung tính`).
- **Đồng bộ Linux (IBus / Fcitx5 / UInput):** Chia sẻ cùng lõi quy tắc gõ (`core/lotus_engine_rules.c`) và bảng token màu/ngôn ngữ (`core/lotus_theme.c`) giữa Windows và Linux (`x86_64` / `aarch64`).

### Bản cài đặt / Downloads

#### Windows (Windows 10 / 11 x64)
| Gói | File | Ghi chú |
|---|---|---|
| Bộ cài đặt (Inno Setup) | `LotusKey-2.4.0-win64-setup.exe` | Cài đặt đầy đủ `LotusKey.exe` + `lotuskey_tsf64.dll` + `lotuskey_tsf32.dll`, tùy chọn khởi động cùng Windows |
| Bản di động (Portable) | `LotusKey-2.4.0-win64-portable.zip` | Giải nén và chạy trực tiếp `LotusKey.exe` (không cần cài đặt) |

#### Linux (`x86_64` / `aarch64`)
| Distro | File (`x86_64` / `aarch64`) | Cài đặt |
|---|---|---|
| Debian / Ubuntu ≥ 22.04 / Mint / Pop!_OS / Zorin | `ibus-lotuskey_2.4.0_amd64.deb` / `ibus-lotuskey_2.4.0_arm64.deb` | `sudo apt install ./ibus-lotuskey_2.4.0_*.deb` |
| Fedora / RHEL / Rocky / Alma / Nobara | `ibus-lotuskey-2.4.0-1.x86_64.fedora.rpm` | `sudo dnf install ./ibus-lotuskey-*.fedora.rpm` |
| openSUSE Tumbleweed / Leap | `ibus-lotuskey-2.4.0-1.x86_64.opensuse.rpm` | `sudo zypper install --allow-unsigned-rpm ./ibus-lotuskey-*.opensuse.rpm` |
| Arch / Manjaro / EndeavourOS / CachyOS | `ibus-lotuskey-2.4.0-1-x86_64.pkg.tar.zst` | `sudo pacman -U ./ibus-lotuskey-2.4.0-1-*.pkg.tar.zst` |
| Mọi distro (Gói tự giải nén độc lập, không cần FUSE) | `LotusKey-2.4.0-linux-x86_64.run` / `LotusKey-2.4.0-linux-aarch64.run` | `chmod +x LotusKey-*.run && ./LotusKey-*.run` |
| Mọi distro (AppImage di động) | `LotusKey-2.4.0-x86_64.AppImage` / `LotusKey-2.4.0-aarch64.AppImage` | `chmod +x LotusKey-*.AppImage && ./LotusKey-*.AppImage` |
| Mọi distro (Mã nguồn + binary dựng sẵn) | `lotuskey-2.4.0-linux-x86_64.tar.gz` / `lotuskey-2.4.0-linux-aarch64.tar.gz` | `tar xf lotuskey-*.tar.gz && cd lotuskey-*/ && ./install.sh` |
| NixOS / Nix Flakes | `flake.nix` (`x86_64-linux`, `aarch64-linux`) | `nix run github:victorpham1995/lotuskey` |

Kiểm tra toàn vẹn file: `sha256sum -c SHA256SUMS.txt`
