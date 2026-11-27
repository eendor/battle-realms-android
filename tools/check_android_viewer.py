"""Run the Skirmish viewer device test and report native frame timings."""
import argparse
from pathlib import Path
import re
import subprocess
import uuid


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-s", "--serial", help="ADB serial of the ARM64 Android device")
    parser.add_argument("--output", type=Path, help="write screenshots and the native log to this directory")
    args = parser.parse_args()
    adb = ["adb"] + (["-s", args.serial] if args.serial else [])

    def run(*cmd):
        return subprocess.check_output(adb + list(cmd), encoding="utf-8", errors="replace")

    abi = run("shell", "getprop", "ro.product.cpu.abi").strip()
    if abi != "arm64-v8a":
        raise SystemExit(f"Device reports {abi!r}, expected arm64-v8a")
    run_id = uuid.uuid4().hex
    result = run("shell", "am", "instrument", "-w", "-e", "runId", run_id,
                 "org.battlerealms.skirmish.test/org.battlerealms.skirmish.ViewerGate")
    print(result.strip(), flush=True)
    log = run("logcat", "-d", "-v", "brief", "-s", "BRSkirmish", "BRViewerGate", "AndroidRuntime:E")
    if args.output:
        args.output.mkdir(parents=True, exist_ok=True)
        (args.output / "viewer.log").write_text(log, encoding="utf-8")
    if "INSTRUMENTATION_CODE: -1" not in result or f"sample_complete {run_id}" not in log:
        raise SystemExit("The map and gesture test did not finish")
    if args.output:
        for name in ("selected", "animated", "panned", "zoomed"):
            src = f"/sdcard/Android/data/org.battlerealms.skirmish/files/{name}.png"
            run("pull", src, str(args.output / (name + ".png")))
    scene = log.rsplit("scene_ready map=", 1)[-1].splitlines()[0]
    print(f"ARM64 scene: {scene}")
    period = log.split(f"gestures_passed {run_id}", 1)[1].split(f"sample_complete {run_id}", 1)[0]
    records = re.findall(r"frames=(\d+) seconds=([\d.]+) fps=([\d.]+) p95_ms=([\d.]+)", period)
    # The first window can include image capture. All subsequent windows fall inside the hold.
    complete = records[1:]
    if len(complete) < 4:
        raise SystemExit("Fewer than four full five-second frame samples")
    for frames, seconds, fps, p95 in complete:
        print(f"{frames} frames / {seconds} s, {fps} FPS, 95th percentile {p95} ms")
    if any(float(fps) < 30 or float(p95) > 34 for _, _, fps, p95 in complete):
        raise SystemExit("Sustained 30 FPS frame pacing was not verified")


if __name__ == "__main__":
    main()
