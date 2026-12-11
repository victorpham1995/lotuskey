# Bộ hồ sơ phát hành Lotus Key lên Microsoft Store

Bộ tài liệu này giúp bạn điền đầy đủ thông tin trên **Microsoft Partner Center** (`https://partner.microsoft.com/dashboard`) theo phương án **MSIX** (Microsoft tự ký số miễn phí — không cần mua chứng chỉ Code Signing).

- **Store ID:** `9NX0XZC6FHPP`
- **Microsoft Store URL:** `https://apps.microsoft.com/detail/9NX0XZC6FHPP` (`ms-windows-store://pdp/?productid=9NX0XZC6FHPP`)

---

## Phần 1: Quy trình 6 bước trên Microsoft Partner Center

1. **Đăng ký tài khoản miễn phí:** Truy cập https://storedeveloper.microsoft.com -> Chọn **Individual** (cá nhân, $0) -> Xác minh CCCD/Hộ chiếu + selfie.
2. **Giữ tên ứng dụng:** Trong Partner Center -> **Apps and games -> New product -> MSIX or PWA app** -> nhập tên **`Lotus Key`**.
3. **Lấy `Identity Name` & `Publisher`:**
   - Sau khi giữ tên, vào **Product management -> Product Identity**.
   - Ghi lại 2 giá trị:
     - **Package/Identity/Name** (ví dụ: `12345VictorPham.LotusKey`)
     - **Package/Identity/Publisher** (ví dụ: `CN=XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX`)
4. **Đẩy `PRIVACY.md` lên GitHub** để URL `https://github.com/victorpham1995/lotuskey/blob/main/PRIVACY.md` truy cập được công khai.
5. **Tạo file `.msix` để upload lên Store:**
   Chạy 2 lệnh sau trong PowerShell tại thư mục gốc repo:
   ```powershell
   powershell -ExecutionPolicy Bypass -File packaging\windows\msstore\generate_store_assets.ps1
   powershell -ExecutionPolicy Bypass -File packaging\windows\msstore\build_msix.ps1 `
     -IdentityName "<Package/Identity/Name từ Partner Center>" `
     -Publisher "<Package/Identity/Publisher từ Partner Center>"
   ```
   File xuất ra tại `dist\LotusKey-2.5.1-x64.msix` (Microsoft sẽ **tự ký số miễn phí** file này khi bạn upload).
6. **Điền thông tin bên dưới -> Chụp 3–4 ảnh màn hình -> Submit for certification.**

---

## Phần 2: Thông tin điền vào mục Properties, Pricing & Age Rating

- **Pricing:** `Free` (Miễn phí)
- **Markets:** `All markets`
- **Category:** `Productivity` *(hoặc `Utilities & tools`)*
- **Subcategory:** `Tools & utilities`
- **Privacy policy URL:** `https://github.com/victorpham1995/lotuskey/blob/main/PRIVACY.md`
- **Website:** `https://github.com/victorpham1995/lotuskey`
- **Support contact / URL:** `https://github.com/victorpham1995/lotuskey/issues`
- **Copyright:** `© 2026 Victor Pham`
- **System requirements (Hardware):**
  - Minimum / Recommended Architecture: `x64 & ARM64 (Windows 10 version 1809 / Windows 11 or later)`
- **Age ratings (IARC questionnaire):**
  - Chọn loại: **Utility / Productivity / Reference / All other app types**
  - Trả lời **No** cho toàn bộ câu hỏi nội dung nhạy cảm -> Nhận mức **Everyone / 3+**.
- **Product declarations:**
  - *Is this app a personal assistant, chatbot, ...?* -> No
  - *Does this app access keystrokes / full trust?* -> Khai báo đúng ứng dụng có capability `runFullTrust` dùng cho chức năng gõ tiếng Việt (giải thích ở **Notes for certification** bên dưới).

---

## Phần 3: Store Listing — Tiếng Việt (`Vietnamese`)

- **App Name:** `Lotus Key`
- **Short description (dưới 200 ký tự):**
  > Bộ gõ tiếng Việt nhẹ, nhanh và hiện đại cho Windows 10/11: hỗ trợ Telex, VNI, gõ tắt linh hoạt với phím kích hoạt tùy chọn và giao diện Sáng/Tối gọn gàng.
