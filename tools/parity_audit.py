"""Read-only workbook inventory and fail-closed parity evidence audit.

The generated checklist contains row identifiers, never balance values, text,
or assets. --sync updates only the checklist's generated section. By default
the audit fails if any row or manual acceptance item lacks verified evidence.
Use --inventory-only while working to verify enumeration without claiming parity.
"""
import argparse
import collections
import re
import sys
from pathlib import Path

from workbook import PORT, game_tables, source_tables


BEGIN = "<!-- BEGIN WORKBOOK INVENTORY -->"
END = "<!-- END WORKBOOK INVENTORY -->"
TABLES = (
    "Data_Clans", "Data_Units", "Data_Buildings", "Data_Weapons",
    "Data_BattleGear", "Data_UnitAndBattleGear", "Data_UnitToUnitAndBattleGear",
    "Data_Techniques", "Data_Upgrades", "Data_Abilities",
    "Data_UnitAndInnateAbilities", "Data_Spells", "Data_MagicObjects",
    "Data_Projectiles", "Data_Effects",
)
ROW = re.compile(r"^- \[([ x])\] `([^\x60]+)`(?:\s+(.*))?$")
BOX = re.compile(r"^- \[([ x])\] (.+)$")
LOCATION = re.compile(r"`([A-Za-z0-9_./-]+\.[A-Za-z0-9_]+):(\d+)(?:-\d+)?`")


def inventory(source):
    """Include all nonempty table rows, even non-clan and unused entries.
    Never silently exclude an unknown or apparently inactive row."""
    entries = []
    counts = collections.Counter()
    for sheet in TABLES:
        if sheet not in source:
            raise ValueError(f"Required workbook sheet missing: {sheet}")
        for row in source[sheet]:
            if sheet == "Data_UnitAndInnateAbilities":
                key = f"unit={row['UnitType']}/ability={row['AbilityType']}"
            else:
                key = f"type={row['Type']}"
            entries.append(f"{sheet}/{key}")
            counts[sheet] += 1
    derived = game_tables(source)
    for recipe in derived["training_paths"] + derived["building_production"]:
        entries.append(f"UnitAlchemy/building={recipe['building']}/slot={recipe['slot']}")
        counts["UnitAlchemy"] += 1
    for master in derived["zen_masters"]:
        entries.append(f"ZenMaster/keep={master['keep']}/unit={master['unit']}")
        counts["ZenMaster"] += 1
    duplicate = [key for key, n in collections.Counter(entries).items() if n != 1]
    if duplicate:
        raise ValueError(f"Duplicate inventory identities: {duplicate}")
    counts["Training paths (input -> output)"] = len(derived["training_paths"])
    return entries, counts


def split_inventory(text):
    if BEGIN not in text and END not in text:
        return text.rstrip() + "\n\n", "", ""
    if text.count(BEGIN) != 1 or text.count(END) != 1:
        raise ValueError("Malformed workbook inventory markers")
    prefix, rest = text.split(BEGIN, 1)
    body, suffix = rest.split(END, 1)
    return prefix.rstrip() + "\n\n", body, suffix


def records(body):
    saved = {}
    for line in body.splitlines():
        match = ROW.fullmatch(line)
        if match:
            mark, key, proof = match.groups()
            if key in saved:
                raise ValueError(f"Duplicate checklist entry: {key}")
            saved[key] = (mark, proof or "")
        elif BOX.fullmatch(line):
            raise ValueError(f"Malformed inventory entry: {line}")
    return saved


def sync(checklist, entries):
    prefix, old, suffix = split_inventory(checklist.read_text(encoding="utf-8"))
    saved = records(old)
    stale = set(saved) - set(entries)
    if stale:
        raise ValueError(f"Inventory has stale entries; reconcile their evidence explicitly: {sorted(stale)}")
    lines = [BEGIN, "", "## Workbook row coverage (generated)", "",
             "Identifiers only; each row requires its own behavioral evidence.",
             "To check an item, append exact implementation `path:line` and a passing",
             "`tests/path:line` assertion or an inspected `generated/...png` screenshot.",
             "An inventory-only pass is not a parity pass.", ""]
    for key in entries:
        mark, proof = saved.get(key, (" ", ""))
        lines.append(f"- [{mark}] `{key}`" + (f" {proof}" if proof else ""))
    lines.extend(["", END])
    updated = prefix + "\n".join(lines) + suffix
    if not updated.endswith("\n"):
        updated += "\n"
    checklist.write_text(updated, encoding="utf-8", newline="\n")


def has_proof(text):
    # An implementation location must actually exist. A test must identify
    # an assertion location, or the screenshot must exist locally. This
    # checks evidence structure, not whether an assertion is sufficient.
    impl = False
    proof = False
    for path, line in LOCATION.findall(text):
        file = (PORT / path).resolve()
        if not file.is_relative_to(PORT) or not file.is_file():
            continue
        if int(line) < 1 or int(line) > len(file.read_text(encoding="utf-8", errors="replace").splitlines()):
            continue
        if path.startswith(("tests/", "tools/check_")):
            proof = True
        else:
            impl = True
    for path in re.findall(r"`(generated/[^\x60]+\.(?:png|jpg|jpeg|webp))`", text, re.I):
        file = (PORT / path).resolve()
        if file.is_relative_to(PORT / "generated") and file.is_file():
            proof = True
    return impl and proof


def audit(path, checklist, update=False, inventory_only=False):
    entries, counts = inventory(source_tables(path))
    for name, count in counts.items():
        print(f"{name}: {count}")
    if update:
        sync(checklist, entries)
    content = checklist.read_text(encoding="utf-8")
    prefix, body, suffix = split_inventory(content)
    saved = records(body)
    missing = set(entries) - set(saved)
    stale = set(saved) - set(entries)
    if missing or stale:
        print(f"Inventory mismatch: {len(missing)} missing, {len(stale)} stale", file=sys.stderr)
        print("Run --sync for new rows; reconcile stale entries explicitly.", file=sys.stderr)
        return 1
    checked = []
    unchecked = []
    for line in content.splitlines():
        match = BOX.fullmatch(line)
        if not match:
            continue
        (checked if match[1] == "x" else unchecked).append(match[2])
    invalid = [item for item in checked if not has_proof(item)]
    print(f"Inventory: {len(entries)} workbook row/recipe identities; {len(saved)} tracked.")
    print(f"Checklist: {len(checked)} checked; {len(unchecked)} unchecked; {len(invalid)} checked without valid evidence.")
    if invalid:
        for item in invalid:
            print(f"Invalid evidence: {item}", file=sys.stderr)
        return 1
    if not inventory_only and unchecked:
        print("Parity incomplete: unchecked items remain.", file=sys.stderr)
        return 1
    print("Inventory integrity PASS" if inventory_only else "Checklist evidence gate PASS")
    return 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workbook", nargs="?", type=Path, default=PORT.parent / "Battle Realms.xlsx")
    parser.add_argument("--sync", action="store_true", help="Add missing workbook identities to the checklist")
    parser.add_argument("--inventory-only", action="store_true", help="Check completeness of tracking; do not certify gameplay")
    args = parser.parse_args()
    try:
        sys.exit(audit(args.workbook, PORT / "docs/PARITY_CHECKLIST.md", args.sync, args.inventory_only))
    except (OSError, ValueError, KeyError) as e:
        print(f"Parity audit failed: {e}", file=sys.stderr)
        sys.exit(1)
