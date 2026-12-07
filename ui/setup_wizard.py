#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LotusKey Setup Wizard
Author: Victor Pham
"""

import sys
import os
import subprocess
import threading
import time
import shutil

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, BASE_DIR)

_IS_STAGED_SHARE = (
    os.path.basename(BASE_DIR) == "lotuskey"
    and os.path.basename(os.path.dirname(BASE_DIR)) == "share"
)
_PREFIX = os.path.dirname(os.path.dirname(BASE_DIR)) if _IS_STAGED_SHARE else "/usr"
_INSTALLED = _IS_STAGED_SHARE and os.path.isfile(os.path.join(_PREFIX, "lib", "lotuskey", "libLotusKeyCAPI.so"))
_ENGINE_BIN   = os.path.join(_PREFIX, "lib", "lotuskey", "ibus-engine-lotuskey") if _INSTALLED else os.path.join(BASE_DIR, "bin", "ibus-engine-lotuskey")
_ENGINE_LIB   = os.path.join(_PREFIX, "lib", "lotuskey") if _INSTALLED else os.path.join(BASE_DIR, "lib")
_ENGINE_INC   = os.path.join(BASE_DIR, "include")
_ENGINE_SRC   = os.path.join(BASE_DIR, "src", "main.c")
_SETUP_BIN    = os.path.join(_PREFIX, "bin", "lotuskey-setup") if _INSTALLED else os.path.join(BASE_DIR, "bin", "lotuskey-setup")
_MENU_BIN     = os.path.join(_PREFIX, "bin", "lotuskey-menu")  if _INSTALLED else os.path.join(BASE_DIR, "bin", "lotuskey-menu")
_COMP_XML_SRC = os.path.join(_PREFIX, "share", "ibus", "component", "lotuskey.xml") if _INSTALLED else os.path.join(BASE_DIR, "engine", "lotuskey.xml")

from config.config_manager import (
    load_config,
    save_config,
    load_macros,
    set_autostart,
    _quote_desktop_exec_arg,
)
from config.distro_adapter import DistroAdapter
from config.im_framework import (
    detect_installed_frameworks,
    resolve_effective_framework,
    generate_ibus_component_xml,
    apply_framework_config,
)
from config.i18n import tr, normalize_lang
from config.theme_manager import apply_gtk_theme

import gi
gi.require_version('Gtk', '3.0')
gi.require_version('Gdk', '3.0')
gi.require_version('GdkPixbuf', '2.0')
from gi.repository import Gtk, Gdk, GdkPixbuf, GLib
try:
    gi.require_version('IBus', '1.0')
    from gi.repository import IBus
    HAS_IBUS_GI = True
except Exception:
    IBus = None
    HAS_IBUS_GI = False


_MONOGRAM_LK_SVG = b"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24" fill="none">
  <rect x="1.8" y="1.8" width="20.4" height="20.4" rx="5.5" fill="#121214" stroke="#FFFFFF" stroke-opacity="0.15" stroke-width="1.2"/>
  <path d="M6.4 6.2V17.4H11" stroke="#F4F4F5" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round"/>
  <path d="M11.9 12L17.2 6.4" stroke="#2563EB" stroke-width="2.1" stroke-linecap="round"/>
  <path d="M12.1 12L17.6 17.5" stroke="#2563EB" stroke-width="2.1" stroke-linecap="round"/>
  <path d="M14.5 9.6L16.4 12L14.5 14.4L12.6 12Z" fill="#2563EB"/>
</svg>"""


def _load_wizard_brand_pixbuf(size: int = 28):
    candidates = [
        os.path.join(BASE_DIR, "icons", "lotus-key.svg"),
        os.path.join(_PREFIX, "share", "lotuskey", "icons", "lotus-key.svg"),
        os.path.join(_PREFIX, "share", "icons", "hicolor", "scalable", "apps", "lotus-key.svg"),
        os.path.expanduser("~/.local/share/icons/hicolor/scalable/apps/lotus-key.svg"),
        "/usr/share/icons/hicolor/scalable/apps/lotus-key.svg",
    ]
    for path in candidates:
        if path and os.path.isfile(path):
            try:
                return GdkPixbuf.Pixbuf.new_from_file_at_scale(path, size, size, True)
            except Exception:
                pass
    try:
        loader = GdkPixbuf.PixbufLoader.new_with_type("svg")
        loader.set_size(size, size)
        loader.write(_MONOGRAM_LK_SVG)
        loader.close()
        return loader.get_pixbuf()
    except Exception:
        pass
    fallback = DistroAdapter.get_icon_path(active=True)
    if fallback and os.path.isfile(fallback):
        try:
            return GdkPixbuf.Pixbuf.new_from_file_at_scale(fallback, size, size, True)
        except Exception:
            pass
    return None


