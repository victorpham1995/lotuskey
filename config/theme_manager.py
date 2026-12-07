#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LotusKey - Linux Adaptive Theme Manager & WCAG 2.1 Token Engine

Reads OS theme/accent on Linux via:
  1. org.freedesktop.portal.Settings (org.freedesktop.appearance color-scheme & accent-color)
     using Gio.DBusProxy (with timeout) or gdbus subprocess fallback
  2. GTK4/GTK3 settings & CSS (@accent_bg_color / @theme_selected_bg_color /
     gtk-application-prefer-dark-theme)
  3. Final safe fallback: #D81B60 (Lotus signature) and Light mode

Computes semantic --lk-* tokens guaranteed to meet WCAG AA (>= 4.5:1) contrast
and emits GTK3/GTK4-compatible CSS via to_gtk_css(tokens).
"""

import configparser
import math
import os
import re
import shutil
import subprocess
import time
from typing import Any, Dict, Optional, Tuple, Union

LOTUS_BRAND_HEX = "#D81B60"
WCAG_AA_MIN = 4.5
ACCENT_TEXT_TARGET = 4.6

_HEX_CHARS = frozenset("0123456789abcdefABCDEF")

ColorInput = Union[str, Tuple[int, int, int]]


def _clamp_u8(val: float) -> int:
    if val <= 0.0:
        return 0
    if val >= 255.0:
        return 255
    return int(val + 0.5)


def parse_hex(hex_str: Any, fallback: Optional[str] = LOTUS_BRAND_HEX) -> Optional[str]:
    """Normalize #RGB, #RRGGBB, or 0xRRGGBB to uppercase #RRGGBB."""
    if isinstance(hex_str, str):
        s = hex_str.strip()
        if s.startswith("#"):
            s = s[1:]
        elif s.lower().startswith("0x"):
            s = s[2:]
        if len(s) == 3 and all(c in _HEX_CHARS for c in s):
            return "#" + "".join(c * 2 for c in s).upper()
        if len(s) == 6 and all(c in _HEX_CHARS for c in s):
            return "#" + s.upper()
    return fallback