- **Description (Mô tả chi tiết):**
  ```text
  Lotus Key là bộ gõ tiếng Việt nhẹ, nhanh và dễ sử dụng dành cho Windows 10 và Windows 11.

  TÍNH NĂNG NỔI BẬT
  • Gõ tiếng Việt tự nhiên: Hỗ trợ đầy đủ Telex, VNI và Telex + VNI kết hợp; tự động giữ nguyên từ tiếng Anh và từ kỹ thuật; hạn chế sai dấu, mất chữ khi gõ nhanh.
  • Hỗ trợ nhiều bảng mã: Unicode dựng sẵn, Unicode tổ hợp, TCVN3 và VNI Windows, kèm công cụ chuyển mã nhanh cho văn bản trong bộ nhớ tạm.
  • Gõ tắt linh hoạt theo thói quen: Chọn tự động bung khi bấm Space/dấu câu hoặc chọn phím kích hoạt riêng (như Tab, Ctrl + Space, Alt + E...) bằng thao tác bấm trực tiếp để gán phím. Hỗ trợ tự động viết hoa theo từ gõ tắt và gõ tắt cả khi tắt tiếng Việt.
  • Thông minh theo từng ứng dụng: Tự nhớ trạng thái Việt / Anh riêng cho từng phần mềm, tự tắt tiếng Việt ở thanh địa chỉ trình duyệt và ô mật khẩu.
  • Giao diện gọn gàng, thích ứng Windows 11: Tự đổi chế độ Sáng / Tối theo hệ thống, hiển thị sắc nét trên màn hình độ phân giải cao, đi kèm biểu tượng Cờ Việt Nam trên khay hệ thống và Menu nhanh 1 chạm.
  • Riêng tư tuyệt đối: Xử lý 100% trên máy, không kết nối mạng, không thu thập dữ liệu.
  ```
- **What's new in this version (2.5.1):**
  ```text
  • Ổn định lâu dài trên Windows 10/11: tự hồi phục bộ gõ sau khi mở khóa máy, bật hộp thoại UAC hoặc tắt mở màn hình mà không cần khởi động lại.
  • Chống xung đột bộ gõ khác: tự nhận diện nếu máy đang bật hoặc tự khởi động EVKey, UniKey, OpenKey... và hỏi bạn có muốn dọn sạch trước hay không.
  • Khắc phục tình trạng trình duyệt bị kẹt tắt tiếng Việt sau khi bấm ra khỏi thanh địa chỉ.
  ```
- **Product features (mỗi dòng 1 ý):**
  1. `Hỗ trợ Telex, VNI và Telex + VNI kết hợp`
  2. `Gõ tắt tùy chọn phím đơn hoặc tổ hợp phím kích hoạt`
  3. `Tự giữ nguyên từ tiếng Anh và tự tắt ở ô mật khẩu`
  4. `Nhớ trạng thái Việt / Anh riêng cho từng ứng dụng`
  5. `Chuyển mã văn bản 2 chiều qua bảng tạm (Unicode, TCVN3, VNI)`
  6. `Xử lý 100% cục bộ, không thu thập dữ liệu`
- **Search terms (tối đa 7 từ khóa):**
  - `bộ gõ tiếng Việt`
  - `gõ tiếng Việt`
  - `Telex`
  - `VNI`
  - `gõ tắt`
  - `Lotus Key`
  - `bàn phím tiếng Việt`

---

## Phần 4: Store Listing — Tiếng Anh (`English`)

- **App Name:** `Lotus Key`
- **Short description:**
  > Fast, lightweight Vietnamese Input Method (Telex, VNI) for Windows 10/11 with smart English preservation, customizable shorthand trigger keys, and clean Light/Dark UI.
- **Description:**
  ```text
  Lotus Key is a fast, lightweight Vietnamese Input Method Editor (IME) for Windows 10 and Windows 11.

  KEY FEATURES
  • Natural Vietnamese Typing: Supports Telex, VNI, and hybrid Telex + VNI typing, with smart automatic preservation of English words, identifiers, and non-adjacent repeat keys.
  • Multiple Charsets & Converter: Outputs standard Unicode, Decomposed Unicode, TCVN3, and VNI Windows, plus a built-in bidirectional clipboard charset converter with one-click undo.
  • Customizable Text Shorthand: Expand shortcuts automatically on Space/punctuation, or bind any safe single key or modifier shortcut (such as Tab, Ctrl + Space, or Alt + E) using the click-to-record trigger box.
  • Per-App Intelligence: Remembers Vietnamese/English state per application and automatically switches to English in browser address bars and password fields.
  • Modern Native UI: Adaptive Light and Dark themes, crisp high-DPI rendering, Vietnam Flag tray indicator, and a one-keystroke Quick Menu.
  • 100% Private & Offline: All keystroke processing happens strictly in local RAM with zero telemetry or network connections.
  ```
