"""Resolve the one NytheraLib install used by coordinated debug builds."""

import json
import os
from pathlib import Path
import sys


def options(build):
    path = build / "meson-info" / "intro-buildoptions.json"
    if not path.is_file():
        return {}
    return {item["name"]: item["value"] for item in json.loads(path.read_text())}


def main():
    lib = Path(__file__).resolve().parents[1] / "build-debug"
    config = options(lib)
    if not config:
        return  # No coordinated build. Keep standalone pkg-config discovery.
    directory = Path(config["prefix"]) / config["libdir"] / "pkgconfig"
    # A partial installation would silently resolve missing modules elsewhere.
    for pc in (lib / "meson-private").glob("nythera-*.pc"):
        if not (directory / pc.name).is_file():
            sys.exit(f"Missing {directory / pc.name}. Build and install NytheraLib debug first.")
    if not (directory / "nythera-widgets.pc").is_file():
        sys.exit(f"Missing NytheraLib debug installation in {directory}")
    paths = options(Path(sys.argv[1])).get("pkg_config_path", [])
    if paths and Path(paths[0]).resolve() == directory.resolve():
        return
    # Keep unrelated pkg-config search directories (e.g. other local dependencies).
    extra = paths or os.environ.get("PKG_CONFIG_PATH", "").split(os.pathsep)
    other = [p for p in extra if p and not any(Path(p).glob("nythera-*.pc"))]
    print(os.pathsep.join([str(directory), *other]))


if __name__ == "__main__":
    main()
