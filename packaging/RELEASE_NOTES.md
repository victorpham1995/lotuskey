## Lotus Key v2.5.1

### Có gì mới ở bản Lotus Key 2.5.1?
- **Chạy ổn định lâu dài trên Windows 10/11, không cần khởi động lại:**
  - Tự phát hiện và hồi phục bộ gõ sau khi mở khóa máy, bật hộp thoại UAC, chuyển desktop hoặc vừa bật lại màn hình (Modern Standby); an toàn với game/anti-cheat và cửa sổ quyền Admin.
  - Sửa lỗi kẹt tắt tiếng Việt khi bấm từ thanh địa chỉ trình duyệt quay lại trang web; chuyển việc lưu cấu hình xuống nền để gõ mượt hơn.
- **Tự phát hiện bộ gõ khác gây xung đột:**
  - Tự nhận diện nếu máy đang chạy hoặc tự khởi động **EVKey, UniKey, OpenKey, GoTiengViet, VietKey** và hỏi bạn trước khi tắt/gỡ tự khởi động (hỗ trợ nút **Không nhắc lại**).
- **Tổng hợp nâng cấp từ bản 2.5.0:** Gõ tắt tùy chọn **Tự động** hoặc gán **Phím tắt** bất kỳ (`Tab`, `Ctrl + Space`, `Alt + E`...), bỏ dấu Telex tự do chính xác hơn và đồng bộ giao diện Sáng / Tối sắc nét.

### Bản cài đặt / Downloads

#### Windows (Windows 10 / 11 x64 & ARM64)
| Gói | File | Ghi chú |
|---|---|---|
| Microsoft Store (x64 & ARM64, khuyên dùng) | [apps.microsoft.com/detail/9NX0XZC6FHPP](https://apps.microsoft.com/detail/9NX0XZC6FHPP) | Đã ký số bởi Microsoft & tự động cập nhật qua Store |
| Bộ cài đặt (Inno Setup) | `LotusKey-2.5.1-win64-setup.exe` | Cài đặt đầy đủ `LotusKey.exe` + `lotuskey_tsf64.dll` + `lotuskey_tsf32.dll`, tùy chọn khởi động cùng Windows |
| Bản di động x64 (Portable) | `LotusKey-2.5.1-win64-portable.zip` | Giải nén và chạy trực tiếp `LotusKey.exe` (không cần cài đặt) |
| Bản di động ARM64 (Portable) | `LotusKey-2.5.1-win-arm64-portable.zip` | Bản gốc ARM64 cho máy Windows Snapdragon / ARM64 — giải nén và chạy trực tiếp `LotusKey.exe` |

#### Linux (`x86_64` / `aarch64`)
| Distro | File (`x86_64` / `aarch64`) | Cài đặt |
|---|---|---|
| Ubuntu 22.04 / 24.04 / 26.04 / Mint / Pop!_OS (PPA chính thức) | [ppa:victorpham/lotuskey](https://launchpad.net/~victorpham/+archive/ubuntu/lotuskey) | `sudo add-apt-repository ppa:victorpham/lotuskey && sudo apt update && sudo apt install ibus-lotuskey` |
| Debian / Ubuntu ≥ 22.04 / Mint / Pop!_OS / Zorin | `ibus-lotuskey_2.5.1_amd64.deb` / `ibus-lotuskey_2.5.1_arm64.deb` | `sudo apt install ./ibus-lotuskey_2.5.1_*.deb` |
| Fedora / RHEL / Rocky / Alma / Nobara | `ibus-lotuskey-2.5.1-1.x86_64.fedora.rpm` | `sudo dnf install ./ibus-lotuskey-*.fedora.rpm` |
| openSUSE Tumbleweed / Leap | `ibus-lotuskey-2.5.1-1.x86_64.opensuse.rpm` | `sudo zypper install --allow-unsigned-rpm ./ibus-lotuskey-*.opensuse.rpm` |
| Arch / Manjaro / EndeavourOS / CachyOS | `ibus-lotuskey-2.5.1-1-x86_64.pkg.tar.zst` | `sudo pacman -U ./ibus-lotuskey-2.5.1-1-*.pkg.tar.zst` |
| Mọi distro (Gói tự giải nén độc lập, không cần FUSE) | `LotusKey-2.5.1-linux-x86_64.run` / `LotusKey-2.5.1-linux-aarch64.run` | `chmod +x LotusKey-*.run && ./LotusKey-*.run` |
| Mọi distro (AppImage di động) | `LotusKey-2.5.1-x86_64.AppImage` / `LotusKey-2.5.1-aarch64.AppImage` | `chmod +x LotusKey-*.AppImage && ./LotusKey-*.AppImage` |
| Mọi distro (Mã nguồn + binary dựng sẵn) | `lotuskey-2.5.1-linux-x86_64.tar.gz` / `lotuskey-2.5.1-linux-aarch64.tar.gz` | `tar xf lotuskey-*.tar.gz && cd lotuskey-*/ && ./install.sh` |
| NixOS / Nix Flakes | `flake.nix` (`x86_64-linux`, `aarch64-linux`) | `nix run github:victorpham1995/lotuskey` |

Kiểm tra toàn vẹn file: `sha256sum -c SHA256SUMS.txt`