def _build_wizard_layout_css(tokens: dict) -> bytes:
    """Anti-Slop flush hairline layout CSS built on shared Lotus tokens."""
    is_dark = bool(tokens.get("is_dark", False))
    ok_color = "#4ADE80" if is_dark else "#15803D"
    warn_color = "#FBBF24" if is_dark else "#B45309"
    css = f"""
window.wizard-window {{
    background-color: @lk_bg_window;
    color: @lk_text_primary;
    border-radius: 12px;
}}
.sidebar-box {{
    background-color: @lk_bg_surface;
    border-right: 1px solid @lk_border;
    padding: 20px 16px;
}}
.bottom-action-bar {{
    background-color: @lk_bg_surface;
    border-top: 1px solid @lk_border;
    padding: 12px 20px;
}}
.wizard-title {{
    color: @lk_text_primary;
    font-size: 16px;
    font-weight: 700;
}}
.wizard-author {{
    color: @lk_text_secondary;
    font-size: 11px;
    font-weight: 500;
    margin-top: 2px;
}}
.step-label {{
    color: @lk_text_secondary;
    font-size: 13px;
    font-weight: 500;
    border-radius: 6px;
    border: 1px solid transparent;
    padding: 6px 10px;
    transition: none;
}}
.step-label.active {{
    background-color: @lk_bg_elevated;
    color: @lk_text_primary;
    border: 1px solid @lk_border_strong;
    font-weight: 700;
}}
.step-label.completed {{
    background-color: transparent;
    color: @lk_accent_text;
    border-color: transparent;
    font-weight: 600;
}}
.content-box {{
    padding: 24px 28px;
}}
.page-heading {{
    color: @lk_text_primary;
    font-size: 16px;
    font-weight: 700;
    margin-bottom: 4px;
}}
.page-desc {{
    color: @lk_text_secondary;
    font-size: 12px;
    margin-bottom: 14px;
}}
.card-frame {{
    background-color: transparent;
    border: none;
    border-top: 1px solid @lk_border;
    border-bottom: 1px solid @lk_border;
    border-radius: 0;
    padding: 12px 0;
    margin-bottom: 12px;
}}
button.lk-btn-neutral,
button.suggested-action,
combobox button,
.log-view,
progressbar trough,
progressbar progress {{
    border-radius: 6px;
}}
button.lk-btn-neutral,
button.suggested-action {{
    transition: none;
}}
button.lk-btn-neutral:focus,
button.suggested-action:focus,
combobox button:focus {{
    outline: 2px solid @lk_accent_solid;
    outline-offset: 2px;
}}
.status-ok {{
    color: {ok_color};
    font-weight: 700;
}}
.status-warn {{
    color: {warn_color};
    font-weight: 700;
}}
"""
    return css.encode("utf-8")


def scan_system_environment(lang: str = "vi"):
    """Scans system environment, tools, and prerequisites across Linux distros."""
    results = []
    distro = DistroAdapter.detect_distro()

    results.append({
        "id": "distro",
        "name": tr(lang, "scan_distro"),
        "value": f"{distro['name']}",
        "ok": True,
        "detail": f"{distro['family'].upper()} | {distro['pkg_manager']}"
    })

    session_type = os.environ.get("XDG_SESSION_TYPE", "desktop").capitalize()
    results.append({
        "id": "session",
        "name": tr(lang, "scan_session"),
        "value": tr(lang, "scan_ready"),
        "ok": True,
        "detail": session_type
    })

    fws = detect_installed_frameworks()
    installed_names = [k.upper() for k, v in fws.items() if v.get("installed")]
    results.append({
        "id": "im_frameworks",
        "name": tr(lang, "scan_im"),
        "value": tr(lang, "scan_installed") if installed_names else tr(lang, "scan_ready"),
        "ok": len(installed_names) > 0,
        "detail": ", ".join(installed_names) or "Auto"
    })

    gcc_path = shutil.which("gcc") or shutil.which("clang")
    has_prebuilt = DistroAdapter.check_binary_arch_compatible(_ENGINE_BIN)
    gcc_ok = gcc_path is not None or has_prebuilt
    results.append({
        "id": "gcc",
        "name": tr(lang, "scan_gcc"),
        "value": tr(lang, "scan_installed") if gcc_path else (tr(lang, "scan_ready") if has_prebuilt else tr(lang, "scan_missing")),
        "ok": gcc_ok,
        "detail": gcc_path or (_ENGINE_BIN if has_prebuilt else DistroAdapter.get_install_hint("build"))
    })

    so_path = os.path.join(_ENGINE_LIB, "libLotusKeyCAPI.so")
    abi_ok, abi_reason = DistroAdapter.check_capi_library_compatible(so_path)
    if not abi_ok and not _INSTALLED:
        abi_ok, abi_reason = DistroAdapter.ensure_capi_library(BASE_DIR)
    results.append({
        "id": "lotuskey_core",
        "name": tr(lang, "scan_core"),
        "value": tr(lang, "scan_abi_ok") if abi_ok else tr(lang, "scan_missing"),
        "ok": abi_ok,
        "detail": f"{os.path.getsize(so_path):,} bytes" if abi_ok and os.path.exists(so_path) else abi_reason
    })

    results.append({
        "id": "gtk",
        "name": tr(lang, "scan_gtk"),
        "value": tr(lang, "scan_ready"),
        "ok": True,
        "detail": f"GTK {Gtk.get_major_version()}.{Gtk.get_minor_version()}"
    })

    return results


