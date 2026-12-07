#include "tray_icons.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <tuple>

namespace lotus::win {

namespace {

std::string ascii_lower(std::string s) {
    for (char& ch : s) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return s;
}

std::mutex g_gdiplus_mutex;
ULONG_PTR g_gdiplus_token = 0;
int g_gdiplus_refcount = 0;

bool acquire_gdiplus() {
    std::lock_guard<std::mutex> lock(g_gdiplus_mutex);
    if (g_gdiplus_refcount == 0) {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&g_gdiplus_token, &input, nullptr) != Gdiplus::Ok) {
            g_gdiplus_token = 0;
            return false;
        }
    }
    ++g_gdiplus_refcount;
    return true;
}

void release_gdiplus() {
    std::lock_guard<std::mutex> lock(g_gdiplus_mutex);
    if (g_gdiplus_refcount > 0) {
        --g_gdiplus_refcount;
        if (g_gdiplus_refcount == 0 && g_gdiplus_token != 0) {
            Gdiplus::GdiplusShutdown(g_gdiplus_token);
            g_gdiplus_token = 0;
        }
    }
}

struct ScopedGdiplusGuard {
    bool ok = false;
    ScopedGdiplusGuard() : ok(acquire_gdiplus()) {}
    ~ScopedGdiplusGuard() {
        if (ok) release_gdiplus();
    }
};

Gdiplus::Color gdip_color(uint32_t rgb, uint8_t alpha = 255) {
    return Gdiplus::Color(
        alpha,
        static_cast<BYTE>(LOTUS_COLOR_R(rgb)),
        static_cast<BYTE>(LOTUS_COLOR_G(rgb)),
        static_cast<BYTE>(LOTUS_COLOR_B(rgb))
    );
}

