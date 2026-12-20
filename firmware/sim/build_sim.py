#!/usr/bin/env python3
"""Build the browser simulator and run the plotter tests on this computer.

    pip install ziglang            # the only requirement: a C++ compiler for PC and WebAssembly
    python firmware/sim/build_sim.py          -> firmware/sim/index.html (open it in a browser)
    python firmware/sim/build_sim.py --test   -> builds and runs firmware/tests/test_plotter.cpp
    python firmware/sim/build_sim.py --shots DIR   -> every screen as a picture (PPM)
"""
import base64
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

FW = Path(__file__).resolve().parents[1]
ZIG = [os.environ["ZIG"]] if os.environ.get("ZIG") else [sys.executable, "-m", "ziglang"]
FLAGS = ["-std=gnu++11", "-DMATSYA_SIM", "-DMATSYA_USE_PLOTTER=1", "-I" + str(FW / "sim/shim")]
# Present after the first `pio run`: lets the tests read the backend's JSON with the device's own parser.
JSON = FW / ".pio/libdeps/esp32_matsya/ArduinoJson/src"
WASM = ["-target", "wasm32-wasi", "-Os", "-fno-exceptions", "-fno-rtti"]


def build(extra, out, flags, link):
    src = [p for p in sorted((FW / "src/plotter").glob("*.cpp")) if p.name != "app.cpp"]
    src += [FW / "src" / f"{n}.cpp" for n in ("safety_gate", "marine_features", "settings_store", "marine_store", "nav_engine")]
    src += [FW / "sim/sim.cpp", extra]
    with tempfile.TemporaryDirectory() as tmp:
        objs = [str(Path(tmp) / (p.stem + ".o")) for p in src]

        def one(pair):
            subprocess.run([*ZIG, "c++", *flags, *FLAGS, "-c", str(pair[0]), "-o", pair[1]], check=True)
        with ThreadPoolExecutor(4) as pool:
            list(pool.map(one, zip(src, objs)))
        subprocess.run([*ZIG, "c++", *flags, *objs, *link, "-o", str(out)], check=True)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "run.exe"
        if "--test" in sys.argv:
            json = ["-DHAVE_JSON", "-I" + str(JSON)] if JSON.exists() else []
            build(FW / "tests/test_plotter.cpp", exe, ["-O2", *json], [])
            # optional: a file saved from GET /api/v1/marine_bundle
            return subprocess.run([str(exe), *sys.argv[sys.argv.index("--test") + 1:]]).returncode
        if "--shots" in sys.argv:
            args = sys.argv[sys.argv.index("--shots") + 1:]
            Path(args[0]).mkdir(parents=True, exist_ok=True)
            build(FW / "tests/shots.cpp", exe, ["-O2"], [])
            return subprocess.run([str(exe), *args]).returncode
        wasm = Path(tmp) / "plotter.wasm"
        build(FW / "sim/web.cpp", wasm, WASM, ["-mexec-model=reactor", "-s"])
        page = (FW / "sim/index.src.html").read_text("utf-8")
        page = page.replace("/*MWX4*/", (FW / "sim/mwx4.js").read_text("utf-8"))
        page = page.replace("/*WASM*/", base64.b64encode(wasm.read_bytes()).decode())
        (FW / "sim/index.html").write_text(page, "utf-8")
        print(f"firmware/sim/index.html, {len(page) // 1024} KB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
