#ifndef LOTUS_CHARSET_H
#define LOTUS_CHARSET_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wchar.h>
#endif

/*
 * Charset IDs supported by LotusKey:
 *   0           : Unicode (UTF-8 dựng sẵn - NFC)
 *   9  or 31    : Unicode Tổ hợp (Combining - NFD)
 *   5  or 27    : TCVN3 (ABC)
 *   12 or 34    : VNI Windows
 *   99          : ASCII (Strip diacritics)
 */
enum {
    LOTUS_CHARSET_UNICODE          = 0,
    LOTUS_CHARSET_TCVN3_ENUM       = 5,
    LOTUS_CHARSET_COMBINING_ENUM   = 9,
    LOTUS_CHARSET_VNI_WIN_ENUM     = 12,
    LOTUS_CHARSET_TCVN3_CFG        = 27,
    LOTUS_CHARSET_COMBINING_CFG    = 31,
    LOTUS_CHARSET_VNI_WIN_CFG      = 34,
    LOTUS_CHARSET_ASCII_STRIP      = 99
};

typedef struct {
    const char *utf8_nfc;
    const char *combining;
    const char *tcvn3;
    const char *vni_win;
    const char *ascii_base;
} LotusCharsetEntry;

static const LotusCharsetEntry kLotusCharsetTable[] = {
    { "À", "À", "µ", "AØ", "A" }, { "Á", "Á", "¸", "AÙ", "A" }, { "Â", "Â", "¢", "AÂ", "A" }, { "Ã", "Ã", "·", "AÕ", "A" },
    { "È", "È", "Ì", "EØ", "E" }, { "É", "É", "Ð", "EÙ", "E" }, { "Ê", "Ê", "£", "EÂ", "E" }, { "Ì", "Ì", "×", "Ì", "I" },
    { "Í", "Í", "Ý", "Í", "I" },  { "Ò", "Ò", "ß", "OØ", "O" }, { "Ó", "Ó", "ã", "OÙ", "O" }, { "Ô", "Ô", "¤", "OÂ", "O" },
    { "Õ", "Õ", "â", "OÕ", "O" }, { "Ù", "Ù", "ï", "UØ", "U" }, { "Ú", "Ú", "ó", "UÙ", "U" }, { "Ý", "Ý", "ý", "YÙ", "Y" },
    { "à", "à", "µ", "aø", "a" }, { "á", "á", "¸", "aù", "a" }, { "â", "â", "©", "aâ", "a" }, { "ã", "ã", "·", "aõ", "a" },
    { "è", "è", "Ì", "eø", "e" }, { "é", "é", "Ð", "eù", "e" }, { "ê", "ê", "ª", "eâ", "e" }, { "ì", "ì", "×", "ì", "i" },
    { "í", "í", "Ý", "í", "i" },  { "ò", "ò", "ß", "oø", "o" }, { "ó", "ó", "ã", "où", "o" }, { "ô", "ô", "«", "oâ", "o" },
    { "õ", "õ", "â", "oõ", "o" }, { "ù", "ù", "ï", "uø", "u" }, { "ú", "ú", "ó", "uù", "u" }, { "ý", "ý", "ý", "yù", "y" },
    { "Ă", "Ă", "¡", "AÊ", "A" }, { "ă", "ă", "¨", "aê", "a" }, { "Đ", "Đ", "§", "Ñ", "D" },  { "đ", "đ", "®", "ñ", "d" },
    { "Ĩ", "Ĩ", "Ü", "Ó", "I" },  { "ĩ", "ĩ", "Ü", "ó", "i" },  { "Ũ", "Ũ", "ò", "UÕ", "U" }, { "ũ", "ũ", "ò", "uõ", "u" },
    { "Ơ", "Ơ", "¥", "Ô", "O" },  { "ơ", "ơ", "¬", "ô", "o" },  { "Ư", "Ư", "¦", "Ö", "U" },  { "ư", "ư", "\xc2\xad", "ö", "u" },
    { "Ạ", "Ạ", "¹", "AÏ", "A" }, { "ạ", "ạ", "¹", "aï", "a" }, { "Ả", "Ả", "¶", "AÛ", "A" }, { "ả", "ả", "¶", "aû", "a" },
    { "Ấ", "Ấ", "Ê", "AÁ", "A" }, { "ấ", "ấ", "Ê", "aá", "a" }, { "Ầ", "Ầ", "Ç", "AÀ", "A" }, { "ầ", "ầ", "Ç", "aà", "a" },
    { "Ẩ", "Ẩ", "È", "AÅ", "A" }, { "ẩ", "ẩ", "È", "aå", "a" }, { "Ẫ", "Ẫ", "É", "AÃ", "A" }, { "ẫ", "ẫ", "É", "aã", "a" },
    { "Ậ", "Ậ", "Ë", "AÄ", "A" }, { "ậ", "ậ", "Ë", "aä", "a" }, { "Ắ", "Ắ", "¾", "AÉ", "A" }, { "ắ", "ắ", "¾", "aé", "a" },
    { "Ằ", "Ằ", "»", "AÈ", "A" }, { "ằ", "ằ", "»", "aè", "a" }, { "Ẳ", "Ẳ", "¼", "AÚ", "A" }, { "ẳ", "ẳ", "¼", "aú", "a" },
    { "Ẵ", "Ẵ", "½", "AÜ", "A" }, { "ẵ", "ẵ", "½", "aü", "a" }, { "Ặ", "Ặ", "Æ", "AË", "A" }, { "ặ", "ặ", "Æ", "aë", "a" },
    { "Ẹ", "Ẹ", "Ñ", "EÏ", "E" }, { "ẹ", "ẹ", "Ñ", "eï", "e" }, { "Ẻ", "Ẻ", "Î", "EÛ", "E" }, { "ẻ", "ẻ", "Î", "eû", "e" },
    { "Ẽ", "Ẽ", "Ï", "EÕ", "E" }, { "ẽ", "ẽ", "Ï", "eõ", "e" }, { "Ế", "Ế", "Õ", "EÁ", "E" }, { "ế", "ế", "Õ", "eá", "e" },
    { "Ề", "Ề", "Ò", "EÀ", "E" }, { "ề", "ề", "Ò", "eà", "e" }, { "Ể", "Ể", "Ó", "EÅ", "E" }, { "ể", "ể", "Ó", "eå", "e" },
    { "Ễ", "Ễ", "Ô", "EÃ", "E" }, { "ễ", "ễ", "Ô", "eã", "e" }, { "Ệ", "Ệ", "Ö", "EÄ", "E" }, { "ệ", "ệ", "Ö", "eä", "e" },
    { "Ỉ", "Ỉ", "Ø", "Æ", "I" },  { "ỉ", "ỉ", "Ø", "æ", "i" },  { "Ị", "Ị", "Þ", "Ò", "I" },  { "ị", "ị", "Þ", "ò", "i" },
    { "Ọ", "Ọ", "ä", "OÏ", "O" }, { "ọ", "ọ", "ä", "oï", "o" }, { "Ỏ", "Ỏ", "á", "OÛ", "O" }, { "ỏ", "ỏ", "á", "oû", "o" },
    { "Ố", "Ố", "è", "OÁ", "O" }, { "ố", "ố", "è", "oá", "o" }, { "Ồ", "Ồ", "å", "OÀ", "O" }, { "ồ", "ồ", "å", "oà", "o" },
    { "Ổ", "Ổ", "æ", "OÅ", "O" }, { "ổ", "ổ", "æ", "oå", "o" }, { "Ỗ", "Ỗ", "ç", "OÃ", "O" }, { "ỗ", "ỗ", "ç", "oã", "o" },
    { "Ộ", "Ộ", "é", "OÄ", "O" }, { "ộ", "ộ", "é", "oä", "o" }, { "Ớ", "Ớ", "í", "ÔÙ", "O" }, { "ớ", "ớ", "í", "ôù", "o" },
    { "Ờ", "Ờ", "ê", "ÔØ", "O" }, { "ờ", "ờ", "ê", "ôø", "o" }, { "Ở", "Ở", "ë", "ÔÛ", "O" }, { "ở", "ở", "ë", "ôû", "o" },
    { "Ỡ", "Ỡ", "ì", "ÔÕ", "O" }, { "ỡ", "ỡ", "ì", "ôõ", "o" }, { "Ợ", "Ợ", "î", "ÔÏ", "O" }, { "ợ", "ợ", "î", "ôï", "o" },
    { "Ụ", "Ụ", "ô", "UÏ", "U" }, { "ụ", "ụ", "ô", "uï", "u" }, { "Ủ", "Ủ", "ñ", "UÛ", "U" }, { "ủ", "ủ", "ñ", "uû", "u" },
    { "Ứ", "Ứ", "ø", "ÖÙ", "U" }, { "ứ", "ứ", "ø", "öù", "u" }, { "Ừ", "Ừ", "õ", "ÖØ", "U" }, { "ừ", "ừ", "õ", "öø", "u" },
    { "Ử", "Ử", "ö", "ÖÛ", "U" }, { "ử", "ử", "ö", "öû", "u" }, { "Ữ", "Ữ", "÷", "ÖÕ", "U" }, { "ữ", "ữ", "÷", "öõ", "u" },
    { "Ự", "Ự", "ù", "ÖÏ", "U" }, { "ự", "ự", "ù", "öï", "u" }, { "Ỳ", "Ỳ", "ú", "YØ", "Y" }, { "ỳ", "ỳ", "ú", "yø", "y" },
    { "Ỵ", "Ỵ", "þ", "Î", "Y" },  { "ỵ", "ỵ", "þ", "î", "y" },  { "Ỷ", "Ỷ", "û", "YÛ", "Y" }, { "ỷ", "ỷ", "û", "yû", "y" },
    { "Ỹ", "Ỹ", "ü", "YÕ", "Y" }, { "ỹ", "ỹ", "ü", "yõ", "y" }
};

