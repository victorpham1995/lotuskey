#ifndef LOTUSKEY_WIN_TRAY_ICONS_H
#define LOTUSKEY_WIN_TRAY_ICONS_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "lotus_theme.h"
#include "win_config.h"

namespace Gdiplus {
class Graphics;
}

namespace lotus::win {

/// Application icon resource ID matching IDI_APP_ICON in resources/lotuskey.rc.
inline constexpr int kIdAppIcon = 101;

/// All LotusKey tray icon styles (maps both config values and visual presets).
enum class TrayIconStyle {
    FlagUs = 0,   ///< "flag" + "us": Keycap VN Flag (VI) / Keycap US Flag (EN)
    FlagUk = 1,   ///< "flag" + "uk": Keycap VN Flag (VI) / Keycap UK Flag (EN)
    Badge = 2,    ///< "badge": Rounded V / E badge
    Lotus = 3,    ///< "lotus": 5-petal Lotus flower + V / E
    Minimal = 4,  ///< "symbolic" / "minimal": Hollow monochrome frame + V / E
    Shield = 5,   ///< "shield": Clean geometric shield badge + V / E
    Monogram = 6, ///< "monogram": Clean Monogram L·K brand mark
    FlagE = 7     ///< "flag" + "e" / "flag-e": Keycap VN Flag (VI) / Neutral monochrome E keycap (EN)
};

/// Parameters controlling vector rendering of a LotusKey tray icon.
struct TrayIconSpec {
    TrayIconStyle style = TrayIconStyle::FlagUs;
    bool enabled = true;                  ///< true = Vietnamese (VI), false = English (EN)
    int size_px = 16;                     ///< Target square pixel size (16, 20, 24, 32, ...)
    bool is_dark_taskbar = true;          ///< SystemUsesLightTheme == 0
    bool tint_badge_icon = false;         ///< Tint with adaptive accent color
    uint32_t accent_solid_rgb = LOTUS_THEME_BRAND_RGB;
    uint32_t accent_fg_rgb = 0xFFFFFFu;
    uint32_t accent_text_rgb = LOTUS_THEME_BRAND_RGB;
};

/// RAII ref-counted GDI+ runtime lifetime guard.
class GdiplusSession {
public:
    GdiplusSession();
    ~GdiplusSession();

    GdiplusSession(const GdiplusSession&) = delete;
    GdiplusSession& operator=(const GdiplusSession&) = delete;

    bool active() const { return active_; }

private:
    bool active_ = false;
};

/// Parses WinConfig `icon_style` + `flag_variant` (and aliases like "flag-us", "flag-uk", "flag-e", "monogram", "minimal", "shield").
TrayIconStyle parse_tray_icon_style(const std::string& style_str, const std::string& flag_variant = "us");

/// Canonical lowercase style identifier ("flag-us", "flag-uk", "flag-e", "monogram", "badge", "lotus", "symbolic", "shield").
const char* tray_icon_style_key(TrayIconStyle style);

/// Builds a TrayIconSpec from active WinConfig and resolved tray LotusThemeTokens.
TrayIconSpec make_tray_icon_spec(const WinConfig& cfg, const LotusThemeTokens& tray_tokens, int size_px);

/// Resolves Windows small tray icon size (16 at 96 DPI, 20 at 120, 24 at 144, 32 at 192).
int tray_icon_size_for_dpi(UINT dpi);

/// Draws the cleaned Monogram L·K brand mark (viewBox 0..24 coordinate geometry, no curved arc above L).
void draw_brand_monogram_lk(
    Gdiplus::Graphics& graphics,
    float x,
    float y,
    float size,
    uint32_t stem_rgb,
    uint32_t accent_rgb,
    bool enabled
);

/// Renders a fresh 32-bit ARGB HICON of the cleaned Monogram L·K brand logo tile. Caller owns the HICON and must call DestroyIcon().
HICON render_brand_logo_icon(int size_px, bool is_dark, uint32_t accent_rgb, bool enabled = true);

/// Draws the antialiased vector tray icon into an existing GDI+ Graphics surface at (x, y, size, size).
void draw_tray_icon(Gdiplus::Graphics& graphics, float x, float y, float size, const TrayIconSpec& spec);

/// Renders a fresh 32-bit ARGB HICON for `spec`. Caller owns the HICON and must call DestroyIcon().
HICON render_tray_icon(const TrayIconSpec& spec);

/// Renders the icon into a top-down 0xAARRGGBB pixel buffer (size_px * size_px) for inspection/tests.
bool render_tray_icon_pixels(const TrayIconSpec& spec, std::vector<uint32_t>& out_argb);

/// Extracts top-down 0xAARRGGBB pixels and dimensions from an existing HICON without leaking GDI objects.
bool extract_hicon_argb_pixels(HICON icon, int& out_w, int& out_h, std::vector<uint32_t>& out_argb);

/// Cache managing HICON lifetimes safely across style/DPI/theme updates.
class TrayIconCache {
public:
    TrayIconCache() = default;
    ~TrayIconCache();

    TrayIconCache(const TrayIconCache&) = delete;
    TrayIconCache& operator=(const TrayIconCache&) = delete;

    /// Returns a cached HICON (owned by cache; do NOT call DestroyIcon on it).
    HICON get_or_create(const TrayIconSpec& spec);

    /// Destroys all cached HICON handles.
    void clear();

    size_t size() const { return cache_.size(); }

private:
    struct CacheKey {
        int style = 0;
        bool enabled = true;
        int size_px = 16;
        bool is_dark_taskbar = true;
        bool tint_badge_icon = false;
        uint32_t accent_solid_rgb = 0;
        uint32_t accent_fg_rgb = 0;
        uint32_t accent_text_rgb = 0;

        bool operator<(const CacheKey& other) const;
    };

    struct CacheEntry {
        HICON icon = nullptr;
        uint64_t last_used = 0;
    };

    GdiplusSession gdiplus_;
    std::map<CacheKey, CacheEntry> cache_;
    uint64_t lru_clock_ = 0;
    HICON last_icon_ = nullptr;
};

} // namespace lotus::win

#endif // LOTUSKEY_WIN_TRAY_ICONS_H