void add_rounded_rect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float max_r = std::min(w, h) * 0.5f;
    float radius = std::max(0.0f, std::min(r, max_r));
    if (radius <= 0.01f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    float d = radius * 2.0f;
    path.StartFigure();
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void add_shield_path(Gdiplus::GraphicsPath& path, float x, float y, float s) {
    auto px = [&](float u) { return x + u * s; };
    auto py = [&](float v) { return y + v * s; };

    path.StartFigure();
    path.AddLine(px(10.0f), py(9.0f), px(32.0f), py(4.5f));
    path.AddLine(px(32.0f), py(4.5f), px(54.0f), py(9.0f));
    path.AddLine(px(54.0f), py(9.0f), px(54.0f), py(29.0f));
    path.AddBezier(
        px(54.0f), py(29.0f),
        px(54.0f), py(43.5f),
        px(42.5f), py(53.5f),
        px(32.0f), py(59.0f)
    );
    path.AddBezier(
        px(32.0f), py(59.0f),
        px(21.5f), py(53.5f),
        px(10.0f), py(43.5f),
        px(10.0f), py(29.0f)
    );
    path.CloseFigure();
}

void draw_polygon_scaled(
    Gdiplus::Graphics& g,
    const Gdiplus::Brush& brush,
    const float (*pts)[2],
    size_t count,
    float ox,
    float oy,
    float s
) {
    std::vector<Gdiplus::PointF> gpts(count);
    for (size_t i = 0; i < count; ++i) {
        gpts[i] = Gdiplus::PointF(ox + pts[i][0] * s, oy + pts[i][1] * s);
    }
    g.FillPolygon(&brush, gpts.data(), static_cast<INT>(count));
}

void draw_letter_v(Gdiplus::Graphics& g, uint32_t rgb, uint8_t alpha, float ox, float oy, float s, bool compact = false) {
    Gdiplus::SolidBrush brush(gdip_color(rgb, alpha));
    if (compact) {
        // Used inside shield/minimal frames
        static constexpr float kPts[][2] = {
            { 19.0f, 18.0f }, { 26.5f, 18.0f }, { 32.0f, 37.5f },
            { 37.5f, 18.0f }, { 45.0f, 18.0f }, { 35.5f, 47.0f },
            { 28.5f, 47.0f }
        };
        draw_polygon_scaled(g, brush, kPts, 7, ox, oy, s);
    } else {
        // Full bold V badge from assets/lotuskey-badge-vn.svg
        static constexpr float kPts[][2] = {
            { 16.0f, 14.0f }, { 24.5f, 14.0f }, { 32.0f, 38.5f },
            { 39.5f, 14.0f }, { 48.0f, 14.0f }, { 36.2f, 50.0f },
            { 27.8f, 50.0f }
        };
        draw_polygon_scaled(g, brush, kPts, 7, ox, oy, s);
    }
}

void draw_letter_e(Gdiplus::Graphics& g, uint32_t rgb, uint8_t alpha, float ox, float oy, float s, bool compact = false) {
    Gdiplus::SolidBrush brush(gdip_color(rgb, alpha));
    if (compact) {
        static constexpr float kPts[][2] = {
            { 21.5f, 18.0f }, { 43.0f, 18.0f }, { 43.0f, 24.0f },
            { 28.5f, 24.0f }, { 28.5f, 29.5f }, { 40.5f, 29.5f },
            { 40.5f, 35.0f }, { 28.5f, 35.0f }, { 28.5f, 41.0f },
            { 43.0f, 41.0f }, { 43.0f, 47.0f }, { 21.5f, 47.0f }
        };
        draw_polygon_scaled(g, brush, kPts, 12, ox, oy, s);
    } else {
        // Full bold E badge from assets/lotuskey-badge-en.svg
        static constexpr float kPts[][2] = {
            { 19.0f, 14.0f }, { 45.0f, 14.0f }, { 45.0f, 21.5f },
            { 27.0f, 21.5f }, { 27.0f, 28.2f }, { 42.5f, 28.2f },
            { 42.5f, 35.5f }, { 27.0f, 35.5f }, { 27.0f, 42.5f },
            { 45.5f, 42.5f }, { 45.5f, 50.0f }, { 19.0f, 50.0f }
        };
        draw_polygon_scaled(g, brush, kPts, 12, ox, oy, s);
    }
}

void build_star_points(
    float ox,
    float oy,
    float u,
    float cx,
    float cy,
    float outer_r,
    float inner_r,
    Gdiplus::PointF out_pts[10]
) {
    static constexpr double kPi = 3.14159265358979323846;
    for (int i = 0; i < 10; ++i) {
        const double angle = (-kPi * 0.5) + static_cast<double>(i) * (kPi / 5.0);
        const float r = (i % 2 == 0) ? outer_r : inner_r;
        out_pts[i] = Gdiplus::PointF(
            ox + (cx + r * static_cast<float>(std::cos(angle))) * u,
            oy + (cy + r * static_cast<float>(std::sin(angle))) * u
        );
    }
}

void draw_keycap_rim(
    Gdiplus::Graphics& g,
    float ox,
    float oy,
    float u,
    uint32_t default_rgb,
    uint8_t default_alpha,
    const TrayIconSpec& spec
) {
    Gdiplus::GraphicsPath rim;
    add_rounded_rect(rim, ox + 2.5f * u, oy + 2.5f * u, 19.0f * u, 19.0f * u, 5.0f * u);
    if (spec.tint_badge_icon) {
        Gdiplus::Pen rim_pen(gdip_color(spec.accent_solid_rgb, 240), std::max(1.25f, 1.4f * u));
        g.DrawPath(&rim_pen, &rim);
    } else {
        Gdiplus::Pen rim_pen(gdip_color(default_rgb, default_alpha), std::max(1.0f, 0.9f * u));
        g.DrawPath(&rim_pen, &rim);
    }
}

void draw_flag_vn(Gdiplus::Graphics& g, float ox, float oy, float size, const TrayIconSpec& spec) {
    const float u = size / 24.0f;
    Gdiplus::GraphicsPath bg;
    add_rounded_rect(bg, ox + 2.0f * u, oy + 2.0f * u, 20.0f * u, 20.0f * u, 5.5f * u);
    Gdiplus::SolidBrush red_brush(gdip_color(0xDA251Du));
    g.FillPath(&red_brush, &bg);

    // Centered 5-pointed yellow star (#FFCD00, cy=12.2, outerR=5.5, innerR=2.12 on 24x24 grid)
    Gdiplus::PointF star_pts[10]{};
    build_star_points(ox, oy, u, 12.0f, 12.2f, 5.5f, 2.12f, star_pts);
    Gdiplus::SolidBrush star_brush(gdip_color(0xFFCD00u));
    g.FillPolygon(&star_brush, star_pts, 10);

    draw_keycap_rim(g, ox, oy, u, 0xFFFFFFu, 41, spec);
}

void draw_flag_us(Gdiplus::Graphics& g, float ox, float oy, float size, const TrayIconSpec& spec) {
    const float u = size / 24.0f;
    Gdiplus::GraphicsPath clip_path;
    add_rounded_rect(clip_path, ox + 2.0f * u, oy + 2.0f * u, 20.0f * u, 20.0f * u, 5.5f * u);

    Gdiplus::GraphicsState saved = g.Save();
    g.SetClip(&clip_path);

    Gdiplus::SolidBrush white_brush(gdip_color(0xFFFFFFu));
    g.FillRectangle(&white_brush, ox + 2.0f * u, oy + 2.0f * u, 20.0f * u, 20.0f * u);

    Gdiplus::SolidBrush stripe_brush(gdip_color(0xB22234u));
    const float stripe_h = 20.0f / 7.0f;
    for (int i = 0; i < 7; i += 2) {
        g.FillRectangle(
            &stripe_brush,
            ox + 2.0f * u,
            oy + (2.0f + static_cast<float>(i) * stripe_h) * u,
            20.0f * u,
            (stripe_h + 0.08f) * u
        );
    }

    const float canton_w = 10.0f;
    const float canton_h = stripe_h * 4.0f;
    Gdiplus::SolidBrush canton_brush(gdip_color(0x3C3B6Eu));
    g.FillRectangle(&canton_brush, ox + 2.0f * u, oy + 2.0f * u, canton_w * u, canton_h * u);

    Gdiplus::PointF star_pts[10]{};
    build_star_points(ox, oy, u, 2.0f + canton_w * 0.49f, 2.0f + canton_h * 0.5f, 2.5f, 1.0f, star_pts);
    Gdiplus::SolidBrush star_brush(gdip_color(0xFFFFFFu, 235));
    g.FillPolygon(&star_brush, star_pts, 10);

    g.Restore(saved);

    draw_keycap_rim(g, ox, oy, u, 0x000000u, 46, spec);
}

void draw_flag_uk(Gdiplus::Graphics& g, float ox, float oy, float size, const TrayIconSpec& spec) {
    const float u = size / 24.0f;
    Gdiplus::GraphicsPath clip_path;
    add_rounded_rect(clip_path, ox + 2.0f * u, oy + 2.0f * u, 20.0f * u, 20.0f * u, 5.5f * u);

    Gdiplus::GraphicsState saved = g.Save();
    g.SetClip(&clip_path);

    Gdiplus::SolidBrush navy_brush(gdip_color(0x012169u));
    g.FillRectangle(&navy_brush, ox + 2.0f * u, oy + 2.0f * u, 20.0f * u, 20.0f * u);

    Gdiplus::Pen white_diag(gdip_color(0xFFFFFFu), std::max(2.0f, 3.8f * u));
    Gdiplus::Pen red_diag(gdip_color(0xC8102Eu), std::max(1.0f, 1.7f * u));
    g.DrawLine(&white_diag, ox + 2.0f * u, oy + 2.0f * u, ox + 22.0f * u, oy + 22.0f * u);
    g.DrawLine(&white_diag, ox + 22.0f * u, oy + 2.0f * u, ox + 2.0f * u, oy + 22.0f * u);
    g.DrawLine(&red_diag, ox + 2.0f * u, oy + 2.0f * u, ox + 22.0f * u, oy + 22.0f * u);
    g.DrawLine(&red_diag, ox + 22.0f * u, oy + 2.0f * u, ox + 2.0f * u, oy + 22.0f * u);

    Gdiplus::Pen white_cross(gdip_color(0xFFFFFFu), std::max(3.0f, 5.6f * u));
    Gdiplus::Pen red_cross(gdip_color(0xC8102Eu), std::max(1.6f, 3.0f * u));
    g.DrawLine(&white_cross, ox + 12.0f * u, oy + 2.0f * u, ox + 12.0f * u, oy + 22.0f * u);
    g.DrawLine(&white_cross, ox + 2.0f * u, oy + 12.0f * u, ox + 22.0f * u, oy + 12.0f * u);
    g.DrawLine(&red_cross, ox + 12.0f * u, oy + 2.0f * u, ox + 12.0f * u, oy + 22.0f * u);
    g.DrawLine(&red_cross, ox + 2.0f * u, oy + 12.0f * u, ox + 22.0f * u, oy + 12.0f * u);

    g.Restore(saved);

    draw_keycap_rim(g, ox, oy, u, 0xFFFFFFu, 41, spec);
}

void draw_flag_e(Gdiplus::Graphics& g, float ox, float oy, float size) {
    const float u = size / 24.0f;
    const uint32_t muted_rgb = 0x71717Au;

    Gdiplus::GraphicsPath frame;
    add_rounded_rect(frame, ox + 2.5f * u, oy + 2.5f * u, 19.0f * u, 19.0f * u, 5.0f * u);
    Gdiplus::Pen frame_pen(gdip_color(muted_rgb), std::max(1.1f, 1.6f * u));
    frame_pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&frame_pen, &frame);

    Gdiplus::GraphicsPath e_path;
    const Gdiplus::PointF e_pts[4] = {
        { ox + 15.0f * u, oy + 7.6f * u },
        { ox + 9.2f * u,  oy + 7.6f * u },
        { ox + 9.2f * u,  oy + 16.4f * u },
        { ox + 15.0f * u, oy + 16.4f * u }
    };
    e_path.AddLines(e_pts, 4);

    Gdiplus::Pen letter_pen(gdip_color(muted_rgb), std::max(1.2f, 2.0f * u));
    letter_pen.SetStartCap(Gdiplus::LineCapRound);
    letter_pen.SetEndCap(Gdiplus::LineCapRound);
    letter_pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&letter_pen, &e_path);
    g.DrawLine(&letter_pen, ox + 9.2f * u, oy + 12.0f * u, ox + 14.1f * u, oy + 12.0f * u);
}

