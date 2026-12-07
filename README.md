<p align="left">
  <img src="icons/lotus-key.svg" width="44" height="44" alt="Lotus Key Monogram L·K" />
</p>

# Lotus Key

Bộ gõ tiếng Việt đa nền tảng **Windows (10/11)** và **Linux (Wayland & X11)** viết bằng **C/C++ thuần**, giao diện tối giản chuẩn Anti-Slop, hỗ trợ song ngữ Việt / Anh.

Cross-platform Vietnamese input method for **Windows (10/11)** and **Linux (Wayland & X11)** written in pure **C/C++**, featuring an Anti-Slop UI and bilingual Vietnamese / English support.

---

## Tính năng chính / Key Features

- **Windows Native (`LotusKey.exe` + Hybrid TSF COM Bridge)**:
  - Bắt phím toàn cục bằng `WH_KEYBOARD_LL` + xuất Unicode qua `SendInput` (`KEYEVENTF_UNICODE`), xử lý an toàn trên thanh địa chỉ trình duyệt.
  - Cầu nối **TSF COM siêu mỏng** (`lotuskey_tsf64.dll` & `lotuskey_tsf32.dll`) giao tiếp đồng bộ về `LotusKey.exe` qua Shared Memory IPC, tương thích trình duyệt web và ứng dụng Microsoft Store.
  - Nhớ trạng thái Việt/Anh theo từng ứng dụng, danh sách loại trừ & quy tắc riêng, khởi động cùng Windows (`HKCU\...\Run` hoặc Task Scheduler quyền quản trị không hiện UAC).
- **Linux Multi-Backend (Wayland & X11)**:
  - **IBus (`ibus-engine-lotuskey`)**: Engine C chạy trực tiếp trên GNOME, Ubuntu, Fedora, Cinnamon, MATE, Budgie.
  - **Fcitx5 (`fcitx5`)**: Đồng bộ cấu hình và bảng gõ tắt cho KDE Plasma, Hyprland, Sway, Cosmic, LXQt.
  - **UInput Daemon (`lotuskey-uinput`)**: Daemon cấp `/dev/uinput` cho Window Manager độc lập (i3wm, bspwm, dwm, Sway, Hyprland).
- **Lõi gõ C99 dùng chung (`core/lotus_engine_rules.c`)**:
  - Hỗ trợ **Telex**, **VNI** và **Telex + VNI** kết hợp.
  - Xuất văn bản theo **Unicode dựng sẵn**, **Unicode tổ hợp**, **TCVN3** và **VNI Windows**.
  - Bảng gõ tắt tự khớp hoa/thường (`vn` -> `Việt Nam`, `VN` -> `VIỆT NAM`), `w -> ư`, `[ ] -> ơ ư`, khôi phục từ bằng `Esc`/`Shift+Backspace`.
- **Giao diện đồng bộ Anti-Slop & Biểu tượng mới**:
  - Logo **Monogram `L·K`** và biểu tượng khay mặc định **Cờ Việt Nam** (tùy chọn khi tắt: **Cờ Mỹ US**, **Cờ Anh UK**, hoặc **Chữ E trung tính**, hỗ trợ 100%–200% DPI).
  - Cửa sổ **Cài đặt** nhỏ gọn (`460px`, lưu tức thời *Instant-Apply*), **Menu nhanh** (`310px`, phím tắt 1 chạm), **Menu khay 2 tầng** (`264px` trên Windows) tự thích ứng Dark/Light + màu nhấn hệ thống chuẩn WCAG AA.
  - Công cụ **Chuyển mã Clipboard** (`Ctrl + Shift + F6` trên Windows) chuyển hai chiều giữa các bảng mã kèm nút **Hoàn tác**.

---

## Cài đặt / Installation

### 1. Windows (Windows 10 / 11 x64)

