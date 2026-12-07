#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Lotus Key - Settings Panel & Bidirectional Clipboard Charset Converter
Features:
  - Anti-Slop Neutral Design System (shared tokens from config/theme_manager.py)
  - Compact 460px geometry with 112px label column (Compact <-> Expanded 4 Tabs)
  - Flush 1px horizontal hairline dividers & concentric radii (12px outer / 6px inner)
  - Instant-Apply on every toggle, selector, and list change (0ms high-frequency response)
  - Inline macro validation (err_macro_empty / err_macro_invalid)
  - Bidirectional Charset Converter with Clipboard Undo (Hoàn tác)
"""

import copy
import os
import subprocess
import sys
import threading

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, BASE_DIR)

from config.config_manager import (
    DEFAULT_CONFIG,
    DEFAULT_EXCLUDED_APPS,
    LOTUS_MOD_ALT,
    LOTUS_MOD_CTRL,
    LOTUS_MOD_SHIFT,
    convert_vietnamese_text,
    export_macros_to_file,
    format_macro_hotkey,
    format_macro_hotkey_display,
    import_macros_from_file,
    load_config,
    load_macros,
    normalize_macro_hotkey,
    normalize_macro_trigger_mode,
    parse_macro_hotkey,
    save_config,
    save_macros,
    validate_macro_hotkey,
)
from config.distro_adapter import DistroAdapter
from config.i18n import normalize_lang, tr
from config.im_framework import (
    SUPPORTED_FRAMEWORKS,
    apply_framework_config,
)
from config.theme_manager import LOTUS_BRAND_HEX, apply_gtk_theme, parse_hex

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import Gdk, GdkPixbuf, GLib, Gtk, Pango

LABEL_COL_WIDTH = 112

_theme_provider = None
_layout_provider = None
_sync_lock = threading.Lock()


def _build_panel_layout_css(tokens: dict) -> bytes:
    """Anti-Slop flush hairline layout CSS built from shared Lotus tokens."""
    is_dark = bool(tokens.get("is_dark", False))
    seg_track = "@lk_bg_window" if is_dark else "@lk_bg_elevated"
    seg_thumb = "@lk_bg_elevated" if is_dark else "@lk_bg_surface"
    warn_color = "#FBBF24" if is_dark else "#B45309"
    css = f"""
window.lotus-window {{
    background-color: @lk_bg_surface;
    color: @lk_text_primary;
    border-radius: 12px;
}}
.lotus-header-bar,
.lotus-header-card {{
    background-color: transparent;
    border: none;
    border-bottom: 1px solid @lk_border;
    border-radius: 0;
    padding: 12px 14px;
}}
.lk-section,
.lk-card,
.card-frame {{
    background-color: transparent;
    color: @lk_text_primary;
    border: none;
    border-bottom: 1px solid @lk_border;
    border-radius: 0;
    padding: 12px 14px;
}}
.lk-section-flat {{
    background-color: transparent;
    color: @lk_text_primary;
    border: none;
    border-radius: 0;
    padding: 10px 14px;
}}
.lk-expand-bar {{
    padding: 8px 14px;
    border-bottom: 1px solid @lk_border;
}}
.lk-section-title {{
    color: @lk_text_secondary;
    font-size: 11px;
    font-weight: 700;
}}
.lk-field-label {{
    color: @lk_text_secondary;
    font-size: 12px;
    font-weight: 500;
}}
.lk-elevated {{
    background-color: @lk_bg_elevated;
    color: @lk_text_primary;
    border: 1px solid @lk_border;
    border-radius: 6px;
}}
button.lk-status-toggle {{
    background-image: none;
    background-color: @lk_bg_elevated;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 6px;
    padding: 5px 10px;
    font-size: 12px;
    font-weight: 600;
    box-shadow: none;
    transition: none;
}}
button.lk-status-toggle:hover {{
    background-color: @lk_bg_hover;
    border-color: @lk_border_strong;
}}
button.lk-status-toggle:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 2px;
}}
.lk-status-dot-on {{
    background-color: @lk_accent_solid;
    border-radius: 999px;
    min-width: 8px;
    min-height: 8px;
}}
.lk-status-dot-off {{
    background-color: @lk_text_muted;
    border-radius: 999px;
    min-width: 8px;
    min-height: 8px;
}}
button.lk-btn-neutral,
button.suggested-action,
button.lk-btn-accent,
button.lotus-expand-btn,
button.lk-compact-btn {{
    border-radius: 6px;
}}
button.lk-btn-neutral:focus,
button.suggested-action:focus,
button.lk-btn-accent:focus,
button.lotus-expand-btn:focus,
button.lk-compact-btn:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 2px;
}}
.lotus-expand-btn {{
    font-size: 12px;
    font-weight: 600;
    padding: 6px 10px;
    transition: none;
}}
.lk-seg-track {{
    background-color: {seg_track};
    border: 1px solid @lk_border;
    border-radius: 6px;
    padding: 2px;
}}
button.mode-btn {{
    background-image: none;
    background-color: transparent;
    color: @lk_text_secondary;
    border: 1px solid transparent;
    border-radius: 4px;
    padding: 4px 6px;
    font-size: 12px;
    font-weight: 500;
    box-shadow: none;
    transition: none;
}}
button.mode-btn:hover {{
    background-color: @lk_bg_hover;
    color: @lk_text_primary;
    border-color: transparent;
}}
button.mode-btn.active {{
    background-image: none;
    background-color: {seg_thumb};
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 4px;
    font-weight: 600;
    box-shadow: 0 1px 2px rgba(0, 0, 0, 0.16);
    transition: none;
}}
button.mode-btn:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 1px;
}}
.lk-toggle-row {{
    background-color: transparent;
    border: none;
    border-bottom: 1px solid @lk_border;
    border-radius: 0;
    padding: 6px 0;
}}
.lk-toggle-row-last {{
    background-color: transparent;
    border: none;
    border-radius: 0;
    padding: 6px 0;
}}
.lk-toggle-row label,
.lk-toggle-row-last label {{
    color: @lk_text_primary;
    font-size: 12px;
}}
switch {{
    transition: none;
}}
switch:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 2px;
}}
.lk-footer-bar {{
    border-top: 1px solid @lk_border;
    padding: 10px 14px;
}}
.lk-save-status {{
    color: @lk_text_muted;
    font-size: 11px;
}}
.lotus-error {{
    color: @lk_danger;
    font-size: 11px;
    font-weight: 600;
}}
.lotus-warning {{
    color: {warn_color};
    font-size: 11px;
    font-weight: 600;
}}
.lk-trigger-card {{
    border-bottom: 1px solid @lk_border;
    padding-bottom: 8px;
    margin-bottom: 2px;
}}
button.lk-hotkey-btn {{
    background-image: none;
    background-color: @lk_bg_input;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 6px;
    padding: 4px 10px;
    font-size: 12px;
    font-weight: 600;
    box-shadow: none;
    transition: none;
}}
button.lk-hotkey-btn:hover {{
    background-color: @lk_bg_hover;
}}
button.lk-hotkey-btn.recording {{
    background-color: @lk_accent_subtle;
    color: @lk_accent_text;
    border-color: @lk_accent_solid;
}}
button.lk-preset-chip {{
    background-image: none;
    background-color: @lk_bg_elevated;
    color: @lk_text_secondary;
    border: 1px solid @lk_border;
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 11px;
    font-weight: 500;
    box-shadow: none;
    transition: none;
}}
button.lk-preset-chip:hover {{
    background-color: @lk_bg_hover;
    color: @lk_text_primary;
}}
button.lk-preset-chip.active {{
    background-color: @lk_accent_subtle;
    color: @lk_accent_text;
    border-color: @lk_accent_border;
    font-weight: 600;
}}
notebook header {{
    background-color: transparent;
    border: none;
    border-bottom: 1px solid @lk_border;
    padding: 0 10px;
}}
notebook header tabs tab {{
    background-color: transparent;
    color: @lk_text_secondary;
    border: none;
    border-bottom: 2px solid transparent;
    border-radius: 0;
    padding: 7px 10px;
    font-size: 12px;
    font-weight: 600;
    transition: none;
}}
notebook header tabs tab:checked {{
    color: @lk_text_primary;
    border-bottom: 2px solid @lk_accent_solid;
}}
notebook stack {{
    background-color: transparent;
    border: none;
}}
combobox button {{
    border-radius: 6px;
    padding: 4px 8px;
    font-size: 12px;
}}
combobox button:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 1px;
}}
entry,
textview,
textview text,
scrolledwindow {{
    border-radius: 6px;
}}
entry {{
    padding: 4px 8px;
    font-size: 12px;
}}
entry:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 1px;
}}
button.lk-compact-btn {{
    padding: 5px 10px;
    font-size: 12px;
}}
"""
    return css.encode("utf-8")


def apply_app_theme(cfg_or_mode="auto") -> dict:
    """Apply shared Lotus Adaptive theme tokens and supplemental layout CSS."""
    global _theme_provider, _layout_provider
    if isinstance(cfg_or_mode, dict):
        cfg = cfg_or_mode
    else:
        cfg = {"theme": str(cfg_or_mode or "auto")}

    screen = Gdk.Screen.get_default()
    if screen is not None:
        if _theme_provider is None:
            _theme_provider = Gtk.CssProvider()
            Gtk.StyleContext.add_provider_for_screen(
                screen, _theme_provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
            )
        if _layout_provider is None:
            _layout_provider = Gtk.CssProvider()
            Gtk.StyleContext.add_provider_for_screen(
                screen, _layout_provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION + 1
            )

    tokens = apply_gtk_theme(cfg, _theme_provider)
    if _layout_provider is not None:
        try:
            _layout_provider.load_from_data(_build_panel_layout_css(tokens))
        except Exception:
            pass
    return tokens


_MONOGRAM_LK_SVG = b"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24" fill="none">
  <rect x="1.8" y="1.8" width="20.4" height="20.4" rx="5.5" fill="#121214" stroke="#FFFFFF" stroke-opacity="0.15" stroke-width="1.2"/>
  <path d="M6.4 6.2V17.4H11" stroke="#F4F4F5" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round"/>
  <path d="M11.9 12L17.2 6.4" stroke="#2563EB" stroke-width="2.1" stroke-linecap="round"/>
  <path d="M12.1 12L17.6 17.5" stroke="#2563EB" stroke-width="2.1" stroke-linecap="round"/>
  <path d="M14.5 9.6L16.4 12L14.5 14.4L12.6 12Z" fill="#2563EB"/>
</svg>"""


def load_svg_pixbuf(path: str, size: int = 32):
    if path and os.path.exists(path):
        try:
            return GdkPixbuf.Pixbuf.new_from_file_at_scale(path, size, size, True)
        except Exception:
            pass
    return None


def _load_inline_monogram_pixbuf(size: int = 30):
    try:
        loader = GdkPixbuf.PixbufLoader.new_with_type("svg")
        loader.set_size(size, size)
        loader.write(_MONOGRAM_LK_SVG)
        loader.close()
        return loader.get_pixbuf()
    except Exception:
        return None


def _find_icon_in_locations(fname: str) -> str:
    prefix_dir = os.path.dirname(os.path.dirname(BASE_DIR))
    candidates = [
        os.path.join(BASE_DIR, "icons", fname),
        os.path.join(BASE_DIR, "assets", fname),
        os.path.join(prefix_dir, "share", "lotuskey", "icons", fname),
        os.path.join(prefix_dir, "share", "icons", "hicolor", "scalable", "apps", fname),
        os.path.expanduser(f"~/.local/share/icons/hicolor/scalable/apps/{fname}"),
        f"/usr/share/icons/hicolor/scalable/apps/{fname}",
    ]
    for cand in candidates:
        if os.path.isfile(cand):
            return cand
    return ""


def _load_brand_monogram_pixbuf(size: int = 30):
    path = _find_icon_in_locations("lotus-key.svg")
    if path:
        pb = load_svg_pixbuf(path, size)
        if pb is not None:
            return pb
    pb = _load_inline_monogram_pixbuf(size)
    if pb is not None:
        return pb
    return load_svg_pixbuf(DistroAdapter.get_icon_path(active=True), size)


