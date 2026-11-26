"""Build the host DCL decoder used by the Phase 1 Python inspection tools."""
from pathlib import Path
import os
import subprocess

tools = Path(__file__).resolve().parent
cache = tools.parent / ".cache"
cache.mkdir(exist_ok=True)
library = cache / ("blast.dll" if os.name == "nt" else "blast.so")
subprocess.run([os.environ.get("CC", "gcc"), "-O2", "-shared", "-fPIC",
                str(tools / "blast_buffer.c"), str(tools / "vendor/blast/blast.c"),
                "-o", str(library)], check=True)
print(library)
