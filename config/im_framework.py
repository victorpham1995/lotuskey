#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
LotusKey - Multi-Framework Linux Input Method Adapter
Supports:
  1. IBus (GNOME, Cinnamon, Budgie, MATE, Unity, XFCE)
  2. Fcitx5 (KDE Plasma, Hyprland, Sway, Cosmic, LXQt, XFCE)
  3. UInput / Evdev (Universal Kernel-level Daemon for any Wayland/X11 WM)
"""

try:
    import fcntl
except ImportError:
    fcntl = None
import ast
import glob
import os
import platform
import shutil
import subprocess
import tempfile
import time
from typing import Dict, Any, List
from config.distro_adapter import DistroAdapter

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SUPPORTED_FRAMEWORKS = [
    ("auto", "Tự động theo Desktop (Auto-detect)"),
    ("ibus", "IBus Native Engine (GNOME / Ubuntu / Mint)"),
    ("fcitx5", "Fcitx5 Framework (KDE Plasma / Hyprland / Sway)"),
    ("uinput", "UInput / Evdev Kernel Daemon (Universal WM)"),
]


def detect_desktop_environment() -> Dict[str, str]:
    """Detects current desktop environment and display server."""
    xdg_desktop = os.environ.get("XDG_CURRENT_DESKTOP", "")
    desktop_session = os.environ.get("DESKTOP_SESSION", "")
    session_type = os.environ.get("XDG_SESSION_TYPE", "")
    if not session_type:
        if os.environ.get("WAYLAND_DISPLAY"):
            session_type = "wayland"
        elif os.environ.get("DISPLAY"):
            session_type = "x11"
        else:
            session_type = "tty"

    gtk_im = os.environ.get("GTK_IM_MODULE", "")
    qt_im = os.environ.get("QT_IM_MODULE", "")
    xmodifiers = os.environ.get("XMODIFIERS", "")

    return {
        "desktop": (xdg_desktop or desktop_session or "Unknown"),
        "desktop_session": desktop_session,
        "session_type": session_type.lower(),
        "gtk_im": gtk_im,
        "qt_im": qt_im,
        "xmodifiers": xmodifiers,
    }


def _is_gnome_desktop(env: Dict[str, str] = None) -> bool:
    env = env or detect_desktop_environment()
    combined = f"{env.get('desktop', '')} {env.get('desktop_session', '')}".lower()
    return any(k in combined for k in ("gnome", "ubuntu", "unity")) or _is_process_running("gnome-shell")


def _is_process_running(proc_name: str) -> bool:
    try:
        res = subprocess.run(
            ["pgrep", "-x", proc_name[:15]],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
        )
        return res.returncode == 0
    except Exception:
        return False


def sync_ibus_wayland_socket() -> None:
    """Ensures X11/CLI IBus socket file (<id>-unix-0) symlinks to active Wayland socket (<id>-unix-wayland-0)."""
    try:
        bus_dir = os.path.expanduser("~/.config/ibus/bus")
        if not os.path.isdir(bus_dir):
            return
        wayland_files = sorted(
            glob.glob(os.path.join(bus_dir, "*-unix-wayland-*")),
            key=lambda p: os.path.getmtime(p),
            reverse=True,
        )
        for wf in wayland_files:
            if os.path.getsize(wf) > 64:
                machine_id = os.path.basename(wf).split("-")[0]
                x11_file = os.path.join(bus_dir, f"{machine_id}-unix-0")
                if os.path.islink(x11_file) or os.path.exists(x11_file):
                    try:
                        os.remove(x11_file)
                    except OSError:
                        pass
                os.symlink(os.path.basename(wf), x11_file)
                break
    except Exception:
        pass


def get_uinput_binary() -> str:
    candidates = [
        os.path.join(BASE_DIR, "bin", "lotuskey-uinput"),
        os.path.abspath(os.path.join(BASE_DIR, "..", "..", "lib", "lotuskey", "lotuskey-uinput")),
        os.path.abspath(os.path.join(BASE_DIR, "..", "..", "bin", "lotuskey-uinput")),
        "/usr/lib/lotuskey/lotuskey-uinput",
    ]
    for cand in candidates:
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    which_bin = shutil.which("lotuskey-uinput")
    return which_bin or candidates[0]


def detect_installed_frameworks() -> Dict[str, Dict[str, Any]]:
    """Scans the system for all supported input method frameworks and their status."""
    ibus_bin = shutil.which("ibus") or shutil.which("ibus-daemon")
    fcitx5_bin = shutil.which("fcitx5")
    uinput_bin = get_uinput_binary()
    uinput_dev = os.path.exists("/dev/uinput") or os.path.exists("/dev/input/uinput")
    uinput_writable = (
        os.access("/dev/uinput", os.W_OK)
        if os.path.exists("/dev/uinput")
        else (os.access("/dev/input/uinput", os.W_OK) if os.path.exists("/dev/input/uinput") else False)
    )

    arch = platform.machine()
    fcitx5_dirs = [
        f"/usr/lib/{arch}-linux-gnu/fcitx5",
        "/usr/lib64/fcitx5",
        "/usr/lib/fcitx5",
        "/run/current-system/sw/lib/fcitx5",
    ]
    fcitx5_lotus_so = any(os.path.exists(os.path.join(d, "liblotus.so")) for d in fcitx5_dirs)
    fcitx5_vn_addon = "lotus" if fcitx5_lotus_so else ""

    return {
        "ibus": {
            "installed": ibus_bin is not None,
            "running": _is_process_running("ibus-daemon"),
            "binary": ibus_bin or "",
            "detail": "IBus Native C Engine (ibus-engine-lotuskey)",
        },
        "fcitx5": {
            "installed": fcitx5_bin is not None,
            "running": _is_process_running("fcitx5"),
            "has_lotus_addon": bool(fcitx5_vn_addon),
            "vn_addon_name": fcitx5_vn_addon or "lotus",
            "binary": fcitx5_bin or "",
            "detail": "Fcitx5 + Lotus Addon" if fcitx5_vn_addon else "Fcitx5 Framework",
        },
        "uinput": {
            "installed": os.path.isfile(uinput_bin) and uinput_dev,
            "running": _is_process_running("lotuskey-uinput"),
            "writable": uinput_writable,
            "binary": uinput_bin,
            "detail": "Evdev/UInput Direct Kernel Daemon",
        },
    }


def resolve_effective_framework(preferred: str = "auto") -> str:
    """Determines which IM backend should be active given user preference and desktop session."""
    frameworks = detect_installed_frameworks()
    if preferred in ("ibus", "fcitx5", "uinput"):
        if frameworks.get(preferred, {}).get("installed", False) or preferred == "uinput":
            return preferred

    env = detect_desktop_environment()
    desktop_lower = env["desktop"].lower()
    fcitx5_ready = bool(
        frameworks["fcitx5"]["installed"] and frameworks["fcitx5"].get("has_lotus_addon")
    )

    # 1. If GNOME, Unity, Cinnamon, Budgie, MATE -> IBus is native
    if _is_gnome_desktop(env) or any(k in desktop_lower for k in ("cinnamon", "budgie", "mate", "pantheon")):
        if frameworks["ibus"]["installed"]:
            return "ibus"

    # 2. If KDE, Hyprland, Sway, LXQt, Cosmic -> prefer Fcitx5 only if Lotus addon is installed
    if any(k in desktop_lower for k in ("kde", "plasma", "hyprland", "sway", "lxqt", "cosmic")):
        if frameworks["fcitx5"]["running"] or "fcitx" in env["gtk_im"].lower() or "fcitx" in env["xmodifiers"].lower():
            if fcitx5_ready:
                return "fcitx5"
        if frameworks["ibus"]["running"]:
            return "ibus"
        if fcitx5_ready:
            return "fcitx5"

    # 3. Check currently running daemon
    if frameworks["ibus"]["running"]:
        return "ibus"
    if frameworks["fcitx5"]["running"] and fcitx5_ready:
        return "fcitx5"
    if frameworks["uinput"]["running"]:
        return "uinput"

    # 4. Fallback to installed framework
    if frameworks["ibus"]["installed"]:
        return "ibus"
    if fcitx5_ready:
        return "fcitx5"
    return "uinput"


def _read_package_version() -> str:
    ver_file = os.path.join(BASE_DIR, "packaging", "VERSION")
    try:
        with open(ver_file, "r", encoding="utf-8") as f:
            ver = f.read().strip()
        if ver:
            return ver
    except OSError:
        pass
    return "2.5.0"


def generate_ibus_component_xml(engine_exec: str, setup_exec: str) -> str:
    """Generates IBus component XML dynamically without hardcoded developer paths."""
    icon_path = DistroAdapter.get_status_icon_path(active=True, icon_style="flag", flag_variant="us")
    version = _read_package_version()
    return f"""<?xml version="1.0" encoding="utf-8"?>
