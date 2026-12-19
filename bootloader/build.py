"""Build the custom bootloader and partition table with an activated ESP-IDF 4.4.7."""
import os
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
idf = os.environ.get("IDF_PATH")
if not idf:
    raise SystemExit("Activate ESP-IDF 4.4.7 before running this script.")
output = root / "build" / "bootloader-custom"
output.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, IDF_TARGET="esp32s3")
subprocess.run([
    sys.executable, str(Path(idf) / "tools" / "idf.py"),
    "-C", str(root / "bootloader"), "-B", str(output),
    "-D", f"SDKCONFIG={output / 'sdkconfig'}",
    "bootloader", "partition-table",
], env=env, check=True)
