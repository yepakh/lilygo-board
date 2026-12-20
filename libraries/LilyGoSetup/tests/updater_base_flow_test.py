"""Exercise the actual post-recovery network and handoff flow on the host."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
source = (root / 'apps/FirmwareUpdater/FirmwareUpdater.ino').read_text()
recovery = source[source.index('  bool recoveredDeployment = false;'):source.index('  auto fallback =')]
assert recovery.count('recoveredDeployment = true;') == 2  # committed and newly completed
start = source.index('  auto fallback =')
end = source.index('  WiFiClient client;', start)
flow = source[start:end]
harness = r"""
#include <cassert>
#include <string>
struct String : std::string {
  using std::string::string;
  bool endsWith(const char* suffix) const { return size() && back() == *suffix; }
  void remove(size_t index) { erase(index); }
};
struct Stop {};
std::string events;
unsigned long now;
unsigned long millis() { return now; }
void delay(int ms) { now += ms; }
constexpr int WIFI_STA = 1, WL_CONNECTED = 2;
enum class DiagnosticType { WifiStart, WifiEnd };
enum class DiagnosticOutcome { Ok, Error };
enum class DiagnosticCode { None, Network };
void diagnosticRecord(DiagnosticType) {}
void diagnosticRecord(DiagnosticType, DiagnosticOutcome, DiagnosticCode) {}
void diagnosticFlush(const char*) {}
struct Wifi {
  bool connected;
  void mode(int) {}
  void begin(const char*, const char*) {}
  int status() { return connected ? WL_CONNECTED : 0; }
} WiFi;
struct Storage { void end() { events += "E"; } };
bool selected;
void startInstalled(int) { events += "A"; throw Stop{}; }
void retry(const char*) { events += "R"; throw Stop{}; }
void checkBaseSelection(const String&, int&) { events += "B"; if (selected) throw Stop{}; }
void flow(bool recoveredDeployment, bool connected, bool choose) {
  Storage state; int installed = 0, base = 0;
  String ssid("ssid"), password("pass"), manager("http://manager/");
  WiFi.connected = connected; selected = choose; now = 0; events.clear();
  try {
FLOW
  } catch (Stop&) {}
}
int main() {
  flow(true, true, true); assert(events == "B");   // Selected base restarts first.
  flow(true, true, false); assert(events == "BEA");
  flow(true, false, true); assert(events == "EA"); // Offline still starts recovered app.
  flow(false, true, true); assert(events == "B");
  flow(false, true, false); assert(events == "B");
}
""".replace('FLOW', flow)
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'flow.cpp').write_text(harness)
    exe = path / ('flow.exe' if os.name == 'nt' else 'flow')
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++11', '-Wall', '-Wextra', '-Werror',
                    str(path / 'flow.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