static inline size_t lotus_utf8_seq_len(unsigned char b) {
    if ((b & 0x80) == 0) return 1;
    if ((b & 0xE0) == 0xC0) return 2;
    if ((b & 0xF0) == 0xE0) return 3;
    if ((b & 0xF8) == 0xF0) return 4;
    return 1;
}

static inline uint32_t lotus_utf8_decode_cp(const char *p, size_t *out_len) {
    if (!p || !*p) {
        if (out_len) *out_len = 0;
        return 0;
    }
    const unsigned char b0 = (unsigned char)p[0];
    if ((b0 & 0x80u) == 0u) {
        if (out_len) *out_len = 1;
        return (uint32_t)b0;
    }
    if ((b0 & 0xE0u) == 0xC0u) {
        if (b0 >= 0xC2u) {
            const unsigned char b1 = (unsigned char)p[1];
            if ((b1 & 0xC0u) == 0x80u) {
                if (out_len) *out_len = 2;
                return ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
            }
        }
    } else if ((b0 & 0xF0u) == 0xE0u) {
        const unsigned char b1 = (unsigned char)p[1];
        if (b1 != 0 && (b1 & 0xC0u) == 0x80u) {
            const unsigned char b2 = (unsigned char)p[2];
            if ((b2 & 0xC0u) == 0x80u) {
                uint32_t cp = ((uint32_t)(b0 & 0x0Fu) << 12) |
                              ((uint32_t)(b1 & 0x3Fu) << 6) |
                              (uint32_t)(b2 & 0x3Fu);
                if (cp >= 0x0800u && (cp < 0xD800u || cp > 0xDFFFu)) {
                    if (out_len) *out_len = 3;
                    return cp;
                }
            }
        }
    } else if ((b0 & 0xF8u) == 0xF0u) {
        const unsigned char b1 = (unsigned char)p[1];
        if (b1 != 0 && (b1 & 0xC0u) == 0x80u) {
            const unsigned char b2 = (unsigned char)p[2];
            if (b2 != 0 && (b2 & 0xC0u) == 0x80u) {
                const unsigned char b3 = (unsigned char)p[3];
                if ((b3 & 0xC0u) == 0x80u) {
                    uint32_t cp = ((uint32_t)(b0 & 0x07u) << 18) |
                                  ((uint32_t)(b1 & 0x3Fu) << 12) |
                                  ((uint32_t)(b2 & 0x3Fu) << 6) |
                                  (uint32_t)(b3 & 0x3Fu);
                    if (cp >= 0x10000u && cp <= 0x10FFFFu) {
                        if (out_len) *out_len = 4;
                        return cp;
                    }
                }
            }
        }
    }
    if (out_len) *out_len = 1;
    return 0xFFFDu;
}

static inline size_t lotus_charset_table_index_cp(uint32_t cp) {
    static const uint8_t kIdx00C0[241] = {
          0,  1,  2,  3,255,255,255,255,  4,  5,  6,255,  7,  8,255,255,
        255,255,  9, 10, 11, 12,255,255,255, 13, 14,255,255, 15,255,255,
         16, 17, 18, 19,255,255,255,255, 20, 21, 22,255, 23, 24,255,255,
        255,255, 25, 26, 27, 28,255,255,255, 29, 30,255,255, 31,255,255,
        255,255, 32, 33,255,255,255,255,255,255,255,255,255,255,255,255,
         34, 35,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255, 36, 37,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255, 38, 39,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
        255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
         40, 41,255,255,255,255,255,255,255,255,255,255,255,255,255, 42,
         43
    };
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    if (cp >= 0x00C0u && cp <= 0x01B0u) {
        uint8_t idx = kIdx00C0[cp - 0x00C0u];
        return (idx < table_len) ? (size_t)idx : table_len;
    }
    if (cp >= 0x1EA0u && cp <= 0x1EF9u) {
        size_t idx = 44u + (size_t)(cp - 0x1EA0u);
        return (idx < table_len) ? idx : table_len;
    }
    return table_len;
}

static inline void lotus_utf8_copy_safe(char *dst, size_t dst_cap, const char *src, size_t max_bytes);