void draw_brand_logo_tile(
    Gdiplus::Graphics& g,
    float ox,
    float oy,
    float size,
    bool is_dark,
    uint32_t accent_rgb,
    bool enabled
) {
    const float u = size / 24.0f;
    const uint32_t tile_bg = is_dark ? 0x121214u : 0xFFFFFFu;
    const Gdiplus::Color tile_border = is_dark
        ? gdip_color(0xFFFFFFu, 38)
        : gdip_color(0x18181Bu, 41);
    const uint32_t stem_rgb = is_dark ? 0xF4F4F5u : 0x18181Bu;

    Gdiplus::GraphicsPath tile;
    add_rounded_rect(tile, ox + 1.8f * u, oy + 1.8f * u, 20.4f * u, 20.4f * u, 5.5f * u);
    Gdiplus::SolidBrush fill(gdip_color(tile_bg));
    g.FillPath(&fill, &tile);

    Gdiplus::Pen border_pen(tile_border, std::max(1.0f, 1.2f * u));
    g.DrawPath(&border_pen, &tile);

    draw_brand_monogram_lk(
        g,
        ox + 0.08f * size,
        oy + 0.08f * size,
        size * 0.84f,
        stem_rgb,
        accent_rgb,
        enabled
    );
}

void draw_badge(Gdiplus::Graphics& g, float ox, float oy, float s, const TrayIconSpec& spec) {
    Gdiplus::GraphicsPath tile;
    add_rounded_rect(tile, ox + 4.0f * s, oy + 4.0f * s, 56.0f * s, 56.0f * s, 12.0f * s);

    uint32_t bg = spec.enabled
        ? (spec.tint_badge_icon ? spec.accent_solid_rgb : LOTUS_THEME_BRAND_RGB)
        : (spec.tint_badge_icon ? 0x475569u : 0x1976D2u);
    uint32_t fg = spec.enabled
        ? (spec.tint_badge_icon ? spec.accent_fg_rgb : 0xFFFFFFu)
        : 0xFFFFFFu;

    Gdiplus::SolidBrush fill(gdip_color(bg));
    g.FillPath(&fill, &tile);

    Gdiplus::GraphicsPath rim;
    add_rounded_rect(rim, ox + 4.75f * s, oy + 4.75f * s, 54.5f * s, 54.5f * s, 11.25f * s);
    Gdiplus::Pen rim_pen(gdip_color(0xFFFFFFu, 56), std::max(1.0f, 1.5f * s));
    g.DrawPath(&rim_pen, &rim);

    if (spec.enabled) {
        draw_letter_v(g, fg, 255, ox, oy, s, false);
    } else {
        draw_letter_e(g, fg, 255, ox, oy, s, false);
    }
}

