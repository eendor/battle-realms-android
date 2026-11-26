"""Collect WorldMaster format-loader anchors from a local IDA database."""
import idapro  # Initialize the IDA kernel before importing IDAPython.
import argparse
import json
from pathlib import Path
import ida_funcs
import ida_hexrays
import ida_nalt
import idautils


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("database", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("addresses", nargs="*", type=lambda s: int(s, 0))
    args = parser.parse_args()
    if idapro.open_database(str(args.database.resolve()), True):
        raise RuntimeError("failed to open WorldMaster database")
    try:
        names = idautils.Strings()
        names.setup(strtypes=[ida_nalt.STRTYPE_C, ida_nalt.STRTYPE_C_16])
        anchors = []
        addresses = set(args.addresses)
        for name in names:
            label = str(name)
            if not any(ext in label.lower() for ext in (".sam", ".bre", ".wbr", ".tts")):
                continue
            references = []
            for ref in idautils.XrefsTo(name.ea):
                routine = ida_funcs.get_func(ref.frm)
                if routine:
                    references.append({"ea": hex(ref.frm), "function": hex(routine.start_ea)})
                    addresses.add(routine.start_ea)
            if references:
                anchors.append({"name": label, "string_ea": hex(name.ea), "references": references})
        routines = {}
        if ida_hexrays.init_hexrays_plugin():
            for ea in sorted(addresses):
                try:
                    routines[hex(ea)] = str(ida_hexrays.decompile(ea))
                except ida_hexrays.DecompilationFailure as exc:
                    routines[hex(ea)] = str(exc)
        args.output.write_text(json.dumps({"anchors": anchors, "routines": routines}, indent=2),
                               encoding="utf-8")
        print(f"{len(anchors)} anchors and {len(routines)} decompiler results")
    finally:
        idapro.close_database(False)


if __name__ == "__main__":
    main()