static inline void lotus_convert_charset(const char *src_utf8, int charset_id, char *out_buf, size_t out_cap) {
    if (!out_buf || out_cap == 0) return;
    if (!src_utf8 || src_utf8[0] == '\0') {
        out_buf[0] = '\0';
        return;
    }
    if (charset_id == LOTUS_CHARSET_UNICODE) {
        lotus_utf8_copy_safe(out_buf, out_cap, src_utf8, strlen(src_utf8));
        return;
    }

    size_t out_len = 0;
    const char *p = src_utf8;
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);

    while (*p && out_len + 1 < out_cap) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            out_buf[out_len++] = *p++;
            continue;
        }
        const char *replacement = NULL;
        size_t idx = lotus_charset_table_index_cp(cp);
        if (idx < table_len) {
            if (charset_id == LOTUS_CHARSET_COMBINING_CFG || charset_id == LOTUS_CHARSET_COMBINING_ENUM) {
                replacement = kLotusCharsetTable[idx].combining;
            } else if (charset_id == LOTUS_CHARSET_TCVN3_CFG || charset_id == LOTUS_CHARSET_TCVN3_ENUM) {
                replacement = kLotusCharsetTable[idx].tcvn3;
            } else if (charset_id == LOTUS_CHARSET_VNI_WIN_CFG || charset_id == LOTUS_CHARSET_VNI_WIN_ENUM) {
                replacement = kLotusCharsetTable[idx].vni_win;
            } else if (charset_id == LOTUS_CHARSET_ASCII_STRIP) {
                replacement = kLotusCharsetTable[idx].ascii_base;
            }
        }
        if (replacement) {
            size_t rlen = strlen(replacement);
            if (out_len + rlen >= out_cap) break;
            memcpy(out_buf + out_len, replacement, rlen);
            out_len += rlen;
        } else {
            if (out_len + clen >= out_cap) break;
            for (size_t k = 0; k < clen && p[k]; k++) {
                out_buf[out_len++] = p[k];
            }
        }
        p += clen;
    }
    out_buf[out_len] = '\0';
}

/*
 * Decode from TCVN3 / VNI Windows / Unicode Combining (NFD) back to Unicode NFC
 * Includes Title-Case VNI Windows ("Aùo", "Oâng", "Uûy") and TCVN3 ALL-CAPS context detection.
 */
static inline size_t lotus_nfd_compose_index(int v_idx, int mod, int tone) {
    /* v_idx: 0=a,1=e,2=i,3=o,4=u,5=y, 6=A,7=E,8=I,9=O,10=U,11=Y; mod: 0=none,1=circ,2=breve,3=horn; tone: 0..5 */
    static const uint8_t kNfdMap[12][4][6] = {
        /* a */ { {255,17,16,47,19,45},   {18,49,51,53,55,57},   {33,59,61,63,65,67},   {255,255,255,255,255,255} },
        /* e */ { {255,21,20,71,73,69},   {22,75,77,79,81,83},   {255,255,255,255,255,255}, {255,255,255,255,255,255} },
        /* i */ { {255,24,23,85,37,87},   {255,255,255,255,255,255},{255,255,255,255,255,255},{255,255,255,255,255,255} },
        /* o */ { {255,26,25,91,28,89},   {27,93,95,97,99,101},  {255,255,255,255,255,255}, {41,103,105,107,109,111} },
        /* u */ { {255,30,29,115,39,113}, {255,255,255,255,255,255},{255,255,255,255,255,255}, {43,117,119,121,123,125} },
        /* y */ { {255,31,127,131,133,129},{255,255,255,255,255,255},{255,255,255,255,255,255},{255,255,255,255,255,255} },
        /* A */ { {255,1,0,46,3,44},      {2,48,50,52,54,56},    {32,58,60,62,64,66},   {255,255,255,255,255,255} },
        /* E */ { {255,5,4,70,72,68},     {6,74,76,78,80,82},    {255,255,255,255,255,255}, {255,255,255,255,255,255} },
        /* I */ { {255,8,7,84,36,86},     {255,255,255,255,255,255},{255,255,255,255,255,255},{255,255,255,255,255,255} },
        /* O */ { {255,10,9,90,12,88},    {11,92,94,96,98,100},  {255,255,255,255,255,255}, {40,102,104,106,108,110} },
        /* U */ { {255,14,13,114,38,112}, {255,255,255,255,255,255},{255,255,255,255,255,255}, {42,116,118,120,122,124} },
        /* Y */ { {255,15,126,130,132,128},{255,255,255,255,255,255},{255,255,255,255,255,255},{255,255,255,255,255,255} }
    };
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    if (v_idx < 0 || v_idx >= 12 || mod < 0 || mod >= 4 || tone < 0 || tone >= 6) return table_len;
    uint8_t idx = kNfdMap[v_idx][mod][tone];
    return (idx < table_len) ? (size_t)idx : table_len;
}

static inline int lotus_nfd_ascii_vowel_index(char c) {
    switch (c) {
        case 'a': return 0; case 'e': return 1; case 'i': return 2;
        case 'o': return 3; case 'u': return 4; case 'y': return 5;
        case 'A': return 6; case 'E': return 7; case 'I': return 8;
        case 'O': return 9; case 'U': return 10; case 'Y': return 11;
        default: return -1;
    }
}

