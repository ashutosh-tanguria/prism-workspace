"""Generate the Linux dependency inventory and collect upstream license files."""
import json
from pathlib import Path
import subprocess
import sys

docs = Path(sys.argv[1])
windows = sys.platform == "win32"
target = "x86_64-pc-windows-msvc" if windows else "x86_64-unknown-linux-gnu"
metadata = json.loads(subprocess.check_output([
    "cargo", "metadata", "--locked", "--offline", "--filter-platform", target,
    "--format-version", "1",
    *(["--no-default-features", "--features", "portable-cli"] if windows else []),
]))
notices = docs / "licenses"
notices.mkdir()
with (docs / "cargo-sbom.txt").open("w", encoding="utf-8") as inventory:
    for package in sorted(metadata["packages"], key=lambda p: p["name"]):
        name = package["name"]
        if name == "prism":
            continue
        print(name, package["version"], package["license"], package["repository"], file=inventory)
        directory = Path(package["manifest_path"]).parent
        files = [p for p in directory.iterdir() if p.is_file() and p.name.lower().startswith("license")]
        dest = notices / f"{name}-{package['version']}"
        dest.mkdir()
        if name == "qrcodegen":
            header = (directory / "src/lib.rs").read_text().split("*/", 1)[0]
            assert "MIT License" in header
            (dest / "LICENSE").write_text(header + "*/\n")
        elif not files:
            raise RuntimeError(f"Missing license for {name}")
        for source in files:
            (dest / source.name).write_bytes(source.read_bytes())