def run_installation_step(step_idx, emit_log, autostart=True):
    """Executes a single installation step and returns True on success."""
    try:
        if step_idx == 1:
            emit_log("Initializing ~/.config/LotusKey and flat flag SVG icons...")
            DistroAdapter.install_user_icons(BASE_DIR)
            cfg = load_config()
            cfg["autostart"] = bool(autostart)
            save_config(cfg)
            emit_log("[OK] Configuration directory and icons initialized.")
            return True

        elif step_idx == 2:
            if _INSTALLED:
                emit_log("Verifying pre-installed engine binary...")
                if os.path.isfile(_ENGINE_BIN) and os.access(_ENGINE_BIN, os.X_OK):
                    emit_log(f"[OK] Engine binary verified: {_ENGINE_BIN}")
                    return True
                emit_log(f"[ERR] Missing engine binary: {_ENGINE_BIN}")
                return False
            else:
                emit_log("Checking libLotusKeyCAPI.so ABI compatibility...")
                capi_ok, capi_msg = DistroAdapter.ensure_capi_library(BASE_DIR)
                emit_log(f" -> {capi_msg}")
                if not capi_ok:
                    return False

                src_file  = _ENGINE_SRC
                out_bin   = _ENGINE_BIN
                lib_dir   = _ENGINE_LIB
                inc_dir   = _ENGINE_INC
                core_dir  = os.path.join(BASE_DIR, "core")
                rules_src = os.path.join(core_dir, "lotus_engine_rules.c")
                cc_bin    = shutil.which("gcc") or shutil.which("clang") or shutil.which("cc")
                uinput_src = os.path.join(BASE_DIR, "src", "uinput_daemon.c")
                uinput_bin = os.path.join(BASE_DIR, "bin", "lotuskey-uinput")

                so0_link = os.path.join(lib_dir, "libLotusKeyCAPI.so.0")
                if not os.path.exists(so0_link):
                    try:
                        os.symlink("libLotusKeyCAPI.so", so0_link)
                    except Exception:
                        pass

                have_prebuilt = DistroAdapter.check_binary_arch_compatible(out_bin)
                if have_prebuilt and (os.environ.get("LOTUSKEY_PREBUILT") == "1" or not cc_bin or not os.path.isfile(src_file)):
                    emit_log(f"Using prebuilt binary: {out_bin}")
                elif cc_bin and os.path.isfile(src_file):
                    emit_log("Compiling IBus engine (ibus-engine-lotuskey)...")
                    cflags, ldflags = DistroAdapter.get_ibus_build_flags(BASE_DIR)
                    cmd = [
                        cc_bin, "-O2", "-s", "-fno-ident",
                        "-Wl,--build-id=none", "-Wl,-z,relro,-z,now",
                        *cflags,
                        f"-I{core_dir}",
                        src_file,
                        rules_src,
                        "-Wl,-rpath,$ORIGIN",
                        "-Wl,-rpath,$ORIGIN/../lib",
                        "-Wl,-rpath,/usr/lib/lotuskey",
                        *ldflags,
                        "-o", out_bin
                    ]
                    res = subprocess.run(cmd, capture_output=True, text=True, check=False)
                    if res.returncode != 0:
                        if DistroAdapter.check_binary_arch_compatible(out_bin):
                            emit_log(f"[WARN] Using prebuilt binary: {out_bin}")
                        else:
                            emit_log(f"[WARN] IBus engine build skipped ({res.stderr.strip()}); continuing with UInput/Fcitx5.")

                    if os.path.isfile(uinput_src) and not (DistroAdapter.check_binary_arch_compatible(uinput_bin) and os.environ.get("LOTUSKEY_PREBUILT") == "1"):
                        cmd_uinput = [
                            cc_bin, "-O2", "-s", "-fno-ident",
                            "-Wl,--build-id=none", "-Wl,-z,relro,-z,now",
                            f"-I{inc_dir}", f"-I{core_dir}",
                            uinput_src, rules_src,
                            f"-L{lib_dir}",
                            "-Wl,-rpath,$ORIGIN",
                            "-Wl,-rpath,$ORIGIN/../lib",
                            "-Wl,-rpath,/usr/lib/lotuskey",
                            "-lLotusKeyCAPI", "-o", uinput_bin
                        ]
                        subprocess.run(cmd_uinput, capture_output=True, text=True, check=False)
                        if os.path.isfile(uinput_bin):
                            os.chmod(uinput_bin, 0o755)
                else:
                    emit_log("[ERR] No C compiler or prebuilt binary available.")
                    return False

                if os.path.isfile(out_bin):
                    os.chmod(out_bin, 0o755)

                emit_log("[OK] Native binaries ready.")
                return True

        elif step_idx == 3:
            emit_log("Registering IBus Component XML and framework configuration...")
            comp_dir = os.path.expanduser("~/.local/share/ibus/component")
            os.makedirs(comp_dir, exist_ok=True)
            xml_content = generate_ibus_component_xml(_ENGINE_BIN, _SETUP_BIN)
            with open(os.path.join(comp_dir, "lotuskey.xml"), "w", encoding="utf-8") as f:
                f.write(xml_content)

            if HAS_IBUS_GI and IBus is not None:
                try:
                    reg = IBus.Registry.new()
                    reg.load_in_dir(comp_dir)
                    reg.load()
                    cache_path = os.path.expanduser("~/.cache/ibus/bus/registry")
                    os.makedirs(os.path.dirname(cache_path), exist_ok=True)
                    reg.save_cache_file(cache_path)
                except Exception as cache_err:
                    emit_log(f"[WARN] Skipped IBus registry cache: {cache_err}")
            emit_log("[OK] IBus component descriptor updated.")
            return True

        elif step_idx == 4:
            emit_log("Creating desktop entry and CLI symlinks...")
            if _INSTALLED:
                subprocess.run(
                    ["update-desktop-database", "-q", os.path.join(_PREFIX, "share", "applications")],
                    check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
                )
                emit_log("[OK] Desktop shortcuts verified.")
                return True
            else:
                local_bin = os.path.expanduser("~/.local/bin")
                os.makedirs(local_bin, exist_ok=True)
                setup_src  = _SETUP_BIN
                menu_src   = _MENU_BIN
                auto_src   = os.path.join(BASE_DIR, "bin", "lotuskey-autostart")
                uinput_src = os.path.join(BASE_DIR, "bin", "lotuskey-uinput")
                wizard_src = os.path.join(BASE_DIR, "bin", "lotuskey-wizard")

                for src in (setup_src, menu_src, auto_src, uinput_src, wizard_src):
                    if os.path.exists(src):
                        os.chmod(src, 0o755)

                links = [
                    (setup_src, os.path.join(local_bin, "lotuskey")),
                    (setup_src, os.path.join(local_bin, "lotuskey-setup")),
                    (menu_src,  os.path.join(local_bin, "lotuskey-menu")),
                ]
                for opt_src, opt_name in (
                    (auto_src, "lotuskey-autostart"),
                    (uinput_src, "lotuskey-uinput"),
                    (wizard_src, "lotuskey-wizard"),
                ):
                    if os.path.exists(opt_src):
                        links.append((opt_src, os.path.join(local_bin, opt_name)))

                for target, link_name in links:
                    if os.path.exists(link_name) or os.path.islink(link_name):
                        os.remove(link_name)
                    os.symlink(target, link_name)

                apps_dir = os.path.expanduser("~/.local/share/applications")
                os.makedirs(apps_dir, exist_ok=True)
                desktop_file = os.path.join(apps_dir, "lotuskey-setup.desktop")
                icon_path = DistroAdapter.get_icon_path(active=True)
                content = (
                    "[Desktop Entry]\n"
                    "Name=Lotus Key Settings\n"
                    "Name[vi]=Lotus Key - Cài đặt\n"
                    "Comment=Vietnamese Input Method for Linux\n"
                    "Comment[vi]=Bộ gõ tiếng Việt cho Linux\n"
                    f"Exec={_quote_desktop_exec_arg(setup_src)}\n"
                    f"Icon={icon_path}\n"
                    "Terminal=false\n"
                    "Type=Application\n"
                    "Categories=Settings;Utility;\n"
                    "Keywords=lotus;lotuskey;vietnamese;telex;vni;ibus;fcitx5;\n"
                )
                with open(desktop_file, "w", encoding="utf-8") as f:
                    f.write(content)
                emit_log("[OK] Desktop entry and CLI commands created.")
                return True

        elif step_idx == 5:
            emit_log("Configuring OS autostart...")
            cfg = load_config()
            cfg["autostart"] = bool(autostart)
            save_config(cfg)
            set_autostart(bool(autostart), cfg.get("im_framework", "auto"))
            if autostart:
                emit_log("[OK] Autostart entry written to ~/.config/autostart/lotuskey.desktop.")
            else:
                emit_log("[OK] Autostart disabled per user preference.")
            return True

        elif step_idx == 6:
            emit_log("Synchronizing input method framework and activating engine...")
            cfg = load_config()
            macros = load_macros()
            if os.environ.get("LOTUSKEY_NO_DAEMON") == "1":
                eff = resolve_effective_framework(cfg.get("im_framework", "auto"))
            else:
                eff = apply_framework_config(cfg, macros, switch_daemon=False)
                if eff == "ibus" and shutil.which("ibus") and (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
                    subprocess.run(["ibus", "restart"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5)
                    time.sleep(1.0)
                    subprocess.run(["ibus", "engine", "lotuskey"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5)
            emit_log(f"[OK] LotusKey activated (Backend: {eff.upper()}).")
            return True

    except Exception as e:
        emit_log(f"[ERR] {e}")
        return False
    return False


def _launch_settings_panel() -> None:
    """Starts LotusKey settings UI safely without leaking child FD/session."""
    if os.path.isfile(_SETUP_BIN) and os.access(_SETUP_BIN, os.X_OK):
        cmd = [_SETUP_BIN]
    else:
        cmd = [sys.executable, os.path.join(BASE_DIR, "ui", "setup_panel.py")]
    try:
        subprocess.Popen(
            cmd,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            start_new_session=True,
        )
    except Exception:
        pass


def run_silent_setup():
    """Runs silent setup without GUI."""
    cfg = load_config()
    lang = normalize_lang(cfg.get("ui_lang", "vi"))
    print("=" * 64)
    print(f"{tr(lang, 'wiz_title')} (Silent Mode)")
    print(tr(lang, "wiz_author"))
    print("=" * 64)

    steps = [
        (1, tr(lang, "wiz_s1")),
        (2, tr(lang, "wiz_s2")),
        (3, tr(lang, "wiz_s3")),
        (4, tr(lang, "wiz_s4")),
        (5, tr(lang, "wiz_s5")),
        (6, tr(lang, "wiz_s6")),
    ]

    def log(msg):
        print(f"  {msg}")

    all_ok = True
    for idx, name in steps:
        print(f"\n[{idx}/6] {name}...")
        ok = run_installation_step(idx, log)
        if not ok:
            print(f"  [FAIL] {name}")
            all_ok = False
            break
        print(f"  [DONE] {name}")

    if all_ok:
        print("\n" + "=" * 64)
        print(tr(lang, "wiz_finish_head"))
        print("=" * 64)
        if "--open-settings" in sys.argv and (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
            _launch_settings_panel()
        return 0
    return 1


class SetupWizard(Gtk.Window):
    def __init__(self):
        self.cfg = load_config()
        self.lang = normalize_lang(self.cfg.get("ui_lang", "vi"))
        super().__init__(title=tr(self.lang, "wiz_title"))
        self.set_default_size(680, 500)
        self.set_position(Gtk.WindowPosition.CENTER)
        self.set_resizable(False)
        self._updating_ui = False
        self._install_running = False
        self._install_failed = False
        self.current_page = 0
        self._autostart_pref = bool(self.cfg.get("autostart", True))
        self._open_cfg_pref = True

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
        tokens = apply_gtk_theme(self.cfg, self._theme_provider)
        try:
            self._layout_provider.load_from_data(_build_wizard_layout_css(tokens))
        except Exception:
            pass
        self.get_style_context().add_class("wizard-window")

        pb = _load_wizard_brand_pixbuf(48)
        if pb is not None:
            self.set_icon(pb)

        self.root_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.add(self.root_box)
        self._build_wizard_layout()

    def _t(self, key: str) -> str:
        return tr(self.lang, key)

    def _build_wizard_layout(self):
        for child in self.root_box.get_children():
            self.root_box.remove(child)

        self.set_title(self._t("wiz_title"))

        main_h_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        self.root_box.pack_start(main_h_box, True, True, 0)

        # Left Sidebar
        self.sidebar_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.sidebar_box.set_size_request(200, -1)
        self.sidebar_box.get_style_context().add_class("sidebar-box")
        main_h_box.pack_start(self.sidebar_box, False, False, 0)

        brand_row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        brand_img = Gtk.Image()
        brand_pb = _load_wizard_brand_pixbuf(26)
        if brand_pb is not None:
            brand_img.set_from_pixbuf(brand_pb)
        brand_row.pack_start(brand_img, False, False, 0)

        lbl_logo = Gtk.Label(label=self._t("app_name"), xalign=0)
        lbl_logo.get_style_context().add_class("wizard-title")
        brand_row.pack_start(lbl_logo, True, True, 0)
        self.sidebar_box.pack_start(brand_row, False, False, 0)

        lbl_author = Gtk.Label(label=self._t("wiz_author"), xalign=0)
        lbl_author.get_style_context().add_class("wizard-author")
        lbl_author.set_line_wrap(True)
        lbl_author.set_max_width_chars(24)
        self.sidebar_box.pack_start(lbl_author, False, False, 0)

        sep = Gtk.Separator(orientation=Gtk.Orientation.HORIZONTAL)
        sep.set_margin_top(12)
        sep.set_margin_bottom(12)
        self.sidebar_box.pack_start(sep, False, False, 0)

        self.step_labels = []
        step_names = [
            self._t("wiz_step_1"),
            self._t("wiz_step_2"),
            self._t("wiz_step_3"),
            self._t("wiz_step_4"),
        ]
        for sname in step_names:
            lbl = Gtk.Label(label=sname, xalign=0)
            lbl.get_style_context().add_class("step-label")
            self.step_labels.append(lbl)
            self.sidebar_box.pack_start(lbl, False, False, 0)

        self.sidebar_box.pack_start(Gtk.Box(), True, True, 0)

        # Language selector at bottom of sidebar
        lang_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=6)
        lbl_lang = Gtk.Label(label=self._t("lang_label"), xalign=0)
        lbl_lang.set_markup(f"<small>{self._t('lang_label')}</small>")
        self.cmb_lang = Gtk.ComboBoxText()
        self.cmb_lang.append("vi", self._t("lang_vi"))
        self.cmb_lang.append("en", self._t("lang_en"))
        self.cmb_lang.set_active_id(self.lang)
        self.cmb_lang.connect("changed", self._on_lang_changed)
        lang_box.pack_start(lbl_lang, False, False, 0)
        lang_box.pack_end(self.cmb_lang, True, True, 0)
        self.sidebar_box.pack_end(lang_box, False, False, 0)

        # Right Content Area (Stack)
        self.stack = Gtk.Stack()
        self.stack.set_transition_type(Gtk.StackTransitionType.SLIDE_LEFT_RIGHT)
        self.stack.set_transition_duration(200)
        main_h_box.pack_start(self.stack, True, True, 0)

        self._build_welcome_page()
        self._build_scan_page()
        self._build_install_page()
        self._build_finish_page()

        # Bottom Action Bar (full-width spanning container)
        bottom_box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
        bottom_box.get_style_context().add_class("bottom-action-bar")
        bottom_box.set_hexpand(True)
        bottom_box.set_halign(Gtk.Align.FILL)

        self.btn_cancel = Gtk.Button(label=self._t("wiz_btn_cancel"))
        self.btn_cancel.get_style_context().add_class("lk-btn-neutral")
        self.btn_cancel.connect("clicked", lambda _w: self.close())

        self.btn_back = Gtk.Button(label=self._t("wiz_btn_back"))
        self.btn_back.get_style_context().add_class("lk-btn-neutral")
        self.btn_back.connect("clicked", self._on_back_clicked)
        self.btn_back.set_sensitive(False)

        self.btn_next = Gtk.Button(label=self._t("wiz_btn_next"))
        self.btn_next.get_style_context().add_class("suggested-action")
        self.btn_next.connect("clicked", self._on_next_clicked)

        bottom_box.pack_end(self.btn_next, False, False, 0)
        bottom_box.pack_end(self.btn_back, False, False, 0)
        bottom_box.pack_end(self.btn_cancel, False, False, 0)

        self.root_box.pack_end(bottom_box, False, False, 0)
        self.root_box.show_all()
        self._update_ui_state()

    def _on_lang_changed(self, combo):
        if self._updating_ui or self._install_running:
            return
        if hasattr(self, "chk_autostart_welcome"):
            self._autostart_pref = self.chk_autostart_welcome.get_active()
        if hasattr(self, "chk_open_config_welcome"):
            self._open_cfg_pref = self.chk_open_config_welcome.get_active()
        new_lang = normalize_lang(combo.get_active_id())
        if new_lang != self.lang:
            self.lang = new_lang
            self.cfg["ui_lang"] = new_lang
            save_config(self.cfg)
            GLib.idle_add(self._build_wizard_layout)

    def _build_welcome_page(self):
        page = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        page.get_style_context().add_class("content-box")

        lbl_head = Gtk.Label(label=self._t("wiz_welcome_head"), xalign=0)
        lbl_head.get_style_context().add_class("page-heading")
        page.pack_start(lbl_head, False, False, 0)

        lbl_desc = Gtk.Label(label=self._t("wiz_welcome_desc"), xalign=0)
        lbl_desc.get_style_context().add_class("page-desc")
        page.pack_start(lbl_desc, False, False, 0)

        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        card.get_style_context().add_class("card-frame")

        lbl_info = Gtk.Label(label=self._t("wiz_welcome_body"), use_markup=True, xalign=0)
        lbl_info.set_line_wrap(True)
        card.pack_start(lbl_info, False, False, 0)
        page.pack_start(card, False, False, 0)

        self.chk_autostart_welcome = Gtk.CheckButton(label=self._t("wiz_chk_autostart"))
        self.chk_autostart_welcome.set_active(self._autostart_pref)
        self.chk_autostart_welcome.connect(
            "toggled", lambda w: setattr(self, "_autostart_pref", w.get_active())
        )
        page.pack_start(self.chk_autostart_welcome, False, False, 4)

        self.chk_open_config_welcome = Gtk.CheckButton(label=self._t("wiz_chk_open_cfg"))
        self.chk_open_config_welcome.set_active(self._open_cfg_pref)
        self.chk_open_config_welcome.connect("toggled", self._on_open_cfg_welcome_toggled)
        page.pack_start(self.chk_open_config_welcome, False, False, 4)

        self.stack.add_named(page, "page_welcome")

    def _on_open_cfg_welcome_toggled(self, chk):
        self._open_cfg_pref = chk.get_active()
        if hasattr(self, "chk_open_config_finish"):
            self.chk_open_config_finish.set_active(self._open_cfg_pref)

    def _build_scan_page(self):
        page = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        page.get_style_context().add_class("content-box")

        lbl_head = Gtk.Label(label=self._t("wiz_scan_head"), xalign=0)
        lbl_head.get_style_context().add_class("page-heading")
        page.pack_start(lbl_head, False, False, 0)

        lbl_desc = Gtk.Label(label=self._t("wiz_scan_desc"), xalign=0)
        lbl_desc.get_style_context().add_class("page-desc")
        page.pack_start(lbl_desc, False, False, 0)

        self.scan_container = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.scan_container.get_style_context().add_class("card-frame")
        page.pack_start(self.scan_container, True, True, 0)

        btn_rescan = Gtk.Button(label=self._t("wiz_btn_rescan"))
        btn_rescan.get_style_context().add_class("lk-btn-neutral")
        btn_rescan.set_halign(Gtk.Align.START)
        btn_rescan.connect("clicked", lambda w: self._refresh_scan_results())
        page.pack_start(btn_rescan, False, False, 0)

        self.stack.add_named(page, "page_scan")

    def _refresh_scan_results(self):
        for child in self.scan_container.get_children():
            self.scan_container.remove(child)

        results = scan_system_environment(self.lang)
        for item in results:
            row = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
            status_symbol = "✔" if item["ok"] else "✖"
            status_class = "status-ok" if item["ok"] else "status-err"
            lbl_sym = Gtk.Label(label=status_symbol)
            lbl_sym.get_style_context().add_class(status_class)
            row.pack_start(lbl_sym, False, False, 0)

            lbl_name = Gtk.Label(label=f"<b>{item['name']}</b>: {item['value']}", use_markup=True, xalign=0)
            lbl_name.set_line_wrap(True)
            row.pack_start(lbl_name, True, True, 0)

            self.scan_container.pack_start(row, False, False, 2)
        self.scan_container.show_all()

    def _build_install_page(self):
        page = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        page.get_style_context().add_class("content-box")

        lbl_head = Gtk.Label(label=self._t("wiz_inst_head"), xalign=0)
        lbl_head.get_style_context().add_class("page-heading")
        page.pack_start(lbl_head, False, False, 0)

        self.lbl_install_status = Gtk.Label(label=self._t("wiz_inst_prep"), xalign=0)
        self.lbl_install_status.get_style_context().add_class("page-desc")
        page.pack_start(self.lbl_install_status, False, False, 0)

        self.progress_bar = Gtk.ProgressBar()
        self.progress_bar.set_fraction(0.0)
        self.progress_bar.set_show_text(True)
        page.pack_start(self.progress_bar, False, False, 8)

        self.install_step_titles = [
            f"1. {self._t('wiz_s1')}",
            f"2. {self._t('wiz_s2')}",
            f"3. {self._t('wiz_s3')}",
            f"4. {self._t('wiz_s4')}",
            f"5. {self._t('wiz_s5')}",
            f"6. {self._t('wiz_s6')}",
        ]
        self.install_step_labels = []
        step_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        step_box.get_style_context().add_class("card-frame")
        for s in self.install_step_titles:
            lbl = Gtk.Label(label=f"• {s}", xalign=0)
            self.install_step_labels.append(lbl)
            step_box.pack_start(lbl, False, False, 1)
        page.pack_start(step_box, False, False, 0)

        expander = Gtk.Expander(label=self._t("wiz_inst_log"))
        scroll = Gtk.ScrolledWindow()
        scroll.set_size_request(-1, 80)
        self.log_text_view = Gtk.TextView()
        self.log_text_view.set_editable(False)
        self.log_text_view.set_cursor_visible(False)
        self.log_text_view.get_style_context().add_class("log-view")
        self.log_buffer = self.log_text_view.get_buffer()
        scroll.add(self.log_text_view)
        expander.add(scroll)
        page.pack_start(expander, True, True, 0)

        self.stack.add_named(page, "page_install")

    def _build_finish_page(self):
        page = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        page.get_style_context().add_class("content-box")

        lbl_head = Gtk.Label(label=self._t("wiz_finish_head"), xalign=0)
        lbl_head.get_style_context().add_class("page-heading")
        page.pack_start(lbl_head, False, False, 0)

        lbl_desc = Gtk.Label(label=self._t("wiz_finish_desc"), xalign=0)
        lbl_desc.get_style_context().add_class("page-desc")
        page.pack_start(lbl_desc, False, False, 0)

        card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        card.get_style_context().add_class("card-frame")

        lbl_sum = Gtk.Label(label=self._t("wiz_finish_body"), use_markup=True, xalign=0)
        lbl_sum.set_line_wrap(True)
        card.pack_start(lbl_sum, False, False, 0)
        page.pack_start(card, False, False, 0)

        self.chk_open_config_finish = Gtk.CheckButton(label=self._t("wiz_chk_open_now"))
        self.chk_open_config_finish.set_active(self._open_cfg_pref)
        self.chk_open_config_finish.connect(
            "toggled", lambda w: setattr(self, "_open_cfg_pref", w.get_active())
        )
        page.pack_start(self.chk_open_config_finish, False, False, 4)

        self.stack.add_named(page, "page_finish")

    def _append_log(self, text):
        def _do_append():
            end_iter = self.log_buffer.get_end_iter()
            self.log_buffer.insert(end_iter, text + "\n")
            self.log_text_view.scroll_to_iter(self.log_buffer.get_end_iter(), 0.0, False, 0.0, 0.0)
        GLib.idle_add(_do_append)

    def _update_ui_state(self):
        page_names = ["page_welcome", "page_scan", "page_install", "page_finish"]
        self.stack.set_visible_child_name(page_names[self.current_page])

        for idx, lbl in enumerate(self.step_labels):
            ctx = lbl.get_style_context()
            ctx.remove_class("active")
            ctx.remove_class("completed")
            if idx == self.current_page:
                ctx.add_class("active")
            elif idx < self.current_page:
                ctx.add_class("completed")

        if self.current_page == 0:
            self.btn_back.set_sensitive(False)
            self.btn_cancel.set_sensitive(True)
            self.btn_cancel.set_visible(True)
            self.btn_next.set_label(self._t("wiz_btn_next"))
            self.btn_next.set_sensitive(True)
        elif self.current_page == 1:
            self.btn_back.set_sensitive(True)
            self.btn_cancel.set_sensitive(True)
            self.btn_cancel.set_visible(True)
            self.btn_next.set_label(self._t("wiz_btn_install"))
            self.btn_next.set_sensitive(True)
            self._refresh_scan_results()
        elif self.current_page == 2:
            self._install_running = True
            self._install_failed = False
            self.lbl_install_status.set_text(self._t("wiz_inst_prep"))
            self.progress_bar.set_fraction(0.0)
            for lbl, title in zip(self.install_step_labels, self.install_step_titles):
                lbl.set_text(f"• {title}")
            self.btn_back.set_sensitive(False)
            self.btn_cancel.set_sensitive(False)
            self.btn_cancel.set_visible(True)
            self.btn_next.set_sensitive(False)
            self.btn_next.set_label(self._t("wiz_btn_installing"))
            threading.Thread(target=self._run_installation_thread, daemon=True).start()
        elif self.current_page == 3:
            self.btn_back.set_sensitive(False)
            self.btn_cancel.set_visible(False)
            self.btn_next.set_sensitive(True)
            self.btn_next.set_label(self._t("wiz_btn_finish"))

    def _on_next_clicked(self, widget):
        if self.current_page == 3:
            if self.chk_open_config_finish.get_active():
                _launch_settings_panel()
            self.close()
            return

        if self.current_page == 2:
            if self._install_running:
                return
            if self._install_failed:
                self._update_ui_state()
                return

        self.current_page += 1
        self._update_ui_state()

    def _on_back_clicked(self, widget):
        if self.current_page == 2 and self._install_running:
            return
        if self.current_page > 0:
            self.current_page -= 1
            self._update_ui_state()

    def _run_installation_thread(self):
        steps = [
            (1, self._t("wiz_s1")),
            (2, self._t("wiz_s2")),
            (3, self._t("wiz_s3")),
            (4, self._t("wiz_s4")),
            (5, self._t("wiz_s5")),
            (6, self._t("wiz_s6")),
        ]

        total_steps = len(steps)
        autostart_val = bool(self._autostart_pref)
        for idx, name in steps:
            def _update_status(s_name=name, i=idx):
                self.lbl_install_status.set_text(
                    tr(self.lang, "wiz_inst_running", i=i, total=total_steps, name=s_name)
                )
                self.progress_bar.set_fraction((i - 1) / total_steps)
            GLib.idle_add(_update_status)

            ok = run_installation_step(idx, self._append_log, autostart=autostart_val)
            time.sleep(0.25)

            def _mark_done(i=idx, success=ok):
                sym = "✔" if success else "✖"
                raw = self.install_step_titles[i - 1]
                self.install_step_labels[i - 1].set_text(f"{sym} {raw}")
                if success:
                    self.progress_bar.set_fraction(i / total_steps)
            GLib.idle_add(_mark_done)

            if not ok:
                def _on_fail():
                    self._install_running = False
                    self._install_failed = True
                    self.lbl_install_status.set_text(self._t("wiz_inst_fail"))
                    self.btn_back.set_sensitive(True)
                    self.btn_cancel.set_sensitive(True)
                    self.btn_next.set_label("Thử lại" if self.lang == "vi" else "Retry")
                    self.btn_next.set_sensitive(True)
                GLib.idle_add(_on_fail)
                return

        def _finish():
            self._install_running = False
            self._install_failed = False
            self.lbl_install_status.set_text(self._t("wiz_inst_done"))
            self.current_page = 3
            self._update_ui_state()
        GLib.idle_add(_finish)


if __name__ == "__main__":
    if "--silent" in sys.argv or "--auto" in sys.argv:
        sys.exit(run_silent_setup())
    win = SetupWizard()
    win.connect("destroy", Gtk.main_quit)
    win.show_all()
    Gtk.main()