def _resolve_tray_preview_icon_path(active: bool, icon_style: str, flag_variant: str) -> str:
    style = str(icon_style or "flag").lower().strip()
    variant = str(flag_variant or "us").lower().strip()
    if style == "flag":
        if active:
            return _find_icon_in_locations("lotus-key-vn.svg") or DistroAdapter.get_status_icon_path(
                active=True, icon_style="flag", flag_variant=variant
            )
        if variant == "e":
            return _find_icon_in_locations("lotus-key-e.svg") or DistroAdapter.get_status_icon_path(
                active=False, icon_style="badge", flag_variant="us"
            )
        if variant == "uk":
            return _find_icon_in_locations("lotus-key-uk.svg") or DistroAdapter.get_status_icon_path(
                active=False, icon_style="flag", flag_variant="uk"
            )
        return _find_icon_in_locations("lotus-key-us.svg") or DistroAdapter.get_status_icon_path(
            active=False, icon_style="flag", flag_variant="us"
        )
    if style == "monogram":
        if active:
            return _find_icon_in_locations("lotus-key.svg") or DistroAdapter.get_status_icon_path(
                active=True, icon_style="lotus", flag_variant=variant
            )
        if variant == "e":
            return _find_icon_in_locations("lotus-key-e.svg") or DistroAdapter.get_status_icon_path(
                active=False, icon_style="badge", flag_variant="us"
            )
        if variant == "uk":
            return _find_icon_in_locations("lotus-key-uk.svg") or DistroAdapter.get_status_icon_path(
                active=False, icon_style="flag", flag_variant="uk"
            )
        return _find_icon_in_locations("lotus-key-us.svg") or DistroAdapter.get_status_icon_path(
            active=False, icon_style="flag", flag_variant="us"
        )
    return DistroAdapter.get_status_icon_path(
        active=active, icon_style=style, flag_variant=variant
    )


class CharsetConverterDialog(Gtk.Dialog):
    """Bidirectional Vietnamese Charset Converter with Clipboard Undo."""

    CHARSET_ITEMS = [
        ("unicode", "cs_unicode"),
        ("tcvn3", "cs_tcvn3"),
        ("vni", "cs_vni_win"),
        ("combining", "cs_combining"),
    ]
    DST_CHARSET_ITEMS = CHARSET_ITEMS + [("ascii", "cs_ascii")]
    CASE_ITEMS = [
        ("none", "case_none"),
        ("upper", "case_upper"),
        ("lower", "case_lower"),
        ("title", "case_title"),
    ]

    def __init__(self, parent=None, lang: str = "vi"):
        super().__init__(
            title=tr(lang, "conv_title"),
            transient_for=parent,
            flags=0,
        )
        self.lang = normalize_lang(lang)
        self.get_style_context().add_class("lotus-window")
        self.set_default_size(520, 400)
        self.set_position(Gtk.WindowPosition.CENTER_ON_PARENT if parent else Gtk.WindowPosition.CENTER)

        self._prev_clipboard_text = None
        self._prev_textbox_text = None
        self._has_undo = False

        box = self.get_content_area()
        box.set_spacing(10)
        box.set_border_width(14)

        grid = Gtk.Grid()
        grid.set_row_spacing(8)
        grid.set_column_spacing(10)

        lbl_src = Gtk.Label(label=tr(self.lang, "conv_src_label"), xalign=0)
        self.combo_src = Gtk.ComboBoxText()
        for cid, key in self.CHARSET_ITEMS:
            self.combo_src.append(cid, tr(self.lang, key))
        self.combo_src.set_active_id("tcvn3")
        self.combo_src.set_hexpand(True)

        btn_swap = Gtk.Button(label=tr(self.lang, "conv_swap_btn"))
        btn_swap.get_style_context().add_class("lk-btn-neutral")
        btn_swap.connect("clicked", self._on_swap_clicked)

        lbl_dst = Gtk.Label(label=tr(self.lang, "conv_dst_label"), xalign=0)
        self.combo_dst = Gtk.ComboBoxText()
        for cid, key in self.DST_CHARSET_ITEMS:
            self.combo_dst.append(cid, tr(self.lang, key))
        self.combo_dst.set_active_id("unicode")
        self.combo_dst.set_hexpand(True)

        lbl_case = Gtk.Label(label=tr(self.lang, "conv_case_label"), xalign=0)
        self.combo_case = Gtk.ComboBoxText()
        for cid, key in self.CASE_ITEMS:
            self.combo_case.append(cid, tr(self.lang, key))
        self.combo_case.set_active_id("none")
        self.combo_case.set_hexpand(True)

        grid.attach(lbl_src, 0, 0, 1, 1)
        grid.attach(self.combo_src, 1, 0, 1, 1)
        grid.attach(btn_swap, 2, 0, 1, 2)
        grid.attach(lbl_dst, 0, 1, 1, 1)
        grid.attach(self.combo_dst, 1, 1, 1, 1)
        grid.attach(lbl_case, 0, 2, 1, 1)
        grid.attach(self.combo_case, 1, 2, 2, 1)
        box.pack_start(grid, False, False, 0)

        scroll = Gtk.ScrolledWindow()
        scroll.set_vexpand(True)
        scroll.set_shadow_type(Gtk.ShadowType.IN)
        self.text_view = Gtk.TextView()
        self.text_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        self.text_view.set_left_margin(8)
        self.text_view.set_right_margin(8)
        self.text_view.set_top_margin(8)
        self.text_view.set_bottom_margin(8)
        self.text_buffer = self.text_view.get_buffer()
        scroll.add(self.text_view)
        box.pack_start(scroll, True, True, 0)

        self.lbl_status = Gtk.Label(label=tr(self.lang, "conv_status_ready"), xalign=0)
        self.lbl_status.get_style_context().add_class("lk-text-secondary")
        self.lbl_status.set_line_wrap(True)
        box.pack_start(self.lbl_status, False, False, 0)

        act_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        btn_clip = Gtk.Button(label=tr(self.lang, "conv_btn_clipboard"))
        btn_clip.get_style_context().add_class("suggested-action")
        btn_clip.connect("clicked", self._on_convert_clipboard)

        btn_text = Gtk.Button(label=tr(self.lang, "conv_btn_text"))
        btn_text.get_style_context().add_class("lk-btn-neutral")
        btn_text.connect("clicked", self._on_convert_textbox)

        btn_copy = Gtk.Button(label=tr(self.lang, "conv_btn_copy"))
        btn_copy.get_style_context().add_class("lk-btn-neutral")
        btn_copy.connect("clicked", self._on_copy_result)

        self.btn_undo = Gtk.Button(label="Hoàn tác" if self.lang == "vi" else "Undo")
        self.btn_undo.get_style_context().add_class("lk-btn-neutral")
        self.btn_undo.set_sensitive(False)
        self.btn_undo.connect("clicked", self._on_undo_clicked)

        btn_close = Gtk.Button(label=tr(self.lang, "close"))
        btn_close.get_style_context().add_class("lk-btn-neutral")
        btn_close.connect("clicked", lambda _w: self.response(Gtk.ResponseType.CLOSE))

        act_box.pack_start(btn_clip, False, False, 0)
        act_box.pack_start(btn_text, False, False, 0)
        act_box.pack_start(btn_copy, False, False, 0)
        act_box.pack_start(self.btn_undo, False, False, 0)
        act_box.pack_end(btn_close, False, False, 0)
        box.pack_start(act_box, False, False, 0)

        self.show_all()

    def _on_swap_clicked(self, _btn):
        src_id = self.combo_src.get_active_id() or "unicode"
        dst_id = self.combo_dst.get_active_id() or "unicode"
        if dst_id == "ascii":
            dst_id = "unicode"
        self.combo_src.set_active_id(dst_id)
        self.combo_dst.set_active_id(src_id)

    def _get_params(self):
        src_id = self.combo_src.get_active_id() or "unicode"
        dst_id = self.combo_dst.get_active_id() or "unicode"
        case_id = self.combo_case.get_active_id() or "none"
        return src_id, dst_id, case_id

    def _get_dst_display_name(self, dst_id: str) -> str:
        for cid, key in self.DST_CHARSET_ITEMS:
            if cid == dst_id:
                return tr(self.lang, key)
        return dst_id.upper()

    def _record_undo_snapshot(self, prev_clipboard, prev_textbox):
        self._prev_clipboard_text = prev_clipboard
        self._prev_textbox_text = prev_textbox
        self._has_undo = True
        self.btn_undo.set_sensitive(True)

    def _on_convert_clipboard(self, _btn):
        clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
        clip_text = clipboard.wait_for_text()
        start, end = self.text_buffer.get_bounds()
        buf_text = self.text_buffer.get_text(start, end, True)
        raw_text = clip_text if clip_text else buf_text
        if not raw_text:
            self.lbl_status.set_text(tr(self.lang, "conv_status_empty"))
            return

        self._record_undo_snapshot(clip_text, buf_text)
        src_id, dst_id, case_id = self._get_params()
        converted = convert_vietnamese_text(raw_text, src_id, dst_id, case_id)
        self.text_buffer.set_text(converted)
        clipboard.set_text(converted, -1)
        clipboard.store()
        self.lbl_status.set_text(
            tr(self.lang, "conv_status_done", n=len(converted), dst=self._get_dst_display_name(dst_id))
        )

    def _on_convert_textbox(self, _btn):
        start, end = self.text_buffer.get_bounds()
        raw_text = self.text_buffer.get_text(start, end, True)
        if not raw_text:
            self.lbl_status.set_text(tr(self.lang, "conv_status_empty"))
            return

        clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
        clip_text = clipboard.wait_for_text()
        self._record_undo_snapshot(clip_text, raw_text)

        src_id, dst_id, case_id = self._get_params()
        converted = convert_vietnamese_text(raw_text, src_id, dst_id, case_id)
        self.text_buffer.set_text(converted)
        clipboard.set_text(converted, -1)
        clipboard.store()
        self.lbl_status.set_text(
            tr(self.lang, "conv_status_done", n=len(converted), dst=self._get_dst_display_name(dst_id))
        )

    def _on_copy_result(self, _btn):
        start, end = self.text_buffer.get_bounds()
        text = self.text_buffer.get_text(start, end, True)
        if text:
            clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
            clipboard.set_text(text, -1)
            clipboard.store()

    def _on_undo_clicked(self, _btn):
        if not self._has_undo:
            return
        clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
        if self._prev_clipboard_text is not None:
            clipboard.set_text(self._prev_clipboard_text, -1)
            clipboard.store()
        else:
            clipboard.clear()
        if self._prev_textbox_text is not None:
            self.text_buffer.set_text(self._prev_textbox_text)
        self._has_undo = False
        self.btn_undo.set_sensitive(False)
        self.lbl_status.set_text(
            "Đã hoàn tác bảng tạm và văn bản."
            if self.lang == "vi"
            else "Restored previous clipboard and text."
        )