void add_petal_pair(
    Gdiplus::Graphics& g,
    const Gdiplus::Brush& brush,
    float ox,
    float oy,
    float s,
    float x0, float y0,
    float c1x, float c1y, float c2x, float c2y, float x1, float y1,
    float c3x, float c3y, float c4x, float c4y
) {
    auto px = [&](float u) { return ox + u * s; };
    auto py = [&](float v) { return oy + v * s; };

    Gdiplus::GraphicsPath p;
    p.StartFigure();
    p.AddBezier(px(x0), py(y0), px(c1x), py(c1y), px(c2x), py(c2y), px(x1), py(y1));
    p.AddBezier(px(x1), py(y1), px(c3x), py(c3y), px(c4x), py(c4y), px(x0), py(y0));
    p.CloseFigure();
    g.FillPath(&brush, &p);
}

void draw_lotus(Gdiplus::Graphics& g, float ox, float oy, float s, const TrayIconSpec& spec) {
    Gdiplus::GraphicsPath tile;
    add_rounded_rect(tile, ox + 4.0f * s, oy + 4.0f * s, 56.0f * s, 56.0f * s, 14.0f * s);

    uint32_t bg = spec.enabled
        ? (spec.tint_badge_icon ? spec.accent_solid_rgb : LOTUS_THEME_BRAND_RGB)
        : 0x455A64u;
    Gdiplus::SolidBrush bg_brush(gdip_color(bg));
    g.FillPath(&bg_brush, &tile);

    // Petal palette
    Gdiplus::Color outer_c = spec.enabled
        ? (spec.tint_badge_icon ? gdip_color(spec.accent_fg_rgb, 165) : gdip_color(0xF48FB1u))
        : gdip_color(0x78909Cu);
    Gdiplus::Color inner_c = spec.enabled
        ? (spec.tint_badge_icon ? gdip_color(spec.accent_fg_rgb, 212) : gdip_color(0xF8BBD0u))
        : gdip_color(0x90A4AEu);
    Gdiplus::Color center_c = spec.enabled
        ? (spec.tint_badge_icon ? gdip_color(spec.accent_fg_rgb, 255) : gdip_color(0xFFFFFFu))
        : gdip_color(0xCFD8DCu);

    Gdiplus::SolidBrush outer_b(outer_c);
    Gdiplus::SolidBrush inner_b(inner_c);
    Gdiplus::SolidBrush center_b(center_c);

    // Outer left & right petals
    add_petal_pair(g, outer_b, ox, oy, s, 29.0f, 42.0f, 14.0f, 40.0f, 9.0f, 30.0f, 12.0f, 22.0f, 18.0f, 24.0f, 24.0f, 32.0f);
    add_petal_pair(g, outer_b, ox, oy, s, 35.0f, 42.0f, 50.0f, 40.0f, 55.0f, 30.0f, 52.0f, 22.0f, 46.0f, 24.0f, 40.0f, 32.0f);

    // Inner left & right petals
    add_petal_pair(g, inner_b, ox, oy, s, 30.0f, 42.0f, 18.0f, 36.0f, 15.0f, 24.0f, 19.0f, 15.0f, 24.0f, 20.0f, 27.0f, 30.0f);
    add_petal_pair(g, inner_b, ox, oy, s, 34.0f, 42.0f, 46.0f, 36.0f, 49.0f, 24.0f, 45.0f, 15.0f, 40.0f, 20.0f, 37.0f, 30.0f);

    // Center petal
    add_petal_pair(g, center_b, ox, oy, s, 32.0f, 9.0f, 24.0f, 19.0f, 23.0f, 32.0f, 32.0f, 43.0f, 41.0f, 32.0f, 40.0f, 19.0f);

    if (spec.enabled) {
        Gdiplus::SolidBrush v_brush(gdip_color(0xFFD600u));
        static constexpr float kRibbonV[][2] = {
            { 25.0f, 45.5f }, { 29.0f, 45.5f }, { 32.0f, 53.5f },
            { 35.0f, 45.5f }, { 39.0f, 45.5f }, { 34.0f, 57.5f },
            { 30.0f, 57.5f }
        };
        draw_polygon_scaled(g, v_brush, kRibbonV, 7, ox, oy, s);
    } else {
        Gdiplus::SolidBrush e_brush(gdip_color(0xECEFF1u));
        static constexpr float kRibbonE[][2] = {
            { 27.0f, 45.5f }, { 37.0f, 45.5f }, { 37.0f, 48.0f },
            { 30.2f, 48.0f }, { 30.2f, 50.2f }, { 35.8f, 50.2f },
            { 35.8f, 52.6f }, { 30.2f, 52.6f }, { 30.2f, 54.8f },
            { 37.0f, 54.8f }, { 37.0f, 57.5f }, { 27.0f, 57.5f }
        };
        draw_polygon_scaled(g, e_brush, kRibbonE, 12, ox, oy, s);
    }
}

