/*
 * LotusKey - Shared Bilingual UTF-8 String Table (C99 / C++17 Header-Only)
 *
 * Mirrors config/i18n.py terminology identically:
 *   - Concise Vietnamese & English UI copy
 *   - Zero technical jargon or emojis in user-facing labels
 *   - Optional Win32 UTF-8 -> UTF-16 wide-char helpers under #ifdef _WIN32
 */
#ifndef LOTUS_STRINGS_H
#define LOTUS_STRINGS_H

#include <stddef.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum LotusLang {
    LOTUS_LANG_VI = 0,
    LOTUS_LANG_EN = 1
} LotusLang;

typedef enum LotusStringId {
    /* Common & Window Titles */
    LOTUS_STR_APP_NAME = 0,
    LOTUS_STR_SETTINGS_TITLE,
    LOTUS_STR_QUICK_MENU_TITLE,
    LOTUS_STR_WIZARD_TITLE,
    LOTUS_STR_UI_LANG_LABEL,
    LOTUS_STR_LANG_VI,
    LOTUS_STR_LANG_EN,
    LOTUS_STR_BTN_SAVE,
    LOTUS_STR_BTN_CLOSE,
    LOTUS_STR_BTN_CANCEL,
    LOTUS_STR_BTN_RESET,
    LOTUS_STR_BTN_CONVERTER,
    LOTUS_STR_BTN_BACK,
    LOTUS_STR_BTN_NEXT,
    LOTUS_STR_BTN_INSTALL,
    LOTUS_STR_BTN_INSTALLING,
    LOTUS_STR_BTN_FINISH,
    LOTUS_STR_VN_STATUS_ON,
    LOTUS_STR_VN_STATUS_OFF,

    /* Tabs */
    LOTUS_STR_TAB_RULES,
    LOTUS_STR_TAB_SHORTCUTS,
    LOTUS_STR_TAB_APPS,
    LOTUS_STR_TAB_SYSTEM,

    /* Core Input & Charset */
    LOTUS_STR_FRAME_MAIN,
    LOTUS_STR_LBL_INPUT_METHOD,
    LOTUS_STR_IM_TELEX,
    LOTUS_STR_IM_VNI,
    LOTUS_STR_IM_TELEX_VNI,
    LOTUS_STR_LBL_CHARSET,
    LOTUS_STR_CS_UNICODE,
    LOTUS_STR_CS_COMBINING,
    LOTUS_STR_CS_TCVN3,
    LOTUS_STR_CS_VNI_WIN,
    LOTUS_STR_CS_ASCII,
    LOTUS_STR_LBL_TOGGLE_KEY,
    LOTUS_STR_TG_BOTH,
    LOTUS_STR_TG_CTRL_SHIFT,
    LOTUS_STR_TG_ALT_Z,
    LOTUS_STR_TG_SHIFT_SPACE,
    LOTUS_STR_TG_NONE,
    LOTUS_STR_LBL_ICON_STYLE,
    LOTUS_STR_IC_FLAG_US,
    LOTUS_STR_IC_FLAG_UK,
    LOTUS_STR_IC_BADGE,
    LOTUS_STR_IC_LOTUS,
    LOTUS_STR_IC_SYMBOLIC,

    /* Typing Rules & Options */
    LOTUS_STR_LBL_RESTORE_KEY,
    LOTUS_STR_RK_ESC,
    LOTUS_STR_RK_SHIFT_BS,
    LOTUS_STR_RK_NONE,
    LOTUS_STR_FRAME_OPTIONS,
    LOTUS_STR_OPT_BILINGUAL,
    LOTUS_STR_OPT_MODERN,
    LOTUS_STR_OPT_FREE_TONE,
    LOTUS_STR_OPT_QUICK_TELEX,
    LOTUS_STR_OPT_W2U,
    LOTUS_STR_OPT_BRACKET,
    LOTUS_STR_OPT_UNDERLINE,
    LOTUS_STR_OPT_GRAVE_MENU,

    /* Shortcuts (Gõ tắt) & Inline Validation */
    LOTUS_STR_OPT_MACRO_ENABLE,
    LOTUS_STR_LBL_MACRO_TRIGGER_MODE,
    LOTUS_STR_MACRO_MODE_AUTO,
    LOTUS_STR_MACRO_MODE_HOTKEY,
    LOTUS_STR_LBL_MACRO_TRIGGER_KEY,
    LOTUS_STR_MACRO_KEY_CHANGE,
    LOTUS_STR_MACRO_KEY_RECORDING,
    LOTUS_STR_BTN_MACRO_KEY_RESET,
    LOTUS_STR_LBL_MACRO_KEY_PRESETS,
    LOTUS_STR_HINT_MACRO_AUTO,
    LOTUS_STR_HINT_MACRO_HOTKEY,
    LOTUS_STR_ERR_HOTKEY_PLAIN_ALNUM,
    LOTUS_STR_ERR_HOTKEY_EDIT_NAV,
    LOTUS_STR_ERR_HOTKEY_OS_RESERVED,
    LOTUS_STR_ERR_HOTKEY_INVALID,
    LOTUS_STR_WARN_HOTKEY_OVERLAP,
    LOTUS_STR_OPT_MACRO_CAP,
    LOTUS_STR_OPT_MACRO_OFF,
    LOTUS_STR_BTN_MACRO_ADD,
    LOTUS_STR_BTN_MACRO_DEL,
    LOTUS_STR_BTN_MACRO_IMPORT,
    LOTUS_STR_BTN_MACRO_EXPORT,
    LOTUS_STR_COL_MACRO_KEY,
    LOTUS_STR_COL_MACRO_VAL,
    LOTUS_STR_PH_MACRO_SEARCH,
    LOTUS_STR_PH_MACRO_KEY,
    LOTUS_STR_PH_MACRO_VAL,
    LOTUS_STR_ERR_MACRO_EMPTY,
    LOTUS_STR_ERR_MACRO_INVALID,

    /* Apps */
    LOTUS_STR_FRAME_APP_SMART,
    LOTUS_STR_OPT_PER_APP,
    LOTUS_STR_OPT_DISABLE_URL,
    LOTUS_STR_FRAME_APP_EXCLUDE,
    LOTUS_STR_PH_APP_EXCLUDE,
    LOTUS_STR_BTN_APP_ADD,
    LOTUS_STR_BTN_APP_DEL,
    LOTUS_STR_OPT_AUTO_EXCLUDE,

    /* System, Windows & Adaptive Appearance */
    LOTUS_STR_FRAME_SYSTEM,
    LOTUS_STR_FRAME_APPEARANCE,
    LOTUS_STR_LBL_THEME,
    LOTUS_STR_THEME_AUTO,
    LOTUS_STR_THEME_DARK,
    LOTUS_STR_THEME_LIGHT,
    LOTUS_STR_LBL_ACCENT_SOURCE,
    LOTUS_STR_ACCENT_SYSTEM,
    LOTUS_STR_ACCENT_LOTUS,
    LOTUS_STR_ACCENT_CUSTOM,
    LOTUS_STR_LBL_ACCENT_CUSTOM,
    LOTUS_STR_LBL_SURFACE_STYLE,
    LOTUS_STR_SURFACE_ADAPTIVE,
    LOTUS_STR_SURFACE_SOLID,
    LOTUS_STR_OPT_TINT_TRAY,
    LOTUS_STR_OPT_AUTOSTART,
    LOTUS_STR_OPT_AUTOSTART_WIN,
    LOTUS_STR_OPT_RUN_AS_ADMIN,
    LOTUS_STR_OPT_SOUND_ENABLED,
    LOTUS_STR_OPT_USE_IME,
    LOTUS_STR_OPT_IME_BROWSER,
    LOTUS_STR_OPT_IME_UWP,
    LOTUS_STR_LBL_SPECIAL_CASES,

    /* Tray Menu & Converter */
    LOTUS_STR_QM_ENABLE_VN,
    LOTUS_STR_QM_OPEN_SETUP,
    LOTUS_STR_QM_OPEN_CONV,
    LOTUS_STR_MENU_RESTART,
    LOTUS_STR_MENU_QUIT,
    LOTUS_STR_CONV_TITLE,
    LOTUS_STR_CONV_SRC,
    LOTUS_STR_CONV_DST,
    LOTUS_STR_CONV_SWAP,
    LOTUS_STR_CONV_CLIPBOARD,
    LOTUS_STR_CONV_TEXT,
    LOTUS_STR_CONV_COPY,
    LOTUS_STR_CONV_STATUS_READY,
    LOTUS_STR_CONV_STATUS_EMPTY,
    LOTUS_STR_CONV_STATUS_WRITE_ERR,
    LOTUS_STR_CONV_CASE,
    LOTUS_STR_CASE_NONE,
    LOTUS_STR_CASE_UPPER,
    LOTUS_STR_CASE_LOWER,
    LOTUS_STR_CASE_TITLE,
    LOTUS_STR_CASE_CAP_FIRST,

    /* Anti-Slop Icon & Off-Pair Labels */
    LOTUS_STR_IC_VN_FLAG,
    LOTUS_STR_IC_MONOGRAM,
    LOTUS_STR_LBL_OFF_PAIR,
    LOTUS_STR_IC_OFF_US,
    LOTUS_STR_IC_OFF_UK,
    LOTUS_STR_IC_OFF_E,

    LOTUS_STR_COUNT
} LotusStringId;