def hex_to_rgb(hex_str: str) -> Tuple[int, int, int]:
    norm = parse_hex(hex_str, LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX
    raw = norm[1:]
    return int(raw[0:2], 16), int(raw[2:4], 16), int(raw[4:6], 16)


def rgb_to_hex(r: float, g: float, b: float) -> str:
    return f"#{_clamp_u8(r):02X}{_clamp_u8(g):02X}{_clamp_u8(b):02X}"


def _as_rgb(color: ColorInput) -> Tuple[int, int, int]:
    if isinstance(color, str):
        return hex_to_rgb(color)
    return int(color[0]), int(color[1]), int(color[2])


def rgb_to_hsl(r: int, g: int, b: int) -> Tuple[float, float, float]:
    rf = r / 255.0
    gf = g / 255.0
    bf = b / 255.0
    mx = max(rf, gf, bf)
    mn = min(rf, gf, bf)
    l = (mx + mn) * 0.5
    if mx == mn:
        return 0.0, 0.0, l * 100.0
    d = mx - mn
    s = (d / (2.0 - mx - mn)) if l > 0.5 else (d / (mx + mn))
    if mx == rf:
        h = (gf - bf) / d + (6.0 if gf < bf else 0.0)
    elif mx == gf:
        h = (bf - rf) / d + 2.0
    else:
        h = (rf - gf) / d + 4.0
    return (h / 6.0) * 360.0, s * 100.0, l * 100.0


def hsl_to_rgb(h: float, s: float, l: float) -> Tuple[int, int, int]:
    hn = ((h % 360.0) + 360.0) % 360.0
    sn = max(0.0, min(100.0, s)) / 100.0
    ln = max(0.0, min(100.0, l)) / 100.0

    c = (1.0 - abs(2.0 * ln - 1.0)) * sn
    x = c * (1.0 - abs((hn / 60.0) % 2.0 - 1.0))
    m = ln - c * 0.5

    if hn < 60.0:
        r, g, b = c, x, 0.0
    elif hn < 120.0:
        r, g, b = x, c, 0.0
    elif hn < 180.0:
        r, g, b = 0.0, c, x
    elif hn < 240.0:
        r, g, b = 0.0, x, c
    elif hn < 300.0:
        r, g, b = x, 0.0, c
    else:
        r, g, b = c, 0.0, x

    return (
        _clamp_u8((r + m) * 255.0),
        _clamp_u8((g + m) * 255.0),
        _clamp_u8((b + m) * 255.0),
    )


def _linearize_channel(ch: int) -> float:
    s = ch / 255.0
    if s <= 0.04045:
        return s / 12.92
    return ((s + 0.055) / 1.055) ** 2.4


def rel_luminance(color: ColorInput) -> float:
    """WCAG 2.1 sRGB Relative Luminance in [0.0, 1.0]."""
    r, g, b = _as_rgb(color)
    return (
        0.2126 * _linearize_channel(r)
        + 0.7152 * _linearize_channel(g)
        + 0.0722 * _linearize_channel(b)
    )


def contrast_ratio(color_a: ColorInput, color_b: ColorInput) -> float:
    """WCAG 2.1 contrast ratio in [1.0, 21.0]."""
    la = rel_luminance(color_a)
    lb = rel_luminance(color_b)
    hi = max(la, lb)
    lo = min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def mix_hex(hex_a: str, hex_b: str, weight_b: float) -> str:
    w = max(0.0, min(1.0, weight_b))
    inv = 1.0 - w
    ar, ag, ab = hex_to_rgb(hex_a)
    br, bg, bb = hex_to_rgb(hex_b)
    return rgb_to_hex(
        ar * inv + br * w,
        ag * inv + bg * w,
        ab * inv + bb * w,
    )


def derive_accent_solid(base_hex: str) -> Tuple[str, str]:
    """Return (accent_solid, accent_fg) guaranteed >= 4.5:1 contrast."""
    base = parse_hex(base_hex, LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX
    white = "#FFFFFF"
    dark_fg = "#18181B"

    white_ratio = contrast_ratio(base, white)
    dark_ratio = contrast_ratio(base, dark_fg)

    if white_ratio >= WCAG_AA_MIN:
        return base, white
    if dark_ratio >= WCAG_AA_MIN and white_ratio < 3.0:
        return base, dark_fg

    h, s, l = rgb_to_hsl(*hex_to_rgb(base))
    cur_l = l
    for _ in range(32):
        if cur_l <= 8.0:
            break
        cur_l = max(8.0, cur_l - 3.0)
        cand = rgb_to_hex(*hsl_to_rgb(h, s, cur_l))
        if contrast_ratio(cand, white) >= WCAG_AA_MIN:
            return cand, white

    return (base, dark_fg) if dark_ratio >= white_ratio else (base, white)


def derive_accent_text(base_hex: str, bg_hex: str, is_dark: bool) -> str:
    """Adjust accent lightness so accent text on bg_hex meets >= 4.6:1 contrast."""
    base = parse_hex(base_hex, LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX
    if contrast_ratio(base, bg_hex) >= ACCENT_TEXT_TARGET:
        return base

    h, s, l = rgb_to_hsl(*hex_to_rgb(base))
    step = 3.0 if is_dark else -3.0
    adj_s = min(s, 85.0 if is_dark else 92.0)
    cur_l = l

    for _ in range(34):
        cur_l = max(6.0, min(94.0, cur_l + step))
        cand = rgb_to_hex(*hsl_to_rgb(h, adj_s, cur_l))
        if contrast_ratio(cand, bg_hex) >= ACCENT_TEXT_TARGET:
            return cand

    return "#F4F4F5" if is_dark else "#18181B"


def _portal_rgb_tuple_to_hex(vals: Any) -> Optional[str]:
    if not isinstance(vals, (tuple, list)) or len(vals) != 3:
        return None
    try:
        r, g, b = float(vals[0]), float(vals[1]), float(vals[2])
    except (TypeError, ValueError):
        return None
    if not (math.isfinite(r) and math.isfinite(g) and math.isfinite(b)):
        return None
    if not (0.0 <= r <= 1.0 and 0.0 <= g <= 1.0 and 0.0 <= b <= 1.0):
        return None
    return rgb_to_hex(r * 255.0, g * 255.0, b * 255.0)


def _unwrap_glib_variant(val: Any) -> Any:
    while hasattr(val, "unpack"):
        unpacked = val.unpack()
        if unpacked is val:
            break
        val = unpacked
    return val


def _read_portal_via_gio(timeout_sec: float = 0.45) -> Dict[str, Any]:
    result: Dict[str, Any] = {"color_scheme": None, "accent_hex": None}
    try:
        import gi
        gi.require_version("Gio", "2.0")
        from gi.repository import Gio, GLib
    except Exception:
        return result

    try:
        proxy = Gio.DBusProxy.new_for_bus_sync(
            Gio.BusType.SESSION,
            Gio.DBusProxyFlags.DO_NOT_LOAD_PROPERTIES | Gio.DBusProxyFlags.DO_NOT_CONNECT_SIGNALS,
            None,
            "org.freedesktop.portal.Desktop",
            "/org/freedesktop/portal/desktop",
            "org.freedesktop.portal.Settings",
            None,
        )
    except Exception:
        return result

    timeout_ms = max(100, int(timeout_sec * 1000))

    try:
        res = proxy.call_sync(
            "ReadAll",
            GLib.Variant("(as)", (["org.freedesktop.appearance"],)),
            Gio.DBusCallFlags.NONE,
            timeout_ms,
            None,
        )
        unpacked = _unwrap_glib_variant(res)
        if isinstance(unpacked, tuple) and unpacked and isinstance(unpacked[0], dict):
            app_ns = unpacked[0].get("org.freedesktop.appearance", {})
            if isinstance(app_ns, dict):
                if "color-scheme" in app_ns:
                    cs = _unwrap_glib_variant(app_ns["color-scheme"])
                    if isinstance(cs, int) and cs in (0, 1, 2):
                        result["color_scheme"] = cs
                if "accent-color" in app_ns:
                    ac = _unwrap_glib_variant(app_ns["accent-color"])
                    accent_hex = _portal_rgb_tuple_to_hex(ac)
                    if accent_hex:
                        result["accent_hex"] = accent_hex
            return result
    except Exception:
        pass

    # Fallback for older portals implementing ReadOne or Read
    for method_name in ("ReadOne", "Read"):
        if result["color_scheme"] is None:
            try:
                res = proxy.call_sync(
                    method_name,
                    GLib.Variant("(ss)", ("org.freedesktop.appearance", "color-scheme")),
                    Gio.DBusCallFlags.NONE,
                    timeout_ms,
                    None,
                )
                val = _unwrap_glib_variant(res)
                if isinstance(val, tuple) and val:
                    val = _unwrap_glib_variant(val[0])
                if isinstance(val, int) and val in (0, 1, 2):
                    result["color_scheme"] = val
            except Exception:
                pass
        if result["accent_hex"] is None:
            try:
                res = proxy.call_sync(
                    method_name,
                    GLib.Variant("(ss)", ("org.freedesktop.appearance", "accent-color")),
                    Gio.DBusCallFlags.NONE,
                    timeout_ms,
                    None,
                )
                val = _unwrap_glib_variant(res)
                if isinstance(val, tuple) and len(val) == 1:
                    val = _unwrap_glib_variant(val[0])
                accent_hex = _portal_rgb_tuple_to_hex(val)
                if accent_hex:
                    result["accent_hex"] = accent_hex
            except Exception:
                pass
        if result["color_scheme"] is not None or result["accent_hex"] is not None:
            break

    return result


def _read_portal_via_gdbus(timeout_sec: float = 0.45) -> Dict[str, Any]:
    result: Dict[str, Any] = {"color_scheme": None, "accent_hex": None}
    gdbus = shutil.which("gdbus")
    if not gdbus:
        return result

    try:
        proc = subprocess.run(
            [
                gdbus,
                "call",
                "--session",
                "--dest",
                "org.freedesktop.portal.Desktop",
                "--object-path",
                "/org/freedesktop/portal/desktop",
                "--method",
                "org.freedesktop.portal.Settings.ReadAll",
                "['org.freedesktop.appearance']",
            ],
            capture_output=True,
            text=True,
            timeout=timeout_sec,
        )
        if proc.returncode == 0 and proc.stdout:
            out = proc.stdout
            m_cs = re.search(r"'color-scheme'\s*:\s*<(?:uint32\s+)?([0-2])>", out)
            if m_cs:
                result["color_scheme"] = int(m_cs.group(1))
            m_ac = re.search(
                r"'accent-color'\s*:\s*<\(\s*([0-9.eE+-]+)\s*,\s*([0-9.eE+-]+)\s*,\s*([0-9.eE+-]+)\s*\)>",
                out,
            )
            if m_ac:
                accent_hex = _portal_rgb_tuple_to_hex(
                    (m_ac.group(1), m_ac.group(2), m_ac.group(3))
                )
                if accent_hex:
                    result["accent_hex"] = accent_hex
            if result["color_scheme"] is not None or result["accent_hex"] is not None:
                return result
    except Exception:
        pass

    # Fallback ReadOne calls via gdbus
    for key in ("color-scheme", "accent-color"):
        try:
            proc = subprocess.run(
                [
                    gdbus,
                    "call",
                    "--session",
                    "--dest",
                    "org.freedesktop.portal.Desktop",
                    "--object-path",
                    "/org/freedesktop/portal/desktop",
                    "--method",
                    "org.freedesktop.portal.Settings.ReadOne",
                    "org.freedesktop.appearance",
                    key,
                ],
                capture_output=True,
                text=True,
                timeout=timeout_sec,
            )
            if proc.returncode != 0 or not proc.stdout:
                continue
            out = proc.stdout
            if key == "color-scheme":
                m_cs = re.search(r"<(?:uint32\s+)?([0-2])>", out)
                if m_cs:
                    result["color_scheme"] = int(m_cs.group(1))
            else:
                m_ac = re.search(
                    r"<\(\s*([0-9.eE+-]+)\s*,\s*([0-9.eE+-]+)\s*,\s*([0-9.eE+-]+)\s*\)>",
                    out,
                )
                if m_ac:
                    accent_hex = _portal_rgb_tuple_to_hex(
                        (m_ac.group(1), m_ac.group(2), m_ac.group(3))
                    )
                    if accent_hex:
                        result["accent_hex"] = accent_hex
        except Exception:
            pass

    return result


_PORTAL_CACHE: Dict[str, Any] = {"ts": 0.0, "val": None}
_PORTAL_CACHE_TTL_SEC = 5.0


def invalidate_portal_cache() -> None:
    _PORTAL_CACHE["ts"] = 0.0
    _PORTAL_CACHE["val"] = None


def read_portal_appearance(timeout_sec: float = 0.25) -> Dict[str, Any]:
    """Query xdg-desktop-portal org.freedesktop.appearance safely with short TTL cache & timeout."""
    if os.name == "nt":
        return {"color_scheme": None, "accent_hex": None}
    now = time.monotonic()
    cached = _PORTAL_CACHE.get("val")
    if cached is not None and (now - float(_PORTAL_CACHE.get("ts", 0.0))) < _PORTAL_CACHE_TTL_SEC:
        return dict(cached)

    res = _read_portal_via_gio(timeout_sec=timeout_sec)
    if res["color_scheme"] is None and res["accent_hex"] is None:
        res = _read_portal_via_gdbus(timeout_sec=timeout_sec)
    _PORTAL_CACHE["ts"] = now
    _PORTAL_CACHE["val"] = dict(res)
    return res


def _parse_css_color(expr: str) -> Optional[str]:
    val = expr.strip().rstrip(";").strip()
    parsed = parse_hex(val, None)
    if parsed:
        return parsed
    m = re.match(
        r"rgba?\(\s*(\d{1,3})\s*,\s*(\d{1,3})\s*,\s*(\d{1,3})(?:\s*,\s*([0-9.]+))?\s*\)",
        val,
        re.IGNORECASE,
    )
    if m:
        r, g, b = int(m.group(1)), int(m.group(2)), int(m.group(3))
        if m.group(4) is not None:
            try:
                if float(m.group(4)) <= 0.1:
                    return None
            except ValueError:
                return None
        if 0 <= r <= 255 and 0 <= g <= 255 and 0 <= b <= 255:
            return rgb_to_hex(r, g, b)
    return None


def _read_gtk_user_files() -> Dict[str, Any]:
    is_dark: Optional[bool] = None
    accent_hex: Optional[str] = None
    cfg_root = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")

    for ver in ("gtk-4.0", "gtk-3.0"):
        ini_path = os.path.join(cfg_root, ver, "settings.ini")
        if is_dark is None and os.path.isfile(ini_path):
            try:
                cp = configparser.ConfigParser()
                cp.read(ini_path, encoding="utf-8")
                if cp.has_section("Settings"):
                    if cp.has_option("Settings", "gtk-application-prefer-dark-theme"):
                        pref = cp.get("Settings", "gtk-application-prefer-dark-theme").strip().lower()
                        if pref in ("1", "true", "yes"):
                            is_dark = True
                        elif pref in ("0", "false", "no"):
                            is_dark = False
                    if is_dark is None and cp.has_option("Settings", "gtk-theme-name"):
                        tname = cp.get("Settings", "gtk-theme-name").strip().lower()
                        if "dark" in tname:
                            is_dark = True
            except Exception:
                pass

        css_path = os.path.join(cfg_root, ver, "gtk.css")
        if accent_hex is None and os.path.isfile(css_path):
            try:
                with open(css_path, "r", encoding="utf-8", errors="ignore") as f:
                    css_text = f.read(65536)
                for color_name in ("accent_bg_color", "theme_selected_bg_color", "accent_color"):
                    m = re.search(
                        rf"@define-color\s+{color_name}\s+([^;\n]+);",
                        css_text,
                    )
                    if m:
                        cand = _parse_css_color(m.group(1))
                        if cand:
                            accent_hex = cand
                            break
            except OSError:
                pass

    return {"is_dark": is_dark, "accent_hex": accent_hex}


def read_gtk_appearance() -> Dict[str, Any]:
    """Read GTK4/GTK3 theme preference and @accent_bg_color/@theme_selected_bg_color."""
    is_dark: Optional[bool] = None
    accent_hex: Optional[str] = None

    gtk_theme_env = os.environ.get("GTK_THEME", "").strip().lower()
    if gtk_theme_env:
        if ":dark" in gtk_theme_env or gtk_theme_env.endswith("-dark"):
            is_dark = True
        elif ":light" in gtk_theme_env:
            is_dark = False

    if os.name != "nt":
        try:
            import gi
            gi.require_version("Gtk", "3.0")
            gi.require_version("Gdk", "3.0")
            from gi.repository import Gdk, Gtk

            if Gdk.Screen.get_default() is not None:
                settings = Gtk.Settings.get_default()
                if settings is not None:
                    if is_dark is None:
                        try:
                            prefer_dark = bool(settings.get_property("gtk-application-prefer-dark-theme"))
                            if prefer_dark:
                                is_dark = True
                            else:
                                tname = str(settings.get_property("gtk-theme-name") or "").lower()
                                if "dark" in tname:
                                    is_dark = True
                        except Exception:
                            pass

                try:
                    probe = Gtk.Label()
                    ctx = probe.get_style_context()
                    for sym in ("accent_bg_color", "theme_selected_bg_color", "accent_color"):
                        found, rgba = ctx.lookup_color(sym)
                        if found and rgba is not None and rgba.alpha > 0.1:
                            accent_hex = rgb_to_hex(
                                rgba.red * 255.0,
                                rgba.green * 255.0,
                                rgba.blue * 255.0,
                            )
                            break
                except Exception:
                    pass
        except Exception:
            pass

    file_fallback = _read_gtk_user_files()
    if is_dark is None:
        is_dark = file_fallback["is_dark"]
    if accent_hex is None:
        accent_hex = file_fallback["accent_hex"]

    return {"is_dark": is_dark, "accent_hex": accent_hex}


def detect_os_theme_and_accent() -> Tuple[bool, str]:
    """
    Detect Linux OS dark mode and accent color:
      1. org.freedesktop.portal.Settings (color-scheme, accent-color)
      2. GTK4/GTK3 settings & CSS (@accent_bg_color / @theme_selected_bg_color)
      3. Safe fallback (#D81B60, Light)
    """
    portal = read_portal_appearance()
    gtk_info = None

    cs = portal.get("color_scheme")
    if cs == 1:
        is_dark = True
    elif cs == 2:
        is_dark = False
    else:
        gtk_info = read_gtk_appearance()
        is_dark = bool(gtk_info.get("is_dark")) if gtk_info.get("is_dark") is not None else False

    accent_hex = portal.get("accent_hex")
    if not accent_hex:
        if gtk_info is None:
            gtk_info = read_gtk_appearance()
        accent_hex = gtk_info.get("accent_hex") or LOTUS_BRAND_HEX

    return is_dark, parse_hex(accent_hex, LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX


def get_system_accent_hex() -> str:
    _, accent_hex = detect_os_theme_and_accent()
    return accent_hex


def is_system_dark_mode() -> bool:
    is_dark, _ = detect_os_theme_and_accent()
    return is_dark


def compute_tokens(
    cfg: Optional[Dict[str, Any]] = None,
    *,
    os_is_dark: Optional[bool] = None,
    os_accent_hex: Optional[str] = None,
) -> Dict[str, Any]:
    """
    Compute semantic --lk-* design tokens from user config and/or OS appearance.
    Automatically adjusts accent_solid/accent_fg and accent_text lightness to
    guarantee WCAG AA (>= 4.5:1) contrast against surfaces.
    """
    c = cfg or {}
    theme_mode = str(c.get("theme", "auto")).lower().strip()
    accent_source = str(c.get("accent_source", "system")).lower().strip()
    surface_style = str(c.get("surface_style", "adaptive")).lower().strip()
    tint_badge_icon = bool(c.get("tint_badge_icon", False))

    need_os_dark = theme_mode not in ("dark", "light") and os_is_dark is None
    need_os_accent = accent_source not in ("lotus", "custom") and os_accent_hex is None

    detected_dark = False
    detected_accent = LOTUS_BRAND_HEX
    if need_os_dark or need_os_accent:
        detected_dark, detected_accent = detect_os_theme_and_accent()

    if theme_mode == "dark":
        is_dark = True
    elif theme_mode == "light":
        is_dark = False
    else:
        is_dark = detected_dark if os_is_dark is None else bool(os_is_dark)

    if accent_source == "lotus":
        base_accent = LOTUS_BRAND_HEX
    elif accent_source == "custom":
        base_accent = parse_hex(c.get("accent_custom_hex"), LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX
    else:
        raw_os_accent = detected_accent if os_accent_hex is None else os_accent_hex
        base_accent = parse_hex(raw_os_accent, LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX

    adaptive = surface_style != "solid"

    # Anti-Slop true-neutral surfaces: never tint canvas/surface/elevated/input with accent
    bg_window = "#0B0B0D" if is_dark else "#F5F4F0"
    bg_surface = "#121214" if is_dark else "#FFFFFF"
    bg_elevated = "#1A1A1E" if is_dark else "#ECEAE4"
    bg_hover = "#222227" if is_dark else "#E4E1DA"
    bg_input = "#141418" if is_dark else "#FFFFFF"

    text_primary = "#F4F4F5" if is_dark else "#18181B"
    text_secondary = "#A1A1AA" if is_dark else "#52525B"
    text_muted = "#71717A"
    border = "rgba(255, 255, 255, 0.08)" if is_dark else "rgba(24, 24, 27, 0.09)"
    border_strong = "rgba(255, 255, 255, 0.14)" if is_dark else "rgba(24, 24, 27, 0.16)"
    switch_off = "#2C2C32" if is_dark else "#D4D4D8"

    accent_solid, accent_fg = derive_accent_solid(base_accent)
    accent_text = derive_accent_text(base_accent, bg_surface, is_dark)

    ar, ag, ab = hex_to_rgb(base_accent)
    accent_subtle = f"rgba({ar}, {ag}, {ab}, {'0.16' if is_dark else '0.11'})"
    accent_border = f"rgba({ar}, {ag}, {ab}, {'0.42' if is_dark else '0.35'})"
    danger = "#F87171" if is_dark else "#C81E1E"
    shadow = (
        "0 14px 34px rgba(0, 0, 0, 0.42)"
        if is_dark
        else "0 12px 30px rgba(24, 24, 27, 0.08)"
    )

    return {
        "mode": "dark" if is_dark else "light",
        "is_dark": is_dark,
        "base_accent": base_accent,
        "surface_adaptive": adaptive,
        "tint_badge_icon": tint_badge_icon,
        # Semantic --lk-* CSS tokens
        "--lk-bg-window": bg_window,
        "--lk-bg-surface": bg_surface,
        "--lk-bg-elevated": bg_elevated,
        "--lk-bg-input": bg_input,
        "--lk-bg-hover": bg_hover,
        "--lk-text-primary": text_primary,
        "--lk-text-secondary": text_secondary,
        "--lk-text-muted": text_muted,
        "--lk-border": border,
        "--lk-border-strong": border_strong,
        "--lk-switch-off": switch_off,
        "--lk-accent-solid": accent_solid,
        "--lk-accent-fg": accent_fg,
        "--lk-accent-text": accent_text,
        "--lk-accent-subtle": accent_subtle,
        "--lk-accent-border": accent_border,
        "--lk-danger": danger,
        "--lk-shadow": shadow,
        # Snake-case aliases matching LotusThemeTokens in core/lotus_theme.h
        "bg_window": bg_window,
        "bg_surface": bg_surface,
        "bg_elevated": bg_elevated,
        "bg_input": bg_input,
        "bg_hover": bg_hover,
        "text_primary": text_primary,
        "text_secondary": text_secondary,
        "text_muted": text_muted,
        "border": border,
        "border_strong": border_strong,
        "switch_off": switch_off,
        "accent_solid": accent_solid,
        "accent_fg": accent_fg,
        "accent_text": accent_text,
        "accent_subtle": accent_subtle,
        "accent_border": accent_border,
        "danger": danger,
    }


def to_gtk_css(tokens: Dict[str, Any]) -> str:
    """Generate GTK3/GTK4 CSS stylesheet with @define-color tokens and widget rules."""
    t = tokens
    return f"""/* Lotus Key Adaptive Theme CSS (generated by config/theme_manager.py) */
@define-color lk_bg_window {t['--lk-bg-window']};
@define-color lk_bg_surface {t['--lk-bg-surface']};
@define-color lk_bg_elevated {t['--lk-bg-elevated']};
@define-color lk_bg_input {t['--lk-bg-input']};
@define-color lk_bg_hover {t['--lk-bg-hover']};
@define-color lk_text_primary {t['--lk-text-primary']};
@define-color lk_text_secondary {t['--lk-text-secondary']};
@define-color lk_text_muted {t['--lk-text-muted']};
@define-color lk_border {t['--lk-border']};
@define-color lk_border_strong {t['--lk-border-strong']};
@define-color lk_switch_off {t['--lk-switch-off']};
@define-color lk_accent_solid {t['--lk-accent-solid']};
@define-color lk_accent_fg {t['--lk-accent-fg']};
@define-color lk_accent_text {t['--lk-accent-text']};
@define-color lk_accent_subtle {t['--lk-accent-subtle']};
@define-color lk_accent_border {t['--lk-accent-border']};
@define-color lk_danger {t['--lk-danger']};

window.lotus-window,
window.quick-dialog,
window.wizard-window,
.lk-surface {{
    background-color: @lk_bg_window;
    color: @lk_text_primary;
}}

window.quick-dialog {{
    border: 1px solid @lk_border_strong;
    border-radius: 14px;
}}

.lk-card,
.lotus-header-card,
.card-frame {{
    background-color: @lk_bg_surface;
    color: @lk_text_primary;
    border: 1px solid @lk_border;
    border-radius: 10px;
    padding: 10px 14px;
}}

.lk-elevated {{
    background-color: @lk_bg_elevated;
    color: @lk_text_primary;
    border: 1px solid @lk_border;
    border-radius: 8px;
}}

.lotus-title,
.wizard-title,
.page-heading {{
    color: @lk_text_primary;
    font-weight: 700;
}}

.lotus-subtitle,
.wizard-author,
.lk-accent-text {{
    color: @lk_accent_text;
    font-weight: 600;
}}

.section-label,
.page-desc,
.lk-text-secondary {{
    color: @lk_text_secondary;
}}

.lotus-status-on,
.lk-status-pill-on {{
    background-color: @lk_accent_subtle;
    color: @lk_accent_text;
    border: 1px solid @lk_accent_border;
    border-radius: 999px;
    font-weight: 700;
    padding: 2px 8px;
}}

.lotus-status-off,
.lk-status-pill-off {{
    background-color: @lk_bg_elevated;
    color: @lk_text_secondary;
    border: 1px solid @lk_border;
    border-radius: 999px;
    font-weight: 600;
    padding: 2px 8px;
}}

button.lk-btn-neutral,
button.mode-btn,
button.lang-btn,
button.lotus-expand-btn {{
    background-image: none;
    background-color: @lk_bg_elevated;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 8px;
}}

button.lk-btn-neutral:hover,
button.mode-btn:hover,
button.lang-btn:hover,
button.lotus-expand-btn:hover {{
    background-color: @lk_bg_hover;
    border-color: @lk_accent_border;
}}

button.suggested-action,
button.lk-btn-accent,
button.mode-btn.active,
button.lk-pill-active {{
    background-image: none;
    background-color: @lk_accent_solid;
    color: @lk_accent_fg;
    border: 1px solid @lk_accent_solid;
    border-radius: 8px;
    font-weight: 700;
}}

entry,
textview text,
.lk-input {{
    background-color: @lk_bg_input;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 8px;
}}

entry:focus,
.lk-input:focus {{
    border-color: @lk_accent_solid;
}}

combobox button {{
    background-image: none;
    background-color: @lk_bg_input;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 8px;
}}

combobox button:hover {{
    border-color: @lk_accent_solid;
}}

switch {{
    background-color: @lk_switch_off;
    border-radius: 999px;
}}

switch:checked {{
    background-color: @lk_accent_solid;
}}

notebook tab {{
    color: @lk_text_secondary;
}}

notebook tab:checked {{
    color: @lk_accent_text;
    border-bottom: 2px solid @lk_accent_solid;
}}

.sidebar-box {{
    background-color: @lk_bg_surface;
    border-right: 1px solid @lk_border;
    padding: 24px 16px;
}}

.bottom-action-bar {{
    background-color: @lk_bg_surface;
    border-top: 1px solid @lk_border;
    padding: 12px 20px;
}}

.step-label {{
    color: @lk_text_secondary;
    padding: 6px 12px;
    border-radius: 6px;
}}

.step-label.active {{
    background-color: @lk_accent_subtle;
    color: @lk_accent_text;
    font-weight: 700;
}}

.step-label.completed {{
    color: @lk_accent_text;
    font-weight: 600;
}}

.status-err,
.lotus-error,
.lk-danger {{
    color: @lk_danger;
    font-weight: 600;
}}

.log-view {{
    font-family: monospace;
    font-size: 11px;
    background-color: @lk_bg_input;
    color: @lk_text_secondary;
    border: 1px solid @lk_border;
    border-radius: 6px;
    padding: 8px;
}}

.hint-bar {{
    font-size: 11px;
    color: @lk_text_secondary;
    border-top: 1px solid @lk_border;
    padding-top: 8px;
    margin-top: 6px;
}}
"""


def apply_gtk_theme(
    cfg: Optional[Dict[str, Any]] = None,
    css_provider: Optional[Any] = None,
) -> Dict[str, Any]:
    """Compute tokens, sync Gtk.Settings dark preference, and load generated CSS."""
    tokens = compute_tokens(cfg)
    try:
        import gi
        gi.require_version("Gtk", "3.0")
        gi.require_version("Gdk", "3.0")
        from gi.repository import Gdk, Gtk

        settings = Gtk.Settings.get_default()
        if settings is not None:
            settings.set_property("gtk-application-prefer-dark-theme", bool(tokens["is_dark"]))

        screen = Gdk.Screen.get_default()
        if screen is not None:
            provider = css_provider or Gtk.CssProvider()
            if css_provider is None:
                Gtk.StyleContext.add_provider_for_screen(
                    screen, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
                )
            provider.load_from_data(to_gtk_css(tokens).encode("utf-8"))
    except Exception:
        pass
    return tokens
