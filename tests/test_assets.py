import io
from pathlib import Path
import sys
import unittest

PORT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "tools"))
from h2o import Archive, block
from media import profile, script_exports, tga_info, wave_info


class AssetTests(unittest.TestCase):
    def test_archives(self):
        for folder in ("Models", "Textures", "Terrain", "Levels", "Effects", "Interface", "Sound"):
            archives = list((PORT.parent / folder).rglob("*.H2O"))
            self.assertTrue(archives, folder)
            for path in archives:
                with self.subTest(path=path):
                    archive = Archive(path)
                    entry = next(e for e in archive.entries if e.size)
                    self.assertEqual(len(archive.read(entry)), entry.size)
                    self.assertTrue(entry.path)

    def test_textures_and_effects(self):
        for folder in ("Textures", "Effects", "Interface"):
            archive = Archive(PORT.parent / folder / (folder + ".H2O"))
            texture = next(e for e in archive.entries if e.path.lower().endswith(".tga"))
            info = tga_info(archive.read(texture))
            self.assertEqual(info["pixel_depth"], 32)
            self.assertGreater(info["width"] * info["height"], 0)

    def test_audio(self):
        for path in (PORT.parent / "Sound").rglob("*.H2O"):
            archive = Archive(path)
            wave = next(e for e in archive.entries if e.path.lower().endswith(".wav"))
            with self.subTest(path=path):
                self.assertGreater(wave_info(archive.read(wave))["payload_bytes"], 0)

    def test_script_entry_points(self):
        paths = list((PORT.parent / "Scripts").glob("*.dll"))
        self.assertTrue(paths)
        for path in paths:
            exports = script_exports(path.read_bytes())
            self.assertIn("Event", exports, path)

    def test_ai_profiles(self):
        paths = list((PORT.parent / "AIProfiles").glob("*.ini"))
        self.assertTrue(paths)
        for path in paths:
            settings = profile(path.read_bytes())
            self.assertTrue(settings["name"])
            self.assertIn("Battle_Gear_Usage", settings["parameters"])

    def test_empty_debug_member(self):
        archive = Archive(PORT.parent / "Interface/Interface.H2O")
        entry = next(e for e in archive.entries if e.path.endswith("POSEDEBUG.TXT"))
        self.assertEqual(archive.read(entry), b"")

    def test_checksums(self):
        with self.assertRaisesRegex(ValueError, "checksum"):
            block(io.BytesIO(bytes.fromhex("010000000100000000000000ff")))