void draw_minimal(Gdiplus::Graphics& g, float ox, float oy, float s, const TrayIconSpec& spec) {
    uint32_t stroke_rgb = 0;
    uint8_t alpha = 255;

    if (spec.tint_badge_icon) {
        stroke_rgb = spec.enabled ? spec.accent_text_rgb : (spec.is_dark_taskbar ? 0x94A3B8u : 0x64748Bu);
        alpha = spec.enabled ? 255 : 210;
    } else if (spec.is_dark_taskbar) {
        stroke_rgb = spec.enabled ? 0xF1F5F9u : 0x94A3B8u;
        alpha = spec.enabled ? 255 : 210;
    } else {
        stroke_rgb = spec.enabled ? 0x1E293Bu : 0x64748Bu;
        alpha = spec.enabled ? 255 : 210;
    }

    // Hollow outer rounded frame (interior stays transparent)
    Gdiplus::GraphicsPath frame;
    add_rounded_rect(frame, ox + 6.5f * s, oy + 6.5f * s, 51.0f * s, 51.0f * s, 12.0f * s);
    Gdiplus::Pen pen(gdip_color(stroke_rgb, alpha), std::max(1.5f, 5.2f * s));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&pen, &frame);

    if (spec.enabled) {
        draw_letter_v(g, stroke_rgb, alpha, ox, oy, s, true);
    } else {
        draw_letter_e(g, stroke_rgb, alpha, ox, oy, s, true);
    }
}

void draw_shield(Gdiplus::Graphics& g, float ox, float oy, float s, const TrayIconSpec& spec) {
    Gdiplus::GraphicsPath shield;
    add_shield_path(shield, ox, oy, s);

    uint32_t bg = spec.enabled
        ? (spec.tint_badge_icon ? spec.accent_solid_rgb : LOTUS_THEME_BRAND_RGB)
        : (spec.tint_badge_icon ? 0x475569u : 0x334155u);
    uint32_t fg = spec.enabled
        ? (spec.tint_badge_icon ? spec.accent_fg_rgb : 0xFFFFFFu)
        : 0xFFFFFFu;

    Gdiplus::SolidBrush fill(gdip_color(bg));
    g.FillPath(&fill, &shield);

    Gdiplus::Pen rim_pen(gdip_color(0xFFFFFFu, 72), std::max(1.0f, 1.8f * s));
    rim_pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&rim_pen, &shield);

    if (spec.enabled) {
        draw_letter_v(g, fg, 255, ox, oy, s, true);
    } else {
        draw_letter_e(g, fg, 255, ox, oy, s, true);
    }
}