- **What's new in this version (2.5.1):**
  ```text
  • Improved Windows 10/11 long-session stability: automatically recovers keyboard input handling after lock screen, UAC prompts, or Modern Standby wake without needing a manual restart.
  • Competing IME conflict assistant: detects other running or autostart Vietnamese IMEs (EVKey, UniKey, OpenKey, etc.) and asks before stopping or removing them.
  • Fixed a browser cache issue that could keep Vietnamese typing disabled after leaving the address bar.
  ```
- **Product features:**
  1. `Telex, VNI, and Hybrid Telex + VNI Vietnamese input`
  2. `Click-to-record custom trigger hotkey for shorthand expansion`
  3. `Automatic English word preservation and password-field bypass`
  4. `Per-application Vietnamese / English memory`
  5. `Bidirectional clipboard charset converter with undo`
  6. `100% offline local processing with zero telemetry`
- **Search terms:**
  - `Vietnamese keyboard`
  - `Vietnamese IME`
  - `Telex`
  - `VNI`
  - `Lotus Key`
  - `text expander`
  - `Vietnamese input`

---

## Phần 5: Notes for Certification (Bắt buộc — copy nguyên văn tiếng Anh vào mục Submission options -> Notes for certification)

```text
Lotus Key is a Vietnamese Input Method Editor (IME) utility for Windows 10/11.

1. Why runFullTrust and keyboard input processing are required:
   - To compose Vietnamese diacritics (Telex / VNI) across desktop applications in real time, LotusKey.exe uses the Win32 low-level keyboard hook (WH_KEYBOARD_LL) and SendInput(KEYEVENTF_UNICODE).
   - No keystrokes are ever logged to disk, stored permanently, or transmitted over any network (the application is 100% offline with zero telemetry, as detailed in our Privacy Policy: https://github.com/victorpham1995/lotuskey/blob/main/PRIVACY.md).
   - Password inputs (ES_PASSWORD and UIA password fields) are automatically bypassed.

2. Quick verification steps for reviewers:
   - Launch Lotus Key (minimizes to the system tray with a Vietnam/US flag icon; click tray icon or press ` [backtick] to open the Quick Menu, or open Settings from tray).
   - Open Notepad or any text box:
     a) Ensure Vietnamese mode is active (VN flag / Toggle key: Ctrl+Shift or Alt+Z).
     b) Type "tieengs vieetj " -> composes "tiếng việt ".
     c) Type "hello world " -> stays "hello world " (smart English preservation).
     d) In Settings > Gõ tắt (Shortcuts), switch trigger mode to Hotkey ("Phím tắt"), leave or record "Tab", then type "vn" followed by Tab in Notepad -> expands cleanly to "Việt Nam".
```

---

## Phần 6: Danh sách ảnh đã chuẩn bị để upload lên Partner Center

1. **App Logo (Store Listing):** Upload sẵn file tại `packaging\windows\msstore\Assets\StoreListingLogo_300x300.png` (`300×300 px`).
2. **Screenshots Desktop (`1920×1080 px` PNG trong `packaging\windows\msstore\Screenshots\`):**
   - `01_lotuskey_dark_light.png` — Cửa sổ **Cài đặt Lotus Key — Tab Quy tắc** so sánh giao diện **Tối (Dark)** và **Sáng (Light)**.
   - `02_lotuskey_macro_hotkey.png` — Cửa sổ **Cài đặt — Tab Gõ tắt** minh họa **Cách kích hoạt: Phím tắt** (`Tab` và `Ctrl + Space`) cùng bảng **Gõ tắt** & **Gợi ý nhanh**.
   - `03_lotuskey_quick_menu_tray.png` — **Menu nhanh** (Tối & Sáng) kèm **Khay hệ thống** hiển thị biểu tượng **Cờ Việt Nam**.
   - `04_lotuskey_converter_apps.png` — Công cụ **Chuyển mã văn bản** (TELEX / VNI / Unicode / TCVN3 / VNI Windows) và Tab **Ứng dụng**.
