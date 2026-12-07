## Lotus Key v2.5.0

### Có gì mới ở bản LotusKey 2.5.0?
- **Gõ tắt linh hoạt hơn với phím kích hoạt tùy chọn:**
  - Bạn có thể chọn **Tự động** (gõ `Space` hoặc dấu câu là tự bung như trước) hoặc chuyển sang **Phím tắt** (ví dụ gõ `vn` rồi bấm `Tab` để đổi thành `Việt Nam`, tránh bị bung nhầm khi gõ `Space`).
  - Trong mục **Gõ tắt**, chỉ cần bấm trực tiếp vào ô **Phím kích hoạt** rồi nhấn bất kỳ phím đơn (`Tab`, `F2`, `Enter`...) hoặc tổ hợp phím nào bạn thích (`Ctrl + Space`, `Alt + E`...). Ứng dụng có sẵn các nút **Gợi ý nhanh**, tự chặn các phím dễ gây vướng lúc gõ và giữ nguyên phím bình thường nếu từ phía trước không phải từ gõ tắt.
- **Gõ tiếng Việt tự nhiên hơn, hạn chế sai dấu và mất chữ:**
  - Sửa lỗi mất chữ hoặc ghép dấu sai khi gõ tên riêng, từ tiếng Anh hay gõ lặp phím (ví dụ `anhana`, `banana`, `canada`, `beene`, `queene` không còn bị nuốt chữ).
  - Bỏ dấu Telex thoải mái hơn cho nhiều kiểu gõ nhanh như `dodo -> đô`, `thuowr -> thuở`, `thuwongw -> thương`, `cusuw -> cứu`, `nguyexne -> nguyễn`, `ddw -> đư`.
- **Giao diện gọn gàng và ổn định hơn trên Windows & Linux:**
  - Màn hình Cài đặt hiển thị sắc nét trên nhiều mức phóng to màn hình, hỗ trợ đầy đủ giao diện Sáng / Tối và đồng bộ trải nghiệm giữa Windows với Linux.

### Bản cài đặt / Downloads

#### Windows (Windows 10 / 11 x64)
| Gói | File | Ghi chú |
|---|---|---|
| Bộ cài đặt (Inno Setup) | `LotusKey-2.5.0-win64-setup.exe` | Cài đặt đầy đủ `LotusKey.exe` + `lotuskey_tsf64.dll` + `lotuskey_tsf32.dll`, tùy chọn khởi động cùng Windows |
| Bản di động (Portable) | `LotusKey-2.5.0-win64-portable.zip` | Giải nén và chạy trực tiếp `LotusKey.exe` (không cần cài đặt) |

#### Linux (`x86_64` / `aarch64`)
| Distro | File (`x86_64` / `aarch64`) | Cài đặt |
|---|---|---|
| Debian / Ubuntu ≥ 22.04 / Mint / Pop!_OS / Zorin | `ibus-lotuskey_2.5.0_amd64.deb` / `ibus-lotuskey_2.5.0_arm64.deb` | `sudo apt install ./ibus-lotuskey_2.5.0_*.deb` |
| Fedora / RHEL / Rocky / Alma / Nobara | `ibus-lotuskey-2.5.0-1.x86_64.fedora.rpm` | `sudo dnf install ./ibus-lotuskey-*.fedora.rpm` |
| openSUSE Tumbleweed / Leap | `ibus-lotuskey-2.5.0-1.x86_64.opensuse.rpm` | `sudo zypper install --allow-unsigned-rpm ./ibus-lotuskey-*.opensuse.rpm` |
| Arch / Manjaro / EndeavourOS / CachyOS | `ibus-lotuskey-2.5.0-1-x86_64.pkg.tar.zst` | `sudo pacman -U ./ibus-lotuskey-2.5.0-1-*.pkg.tar.zst` |
| Mọi distro (Gói tự giải nén độc lập, không cần FUSE) | `LotusKey-2.5.0-linux-x86_64.run` / `LotusKey-2.5.0-linux-aarch64.run` | `chmod +x LotusKey-*.run && ./LotusKey-*.run` |
| Mọi distro (AppImage di động) | `LotusKey-2.5.0-x86_64.AppImage` / `LotusKey-2.5.0-aarch64.AppImage` | `chmod +x LotusKey-*.AppImage && ./LotusKey-*.AppImage` |
| Mọi distro (Mã nguồn + binary dựng sẵn) | `lotuskey-2.5.0-linux-x86_64.tar.gz` / `lotuskey-2.5.0-linux-aarch64.tar.gz` | `tar xf lotuskey-*.tar.gz && cd lotuskey-*/ && ./install.sh` |
| NixOS / Nix Flakes | `flake.nix` (`x86_64-linux`, `aarch64-linux`) | `nix run github:victorpham1995/lotuskey` |

Kiểm tra toàn vẹn file: `sha256sum -c SHA256SUMS.txt`