bool copy_bitmap_argb(Gdiplus::Bitmap& bmp, int w, int h, std::vector<uint32_t>& out_argb) {
    out_argb.clear();
    if (w <= 0 || h <= 0) return false;

    Gdiplus::BitmapData data{};
    Gdiplus::Rect rc(0, 0, w, h);
    if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) != Gdiplus::Ok) {
        return false;
    }

    out_argb.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    const auto* base = static_cast<const uint8_t*>(data.Scan0);
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = (data.Stride >= 0)
            ? (base + static_cast<size_t>(y) * static_cast<size_t>(data.Stride))
            : (base + static_cast<size_t>(h - 1 - y) * static_cast<size_t>(-data.Stride));
        std::memcpy(&out_argb[static_cast<size_t>(y) * static_cast<size_t>(w)],
                    row,
                    static_cast<size_t>(w) * sizeof(uint32_t));
    }

    bmp.UnlockBits(&data);
    return true;
}

} // namespace

GdiplusSession::GdiplusSession() {
    active_ = acquire_gdiplus();
}

GdiplusSession::~GdiplusSession() {
    if (active_) {
        release_gdiplus();
        active_ = false;
    }
}

TrayIconStyle parse_tray_icon_style(const std::string& style_str, const std::string& flag_variant) {
    std::string s = ascii_lower(style_str);
    std::string fv = ascii_lower(flag_variant);

    if (s == "flag-uk" || s == "flag_uk") return TrayIconStyle::FlagUk;
    if (s == "flag-us" || s == "flag_us") return TrayIconStyle::FlagUs;
    if (s == "flag-e" || s == "flag_e" || s == "flag-mono-e" || s == "mono-e") return TrayIconStyle::FlagE;
    if (s == "flag" || s == "vn-flag" || s == "vn_flag" || s == "keycap-vn") {
        if (fv == "uk") return TrayIconStyle::FlagUk;
        if (fv == "e" || fv == "mono-e" || fv == "neutral-e") return TrayIconStyle::FlagE;
        return TrayIconStyle::FlagUs;
    }
    if (s == "monogram" || s == "monogram-lk" || s == "monogram_lk" || s == "lk") {
        return TrayIconStyle::Monogram;
    }
    if (s == "badge") return TrayIconStyle::Badge;
    if (s == "lotus") return TrayIconStyle::Lotus;
    if (s == "symbolic" || s == "minimal" || s == "hollow") return TrayIconStyle::Minimal;
    if (s == "shield") return TrayIconStyle::Shield;
    if (fv == "uk") return TrayIconStyle::FlagUk;
    if (fv == "e" || fv == "mono-e" || fv == "neutral-e") return TrayIconStyle::FlagE;
    return TrayIconStyle::FlagUs;
}

const char* tray_icon_style_key(TrayIconStyle style) {
    switch (style) {
        case TrayIconStyle::FlagUs:   return "flag-us";
        case TrayIconStyle::FlagUk:   return "flag-uk";
        case TrayIconStyle::Badge:    return "badge";
        case TrayIconStyle::Lotus:    return "lotus";
        case TrayIconStyle::Minimal:  return "symbolic";
        case TrayIconStyle::Shield:   return "shield";
        case TrayIconStyle::Monogram: return "monogram";
        case TrayIconStyle::FlagE:    return "flag-e";
        default:                      return "flag-us";
    }
}

TrayIconSpec make_tray_icon_spec(const WinConfig& cfg, const LotusThemeTokens& tray_tokens, int size_px) {
    TrayIconSpec spec;
    spec.style = parse_tray_icon_style(cfg.icon_style, cfg.flag_variant);
    spec.enabled = cfg.enabled;
    spec.size_px = std::max(16, size_px);
    spec.is_dark_taskbar = tray_tokens.is_dark;
    spec.tint_badge_icon = cfg.theme.tint_badge_icon;
    spec.accent_solid_rgb = tray_tokens.accent_solid;
    spec.accent_fg_rgb = tray_tokens.accent_fg;
    spec.accent_text_rgb = tray_tokens.accent_text;
    return spec;
}

int tray_icon_size_for_dpi(UINT dpi) {
    if (dpi == 0) dpi = 96;
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using GetSysMetricsDpiFn = int(WINAPI*)(int, UINT);
        auto fn = reinterpret_cast<GetSysMetricsDpiFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "GetSystemMetricsForDpi"))
        );
        if (fn) {
            int metric = fn(SM_CXSMICON, dpi);
            if (metric >= 16) {
                return metric;
            }
        }
    }
    return std::max(16, MulDiv(16, static_cast<int>(dpi), 96));
}