<!--
    LotusKey (ibus-LotusKey) - IBus Component Specification
    High-performance Native Vietnamese Input Method Engine for Linux Wayland/X11
-->
<component>
    <name>org.freedesktop.IBus.LotusKey</name>
    <description>LotusKey Vietnamese Input Method Engine</description>
    <version>{version}</version>
    <author>Victor Pham</author>
    <homepage>https://github.com/victorpham1995/lotuskey</homepage>
    <license>MIT</license>
    <exec>{engine_exec} --ibus</exec>
    <textdomain>ibus-LotusKey</textdomain>
    <observed-paths>
        <path>{engine_exec}</path>
    </observed-paths>
    <engines>
        <engine>
            <name>lotuskey</name>
            <longname>LotusKey - Telex</longname>
            <description>Bộ gõ tiếng Việt LotusKey (Telex / Hybrid)</description>
            <language>vi</language>
            <license>MIT</license>
            <author>Victor Pham</author>
            <icon>{icon_path}</icon>
            <layout>us</layout>
            <rank>99</rank>
            <symbol>VN</symbol>
            <icon_prop_key>InputMode</icon_prop_key>
            <setup>{setup_exec}</setup>
        </engine>
        <engine>
            <name>lotuskey-vni</name>
            <longname>LotusKey - VNI</longname>
            <description>Bộ gõ tiếng Việt LotusKey (VNI)</description>
            <language>vi</language>
            <license>MIT</license>
            <author>Victor Pham</author>
            <icon>{icon_path}</icon>
            <layout>us</layout>
            <rank>98</rank>
            <symbol>VN</symbol>
            <icon_prop_key>InputMode</icon_prop_key>
            <setup>{setup_exec}</setup>
        </engine>
        <engine>
            <name>lotus</name>
            <longname>LotusKey - Telex (Legacy)</longname>
            <description>LotusKey Telex Compatibility Alias</description>
            <language>vi</language>
            <license>MIT</license>
            <author>Victor Pham</author>
            <icon>{icon_path}</icon>
            <layout>us</layout>
            <rank>97</rank>
            <symbol>VN</symbol>
            <icon_prop_key>InputMode</icon_prop_key>
            <setup>{setup_exec}</setup>
        </engine>
        <engine>
            <name>lotus-vni</name>
            <longname>LotusKey - VNI (Legacy)</longname>
            <description>LotusKey VNI Compatibility Alias</description>
            <language>vi</language>
            <license>MIT</license>
            <author>Victor Pham</author>
            <icon>{icon_path}</icon>
            <layout>us</layout>
            <rank>96</rank>
            <symbol>VN</symbol>
            <icon_prop_key>InputMode</icon_prop_key>
            <setup>{setup_exec}</setup>
        </engine>
    </engines>
