"""Exercise the updater's real completion and HTTP error branches with host stubs."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
source = (root / "apps/FirmwareUpdater/FirmwareUpdater.ino").read_text()
startup = source.split("void setup() {", 1)[1].split("void loop()", 1)[0]
assert "delay(1000)" not in startup, "Updater must not pause unconditionally on startup"
assert startup.index("pinMode(setupButton, INPUT_PULLUP)") < startup.index("setupButtonHeld()")
start = source.index("    SetupResult result =")
end = source.index("    ESP.restart();", start) + len("    ESP.restart();")
setup = source[start:end]
start = source.index("void retry(")
end = source.index("constexpr int setupButton", start)
retry = source[start:end]
start = source.index("bool setupButtonHeld() {")
end = source.index("void markUpdaterSleep()", start)
button = source[start:end]
start = source.index("  bool requested =")
end = source.index("\n", source.index("  if (!requested) requested = setupButtonHeld();", start))
boot = source[start:end]
# Every path into an installed app must first synchronize legacy Wi-Fi.
sync = source.index("bool compatible = syncLegacyWifi(legacy, connection);")
assert sync < source.index('if (state.isKey("pending"))')
assert sync < source.index("auto fallback =")
assert sync < source.index("if (action == DeploymentAction::None)")
start = source.index("  int status = request.GET();")
end = source.index("  DynamicJsonDocument deployment", start)
request = source[start:end]

harness = r"""
#include <cstring>
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <stdexcept>
#include <string>
enum class SetupResult { Saved, Exit, Timeout, Failed };
constexpr int W=2, H=2, setupButton=21, HTTP_CODE_OK=200;
unsigned char frame[2], *page=frame;
bool restarted=false, refreshed=false, refreshedBeforeRestart=false;
unsigned long clockMs=0, restartAt=0;
unsigned setupRequest=0;
constexpr unsigned setupRequestMagic=123;
bool simulatePress=false;
unsigned long pressUntil=9000;
constexpr int ESP_RST_SW=3;
int resetReason=0;
int esp_reset_reason() { return resetReason; }
constexpr int ESP_SLEEP_WAKEUP_EXT1=4;
int wakeCause=0;
unsigned long long wakePins=0;
int esp_sleep_get_wakeup_cause() { return wakeCause; }
unsigned long long esp_sleep_get_ext1_wakeup_status() { return wakePins; }
int visibleStatus=0;
std::string serialLog;
std::string diagnosticLog;
enum class DiagnosticType { UpdaterSelect };
enum class DiagnosticOutcome { None, Error };
enum class DiagnosticCode { Unavailable, Network, Http };
void diagnosticRecord(DiagnosticType, DiagnosticOutcome outcome, DiagnosticCode code) {
  diagnosticLog += outcome == DiagnosticOutcome::None ? "none:" : "error:";
  diagnosticLog += code == DiagnosticCode::Unavailable ? "unavailable;" :
                   code == DiagnosticCode::Network ? "network;" : "http;";
}
struct Preferences { void end() {} } prefs;
struct Esp { void restart() { restarted=true; refreshedBeforeRestart=refreshed; restartAt=clockMs; } } ESP;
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
SetupResult setupResult = SetupResult::Saved;
bool updaterSleepMarked = false, markedBeforeSleep = false;
void markUpdaterSleep() { updaterSleepMarked = true; }
const char* runningVersion = "bootstrap";
SetupResult runLilyGoSetup(Preferences&, const char*, void*, void*, bool, const char*) { return setupResult; }
unsigned long millis() { return clockMs; }
int digitalRead(int) { return !(simulatePress && clockMs >= 5000 && clockMs < pressUntil); }
void delay(int ms) { clockMs += ms; }
BUTTON
void esp_sleep_enable_ext1_wakeup(unsigned long long,int) {}
constexpr int ESP_EXT1_WAKEUP_ANY_LOW=1;
void esp_sleep_enable_timer_wakeup(unsigned long long) {}
void esp_deep_sleep_start() { markedBeforeSleep = updaterSleepMarked; throw std::runtime_error("sleep"); }
void savedFlow() {
SETUP
}
struct Request { int code; bool ended=false; int GET() { return code; } void end() { ended=true; } };
RETRY
bool requestedOnBoot() {
BOOT
  return requested;
}
void fallback() { diagnosticLog += "fallback;"; }
void requestFlow(Request& request) {
REQUEST
}
int main() {
  clockMs=5000; simulatePress=true; pressUntil=6990;
  if (setupButtonHeld()) return 1;
  clockMs=5000; pressUntil=7010;
  if (!setupButtonHeld() || clockMs != 7000) return 1;
  simulatePress=false;
  savedFlow();
  bool ok = restarted && refreshedBeforeRestart;
  if (!ok) puts("RED: saved setup restarts without refreshing the QR screen");
  for (SetupResult result : {SetupResult::Timeout, SetupResult::Failed, SetupResult::Exit}) {
    setupResult = result;
    updaterSleepMarked = markedBeforeSleep = false;
    try { savedFlow(); } catch (const std::runtime_error&) {}
    if (!markedBeforeSleep) {
      puts("RED: setup sleep does not mark its origin before entering deep sleep");
      ok = false;
    }
  }
  setupResult = SetupResult::Saved;
  for (int status : {-1, 404, 500}) {
    Request request; request.code = status;
    serialLog.clear();
    refreshed = false;
    diagnosticLog.clear();
    try { requestFlow(request); } catch (const std::runtime_error&) {}
    if (!request.ended || !refreshed || visibleStatus != status || serialLog.find(std::to_string(status)) == std::string::npos) {
      puts("RED: deployment failure status is absent from diagnostics");
      ok = false;
    }
    const char* expected = status == 404 ? "none:unavailable;fallback;" :
                           status < 0 ? "error:network;fallback;" : "error:http;fallback;";
    if (diagnosticLog != expected) {
      puts("RED: failed selection was not recorded before fallback");
      ok = false;
    }
  }
  clockMs=0; restarted=false; simulatePress=true;
  retry("Retrying update.");
  if (!restarted || restartAt >= 30000 || setupRequest != setupRequestMagic) {
    puts("RED: holding the station button during retry does not open setup");
    ok=false;
  }
  simulatePress=false; resetReason=ESP_RST_SW;
  if (!requestedOnBoot() || setupRequest != 0 || requestedOnBoot()) {
    puts("RED: setup request is not consumed after restart");
    ok=false;
  }
  resetReason=0; wakeCause=ESP_SLEEP_WAKEUP_EXT1; wakePins=1ULL << setupButton;
  if (!requestedOnBoot()) {
    puts("RED: setup button wake does not reopen setup");
    ok=false;
  }
  wakeCause=0; wakePins=0;
  clockMs=0; restarted=false; simulatePress=true; pressUntil=6000;
  retry("Retrying update.");
  if (!restarted || restartAt != 30000 || setupRequest != 0) {
    puts("RED: short press interrupts retry");
    ok=false;
  }
  if (ok) puts("Updater display, diagnostics and retry recovery passed");
  return ok ? 0 : 1;
}
""".replace("SETUP", setup).replace("REQUEST", request).replace("RETRY", retry).replace("BUTTON", button).replace("BOOT", boot)

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / "test.cpp").write_text(harness)
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++11", "-Wall", "-Wextra",
                    str(path / "test.cpp"), "-o", str(path / "test")], check=True)
    raise SystemExit(subprocess.run([str(path / "test")]).returncode)