/* UTF-8 safe bounded copy: never cuts a multi-byte UTF-8 sequence in half */
static inline void lotus_utf8_copy_safe(char *dst, size_t dst_cap, const char *src, size_t max_bytes) {
    if (!dst || dst_cap == 0) return;
    dst[0] = '\0';
    if (!src || max_bytes == 0) return;

    size_t cap = dst_cap - 1;
    if (max_bytes < cap) cap = max_bytes;
    size_t n = 0;
    while (n < cap && src[n] != '\0') {
        n++;
    }
    /* If stopped mid-string (or mid-sequence), ensure we do not leave a truncated UTF-8 codepoint */
    if (n > 0 && src[n] != '\0' && (((unsigned char)src[n] & 0xC0u) == 0x80u)) {
        while (n > 0 && (((unsigned char)src[n - 1] & 0xC0u) == 0x80u)) {
            n--;
        }
        if (n > 0 && ((unsigned char)src[n - 1] >= 0xC0u)) {
            n--;
        }
    } else if (n > 0) {
        size_t tail = n;
        while (tail > 0 && (((unsigned char)src[tail - 1] & 0xC0u) == 0x80u)) {
            tail--;
        }
        if (tail > 0) {
            unsigned char lead = (unsigned char)src[tail - 1];
            if (lead >= 0xC0u) {
                size_t expected = lotus_utf8_seq_len(lead);
                if (expected > (n - (tail - 1))) {
                    n = tail - 1;
                }
            }
        }
    }
    if (n > 0) memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Returns 1 if the TCVN3 word starting at `w` (or surrounding uppercase context) indicates ALL-CAPS.
 * `*out_has_upper` (optional) reports whether the word itself contains an uppercase ASCII letter. */
static inline int lotus_tcvn3_word_has_upper_cues_ex(const char *w, const char *src_start, int *out_has_upper) {
    if (out_has_upper) *out_has_upper = 0;
    if (!w) return 0;
    int has_upper = 0;
    int has_lower = 0;
    int letter_like = 0;
    int upper_ascii_cnt = 0;
    const char *scan = w;
    while (*scan && (unsigned char)*scan > ' ' &&
           *scan != '.' && *scan != ',' && *scan != ';' && *scan != ':' &&
           *scan != '!' && *scan != '?' && *scan != ')' && *scan != '(' &&
           *scan != '"' && *scan != '\'') {
        if (*scan >= 'A' && *scan <= 'Z') {
            has_upper = 1;
            upper_ascii_cnt++;
            letter_like++;
        } else if (*scan >= 'a' && *scan <= 'z') {
            has_lower = 1;
            letter_like++;
        } else if ((unsigned char)*scan >= 0x80u) {
            size_t step = lotus_utf8_seq_len((unsigned char)*scan);
            letter_like++;
            size_t k = 1;
            while (k < step && scan[k]) {
                k++;
            }
            scan += k;
            continue;
        }
        scan++;
    }
    if (out_has_upper) *out_has_upper = has_upper;
    if (has_lower) return 0;
    if (upper_ascii_cnt >= 2) return 1;
    if (has_upper && letter_like >= 2) {
        /* Single uppercase ASCII + non-ASCII TCVN3 char (e.g. "HÀ" in "HÀ NỘI") when next word is also caps */
    }
    /* Check next whitespace-delimited word if this word had an uppercase onset (e.g. "HÀ NỘI", "ĐÀ NẴNG") */
    while (*scan && ((unsigned char)*scan <= ' ' || *scan == ',' || *scan == ';')) scan++;
    if (*scan) {
        int next_up = 0, next_lo = 0, next_ascii_up = 0;
        const char *nw = scan;
        while (*nw && (unsigned char)*nw > ' ' && *nw != '.' && *nw != ',' && *nw != '!' && *nw != '?') {
            if (*nw >= 'A' && *nw <= 'Z') { next_up = 1; next_ascii_up++; }
            else if (*nw >= 'a' && *nw <= 'z') { next_lo = 1; }
            nw++;
        }
        if (!next_lo && (next_ascii_up >= 2 || (next_up && next_ascii_up >= 1 && (w > src_start || letter_like >= 2)))) {
            return 1;
        }
    }
    return 0;
}

static inline int lotus_tcvn3_word_has_upper_cues(const char *w, const char *src_start) {
    return lotus_tcvn3_word_has_upper_cues_ex(w, src_start, NULL);
}

/*
 * Decode from TCVN3 / VNI Windows / Unicode Combining (NFD, canonical & half-decomposed) back to Unicode NFC.
 */
static inline void lotus_decode_to_unicode_nfc(const char *src_text, int src_charset_id, char *out_buf, size_t out_cap) {
    if (!out_buf || out_cap == 0) return;
    if (!src_text || src_text[0] == '\0') {
        out_buf[0] = '\0';
        return;
    }
    if (src_charset_id == LOTUS_CHARSET_UNICODE || src_charset_id == LOTUS_CHARSET_ASCII_STRIP) {
        lotus_utf8_copy_safe(out_buf, out_cap, src_text, strlen(src_text));
        return;
    }

    size_t out_len = 0;
    const char *p = src_text;
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    const int is_tcvn3 = (src_charset_id == LOTUS_CHARSET_TCVN3_CFG || src_charset_id == LOTUS_CHARSET_TCVN3_ENUM);
    const int is_vni   = (src_charset_id == LOTUS_CHARSET_VNI_WIN_CFG || src_charset_id == LOTUS_CHARSET_VNI_WIN_ENUM);
    const int is_comb  = (src_charset_id == LOTUS_CHARSET_COMBINING_CFG || src_charset_id == LOTUS_CHARSET_COMBINING_ENUM);

    /* Cached first-byte index & pattern lengths for O(1) bucketed TCVN3/VNI decoding */
    typedef struct {
        int16_t bucket_head[256];
        int16_t bucket_next[256];
        uint8_t pat_lens[256];
    } LotusCharsetDecodeIndex;

    static LotusCharsetDecodeIndex s_tcvn3_idx;
    static LotusCharsetDecodeIndex s_vni_idx;

    const int use_bucket_idx = ((is_tcvn3 || is_vni) && table_len <= 256u);
    const LotusCharsetDecodeIndex *dec_idx = NULL;
    if (use_bucket_idx) {
        LotusCharsetDecodeIndex *target = is_tcvn3 ? &s_tcvn3_idx : &s_vni_idx;
#ifdef _WIN32
        static volatile LONG s_tcvn3_state = 0;
        static volatile LONG s_vni_state = 0;
        volatile LONG *state_ptr = is_tcvn3 ? &s_tcvn3_state : &s_vni_state;
        if (InterlockedCompareExchange(state_ptr, 0, 0) != 2) {
            while (InterlockedCompareExchange(state_ptr, 1, 0) != 0) {
                if (InterlockedCompareExchange(state_ptr, 0, 0) == 2) break;
                SwitchToThread();
            }
            if (InterlockedCompareExchange(state_ptr, 0, 0) != 2) {
#else
        static int s_tcvn3_state = 0;
        static int s_vni_state = 0;
        int *state_ptr = is_tcvn3 ? &s_tcvn3_state : &s_vni_state;
        if (__atomic_load_n(state_ptr, __ATOMIC_ACQUIRE) != 2) {
            while (!__sync_bool_compare_and_swap(state_ptr, 0, 1)) {
                if (__atomic_load_n(state_ptr, __ATOMIC_ACQUIRE) == 2) break;
            }
            if (__atomic_load_n(state_ptr, __ATOMIC_ACQUIRE) != 2) {
#endif
                memset(target->bucket_head, -1, sizeof(target->bucket_head));
                for (size_t i = table_len; i > 0; i--) {
                    size_t idx = i - 1u;
                    const char *pattern = is_tcvn3 ? kLotusCharsetTable[idx].tcvn3 : kLotusCharsetTable[idx].vni_win;
                    if (!pattern || !pattern[0]) {
                        target->pat_lens[idx] = 0;
                        target->bucket_next[idx] = -1;
                        continue;
                    }
                    size_t plen = strlen(pattern);
                    target->pat_lens[idx] = (plen <= 255u) ? (uint8_t)plen : 255u;
                    unsigned char b0 = (unsigned char)pattern[0];
                    target->bucket_next[idx] = target->bucket_head[b0];
                    target->bucket_head[b0] = (int16_t)idx;
                }
#ifdef _WIN32
                InterlockedExchange(state_ptr, 2);
            }
        }
#else
                __atomic_store_n(state_ptr, 2, __ATOMIC_RELEASE);
            }
        }
#endif
        dec_idx = target;
    }

    int has_any_lower_ascii = 0;
    int has_any_upper_ascii = 0;
    if (is_tcvn3) {
        for (const char *s = src_text; *s; s++) {
            if (*s >= 'a' && *s <= 'z') has_any_lower_ascii = 1;
            if (*s >= 'A' && *s <= 'Z') has_any_upper_ascii = 1;
        }
    }
    int prev_decoded_upper = 0;
    int prev_word_all_caps = 0;
    int cur_word_all_caps = 0;
    int cur_word_has_upper_ascii = 0;
    int at_word_start = 1;

    while (*p && out_len + 1 < out_cap) {
        /* Fast O(1) Canonical + Half-Decomposed NFD path */
        if (is_comb) {
            if ((unsigned char)p[0] < 0x80u && (unsigned char)p[1] != 0xCCu) {
                out_buf[out_len++] = *p++;
                continue;
            }
            size_t base_len = 0;
            uint32_t cp = lotus_utf8_decode_cp(p, &base_len);
            int v_idx = -1;
            int mod = 0;
            if (base_len == 1 && cp < 0x80u) {
                v_idx = lotus_nfd_ascii_vowel_index((char)cp);
            } else {
                size_t tidx = lotus_charset_table_index_cp(cp);
                switch (tidx) {
                    case 18: v_idx = 0; mod = 1; break; case 2:  v_idx = 6;  mod = 1; break;
                    case 33: v_idx = 0; mod = 2; break; case 32: v_idx = 6;  mod = 2; break;
                    case 22: v_idx = 1; mod = 1; break; case 6:  v_idx = 7;  mod = 1; break;
                    case 27: v_idx = 3; mod = 1; break; case 11: v_idx = 9;  mod = 1; break;
                    case 41: v_idx = 3; mod = 3; break; case 40: v_idx = 9;  mod = 3; break;
                    case 43: v_idx = 4; mod = 3; break; case 42: v_idx = 10; mod = 3; break;
                    default: break;
                }
            }
            if (v_idx >= 0) {
                const char *q = p + base_len;
                int tone = 0;
                int marks = 0;
                while ((unsigned char)q[0] == 0xCCu && q[1] != '\0' && marks < 2) {
                    unsigned char m = (unsigned char)q[1];
                    int matched = 1;
                    if (m == 0x82u && mod == 0) mod = 1;
                    else if (m == 0x86u && mod == 0) mod = 2;
                    else if (m == 0x9Bu && mod == 0) mod = 3;
                    else if (m == 0x81u && tone == 0) tone = 1;
                    else if (m == 0x80u && tone == 0) tone = 2;
                    else if (m == 0x89u && tone == 0) tone = 3;
                    else if (m == 0x83u && tone == 0) tone = 4;
                    else if (m == 0xA3u && tone == 0) tone = 5;
                    else matched = 0;
                    if (!matched) break;
                    q += 2;
                    marks++;
                }
                if (marks > 0) {
                    size_t nfc_idx = lotus_nfd_compose_index(v_idx, mod, tone);
                    if (nfc_idx < table_len) {
                        const char *nfc = kLotusCharsetTable[nfc_idx].utf8_nfc;
                        size_t nlen = strlen(nfc);
                        if (out_len + nlen >= out_cap) break;
                        memcpy(out_buf + out_len, nfc, nlen);
                        out_len += nlen;
                        p = q;
                        continue;
                    }
                }
            }
            /* Non-combining UTF-8 glyph in NFD mode: never fall through into TCVN3/VNI loop */
            size_t step = (base_len > 0) ? base_len : 1u;
            if (out_len + step >= out_cap) break;
            for (size_t k = 0; k < step && p[k]; k++) {
                out_buf[out_len++] = p[k];
            }
            p += step;
            continue;
        }

        if (!is_tcvn3 && !is_vni) {
            out_buf[out_len++] = *p++;
            continue;
        }

        if (is_tcvn3 && at_word_start && (unsigned char)p[0] > ' ') {
            cur_word_has_upper_ascii = 0;
            int raw_cues = lotus_tcvn3_word_has_upper_cues_ex(p, src_text, &cur_word_has_upper_ascii);
            if (!cur_word_has_upper_ascii) {
                /* Standalone non-ASCII word (e.g. "Ở" in "TÔI Ở HÀ NỘI" vs "ở" in "Tôi ở HÀ NỘI") */
                cur_word_all_caps = ((!has_any_lower_ascii && has_any_upper_ascii) ||
                                     (prev_word_all_caps && raw_cues));
            } else {
                cur_word_all_caps = raw_cues;
            }
            at_word_start = 0;
        }

        /* O(1) plain ASCII fast-path for both VNI Windows and TCVN3 */
        if (is_tcvn3 && (unsigned char)p[0] < 0x80u) {
            unsigned char ch = (unsigned char)*p++;
            out_buf[out_len++] = (char)ch;
            prev_decoded_upper = (ch >= 'A' && ch <= 'Z');
            if (ch <= ' ' || ch == '.' || ch == ',' || ch == ';' || ch == ':' || ch == '!' || ch == '?') {
                prev_word_all_caps = cur_word_all_caps;
                at_word_start = 1;
                cur_word_all_caps = 0;
                cur_word_has_upper_ascii = 0;
            }
            continue;
        }
        if (is_vni && (unsigned char)p[0] < 0x80u && (unsigned char)p[1] < 0x80u) {
            out_buf[out_len++] = *p++;
            continue;
        }

        size_t best_len = 0;
        const char *best_nfc = NULL;
        int best_is_lower = 0;

        int prefer_tcvn_upper = 0;
        if (is_tcvn3) {
            int prev_ascii_upper = (p > src_text && p[-1] >= 'A' && p[-1] <= 'Z');
            int prev2_ascii_upper = (p > src_text + 1 && p[-2] >= 'A' && p[-2] <= 'Z');
            if (cur_word_all_caps ||
                (!has_any_lower_ascii && (has_any_upper_ascii || prev_decoded_upper)) ||
                (prev_decoded_upper && ((prev_ascii_upper && prev2_ascii_upper)))) {
                prefer_tcvn_upper = 1;
            }
        }

        const unsigned char p0 = (unsigned char)p[0];
        for (int16_t bi = (dec_idx != NULL) ? dec_idx->bucket_head[p0] : 0;
             (dec_idx != NULL) ? (bi >= 0) : ((size_t)bi < table_len);
             bi = (dec_idx != NULL) ? dec_idx->bucket_next[bi] : (int16_t)(bi + 1)) {
            size_t i = (size_t)bi;
            const char *pattern = is_tcvn3 ? kLotusCharsetTable[i].tcvn3 : kLotusCharsetTable[i].vni_win;
            size_t plen = 0;
            if (dec_idx != NULL) {
                plen = dec_idx->pat_lens[i];
            } else {
                if (!pattern || !pattern[0]) continue;
                if ((unsigned char)pattern[0] != p0) continue;
                plen = strlen(pattern);
            }

            int cur_is_lower = (kLotusCharsetTable[i].ascii_base[0] >= 'a' && kLotusCharsetTable[i].ascii_base[0] <= 'z');
            if (strncmp(p, pattern, plen) == 0) {
                int next_upper = (p[plen] >= 'A' && p[plen] <= 'Z');
                int want_upper = prefer_tcvn_upper || (is_tcvn3 && next_upper);
                if (plen > best_len ||
                    (plen == best_len && is_tcvn3 && ((want_upper && !cur_is_lower && best_is_lower) || (!want_upper && cur_is_lower && !best_is_lower)))) {
                    best_len = plen;
                    best_nfc = kLotusCharsetTable[i].utf8_nfc;
                    best_is_lower = cur_is_lower;
                }
            } else if (is_vni && !cur_is_lower && p0 >= 0x41u) {
                /* Title-Case VNI Windows: uppercase base + lowercase VNI tone mark */
                size_t low_idx = (i < 16) ? (i + 16) : ((i >= 32 && (i % 2 == 0)) ? (i + 1) : table_len);
                if (low_idx < table_len) {
                    const char *up_vni = pattern;
                    const char *lo_vni = kLotusCharsetTable[low_idx].vni_win;
                    size_t up_c1 = lotus_utf8_seq_len((unsigned char)up_vni[0]);
                    size_t lo_c1 = lotus_utf8_seq_len((unsigned char)lo_vni[0]);
                    size_t up_len = plen;
                    size_t lo_len = (dec_idx != NULL) ? (size_t)dec_idx->pat_lens[low_idx] : strlen(lo_vni);
                    if (up_len > up_c1 && lo_len > lo_c1) {
                        size_t suf_len = lo_len - lo_c1;
                        size_t mlen = up_c1 + suf_len;
                        if (mlen > best_len &&
                            memcmp(p, up_vni, up_c1) == 0 &&
                            strncmp(p + up_c1, lo_vni + lo_c1, suf_len) == 0) {
                            best_len = mlen;
                            best_nfc = kLotusCharsetTable[i].utf8_nfc;
                            best_is_lower = 0;
                        }
                    }
                }
            }
        }

        if (best_nfc && best_len > 0) {
            size_t nlen = strlen(best_nfc);
            if (out_len + nlen >= out_cap) break;
            memcpy(out_buf + out_len, best_nfc, nlen);
            out_len += nlen;
            prev_decoded_upper = !best_is_lower;
            p += best_len;
        } else {
            size_t clen = 0;
            uint32_t cp = lotus_utf8_decode_cp(p, &clen);
            size_t step = (clen > 0) ? clen : 1u;
            if (out_len + 1 >= out_cap) break;
            size_t copied = 0;
            for (size_t k = 0; k < step && p[k] && out_len + 1 < out_cap; k++) {
                out_buf[out_len++] = p[k];
                copied++;
            }
            if (copied == 0) break;
            prev_decoded_upper = (copied == 1 && cp >= 'A' && cp <= 'Z');
            if (copied == 1 && cp <= ' ') {
                prev_word_all_caps = cur_word_all_caps;
                at_word_start = 1;
                cur_word_all_caps = 0;
                cur_word_has_upper_ascii = 0;
            }
            p += copied;
        }
    }
    out_buf[out_len] = '\0';
}

static inline int lotus_charset_norm_local(int id) {
    if (id == LOTUS_CHARSET_TCVN3_ENUM || id == LOTUS_CHARSET_TCVN3_CFG) return LOTUS_CHARSET_TCVN3_CFG;
    if (id == LOTUS_CHARSET_COMBINING_ENUM || id == LOTUS_CHARSET_COMBINING_CFG) return LOTUS_CHARSET_COMBINING_CFG;
    if (id == LOTUS_CHARSET_VNI_WIN_ENUM || id == LOTUS_CHARSET_VNI_WIN_CFG) return LOTUS_CHARSET_VNI_WIN_CFG;
    if (id == LOTUS_CHARSET_ASCII_STRIP) return LOTUS_CHARSET_ASCII_STRIP;
    return LOTUS_CHARSET_UNICODE;
}

static inline void lotus_transcode_charset(const char *src_text, int src_charset_id, int dst_charset_id, char *out_buf, size_t out_cap) {
    if (!out_buf || out_cap == 0) return;
    out_buf[0] = '\0';
    if (!src_text || src_text[0] == '\0') return;
    int norm_src = lotus_charset_norm_local(src_charset_id);
    int norm_dst = lotus_charset_norm_local(dst_charset_id);
    if (norm_src == norm_dst) {
        lotus_utf8_copy_safe(out_buf, out_cap, src_text, strlen(src_text));
        return;
    }
    size_t src_len = strlen(src_text);
    const size_t kMaxTranscodeSrcBytes = 4u * 1024u * 1024u;
    if (src_len > kMaxTranscodeSrcBytes || src_len > (SIZE_MAX - 32u) / 4u) {
        src_len = kMaxTranscodeSrcBytes;
    }
    size_t need = src_len * 4u + 32u;
    if (need > 16u * 1024u * 1024u) {
        need = 16u * 1024u * 1024u;
    }
    char stack_nfc[4096];
    char *heap_nfc = NULL;
    char *nfc_buf = stack_nfc;
    size_t nfc_cap = sizeof(stack_nfc);
    if (need > sizeof(stack_nfc)) {
        heap_nfc = (char *)malloc(need);
        if (heap_nfc) {
            nfc_buf = heap_nfc;
            nfc_cap = need;
        }
    }
    lotus_decode_to_unicode_nfc(src_text, norm_src, nfc_buf, nfc_cap);
    lotus_convert_charset(nfc_buf, norm_dst, out_buf, out_cap);
    free(heap_nfc);
}

/*
 * Macro Table Support (Gõ tắt)
 * Reads ~/.config/LotusKey/macros.conf (key=value per line)
 * Supports case-preserving expansion:
 *   - "vn" -> "Việt Nam" (exact defined case)
 *   - "VN" -> "VIỆT NAM" (all uppercase when input is all uppercase and auto_capitalize is enabled)
 *   - "Vn" -> "Việt Nam" (capitalizes first letter when input is Title Case and auto_capitalize is enabled)
 */
#define LOTUS_MAX_MACROS 256
#define LOTUS_MACRO_KEY_MAX 64
#define LOTUS_MACRO_VAL_MAX 256
#define LOTUS_MACRO_HASH_BUCKETS 512
#define LOTUS_MACRO_INDEX_MAGIC 0x4C4D4958u

typedef struct {
    char key[LOTUS_MACRO_KEY_MAX];
    char val[LOTUS_MACRO_VAL_MAX];
} LotusMacroEntry;

typedef struct {
    LotusMacroEntry entries[LOTUS_MAX_MACROS];
    size_t count;
    uint32_t index_magic;
    size_t indexed_count;
    int16_t exact_buckets[LOTUS_MACRO_HASH_BUCKETS];
    int16_t ci_buckets[LOTUS_MACRO_HASH_BUCKETS];
    int16_t exact_next[LOTUS_MAX_MACROS];
    int16_t ci_next[LOTUS_MAX_MACROS];
} LotusMacroTable;

static inline FILE *lotus_fopen_utf8(const char *path, const char *mode) {
    if (!path || !mode) return NULL;
#ifdef _WIN32
    int wpath_len = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
    int wmode_len = MultiByteToWideChar(CP_UTF8, 0, mode, -1, NULL, 0);
    if (wpath_len <= 0 || wmode_len <= 0) return NULL;

    wchar_t wpath_stack[512];
    wchar_t wmode_stack[32];
    wchar_t *wpath = wpath_stack;
    wchar_t *wmode = wmode_stack;

    if (wpath_len > (int)(sizeof(wpath_stack) / sizeof(wpath_stack[0]))) {
        wpath = (wchar_t *)malloc((size_t)wpath_len * sizeof(wchar_t));
        if (!wpath) return NULL;
    }
    if (wmode_len > (int)(sizeof(wmode_stack) / sizeof(wmode_stack[0]))) {
        wmode = (wchar_t *)malloc((size_t)wmode_len * sizeof(wchar_t));
        if (!wmode) {
            if (wpath != wpath_stack) free(wpath);
            return NULL;
        }
    }

    FILE *fp = NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, wpath_len) > 0 &&
        MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, wmode_len) > 0) {
        fp = _wfopen(wpath, wmode);
    }

    if (wpath != wpath_stack) free(wpath);
    if (wmode != wmode_stack) free(wmode);
    return fp;
