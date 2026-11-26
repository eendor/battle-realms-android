"""Convert the installed game's OOXML database to deterministic UTF-8 JSON."""

import argparse
import json
import math
import posixpath
import re
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
from zipfile import ZipFile


PORT = Path(__file__).resolve().parents[1]
X = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"
REL = "{http://schemas.openxmlformats.org/officeDocument/2006/relationships}"
KEEP_SYMBOLS = {"BUILDING_D_KEEP", "BUILDING_L_KEEP", "BUILDING_S_KEEP", "BUILDING_W_KEEP"}


def rich_text(element):
    return "".join(t.text or "" for t in element.iter(X + "t"))


def cell_value(cell, strings):
    kind = cell.get("t", "n")
    if kind == "inlineStr":
        return rich_text(cell)
    value = cell.findtext(X + "v")
    if value is None:
        if cell.find(X + "f") is not None:
            raise ValueError(f"uncached formula in {cell.get('r')}")
        return None
    if kind == "s":
        index = int(value)
        if not 0 <= index < len(strings):
            raise ValueError(f"invalid shared string index at {cell.get('r')}")
        return strings[index]
    if kind == "str":
        return value
    if kind == "b" and value in {"0", "1"}:
        return value == "1"
    if kind == "n":
        if re.fullmatch(r"[+-]?\d+", value):
            return int(value)
        number = float(value)
        if math.isfinite(number):
            return number
    raise ValueError(f"unsupported cell at {cell.get('r')} ({kind}, {value})")


def read_sheet(xml, strings):
    records = []
    headers = {}
    for row in ET.fromstring(xml).iter(X + "row"):
        values = {}
        for cell in row.iter(X + "c"):
            value = cell_value(cell, strings)
            if value is not None:
                column = cell.attrib["r"].rstrip("0123456789")
                values[column] = value
        if not values:
            continue
        if not headers:
            if any(not isinstance(v, str) or not v for v in values.values()):
                raise ValueError("expected text column headings")
            if len(values) != len(set(values.values())):
                raise ValueError("duplicate column heading")
            headers = values
        else:
            records.append({headers[col]: v for col, v in values.items()})
    return records


def source_tables(path):
    with ZipFile(path) as book:
        relationships = ET.fromstring(book.read("xl/_rels/workbook.xml.rels"))
        parts = {}
        strings = []
        for link in relationships:
            if link.get("TargetMode") == "External":
                continue
            part = posixpath.normpath(posixpath.join("xl", link.attrib["Target"])).lstrip("/")
            parts[link.attrib["Id"]] = part
            if link.attrib["Type"].endswith("/sharedStrings"):
                strings = [rich_text(s) for s in ET.fromstring(book.read(part))]
        workbook = ET.fromstring(book.read("xl/workbook.xml"))
        return {
            sheet.attrib["name"]: read_sheet(book.read(parts[sheet.attrib[REL + "id"]]), strings)
            for sheet in workbook.iter(X + "sheet")
        }


def game_tables(source):
    paths, production, masters, costs = [], [], [], []
    units = {unit["Type"]: unit for unit in source["Data_Units"]}
    buildings = {row["Code"]: row["Description"] for row in source["Enum_BuildingType"]}
    for building in source["Data_Buildings"]:
        for slot in range(1, 7):
            before = building[f"UnitIn{slot}"]
            after = building[f"UnitOut{slot}"]
            if after == -1 and before == -1:
                continue
            if after not in units or (before != -1 and before not in units):
                raise ValueError(f"unresolved training unit in {building['Name']} slot {slot}")
            recipe = {
                "building": building["Type"],
                "slot": slot,
                "unit_out": after,
                "rate": building[f"UnitTrainingRate{slot}"],
                "time": building[f"UnitTrainingTime{slot}"],
            }
            if before != -1:
                paths.append({**recipe, "unit_in": before})
            else:
                production.append(recipe)
                if buildings[building["Type"]] in KEEP_SYMBOLS:
                    masters.append({"unit": after, "keep": building["Type"], "clan": building["Clan"]})
    for sheet in ("Data_Techniques", "Data_Upgrades"):
        for tech in source[sheet]:
            costs.append({
                "sheet": sheet,
                "type": tech["Type"],
                "building": tech["AssociatedBuilding"],
                "cost": tech["Cost"],
                "yang_needed": tech["YangNeeded"],
                "time": tech["Time"],
            })
    return {"training_paths": paths, "building_production": production,
            "zen_masters": masters, "tech_costs": costs}


def convert(path):
    sheets = source_tables(path)
    return {"schema_version": 1, "sheets": sheets, **game_tables(sheets)}


def write_json(data, destination):
    destination = Path(destination).resolve()
    if not destination.is_relative_to(PORT) or destination.suffix.lower() != ".json":
        raise ValueError("choose a JSON destination inside android_port")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as temp:
        temporary = Path(temp.name)
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as stream:
            json.dump(data, stream, ensure_ascii=False, allow_nan=False, separators=(",", ":"))
            stream.write("\n")
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workbook", type=Path, nargs="?", default=PORT.parent / "Battle Realms.xlsx")
    parser.add_argument("-o", "--output", type=Path, default=PORT / "generated/balance.json")
    args = parser.parse_args()
    data = convert(args.workbook)
    write_json(data, args.output)
    print(f"{len(data['sheets'])} sheets and {len(data['training_paths'])} training paths -> {args.output}")