void draw_brand_monogram_lk(
    Gdiplus::Graphics& graphics,
    float x,
    float y,
    float size,
    uint32_t stem_rgb,
    uint32_t accent_rgb,
    bool enabled
) {
    if (size <= 0.0f) return;

    Gdiplus::GraphicsState state = graphics.Save();
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    graphics.SetCompositingMode(Gdiplus::CompositingModeSourceOver);

    const float u = size / 24.0f;
    const uint32_t eff_stem = enabled ? stem_rgb : 0x71717Au;
    const uint32_t eff_accent = enabled ? accent_rgb : 0x71717Au;
    const float stroke = std::max(1.0f, 2.3f * u);

    // Clean straight-angle L stem (no curved top arc)
    Gdiplus::GraphicsPath l_path;
    const Gdiplus::PointF l_pts[3] = {
        { x + 5.5f * u,  y + 5.0f * u },
        { x + 5.5f * u,  y + 18.5f * u },
        { x + 11.0f * u, y + 18.5f * u }
    };
    l_path.AddLines(l_pts, 3);
    Gdiplus::Pen stem_pen(gdip_color(eff_stem), stroke);
    stem_pen.SetStartCap(Gdiplus::LineCapRound);
    stem_pen.SetEndCap(Gdiplus::LineCapRound);
    stem_pen.SetLineJoin(Gdiplus::LineJoinRound);
    graphics.DrawPath(&stem_pen, &l_path);

    // Two crisp 45-degree K arms
    Gdiplus::Pen accent_pen(gdip_color(eff_accent), stroke);
    accent_pen.SetStartCap(Gdiplus::LineCapRound);
    accent_pen.SetEndCap(Gdiplus::LineCapRound);
    graphics.DrawLine(&accent_pen, x + 11.8f * u, y + 12.2f * u, x + 18.0f * u, y + 5.2f * u);
    graphics.DrawLine(&accent_pen, x + 12.0f * u, y + 12.2f * u, x + 18.4f * u, y + 18.6f * u);

    // Center diamond fill
    const Gdiplus::PointF diamond[4] = {
        { x + 14.8f * u, y + 9.4f * u },
        { x + 17.0f * u, y + 12.0f * u },
        { x + 14.8f * u, y + 14.6f * u },
        { x + 12.6f * u, y + 12.0f * u }
    };
    Gdiplus::SolidBrush accent_brush(gdip_color(eff_accent));
    graphics.FillPolygon(&accent_brush, diamond, 4);

    graphics.Restore(state);
}

HICON render_brand_logo_icon(int size_px, bool is_dark, uint32_t accent_rgb, bool enabled) {
    ScopedGdiplusGuard guard;
    if (!guard.ok) return nullptr;

    const int sz = std::max(16, size_px);
    Gdiplus::Bitmap bmp(sz, sz, PixelFormat32bppARGB);
    if (bmp.GetLastStatus() != Gdiplus::Ok) {
        return nullptr;
    }

    {
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        draw_brand_logo_tile(g, 0.0f, 0.0f, static_cast<float>(sz), is_dark, accent_rgb, enabled);
    }

    HICON hicon = nullptr;
    if (bmp.GetHICON(&hicon) != Gdiplus::Ok) {
        return nullptr;
    }
    return hicon;
}

void draw_tray_icon(Gdiplus::Graphics& graphics, float x, float y, float size, const TrayIconSpec& spec) {
    if (size <= 0.0f) return;

    Gdiplus::GraphicsState state = graphics.Save();
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    graphics.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    float s = size / 64.0f;
    switch (spec.style) {
        case TrayIconStyle::FlagUs:
            if (spec.enabled) draw_flag_vn(graphics, x, y, size, spec);
            else draw_flag_us(graphics, x, y, size, spec);
            break;
        case TrayIconStyle::FlagUk:
            if (spec.enabled) draw_flag_vn(graphics, x, y, size, spec);
            else draw_flag_uk(graphics, x, y, size, spec);
            break;
        case TrayIconStyle::FlagE:
            if (spec.enabled) draw_flag_vn(graphics, x, y, size, spec);
            else draw_flag_e(graphics, x, y, size);
            break;
        case TrayIconStyle::Monogram: {
            const uint32_t stem_rgb = spec.is_dark_taskbar ? 0xF4F4F5u : 0x18181Bu;
            const uint32_t accent_rgb = spec.tint_badge_icon
                ? (spec.is_dark_taskbar ? spec.accent_text_rgb : spec.accent_solid_rgb)
                : (spec.is_dark_taskbar ? 0x2563EBu : 0x1D4ED8u);
            draw_brand_monogram_lk(graphics, x, y, size, stem_rgb, accent_rgb, spec.enabled);
            break;
        }
        case TrayIconStyle::Badge:
            draw_badge(graphics, x, y, s, spec);
            break;
        case TrayIconStyle::Lotus:
            draw_lotus(graphics, x, y, s, spec);
            break;
        case TrayIconStyle::Minimal:
            draw_minimal(graphics, x, y, s, spec);
            break;
        case TrayIconStyle::Shield:
            draw_shield(graphics, x, y, s, spec);
            break;
        default:
            draw_flag_vn(graphics, x, y, size, spec);
            break;
    }

    graphics.Restore(state);
}

HICON render_tray_icon(const TrayIconSpec& spec) {
    ScopedGdiplusGuard guard;
    if (!guard.ok) return nullptr;

    int sz = std::max(16, spec.size_px);
    Gdiplus::Bitmap bmp(sz, sz, PixelFormat32bppARGB);
    if (bmp.GetLastStatus() != Gdiplus::Ok) {
        return nullptr;
    }

    {
        Gdiplus::Graphics g(&bmp);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        draw_tray_icon(g, 0.0f, 0.0f, static_cast<float>(sz), spec);
    }

    HICON hicon = nullptr;
    if (bmp.GetHICON(&hicon) != Gdiplus::Ok) {
        return nullptr;
    }
    return hicon;
}