</component>
"""


def sync_fcitx5_config(cfg: Dict[str, Any], macros: List[Dict[str, str]] = None) -> bool:
    """Synchronizes LotusKey configuration & macros with Fcitx5 (both config files and D-Bus)."""
    try:
        fcitx5_conf_dir = os.path.expanduser("~/.config/fcitx5/conf")
        os.makedirs(fcitx5_conf_dir, exist_ok=True)

        im_idx = cfg.get("input_method", 0)
        im_name = "VNI" if im_idx == 1 else ("Telex + VNI" if im_idx == 2 else "Telex")

        cs_id = cfg.get("charset", 0)
        cs_map = {
            0: "Unicode",
            9: "Unicode tổ hợp",
            31: "Unicode tổ hợp",
            5: "TCVN3 (ABC)",
            27: "TCVN3 (ABC)",
            12: "VNI Windows",
            34: "VNI Windows",
        }
        cs_name = cs_map.get(cs_id, "Unicode")

        out_mode = str(cfg.get("output_mode", "preedit")).lower()
        if not cfg.get("enabled", True):
            fcitx_mode = "OFF"
        elif out_mode == "surrounding":
            fcitx_mode = "Surrounding Text"
        elif out_mode in ("forward", "uinput"):
            fcitx_mode = "Uinput (Smooth)"
        else:
            fcitx_mode = "Preedit"

        w2u_val = cfg.get("w2u", True)
        if w2u_val == "non_start":
            w2u_str = "Non-Start"
        elif w2u_val:
            w2u_str = "Everywhere"
        else:
            w2u_str = "Disabled"

        bracket_str = "Everywhere" if cfg.get("bracket_transform", True) else "Disabled"

        theme_val = str(cfg.get("theme", "auto")).lower()
        icon_theme_str = "Dark" if theme_val == "dark" else ("Light" if theme_val == "light" else "Auto")
        use_lotus_icons = (str(cfg.get("icon_style", "flag")).lower() == "lotus")

        bool_str = lambda v: "True" if v else "False"

        conf_content = (
            f"# Generated by LotusKey Multi-Framework Adapter\n"
            f"Mode={fcitx_mode}\n"
            f"InputMethod={im_name}\n"
            f"OutputCharset={cs_name}\n"
            f"SpellCheck={bool_str(cfg.get('auto_correct', True))}\n"
            f"AutoNonVnRestore={bool_str(cfg.get('auto_correct', True))}\n"
            f"ModernStyle={bool_str(cfg.get('modern_tone_style', True))}\n"
            f"FreeMarking={bool_str(cfg.get('free_tone_marking', True))}\n"
            f"EnableMacro={bool_str(cfg.get('macro_enabled', True))}\n"
            f"CapitalizeMacro={bool_str(cfg.get('auto_capitalize_macro', True))}\n"
            f"EnableMacroInOffMode={bool_str(cfg.get('macro_in_off_mode', False))}\n"
            f"QuickTelex={bool_str(cfg.get('quick_telex', False))}\n"
            f"W2U={w2u_str}\n"
            f"BracketTransform={bracket_str}\n"
            f"UseLotusIcons={bool_str(use_lotus_icons)}\n"
            f"IconTheme={icon_theme_str}\n"
            f"PreeditUnderline={bool_str(cfg.get('preedit_underline', False))}\n"
        )
        conf_path = os.path.join(fcitx5_conf_dir, "lotus.conf")
        with open(conf_path, "w", encoding="utf-8") as f:
            f.write(conf_content)
        try:
            os.chmod(conf_path, 0o600)
        except OSError:
            pass

        frameworks = detect_installed_frameworks()
        addon_name = frameworks.get("fcitx5", {}).get("vn_addon_name", "lotus")

        # Ensure Fcitx5 profile includes lotus input method
        profile_path = os.path.expanduser("~/.config/fcitx5/profile")
        if not os.path.exists(profile_path):
            profile_content = (
                "[Groups/0]\n"
                "Name=Default\n"
                "Default Layout=us\n"
                f"DefaultIM={addon_name}\n\n"
                "[Groups/0/Items/0]\n"
                "Name=keyboard-us\n"
                "Layout=\n\n"
                "[Groups/0/Items/1]\n"
                f"Name={addon_name}\n"
                "Layout=\n\n"
                "[GroupOrder]\n"
                "0=Default\n"
            )
            with open(profile_path, "w", encoding="utf-8") as f:
                f.write(profile_content)
            try:
                os.chmod(profile_path, 0o600)
            except OSError:
                pass

        # Sync macros to Fcitx5 lotus-macro.conf if provided
        if macros is not None:
            lines = ["# Generated by LotusKey\n"]
            for idx, item in enumerate(macros):
                k = item.get("key", "").strip()
                v = item.get("value", "").strip()
                if k and v:
                    lines.append(f"[Macro/{idx}]\nKey={k}\nValue={v}\n\n")
            macro_conf_path = os.path.join(fcitx5_conf_dir, "lotus-macro.conf")
            with open(macro_conf_path, "w", encoding="utf-8") as f:
                f.writelines(lines)
            try:
                os.chmod(macro_conf_path, 0o600)
            except OSError:
                pass

        # If fcitx5 is running, trigger hot-reload and state switch
        if _is_process_running("fcitx5") and shutil.which("fcitx5-remote"):
            subprocess.run(
                ["fcitx5-remote", "-r"],
                check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                timeout=2,
            )
            if cfg.get("enabled", True):
                subprocess.run(
                    ["fcitx5-remote", "-s", addon_name],
                    check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                    timeout=2,
                )
            else:
                subprocess.run(
                    ["fcitx5-remote", "-c"],
                    check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                    timeout=2,
                )
        return True
    except Exception as e:
        print(f"Warning syncing Fcitx5 config: {e}")
        return False


def write_im_environment_profile(framework: str) -> None:
    """Writes ~/.config/environment.d/90-lotuskey-im.conf for Wayland/systemd sessions."""
    env_dir = os.path.expanduser("~/.config/environment.d")
    env_file = os.path.join(env_dir, "90-lotuskey-im.conf")
    try:
        os.makedirs(env_dir, exist_ok=True)
        if framework == "fcitx5":
            content = (
                "# Configured by LotusKey\n"
                "GTK_IM_MODULE=fcitx\n"
                "QT_IM_MODULE=fcitx\n"
                "XMODIFIERS=@im=fcitx\n"
                "SDL_IM_MODULE=fcitx\n"
            )
            with open(env_file, "w", encoding="utf-8") as f:
                f.write(content)
        elif framework == "ibus":
            lines = [
                "# Configured by LotusKey",
                "GTK_IM_MODULE=ibus",
                "QT_IM_MODULE=ibus",
                "XMODIFIERS=@im=ibus",
            ]
            comp_dir = os.path.expanduser("~/.local/share/ibus/component")
            if os.path.isdir(comp_dir):
                lines.append(f"IBUS_COMPONENT_PATH={comp_dir}:/usr/share/ibus/component")
            content = "\n".join(lines) + "\n"
            with open(env_file, "w", encoding="utf-8") as f:
                f.write(content)
        elif os.path.exists(env_file):
            os.remove(env_file)
    except Exception:
        pass


def _configure_fcitx5_dbus_service_guard(effective_framework: str) -> None:
    """Prevents D-Bus auto-activation of fcitx5 from hijacking org.freedesktop.IBus when not using Fcitx5."""
    service_dir = os.path.expanduser("~/.local/share/dbus-1/services")
    service_file = os.path.join(service_dir, "org.fcitx.Fcitx5.service")
    changed = False
    try:
        if effective_framework != "fcitx5":
            os.makedirs(service_dir, exist_ok=True)
            guard_content = (
                "[D-BUS Service]\n"
                "Name=org.fcitx.Fcitx5\n"
                "Exec=/bin/false\n"
            )
            existing = ""
            if os.path.exists(service_file):
                with open(service_file, "r", encoding="utf-8") as f:
                    existing = f.read()
            if existing != guard_content:
                with open(service_file, "w", encoding="utf-8") as f:
                    f.write(guard_content)
                changed = True
        elif os.path.exists(service_file):
            with open(service_file, "r", encoding="utf-8") as f:
                existing = f.read()
            if "Exec=/bin/false" in existing:
                os.remove(service_file)
                changed = True

        if changed and shutil.which("busctl"):
            subprocess.run(
                ["busctl", "--user", "call", "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReloadConfig"],
                check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=2,
            )
    except Exception:
        pass


def _read_active_ibus_bus_info() -> Dict[str, Any]:
    """Reads the newest non-symlink IBus bus file and validates its daemon PID."""
    bus_dir = os.path.expanduser("~/.config/ibus/bus")
    if not os.path.isdir(bus_dir):
        return {"ok": False, "address": "", "pid": 0, "comm": "", "file": ""}
    env = detect_desktop_environment()
    pattern = "*-unix-wayland-*" if env["session_type"] == "wayland" else "*-unix-*"
    files = glob.glob(os.path.join(bus_dir, pattern))
    if not files and env["session_type"] == "wayland":
        files = glob.glob(os.path.join(bus_dir, "*-unix-*"))
    files = sorted(
        (f for f in files if not os.path.islink(f)),
        key=lambda p: os.path.getmtime(p),
        reverse=True,
    )
    for fpath in files:
        try:
            if os.path.getsize(fpath) <= 64:
                continue
            addr = ""
            pid = 0
            with open(fpath, "r", encoding="utf-8", errors="ignore") as f:
                for line in f:
                    if line.startswith("IBUS_ADDRESS="):
                        addr = line.split("=", 1)[1].strip()
                    elif line.startswith("IBUS_DAEMON_PID="):
                        try:
                            pid = int(line.split("=", 1)[1].strip())
                        except ValueError:
                            pid = 0
            if not addr or pid <= 0:
                continue
            try:
                os.kill(pid, 0)
            except OSError:
                continue
            comm = ""
            try:
                with open(f"/proc/{pid}/comm", "r", encoding="utf-8", errors="ignore") as cf:
                    comm = cf.read().strip()
            except OSError:
                pass
            if comm == "ibus-daemon":
                return {"ok": True, "address": addr, "pid": pid, "comm": comm, "file": fpath}
            return {"ok": False, "address": addr, "pid": pid, "comm": comm, "file": fpath}
        except OSError:
            continue
    return {"ok": False, "address": "", "pid": 0, "comm": "", "file": ""}


def _has_live_ibus_bus_file() -> bool:
    return bool(_read_active_ibus_bus_info()["ok"])


def _get_ibus_engine_binary() -> str:
    local_eng = os.path.join(BASE_DIR, "bin", "ibus-engine-lotuskey")
    prefix_eng = os.path.abspath(os.path.join(BASE_DIR, "..", "..", "lib", "lotuskey", "ibus-engine-lotuskey"))
    sys_eng = "/usr/lib/lotuskey/ibus-engine-lotuskey"
    for cand in (local_eng, prefix_eng, sys_eng):
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    return sys_eng


def _get_autostart_binary() -> str:
    candidates = [
        os.path.join(BASE_DIR, "bin", "lotuskey-autostart"),
        os.path.abspath(os.path.join(BASE_DIR, "..", "..", "bin", "lotuskey-autostart")),
        os.path.expanduser("~/.local/bin/lotuskey-autostart"),
        "/usr/local/bin/lotuskey-autostart",
        "/usr/bin/lotuskey-autostart",
    ]
    for cand in candidates:
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return cand
    return shutil.which("lotuskey-autostart") or ""


def _ensure_ibus_engine_started() -> bool:
    if not _is_process_running("ibus-engine-lot"):
        eng_bin = _get_ibus_engine_binary()
        if os.path.isfile(eng_bin) and os.access(eng_bin, os.X_OK):
            env_clean = os.environ.copy()
            env_clean.pop("IBUS_ADDRESS", None)
            subprocess.Popen(
                [eng_bin, "--ibus"],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                env=env_clean,
                start_new_session=True,
            )
            deadline = time.monotonic() + 1.0
            while time.monotonic() < deadline:
                if _is_process_running("ibus-engine-lot"):
                    break
                time.sleep(0.05)
    return _is_process_running("ibus-engine-lot")


def _sync_gnome_ibus_engine(target_engine: str) -> None:
    env = detect_desktop_environment()
    if _is_gnome_desktop(env) and shutil.which("gsettings"):
        desired_prefix = f"[('ibus', '{target_engine}')"
        curr_sources = ""
        try:
            res_gs = subprocess.run(
                ["gsettings", "get", "org.gnome.desktop.input-sources", "sources"],
                capture_output=True, text=True, timeout=2, check=False,
            )
            curr_sources = (res_gs.stdout or "").strip()
        except Exception:
            pass
        if not curr_sources.startswith(desired_prefix):
            sources_list = []
            if curr_sources:
                try:
                    parsed = ast.literal_eval(curr_sources)
                    if isinstance(parsed, (list, tuple)):
                        for entry in parsed:
                            if (isinstance(entry, (list, tuple)) and len(entry) == 2
                                    and isinstance(entry[0], str) and isinstance(entry[1], str)):
                                if entry[0] == "ibus" and entry[1] in ("lotuskey", "lotuskey-vni"):
                                    continue
                                sources_list.append((entry[0], entry[1]))
                except (ValueError, SyntaxError):
                    sources_list = []
            if not any(kind == "xkb" for kind, _ in sources_list):
                sources_list.append(("xkb", "us"))
            new_sources = [("ibus", target_engine)] + sources_list
            serialized = repr(new_sources)
            subprocess.run(
                ["gsettings", "set", "org.gnome.desktop.input-sources", "sources", serialized],
                check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
            )
            subprocess.run(
                ["gsettings", "set", "org.gnome.desktop.input-sources", "mru-sources", serialized],
                check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
            )
    if shutil.which("ibus"):
        try:
            env_clean = os.environ.copy()
            env_clean.pop("IBUS_ADDRESS", None)
            res_eng = subprocess.run(["ibus", "engine"], capture_output=True, text=True, timeout=2, check=False, env=env_clean)
            if (res_eng.stdout or "").strip() != target_engine:
                subprocess.run(["ibus", "engine", target_engine], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=3, env=env_clean)
        except Exception:
            pass
    subprocess.run(["pkill", "-USR1", "-x", "ibus-engine-lot"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def ensure_ibus_daemon_running(force_restart: bool = False) -> bool:
    """Ensures ibus-daemon is running cleanly with a populated bus socket file."""
    comp_dir = os.path.expanduser("~/.local/share/ibus/component")
    has_systemctl = shutil.which("systemctl") is not None
    if os.path.isdir(comp_dir) and has_systemctl:
        try:
            subprocess.run(
                ["systemctl", "--user", "set-environment", f"IBUS_COMPONENT_PATH={comp_dir}:/usr/share/ibus/component"],
                check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=2,
            )
        except Exception:
            pass

    if force_restart or not _is_process_running("ibus-daemon") or not _has_live_ibus_bus_file():
        subprocess.run(["pkill", "-x", "ibus-engine-lot"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        env = detect_desktop_environment()
        is_gnome = _is_gnome_desktop(env)

        use_gnome_unit = False
        if has_systemctl:
            if is_gnome:
                use_gnome_unit = True
            else:
                try:
                    res = subprocess.run(
                        ["systemctl", "--user", "is-enabled", "org.freedesktop.IBus.session.GNOME.service"],
                        capture_output=True, text=True, timeout=2, check=False,
                    )
                    use_gnome_unit = (res.returncode == 0)
                except Exception:
                    pass

        if use_gnome_unit:
            try:
                subprocess.run(
                    ["systemctl", "--user", "restart", "org.freedesktop.IBus.session.GNOME.service"],
                    check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5,
                )
            except Exception:
                pass
            deadline = time.monotonic() + 1.5
            while time.monotonic() < deadline:
                if _is_process_running("ibus-daemon"):
                    break
                time.sleep(0.1)

        if not _is_process_running("ibus-daemon"):
            ibus_bin = shutil.which("ibus-daemon")
            if ibus_bin:
                if is_gnome:
                    cmd = [ibus_bin, "-d", "-r", "--panel", "disable"]
                    if env["session_type"] == "x11":
                        cmd.append("--xim")
                else:
                    cmd = [ibus_bin, "-d", "-r", "-x"]
                subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                deadline = time.monotonic() + 1.0
                while time.monotonic() < deadline:
                    if _is_process_running("ibus-daemon"):
                        break
                    time.sleep(0.1)

        deadline = time.monotonic() + 2.0
        while time.monotonic() < deadline:
            if _has_live_ibus_bus_file():
                break
            time.sleep(0.1)

    sync_ibus_wayland_socket()
    return _is_process_running("ibus-daemon")


def check_ibus_health(target_engine: str = "lotuskey") -> Dict[str, Any]:
    """Checks IBus daemon, socket PID/comm, LotusKey engine process, and `ibus address` CLI."""
    daemon_running = _is_process_running("ibus-daemon")
    bus_info = _read_active_ibus_bus_info()
    bus_socket_ok = bool(bus_info["ok"])
    engine_process_running = _is_process_running("ibus-engine-lot")

    ibus_cli_ok = False
    ibus_cli_addr = ""
    if shutil.which("ibus"):
        try:
            env_clean = os.environ.copy()
            env_clean.pop("IBUS_ADDRESS", None)
            res = subprocess.run(
                ["ibus", "address"],
                capture_output=True, text=True, timeout=2, check=False, env=env_clean,
            )
            out = (res.stdout or "").strip()
            if res.returncode == 0 and out.startswith(("unix:", "tcp:")):
                ibus_cli_ok = True
                ibus_cli_addr = out
        except Exception:
            pass

    reasons = []
    if not daemon_running:
        reasons.append("ibus-daemon not running")
    if not bus_socket_ok:
        if bus_info.get("comm") and bus_info["comm"] != "ibus-daemon":
            reasons.append(f"bus hijacked by {bus_info['comm']}")
        else:
            reasons.append("stale/empty IBus bus socket")
    if not engine_process_running:
        reasons.append("ibus-engine-lotuskey not running")
    if not ibus_cli_ok:
        reasons.append("ibus address unavailable")

    healthy = daemon_running and bus_socket_ok and engine_process_running and ibus_cli_ok
    return {
        "healthy": healthy,
        "daemon_running": daemon_running,
        "bus_socket_ok": bus_socket_ok,
        "engine_process_running": engine_process_running,
        "ibus_cli_ok": ibus_cli_ok,
        "address": ibus_cli_addr or bus_info.get("address", ""),
        "target_engine": target_engine,
        "reason": "; ".join(reasons) if reasons else "OK",
    }


def install_systemd_resilience_units(effective_framework: str = "ibus") -> None:
    """Installs systemd user drop-in for IBus auto-restart and the lotuskey-watchdog user service."""
    if not shutil.which("systemctl"):
        return
    try:
        systemd_user_dir = os.path.expanduser("~/.config/systemd/user")
        dropin_dir = os.path.join(systemd_user_dir, "org.freedesktop.IBus.session.GNOME.service.d")
        dropin_file = os.path.join(dropin_dir, "lotuskey-resilience.conf")
        watchdog_file = os.path.join(systemd_user_dir, "lotuskey-watchdog.service")

        changed = False
        if effective_framework == "ibus":
            os.makedirs(dropin_dir, exist_ok=True)
            dropin_content = (
                "[Unit]\n"
                "StartLimitIntervalSec=0\n\n"
                "[Service]\n"
                "Restart=always\n"
                "RestartSec=2\n"
            )
            existing = ""
            if os.path.exists(dropin_file):
                with open(dropin_file, "r", encoding="utf-8") as f:
                    existing = f.read()
            if existing != dropin_content:
                with open(dropin_file, "w", encoding="utf-8") as f:
                    f.write(dropin_content)
                changed = True
        elif os.path.exists(dropin_file):
            os.remove(dropin_file)
            changed = True

        autostart_bin = _get_autostart_binary()
        if autostart_bin:
            os.makedirs(systemd_user_dir, exist_ok=True)
            watchdog_content = (
                "[Unit]\n"
                "Description=LotusKey Input Method Watchdog & Self-Heal Service\n"
                "After=graphical-session.target\n"
                "PartOf=graphical-session.target\n\n"
                "[Service]\n"
                "Type=simple\n"
                f"ExecStart={autostart_bin} --watchdog\n"
                "Restart=always\n"
                "RestartSec=3\n\n"
                "[Install]\n"
                "WantedBy=graphical-session.target\n"
            )
            existing_wd = ""
            if os.path.exists(watchdog_file):
                with open(watchdog_file, "r", encoding="utf-8") as f:
                    existing_wd = f.read()
            if existing_wd != watchdog_content:
                with open(watchdog_file, "w", encoding="utf-8") as f:
                    f.write(watchdog_content)
                changed = True

            if changed:
                subprocess.run(
                    ["systemctl", "--user", "daemon-reload"],
                    check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5,
                )

            res_en = subprocess.run(
                ["systemctl", "--user", "is-enabled", "lotuskey-watchdog.service"],
                capture_output=True, text=True, check=False, timeout=2,
            )
            res_act = subprocess.run(
                ["systemctl", "--user", "is-active", "lotuskey-watchdog.service"],
                capture_output=True, text=True, check=False, timeout=2,
            )
            if os.environ.get("LOTUSKEY_WATCHDOG_ACTIVE") != "1":
                if res_en.returncode != 0 or res_act.returncode != 0:
                    subprocess.run(
                        ["systemctl", "--user", "enable", "--now", "lotuskey-watchdog.service"],
                        check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5,
                    )
                elif changed:
                    subprocess.run(
                        ["systemctl", "--user", "restart", "lotuskey-watchdog.service"],
                        check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5,
                    )
        elif changed:
            subprocess.run(
                ["systemctl", "--user", "daemon-reload"],
                check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=5,
            )
    except Exception:
        pass


def switch_system_im_framework(framework: str) -> None:
    """
    Configures the active Input Method framework across different Linux distros:
    - Debian/Ubuntu/Mint: im-config
    - Fedora/RHEL/CentOS/Nobara: imsettings-switch
    - KDE Plasma Wayland (Arch/Fedora/openSUSE): kwriteconfig6 / kwriteconfig5 (~/.config/kwinrc)
    - Universal Wayland/Systemd: ~/.config/environment.d/90-lotuskey-im.conf
    """
    write_im_environment_profile(framework)
    if framework not in ("ibus", "fcitx5"):
        return

    # 1. Debian / Ubuntu / Mint (im-config)
    if shutil.which("im-config"):
        subprocess.run(
            ["im-config", "-n", framework],
            check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )

    # 2. Fedora / RHEL / Nobara (imsettings-switch)
    if shutil.which("imsettings-switch"):
        subprocess.run(
            ["imsettings-switch", "-n", "-q", framework],
            check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )

    # 3. KDE Plasma Wayland virtual keyboard configuration (Arch, Fedora KDE, openSUSE, Kubuntu)
    env = detect_desktop_environment()
    if any(k in env["desktop"].lower() for k in ("kde", "plasma")):
        kwrite = shutil.which("kwriteconfig6") or shutil.which("kwriteconfig5")
        if kwrite:
            desktop_entry = ""
            if framework == "fcitx5" and os.path.exists("/usr/share/applications/org.fcitx.Fcitx5.desktop"):
                desktop_entry = "/usr/share/applications/org.fcitx.Fcitx5.desktop"
            elif framework == "ibus" and os.path.exists("/usr/share/applications/org.freedesktop.IBus.Panel.Wayland.Gtk3.desktop"):
                desktop_entry = "/usr/share/applications/org.freedesktop.IBus.Panel.Wayland.Gtk3.desktop"
            if desktop_entry:
                subprocess.run(
                    [kwrite, "--file", "kwinrc", "--group", "Wayland", "--key", "InputMethod[$e]", desktop_entry],
                    check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
                )


def apply_framework_config(cfg: Dict[str, Any], macros: List[Dict[str, str]] = None, switch_daemon: bool = False) -> str:
    """
    Synchronizes LotusKey configuration across all Linux IM backends and activates the selected framework.
    Returns the effective framework name ('ibus', 'fcitx5', or 'uinput').
    """
    preferred = cfg.get("im_framework", "auto")
    effective = resolve_effective_framework(preferred)

    # Always keep Fcitx5 config files in sync if Fcitx5 is installed
    frameworks = detect_installed_frameworks()
    if frameworks["fcitx5"]["installed"]:
        sync_fcitx5_config(cfg, macros)

    if preferred != "auto":
        switch_system_im_framework(effective)
    else:
        write_im_environment_profile(effective)

    _configure_fcitx5_dbus_service_guard(effective)

    if effective == "ibus":
        # Stop uinput daemon or fcitx5 ibusfrontend if running so org.freedesktop.IBus isn't hijacked
        if frameworks["uinput"]["running"]:
            subprocess.run(["pkill", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        fcitx5_was_running = bool(frameworks["fcitx5"]["running"])
        if fcitx5_was_running:
            subprocess.run(["pkill", "-x", "fcitx5"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            deadline = time.monotonic() + 1.5
            while time.monotonic() < deadline and _is_process_running("fcitx5"):
                time.sleep(0.05)

        ensure_ibus_daemon_running(force_restart=fcitx5_was_running)
        _ensure_ibus_engine_started()

        target_engine = "lotuskey-vni" if cfg.get("input_method") == 1 else "lotuskey"
        _sync_gnome_ibus_engine(target_engine)

    elif effective == "fcitx5":
        if frameworks["uinput"]["running"]:
            subprocess.run(["pkill", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if switch_daemon and not frameworks["fcitx5"]["running"] and shutil.which("fcitx5"):
            subprocess.Popen(["fcitx5", "-r", "-d"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    elif effective == "uinput":
        uinput_bin = get_uinput_binary()
        if _is_process_running("lotuskey-uinput"):
            subprocess.run(["pkill", "-USR1", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        elif switch_daemon and os.path.isfile(uinput_bin) and os.access(uinput_bin, os.X_OK):
            subprocess.Popen([uinput_bin, "--daemon"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    install_systemd_resilience_units(effective)
    return effective


def _activate_uinput_fallback(frameworks: Dict[str, Dict[str, Any]], reason: str) -> Dict[str, Any]:
    uinput_info = frameworks.get("uinput", {})
    if not (uinput_info.get("installed") and uinput_info.get("writable")):
        return {}
    uinput_bin = uinput_info.get("binary") or get_uinput_binary()
    if _is_process_running("lotuskey-uinput"):
        subprocess.run(["pkill", "-USR1", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    elif os.path.isfile(uinput_bin) and os.access(uinput_bin, os.X_OK):
        subprocess.Popen([uinput_bin, "--daemon"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        deadline = time.monotonic() + 1.0
        while time.monotonic() < deadline:
            if _is_process_running("lotuskey-uinput"):
                break
            time.sleep(0.05)
    if _is_process_running("lotuskey-uinput"):
        return {
            "status": "fallback",
            "backend": "uinput",
            "healed": True,
            "fallback": True,
            "detail": f"{reason}; activated uinput fallback",
        }
    return {}


def _activate_fcitx5_fallback(
    cfg: Dict[str, Any],
    macros: List[Dict[str, str]],
    frameworks: Dict[str, Dict[str, Any]],
    reason: str,
) -> Dict[str, Any]:
    fcitx5_info = frameworks.get("fcitx5", {})
    if not (fcitx5_info.get("installed") and fcitx5_info.get("has_lotus_addon")):
        return {}
    _configure_fcitx5_dbus_service_guard("fcitx5")
    sync_fcitx5_config(cfg, macros)
    if not _is_process_running("fcitx5") and shutil.which("fcitx5"):
        subprocess.Popen(["fcitx5", "-r", "-d"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        deadline = time.monotonic() + 1.5
        while time.monotonic() < deadline:
            if _is_process_running("fcitx5"):
                break
            time.sleep(0.05)
    if _is_process_running("fcitx5"):
        return {
            "status": "fallback",
            "backend": "fcitx5",
            "healed": True,
            "fallback": True,
            "detail": f"{reason}; activated fcitx5 fallback",
        }
    return {}


def _activate_ibus_fallback(
    cfg: Dict[str, Any],
    frameworks: Dict[str, Dict[str, Any]],
    reason: str,
) -> Dict[str, Any]:
    if not frameworks.get("ibus", {}).get("installed"):
        return {}
    target_engine = "lotuskey-vni" if cfg.get("input_method") == 1 else "lotuskey"
    _configure_fcitx5_dbus_service_guard("ibus")
    ensure_ibus_daemon_running(force_restart=False)
    _ensure_ibus_engine_started()
    _sync_gnome_ibus_engine(target_engine)
    h = check_ibus_health(target_engine)
    if h["healthy"] or (h["daemon_running"] and h["bus_socket_ok"] and h["engine_process_running"]):
        return {
            "status": "fallback",
            "backend": "ibus",
            "healed": True,
            "fallback": True,
            "detail": f"{reason}; activated ibus fallback",
        }
    return {}


def check_and_heal_lotuskey(
    cfg: Dict[str, Any] = None,
    macros: List[Dict[str, str]] = None,
    allow_fallback: bool = True,
) -> Dict[str, Any]:
    """Checks the active LotusKey backend, auto-restarts if unhealthy, and falls back if needed."""
    if cfg is None or macros is None:
        from config.config_manager import load_config, load_macros
        if cfg is None:
            cfg = load_config()
        if macros is None:
            macros = load_macros()

    uid = os.getuid() if hasattr(os, "getuid") else 0
    rt_dir = os.environ.get("XDG_RUNTIME_DIR", "")
    lock_dir = rt_dir if (rt_dir and os.path.isdir(rt_dir) and os.access(rt_dir, os.W_OK)) else tempfile.gettempdir()
    lock_path = os.path.join(lock_dir, f"lotuskey-heal-{uid}.lock")
    lock_fd = None
    if fcntl is not None:
        try:
            lock_fd = os.open(lock_path, os.O_CREAT | os.O_RDWR, 0o600)
            fcntl.flock(lock_fd, fcntl.LOCK_EX)
        except OSError:
            pass

    try:
        preferred = cfg.get("im_framework", "auto")
        effective = resolve_effective_framework(preferred)

        if effective == "ibus":
            target_engine = "lotuskey-vni" if cfg.get("input_method") == 1 else "lotuskey"
            health = check_ibus_health(target_engine)
            if health["healthy"]:
                if _is_process_running("lotuskey-uinput"):
                    subprocess.run(["pkill", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                return {
                    "status": "healthy",
                    "backend": "ibus",
                    "healed": False,
                    "fallback": False,
                    "detail": "OK",
                }

            # Stage 1: Auto-Restart / Self-Heal IBus
            _configure_fcitx5_dbus_service_guard("ibus")
            if _is_process_running("fcitx5"):
                subprocess.run(["pkill", "-x", "fcitx5"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                deadline = time.monotonic() + 1.5
                while time.monotonic() < deadline and _is_process_running("fcitx5"):
                    time.sleep(0.05)

            ensure_ibus_daemon_running(
                force_restart=(not health["daemon_running"] or not health["bus_socket_ok"])
            )
            _ensure_ibus_engine_started()
            _sync_gnome_ibus_engine(target_engine)

            health2 = check_ibus_health(target_engine)
            if health2["healthy"] or (
                health2["daemon_running"] and health2["bus_socket_ok"] and health2["engine_process_running"]
            ):
                if _is_process_running("lotuskey-uinput"):
                    subprocess.run(["pkill", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                return {
                    "status": "healed",
                    "backend": "ibus",
                    "healed": True,
                    "fallback": False,
                    "detail": f"Recovered IBus ({health['reason']})",
                }

            # Stage 2: Automatic Fallback
            if allow_fallback:
                frameworks = detect_installed_frameworks()
                fb = _activate_uinput_fallback(frameworks, f"IBus failed ({health['reason']})")
                if fb:
                    return fb
                fb = _activate_fcitx5_fallback(cfg, macros, frameworks, f"IBus failed ({health['reason']})")
                if fb:
                    return fb

            return {
                "status": "failed",
                "backend": "ibus",
                "healed": False,
                "fallback": False,
                "detail": f"IBus recovery failed ({health2['reason']})",
            }

        if effective == "fcitx5":
            if _is_process_running("fcitx5"):
                if _is_process_running("lotuskey-uinput"):
                    subprocess.run(["pkill", "-x", "lotuskey-uinput"], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                return {"status": "healthy", "backend": "fcitx5", "healed": False, "fallback": False, "detail": "OK"}
            _configure_fcitx5_dbus_service_guard("fcitx5")
            sync_fcitx5_config(cfg, macros)
            if shutil.which("fcitx5"):
                subprocess.Popen(["fcitx5", "-r", "-d"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                deadline = time.monotonic() + 1.5
                while time.monotonic() < deadline and not _is_process_running("fcitx5"):
                    time.sleep(0.05)
            if _is_process_running("fcitx5"):
                return {"status": "healed", "backend": "fcitx5", "healed": True, "fallback": False, "detail": "Restarted Fcitx5"}
            if allow_fallback:
                frameworks = detect_installed_frameworks()
                fb = _activate_uinput_fallback(frameworks, "Fcitx5 failed")
                if fb:
                    return fb
                fb = _activate_ibus_fallback(cfg, frameworks, "Fcitx5 failed")
                if fb:
                    return fb
            return {"status": "failed", "backend": "fcitx5", "healed": False, "fallback": False, "detail": "Fcitx5 failed to start"}

        if effective == "uinput":
            if _is_process_running("lotuskey-uinput"):
                return {"status": "healthy", "backend": "uinput", "healed": False, "fallback": False, "detail": "OK"}
            uinput_bin = get_uinput_binary()
            if os.path.isfile(uinput_bin) and os.access(uinput_bin, os.X_OK):
                subprocess.Popen([uinput_bin, "--daemon"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                deadline = time.monotonic() + 1.0
                while time.monotonic() < deadline and not _is_process_running("lotuskey-uinput"):
                    time.sleep(0.05)
            if _is_process_running("lotuskey-uinput"):
                return {"status": "healed", "backend": "uinput", "healed": True, "fallback": False, "detail": "Restarted UInput daemon"}
            if allow_fallback:
                frameworks = detect_installed_frameworks()
                fb = _activate_ibus_fallback(cfg, frameworks, "UInput failed")
                if fb:
                    return fb
                fb = _activate_fcitx5_fallback(cfg, macros, frameworks, "UInput failed")
                if fb:
                    return fb
            return {"status": "failed", "backend": "uinput", "healed": False, "fallback": False, "detail": "UInput failed to start"}
    finally:
        if lock_fd is not None:
            try:
                if fcntl is not None:
                    fcntl.flock(lock_fd, fcntl.LOCK_UN)
                os.close(lock_fd)
            except OSError:
                pass
