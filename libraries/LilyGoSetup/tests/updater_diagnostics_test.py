"""Exercise the actual updater selection and staging branches with host stubs."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
source = (root / 'apps/FirmwareUpdater/FirmwareUpdater.ino').read_text()
start = source.index('  WiFiClient client;', source.index('  auto fallback ='))
selection = source[start:source.index('  DeploymentAction action =', start)]
start = source.index('  if (!stageDeployment(')
stage = source[start:source.index('  PendingStore store{', start)]

harness = r"""
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>
using String = std::string;
constexpr int HTTP_CODE_OK = 200, maxDeploymentConfig = 2048;
enum class DiagnosticType { UpdaterSelect, Stage };
enum class DiagnosticOutcome { None, Ok, Error };
enum class DiagnosticCode { None, Unavailable, Network, Http, Invalid, Storage };
std::vector<std::string> events;
void diagnosticRecord(DiagnosticType type, DiagnosticOutcome outcome,
                      DiagnosticCode code = DiagnosticCode::None) {
  const char* names[] = {"none", "unavailable", "network", "http", "invalid", "storage"};
  events.push_back(std::string(type == DiagnosticType::Stage ? "stage:" : "select:") +
      (outcome == DiagnosticOutcome::Ok ? "ok:" : outcome == DiagnosticOutcome::None ? "none:" : "error:") +
      names[(unsigned)code]);
}
struct Scenario { bool begin = true, malformed = false, missing = false, zero = false, large = false, stage = true;
                  int status = 200; } scenario;
struct Stop {};
void fallback() { events.push_back("fallback"); throw Stop{}; }
void retry(const char*, int = 0) { throw Stop{}; }
struct WiFiClient {};
struct HTTPClient {
  void setConnectTimeout(int) {} void setTimeout(int) {}
  bool begin(WiFiClient&, const String&) { return scenario.begin; }
  int GET() { return scenario.status; }
  void end() {} int getStream() { return 0; }
};
struct SerialStub { void printf(const char*, int) {} } Serial;
struct DeserializationError { operator bool() const { return scenario.malformed; } };
struct Field {
  String name;
  template<class T> bool is() const { return !scenario.missing; }
  template<class T> T as() const;
};
template<> uint64_t Field::as<uint64_t>() const { return name == "id" && scenario.zero ? 0 : 1; }
template<> String Field::as<String>() const { return String(scenario.large ? 2049 : 2, 'x'); }
struct DynamicJsonDocument {
  explicit DynamicJsonDocument(int) {}
  Field operator[](const char* name) { return Field{name}; }
};
DeserializationError deserializeJson(DynamicJsonDocument&, int) { return {}; }
struct DeploymentIdentity { uint64_t id, uploaded; };
bool stageDeployment(int&, int&, DeploymentIdentity, int, const String&) { return scenario.stage; }
void flow() {
  String manager("http://manager");
  int state = 0, pendingValue = 0, *pending = &pendingValue, slot = 0;
  try {
SELECTION
STAGE
  } catch (Stop&) {}
}
void check(std::vector<std::string> expected) { events.clear(); flow(); assert(events == expected); }
int main() {
  scenario.begin = false; check({"select:error:network", "fallback"});
  scenario = {}; scenario.status = -1; check({"select:error:network", "fallback"});
  scenario = {}; scenario.status = 404; check({"select:none:unavailable", "fallback"});
  scenario = {}; scenario.status = 500; check({"select:error:http", "fallback"});
  scenario = {}; scenario.malformed = true; check({"select:error:invalid", "fallback"});
  scenario = {}; scenario.missing = true; check({"select:error:invalid", "fallback"});
  scenario = {}; scenario.zero = true; check({"select:error:invalid", "fallback"});
  scenario = {}; scenario.large = true; check({"select:error:invalid", "fallback"});
  scenario = {}; scenario.stage = false; check({"select:ok:none", "stage:error:storage", "fallback"});
  scenario = {}; check({"select:ok:none", "stage:ok:none"});
}
""".replace('SELECTION', selection).replace('STAGE', stage)

with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'flow.cpp').write_text(harness)
    executable = path / ('flow.exe' if os.name == 'nt' else 'flow')
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++11', '-Wall', '-Wextra', '-Werror',
                    str(path / 'flow.cpp'), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