#else
    return fopen(path, mode);
#endif
}

static inline uint32_t lotus_cp_tolower_vn(uint32_t cp, int *out_is_upper) {
    if (out_is_upper) *out_is_upper = 0;
    if (cp >= 'A' && cp <= 'Z') {
        if (out_is_upper) *out_is_upper = 1;
        return cp + 32u;
    }
    if (cp >= 'a' && cp <= 'z') {
        return cp;
    }
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    size_t idx = lotus_charset_table_index_cp(cp);
    if (idx < table_len) {
        size_t low_idx = idx;
        if (idx < 16u) {
            if (out_is_upper) *out_is_upper = 1;
            low_idx = idx + 16u;
        } else if (idx >= 32u && (idx % 2u == 0u) && idx + 1u < table_len) {
            if (out_is_upper) *out_is_upper = 1;
            low_idx = idx + 1u;
        }
        size_t dlen = 0;
        return lotus_utf8_decode_cp(kLotusCharsetTable[low_idx].utf8_nfc, &dlen);
    }
    return cp;
}

static inline uint32_t lotus_fnv1a_exact(const char *s) {
    uint32_t h = 2166136261u;
    if (!s) return h;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= (uint32_t)(*p);
        h *= 16777619u;
    }
    return h;
}

static inline uint32_t lotus_fnv1a_ci_utf8(const char *s) {
    uint32_t h = 2166136261u;
    if (!s) return h;
    while (*s) {
        size_t clen = 0;
        uint32_t cp = lotus_cp_tolower_vn(lotus_utf8_decode_cp(s, &clen), NULL);
        h ^= (cp & 0xFFu);
        h *= 16777619u;
        h ^= ((cp >> 8) & 0xFFu);
        h *= 16777619u;
        h ^= ((cp >> 16) & 0xFFu);
        h *= 16777619u;
        s += (clen > 0) ? clen : 1u;
    }
    return h;
}