static inline LotusLang lotus_lang_from_str(const char *lang_str) {
    if (lang_str &&
        (lang_str[0] == 'e' || lang_str[0] == 'E') &&
        (lang_str[1] == 'n' || lang_str[1] == 'N')) {
        return LOTUS_LANG_EN;
    }
    return LOTUS_LANG_VI;
}

static inline const char *lotus_str(LotusLang lang, LotusStringId id) {
    static const char * const kStrings[2][LOTUS_STR_COUNT] = {
        /* LOTUS_LANG_VI */
        {
            "Lotus Key",                                            /* APP_NAME */
            "Cài đặt Lotus Key",                                    /* SETTINGS_TITLE */
            "Bảng chọn nhanh Lotus Key",                            /* QUICK_MENU_TITLE */
            "Trình cài đặt Lotus Key",                              /* WIZARD_TITLE */
            "Ngôn ngữ:",                                            /* UI_LANG_LABEL */
            "Tiếng Việt",                                           /* LANG_VI */
            "English",                                              /* LANG_EN */
            "Lưu",                                                  /* BTN_SAVE */
            "Đóng",                                                 /* BTN_CLOSE */
            "Hủy",                                                  /* BTN_CANCEL */
            "Mặc định",                                             /* BTN_RESET */
            "Chuyển mã",                                            /* BTN_CONVERTER */
            "Quay lại",                                             /* BTN_BACK */
            "Tiếp tục",                                             /* BTN_NEXT */
            "Cài đặt",                                              /* BTN_INSTALL */
            "Đang cài...",                                          /* BTN_INSTALLING */
            "Hoàn tất",                                             /* BTN_FINISH */
            "Tiếng Việt (Đang bật)",                                /* VN_STATUS_ON */
            "Tiếng Anh (Tắt gõ Việt)",                              /* VN_STATUS_OFF */

            "Quy tắc",                                              /* TAB_RULES */
            "Gõ tắt",                                               /* TAB_SHORTCUTS */
            "Ứng dụng",                                             /* TAB_APPS */
            "Hệ thống",                                             /* TAB_SYSTEM */

            "Cài đặt cơ bản",                                       /* FRAME_MAIN */
            "Kiểu gõ:",                                             /* LBL_INPUT_METHOD */
            "Telex",                                                /* IM_TELEX */
            "VNI",                                                  /* IM_VNI */
            "Telex + VNI",                                          /* IM_TELEX_VNI */
            "Bảng mã:",                                             /* LBL_CHARSET */
            "Unicode dựng sẵn",                                     /* CS_UNICODE */
            "Unicode tổ hợp",                                       /* CS_COMBINING */
            "TCVN3",                                                /* CS_TCVN3 */
            "VNI Windows",                                          /* CS_VNI_WIN */
            "Không dấu",                                            /* CS_ASCII */
            "Phím chuyển:",                                         /* LBL_TOGGLE_KEY */
            "Ctrl + Shift và Alt + Z",                              /* TG_BOTH */
            "Ctrl + Shift",                                         /* TG_CTRL_SHIFT */
            "Alt + Z",                                              /* TG_ALT_Z */
            "Shift + Space",                                        /* TG_SHIFT_SPACE */
            "Tắt",                                                  /* TG_NONE */
            "Biểu tượng khay:",                                     /* LBL_ICON_STYLE */
            "Cờ VN / US (Mặc định)",                                /* IC_FLAG_US */
            "Cờ VN / UK",                                           /* IC_FLAG_UK */
            "Chữ V / E",                                            /* IC_BADGE */
            "Hoa sen",                                              /* IC_LOTUS */
            "Đơn sắc",                                              /* IC_SYMBOLIC */

            "Phím hoàn tác:",                                       /* LBL_RESTORE_KEY */
            "Phím Esc (Trả về tiếng Anh)",                          /* RK_ESC */
            "Shift + Backspace",                                    /* RK_SHIFT_BS */
            "Tắt",                                                  /* RK_NONE */
            "Quy tắc chính tả",                                     /* FRAME_OPTIONS */
            "Tự giữ nguyên từ tiếng Anh",                           /* OPT_BILINGUAL */
            "Đặt dấu kiểu mới (oà, uý)",                            /* OPT_MODERN */
            "Bỏ dấu tự do",                                         /* OPT_FREE_TONE */
            "Gõ tắt phụ âm (cc=ch, gg=gi, nn=ng)",                  /* OPT_QUICK_TELEX */
            "Đổi W thành Ư ở đầu từ",                               /* OPT_W2U */
            "Gõ [ thành ơ, ] thành ư",                              /* OPT_BRACKET */
            "Gạch chân từ đang gõ",                                 /* OPT_UNDERLINE */
            "Nhấn ` mở menu nhanh (gõ `` để nhập `)",               /* OPT_GRAVE_MENU */

            "Bật gõ tắt",                                           /* OPT_MACRO_ENABLE */
            "Cách kích hoạt:",                                      /* LBL_MACRO_TRIGGER_MODE */
            "Tự động",                                              /* MACRO_MODE_AUTO */
            "Phím tắt",                                             /* MACRO_MODE_HOTKEY */
            "Phím kích hoạt:",                                      /* LBL_MACRO_TRIGGER_KEY */
            "Bấm để đổi",                                           /* MACRO_KEY_CHANGE */
            "Nhấn phím hoặc tổ hợp... (Esc hủy)",                   /* MACRO_KEY_RECORDING */
            "Đặt lại",                                              /* BTN_MACRO_KEY_RESET */
            "Gợi ý nhanh:",                                         /* LBL_MACRO_KEY_PRESETS */
            "Tự bung khi gõ Space, Enter, Tab hoặc dấu câu.",       /* HINT_MACRO_AUTO */
            "Chỉ bung khi khớp từ; không khớp sẽ giữ nguyên phím.", /* HINT_MACRO_HOTKEY */
            "Không dùng phím chữ/số đơn lẻ; hãy kết hợp thêm Ctrl hoặc Alt.", /* ERR_HOTKEY_PLAIN_ALNUM */
            "Không dùng phím soạn thảo/điều hướng làm phím kích hoạt.", /* ERR_HOTKEY_EDIT_NAV */
            "Không dùng phím tắt hệ điều hành (Win, Alt + Tab, Alt + F4).", /* ERR_HOTKEY_OS_RESERVED */
            "Phím này không hợp lệ; hãy chọn phím khác hoặc thêm Ctrl/Alt.", /* ERR_HOTKEY_INVALID */
            "Lưu ý: Tổ hợp này có thể trùng phím tắt hệ thống hoặc đổi Việt/Anh.", /* WARN_HOTKEY_OVERLAP */
            "Tự động viết hoa theo từ gõ tắt",                      /* OPT_MACRO_CAP */
            "Gõ tắt cả khi tắt tiếng Việt",                         /* OPT_MACRO_OFF */
            "Thêm / Sửa",                                           /* BTN_MACRO_ADD */
            "Xóa",                                                  /* BTN_MACRO_DEL */
            "Nhập tệp...",                                          /* BTN_MACRO_IMPORT */
            "Xuất tệp...",                                          /* BTN_MACRO_EXPORT */
            "Viết tắt",                                             /* COL_MACRO_KEY */
            "Thay thế bằng",                                        /* COL_MACRO_VAL */
            "Tìm từ viết tắt hoặc nội dung...",                     /* PH_MACRO_SEARCH */
            "Viết tắt (vd: vn)",                                    /* PH_MACRO_KEY */
            "Nội dung thay thế (vd: Việt Nam)",                     /* PH_MACRO_VAL */
            "Nhập đủ từ viết tắt và nội dung thay thế.",            /* ERR_MACRO_EMPTY */
            "Từ viết tắt không được chứa khoảng trắng hoặc dấu '='.", /* ERR_MACRO_INVALID */

            "Chuyển ngôn ngữ thông minh",                           /* FRAME_APP_SMART */
            "Nhớ trạng thái gõ riêng cho từng ứng dụng",            /* OPT_PER_APP */
            "Tự tắt tiếng Việt ở thanh địa chỉ và ô mật khẩu",      /* OPT_DISABLE_URL */
            "Ứng dụng loại trừ (Tự chuyển tiếng Anh)",              /* FRAME_APP_EXCLUDE */
            "Tên ứng dụng (vd: code, steam)",                       /* PH_APP_EXCLUDE */
            "Thêm",                                                 /* BTN_APP_ADD */
            "Xóa",                                                  /* BTN_APP_DEL */
            "Loại trừ ứng dụng tự động",                            /* OPT_AUTO_EXCLUDE */

            "Hệ thống",                                             /* FRAME_SYSTEM */
            "Giao diện",                                            /* FRAME_APPEARANCE */
            "Chế độ màu:",                                          /* LBL_THEME */
            "Theo máy",                                             /* THEME_AUTO */
            "Tối",                                                  /* THEME_DARK */
            "Sáng",                                                 /* THEME_LIGHT */
            "Màu nhấn:",                                            /* LBL_ACCENT_SOURCE */
            "Theo máy",                                             /* ACCENT_SYSTEM */
            "Hồng sen",                                             /* ACCENT_LOTUS */
            "Tự chọn",                                              /* ACCENT_CUSTOM */
            "Chọn màu:",                                            /* LBL_ACCENT_CUSTOM */
            "Bề mặt:",                                              /* LBL_SURFACE_STYLE */
            "Thích ứng",                                            /* SURFACE_ADAPTIVE */
            "Đục chuẩn",                                            /* SURFACE_SOLID */
            "Tô màu biểu tượng theo máy",                           /* OPT_TINT_TRAY */
            "Khởi động cùng máy",                                   /* OPT_AUTOSTART */
            "Khởi động cùng Windows",                               /* OPT_AUTOSTART_WIN */
            "Chạy quyền quản trị",                                  /* OPT_RUN_AS_ADMIN */
            "Âm thanh thông báo",                                   /* OPT_SOUND_ENABLED */
            "Tăng tương thích app",                                 /* OPT_USE_IME */
            "Trình duyệt web",                                      /* OPT_IME_BROWSER */
            "Ứng dụng Microsoft Store",                            /* OPT_IME_UWP */
            "Trường hợp đặc biệt",                                  /* LBL_SPECIAL_CASES */

            "Gõ tiếng Việt",                                        /* QM_ENABLE_VN */
            "Mở cài đặt",                                           /* QM_OPEN_SETUP */
            "Chuyển mã",                                            /* QM_OPEN_CONV */
            "Khởi động lại Lotus Key",                              /* MENU_RESTART */
            "Thoát Lotus Key",                                      /* MENU_QUIT */
            "Chuyển mã văn bản",                                    /* CONV_TITLE */
            "Bảng mã nguồn:",                                       /* CONV_SRC */
            "Bảng mã đích:",                                        /* CONV_DST */
            "Đảo chiều",                                            /* CONV_SWAP */
            "Chuyển mã bảng tạm",                                   /* CONV_CLIPBOARD */
            "Chuyển đổi văn bản",                                   /* CONV_TEXT */
            "Sao chép kết quả",                                     /* CONV_COPY */
            "Sẵn sàng chuyển đổi qua lại giữa các bảng mã tiếng Việt.", /* CONV_STATUS_READY */
            "Bảng tạm hiện đang trống.",                            /* CONV_STATUS_EMPTY */
            "Không ghi được vào bảng tạm. Thử lại sau.",            /* CONV_STATUS_WRITE_ERR */
            "Chữ hoa / thường:",                                    /* CONV_CASE */
            "Giữ nguyên",                                           /* CASE_NONE */
            "CHỮ HOA",                                              /* CASE_UPPER */
            "chữ thường",                                           /* CASE_LOWER */
            "Hoa đầu từ",                                           /* CASE_TITLE */
            "Viết hoa đầu câu",                                     /* CASE_CAP_FIRST */

            "Cờ Việt Nam",                                          /* IC_VN_FLAG */
            "Monogram L·K",                                         /* IC_MONOGRAM */
            "Khi tắt gõ Việt",                                      /* LBL_OFF_PAIR */
            "Cờ Mỹ (US)",                                           /* IC_OFF_US */
            "Cờ Anh (UK)",                                          /* IC_OFF_UK */
            "Chữ E trung tính"                                      /* IC_OFF_E */
        },
        /* LOTUS_LANG_EN */
        {
            "Lotus Key",                                            /* APP_NAME */
            "Lotus Key Settings",                                   /* SETTINGS_TITLE */
            "Lotus Key Quick Menu",                                 /* QUICK_MENU_TITLE */
            "Lotus Key Setup Wizard",                               /* WIZARD_TITLE */
            "Language:",                                            /* UI_LANG_LABEL */
            "Tiếng Việt",                                           /* LANG_VI */
            "English",                                              /* LANG_EN */
            "Save",                                                 /* BTN_SAVE */
            "Close",                                                /* BTN_CLOSE */
            "Cancel",                                               /* BTN_CANCEL */
            "Reset",                                                /* BTN_RESET */
            "Converter",                                            /* BTN_CONVERTER */
            "Back",                                                 /* BTN_BACK */
            "Next",                                                 /* BTN_NEXT */
            "Install",                                              /* BTN_INSTALL */
            "Installing...",                                        /* BTN_INSTALLING */
            "Finish",                                               /* BTN_FINISH */
            "Vietnamese (On)",                                      /* VN_STATUS_ON */
            "English (Vietnamese off)",                             /* VN_STATUS_OFF */

            "Rules",                                                /* TAB_RULES */
            "Shortcuts",                                            /* TAB_SHORTCUTS */
            "Apps",                                                 /* TAB_APPS */
            "System",                                               /* TAB_SYSTEM */

            "Basic settings",                                       /* FRAME_MAIN */
            "Input method:",                                        /* LBL_INPUT_METHOD */
            "Telex",                                                /* IM_TELEX */
            "VNI",                                                  /* IM_VNI */
            "Telex + VNI",                                          /* IM_TELEX_VNI */
            "Charset:",                                             /* LBL_CHARSET */
            "Precomposed Unicode",                                  /* CS_UNICODE */
            "Decomposed Unicode",                                   /* CS_COMBINING */
            "TCVN3",                                                /* CS_TCVN3 */
            "VNI Windows",                                          /* CS_VNI_WIN */
            "No accents",                                           /* CS_ASCII */
            "Toggle key:",                                          /* LBL_TOGGLE_KEY */
            "Ctrl + Shift and Alt + Z",                             /* TG_BOTH */
            "Ctrl + Shift",                                         /* TG_CTRL_SHIFT */
            "Alt + Z",                                              /* TG_ALT_Z */
            "Shift + Space",                                        /* TG_SHIFT_SPACE */
            "Off",                                                  /* TG_NONE */
            "Tray icon:",                                           /* LBL_ICON_STYLE */
            "VN / US Flag (Default)",                               /* IC_FLAG_US */
            "VN / UK Flag",                                         /* IC_FLAG_UK */
            "V / E Badge",                                          /* IC_BADGE */
            "Lotus flower",                                         /* IC_LOTUS */
            "Monochrome",                                           /* IC_SYMBOLIC */

            "Restore word key:",                                    /* LBL_RESTORE_KEY */
            "Esc key (Restore English word)",                       /* RK_ESC */
            "Shift + Backspace",                                    /* RK_SHIFT_BS */
            "Off",                                                  /* RK_NONE */
            "Spelling & typing rules",                              /* FRAME_OPTIONS */
            "Auto-restore English words",                           /* OPT_BILINGUAL */
            "Modern tone placement (oà, uý)",                       /* OPT_MODERN */
            "Free tone placement",                                  /* OPT_FREE_TONE */
            "Consonant shorthand (cc=ch, gg=gi, nn=ng)",            /* OPT_QUICK_TELEX */
            "Convert leading W to Ư",                               /* OPT_W2U */
            "Type [ for ơ, ] for ư",                                /* OPT_BRACKET */
            "Underline typing word",                                /* OPT_UNDERLINE */
            "Press ` for Quick Menu (type `` for `)",               /* OPT_GRAVE_MENU */

            "Enable shortcuts",                                     /* OPT_MACRO_ENABLE */
            "Trigger mode:",                                        /* LBL_MACRO_TRIGGER_MODE */
            "Automatic",                                            /* MACRO_MODE_AUTO */
            "Hotkey",                                               /* MACRO_MODE_HOTKEY */
            "Trigger key:",                                         /* LBL_MACRO_TRIGGER_KEY */
            "Click to set",                                         /* MACRO_KEY_CHANGE */
            "Press key or combo... (Esc cancel)",                   /* MACRO_KEY_RECORDING */
            "Reset",                                                /* BTN_MACRO_KEY_RESET */
            "Quick presets:",                                       /* LBL_MACRO_KEY_PRESETS */
            "Expands automatically on Space, Enter, Tab, or punctuation.", /* HINT_MACRO_AUTO */
            "Expands only on match; passes through otherwise.",     /* HINT_MACRO_HOTKEY */
            "Plain letters/digits are blocked; add Ctrl or Alt.",   /* ERR_HOTKEY_PLAIN_ALNUM */
            "Editing and navigation keys cannot be used.",          /* ERR_HOTKEY_EDIT_NAV */
            "OS-reserved shortcuts (Win, Alt + Tab, Alt + F4) are blocked.", /* ERR_HOTKEY_OS_RESERVED */
            "Unsupported key; choose another key or add Ctrl/Alt.", /* ERR_HOTKEY_INVALID */
            "Note: This shortcut may overlap with system or VI/EN toggle keys.", /* WARN_HOTKEY_OVERLAP */
            "Match uppercase / lowercase",                          /* OPT_MACRO_CAP */
            "Allow shortcuts when Vietnamese is off",               /* OPT_MACRO_OFF */
            "Add / Update",                                         /* BTN_MACRO_ADD */
            "Delete",                                               /* BTN_MACRO_DEL */
            "Import file...",                                       /* BTN_MACRO_IMPORT */
            "Export file...",                                       /* BTN_MACRO_EXPORT */
            "Shortcut",                                             /* COL_MACRO_KEY */
            "Replacement",                                          /* COL_MACRO_VAL */
            "Search shortcuts or text...",                          /* PH_MACRO_SEARCH */
            "Shortcut (e.g. vn)",                                   /* PH_MACRO_KEY */
            "Replacement (e.g. Việt Nam)",                          /* PH_MACRO_VAL */
            "Enter both a shortcut and its replacement.",           /* ERR_MACRO_EMPTY */
            "Shortcuts cannot contain spaces or '='.",              /* ERR_MACRO_INVALID */

            "Smart language switching",                             /* FRAME_APP_SMART */
            "Remember state per application",                       /* OPT_PER_APP */
            "Auto-pause Vietnamese in address bars and password fields", /* OPT_DISABLE_URL */
            "Excluded apps (Always English)",                       /* FRAME_APP_EXCLUDE */
            "App name (e.g. code, steam)",                          /* PH_APP_EXCLUDE */
            "Add",                                                  /* BTN_APP_ADD */
            "Remove",                                               /* BTN_APP_DEL */
            "Auto-exclude apps",                                    /* OPT_AUTO_EXCLUDE */

            "System",                                               /* FRAME_SYSTEM */
            "Appearance",                                           /* FRAME_APPEARANCE */
            "Theme mode:",                                          /* LBL_THEME */
            "System",                                               /* THEME_AUTO */
            "Dark",                                                 /* THEME_DARK */
            "Light",                                                /* THEME_LIGHT */
            "Accent color:",                                        /* LBL_ACCENT_SOURCE */
            "System",                                               /* ACCENT_SYSTEM */
            "Lotus Pink",                                           /* ACCENT_LOTUS */
            "Custom",                                               /* ACCENT_CUSTOM */
            "Pick color:",                                          /* LBL_ACCENT_CUSTOM */
            "Surface style:",                                       /* LBL_SURFACE_STYLE */
            "Adaptive",                                             /* SURFACE_ADAPTIVE */
            "Solid",                                                /* SURFACE_SOLID */
            "Tint tray icon to system",                             /* OPT_TINT_TRAY */
            "Start on login",                                       /* OPT_AUTOSTART */
            "Start with Windows",                                   /* OPT_AUTOSTART_WIN */
            "Run as administrator",                                 /* OPT_RUN_AS_ADMIN */
            "Notification sound",                                   /* OPT_SOUND_ENABLED */
            "Enhance app compatibility",                            /* OPT_USE_IME */
            "Web browsers",                                         /* OPT_IME_BROWSER */
            "Microsoft Store apps",                                 /* OPT_IME_UWP */
            "Special cases",                                        /* LBL_SPECIAL_CASES */

            "Vietnamese",                                           /* QM_ENABLE_VN */
            "Open settings",                                        /* QM_OPEN_SETUP */
            "Converter",                                            /* QM_OPEN_CONV */
            "Restart Lotus Key",                                    /* MENU_RESTART */
            "Quit Lotus Key",                                       /* MENU_QUIT */
            "Text Charset Converter",                               /* CONV_TITLE */
            "Source charset:",                                      /* CONV_SRC */
            "Target charset:",                                      /* CONV_DST */
            "Swap",                                                 /* CONV_SWAP */
            "Convert clipboard",                                    /* CONV_CLIPBOARD */
            "Convert text",                                         /* CONV_TEXT */
            "Copy result",                                          /* CONV_COPY */
            "Ready to convert between Vietnamese charsets.",        /* CONV_STATUS_READY */
            "Clipboard is empty.",                                  /* CONV_STATUS_EMPTY */
            "Could not write to clipboard. Try again.",             /* CONV_STATUS_WRITE_ERR */
            "Letter case:",                                         /* CONV_CASE */
            "Keep original",                                        /* CASE_NONE */
            "UPPERCASE",                                            /* CASE_UPPER */
            "lowercase",                                            /* CASE_LOWER */
            "Title Case",                                           /* CASE_TITLE */
            "Sentence case",                                        /* CASE_CAP_FIRST */

            "Vietnam Flag",                                         /* IC_VN_FLAG */
            "Monogram L·K",                                         /* IC_MONOGRAM */
            "When English",                                         /* LBL_OFF_PAIR */
            "US Flag",                                              /* IC_OFF_US */
            "UK Flag",                                              /* IC_OFF_UK */
            "Neutral E"                                             /* IC_OFF_E */
        }
    };

    int lang_idx = (lang == LOTUS_LANG_EN) ? 1 : 0;
    if ((int)id < 0 || id >= LOTUS_STR_COUNT) {
        return "";
    }
    return kStrings[lang_idx][id];
}

#ifdef _WIN32
static inline int lotus_utf8_to_wide(const char *utf8, wchar_t *out_w, int out_cap) {
    if (!out_w || out_cap <= 0) {
        return 0;
    }
    if (!utf8 || !utf8[0]) {
        out_w[0] = L'\0';
        return 1;
    }
    {
        int written = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out_w, out_cap);
        if (written <= 0) {
            out_w[0] = L'\0';
            return 0;
        }
        return written;
    }
}

static inline int lotus_str_w(LotusLang lang, LotusStringId id, wchar_t *out_w, int out_cap) {
    return lotus_utf8_to_wide(lotus_str(lang, id), out_w, out_cap);
}
#endif

#ifdef __cplusplus
}
#endif

#endif /* LOTUS_STRINGS_H */
