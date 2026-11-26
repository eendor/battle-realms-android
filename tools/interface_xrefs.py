"""Inspect game UI and effect resource readers using IDA Professional idalib."""

import argparse
import json
from pathlib import Path

import idapro
import ida_funcs
import ida_hexrays
import ida_lines
import ida_nalt
import idautils
import idc


def inspect(database):
    names = idautils.Strings()
    names.setup(strtypes=[ida_nalt.STRTYPE_C, ida_nalt.STRTYPE_C_16])
    anchors = {}
    for name in names:
        label = str(name)
        if (label.lower() not in {r"\effects" + "\\", "keeptalking6.lfr", "particle_system_material"}
                and not label.lower().endswith(("br_logo.lsr", "console_button_guard.uva", ".lcr"))):
            continue
        refs = []
        for ref in idautils.XrefsTo(name.ea):
            func = ida_funcs.get_func(ref.frm)
            if func:
                refs.append((hex(ref.frm), hex(func.start_ea)))
        anchors[label] = {"at": hex(name.ea), "xrefs": refs}
    output = database.parent / "interface-xrefs.json"
    output.write_text(json.dumps(anchors, indent=2), encoding="utf-8")
    print(json.dumps(anchors), flush=True)


def dump(start, folder):
    func = ida_funcs.get_func(start)
    if not func:
        raise ValueError(f"no routine at {start:#x}")
    lines = []
    for ea in idautils.FuncItems(func.start_ea):
        lines.append(f"{ea:08x}  {ida_lines.tag_remove(idc.generate_disasm_line(ea, 0))}")
    if ida_hexrays.init_hexrays_plugin():
        try:
            lines.extend(("", str(ida_hexrays.decompile(func.start_ea))))
        except ida_hexrays.DecompilationFailure as err:
            lines.append(str(err))
    result = folder / f"ui-fn-{func.start_ea:08x}.txt"
    result.write_text("\n".join(lines), encoding="utf-8")
    print(result, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("addresses", nargs="*")
    parser.add_argument("--interactive", action="store_true", help="read further hex address lists from stdin")
    args = parser.parse_args()
    path = args.database.resolve()
    if path.parent != Path(__file__).resolve().parents[1] / "docs/re":
        parser.error("expected a local analysis database under android_port/docs/re")
    if idapro.open_database(str(path), True):
        raise RuntimeError("unable to open analysis database")
    try:
        inspect(path)
        addresses = args.addresses
        while True:
            for address in addresses:
                dump(int(address, 16), path.parent)
            if not args.interactive:
                break
            try:
                addresses = input("addresses or q> ").split()
            except EOFError:
                break
            if addresses == ["q"]:
                break
    finally:
        idapro.close_database(False)