static inline void lotus_macro_table_rebuild_index(LotusMacroTable *table) {
    if (!table) return;
    if (table->count > LOTUS_MAX_MACROS) {
        table->count = LOTUS_MAX_MACROS;
    }
    for (size_t b = 0; b < LOTUS_MACRO_HASH_BUCKETS; b++) {
        table->exact_buckets[b] = -1;
        table->ci_buckets[b] = -1;
    }
    for (size_t i = 0; i < LOTUS_MAX_MACROS; i++) {
        table->exact_next[i] = -1;
        table->ci_next[i] = -1;
    }
    for (size_t idx = table->count; idx > 0; idx--) {
        size_t i = idx - 1u;
        uint32_t eb = lotus_fnv1a_exact(table->entries[i].key) & (LOTUS_MACRO_HASH_BUCKETS - 1u);
        uint32_t cb = lotus_fnv1a_ci_utf8(table->entries[i].key) & (LOTUS_MACRO_HASH_BUCKETS - 1u);
        table->exact_next[i] = table->exact_buckets[eb];
        table->exact_buckets[eb] = (int16_t)i;
        table->ci_next[i] = table->ci_buckets[cb];
        table->ci_buckets[cb] = (int16_t)i;
    }
    table->indexed_count = table->count;
    table->index_magic = LOTUS_MACRO_INDEX_MAGIC;
}

