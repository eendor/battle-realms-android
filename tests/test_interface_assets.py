import sys
import unittest
from pathlib import Path


PORT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "tools"))
from h2o import Archive
from interface_assets import read_cursor, read_font, read_keys, read_localization, read_uva


class InstalledInterface(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = PORT.parent
        cls.ui = Archive(root / "Interface/Interface.H2O")
        cls.effects = Archive(root / "Effects/Effects.H2O")
        cls.text = Archive(root / "Interface/Interface_Text.H2O")

    @staticmethod
    def members(archive, suffix):
        for member in archive.entries:
            if member.path.lower().endswith(suffix):
                yield member.path, archive.read(member)

    def test_real_atlas_rectangles(self):
        atlases = [read_uva(data) for archive in (self.ui, self.effects)
                   for _, data in self.members(archive, ".uva")]
        self.assertEqual(len(atlases), 1145)
        self.assertEqual({atlas["version"] for atlas in atlases}, {1, 2, 3})
        cursor = next(a for a in atlases if a["texture"] == "Cursor_D_Attack_Ground.tga")
        self.assertEqual(cursor["uv"], (0., 0., 1., 1.))

    def test_localization_and_font(self):
        tables = [read_localization(self.text.read(e)) for e in self.text.entries
                  if Path(e.path).suffix.lower().startswith(".lt")]
        self.assertEqual(sum(map(len, tables)), 52166)
        self.assertTrue(any(table.get(0) == "Peasant Hut" for table in tables))
        _, data = next(self.members(self.text, ".lfr"))
        sizes = read_font(data)["sizes"]
        page_files = {Path(e.path).name.lower() for e in self.text.entries}
        self.assertEqual(len(sizes), 13)
        for size in sizes.values():
            self.assertIn(ord("A"), size["glyphs"])
            self.assertTrue(all(page.lower() in page_files for page in size["pages"]))

    def test_cursors_and_keys(self):
        cursors = [read_cursor(data) for _, data in self.members(self.ui, ".lcr")]
        self.assertEqual(len(cursors), 157)
        self.assertIn("Cursor_D_Attack_Ground.UVA", {c["atlas"] for c in cursors})
        _, data = next(self.members(self.ui, ".key"))
        self.assertEqual(len(read_keys(data)), 158)

    def test_truncated_resources(self):
        for archive, suffix, parser in ((self.ui, ".uva", read_uva), (self.ui, ".lcr", read_cursor),
                                        (self.text, ".lte", read_localization), (self.text, ".lfr", read_font)):
            _, data = next(self.members(archive, suffix))
            with self.subTest(suffix=suffix), self.assertRaises(ValueError):
                parser(data[:-1])
