# Privacy Policy — Lotus Key

**Effective date:** December 7, 2026  
**Developer:** Victor Pham  
**Repository & Support:** https://github.com/victorpham1995/lotuskey

---

## English

### 1. Overview
**Lotus Key** is an open-source Vietnamese Input Method Editor (IME) for Windows and Linux. Protecting user privacy is a foundational design principle of Lotus Key.

### 2. Data Collection & Telemetry
- **No personal data collection:** Lotus Key does **not** collect, store, upload, share, or sell any personal information, usage telemetry, crash analytics, device identifiers, or advertising data.
- **No network access:** Lotus Key operates 100% offline. It does not make network requests to any external server.

### 3. How Keystrokes & Clipboard Data Are Processed
- **Keyboard input (Telex / VNI / Shorthand):** Lotus Key processes keystrokes **strictly in local volatile memory (RAM)** solely for the real-time composition of Vietnamese characters and user-defined shorthand expansions.
  - Typing buffers are cleared immediately on word boundaries and wiped using secure memory zeroing (`SecureZeroMemory` / `explicit_bzero`).
  - Typed text and keystroke history are **never** written to disk, diagnostic log files, or transmitted anywhere.
  - Password input fields (`ES_PASSWORD` / UIA password controls) and elevated system prompts are bypassed automatically.
- **Clipboard converter tool:** When you explicitly invoke the built-in text charset converter (for example `Ctrl + Shift + F6` on Windows), Lotus Key reads and converts the clipboard text locally on your device only at the moment you trigger the action. Clipboard content is never logged or transmitted.

### 4. Local Configuration Storage
User preferences (`lotuskey.conf`) and custom shorthand entries (`macros.conf`) are saved strictly on your local computer (`%APPDATA%\LotusKey` on Windows, `~/.config/lotuskey` on Linux). You may inspect, edit, or delete these files at any time, or remove them completely by uninstalling the application.

### 5. Children's Privacy
Lotus Key does not knowingly collect any personal information from anyone, including children under 13.

### 6. Contact & Changes
If you have any privacy questions or concerns, please open an issue at:  
https://github.com/victorpham1995/lotuskey/issues  
Or submit a private report via GitHub Security Advisories:  
https://github.com/victorpham1995/lotuskey/security/advisories

---

## Tiếng Việt

### 1. Tổng quan
**Lotus Key** là bộ gõ tiếng Việt mã nguồn mở dành cho Windows và Linux. Bảo vệ quyền riêng tư của người dùng là nguyên tắc cốt lõi của ứng dụng.

### 2. Thu thập dữ liệu
- **Không thu thập dữ liệu:** Lotus Key **không** thu thập, lưu trữ, gửi đi hay chia sẻ bất kỳ thông tin cá nhân, nhật ký sử dụng, quảng cáo hoặc dữ liệu phân tích nào.
- **Hoạt động hoàn toàn ngoại tuyến:** Ứng dụng chạy 100% trên máy của bạn và không kết nối Internet hay gửi dữ liệu ra máy chủ bên ngoài.

### 3. Xử lý thao tác bàn phím & bộ nhớ tạm
- **Xử lý phím gõ:** Mọi phím bạn gõ chỉ được xử lý tức thời trong bộ nhớ RAM để ghép dấu tiếng Việt và bung từ gõ tắt do bạn tự cài đặt. Dữ liệu từ đang gõ được xóa sạch ngay khi kết thúc từ và **không bao giờ** ghi ra tệp nhật ký hay gửi qua mạng. Các ô nhập mật khẩu được tự động bỏ qua.
- **Công cụ chuyển mã văn bản:** Chỉ đọc và chuyển đổi nội dung bộ nhớ tạm (Clipboard) ngay trên máy khi bạn chủ động bấm chuyển mã.

### 4. Dữ liệu cài đặt cục bộ
Thiết lập cá nhân (`lotuskey.conf`) và danh sách từ gõ tắt (`macros.conf`) được lưu hoàn toàn trên máy bạn (`%APPDATA%\LotusKey` trên Windows hoặc `~/.config/lotuskey` trên Linux). Bạn có thể xem, sửa hoặc xóa bất kỳ lúc nào.

### 5. Liên hệ
Mọi thắc mắc về quyền riêng tư vui lòng gửi tại:  
https://github.com/victorpham1995/lotuskey/issues
