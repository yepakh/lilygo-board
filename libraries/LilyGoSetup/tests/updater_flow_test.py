"""Exercise the updater's real completion and HTTP error branches with host stubs."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
source = (root / "apps/FirmwareUpdater/FirmwareUpdater.ino").read_text()
start = source.index("    SetupResult result =")
end = source.index("    ESP.restart();", start) + len("    ESP.restart();")
setup = source[start:end]
start = source.index("void retry(")
end = source.index("constexpr int setupButton", start)
retry = source[start:end]
start = source.index("  int status = request.GET();")
end = source.index("  DynamicJsonDocument deployment", start)
request = source[start:end]

harness = r"""
#include <cstring>
#include <cstdio>
#include <cstdarg>
#include <stdexcept>
#include <string>
enum class SetupResult { Saved, Exit, Timeout, Failed };
constexpr int W=2, H=2, setupButton=21, HTTP_CODE_OK=200;
unsigned char frame[2], *page=frame;
bool restarted=false, refreshed=false, refreshedBeforeRestart=false;
int visibleStatus=0;
std::string serialLog;
struct Preferences { void end() {} } prefs;
struct Esp { void restart() { restarted=true; refreshedBeforeRestart=refreshed; } } ESP;
struct SerialStub {
  void println(const char* msg) { serialLog += msg; }
  void printf(const char* format, ...) {
    char buffer[128];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    serialLog += buffer;
  }
} Serial;
enum class SetupWakeSource { Button, Timer };
SetupWakeSource setupWakeSource(bool released) { return released ? SetupWakeSource::Button : SetupWakeSource::Timer; }
void label(int,int,const char*,int,int) {}
void showPage() { refreshed=true; }
void showUpdaterStatus(const char*, int status=0) { refreshed=true; visibleStatus=status; }
SetupResult runLilyGoSetup(Preferences&, const char*, void*, void*) { return SetupResult::Saved; }
unsigned long millis() { return 0; }
int digitalRead(int) { return 1; }
void delay(int) {}
void esp_sleep_enable_ext1_wakeup(unsigned long long,int) {}
constexpr int ESP_EXT1_WAKEUP_ANY_LOW=1;
void esp_sleep_enable_timer_wakeup(unsigned long long) {}
void esp_deep_sleep_start() { throw std::runtime_error("sleep"); }
void savedFlow() {
SETUP
}
struct Request { int code; bool ended=false; int GET() { return code; } void end() { ended=true; } };
RETRY
void requestFlow(Request& request) {
REQUEST
}
int main() {
  savedFlow();
  bool ok = restarted && refreshedBeforeRestart;
  if (!ok) puts("RED: saved setup restarts without refreshing the QR screen");
  for (int status : {-1, 404}) {
    Request request; request.code = status;
    serialLog.clear();
    refreshed = false;
    try { requestFlow(request); } catch (const std::runtime_error&) {}
    if (!request.ended || !refreshed || visibleStatus != status || serialLog.find(std::to_string(status)) == std::string::npos) {
      puts("RED: deployment failure status is absent from diagnostics");
      ok = false;
    }
  }
  if (ok) puts("Updater display and HTTP diagnostics passed");
  return ok ? 0 : 1;
}
""".replace("SETUP", setup).replace("REQUEST", request).replace("RETRY", retry)

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / "test.cpp").write_text(harness)
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++11", "-Wall", "-Wextra",
                    str(path / "test.cpp"), "-o", str(path / "test")], check=True)
    raise SystemExit(subprocess.run([str(path / "test")]).returncode)