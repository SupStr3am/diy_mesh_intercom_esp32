"""Builds the real firmware sources into a host executable (one process = one device)."""

import os
import shutil
import subprocess
import sys
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
HOST_DIR = Path(__file__).resolve().parent / "host"
BUILD_DIR = HOST_DIR / "build"
EXECUTABLE = BUILD_DIR / "intercom_device.exe"

FIRMWARE_SOURCES = [
    "diy_mesh_intercom_esp32.ino",
    "MeshManager.cpp",
    "Peer.cpp",
    "AudioManager.cpp",
    "HardwareControls.cpp",
    "SoundEffects.cpp",
    "WebDashboard.cpp",
]
HOST_SOURCES = ["host_main.cpp", "host_runtime.cpp", "host_sleep.cpp"]


class BuildError(RuntimeError):
    pass


def find_compiler() -> str:
    compiler = os.environ.get("CXX") or shutil.which("g++")
    if not compiler:
        for candidate in (r"C:\gcc\mingw64\bin\g++.exe", r"C:\msys64\ucrt64\bin\g++.exe",
                          r"C:\msys64\mingw64\bin\g++.exe", r"C:\mingw64\bin\g++.exe"):
            if Path(candidate).exists():
                return candidate
        raise BuildError("g++ (MinGW-w64) not found. Install it or set the CXX environment variable.")
    return compiler


def find_list_library() -> Path:
    """The firmware uses the Arduino 'List' library (header only)."""
    candidates = []
    if os.environ.get("ARDUINO_LIBRARIES"):
        candidates.append(Path(os.environ["ARDUINO_LIBRARIES"]))
    candidates.append(Path.home() / "Documents" / "Arduino" / "libraries")
    for libraries in candidates:
        src = libraries / "List" / "src"
        if (src / "List.hpp").exists():
            return src
    raise BuildError("Arduino library 'List' not found. Set ARDUINO_LIBRARIES to your Arduino libraries folder.")


def _inputs() -> list:
    files = [PROJECT_ROOT / name for name in FIRMWARE_SOURCES + ["Config.h", "AudioManager.h",
                                                                  "MeshManager.h", "Peer.h", "HardwareControls.h",
                                                                  "SoundEffects.h", "WebDashboard.h", "DashboardPage.h"]]
    files += [HOST_DIR / name for name in HOST_SOURCES]
    files += list((HOST_DIR / "shim").rglob("*.h"))
    return files


def is_up_to_date() -> bool:
    if not EXECUTABLE.exists():
        return False
    built = EXECUTABLE.stat().st_mtime
    return all(path.stat().st_mtime <= built for path in _inputs() if path.exists())


def build(force: bool = False) -> Path:
    if not force and is_up_to_date():
        return EXECUTABLE

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    compiler = find_compiler()
    command = [
        compiler, "-std=gnu++17", "-O1", "-Wall", "-Wno-unused-variable", "-Wno-unused-but-set-variable",
        "-Wno-sign-compare", "-DHOST_BUILD",
        "-I", str(HOST_DIR / "shim"), "-I", str(PROJECT_ROOT), "-I", str(find_list_library()),
        "-x", "c++", *[str(HOST_DIR / name) for name in HOST_SOURCES],
        *[str(PROJECT_ROOT / name) for name in FIRMWARE_SOURCES if name.endswith(".cpp")],
        "-o", str(EXECUTABLE), "-static", "-pthread", "-lwinmm",
    ]
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        raise BuildError("Host build failed:\n" + result.stdout + result.stderr)
    return EXECUTABLE


if __name__ == "__main__":
    try:
        print(build(force="--force" in sys.argv))
    except BuildError as error:
        print(error)
        sys.exit(1)
