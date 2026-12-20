from pathlib import Path
import subprocess, os
root = Path(__file__).resolve().parent
repo = Path(os.environ.get("LILYGO_REPO", root.parent))
lib = Path(os.environ.get("LILYGO_EPD", r"C:\Users\yegor\Documents\ChatGPT\LiLy Go Board\.tools\LilyGo-EPD47\src"))
compiler = Path(os.environ.get("LILYGO_GCC", r"C:\msys64\ucrt64\bin"))
os.environ["PATH"] = str(compiler) + os.pathsep + os.environ.get("PATH", "")
source = (repo / "apps/Dashboard/Dashboard.ino").read_text(encoding="utf-8")
(root / "dashboard_render.inc").write_text(source[source.index("void fitLabel("):source.index("// The touch connector")], encoding="utf-8")
common = ["-O2", "-I"+str(root/"include"), "-I"+str(lib), "-I"+str(repo/"apps/Dashboard"), "-I"+str(repo/"apps/WeatherDashboard"), "-I"+str(repo/"apps/DailyDashboard"), "-I"+str(repo/"libraries/LilyGoDashboard/src"), "-I"+str(repo/"libraries/LilyGoSetup/src")]
for src in [lib/"font.c",root/"graphics.c"]:
 subprocess.run([str(compiler/"gcc.exe"), *common, "-c", str(src), "-o", str(root/(src.stem+".o"))], check=True)
subprocess.run([str(compiler/"g++.exe"), *common, "-shared", str(root/"adapter.cpp"), str(root/"font.o"), str(root/"graphics.o"), "-static", "-lz", "-o", str(root/"dashboard.dll")], check=True)
print("Built simulator/dashboard.dll with transit, weather and daily renderers")