bool render_tray_icon_pixels(const TrayIconSpec& spec, std::vector<uint32_t>& out_argb) {
    ScopedGdiplusGuard guard;
    if (!guard.ok) return false;

    int sz = std::max(16, spec.size_px);
    Gdiplus::Bitmap bmp(sz, sz, PixelFormat32bppARGB);
    if (bmp.GetLastStatus() != Gdiplus::Ok) {
        return false;
    }

    {
        Gdiplus::Graphics g(&bmp);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        draw_tray_icon(g, 0.0f, 0.0f, static_cast<float>(sz), spec);
    }

    return copy_bitmap_argb(bmp, sz, sz, out_argb);
}

bool extract_hicon_argb_pixels(HICON icon, int& out_w, int& out_h, std::vector<uint32_t>& out_argb) {
    out_w = 0;
    out_h = 0;
    out_argb.clear();
    if (!icon) return false;

    ICONINFO ii{};
    if (!GetIconInfo(icon, &ii)) {
        return false;
    }

    struct IconInfoGuard {
        ICONINFO& info;
        ~IconInfoGuard() {
            if (info.hbmColor) DeleteObject(info.hbmColor);
            if (info.hbmMask) DeleteObject(info.hbmMask);
        }
    } cleanup{ ii };

    if (!ii.hbmColor) {
        return false;
    }

    BITMAP bm{};
    if (GetObjectW(ii.hbmColor, sizeof(bm), &bm) == 0 || bm.bmWidth <= 0 || bm.bmHeight <= 0) {
        return false;
    }

    out_w = bm.bmWidth;
    out_h = bm.bmHeight;
    out_argb.resize(static_cast<size_t>(out_w) * static_cast<size_t>(out_h));

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = out_w;
    bmi.bmiHeader.biHeight = -out_h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hdc = GetDC(nullptr);
    if (!hdc) {
        out_argb.clear();
        return false;
    }
    int rows = GetDIBits(hdc, ii.hbmColor, 0, static_cast<UINT>(out_h), out_argb.data(), &bmi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, hdc);

    if (rows != out_h) {
        out_argb.clear();
        return false;
    }
    return true;
}

bool TrayIconCache::CacheKey::operator<(const CacheKey& other) const {
    return std::tie(style, enabled, size_px, is_dark_taskbar, tint_badge_icon,
                    accent_solid_rgb, accent_fg_rgb, accent_text_rgb) <
           std::tie(other.style, other.enabled, other.size_px, other.is_dark_taskbar, other.tint_badge_icon,
                    other.accent_solid_rgb, other.accent_fg_rgb, other.accent_text_rgb);
}

TrayIconCache::~TrayIconCache() {
    clear();
}

void TrayIconCache::clear() {
    for (auto& kv : cache_) {
        if (kv.second.icon) {
            DestroyIcon(kv.second.icon);
        }
    }
    cache_.clear();
    lru_clock_ = 0;
    last_icon_ = nullptr;
}

HICON TrayIconCache::get_or_create(const TrayIconSpec& spec) {
    static constexpr size_t kMaxTrayCacheEntries = 64;

    CacheKey key;
    key.style = static_cast<int>(spec.style);
    key.enabled = spec.enabled;
    key.size_px = std::max(16, spec.size_px);
    key.is_dark_taskbar = spec.is_dark_taskbar;
    key.tint_badge_icon = spec.tint_badge_icon;
    key.accent_solid_rgb = spec.tint_badge_icon ? spec.accent_solid_rgb : 0;
    key.accent_fg_rgb = spec.tint_badge_icon ? spec.accent_fg_rgb : 0;
    key.accent_text_rgb = spec.tint_badge_icon ? spec.accent_text_rgb : 0;

    auto it = cache_.find(key);
    if (it != cache_.end() && it->second.icon != nullptr) {
        it->second.last_used = ++lru_clock_;
        last_icon_ = it->second.icon;
        return it->second.icon;
    }

    HICON created = render_tray_icon(spec);
    if (created) {
        while (cache_.size() >= kMaxTrayCacheEntries) {
            auto lru_it = cache_.begin();
            for (auto scan = std::next(lru_it); scan != cache_.end(); ++scan) {
                if (scan->second.last_used < lru_it->second.last_used) {
                    lru_it = scan;
                }
            }
            if (lru_it->second.icon) {
                DestroyIcon(lru_it->second.icon);
            }
            if (lru_it->second.icon == last_icon_) {
                last_icon_ = nullptr;
            }
            cache_.erase(lru_it);
        }
        cache_[key] = CacheEntry{ created, ++lru_clock_ };
        last_icon_ = created;
    }
    return created;
}

} // namespace lotus::win