- **Tải bản dựng sẵn:** Từ [GitHub Releases](https://github.com/victorpham1995/lotuskey/releases):
  - `LotusKey-<version>-win64-setup.exe` — Bộ cài đặt (Inno Setup) gồm `LotusKey.exe`, `lotuskey_tsf64.dll`, `lotuskey_tsf32.dll`.
  - `LotusKey-<version>-win64-portable.zip` — Giải nén và chạy trực tiếp `LotusKey.exe` (không cần cài đặt).
- **Build từ mã nguồn (MinGW-w64 + CMake):**
  ```powershell
  powershell -ExecutionPolicy Bypass -File packaging\windows\build_release.ps1
  ```
  File sạch (đã strip debug symbol) sẽ được xuất vào `dist\windows\` gồm `LotusKey.exe` và `lotuskey_tsf64.dll`.

### 2. Linux (x86_64 & aarch64)

- **Cài đặt tự động từ mã nguồn:**
  ```bash
  ./install.sh
  ```
- **Mở trình cài đặt đồ họa (Setup Wizard):**
  ```bash
  ./setup.sh
  ```
- **Cấp quyền `/dev/uinput` cho chế độ UInput Daemon (tùy chọn):**
  ```bash
  ./install.sh --setup-udev
  ```
- **Gói phát hành sẵn theo distro:** Tải `.deb`, `.rpm` (Fedora / openSUSE), `.pkg.tar.zst` (Arch), `.AppImage`, `.run`, `.tar.gz` tại [GitHub Releases](https://github.com/victorpham1995/lotuskey/releases), hoặc chạy qua Nix Flakes (`nix run github:victorpham1995/lotuskey`).

---

## Phím tắt / Shortcuts

- **Bật / tắt gõ tiếng Việt:** `Ctrl + Shift` hoặc `Alt + Z` (tùy chọn trong Cài đặt).
- **Mở Menu nhanh:** Phím `` ` `` (debounce 220ms; bấm đúp `` `` `` để gõ dấu backtick).
  - Trong Menu nhanh: `Space` (bật/tắt), `1` (Telex), `2` (VNI), `3` (Telex + VNI), `C` (Chuyển mã), `S` (Cài đặt), `Esc` (đóng).
- **Chuyển mã Clipboard (Windows):** `Ctrl + Shift + F6`.

---

## Kiểm thử / Testing

```powershell
# Windows (CMake + CTest: 5 bộ test)
cmake -S platform/windows -B build-win-test -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-win-test -j4
ctest --test-dir build-win-test --output-on-failure
```

Các bộ test lõi C99 dùng chung nằm trong `tests/` (`test_capi_parity.c`, `test_engine_rules.c`, `test_theme_wcag.c`) và được chạy tự động qua `.github/workflows/ci.yml` trên cả `ubuntu-latest` và `windows-latest`.

---

## Cấu trúc thư mục / Directory Layout

```text
ibus-LotusKey/
├── .github/workflows/       # CI đa nền tảng (ci.yml) & Release pipeline (release.yml)
├── bin/                     # Binary / launcher Linux (ibus-engine-lotuskey, lotuskey-uinput, ...)
├── config/                  # Quản lý cấu hình, i18n song ngữ (i18n.py), Adaptive theme (theme_manager.py)
├── core/                    # Lõi C99 dùng chung (lotus_engine_rules.*, lotus_theme.*, lotus_strings.h)
├── engine/                  # Metadata & XML IBus component (lotuskey.xml, metainfo)
├── icons/                   # Bộ SVG Monogram L·K và biểu tượng khay Cờ Việt Nam / US / UK / E
├── include/                 # Header C-ABI (lotuskey.h, lotus_charset.h)
├── lib/                     # Thư viện C-ABI (libLotusKeyCAPI*.so)
├── packaging/               # Đóng gói Linux (.deb, RPM, PKGBUILD, AppImage, .run) & Windows (.iss, build_release.ps1)
├── platform/windows/        # Mã nguồn C/C++ native Windows (Hook, TSF COM Bridge, Tray Flyout, Settings/QuickMenu UI)
├── src/                     # Mã nguồn C cho C-ABI core, IBus engine và UInput daemon
├── tests/                   # Unit test C99 (test_capi_parity, test_engine_rules, test_theme_wcag)
└── ui/                      # Giao diện GTK3 cho Linux (setup_panel.py, quick_menu.py, setup_wizard.py)
```

---

## Bảo mật & Ký số / Security & Code Signing

- Chính sách báo cáo lỗ hổng bảo mật & quy trình phát hành: [SECURITY.md](SECURITY.md).
- Free code signing provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/).

## Giấy phép / License

[MIT License](LICENSE) — Tác giả: Victor Pham.
