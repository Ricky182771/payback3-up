#!/usr/bin/env python3
"""Ejercita la creación, reparación y retiro de accesos bajo XDG aislado."""
import json
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

MOTOR = Path(sys.argv.pop(1)).resolve()


class Accesos(unittest.TestCase):
    def setUp(self):
        temporal = tempfile.TemporaryDirectory()
        self.addCleanup(temporal.cleanup)
        self.home = Path(temporal.name)
        self.xdg = self.home / "archivos xdg"
        config = self.home / "config"
        config.mkdir()
        (config / "user-dirs.dirs").write_text('XDG_DESKTOP_DIR="$HOME/Mi Escritorio"\n', encoding="utf-8")
        self.env = dict(os.environ, HOME=str(self.home), PB3_PREFIX=str(MOTOR.parents[1]),
                        XDG_DATA_HOME=str(self.xdg), XDG_CONFIG_HOME=str(config),
                        XDG_CACHE_HOME=str(self.home / "cache"), XDG_STATE_HOME=str(self.home / "estado"))
        self.menu = self.xdg / "applications/payback3-up.desktop"
        self.escritorio = self.home / "Mi Escritorio/payback3-up.desktop"
        self.icono = self.xdg / "icons/hicolor/scalable/apps/payback3-up.svg"
        self.ejecutable = self.home / "Port 50% nuevo" / "payback3-up"
        self.ejecutable.parent.mkdir()
        shutil.copy2(MOTOR, self.ejecutable)

    def motor(self, accion, destino=None):
        entrada = json.dumps({"v": 1, "destino": destino}).encode() + b"\n" if destino else b""
        p = subprocess.run([self.ejecutable, "--lanzador-interno", "accesos-" + accion], input=entrada,
                           capture_output=True, env=self.env, timeout=8)
        mensajes = [json.loads(line) for line in p.stdout.splitlines()]
        self.assertEqual(mensajes[-1]["tipo"], "fin", p.stderr)
        self.assertEqual(mensajes[-1]["codigo"], p.returncode, p.stderr)
        return mensajes[0]

    def test_crear_reparar_quitar(self):
        self.assertEqual(self.motor("estado")["menu"], "ausente")
        self.assertEqual(self.motor("crear", "menu")["menu"], "listo")
        self.assertEqual(self.motor("crear", "escritorio")["escritorio"], "listo")
        self.assertEqual(stat.S_IMODE(self.menu.stat().st_mode), 0o644)
        self.assertEqual(stat.S_IMODE(self.escritorio.stat().st_mode), 0o755)
        svg = ET.parse(self.icono).getroot()
        self.assertTrue(svg.tag.endswith("}svg"))
        desktop = self.menu.read_text()
        self.assertIn("Icon=payback3-up\n", desktop)
        self.assertIn(f'Exec="{str(self.ejecutable).replace("%", "%%")}" --lanzador %f', desktop)
        if validar := shutil.which("desktop-file-validate"):
            subprocess.run([validar, self.menu, self.escritorio], check=True)
        self.menu.write_text(desktop.replace("--lanzador", "--anterior"))
        self.escritorio.chmod(0o644)
        self.icono.unlink()
        estado = self.motor("estado")
        self.assertEqual((estado["menu"], estado["escritorio"]), ("reparar", "reparar"))
        self.assertEqual(self.motor("crear", "menu")["menu"], "listo")
        self.assertEqual(self.motor("crear", "escritorio")["escritorio"], "listo")
        self.assertEqual(self.menu.read_text(), desktop)
        self.assertEqual(self.motor("quitar", "menu")["menu"], "ausente")
        self.assertTrue(self.icono.is_file())
        self.assertEqual(self.motor("quitar", "escritorio")["escritorio"], "ausente")
        self.assertFalse(self.icono.exists())

    def test_archivo_ajeno_y_enlace(self):
        self.menu.parent.mkdir(parents=True)
        ajeno = self.menu.with_name("otro.desktop")
        ajeno.write_text("ajeno")
        self.menu.symlink_to(ajeno)
        self.assertEqual(self.motor("estado")["menu"], "ajeno")
        for accion in ("crear", "quitar"):
            self.assertEqual(self.motor(accion, "menu")["id"], "ajeno")
        self.assertEqual(ajeno.read_text(), "ajeno")
        self.assertTrue(self.menu.is_symlink())
        self.assertFalse(self.icono.exists())


if __name__ == "__main__":
    unittest.main()
