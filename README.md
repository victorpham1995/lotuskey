<p align="left">
  <img src="icons/lotus-key.svg" width="44" height="44" alt="Lotus Key" />
</p>

# Lotus Key

Bộ gõ tiếng Việt nhẹ, nhanh và dễ dùng cho **Windows 10/11** (`x64` & `ARM64`) và **Linux**, giao diện gọn gàng, hỗ trợ song ngữ Việt / Anh.

[![Latest Release](https://img.shields.io/github/v/release/victorpham1995/lotuskey?label=Release&color=0f766e)](https://github.com/victorpham1995/lotuskey/releases/latest)
[![CI](https://github.com/victorpham1995/lotuskey/actions/workflows/ci.yml/badge.svg)](https://github.com/victorpham1995/lotuskey/actions/workflows/ci.yml)
[![Ubuntu PPA](https://img.shields.io/badge/Ubuntu%20PPA-ppa%3Avictorpham%2Flotuskey-E95420?logo=ubuntu&logoColor=white)](https://launchpad.net/~victorpham/+archive/ubuntu/lotuskey)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

[![Tải trên Microsoft Store](https://get.microsoft.com/images/en-us%20dark.svg)](https://apps.microsoft.com/detail/9NX0XZC6FHPP)

---

## Có gì mới ở bản 2.5.1

- **Chạy ổn định dài lâu trên Windows, không cần tự restart:**
  - Tự phát hiện và hồi phục bộ gõ sau khi mở khóa màn hình, bật hộp thoại UAC, chuyển desktop hoặc máy vừa tắt/mở màn hình (Modern Standby); không đụng các công cụ chống gian lận game hay cửa sổ Admin.
  - Sửa lỗi thỉnh thoảng bị kẹt tắt tiếng Việt khi bấm từ thanh địa chỉ trình duyệt quay lại khung gõ trang web; đẩy việc lưu cấu hình xuống nền để gõ mượt hơn.
- **Tự phát hiện bộ gõ khác gây xung đột:**
  - Nếu máy đang chạy hoặc tự khởi động **EVKey, UniKey, OpenKey, GoTiengViet, VietKey**, Lotus Key sẽ hỏi bạn trước khi tắt và gỡ tự khởi động thay vì tự ý xóa.
- **Kế thừa từ bản 2.5.0:** Gõ tắt chọn **Tự động** hoặc bấm trực tiếp để gán **Phím tắt** bất kỳ (`Tab`, `Ctrl + Space`, `Alt + E`...), bỏ dấu Telex tự nhiên hơn và giao diện Sáng / Tối sắc nét hơn.

---

## Điểm nổi bật

- **Gõ tiếng Việt thoải mái:** Hỗ trợ Telex, VNI và Telex + VNI kết hợp; tự động giữ nguyên từ tiếng Anh và hỗ trợ đầy đủ các bảng mã phổ biến (Unicode dựng sẵn, Unicode tổ hợp, TCVN3, VNI Windows).
- **Gõ tắt theo thói quen:** Bung tự động hoặc theo phím kích hoạt tự chọn; tự động viết hoa theo từ bạn gõ (`vn` -> `Việt Nam`, `VN` -> `VIỆT NAM`); hỗ trợ gõ tắt ngay cả khi đang tắt tiếng Việt.
- **Thông minh theo từng ứng dụng:** Tự nhớ trạng thái Việt / Anh riêng cho từng phần mềm, tự tắt tiếng Việt ở thanh địa chỉ trình duyệt và ô nhập mật khẩu để tránh gõ sai.
- **Gọn gàng và tiện lợi:** Tự động chuyển giao diện Sáng / Tối theo máy, biểu tượng Cờ Việt Nam trên khay hệ thống, Menu nhanh 1 chạm, công cụ Chuyển mã văn bản kèm nút Hoàn tác và tự khởi động cùng máy.

---

## Cài đặt

### Windows (Windows 10 / 11)
- **Microsoft Store (Khuyên dùng — `x64` & `ARM64`, đã ký số và tự cập nhật):** [Tải Lotus Key trên Microsoft Store](https://apps.microsoft.com/detail/9NX0XZC6FHPP)
- Hoặc tải bộ cài / bản di động tại [GitHub Releases](https://github.com/victorpham1995/lotuskey/releases/latest):
  - **`LotusKey-2.5.1-win64-setup.exe`** — Bộ cài đặt đầy đủ cho Windows x64 (có tùy chọn khởi động cùng Windows).
  - **`LotusKey-2.5.1-win64-portable.zip`** — Bản di động Windows x64, giải nén và mở `LotusKey.exe`.
  - **`LotusKey-2.5.1-win-arm64-portable.zip`** — Bản gốc ARM64 cho Windows Snapdragon / ARM64.

### Linux
- **Ubuntu / Linux Mint / Pop!_OS (PPA chính thức — `22.04`, `24.04`, `26.04`, `amd64` & `arm64`):**
  ```bash
  sudo add-apt-repository ppa:victorpham/lotuskey
  sudo apt update
  sudo apt install ibus-lotuskey
  ```
  *(Xem trang gói tại [Launchpad PPA](https://launchpad.net/~victorpham/+archive/ubuntu/lotuskey).)*
- Hoặc tải sẵn gói cài đặt cho Debian/Ubuntu (`.deb`), Fedora/openSUSE (`.rpm`), Arch (`.pkg.tar.zst`), `.AppImage` hoặc `.run` tại [GitHub Releases](https://github.com/victorpham1995/lotuskey/releases/latest).
- Hoặc cài trực tiếp từ mã nguồn:
  ```bash
  ./install.sh
  ```

---

## Phím tắt thường dùng

- **Bật / tắt gõ tiếng Việt:** `Ctrl + Shift` hoặc `Alt + Z` (đổi được trong Cài đặt).
- **Mở Menu nhanh:** Bấm `` ` `` (bấm đúp `` `` `` nếu muốn gõ ký tự `` ` ``).
- **Kích hoạt gõ tắt (khi bật chế độ Phím tắt):** Phím hoặc tổ hợp bạn đã chọn (mặc định `Tab`, ví dụ `Ctrl + Space`, `Alt + E`).
- **Khôi phục về từ tiếng Anh gốc:** `Esc` hoặc `Shift + Backspace`.
- **Chuyển mã văn bản trong bộ nhớ tạm (Windows):** `Ctrl + Shift + F6`.

---

<details>
<summary>Dành cho nhà phát triển (Build &amp; Kiểm thử)</summary>

```powershell
# Windows x64: build Release + chạy 5 bộ CTest + đóng gói ZIP
powershell -ExecutionPolicy Bypass -File packaging\windows\build_release.ps1 -RunTests -Zip

# Windows ARM64: cross-compile bản ARM64 + đóng gói ZIP
powershell -ExecutionPolicy Bypass -File packaging\windows\build_release.ps1 -Arch arm64 -Zip

# Đóng gói Microsoft Store MSIX (x64 hoặc arm64)
powershell -ExecutionPolicy Bypass -File packaging\windows\msstore\build_msix.ps1 -Arch x64
powershell -ExecutionPolicy Bypass -File packaging\windows\msstore\build_msix.ps1 -Arch arm64
```

```bash
# Linux: cài đặt và chạy kiểm thử cấu hình
./install.sh
python3 -m unittest tests/test_python_config.py
```

- Lõi C99 dùng chung nằm trong `core/`, mã nguồn Windows trong `platform/windows/`, mã nguồn Linux trong `src/`, `config/`, `ui/`, và test trong `tests/`.

</details>

---

## Bảo mật, Quyền riêng tư & Giấy phép

- Chính sách quyền riêng tư: [PRIVACY.md](PRIVACY.md).
- Chính sách báo cáo lỗi bảo mật: [SECURITY.md](SECURITY.md).
- Giấy phép mã nguồn mở [MIT License](LICENSE) — Victor Pham.