class SetupPanel(Gtk.Window):
    ICON_STYLE_CHOICES = [
        ("flag", "ic_vn_flag"),
        ("monogram", "ic_monogram"),
        ("badge", "ic_badge"),
        ("lotus", "ic_lotus"),
        ("symbolic", "ic_symbolic"),
    ]
    OFF_VARIANT_CHOICES = [
        ("us", "ic_off_us"),
        ("uk", "ic_off_uk"),
        ("e", "ic_off_e"),
    ]

    def __init__(self):
        self.cfg = load_config()
        self.macros = load_macros()
        self.lang = normalize_lang(self.cfg.get("ui_lang", "vi"))
        self._building_ui = False
        self._macro_search_query = ""
        self._recording_macro_hotkey = False
        self._macro_hotkey_error_msg = ""

        apply_app_theme(self.cfg)

        super().__init__(title=tr(self.lang, "settings_title"))
        self.get_style_context().add_class("lotus-window")
        self.set_default_size(460, -1)
        self.set_size_request(460, -1)
        self.set_resizable(False)
        self.set_position(Gtk.WindowPosition.CENTER)

        pb = _load_brand_monogram_pixbuf(48)
        if pb is not None:
            self.set_icon(pb)

        self.connect("key-press-event", self._on_key_press)

        self.root_container = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.add(self.root_container)
        self._rebuild_ui()

    def _make_field_label(self, text: str) -> Gtk.Label:
        lbl = Gtk.Label(label=text, xalign=0)
        lbl.get_style_context().add_class("lk-field-label")
        lbl.set_size_request(LABEL_COL_WIDTH, -1)
        lbl.set_line_wrap(True)
        return lbl

    def _make_toggle_row(
        self,
        label_text: str,
        active: bool,
        callback,
        *,
        bottom_divider: bool = True,
    ) -> tuple:
        row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        row.get_style_context().add_class(
            "lk-toggle-row" if bottom_divider else "lk-toggle-row-last"
        )

        lbl = Gtk.Label(label=label_text, xalign=0)
        lbl.set_line_wrap(True)
        lbl.set_hexpand(True)

        sw = Gtk.Switch()
        sw.set_active(bool(active))
        sw.set_valign(Gtk.Align.CENTER)
        sw.connect("notify::active", callback)

        row.pack_start(lbl, True, True, 0)
        row.pack_end(sw, False, False, 0)
        return row, sw

    def _rebuild_ui(self, active_tab: int = 0):
        self._building_ui = True
        self._recording_macro_hotkey = False
        for child in self.root_container.get_children():
            self.root_container.remove(child)

        self.set_title(tr(self.lang, "settings_title"))

        main_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.root_container.pack_start(main_box, True, True, 0)

        # 1. Flush Header with Clean Monogram L·K + Title/Autosave + Single Toggle Anchor
        header_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        header_bar.get_style_context().add_class("lotus-header-bar")

        self.header_icon_img = Gtk.Image()
        self.header_icon_img.set_valign(Gtk.Align.CENTER)
        header_bar.pack_start(self.header_icon_img, False, False, 0)

        title_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        lbl_title = Gtk.Label(label=tr(self.lang, "app_name"), xalign=0)
        lbl_title.get_style_context().add_class("lotus-title")

        self.lbl_save_status = Gtk.Label(
            label="Đã lưu tự động" if self.lang == "vi" else "Saved automatically",
            xalign=0,
        )
        self.lbl_save_status.get_style_context().add_class("lk-save-status")
        self.lbl_save_status.set_ellipsize(Pango.EllipsizeMode.END)
        title_box.pack_start(lbl_title, False, False, 0)
        title_box.pack_start(self.lbl_save_status, False, False, 0)
        header_bar.pack_start(title_box, True, True, 0)

        # Single unified toggle button on the right (no duplicate pill + switch)
        self.btn_master_toggle = Gtk.Button()
        self.btn_master_toggle.get_style_context().add_class("lk-status-toggle")
        self.btn_master_toggle.set_valign(Gtk.Align.CENTER)
        self.btn_master_toggle.connect("clicked", self._on_master_toggle_clicked)

        toggle_inner = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=7)
        self.master_dot = Gtk.Box()
        self.master_dot.set_size_request(8, 8)
        self.master_dot.set_valign(Gtk.Align.CENTER)
        self.lbl_vn_state = Gtk.Label(xalign=0)
        toggle_inner.pack_start(self.master_dot, False, False, 0)
        toggle_inner.pack_start(self.lbl_vn_state, False, False, 0)
        self.btn_master_toggle.add(toggle_inner)

        header_bar.pack_end(self.btn_master_toggle, False, False, 0)
        main_box.pack_start(header_bar, False, False, 0)

        # 2. Flush Core Configuration Section
        self._build_core_section(main_box)

        # 3. Compact <-> Advanced Mode Expander Row
        is_compact = bool(self.cfg.get("compact_mode", True))
        expand_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        expand_bar.get_style_context().add_class("lk-expand-bar")
        self.btn_toggle_compact = Gtk.Button(
            label=tr(self.lang, "btn_expand_adv" if is_compact else "btn_collapse_adv")
        )
        self.btn_toggle_compact.get_style_context().add_class("lk-btn-neutral")
        self.btn_toggle_compact.get_style_context().add_class("lotus-expand-btn")
        self.btn_toggle_compact.set_hexpand(True)
        self.btn_toggle_compact.connect("clicked", self._on_toggle_compact_clicked)
        expand_bar.pack_start(self.btn_toggle_compact, True, True, 0)
        main_box.pack_start(expand_bar, False, False, 0)

        # 4. Advanced Notebook (4 Unnumbered Tabs: Quy tắc, Gõ tắt, Ứng dụng, Hệ thống)
        self.notebook = Gtk.Notebook()
        self._build_typing_tab()
        self._build_macro_tab()
        self._build_apps_tab()
        self._build_system_tab()
        main_box.pack_start(self.notebook, True, True, 0)

        # 5. Clean Footer (Max 3 clear controls)
        action_bar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        action_bar.get_style_context().add_class("lk-footer-bar")

        btn_conv = Gtk.Button(label=tr(self.lang, "converter_btn"))
        btn_conv.get_style_context().add_class("lk-btn-neutral")
        btn_conv.get_style_context().add_class("lk-compact-btn")
        btn_conv.connect("clicked", self._on_open_converter)

        btn_reset = Gtk.Button(label=tr(self.lang, "reset_default"))
        btn_reset.get_style_context().add_class("lk-btn-neutral")
        btn_reset.get_style_context().add_class("lk-compact-btn")
        btn_reset.connect("clicked", self._on_reset_defaults)

        btn_close = Gtk.Button(label=tr(self.lang, "close"))
        btn_close.get_style_context().add_class("lk-btn-neutral")
        btn_close.get_style_context().add_class("lk-compact-btn")
        btn_close.connect("clicked", lambda _w: self.close())

        action_bar.pack_start(btn_conv, False, False, 0)
        action_bar.pack_end(btn_close, False, False, 0)
        action_bar.pack_end(btn_reset, False, False, 0)
        main_box.pack_end(action_bar, False, False, 0)

        self._refresh_header_and_icon_previews()
        self._refresh_im_pills()
        self._refresh_appearance_controls()
        self.root_container.show_all()
        self._sync_custom_accent_row_visibility()
        self._sync_off_pair_sensitivity()
        self._sync_macro_trigger_ui()
        self.notebook.set_current_page(active_tab)
        self.notebook.set_visible(not is_compact)
        self._building_ui = False

    def _build_core_section(self, parent_box: Gtk.Box):
        section = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        section.get_style_context().add_class("lk-section")

        grid = Gtk.Grid()
        grid.set_row_spacing(8)
        grid.set_column_spacing(10)
        section.pack_start(grid, False, False, 0)

        # Row 0: Segmented Input Method Pills (neutral elevated active thumb)
        lbl_im = self._make_field_label(tr(self.lang, "lbl_input_method"))
        im_track = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        im_track.get_style_context().add_class("lk-seg-track")
        im_track.set_homogeneous(True)
        im_track.set_hexpand(True)
        self.im_pills = []
        for idx, key in ((0, "im_telex"), (1, "im_vni"), (2, "im_telex_vni")):
            btn = Gtk.Button(label=tr(self.lang, key))
            btn.get_style_context().add_class("mode-btn")
            btn.connect("clicked", lambda _w, v=idx: self._on_im_pill_clicked(v))
            self.im_pills.append((idx, btn))
            im_track.pack_start(btn, True, True, 0)
        grid.attach(lbl_im, 0, 0, 1, 1)
        grid.attach(im_track, 1, 0, 1, 1)

        # Row 1: Charset
        lbl_cs = self._make_field_label(tr(self.lang, "lbl_charset"))
        self.combo_cs = Gtk.ComboBoxText()
        charsets = [
            ("0", tr(self.lang, "cs_unicode")),
            ("31", tr(self.lang, "cs_combining")),
            ("27", tr(self.lang, "cs_tcvn3")),
            ("34", tr(self.lang, "cs_vni_win")),
        ]
        for cid, name in charsets:
            self.combo_cs.append(cid, name)
        raw_cs = int(self.cfg.get("charset", 0))
        curr_cs = str({9: 31, 5: 27, 12: 34}.get(raw_cs, raw_cs))
        if not self.combo_cs.set_active_id(curr_cs if curr_cs in ("0", "31", "27", "34") else "0"):
            self.combo_cs.set_active_id("0")
        self.combo_cs.set_hexpand(True)
        self.combo_cs.connect("changed", lambda _w: self._on_instant_setting_changed())
        grid.attach(lbl_cs, 0, 1, 1, 1)
        grid.attach(self.combo_cs, 1, 1, 1, 1)

        # Row 2: Toggle Key
        lbl_toggle = self._make_field_label(tr(self.lang, "lbl_toggle_key"))
        self.combo_toggle = Gtk.ComboBoxText()
        toggles = [
            ("Both", tr(self.lang, "tg_both")),
            ("Control+Shift", tr(self.lang, "tg_ctrl_shift")),
            ("Alt+Z", tr(self.lang, "tg_alt_z")),
            ("Shift+Space", tr(self.lang, "tg_shift_space")),
            ("None", tr(self.lang, "tg_none")),
        ]
        for val, name in toggles:
            self.combo_toggle.append(val, name)
        curr_toggle = self.cfg.get("toggle_key", "Both")
        if not self.combo_toggle.set_active_id(curr_toggle):
            self.combo_toggle.set_active_id("Both")
        self.combo_toggle.set_hexpand(True)
        self.combo_toggle.connect("changed", lambda _w: self._on_instant_setting_changed())
        grid.attach(lbl_toggle, 0, 2, 1, 1)
        grid.attach(self.combo_toggle, 1, 2, 1, 1)

        # Row 3: Tray Icon Style + ON/OFF Preview
        lbl_ic = self._make_field_label(tr(self.lang, "lbl_icon_style"))
        ic_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        self.combo_icon_style = Gtk.ComboBoxText()
        curr_style = str(self.cfg.get("icon_style", "flag")).lower().strip()
        for st_code, label_key in self.ICON_STYLE_CHOICES:
            self.combo_icon_style.append(st_code, tr(self.lang, label_key))
        if not self.combo_icon_style.set_active_id(curr_style):
            self.combo_icon_style.set_active_id("flag")
        self.combo_icon_style.set_hexpand(True)
        self.combo_icon_style.connect("changed", self._on_icon_style_changed)

        preview_pill = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=4)
        preview_pill.get_style_context().add_class("lk-elevated")
        preview_pill.set_margin_top(1)
        preview_pill.set_margin_bottom(1)
        self.preview_on_img = Gtk.Image()
        self.preview_off_img = Gtk.Image()
        lbl_sep = Gtk.Label(label="/")
        lbl_sep.get_style_context().add_class("lk-text-secondary")
        preview_pill.pack_start(self.preview_on_img, False, False, 5)
        preview_pill.pack_start(lbl_sep, False, False, 0)
        preview_pill.pack_start(self.preview_off_img, False, False, 5)

        ic_row.pack_start(self.combo_icon_style, True, True, 0)
        ic_row.pack_start(preview_pill, False, False, 0)
        grid.attach(lbl_ic, 0, 3, 1, 1)
        grid.attach(ic_row, 1, 3, 1, 1)

        # Row 4: Off-State Icon Variant ("Khi tắt gõ Việt": US / UK / Neutral E)
        lbl_off = self._make_field_label(tr(self.lang, "lbl_off_pair"))
        self.combo_flag_variant = Gtk.ComboBoxText()
        curr_flag_var = str(self.cfg.get("flag_variant", "us")).lower().strip()
        for fv_code, label_key in self.OFF_VARIANT_CHOICES:
            self.combo_flag_variant.append(fv_code, tr(self.lang, label_key))
        if not self.combo_flag_variant.set_active_id(curr_flag_var):
            self.combo_flag_variant.set_active_id("us")
        self.combo_flag_variant.set_hexpand(True)
        self.combo_flag_variant.connect("changed", self._on_icon_style_changed)
        grid.attach(lbl_off, 0, 4, 1, 1)
        grid.attach(self.combo_flag_variant, 1, 4, 1, 1)

        # Flush Hairline Core Toggle Rows (zero nested cards)
        switch_stack = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        row_mod, self.sw_modern = self._make_toggle_row(
            tr(self.lang, "opt_modern"),
            self.cfg.get("modern_tone_style", True),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=True,
        )
        row_bil, self.sw_bilingual = self._make_toggle_row(
            tr(self.lang, "opt_bilingual"),
            self.cfg.get("auto_correct", True),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=False,
        )
        switch_stack.pack_start(row_mod, False, False, 0)
        switch_stack.pack_start(row_bil, False, False, 0)
        section.pack_start(switch_stack, False, False, 0)

        parent_box.pack_start(section, False, False, 0)

    def _build_typing_tab(self):
        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scroll.set_min_content_height(260)

        tab_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        scroll.add(tab_box)

        # Section 1: Typing behavior & restore key
        sec_out = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        sec_out.get_style_context().add_class("lk-section")
        lbl_out_head = Gtk.Label(label=tr(self.lang, "frame_output"), xalign=0)
        lbl_out_head.get_style_context().add_class("lk-section-title")
        sec_out.pack_start(lbl_out_head, False, False, 0)

        grid_out = Gtk.Grid()
        grid_out.set_row_spacing(6)
        grid_out.set_column_spacing(10)
        sec_out.pack_start(grid_out, False, False, 0)

        lbl_out = self._make_field_label(tr(self.lang, "lbl_output_mode"))
        self.combo_output_mode = Gtk.ComboBoxText()
        for oid, key in [
            ("preedit", "out_preedit"),
            ("surrounding", "out_surrounding"),
            ("forward", "out_forward"),
        ]:
            self.combo_output_mode.append(oid, tr(self.lang, key))
        curr_mode = self.cfg.get("output_mode", "preedit")
        self.combo_output_mode.set_active_id(
            curr_mode if curr_mode in ("preedit", "surrounding", "forward") else "preedit"
        )
        self.combo_output_mode.set_hexpand(True)
        self.combo_output_mode.connect("changed", lambda _w: self._on_instant_setting_changed())

        lbl_rk = self._make_field_label(tr(self.lang, "lbl_restore_key"))
        self.combo_restore = Gtk.ComboBoxText()
        for cid, key in [
            ("esc", "rk_esc"),
            ("shift_backspace", "rk_shift_bs"),
            ("none", "rk_none"),
        ]:
            self.combo_restore.append(cid, tr(self.lang, key))
        curr_rk = self.cfg.get("restore_key", "esc")
        self.combo_restore.set_active_id(curr_rk if curr_rk in ("esc", "shift_backspace", "none") else "esc")
        self.combo_restore.set_hexpand(True)
        self.combo_restore.connect("changed", lambda _w: self._on_instant_setting_changed())

        grid_out.attach(lbl_out, 0, 0, 1, 1)
        grid_out.attach(self.combo_output_mode, 1, 0, 1, 1)
        grid_out.attach(lbl_rk, 0, 1, 1, 1)
        grid_out.attach(self.combo_restore, 1, 1, 1, 1)
        tab_box.pack_start(sec_out, False, False, 0)

        # Section 2: Flush hairline toggle rows for Spelling & Typing Rules
        sec_opts = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        sec_opts.get_style_context().add_class("lk-section-flat")
        lbl_opts_head = Gtk.Label(label=tr(self.lang, "frame_options"), xalign=0)
        lbl_opts_head.get_style_context().add_class("lk-section-title")
        lbl_opts_head.set_margin_bottom(4)
        sec_opts.pack_start(lbl_opts_head, False, False, 0)

        r_free, self.sw_free = self._make_toggle_row(
            tr(self.lang, "opt_free_tone"),
            self.cfg.get("free_tone_marking", True),
            lambda _w, _g: self._on_instant_setting_changed(),
        )
        r_w2u, self.sw_w2u = self._make_toggle_row(
            tr(self.lang, "opt_w2u"),
            self.cfg.get("w2u", True),
            lambda _w, _g: self._on_instant_setting_changed(),
        )
        r_br, self.sw_bracket = self._make_toggle_row(
            tr(self.lang, "opt_bracket"),
            self.cfg.get("bracket_transform", True),
            lambda _w, _g: self._on_instant_setting_changed(),
        )
        r_qt, self.sw_quick_telex = self._make_toggle_row(
            tr(self.lang, "opt_quick_telex"),
            self.cfg.get("quick_telex", False),
            lambda _w, _g: self._on_instant_setting_changed(),
        )
        r_ul, self.sw_underline = self._make_toggle_row(
            tr(self.lang, "opt_underline"),
            self.cfg.get("preedit_underline", False),
            lambda _w, _g: self._on_instant_setting_changed(),
        )
        r_gm, self.sw_menu_grave = self._make_toggle_row(
            tr(self.lang, "opt_grave_menu"),
            self.cfg.get("mode_menu_key", "grave") == "grave",
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=False,
        )

        for r in (r_free, r_w2u, r_br, r_qt, r_ul, r_gm):
            sec_opts.pack_start(r, False, False, 0)

        tab_box.pack_start(sec_opts, False, False, 0)
        self.notebook.append_page(scroll, Gtk.Label(label=tr(self.lang, "tab_typing")))

    def _build_macro_tab(self):
        macro_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        macro_box.set_border_width(12)

        # Row 1: Flush enable toggle + Trigger Mode (Phương án A)
        row_enable, self.sw_macro_enabled = self._make_toggle_row(
            tr(self.lang, "opt_macro_enable"),
            self.cfg.get("macro_enabled", True),
            lambda _w, _g: self._on_macro_enabled_toggled(),
            bottom_divider=True,
        )
        macro_box.pack_start(row_enable, False, False, 0)

        trigger_card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        trigger_card.get_style_context().add_class("lk-trigger-card")

        row_mode = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        lbl_trig_mode = self._make_field_label(tr(self.lang, "lbl_macro_trigger_mode"))
        mode_track = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        mode_track.get_style_context().add_class("lk-seg-track")
        mode_track.set_homogeneous(True)
        mode_track.set_hexpand(True)
        self.macro_trigger_pills = []
        for mid, mkey in (("auto", "macro_mode_auto"), ("hotkey", "macro_mode_hotkey")):
            btn = Gtk.Button(label=tr(self.lang, mkey))
            btn.get_style_context().add_class("mode-btn")
            btn.connect("clicked", lambda _w, v=mid: self._on_macro_trigger_mode_clicked(v))
            self.macro_trigger_pills.append((mid, btn))
            mode_track.pack_start(btn, True, True, 0)
        row_mode.pack_start(lbl_trig_mode, False, False, 0)
        row_mode.pack_start(mode_track, True, True, 0)
        trigger_card.pack_start(row_mode, False, False, 0)

        self.lbl_macro_trigger_hint = Gtk.Label(xalign=0)
        self.lbl_macro_trigger_hint.get_style_context().add_class("lk-save-status")
        self.lbl_macro_trigger_hint.set_line_wrap(True)
        trigger_card.pack_start(self.lbl_macro_trigger_hint, False, False, 0)

        # Hotkey picker & preset chips (visible when mode == "hotkey")
        self.macro_hotkey_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.macro_hotkey_box.set_no_show_all(True)

        row_hk = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        lbl_hk = self._make_field_label(tr(self.lang, "lbl_macro_trigger_key"))

        self.btn_macro_hotkey_record = Gtk.Button()
        self.btn_macro_hotkey_record.get_style_context().add_class("lk-hotkey-btn")
        self.btn_macro_hotkey_record.set_hexpand(True)
        self.btn_macro_hotkey_record.set_can_focus(True)
        self.btn_macro_hotkey_record.connect("clicked", self._on_macro_hotkey_record_clicked)
        self.btn_macro_hotkey_record.connect("key-press-event", self._on_macro_hotkey_key_press)
        self.btn_macro_hotkey_record.connect("key-release-event", self._on_macro_hotkey_key_release)
        self.btn_macro_hotkey_record.connect("focus-out-event", self._on_macro_hotkey_focus_out)

        self.btn_macro_hotkey_reset = Gtk.Button(label=tr(self.lang, "btn_macro_key_reset"))
        self.btn_macro_hotkey_reset.get_style_context().add_class("lk-btn-neutral")
        self.btn_macro_hotkey_reset.connect("clicked", self._on_macro_hotkey_reset_clicked)

        row_hk.pack_start(lbl_hk, False, False, 0)
        row_hk.pack_start(self.btn_macro_hotkey_record, True, True, 0)
        row_hk.pack_start(self.btn_macro_hotkey_reset, False, False, 0)
        self.macro_hotkey_box.pack_start(row_hk, False, False, 0)

        row_presets = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        lbl_presets = self._make_field_label(tr(self.lang, "lbl_macro_key_presets"))
        lbl_presets.set_valign(Gtk.Align.START)
        lbl_presets.set_margin_top(3)
        preset_flow = Gtk.FlowBox()
        preset_flow.set_selection_mode(Gtk.SelectionMode.NONE)
        preset_flow.set_max_children_per_line(5)
        preset_flow.set_min_children_per_line(2)
        preset_flow.set_row_spacing(4)
        preset_flow.set_column_spacing(4)
        preset_flow.set_homogeneous(False)
        preset_flow.set_hexpand(True)

        self.macro_preset_chips = []
        for canon_key, display_label in (
            ("Tab", "Tab"),
            ("Ctrl+Space", "Ctrl + Space"),
            ("Shift+Space", "Shift + Space"),
            ("Alt+Space", "Alt + Space"),
            ("F2", "F2"),
        ):
            chip = Gtk.Button(label=display_label)
            chip.get_style_context().add_class("lk-preset-chip")
            chip.connect("clicked", lambda _w, ck=canon_key: self._on_macro_preset_clicked(ck))
            self.macro_preset_chips.append((canon_key, chip))
            preset_flow.add(chip)

        row_presets.pack_start(lbl_presets, False, False, 0)
        row_presets.pack_start(preset_flow, True, True, 0)
        self.macro_hotkey_box.pack_start(row_presets, False, False, 0)

        self.lbl_macro_hotkey_status = Gtk.Label(xalign=0)
        self.lbl_macro_hotkey_status.set_line_wrap(True)
        self.lbl_macro_hotkey_status.set_no_show_all(True)
        self.lbl_macro_hotkey_status.hide()
        self.macro_hotkey_box.pack_start(self.lbl_macro_hotkey_status, False, False, 0)

        trigger_card.pack_start(self.macro_hotkey_box, False, False, 0)
        macro_box.pack_start(trigger_card, False, False, 0)

        toolbar = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        self.entry_macro_search = Gtk.SearchEntry()
        self.entry_macro_search.set_placeholder_text(tr(self.lang, "ph_macro_search"))
        self.entry_macro_search.set_hexpand(True)
        if self._macro_search_query:
            self.entry_macro_search.set_text(self._macro_search_query)
        self.entry_macro_search.connect("search-changed", self._on_macro_search_changed)
        self.entry_macro_search.connect("changed", self._on_macro_search_changed)

        self.chk_macro_cap = Gtk.CheckButton(label=tr(self.lang, "opt_macro_cap"))
        self.chk_macro_cap.set_active(self.cfg.get("auto_capitalize_macro", True))
        self.chk_macro_cap.connect("toggled", lambda _w: self._on_instant_setting_changed())

        self.chk_macro_off = Gtk.CheckButton(label=tr(self.lang, "opt_macro_off"))
        self.chk_macro_off.set_active(self.cfg.get("macro_in_off_mode", False))
        self.chk_macro_off.connect("toggled", lambda _w: self._on_instant_setting_changed())

        self.btn_macro_rules = Gtk.MenuButton(label=tr(self.lang, "btn_macro_rules"))
        self.btn_macro_rules.get_style_context().add_class("lk-btn-neutral")
        pop_rules = Gtk.Popover()
        box_rules = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        box_rules.set_border_width(10)
        box_rules.pack_start(self.chk_macro_cap, False, False, 0)
        box_rules.pack_start(self.chk_macro_off, False, False, 0)
        box_rules.show_all()
        pop_rules.add(box_rules)
        self.btn_macro_rules.set_popover(pop_rules)

        self.btn_macro_io = Gtk.MenuButton(label=tr(self.lang, "btn_macro_io"))
        self.btn_macro_io.get_style_context().add_class("lk-btn-neutral")
        pop_io = Gtk.Popover()
        box_io = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        box_io.set_border_width(8)
        btn_import = Gtk.Button(label=tr(self.lang, "btn_macro_import"))
        btn_import.get_style_context().add_class("lk-btn-neutral")
        btn_import.connect(
            "clicked",
            lambda w: (pop_io.popdown(), pop_io.hide(), self.btn_macro_io.set_active(False), self._on_import_macros(w)),
        )
        btn_export = Gtk.Button(label=tr(self.lang, "btn_macro_export"))
        btn_export.get_style_context().add_class("lk-btn-neutral")
        btn_export.connect(
            "clicked",
            lambda w: (pop_io.popdown(), pop_io.hide(), self.btn_macro_io.set_active(False), self._on_export_macros(w)),
        )
        box_io.pack_start(btn_import, False, False, 0)
        box_io.pack_start(btn_export, False, False, 0)
        box_io.show_all()
        pop_io.add(box_io)
        self.btn_macro_io.set_popover(pop_io)

        toolbar.pack_start(self.entry_macro_search, True, True, 0)
        toolbar.pack_start(self.btn_macro_rules, False, False, 0)
        toolbar.pack_start(self.btn_macro_io, False, False, 0)
        macro_box.pack_start(toolbar, False, False, 0)

        # Row 2: Add / Update / Delete
        entry_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        self.entry_macro_key = Gtk.Entry()
        self.entry_macro_key.set_placeholder_text(tr(self.lang, "ph_macro_key"))
        self.entry_macro_key.set_width_chars(10)
        self.entry_macro_key.connect("changed", lambda _w: self._clear_macro_error())
        self.entry_macro_key.connect("activate", lambda _w: self._on_add_macro())

        self.entry_macro_val = Gtk.Entry()
        self.entry_macro_val.set_placeholder_text(tr(self.lang, "ph_macro_val"))
        self.entry_macro_val.set_hexpand(True)
        self.entry_macro_val.connect("changed", lambda _w: self._clear_macro_error())
        self.entry_macro_val.connect("activate", lambda _w: self._on_add_macro())

        btn_add = Gtk.Button(label=tr(self.lang, "btn_macro_add"))
        btn_add.get_style_context().add_class("suggested-action")
        btn_add.connect("clicked", lambda _w: self._on_add_macro())

        btn_del = Gtk.Button(label=tr(self.lang, "btn_macro_del"))
        btn_del.get_style_context().add_class("lk-btn-neutral")
        btn_del.connect("clicked", lambda _w: self._on_delete_macro())

        entry_box.pack_start(self.entry_macro_key, False, False, 0)
        entry_box.pack_start(self.entry_macro_val, True, True, 0)
        entry_box.pack_start(btn_add, False, False, 0)
        entry_box.pack_start(btn_del, False, False, 0)
        macro_box.pack_start(entry_box, False, False, 0)

        # Inline Validation Error Label
        self.lbl_macro_error = Gtk.Label(xalign=0)
        self.lbl_macro_error.get_style_context().add_class("lotus-error")
        self.lbl_macro_error.set_line_wrap(True)
        self.lbl_macro_error.set_no_show_all(True)
        self.lbl_macro_error.hide()
        macro_box.pack_start(self.lbl_macro_error, False, False, 0)

        # TreeView
        self.macro_store = Gtk.ListStore(str, str)
        for item in self.macros:
            self.macro_store.append([item.get("key", ""), item.get("value", "")])

        self.macro_filter = self.macro_store.filter_new()
        self.macro_filter.set_visible_func(self._macro_filter_func)

        scroll = Gtk.ScrolledWindow()
        scroll.set_vexpand(True)
        scroll.set_min_content_height(140)
        scroll.set_shadow_type(Gtk.ShadowType.IN)

        self.macro_tree = Gtk.TreeView(model=self.macro_filter)
        col_key = Gtk.TreeViewColumn(tr(self.lang, "col_macro_key"), Gtk.CellRendererText(), text=0)
        col_key.set_min_width(100)
        self.macro_tree.append_column(col_key)

        col_val = Gtk.TreeViewColumn(tr(self.lang, "col_macro_val"), Gtk.CellRendererText(), text=1)
        col_val.set_expand(True)
        self.macro_tree.append_column(col_val)

        self.macro_tree.get_selection().connect("changed", self._on_macro_row_selected)
        scroll.add(self.macro_tree)
        macro_box.pack_start(scroll, True, True, 0)

        self.lbl_tab_macro = Gtk.Label(label=tr(self.lang, "tab_macro"))
        self.notebook.append_page(macro_box, self.lbl_tab_macro)

    def _build_apps_tab(self):
        app_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)

        # Smart switching section
        sec_smart = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        sec_smart.get_style_context().add_class("lk-section")
        lbl_smart = Gtk.Label(label=tr(self.lang, "frame_app_smart"), xalign=0)
        lbl_smart.get_style_context().add_class("lk-section-title")
        lbl_smart.set_margin_bottom(4)
        sec_smart.pack_start(lbl_smart, False, False, 0)

        r_per_app, self.sw_per_app = self._make_toggle_row(
            tr(self.lang, "opt_per_app"),
            self.cfg.get("per_app_remember", True),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=True,
        )
        r_url, self.sw_disable_url = self._make_toggle_row(
            tr(self.lang, "opt_disable_url"),
            self.cfg.get("auto_disable_url_bar", True),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=False,
        )
        sec_smart.pack_start(r_per_app, False, False, 0)
        sec_smart.pack_start(r_url, False, False, 0)
        app_box.pack_start(sec_smart, False, False, 0)

        # Excluded apps section
        sec_excl = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        sec_excl.get_style_context().add_class("lk-section-flat")
        lbl_excl = Gtk.Label(label=tr(self.lang, "frame_app_exclude"), xalign=0)
        lbl_excl.get_style_context().add_class("lk-section-title")
        sec_excl.pack_start(lbl_excl, False, False, 0)

        add_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        self.entry_app_exclude = Gtk.Entry()
        self.entry_app_exclude.set_placeholder_text(tr(self.lang, "ph_app_exclude"))
        self.entry_app_exclude.set_hexpand(True)
        self.entry_app_exclude.connect("activate", lambda _w: self._on_add_excluded_app())

        btn_add_app = Gtk.Button(label=tr(self.lang, "btn_app_add"))
        btn_add_app.get_style_context().add_class("suggested-action")
        btn_add_app.connect("clicked", lambda _w: self._on_add_excluded_app())

        btn_del_app = Gtk.Button(label=tr(self.lang, "btn_app_del"))
        btn_del_app.get_style_context().add_class("lk-btn-neutral")
        btn_del_app.connect("clicked", lambda _w: self._on_del_excluded_app())

        add_row.pack_start(self.entry_app_exclude, True, True, 0)
        add_row.pack_start(btn_add_app, False, False, 0)
        add_row.pack_start(btn_del_app, False, False, 0)
        sec_excl.pack_start(add_row, False, False, 0)

        self.btn_app_presets = Gtk.MenuButton(label=tr(self.lang, "btn_app_presets"))
        self.btn_app_presets.get_style_context().add_class("lk-btn-neutral")
        self.btn_app_presets.set_halign(Gtk.Align.START)
        pop_presets = Gtk.Popover()
        box_presets = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        box_presets.set_border_width(8)

        preset_defs = [
            ("btn_app_preset_term", ["kitty", "Alacritty", "wezterm", "foot", "gnome-terminal-server", "konsole"]),
            ("btn_app_preset_ide", ["code", "codium", "cursor", "jetbrains-idea", "nvim-qt"]),
            ("btn_app_preset_games", ["steam", "lutris", "heroic", "prismlauncher"]),
            ("btn_app_preset_pass", ["keepassxc", "bitwarden", "1password"]),
        ]
        for label_key, app_list in preset_defs:
            btn_p = Gtk.Button(label=tr(self.lang, label_key))
            btn_p.get_style_context().add_class("lk-btn-neutral")
            btn_p.connect(
                "clicked",
                lambda _w, apps=app_list: (
                    pop_presets.popdown(),
                    pop_presets.hide(),
                    self.btn_app_presets.set_active(False),
                    self._add_app_presets(apps),
                ),
            )
            box_presets.pack_start(btn_p, False, False, 0)

        box_presets.show_all()
        pop_presets.add(box_presets)
        self.btn_app_presets.set_popover(pop_presets)
        sec_excl.pack_start(self.btn_app_presets, False, False, 0)

        self.excl_store = Gtk.ListStore(str)
        for app_name in self.cfg.get("excluded_apps", DEFAULT_EXCLUDED_APPS):
            if app_name:
                self.excl_store.append([str(app_name)])

        scroll = Gtk.ScrolledWindow()
        scroll.set_vexpand(True)
        scroll.set_min_content_height(110)
        scroll.set_shadow_type(Gtk.ShadowType.IN)

        self.excl_tree = Gtk.TreeView(model=self.excl_store)
        col_title = "Ứng dụng" if self.lang == "vi" else "Application"
        col = Gtk.TreeViewColumn(col_title, Gtk.CellRendererText(), text=0)
        col.set_expand(True)
        self.excl_tree.append_column(col)
        scroll.add(self.excl_tree)
        sec_excl.pack_start(scroll, True, True, 0)

        app_box.pack_start(sec_excl, True, True, 0)
        self.notebook.append_page(app_box, Gtk.Label(label=tr(self.lang, "tab_apps")))

    def _build_system_tab(self):
        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scroll.set_min_content_height(260)

        sys_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        scroll.add(sys_box)

        # Section 1: Adaptive Appearance & Language
        sec_app = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        sec_app.get_style_context().add_class("lk-section")
        lbl_app_head = Gtk.Label(label=tr(self.lang, "frame_appearance"), xalign=0)
        lbl_app_head.get_style_context().add_class("lk-section-title")
        sec_app.pack_start(lbl_app_head, False, False, 0)

        grid_app = Gtk.Grid()
        grid_app.set_row_spacing(6)
        grid_app.set_column_spacing(10)
        sec_app.pack_start(grid_app, False, False, 0)

        # Language Selector
        lbl_lang = self._make_field_label(tr(self.lang, "lang_label"))
        self.combo_lang = Gtk.ComboBoxText()
        self.combo_lang.append("vi", tr(self.lang, "lang_vi"))
        self.combo_lang.append("en", tr(self.lang, "lang_en"))
        self.combo_lang.set_active_id(self.lang)
        self.combo_lang.set_hexpand(True)
        self.combo_lang.connect("changed", self._on_lang_combo_changed)
        grid_app.attach(lbl_lang, 0, 0, 1, 1)
        grid_app.attach(self.combo_lang, 1, 0, 1, 1)

        # Theme Mode Pills (Theo máy / Tối / Sáng)
        lbl_theme = self._make_field_label(tr(self.lang, "lbl_theme"))
        theme_track = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        theme_track.get_style_context().add_class("lk-seg-track")
        theme_track.set_homogeneous(True)
        theme_track.set_hexpand(True)
        self.theme_pills = []
        for tid, key in (("auto", "theme_auto"), ("dark", "theme_dark"), ("light", "theme_light")):
            btn = Gtk.Button(label=tr(self.lang, key))
            btn.get_style_context().add_class("mode-btn")
            btn.connect("clicked", lambda _w, v=tid: self._on_theme_pill_clicked(v))
            self.theme_pills.append((tid, btn))
            theme_track.pack_start(btn, True, True, 0)
        grid_app.attach(lbl_theme, 0, 1, 1, 1)
        grid_app.attach(theme_track, 1, 1, 1, 1)

        # Accent Source Pills (Theo máy / Hồng sen / Tự chọn)
        lbl_acc = self._make_field_label(tr(self.lang, "lbl_accent_source"))
        acc_track = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        acc_track.get_style_context().add_class("lk-seg-track")
        acc_track.set_homogeneous(True)
        acc_track.set_hexpand(True)
        self.accent_pills = []
        for aid, key in (("system", "accent_system"), ("lotus", "accent_lotus"), ("custom", "accent_custom")):
            btn = Gtk.Button(label=tr(self.lang, key))
            btn.get_style_context().add_class("mode-btn")
            btn.connect("clicked", lambda _w, v=aid: self._on_accent_source_clicked(v))
            self.accent_pills.append((aid, btn))
            acc_track.pack_start(btn, True, True, 0)
        grid_app.attach(lbl_acc, 0, 2, 1, 1)
        grid_app.attach(acc_track, 1, 2, 1, 1)

        # Custom Hex Color Picker Row (visible when accent_source == "custom")
        self.custom_accent_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        self.custom_accent_row.set_no_show_all(True)
        lbl_custom = self._make_field_label(tr(self.lang, "lbl_accent_custom"))
        custom_ctrl = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        custom_ctrl.set_hexpand(True)

        self.btn_accent_color = Gtk.ColorButton()
        self.btn_accent_color.set_title(tr(self.lang, "lbl_accent_custom"))
        custom_hex = parse_hex(self.cfg.get("accent_custom_hex"), LOTUS_BRAND_HEX) or LOTUS_BRAND_HEX
        rgba = Gdk.RGBA()
        if rgba.parse(custom_hex):
            self.btn_accent_color.set_rgba(rgba)
        self.btn_accent_color.connect("color-set", self._on_custom_color_picked)

        self.entry_accent_hex = Gtk.Entry()
        self.entry_accent_hex.set_text(custom_hex)
        self.entry_accent_hex.set_width_chars(9)
        self.entry_accent_hex.set_max_length(7)
        self.entry_accent_hex.connect("activate", self._on_custom_hex_entered)
        self.entry_accent_hex.connect("focus-out-event", lambda _w, _e: self._on_custom_hex_entered(None) or False)

        custom_ctrl.pack_start(self.btn_accent_color, False, False, 0)
        custom_ctrl.pack_start(self.entry_accent_hex, True, True, 0)
        self.custom_accent_row.pack_start(lbl_custom, False, False, 0)
        self.custom_accent_row.pack_start(custom_ctrl, True, True, 0)
        sec_app.pack_start(self.custom_accent_row, False, False, 0)

        # Surface Style Pills (Thích ứng / Đục chuẩn)
        lbl_surf = self._make_field_label(tr(self.lang, "lbl_surface_style"))
        surf_track = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        surf_track.get_style_context().add_class("lk-seg-track")
        surf_track.set_homogeneous(True)
        surf_track.set_hexpand(True)
        self.surface_pills = []
        for sid, key in (("adaptive", "surface_adaptive"), ("solid", "surface_solid")):
            btn = Gtk.Button(label=tr(self.lang, key))
            btn.get_style_context().add_class("mode-btn")
            btn.connect("clicked", lambda _w, v=sid: self._on_surface_style_clicked(v))
            self.surface_pills.append((sid, btn))
            surf_track.pack_start(btn, True, True, 0)
        grid_app.attach(lbl_surf, 0, 3, 1, 1)
        grid_app.attach(surf_track, 1, 3, 1, 1)

        # Tint tray icon toggle
        r_tint, self.sw_tint_tray = self._make_toggle_row(
            tr(self.lang, "opt_tint_tray"),
            self.cfg.get("tint_badge_icon", False),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=False,
        )
        sec_app.pack_start(r_tint, False, False, 0)
        sys_box.pack_start(sec_app, False, False, 0)

        # Section 2: System & Startup
        sec_sys = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        sec_sys.get_style_context().add_class("lk-section-flat")
        lbl_sys_head = Gtk.Label(label=tr(self.lang, "frame_system"), xalign=0)
        lbl_sys_head.get_style_context().add_class("lk-section-title")
        sec_sys.pack_start(lbl_sys_head, False, False, 0)

        fw_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        lbl_fw = self._make_field_label(tr(self.lang, "lbl_framework"))
        self.combo_fw = Gtk.ComboBoxText()
        fw_keys = [
            ("auto", tr(self.lang, "fw_auto")),
            ("ibus", tr(self.lang, "fw_ibus")),
            ("fcitx5", tr(self.lang, "fw_fcitx5")),
            ("uinput", tr(self.lang, "fw_uinput")),
        ]
        for fw_id, fw_label in fw_keys:
            self.combo_fw.append(fw_id, fw_label)
        curr_fw = str(self.cfg.get("im_framework", "auto"))
        if not self.combo_fw.set_active_id(curr_fw if curr_fw in ("auto", "ibus", "fcitx5", "uinput") else "auto"):
            self.combo_fw.set_active_id("auto")
        self.combo_fw.set_hexpand(True)
        self.combo_fw.connect("changed", self._on_framework_changed)
        fw_row.pack_start(lbl_fw, False, False, 0)
        fw_row.pack_start(self.combo_fw, True, True, 0)
        sec_sys.pack_start(fw_row, False, False, 0)

        r_auto, self.sw_autostart = self._make_toggle_row(
            tr(self.lang, "opt_autostart"),
            self.cfg.get("autostart", True),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=True,
        )
        r_snd, self.sw_sound = self._make_toggle_row(
            tr(self.lang, "opt_sound_enabled"),
            self.cfg.get("sound_enabled", True),
            lambda _w, _g: self._on_instant_setting_changed(),
            bottom_divider=False,
        )
        sec_sys.pack_start(r_auto, False, False, 0)
        sec_sys.pack_start(r_snd, False, False, 0)

        btn_sync = Gtk.Button(label=tr(self.lang, "btn_sync_now"))
        btn_sync.get_style_context().add_class("lk-btn-neutral")
        btn_sync.connect("clicked", self._on_sync_now_clicked)
        sec_sys.pack_start(btn_sync, False, False, 4)

        sys_box.pack_start(sec_sys, False, False, 0)
        self.notebook.append_page(scroll, Gtk.Label(label=tr(self.lang, "tab_system")))

    def _get_selected_icon_style_and_variant(self):
        st = (
            self.combo_icon_style.get_active_id()
            if hasattr(self, "combo_icon_style")
            else None
        ) or self.cfg.get("icon_style", "flag")
        fv = (
            self.combo_flag_variant.get_active_id()
            if hasattr(self, "combo_flag_variant")
            else None
        ) or self.cfg.get("flag_variant", "us")
        return st, fv

    def _sync_off_pair_sensitivity(self):
        if hasattr(self, "combo_flag_variant"):
            st, _ = self._get_selected_icon_style_and_variant()
            self.combo_flag_variant.set_sensitive(st in ("flag", "monogram"))

    def _refresh_im_pills(self):
        curr_im = int(self.cfg.get("input_method", 0))
        for val, btn in getattr(self, "im_pills", []):
            ctx = btn.get_style_context()
            if val == curr_im:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")

    def _refresh_appearance_controls(self):
        curr_theme = str(self.cfg.get("theme", "auto")).lower()
        for tid, btn in getattr(self, "theme_pills", []):
            ctx = btn.get_style_context()
            if tid == curr_theme:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")

        curr_acc = str(self.cfg.get("accent_source", "system")).lower()
        for aid, btn in getattr(self, "accent_pills", []):
            ctx = btn.get_style_context()
            if aid == curr_acc:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")

        curr_surf = str(self.cfg.get("surface_style", "adaptive")).lower()
        for sid, btn in getattr(self, "surface_pills", []):
            ctx = btn.get_style_context()
            if sid == curr_surf:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")

    def _sync_custom_accent_row_visibility(self):
        if not hasattr(self, "custom_accent_row"):
            return
        if str(self.cfg.get("accent_source", "system")).lower() == "custom":
            self.custom_accent_row.show_all()
        else:
            self.custom_accent_row.hide()

    def _refresh_header_and_icon_previews(self):
        is_enabled = bool(self.cfg.get("enabled", True))
        icon_style, flag_var = self._get_selected_icon_style_and_variant()

        if hasattr(self, "master_dot"):
            dot_ctx = self.master_dot.get_style_context()
            dot_ctx.remove_class("lk-status-dot-on")
            dot_ctx.remove_class("lk-status-dot-off")
            dot_ctx.add_class("lk-status-dot-on" if is_enabled else "lk-status-dot-off")

        if hasattr(self, "lbl_vn_state"):
            self.lbl_vn_state.set_text(
                tr(self.lang, "vn_status_on" if is_enabled else "vn_status_off")
            )

        if hasattr(self, "header_icon_img"):
            pb_hdr = _load_brand_monogram_pixbuf(30)
            if pb_hdr is not None:
                self.header_icon_img.set_from_pixbuf(pb_hdr)

        if hasattr(self, "preview_on_img") and hasattr(self, "preview_off_img"):
            on_path = _resolve_tray_preview_icon_path(
                active=True, icon_style=icon_style, flag_variant=flag_var
            )
            off_path = _resolve_tray_preview_icon_path(
                active=False, icon_style=icon_style, flag_variant=flag_var
            )
            pb_on = load_svg_pixbuf(on_path, 16)
            pb_off = load_svg_pixbuf(off_path, 16)
            if pb_on is not None:
                self.preview_on_img.set_from_pixbuf(pb_on)
            if pb_off is not None:
                self.preview_off_img.set_from_pixbuf(pb_off)

    def _instant_apply(self, switch_daemon: bool = False, refresh_theme: bool = False):
        if self._building_ui:
            return
        self._collect_data()
        if refresh_theme:
            apply_app_theme(self.cfg)
        self._refresh_header_and_icon_previews()
        DistroAdapter.install_user_icons(BASE_DIR)
        save_macros(self.macros)
        save_config(self.cfg)

        if hasattr(self, "lbl_save_status"):
            self.lbl_save_status.set_text(
                "Đã lưu tự động" if self.lang == "vi" else "Saved automatically"
            )

        cfg_snap = copy.deepcopy(self.cfg)
        macros_snap = copy.deepcopy(self.macros)

        def _sync_worker():
            with _sync_lock:
                apply_framework_config(cfg_snap, macros_snap, switch_daemon=switch_daemon)

        threading.Thread(target=_sync_worker, daemon=True).start()

    def _on_instant_setting_changed(self):
        self._instant_apply(switch_daemon=False, refresh_theme=False)

    def _on_master_toggle_clicked(self, _btn):
        if self._building_ui:
            return
        self.cfg["enabled"] = not bool(self.cfg.get("enabled", True))
        self._instant_apply()

    def _on_im_pill_clicked(self, val: int):
        if self._building_ui:
            return
        self.cfg["input_method"] = val
        self._refresh_im_pills()
        self._instant_apply()

    def _on_icon_style_changed(self, _combo):
        if self._building_ui:
            return
        st, fv = self._get_selected_icon_style_and_variant()
        self.cfg["icon_style"] = st
        self.cfg["flag_variant"] = fv
        self._sync_off_pair_sensitivity()
        self._instant_apply()

    def _on_theme_pill_clicked(self, theme_id: str):
        if self._building_ui:
            return
        self.cfg["theme"] = theme_id
        self._refresh_appearance_controls()
        self._instant_apply(refresh_theme=True)

    def _on_accent_source_clicked(self, source_id: str):
        if self._building_ui:
            return
        self.cfg["accent_source"] = source_id
        self._refresh_appearance_controls()
        self._sync_custom_accent_row_visibility()
        self._instant_apply(refresh_theme=True)

    def _on_surface_style_clicked(self, surface_id: str):
        if self._building_ui:
            return
        self.cfg["surface_style"] = surface_id
        self._refresh_appearance_controls()
        self._instant_apply(refresh_theme=True)

    def _on_custom_color_picked(self, color_btn):
        if self._building_ui:
            return
        rgba = color_btn.get_rgba()
        hex_val = "#{:02X}{:02X}{:02X}".format(
            max(0, min(255, round(rgba.red * 255))),
            max(0, min(255, round(rgba.green * 255))),
            max(0, min(255, round(rgba.blue * 255))),
        )
        self.cfg["accent_custom_hex"] = hex_val
        self.cfg["accent_source"] = "custom"
        self._building_ui = True
        self.entry_accent_hex.set_text(hex_val)
        self._building_ui = False
        self._refresh_appearance_controls()
        self._sync_custom_accent_row_visibility()
        self._instant_apply(refresh_theme=True)

    def _on_custom_hex_entered(self, _widget):
        if self._building_ui:
            return
        raw = self.entry_accent_hex.get_text().strip()
        parsed = parse_hex(raw, None)
        if not parsed:
            self.entry_accent_hex.set_text(self.cfg.get("accent_custom_hex", LOTUS_BRAND_HEX))
            return
        if parsed == self.cfg.get("accent_custom_hex") and self.cfg.get("accent_source") == "custom":
            if self.entry_accent_hex.get_text() != parsed:
                self.entry_accent_hex.set_text(parsed)
            return
        self.cfg["accent_custom_hex"] = parsed
        self.cfg["accent_source"] = "custom"
        rgba = Gdk.RGBA()
        if rgba.parse(parsed):
            self._building_ui = True
            self.btn_accent_color.set_rgba(rgba)
            self.entry_accent_hex.set_text(parsed)
            self._building_ui = False
        self._refresh_appearance_controls()
        self._sync_custom_accent_row_visibility()
        self._instant_apply(refresh_theme=True)

    def _on_framework_changed(self, _combo):
        if self._building_ui:
            return
        self._instant_apply(switch_daemon=True, refresh_theme=False)

    def _on_toggle_compact_clicked(self, _btn):
        if self._building_ui:
            return
        is_compact = not bool(self.cfg.get("compact_mode", True))
        self.cfg["compact_mode"] = is_compact
        self.btn_toggle_compact.set_label(
            tr(self.lang, "btn_expand_adv" if is_compact else "btn_collapse_adv")
        )
        self.notebook.set_visible(not is_compact)
        save_config(self.cfg)
        self.resize(460, 1 if is_compact else 640)

    def _on_lang_combo_changed(self, combo):
        if self._building_ui:
            return
        lang_id = combo.get_active_id()
        if lang_id:
            self._on_lang_selected(lang_id)

    def _on_lang_selected(self, new_lang: str):
        if self._building_ui or new_lang == self.lang:
            return
        curr_tab = self.notebook.get_current_page() if hasattr(self, "notebook") else 0
        self._collect_data()
        self.lang = normalize_lang(new_lang)
        self.cfg["ui_lang"] = self.lang
        save_config(self.cfg)
        self._rebuild_ui(active_tab=curr_tab)

    # Macro Trigger Mode & Hotkey Recording (Phương án A)
    _PURE_MOD_KEYVALS = frozenset({
        Gdk.KEY_Control_L, Gdk.KEY_Control_R,
        Gdk.KEY_Alt_L, Gdk.KEY_Alt_R,
        Gdk.KEY_Shift_L, Gdk.KEY_Shift_R,
        Gdk.KEY_Super_L, Gdk.KEY_Super_R,
        Gdk.KEY_Meta_L, Gdk.KEY_Meta_R,
        Gdk.KEY_ISO_Level3_Shift,
        Gdk.KEY_Hyper_L, Gdk.KEY_Hyper_R,
    })

    def _gdk_state_to_mods(self, state: int) -> tuple:
        mods = 0
        if state & Gdk.ModifierType.CONTROL_MASK:
            mods |= LOTUS_MOD_CTRL
        if state & Gdk.ModifierType.MOD1_MASK:
            mods |= LOTUS_MOD_ALT
        if state & Gdk.ModifierType.SHIFT_MASK:
            mods |= LOTUS_MOD_SHIFT
        win_held = bool(state & Gdk.ModifierType.SUPER_MASK)
        return mods, win_held

    def _gdk_keyval_to_vk(self, keyval: int, mods: int) -> int:
        if keyval in (Gdk.KEY_Tab, Gdk.KEY_ISO_Left_Tab, Gdk.KEY_KP_Tab):
            return 0x09
        if keyval in (Gdk.KEY_Return, Gdk.KEY_KP_Enter, Gdk.KEY_Linefeed):
            return 0x0D
        if keyval in (Gdk.KEY_space, Gdk.KEY_KP_Space):
            return 0x20
        if keyval in (Gdk.KEY_Insert, Gdk.KEY_KP_Insert):
            return 0x2D
        if keyval in (Gdk.KEY_Pause, Gdk.KEY_Break):
            return 0x13
        if Gdk.KEY_F1 <= keyval <= Gdk.KEY_F12:
            return 0x70 + (keyval - Gdk.KEY_F1)
        if keyval == Gdk.KEY_BackSpace:
            return 0x08
        if keyval in (Gdk.KEY_Delete, Gdk.KEY_KP_Delete):
            return 0x2E
        if keyval in (Gdk.KEY_Page_Up, Gdk.KEY_KP_Page_Up):
            return 0x21
        if keyval in (Gdk.KEY_Page_Down, Gdk.KEY_KP_Page_Down):
            return 0x22
        if keyval in (Gdk.KEY_End, Gdk.KEY_KP_End):
            return 0x23
        if keyval in (Gdk.KEY_Home, Gdk.KEY_KP_Home):
            return 0x24
        if keyval in (Gdk.KEY_Left, Gdk.KEY_KP_Left):
            return 0x25
        if keyval in (Gdk.KEY_Up, Gdk.KEY_KP_Up):
            return 0x26
        if keyval in (Gdk.KEY_Right, Gdk.KEY_KP_Right):
            return 0x27
        if keyval in (Gdk.KEY_Down, Gdk.KEY_KP_Down):
            return 0x28
        if keyval == Gdk.KEY_Caps_Lock:
            return 0x14
        if keyval == Gdk.KEY_Num_Lock:
            return 0x90
        if keyval == Gdk.KEY_Scroll_Lock:
            return 0x91
        if keyval in (Gdk.KEY_Super_L, Gdk.KEY_Super_R):
            return 0x5B
        if ord("a") <= keyval <= ord("z"):
            return ord(chr(keyval).upper())
        if (ord("A") <= keyval <= ord("Z")) or (ord("0") <= keyval <= ord("9")):
            return keyval
        punct_map = {
            ord("`"): 0xC0,
            ord(";"): 0xBA,
            ord("'"): 0xDE,
            ord("/"): 0xBF,
            ord("\\"): 0xDC,
            ord("["): 0xDB,
            ord("]"): 0xDD,
            ord(","): 0xBC,
            ord("."): 0xBE,
            ord("-"): 0xBD,
            ord("="): 0xBB,
        }
        if keyval in punct_map:
            return punct_map[keyval]
        if mods & LOTUS_MOD_SHIFT:
            shifted_map = {
                ord("~"): 0xC0,
                ord(":"): 0xBA,
                ord('"'): 0xDE,
                ord("?"): 0xBF,
                ord("|"): 0xDC,
                ord("{"): 0xDB,
                ord("}"): 0xDD,
                ord("<"): 0xBC,
                ord(">"): 0xBE,
                ord("_"): 0xBD,
                ord("+"): 0xBB,
            }
            if keyval in shifted_map:
                return shifted_map[keyval]
        return 0

    def _format_live_mod_preview(self, mods: int, win_held: bool) -> str:
        parts = []
        if win_held:
            parts.append("Win")
        if mods & LOTUS_MOD_CTRL:
            parts.append("Ctrl")
        if mods & LOTUS_MOD_ALT:
            parts.append("Alt")
        if mods & LOTUS_MOD_SHIFT:
            parts.append("Shift")
        if parts:
            return " + ".join(parts) + " + ..."
        return tr(self.lang, "macro_key_recording")

    def _sync_macro_trigger_ui(self):
        if not hasattr(self, "macro_trigger_pills"):
            return
        enabled = bool(self.sw_macro_enabled.get_active()) if hasattr(self, "sw_macro_enabled") else True
        mode = normalize_macro_trigger_mode(self.cfg.get("macro_trigger_mode", "auto"))
        hk_canon = normalize_macro_hotkey(self.cfg.get("macro_trigger_key", "Tab"), fallback="Tab")
        self.cfg["macro_trigger_mode"] = mode
        self.cfg["macro_trigger_key"] = hk_canon

        for mid, btn in self.macro_trigger_pills:
            ctx = btn.get_style_context()
            if mid == mode:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")
            btn.set_sensitive(enabled)

        if hasattr(self, "lbl_macro_trigger_hint"):
            self.lbl_macro_trigger_hint.set_text(
                tr(self.lang, "hint_macro_hotkey" if mode == "hotkey" else "hint_macro_auto")
            )
            self.lbl_macro_trigger_hint.set_sensitive(enabled)

        if hasattr(self, "macro_hotkey_box"):
            if mode == "hotkey":
                self.macro_hotkey_box.show_all()
            else:
                self.macro_hotkey_box.hide()
            self.macro_hotkey_box.set_sensitive(enabled)

        parsed = parse_macro_hotkey(hk_canon)
        if hasattr(self, "btn_macro_hotkey_record") and not self._recording_macro_hotkey:
            ctx = self.btn_macro_hotkey_record.get_style_context()
            ctx.remove_class("recording")
            if parsed is not None:
                self.btn_macro_hotkey_record.set_label(
                    format_macro_hotkey_display(parsed[0], parsed[1])
                )
            else:
                self.btn_macro_hotkey_record.set_label(tr(self.lang, "macro_key_change"))

        for chip_canon, chip_btn in getattr(self, "macro_preset_chips", []):
            ctx = chip_btn.get_style_context()
            if chip_canon == hk_canon:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")

        if hasattr(self, "lbl_macro_hotkey_status"):
            ctx = self.lbl_macro_hotkey_status.get_style_context()
            ctx.remove_class("lotus-error")
            ctx.remove_class("lotus-warning")
            if mode == "hotkey" and self._macro_hotkey_error_msg:
                ctx.add_class("lotus-error")
                self.lbl_macro_hotkey_status.set_text(self._macro_hotkey_error_msg)
                self.lbl_macro_hotkey_status.show()
            elif mode == "hotkey" and parsed is not None:
                status, status_key = validate_macro_hotkey(parsed[0], parsed[1], win_held=False)
                if status == "warn" and status_key:
                    ctx.add_class("lotus-warning")
                    self.lbl_macro_hotkey_status.set_text(tr(self.lang, status_key))
                    self.lbl_macro_hotkey_status.show()
                else:
                    self.lbl_macro_hotkey_status.set_text("")
                    self.lbl_macro_hotkey_status.hide()
            else:
                self.lbl_macro_hotkey_status.set_text("")
                self.lbl_macro_hotkey_status.hide()

    def _on_macro_enabled_toggled(self):
        if self._recording_macro_hotkey:
            self._stop_macro_hotkey_recording()
        self._sync_macro_trigger_ui()
        self._on_instant_setting_changed()

    def _on_macro_trigger_mode_clicked(self, mode_id: str):
        if self._building_ui:
            return
        if self._recording_macro_hotkey:
            self._stop_macro_hotkey_recording()
        self._macro_hotkey_error_msg = ""
        self.cfg["macro_trigger_mode"] = normalize_macro_trigger_mode(mode_id)
        self._sync_macro_trigger_ui()
        self._instant_apply()

    def _start_macro_hotkey_recording(self):
        self._recording_macro_hotkey = True
        self._macro_hotkey_error_msg = ""
        ctx = self.btn_macro_hotkey_record.get_style_context()
        ctx.add_class("recording")
        self.btn_macro_hotkey_record.set_label(tr(self.lang, "macro_key_recording"))
        if hasattr(self, "lbl_macro_hotkey_status"):
            self.lbl_macro_hotkey_status.set_text("")
            self.lbl_macro_hotkey_status.hide()
        self.btn_macro_hotkey_record.grab_focus()

    def _stop_macro_hotkey_recording(self):
        self._recording_macro_hotkey = False
        self._sync_macro_trigger_ui()

    def _on_macro_hotkey_record_clicked(self, _btn):
        if self._building_ui:
            return
        if self._recording_macro_hotkey:
            self._macro_hotkey_error_msg = ""
            self._stop_macro_hotkey_recording()
        else:
            self._start_macro_hotkey_recording()

    def _on_macro_hotkey_focus_out(self, _widget, _event):
        if self._recording_macro_hotkey:
            self._stop_macro_hotkey_recording()
        return False

    def _on_macro_hotkey_key_press(self, _widget, event):
        if not self._recording_macro_hotkey:
            return False

        keyval = event.keyval
        mods, win_held = self._gdk_state_to_mods(event.state)

        if keyval == Gdk.KEY_Escape:
            self._macro_hotkey_error_msg = ""
            self._stop_macro_hotkey_recording()
            return True

        if keyval in self._PURE_MOD_KEYVALS:
            if keyval in (Gdk.KEY_Control_L, Gdk.KEY_Control_R):
                mods |= LOTUS_MOD_CTRL
            elif keyval in (Gdk.KEY_Alt_L, Gdk.KEY_Alt_R):
                mods |= LOTUS_MOD_ALT
            elif keyval in (Gdk.KEY_Shift_L, Gdk.KEY_Shift_R):
                mods |= LOTUS_MOD_SHIFT
            elif keyval in (Gdk.KEY_Super_L, Gdk.KEY_Super_R):
                win_held = True
            self.btn_macro_hotkey_record.set_label(self._format_live_mod_preview(mods, win_held))
            return True

        vk = self._gdk_keyval_to_vk(keyval, mods)
        status, status_key = validate_macro_hotkey(mods, vk, win_held=win_held)
        if status == "error":
            self._macro_hotkey_error_msg = tr(self.lang, status_key or "err_hotkey_invalid")
            self._stop_macro_hotkey_recording()
            return True

        canonical = format_macro_hotkey(mods, vk)
        if not canonical:
            self._macro_hotkey_error_msg = tr(self.lang, "err_hotkey_invalid")
            self._stop_macro_hotkey_recording()
            return True

        self._macro_hotkey_error_msg = ""
        self.cfg["macro_trigger_key"] = canonical
        self._stop_macro_hotkey_recording()
        self._instant_apply()
        return True

    def _on_macro_hotkey_key_release(self, _widget, event):
        if not self._recording_macro_hotkey:
            return False
        keyval = event.keyval
        if keyval in self._PURE_MOD_KEYVALS:
            mods, win_held = self._gdk_state_to_mods(event.state)
            if keyval in (Gdk.KEY_Control_L, Gdk.KEY_Control_R):
                mods &= ~LOTUS_MOD_CTRL
            elif keyval in (Gdk.KEY_Alt_L, Gdk.KEY_Alt_R):
                mods &= ~LOTUS_MOD_ALT
            elif keyval in (Gdk.KEY_Shift_L, Gdk.KEY_Shift_R):
                mods &= ~LOTUS_MOD_SHIFT
            elif keyval in (Gdk.KEY_Super_L, Gdk.KEY_Super_R):
                win_held = False
            self.btn_macro_hotkey_record.set_label(self._format_live_mod_preview(mods, win_held))
        return True

    def _on_macro_hotkey_reset_clicked(self, _btn):
        if self._building_ui:
            return
        self._recording_macro_hotkey = False
        self._macro_hotkey_error_msg = ""
        self.cfg["macro_trigger_key"] = "Tab"
        self._sync_macro_trigger_ui()
        self._instant_apply()

    def _on_macro_preset_clicked(self, canon_key: str):
        if self._building_ui:
            return
        self._recording_macro_hotkey = False
        self._macro_hotkey_error_msg = ""
        self.cfg["macro_trigger_key"] = normalize_macro_hotkey(canon_key, fallback="Tab")
        self._sync_macro_trigger_ui()
        self._instant_apply()

    # Macro Filter, Validation & Actions
    def _show_macro_error(self, msg: str):
        if hasattr(self, "lbl_macro_error"):
            self.lbl_macro_error.set_text(msg)
            self.lbl_macro_error.show()

    def _clear_macro_error(self):
        if hasattr(self, "lbl_macro_error"):
            self.lbl_macro_error.set_text("")
            self.lbl_macro_error.hide()

    def _macro_filter_func(self, model, treeiter, _data=None):
        q = self._macro_search_query
        if not q:
            return True
        k = (model[treeiter][0] or "").lower()
        v = (model[treeiter][1] or "").lower()
        return (q in k) or (q in v)

    def _on_macro_search_changed(self, search_entry):
        self._macro_search_query = search_entry.get_text().strip().lower()
        self.macro_filter.refilter()

    def _on_macro_row_selected(self, selection):
        model, treeiter = selection.get_selected()
        if treeiter is not None:
            self.entry_macro_key.set_text(model[treeiter][0])
            self.entry_macro_val.set_text(model[treeiter][1])
            self._clear_macro_error()

    def _refresh_macro_tab_label(self):
        if hasattr(self, "lbl_tab_macro"):
            self.lbl_tab_macro.set_text(tr(self.lang, "tab_macro"))

    def _on_add_macro(self):
        k = self.entry_macro_key.get_text().strip()
        v = self.entry_macro_val.get_text().strip()
        if not k or not v:
            self._show_macro_error(tr(self.lang, "err_macro_empty"))
            return
        if " " in k or "=" in k or "\t" in k:
            self._show_macro_error(tr(self.lang, "err_macro_invalid"))
            return

        self._clear_macro_error()
        updated = False
        for row in self.macro_store:
            if row[0].lower() == k.lower():
                row[0] = k
                row[1] = v
                updated = True
                break
        if not updated:
            self.macro_store.append([k, v])
        self.entry_macro_key.set_text("")
        self.entry_macro_val.set_text("")
        self._refresh_macro_tab_label()
        self._instant_apply()

    def _on_delete_macro(self):
        selection = self.macro_tree.get_selection()
        filter_model, filter_iter = selection.get_selected()
        if filter_iter is not None:
            child_iter = filter_model.convert_iter_to_child_iter(filter_iter)
            self.macro_store.remove(child_iter)
            self.entry_macro_key.set_text("")
            self.entry_macro_val.set_text("")
            self._clear_macro_error()
            self._refresh_macro_tab_label()
            self._instant_apply()

    def _on_import_macros(self, _btn):
        dlg = Gtk.FileChooserDialog(
            title=tr(self.lang, "btn_macro_import"),
            parent=self,
            action=Gtk.FileChooserAction.OPEN,
        )
        dlg.add_buttons(
            Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL,
            Gtk.STOCK_OPEN, Gtk.ResponseType.OK,
        )
        flt = Gtk.FileFilter()
        flt.set_name("Macro files (*.txt, *.json, *.conf)")
        flt.add_pattern("*.txt")
        flt.add_pattern("*.json")
        flt.add_pattern("*.conf")
        dlg.add_filter(flt)
        if dlg.run() == Gtk.ResponseType.OK:
            filepath = dlg.get_filename()
            curr_list = [{"key": r[0], "value": r[1]} for r in self.macro_store]
            merged = import_macros_from_file(filepath, curr_list)
            self.macro_store.clear()
            for item in merged:
                self.macro_store.append([item["key"], item["value"]])
            self._refresh_macro_tab_label()
            self._clear_macro_error()
            self._instant_apply()
        dlg.destroy()

    def _on_export_macros(self, _btn):
        dlg = Gtk.FileChooserDialog(
            title=tr(self.lang, "btn_macro_export"),
            parent=self,
            action=Gtk.FileChooserAction.SAVE,
        )
        dlg.add_buttons(
            Gtk.STOCK_CANCEL, Gtk.ResponseType.CANCEL,
            Gtk.STOCK_SAVE, Gtk.ResponseType.OK,
        )
        dlg.set_do_overwrite_confirmation(True)
        dlg.set_current_name("lotuskey-macros.txt")
        if dlg.run() == Gtk.ResponseType.OK:
            filepath = dlg.get_filename()
            curr_list = [{"key": r[0], "value": r[1]} for r in self.macro_store]
            export_macros_to_file(filepath, curr_list)
        dlg.destroy()

    # Excluded Apps Actions
    def _on_add_excluded_app(self):
        name = self.entry_app_exclude.get_text().strip()
        if not name:
            return
        for row in self.excl_store:
            if row[0].lower() == name.lower():
                self.entry_app_exclude.set_text("")
                return
        self.excl_store.append([name])
        self.entry_app_exclude.set_text("")
        self._instant_apply()

    def _on_del_excluded_app(self):
        selection = self.excl_tree.get_selection()
        model, treeiter = selection.get_selected()
        if treeiter is not None:
            model.remove(treeiter)
            self._instant_apply()

    def _add_app_presets(self, names):
        existing = {row[0].lower() for row in self.excl_store}
        added = False
        for n in names:
            if n.lower() not in existing:
                self.excl_store.append([n])
                existing.add(n.lower())
                added = True
        if added:
            self._instant_apply()

    def _on_sync_now_clicked(self, _btn):
        self._collect_data()
        save_macros(self.macros)
        save_config(self.cfg)
        cfg_snap = copy.deepcopy(self.cfg)
        macros_snap = copy.deepcopy(self.macros)
        msg = tr(self.lang, "sync_ok_msg")
        if hasattr(self, "lbl_save_status"):
            self.lbl_save_status.set_text(msg)

        def _sync_worker():
            with _sync_lock:
                apply_framework_config(cfg_snap, macros_snap, switch_daemon=True)

        threading.Thread(target=_sync_worker, daemon=True).start()
        try:
            if shutil.which("notify-send"):
                notify_icon = _resolve_tray_preview_icon_path(
                    active=True,
                    icon_style=self.cfg.get("icon_style", "flag"),
                    flag_variant=self.cfg.get("flag_variant", "us"),
                )
                subprocess.Popen(
                    [
                        "notify-send", "-t", "1500",
                        "-i", notify_icon,
                        tr(self.lang, "app_name"),
                        msg,
                    ],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    start_new_session=True,
                )
        except Exception:
            pass

    def _on_open_converter(self, _btn):
        dlg = CharsetConverterDialog(parent=self, lang=self.lang)
        dlg.run()
        dlg.destroy()

    def _on_reset_defaults(self, _btn):
        curr_tab = self.notebook.get_current_page() if hasattr(self, "notebook") else 0
        was_compact = bool(self.cfg.get("compact_mode", True))
        self.cfg = copy.deepcopy(DEFAULT_CONFIG)
        self.cfg["ui_lang"] = self.lang
        self.cfg["compact_mode"] = was_compact
        self._macro_search_query = ""
        self._recording_macro_hotkey = False
        self._macro_hotkey_error_msg = ""
        apply_app_theme(self.cfg)
        self._rebuild_ui(active_tab=curr_tab)
        self._instant_apply(switch_daemon=True, refresh_theme=True)

    def _collect_data(self):
        self.cfg["ui_lang"] = self.lang
        self.cfg["enabled"] = bool(self.cfg.get("enabled", True))

        fw_id = self.combo_fw.get_active_id() if hasattr(self, "combo_fw") else "auto"
        valid_fws = {fw[0] for fw in SUPPORTED_FRAMEWORKS}
        self.cfg["im_framework"] = fw_id if fw_id in valid_fws else "auto"

        cs_id = self.combo_cs.get_active_id()
        try:
            self.cfg["charset"] = int(cs_id) if cs_id is not None else 0
        except ValueError:
            self.cfg["charset"] = 0

        tg_id = self.combo_toggle.get_active_id()
        self.cfg["toggle_key"] = tg_id if tg_id else "Both"

        st, fv = self._get_selected_icon_style_and_variant()
        self.cfg["icon_style"] = st
        self.cfg["flag_variant"] = fv

        self.cfg["output_mode"] = self.combo_output_mode.get_active_id() or "preedit"
        self.cfg["restore_key"] = self.combo_restore.get_active_id() or "esc"

        self.cfg["auto_correct"] = self.sw_bilingual.get_active()
        self.cfg["modern_tone_style"] = self.sw_modern.get_active()
        self.cfg["free_tone_marking"] = self.sw_free.get_active()
        self.cfg["quick_telex"] = self.sw_quick_telex.get_active()
        self.cfg["w2u"] = self.sw_w2u.get_active()
        self.cfg["bracket_transform"] = self.sw_bracket.get_active()
        self.cfg["preedit_underline"] = self.sw_underline.get_active()
        self.cfg["mode_menu_key"] = "grave" if self.sw_menu_grave.get_active() else "None"
        self.cfg["autostart"] = self.sw_autostart.get_active()
        self.cfg["sound_enabled"] = self.sw_sound.get_active()
        self.cfg["tint_badge_icon"] = self.sw_tint_tray.get_active()

        self.cfg["macro_enabled"] = self.sw_macro_enabled.get_active()
        self.cfg["auto_capitalize_macro"] = self.chk_macro_cap.get_active()
        self.cfg["macro_in_off_mode"] = self.chk_macro_off.get_active()
        self.cfg["macro_trigger_mode"] = normalize_macro_trigger_mode(
            self.cfg.get("macro_trigger_mode", "auto")
        )
        self.cfg["macro_trigger_key"] = normalize_macro_hotkey(
            self.cfg.get("macro_trigger_key", "Tab"), fallback="Tab"
        )

        self.cfg["per_app_remember"] = self.sw_per_app.get_active()
        self.cfg["auto_disable_url_bar"] = self.sw_disable_url.get_active()
        self.cfg["excluded_apps"] = [row[0] for row in self.excl_store if row[0]]

        self.macros = [{"key": row[0], "value": row[1]} for row in self.macro_store]

    def _on_key_press(self, _widget, event):
        if event.keyval == Gdk.KEY_Escape:
            if getattr(self, "_recording_macro_hotkey", False):
                self._macro_hotkey_error_msg = ""
                self._stop_macro_hotkey_recording()
                return True
            for menu_btn in (
                getattr(self, "btn_macro_rules", None),
                getattr(self, "btn_macro_io", None),
                getattr(self, "btn_app_presets", None),
            ):
                if menu_btn is not None:
                    pop = menu_btn.get_popover()
                    if pop is not None and pop.get_visible():
                        pop.popdown()
                        pop.hide()
                        menu_btn.set_active(False)
                        return True
            for combo in (
                getattr(self, "combo_cs", None),
                getattr(self, "combo_toggle", None),
                getattr(self, "combo_icon_style", None),
                getattr(self, "combo_flag_variant", None),
                getattr(self, "combo_output_mode", None),
                getattr(self, "combo_restore", None),
                getattr(self, "combo_lang", None),
                getattr(self, "combo_fw", None),
            ):
                if combo is not None and combo.get_property("popup-shown"):
                    combo.popdown()
                    return True
            self.close()
            return True
        if (
            event.keyval == Gdk.KEY_F6
            and (event.state & Gdk.ModifierType.CONTROL_MASK)
            and (event.state & Gdk.ModifierType.SHIFT_MASK)
        ):
            self._on_open_converter(None)
            return True
        return False


def main():
    if "--converter" in sys.argv:
        cfg = load_config()
        apply_app_theme(cfg)
        dlg = CharsetConverterDialog(parent=None, lang=cfg.get("ui_lang", "vi"))
        dlg.run()
        dlg.destroy()
        return

    win = SetupPanel()
    win.connect("destroy", Gtk.main_quit)
    win.show_all()
    win._sync_custom_accent_row_visibility()
    if win.cfg.get("compact_mode", True):
        win.notebook.set_visible(False)
    win.present()
    Gtk.main()


if __name__ == "__main__":
    main()
