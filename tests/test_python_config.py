#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Regression tests for LotusKey Python configuration & theme helpers."""

import os
import tempfile
import unittest

import config.config_manager as cm
from config import i18n, theme_manager


class TestConfigManager(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self._orig = {
            "CONFIG_DIR": cm.CONFIG_DIR,
            "CONFIG_FILE": cm.CONFIG_FILE,
            "CONFIG_ENV_FILE": cm.CONFIG_ENV_FILE,
            "MACROS_JSON_FILE": cm.MACROS_JSON_FILE,
            "MACROS_CONF_FILE": cm.MACROS_CONF_FILE,
            "AUTOSTART_DIR": cm.AUTOSTART_DIR,
            "AUTOSTART_FILE": cm.AUTOSTART_FILE,
        }
        cm.CONFIG_DIR = os.path.join(self._tmp.name, "LotusKey")
        cm.CONFIG_FILE = os.path.join(cm.CONFIG_DIR, "config.json")
        cm.CONFIG_ENV_FILE = os.path.join(cm.CONFIG_DIR, "config.env")
        cm.MACROS_JSON_FILE = os.path.join(cm.CONFIG_DIR, "macros.json")
        cm.MACROS_CONF_FILE = os.path.join(cm.CONFIG_DIR, "macros.conf")
        cm.AUTOSTART_DIR = os.path.join(self._tmp.name, "autostart")
        cm.AUTOSTART_FILE = os.path.join(cm.AUTOSTART_DIR, "lotuskey.desktop")

    def tearDown(self):
        for attr, val in self._orig.items():
            setattr(cm, attr, val)
        self._tmp.cleanup()

    def test_load_config_merges_equal_mtime_env(self):
        cfg = cm.DEFAULT_CONFIG.copy()
        cfg["theme"] = "light"
        self.assertTrue(cm.save_config(cfg))

        # Rewrite config.env with different value and force identical mtime to config.json
        with open(cm.CONFIG_ENV_FILE, "w", encoding="utf-8") as f:
            f.write('THEME="dark"\nACCENT_CUSTOM_HEX="#123456"\n')
        ts = os.path.getmtime(cm.CONFIG_FILE)
        os.utime(cm.CONFIG_ENV_FILE, (ts, ts))

        loaded = cm.load_config()
        self.assertEqual(loaded["theme"], "dark")
        self.assertEqual(loaded["accent_custom_hex"], "#123456")

    def test_atomic_saves_leave_no_temp_files(self):
        cfg = cm.DEFAULT_CONFIG.copy()
        cfg["theme"] = "invalid_value"
        cfg["accent_custom_hex"] = "not-a-hex"
        cfg["quick_telex"] = "true"
        self.assertTrue(cm.save_config(cfg))
        self.assertTrue(cm.save_macros([{"key": "tphcm", "value": "TP. Hồ Chí Minh"}]))

        loaded = cm.load_config()
        self.assertEqual(loaded["theme"], "auto")
        self.assertEqual(loaded["accent_custom_hex"], "#D81B60")
        self.assertTrue(loaded["quick_telex"])

        leftovers = [
            name for name in os.listdir(cm.CONFIG_DIR)
            if ".tmp." in name
        ]
        self.assertEqual(leftovers, [])

    def test_quote_desktop_exec_arg(self):
        self.assertEqual(cm._quote_desktop_exec_arg("/usr/bin/lotuskey-setup"), "/usr/bin/lotuskey-setup")
        quoted = cm._quote_desktop_exec_arg('/opt/Lotus Key/bin/setup$1 "v2"')
        self.assertTrue(quoted.startswith('"') and quoted.endswith('"'))
        self.assertIn(r"\$1", quoted)
        self.assertIn(r'\"v2\"', quoted)


class TestThemeAndI18n(unittest.TestCase):
    def test_parse_hex_and_wcag_edges(self):
        self.assertEqual(theme_manager.parse_hex(" #0f8 "), "#00FF88")
        self.assertEqual(theme_manager.parse_hex("0x1a2b3c"), "#1A2B3C")
        self.assertEqual(theme_manager.parse_hex(None, "#ABCDEF"), "#ABCDEF")
        self.assertEqual(theme_manager.parse_hex("zzzzzz", "#D81B60"), "#D81B60")
        self.assertGreaterEqual(
            theme_manager.contrast_ratio("#000000", "#FFFFFF"),
            20.9,
        )

    def test_i18n_vi_en_parity(self):
        vi_keys = set(i18n.STRINGS["vi"].keys())
        en_keys = set(i18n.STRINGS["en"].keys())
        self.assertEqual(vi_keys, en_keys)


if __name__ == "__main__":
    unittest.main()