static inline void lotus_macro_table_load(LotusMacroTable *table, const char *filepath) {
    if (!table) return;
    table->count = 0;
    table->index_magic = 0;
    table->indexed_count = 0;
    if (!filepath) return;
    FILE *fp = lotus_fopen_utf8(filepath, "r");
    if (!fp) return;

    char line[512];
    int first_line = 1;
    size_t total_bytes = 0;
    size_t line_count = 0;
    while (line_count < 4096u && total_bytes < (256u * 1024u) &&
           (memset(line, 0, sizeof(line)), fgets(line, sizeof(line), fp))) {
        line_count++;
        /* Guard against embedded NUL or overlong lines (> 511 bytes) leaving stale line tail */
        if (memchr(line, '\n', sizeof(line)) == NULL && !feof(fp)) {
            int ch_drain;
            while ((ch_drain = fgetc(fp)) != EOF && ch_drain != '\n') {}
        }
        size_t len = strlen(line);
        total_bytes += len;
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        char *start = line;
        if (first_line) {
            first_line = 0;
            if ((unsigned char)start[0] == 0xEFu &&
                (unsigned char)start[1] == 0xBBu &&
                (unsigned char)start[2] == 0xBFu) {
                start += 3;
            }
        }
        while (*start == ' ' || *start == '\t') start++;
        if (start[0] == '\0' || start[0] == '#') continue;
        char *eq = strchr(start, '=');
        if (!eq || eq == start) continue;
        *eq = '\0';
        char *k_end = eq;
        while (k_end > start && (k_end[-1] == ' ' || k_end[-1] == '\t')) {
            *(--k_end) = '\0';
        }
        const char *k = start;
        const char *v = eq + 1;
        if (k[0] == '\0' || v[0] == '\0') continue;

        char safe_key[LOTUS_MACRO_KEY_MAX];
        lotus_utf8_copy_safe(safe_key, sizeof(safe_key), k, LOTUS_MACRO_KEY_MAX - 1);
        if (safe_key[0] == '\0') continue;

        /* Deduplicate exact keys (last entry wins) */
        size_t dst_idx = table->count;
        for (size_t i = 0; i < table->count; i++) {
            if (strcmp(table->entries[i].key, safe_key) == 0) {
                dst_idx = i;
                break;
            }
        }
        if (dst_idx == table->count) {
            if (table->count >= LOTUS_MAX_MACROS) continue;
            table->count++;
        }
        lotus_utf8_copy_safe(table->entries[dst_idx].key, LOTUS_MACRO_KEY_MAX, safe_key, LOTUS_MACRO_KEY_MAX - 1);
        lotus_utf8_copy_safe(table->entries[dst_idx].val, LOTUS_MACRO_VAL_MAX, v, LOTUS_MACRO_VAL_MAX - 1);
    }
    fclose(fp);
    lotus_macro_table_rebuild_index(table);
}

