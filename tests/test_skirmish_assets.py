import sys
from pathlib import Path
import unittest

PORT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "tools"))
from h2o import Archive
from landscape import CELL, parse_brushes, parse_level, parse_tileset
from models import parse_mesh, parse_skeleton, parse_weights


class InstalledSkirmish(unittest.TestCase):
    def test_multiplayer_maps(self):
        levels = Archive(PORT.parent / "Levels/Levels_Multi.H2O")
        self.assertEqual(len(levels.entries), 97)
        for entry in levels.entries:
            with self.subTest(member=entry.path):
                map_data = levels.read(entry)
                level = parse_level(map_data)
                self.assertGreater(level.width, 1)
                self.assertEqual(level.width * level.height * CELL.size, len(level.cells))
                self.assertGreater(len(level.textures), 0)
                self.assertLess(level.remaining_offset, len(map_data))
                starts = level.team_starts(map_data)
                self.assertEqual(level.players, len(starts))
                for x, y, z, _, _ in starts:
                    u, v = x/2, y/2
                    i, j = min(int(u), level.width-2), min(int(v), level.height-2)
                    u, v = u-i, v-j
                    a, b, c, d = [level.cell(i+k%2, j+k//2)[0] for k in range(4)]
                    floor = a+u*(b-a)+v*(c-a) if u+v <= 1 else d+(1-u)*(c-d)+(1-v)*(b-d)
                    self.assertAlmostEqual(z-floor, .5, places=4)

    def test_multiplayer_tile_references(self):
        levels = Archive(PORT.parent / "Levels/Levels_Multi.H2O")
        member = next(e for e in levels.entries if e.path == "[ZE] Crescent Island.bre")
        level = parse_level(levels.read(member))
        terrain = PORT.parent / "Terrain"
        materials = parse_tileset((terrain / (level.tileset + ".tts")).read_bytes())
        textures = Archive(terrain / (level.tileset + "_Medium.H2O"))
        paths = {e.path.lower() for e in textures.entries}
        indices = {cell[4] for cell in CELL.iter_unpack(level.cells) if cell[4] >= 0}
        resolved = [level.textures[i].replace(chr(92), "/").lower() in paths for i in indices]
        self.assertTrue(all(resolved), "a referenced multiplayer terrain tile is absent")
        self.assertTrue(level.planes)
        self.assertTrue(materials["materials"])
        for path in (PORT.parent / "Levels").glob("*.wbr"):
            self.assertGreater(len(parse_brushes(path.read_bytes())), 0)

    def test_dragon_mesh_skin_and_clips(self):
        models = Archive(PORT.parent / "Models/Models.H2O")
        entries = {e.path.lower(): e for e in models.entries}
        for actor in ("d_peasant", "d_archer", "d_spearman"):
            with self.subTest(actor=actor):
                mesh = parse_mesh(models.read(entries[f"mesh/dragon_units/{actor}/{actor}.lms"]))
                skin = parse_weights(models.read(entries[f"weight/dragon_units/{actor}.lwt"]))
                skeleton = parse_skeleton(models.read(entries[f"skeleton/dragon_units/{actor}.lsk"]))
                self.assertTrue(mesh.triangles)
                self.assertEqual(len(mesh.positions), len(skin.spans))
                self.assertEqual(len(skin.offsets), len(skeleton.bones))
                for state in ("idle", "walk"):
                    clip = next(c for c in skeleton.clips if c.name.lower() == f"{actor}_{state}_00")
                    self.assertGreater(clip.duration, 0)
                    self.assertTrue(any(len(t.times) > 1 for t in clip.tracks))
                for start, count in skin.spans:
                    self.assertAlmostEqual(sum(w for _, w in skin.influences[start:start+count]), 1, places=3)
        for building in ("d_peasanthut", "d_dojo"):
            mesh = parse_mesh(models.read(entries[f"mesh/dragon_buildings/{building}_building.lms"]))
            self.assertTrue(mesh.positions and mesh.triangles)
            self.assertIn(f"texture/{building}.tga", entries)
