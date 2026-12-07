#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Lotus Key - Quick Menu Dialog (310px Floating HUD)
Triggered by pressing ` (grave) or via shortcut.
Styled with Anti-Slop Neutral Design System (config/theme_manager.py):
  - Flush 1px horizontal hairline dividers on neutral @lk_bg_surface
  - Concentric radii (12px outer / 6px inner controls / 4px segmented thumbs & keycaps)
  - 0ms snappy transitions & neutral elevated highlight on active typing mode
  - Supports 1-key shortcuts: Space (VI/EN), 1/2/3 (Telex/VNI/Telex+VNI),
    C (Converter), S (Settings), Esc (Close).
"""

import copy
import os
import subprocess
import sys
import threading

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, BASE_DIR)

from config.config_manager import load_config, save_config
from config.distro_adapter import DistroAdapter
from config.i18n import normalize_lang, tr
from config.im_framework import apply_framework_config
from config.theme_manager import apply_gtk_theme

import gi
gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
gi.require_version("GdkPixbuf", "2.0")
from gi.repository import Gdk, GdkPixbuf, GLib, Gtk, Pango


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


def _resolve_quick_menu_icon_path(active: bool, icon_style: str, flag_variant: str) -> str:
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


def _build_layout_css(tokens: dict) -> bytes:
    """Anti-Slop flush hairline layout CSS for 310px QuickMenu."""
    is_dark = bool(tokens.get("is_dark", False))
    seg_track = "@lk_bg_window" if is_dark else "@lk_bg_elevated"
    seg_thumb = "@lk_bg_elevated" if is_dark else "@lk_bg_surface"
    css = f"""
window.quick-dialog {{
    background-color: @lk_bg_surface;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 12px;
}}
.qm-section {{
    background-color: transparent;
    border: none;
    border-bottom: 1px solid @lk_border;
    border-radius: 0;
    padding: 10px 12px;
}}
.qm-section-last {{
    background-color: transparent;
    border: none;
    border-radius: 0;
    padding: 8px 12px;
}}
.lk-card {{
    background-color: transparent;
    border: none;
    border-radius: 0;
    padding: 0;
}}
.lotus-title {{
    color: @lk_text_primary;
    font-size: 13px;
    font-weight: 700;
}}
.lotus-subtitle {{
    color: @lk_accent_text;
    font-size: 11px;
    font-weight: 600;
}}
.qm-status-off {{
    color: @lk_text_secondary;
    font-size: 11px;
    font-weight: 500;
}}
.section-label {{
    color: @lk_text_secondary;
    font-size: 12px;
    font-weight: 500;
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
button.mode-btn:focus,
button.lk-btn-neutral:focus,
button.lang-btn:focus,
switch:focus,
combobox button:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 1px;
}}
button.lk-btn-neutral {{
    background-image: none;
    background-color: @lk_bg_elevated;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    border-radius: 6px;
    padding: 5px 8px;
    font-size: 12px;
    font-weight: 500;
    transition: none;
}}
button.lk-btn-neutral:hover {{
    background-color: @lk_bg_hover;
    border-color: @lk_border_strong;
}}
button.lang-btn {{
    padding: 2px 6px;
    font-size: 10px;
    font-weight: 700;
    border-radius: 6px;
    transition: none;
}}
.lk-kbd {{
    background-color: @lk_bg_elevated;
    color: @lk_text_secondary;
    border: 1px solid @lk_border_strong;
    border-radius: 4px;
    padding: 0 5px;
    font-family: monospace;
    font-size: 10px;
    font-weight: 600;
}}
button.mode-btn.active .lk-kbd {{
    background-color: @lk_bg_surface;
    color: @lk_accent_text;
    border-color: @lk_accent_border;
}}
switch {{
    transition: none;
}}
checkbutton {{
    color: @lk_text_primary;
    font-size: 12px;
    margin-top: 2px;
    margin-bottom: 2px;
    transition: none;
}}
combobox button {{
    border-radius: 6px;
    padding: 4px 8px;
    font-size: 12px;
}}
.hint-bar {{
    font-size: 11px;
    color: @lk_text_muted;
    border-top: none;
    padding-top: 0;
    margin-top: 0;
}}
"""
    return css.encode("utf-8")


def _make_keycap_button(text: str, keycap: str, tooltip: str = None, style_class: str = "mode-btn") -> Gtk.Button:
    """Create a compact button with label and 1-key shortcut badge."""
    btn = Gtk.Button()
    btn.get_style_context().add_class(style_class)
    if tooltip:
        btn.set_tooltip_text(tooltip)

    row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=5)
    row.set_halign(Gtk.Align.CENTER)
    lbl = Gtk.Label(label=text)
    kbd = Gtk.Label(label=keycap)
    kbd.get_style_context().add_class("lk-kbd")
    row.pack_start(lbl, False, False, 0)
    row.pack_start(kbd, False, False, 0)
    btn.add(row)
    return btn


class QuickMenuDialog(Gtk.Window):
    def __init__(self, on_config_changed=None):
        super().__init__(type=Gtk.WindowType.TOPLEVEL)
        self.on_config_changed = on_config_changed
        self.cfg = load_config()
        self.lang = normalize_lang(self.cfg.get("ui_lang", "vi"))
        self._updating_ui = False

        self.set_title(tr(self.lang, "quick_menu_title"))
        self.set_position(Gtk.WindowPosition.CENTER)
        self.set_default_size(310, -1)
        self.set_size_request(310, -1)
        self.set_resizable(False)
        self.set_decorated(False)
        self.set_skip_taskbar_hint(True)
        self.set_skip_pager_hint(True)
        self.set_keep_above(True)

        self._theme_provider = Gtk.CssProvider()
        self._layout_provider = Gtk.CssProvider()
        screen = Gdk.Screen.get_default()
        if screen is not None:
            Gtk.StyleContext.add_provider_for_screen(
                screen, self._theme_provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
            )
            Gtk.StyleContext.add_provider_for_screen(
                screen, self._layout_provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION + 1
            )
        self._apply_theme()
        self.get_style_context().add_class("quick-dialog")

        self.root_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.add(self.root_box)
        self._build_content()

        self.connect("key-press-event", self._on_key_press)
        self.connect("focus-out-event", self._on_focus_out)

    def _apply_theme(self):
        tokens = apply_gtk_theme(self.cfg, self._theme_provider)
        try:
            self._layout_provider.load_from_data(_build_layout_css(tokens))
        except Exception:
            pass

    def _format_toggle_key_display(self) -> str:
        raw = str(self.cfg.get("toggle_key", "Both")).strip()
        mapping = {
            "Both": "Ctrl+Shift / Alt+Z",
            "Control+Shift": "Ctrl+Shift",
            "Alt+Z": "Alt+Z",
            "Shift+Space": "Shift+Space",
            "None": "",
        }
        return mapping.get(raw, raw)

    def _format_hint_text(self) -> str:
        parts = []
        if str(self.cfg.get("mode_menu_key", "grave")).lower() == "grave":
            if self.lang == "vi":
                parts.extend(["` mở", "`` gõ `"])
            else:
                parts.extend(["` menu", "`` type `"])
        tg = self._format_toggle_key_display()
        if tg:
            parts.append(f"{tg} {'đổi' if self.lang == 'vi' else 'toggle'}")
        parts.append("Esc đóng" if self.lang == "vi" else "Esc close")
        return " • ".join(parts)

    def _build_content(self):
        for child in self.root_box.get_children():
            self.root_box.remove(child)

        main_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        self.root_box.pack_start(main_box, True, True, 0)

        # Header Section (Flush hairline bottom)
        header_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        header_box.get_style_context().add_class("qm-section")
        self.hdr_icon = Gtk.Image()
        self.hdr_icon.set_valign(Gtk.Align.CENTER)
        header_box.pack_start(self.hdr_icon, False, False, 0)

        title_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
        title_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        lbl_title = Gtk.Label(label=tr(self.lang, "app_name"), xalign=0)
        lbl_title.get_style_context().add_class("lotus-title")
        title_row.pack_start(lbl_title, False, False, 0)

        btn_lang = Gtk.Button(label="EN" if self.lang == "vi" else "VI")
        btn_lang.get_style_context().add_class("lang-btn")
        btn_lang.set_valign(Gtk.Align.CENTER)
        btn_lang.connect("clicked", self._on_toggle_lang)
        title_row.pack_start(btn_lang, False, False, 0)
        title_box.pack_start(title_row, False, False, 0)

        self.lbl_sub = Gtk.Label(xalign=0)
        self.lbl_sub.get_style_context().add_class("lotus-subtitle")
        self.lbl_sub.set_ellipsize(Pango.EllipsizeMode.END)
        title_box.pack_start(self.lbl_sub, False, False, 0)
        header_box.pack_start(title_box, True, True, 0)

        right_ctrl = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        right_ctrl.set_valign(Gtk.Align.CENTER)
        lbl_space = Gtk.Label(label="Space")
        lbl_space.get_style_context().add_class("lk-kbd")
        self.sw_enable = Gtk.Switch()
        self.sw_enable.set_active(self.cfg.get("enabled", True))
        self.sw_enable.set_valign(Gtk.Align.CENTER)
        self.sw_enable.connect("notify::active", self._on_enable_toggled)
        right_ctrl.pack_start(lbl_space, False, False, 0)
        right_ctrl.pack_start(self.sw_enable, False, False, 0)
        header_box.pack_end(right_ctrl, False, False, 0)
        main_box.pack_start(header_box, False, False, 0)

        # 1. Input Method Segmented Control (1 / 2 / 3)
        im_sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        im_sec.get_style_context().add_class("qm-section")
        im_track = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=2)
        im_track.get_style_context().add_class("lk-seg-track")
        im_track.set_homogeneous(True)
        self.btn_telex = _make_keycap_button(tr(self.lang, "im_telex"), "1")
        self.btn_telex.connect("clicked", lambda _w: self._set_im(0))

        self.btn_vni = _make_keycap_button(tr(self.lang, "im_vni"), "2")
        self.btn_vni.connect("clicked", lambda _w: self._set_im(1))

        self.btn_telex_vni = _make_keycap_button("T+V", "3", tr(self.lang, "im_telex_vni"))
        self.btn_telex_vni.connect("clicked", lambda _w: self._set_im(2))

        im_track.pack_start(self.btn_telex, True, True, 0)
        im_track.pack_start(self.btn_vni, True, True, 0)
        im_track.pack_start(self.btn_telex_vni, True, True, 0)
        im_sec.pack_start(im_track, False, False, 0)
        main_box.pack_start(im_sec, False, False, 0)

        # 2. Charset + 3 Quick Options (Flush hairline section, zero nested card box)
        opts_sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        opts_sec.get_style_context().add_class("qm-section")

        cs_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        lbl_cs = Gtk.Label(label=f"{tr(self.lang, 'qm_charset')}:", xalign=0)
        lbl_cs.get_style_context().add_class("section-label")
        lbl_cs.set_size_request(68, -1)

        self.combo_cs = Gtk.ComboBoxText()
        for cid, label_key in [
            ("0", "qm_cs_unicode"),
            ("31", "qm_cs_combining"),
            ("27", "cs_tcvn3"),
            ("34", "cs_vni_win"),
        ]:
            self.combo_cs.append(cid, tr(self.lang, label_key))
        self.combo_cs.set_hexpand(True)
        self.combo_cs.connect("changed", self._on_cs_combo_changed)
        self.combo_cs.connect("notify::popup-shown", self._on_combo_popup_shown)

        cs_box.pack_start(lbl_cs, False, False, 0)
        cs_box.pack_start(self.combo_cs, True, True, 0)
        opts_sec.pack_start(cs_box, False, False, 0)

        opts_list = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2)
        self.chk_bilingual = Gtk.CheckButton(label=tr(self.lang, "opt_bilingual"))
        self.chk_bilingual.set_active(self.cfg.get("auto_correct", True))
        self.chk_bilingual.connect("toggled", lambda w: self._toggle_opt("auto_correct", w.get_active()))

        self.chk_modern = Gtk.CheckButton(label=tr(self.lang, "opt_modern"))
        self.chk_modern.set_active(self.cfg.get("modern_tone_style", True))
        self.chk_modern.connect("toggled", lambda w: self._toggle_opt("modern_tone_style", w.get_active()))

        self.chk_macro = Gtk.CheckButton(label=tr(self.lang, "opt_macro_enable"))
        self.chk_macro.set_active(self.cfg.get("macro_enabled", True))
        self.chk_macro.connect("toggled", lambda w: self._toggle_opt("macro_enabled", w.get_active()))

        opts_list.pack_start(self.chk_bilingual, False, False, 0)
        opts_list.pack_start(self.chk_modern, False, False, 0)
        opts_list.pack_start(self.chk_macro, False, False, 0)
        opts_sec.pack_start(opts_list, False, False, 0)
        main_box.pack_start(opts_sec, False, False, 0)

        # 3. Quick Launchers (C / S)
        launch_sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        launch_sec.get_style_context().add_class("qm-section")
        launch_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        launch_box.set_homogeneous(True)

        btn_conv = _make_keycap_button(tr(self.lang, "qm_open_conv"), "C", style_class="lk-btn-neutral")
        btn_conv.connect("clicked", lambda _w: self._launch_setup("--converter"))

        btn_setup = _make_keycap_button(tr(self.lang, "qm_open_setup"), "S", style_class="lk-btn-neutral")
        btn_setup.connect("clicked", lambda _w: self._launch_setup())

        launch_box.pack_start(btn_conv, True, True, 0)
        launch_box.pack_start(btn_setup, True, True, 0)
        launch_sec.pack_start(launch_box, False, False, 0)
        main_box.pack_start(launch_sec, False, False, 0)

        # 4. Dynamic Shortcut Hint Bar
        hint_sec = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=0)
        hint_sec.get_style_context().add_class("qm-section-last")
        self.lbl_hint = Gtk.Label(label=self._format_hint_text(), xalign=0)
        self.lbl_hint.get_style_context().add_class("hint-bar")
        self.lbl_hint.set_line_wrap(True)
        hint_sec.pack_start(self.lbl_hint, False, False, 0)
        main_box.pack_start(hint_sec, False, False, 0)

        self._update_buttons()
        self.root_box.show_all()

    def _launch_setup(self, extra_arg: str = None):
        setup_py = os.path.join(BASE_DIR, "ui", "setup_panel.py")
        cmd = [sys.executable, setup_py]
        if extra_arg:
            cmd.append(extra_arg)
        try:
            subprocess.Popen(
                cmd,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                start_new_session=True,
            )
        except Exception:
            pass
        self.close()

    def _on_toggle_lang(self, _btn):
        self.lang = "en" if self.lang == "vi" else "vi"
        self.cfg["ui_lang"] = self.lang
        self._save()
        self._build_content()

    def _on_combo_popup_shown(self, combo, _gparam):
        if not combo.get_property("popup-shown"):
            GLib.timeout_add(60, self._check_focus_and_close)

    def _on_focus_out(self, _widget, _event):
        GLib.timeout_add(60, self._check_focus_and_close)
        return False

    def _check_focus_and_close(self):
        if not self.get_visible():
            return False
        combo = getattr(self, "combo_cs", None)
        if combo is not None and combo.get_property("popup-shown"):
            return False
        if not self.has_toplevel_focus():
            self.close()
        return False

    def _update_buttons(self):
        self._updating_ui = True
        is_enabled = self.cfg.get("enabled", True)
        curr_ic = self.cfg.get("icon_style", "flag")
        curr_fv = self.cfg.get("flag_variant", "us")

        icon_p = _resolve_quick_menu_icon_path(
            active=is_enabled, icon_style=curr_ic, flag_variant=curr_fv
        )
        if icon_p and os.path.exists(icon_p):
            try:
                pb = GdkPixbuf.Pixbuf.new_from_file_at_scale(icon_p, 26, 26, True)
                self.hdr_icon.set_from_pixbuf(pb)
            except Exception:
                pass

        if hasattr(self, "sw_enable"):
            self.sw_enable.set_active(bool(is_enabled))

        curr_im = self.cfg.get("input_method", 0)
        for btn, val in [(self.btn_telex, 0), (self.btn_vni, 1), (self.btn_telex_vni, 2)]:
            ctx = btn.get_style_context()
            if curr_im == val:
                ctx.add_class("active")
            else:
                ctx.remove_class("active")

        raw_cs = int(self.cfg.get("charset", 0))
        norm_cs = {9: 31, 5: 27, 12: 34}.get(raw_cs, raw_cs)
        cs_id = str(norm_cs) if str(norm_cs) in ("0", "31", "27", "34") else "0"
        self.combo_cs.set_active_id(cs_id)

        status_txt = tr(self.lang, "vn_status_on" if is_enabled else "vn_status_off")
        sub_ctx = self.lbl_sub.get_style_context()
        if is_enabled:
            sub_ctx.remove_class("qm-status-off")
            sub_ctx.add_class("lotus-subtitle")
        else:
            sub_ctx.remove_class("lotus-subtitle")
            sub_ctx.add_class("qm-status-off")
        self.lbl_sub.set_text(status_txt)
        if hasattr(self, "lbl_hint"):
            self.lbl_hint.set_text(self._format_hint_text())
        self._updating_ui = False

    def _on_cs_combo_changed(self, combo):
        if self._updating_ui:
            return
        cid = combo.get_active_id()
        if cid is not None:
            self._set_charset(int(cid))

    def _set_im(self, val: int):
        self.cfg["input_method"] = val
        self._save()
        self._update_buttons()

    def _set_charset(self, cs_val: int):
        self.cfg["charset"] = cs_val
        self._save()
        self._update_buttons()

    def _toggle_opt(self, key: str, val: bool):
        if self._updating_ui:
            return
        self.cfg[key] = val
        self._save()

    def _set_enabled(self, enabled: bool):
        self.cfg["enabled"] = bool(enabled)
        self._save()
        self._update_buttons()

    def _on_enable_toggled(self, switch, _gparam):
        if self._updating_ui:
            return
        self._set_enabled(switch.get_active())

    def _save(self, switch_daemon: bool = False):
        save_config(self.cfg)
        cfg_snap = copy.deepcopy(self.cfg)

        def _sync_worker():
            apply_framework_config(cfg_snap, switch_daemon=switch_daemon)

        threading.Thread(target=_sync_worker, daemon=True).start()
        if self.on_config_changed:
            self.on_config_changed(self.cfg)

    def _on_key_press(self, _widget, event):
        combo = getattr(self, "combo_cs", None)
        if combo is not None and combo.get_property("popup-shown"):
            if event.keyval == Gdk.KEY_Escape:
                combo.popdown()
                return True
            return False

        mods = event.state & (
            Gdk.ModifierType.CONTROL_MASK
            | Gdk.ModifierType.MOD1_MASK
            | Gdk.ModifierType.SUPER_MASK
        )
        if mods:
            return False

        kv = event.keyval
        if kv == Gdk.KEY_Escape:
            self.close()
            return True
        if kv in (Gdk.KEY_space, Gdk.KEY_KP_Space):
            self._set_enabled(not self.cfg.get("enabled", True))
            return True
        if kv in (Gdk.KEY_1, Gdk.KEY_KP_1):
            self._set_im(0)
            return True
        if kv in (Gdk.KEY_2, Gdk.KEY_KP_2):
            self._set_im(1)
            return True
        if kv in (Gdk.KEY_3, Gdk.KEY_KP_3):
            self._set_im(2)
            return True
        if kv in (Gdk.KEY_c, Gdk.KEY_C):
            self._launch_setup("--converter")
            return True
        if kv in (Gdk.KEY_s, Gdk.KEY_S):
            self._launch_setup()
            return True
        return False


def show_quick_menu():
    win = QuickMenuDialog()
    win.connect("destroy", Gtk.main_quit)
    win.show_all()
    win.present()
    Gtk.main()


if __name__ == "__main__":
    show_quick_menu()