static inline int lotus_strcasecmp_ascii(const char *a, const char *b) {
    while (*a && *b) {
        size_t la = 0, lb = 0;
        uint32_t cpa = lotus_cp_tolower_vn(lotus_utf8_decode_cp(a, &la), NULL);
        uint32_t cpb = lotus_cp_tolower_vn(lotus_utf8_decode_cp(b, &lb), NULL);
        if (cpa != cpb) return (cpa < cpb) ? -1 : 1;
        a += (la > 0) ? la : 1u;
        b += (lb > 0) ? lb : 1u;
    }
    return (*a == *b) ? 0 : (*a ? 1 : -1);
}

static inline int lotus_is_all_upper_ascii(const char *s) {
    if (!s || !*s) return 0;
    int has_upper = 0;
    size_t letter_count = 0;
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    while (*s) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(s, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            if (cp >= 'a' && cp <= 'z') return 0;
            if (cp >= 'A' && cp <= 'Z') {
                has_upper = 1;
                letter_count++;
            }
        } else {
            size_t idx = lotus_charset_table_index_cp(cp);
            if (idx < table_len) {
                if ((idx >= 16u && idx < 32u) || (idx >= 32u && (idx % 2u == 1u))) {
                    return 0; /* Vietnamese lowercase letter */
                }
                has_upper = 1;
                letter_count++;
            }
        }
        s += clen;
    }
    return (has_upper && letter_count > 1) ? 1 : 0;
}

static inline void lotus_utf8_toupper(const char *src, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!src) return;
    size_t len = 0;
    const char *p = src;
    const size_t table_len = sizeof(kLotusCharsetTable) / sizeof(kLotusCharsetTable[0]);
    while (*p && len + 1 < out_cap) {
        size_t clen = 0;
        uint32_t cp = lotus_utf8_decode_cp(p, &clen);
        if (clen == 0) break;
        if (clen == 1 && cp < 0x80u) {
            char c = *p++;
            out[len++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
            continue;
        }
        const char *upper_rep = NULL;
        size_t i = lotus_charset_table_index_cp(cp);
        if (i < table_len) {
            if (i >= 16 && i < 32) {
                upper_rep = kLotusCharsetTable[i - 16].utf8_nfc;
            } else if (i >= 32 && (i % 2 == 1)) {
                upper_rep = kLotusCharsetTable[i - 1].utf8_nfc;
            }
        }
        if (upper_rep) {
            size_t ulen = strlen(upper_rep);
            if (len + ulen >= out_cap) break;
            memcpy(out + len, upper_rep, ulen);
            len += ulen;
        } else {
            if (len + clen >= out_cap) break;
            for (size_t k = 0; k < clen && p[k]; k++) {
                out[len++] = p[k];
            }
        }
        p += clen;
    }
    out[len] = '\0';
}

static inline void lotus_utf8_capitalize_first(const char *src, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    out[0] = '\0';
    if (!src || !*src) return;
    size_t clen = 0;
    lotus_utf8_decode_cp(src, &clen);
    if (clen == 0) clen = 1;
    char first_ch[8] = {0};
    char first_up[8] = {0};
    size_t actual_len = 0;
    for (size_t k = 0; k < clen && src[k] && k < 7; k++) {
        first_ch[k] = src[k];
        actual_len++;
    }
    lotus_utf8_toupper(first_ch, first_up, sizeof(first_up));
    size_t up_len = strlen(first_up);
    if (up_len >= out_cap) {
        lotus_utf8_copy_safe(out, out_cap, first_up, up_len);
        return;
    }
    memcpy(out, first_up, up_len);
    lotus_utf8_copy_safe(out + up_len, out_cap - up_len, src + actual_len, strlen(src + actual_len));
}

static inline int lotus_macro_lookup_ex(const LotusMacroTable *table, const char *word, int auto_capitalize, char *out_buf, size_t out_cap) {
    if (!table || !word || word[0] == '\0' || !out_buf || out_cap == 0) return 0;
    const int has_index = (table->index_magic == LOTUS_MACRO_INDEX_MAGIC &&
                           table->indexed_count == table->count &&
                           table->count <= LOTUS_MAX_MACROS);

    /* 1. Exact match first */
    if (has_index) {
        uint32_t eb = lotus_fnv1a_exact(word) & (LOTUS_MACRO_HASH_BUCKETS - 1u);
        for (int16_t idx = table->exact_buckets[eb]; idx >= 0 && (size_t)idx < table->count; idx = table->exact_next[idx]) {
            if (strcmp(table->entries[idx].key, word) == 0) {
                lotus_utf8_copy_safe(out_buf, out_cap, table->entries[idx].val, strlen(table->entries[idx].val));
                return 1;
            }
        }
    } else {
        for (size_t i = 0; i < table->count; i++) {
            if (strcmp(table->entries[i].key, word) == 0) {
                lotus_utf8_copy_safe(out_buf, out_cap, table->entries[i].val, strlen(table->entries[i].val));
                return 1;
            }
        }
    }

    if (!auto_capitalize) {
        return 0;
    }

    /* 2. Case-insensitive match (UTF-8 aware for Vietnamese keys like đc / Đc / Cđ) */
    size_t first_len = 0;
    int first_is_upper = 0;
    lotus_cp_tolower_vn(lotus_utf8_decode_cp(word, &first_len), &first_is_upper);

    int matched_idx = -1;
    if (has_index) {
        uint32_t cb = lotus_fnv1a_ci_utf8(word) & (LOTUS_MACRO_HASH_BUCKETS - 1u);
        for (int16_t idx = table->ci_buckets[cb]; idx >= 0 && (size_t)idx < table->count; idx = table->ci_next[idx]) {
            if (lotus_strcasecmp_ascii(table->entries[idx].key, word) == 0) {
                matched_idx = (int)idx;
                break;
            }
        }
    } else {
        for (size_t i = 0; i < table->count; i++) {
            if (lotus_strcasecmp_ascii(table->entries[i].key, word) == 0) {
                matched_idx = (int)i;
                break;
            }
        }
    }

    if (matched_idx >= 0) {
        const char *val = table->entries[matched_idx].val;
        if (lotus_is_all_upper_ascii(word)) {
            lotus_utf8_toupper(val, out_buf, out_cap);
        } else if (first_is_upper) {
            lotus_utf8_capitalize_first(val, out_buf, out_cap);
        } else {
            lotus_utf8_copy_safe(out_buf, out_cap, val, strlen(val));
        }
        return 1;
    }
    return 0;
}

static inline int lotus_macro_lookup(const LotusMacroTable *table, const char *word, char *out_buf, size_t out_cap) {
    return lotus_macro_lookup_ex(table, word, 1, out_buf, out_cap);
}

#endif /* LOTUS_CHARSET_H */
