import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path


PORT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "tools"))
import workbook
import parity_audit


class InstalledWorkbook(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = PORT.parent / "Battle Realms.xlsx"
        cls.data = workbook.convert(cls.source)
        cls.sheets = cls.data["sheets"]

    def test_source_tables(self):
        for name in ("Data_Clans", "Data_Units", "Data_Buildings", "Data_BattleGear"):
            rows = self.sheets[name]
            self.assertTrue(rows, name)
            self.assertEqual(len(rows), len({r["Type"] for r in rows}))
        self.assertEqual(len(self.sheets), 201)
        archer = next(u for u in self.sheets["Data_Units"] if u["Name"] == "Dragon Archer")
        self.assertEqual((archer["Type"], archer["MaxHealth"], archer["FatigueRecovery"]), (0, 210, 2.5))
        entries, counts = parity_audit.inventory(self.sheets)
        self.assertEqual(len(entries), len(set(entries)))
        self.assertEqual(counts["Data_BattleGear"], len(self.sheets["Data_BattleGear"]))
        self.assertEqual(counts["Data_UnitAndInnateAbilities"], len(self.sheets["Data_UnitAndInnateAbilities"]))
        self.assertEqual(counts["Training paths (input -> output)"], 58)
        self.assertEqual(counts["ZenMaster"], 21)
        self.assertEqual(len(entries), sum(len(self.sheets[s]) for s in parity_audit.TABLES)
                         + len(self.data["training_paths"]) + len(self.data["building_production"])
                         + len(self.data["zen_masters"]))

    def test_training_transition_and_summons(self):
        names = {r["Type"]: r["Name"] for r in self.sheets["Data_Units"]}
        buildings = {r["Type"]: r["Name"] for r in self.sheets["Data_Buildings"]}
        routes = {(buildings[r["building"]], names[r["unit_in"]], names[r["unit_out"]])
                  for r in self.data["training_paths"]}
        self.assertIn(("Dragon Dojo", "Dragon Peasant", "Dragon Spearman"), routes)
        self.assertIn(("Dragon Target Range", "Dragon Spearman", "Dragon Dragon Warrior"), routes)
        summons = {(buildings[r["keep"]], names[r["unit"]]) for r in self.data["zen_masters"]}
        self.assertIn(("Dragon Keep", "Hero Arah"), summons)
        self.assertEqual(len(summons), 21)
        self.assertTrue(any(r["building"] == 6 and r["unit_out"] == 5
                            for r in self.data["building_production"]))

    def test_tech_cost_resolution(self):
        tech_sources = {name: {r["Type"]: r for r in self.sheets[name]}
                        for name in ("Data_Techniques", "Data_Upgrades")}
        self.assertEqual(len(self.data["tech_costs"]), sum(map(len, tech_sources.values())))
        for tech in self.data["tech_costs"]:
            row = tech_sources[tech["sheet"]][tech["type"]]
            self.assertEqual((row["Cost"], row["YangNeeded"]), (tech["cost"], tech["yang_needed"]))

    def test_repeatable_output(self):
        with tempfile.TemporaryDirectory(dir=PORT) as directory:
            path = Path(directory) / "balance.json"
            workbook.write_json(self.data, path)
            initial = hashlib.sha256(path.read_bytes()).digest()
            workbook.write_json(workbook.convert(self.source), path)
            self.assertEqual(initial, hashlib.sha256(path.read_bytes()).digest())
            self.assertEqual(self.data, json.loads(path.read_bytes()))
            checklist = Path(directory) / "proof.md"
            checklist.write_text("- [ ] Manual item\n", encoding="utf-8")
            entries, _ = parity_audit.inventory(self.sheets)
            parity_audit.sync(checklist, entries)
            initial = checklist.read_bytes()
            parity_audit.sync(checklist, entries)
            self.assertEqual(initial, checklist.read_bytes())
            _, generated, _ = parity_audit.split_inventory(checklist.read_text(encoding="utf-8"))
            self.assertEqual(set(parity_audit.records(generated)), set(entries))
            with self.assertRaises(ValueError):
                parity_audit.sync(checklist, entries[:-1])


if __name__ == "__main__":
    unittest.main()
